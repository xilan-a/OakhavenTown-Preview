// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/ProgressBar.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Types/NI_GameplayTags.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemFragment.h"
#include "UI/NI_SlottedItems.h"

namespace
{
UNI_InventoryBaseComponent* MakeItemizedInventory()
{
	UNI_InventoryBaseComponent* Inventory =
		NewObject<UNI_InventoryBaseComponent>();
	Inventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	return Inventory;
}

UNI_ItemComponent* MakeItemComponent(const FNI_ItemManifest& Manifest)
{
	UNI_ItemComponent* ItemComponent = NewObject<UNI_ItemComponent>();
	FNI_ItemManifest ManifestCopy = Manifest;
	ItemComponent->InitItemManifest(MoveTemp(ManifestCopy));
	return ItemComponent;
}

FNI_ItemManifest MakeStatefulManifest(
	const FGameplayTag& ItemTag,
	ENI_DurabilityConsumptionMode DurabilityMode,
	float MaxDurability,
	float CurrentDurability,
	float DurabilityRate,
	const FGameplayTag& AmmoItemTag = FGameplayTag(),
	int32 MagazineCapacity = 0,
	int32 RoundsInMagazine = 0)
{
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);

	FNI_DurabilityFragment Durability;
	Durability.SetMaxDurability(MaxDurability);
	Durability.SetCurrentDurability(CurrentDurability);
	Durability.SetConsumptionMode(DurabilityMode);
	if (DurabilityMode == ENI_DurabilityConsumptionMode::PerUse)
	{
		Durability.SetDurabilityPerUse(DurabilityRate);
	}
	else if (DurabilityMode == ENI_DurabilityConsumptionMode::OverTime)
	{
		Durability.SetDurabilityPerSecond(DurabilityRate);
	}
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(
			Durability));

	if (MagazineCapacity > 0)
	{
		FNI_MagazineFragment Magazine;
		Magazine.SetAmmoItemTag(AmmoItemTag);
		Magazine.SetMagazineCapacity(MagazineCapacity);
		Magazine.SetRoundsInMagazine(RoundsInMagazine);
		Magazine.SetRoundsPerUse(1);
		Manifest.GetFragmentsMutable().Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_MagazineFragment>(
				Magazine));
	}
	return Manifest;
}

UNI_InventoryItem* AddManifest(UNI_InventoryBaseComponent* Inventory,
	const FNI_ItemManifest& Manifest)
{
	const FNI_InventoryOperationResult Result =
		Inventory->TryAddItem(MakeItemComponent(Manifest));
	if (!Result.bSuccess)
	{
		return nullptr;
	}
	const TArray<UNI_InventoryItem*> Items = Inventory->GetAllInventoryItems();
	return Items.Num() > 0 ? Items.Last() : nullptr;
}

bool AddStackableAmmo(UNI_InventoryBaseComponent* Inventory,
	const FGameplayTag& AmmoTag, int32 Count)
{
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(AmmoTag);
	FNI_StackableFragment Stackable;
	Stackable.SetFragmentTag(FragmentTags::StackableFragment);
	Stackable.SetMaxStackSize(99);
	Stackable.SetStackCount(Count);
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(
			Stackable));
	return Inventory->TryAddItem(MakeItemComponent(Manifest)).bSuccess;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemStateInitializationTest,
	"NormalInventory.Inventory.ItemState.Initialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemStateInitializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag ItemTag =
		GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag AmmoTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	TestTrue(TEXT("Test tags are registered"),
		ItemTag.IsValid() && AmmoTag.IsValid());

	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(ItemTag);
	FNI_DurabilityFragment Durability;
	Durability.SetMaxDurability(80.0f);
	FNI_MagazineFragment Magazine;
	Magazine.SetAmmoItemTag(AmmoTag);
	Magazine.SetMagazineCapacity(12);
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(
			Durability));
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_MagazineFragment>(
			Magazine));

	UNI_InventoryItem* Item = Manifest.Manifest(GetTransientPackage());
	TestNotNull(TEXT("Manifest creates an inventory item"), Item);
	if (!Item)
	{
		return false;
	}

	const FNI_DurabilityFragment* RuntimeDurability =
		Item->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
	const FNI_MagazineFragment* RuntimeMagazine =
		Item->GetItemManifest().GetFragment<FNI_MagazineFragment>();
	TestNotNull(TEXT("Durability fragment exists"), RuntimeDurability);
	TestNotNull(TEXT("Magazine fragment exists"), RuntimeMagazine);
	if (RuntimeDurability && RuntimeMagazine)
	{
		TestEqual(TEXT("New durability initializes to max"),
			RuntimeDurability->GetCurrentDurability(), 80.0f);
		TestEqual(TEXT("New magazine initializes empty"),
			RuntimeMagazine->GetRoundsInMagazine(), 0);
		TestTrue(TEXT("Durability receives its standard tag"),
			RuntimeDurability->GetFragmentTag().MatchesTagExact(
				FragmentTags::DurabilityFragment));
		TestTrue(TEXT("Magazine receives its standard tag"),
			RuntimeMagazine->GetFragmentTag().MatchesTagExact(
				FragmentTags::MagazineFragment));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemUseAtomicityTest,
	"NormalInventory.Inventory.ItemState.UseAtomicity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemUseAtomicityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag WeaponTag =
		GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag AmmoTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	UNI_InventoryBaseComponent* Inventory = MakeItemizedInventory();
	UNI_InventoryItem* Weapon = AddManifest(Inventory,
		MakeStatefulManifest(WeaponTag, ENI_DurabilityConsumptionMode::PerUse,
			10.0f, 10.0f, 2.0f, AmmoTag, 1, 1));
	TestNotNull(TEXT("Weapon was added"), Weapon);
	if (!Weapon)
	{
		return false;
	}

	const FNI_ItemUseResult FirstUse =
		Inventory->CommitItemUse(Weapon, true, true);
	TestTrue(TEXT("First item use succeeds"), FirstUse.bSuccess);
	TestEqual(TEXT("One round consumed"), FirstUse.RoundsConsumed, 1);
	TestEqual(TEXT("Per-use durability consumed"),
		FirstUse.DurabilityConsumed, 2.0f);
	TestEqual(TEXT("Magazine is empty"), FirstUse.RemainingRounds, 0);
	TestEqual(TEXT("Durability after first use"),
		FirstUse.RemainingDurability, 8.0f);

	const FNI_ItemUseResult FailedUse =
		Inventory->CommitItemUse(Weapon, true, true);
	TestFalse(TEXT("Use fails when magazine is empty"), FailedUse.bSuccess);
	TestEqual(TEXT("Empty magazine failure is reported"),
		static_cast<uint8>(FailedUse.FailureReason),
		static_cast<uint8>(ENI_ItemStateFailureReason::EmptyMagazine));
	const FNI_DurabilityFragment* Durability =
		Weapon->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
	const FNI_MagazineFragment* Magazine =
		Weapon->GetItemManifest().GetFragment<FNI_MagazineFragment>();
	TestEqual(TEXT("Failed use does not consume durability"),
		Durability ? Durability->GetCurrentDurability() : -1.0f, 8.0f);
	TestEqual(TEXT("Failed use does not alter magazine"),
		Magazine ? Magazine->GetRoundsInMagazine() : -1, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDurabilityOverTimeTest,
	"NormalInventory.Inventory.ItemState.OverTimeDurability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDurabilityOverTimeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag ItemTag =
		GameItems::Tools::WateringCan.GetTag();
	UNI_InventoryBaseComponent* Inventory = MakeItemizedInventory();
	UNI_InventoryItem* Item = AddManifest(Inventory,
		MakeStatefulManifest(ItemTag, ENI_DurabilityConsumptionMode::OverTime,
			10.0f, 10.0f, 2.0f));
	TestNotNull(TEXT("Timed item was added"), Item);
	if (!Item)
	{
		return false;
	}

	const FNI_ItemUseResult Result =
		Inventory->ConsumeItemDurabilityOverTime(Item, 1.5f);
	TestTrue(TEXT("Timed durability consumption succeeds"), Result.bSuccess);
	TestEqual(TEXT("Timed durability loss uses rate times delta"),
		Result.DurabilityConsumed, 3.0f);
	TestEqual(TEXT("Timed durability remaining"),
		Result.RemainingDurability, 7.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemMagazineReloadTest,
	"NormalInventory.Inventory.ItemState.MagazineReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemMagazineReloadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag WeaponTag =
		GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag CorrectAmmoTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag WrongAmmoTag =
		GameItems::Consumables::Potions::Blue::Small.GetTag();
	UNI_InventoryBaseComponent* Inventory = MakeItemizedInventory();
	UNI_InventoryItem* Weapon = AddManifest(Inventory,
		MakeStatefulManifest(WeaponTag, ENI_DurabilityConsumptionMode::PerUse,
			20.0f, 20.0f, 1.0f, CorrectAmmoTag, 6, 1));
	TestTrue(TEXT("Correct reserve ammo was added"),
		AddStackableAmmo(Inventory, CorrectAmmoTag, 4));
	TestTrue(TEXT("Wrong reserve ammo was added"),
		AddStackableAmmo(Inventory, WrongAmmoTag, 2));

	const FNI_ItemReloadResult Result =
		Inventory->ReloadItemMagazine(Weapon, 3);
	TestTrue(TEXT("Reload succeeds"), Result.bSuccess);
	TestEqual(TEXT("Requested rounds loaded"), Result.RoundsLoaded, 3);
	TestEqual(TEXT("Magazine count after reload"), Result.CurrentRounds, 4);
	TestEqual(TEXT("Correct reserve ammo was consumed"),
		Inventory->GetItemCountByTag(CorrectAmmoTag), 1);
	TestEqual(TEXT("Wrong ammo type remains untouched"),
		Inventory->GetItemCountByTag(WrongAmmoTag), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemAutoReloadUseTest,
	"NormalInventory.Inventory.ItemState.AutoReloadUse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemAutoReloadUseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag WeaponTag =
		GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag CorrectAmmoTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	const FGameplayTag WrongAmmoTag =
		GameItems::Consumables::Potions::Blue::Small.GetTag();

	UNI_InventoryBaseComponent* Inventory = MakeItemizedInventory();
	UNI_InventoryItem* Weapon = AddManifest(Inventory,
		MakeStatefulManifest(WeaponTag, ENI_DurabilityConsumptionMode::PerUse,
			20.0f, 20.0f, 1.0f, CorrectAmmoTag, 6, 0));
	TestNotNull(TEXT("Empty weapon was added"), Weapon);
	TestTrue(TEXT("Correct reserve ammo was added"),
		AddStackableAmmo(Inventory, CorrectAmmoTag, 4));

	const FNI_ItemUseWithAutoReloadResult ReloadAttempt =
		Inventory->CommitItemUseWithAutoReload(Weapon);
	TestFalse(TEXT("Empty trigger pull does not fire"),
		ReloadAttempt.UseResult.bSuccess);
	TestTrue(TEXT("Empty trigger pull attempts auto-reload"),
		ReloadAttempt.bAutoReloadAttempted);
	TestTrue(TEXT("Auto-reload succeeds with matching reserve ammo"),
		ReloadAttempt.ReloadResult.bSuccess);
	TestEqual(TEXT("Auto-reload fills from available reserve"),
		ReloadAttempt.ReloadResult.CurrentRounds, 4);
	const FNI_DurabilityFragment* DurabilityAfterReload =
		Weapon->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
	TestEqual(TEXT("Auto-reload does not consume durability"),
		DurabilityAfterReload
			? DurabilityAfterReload->GetCurrentDurability()
			: -1.0f,
		20.0f);

	const FNI_ItemUseWithAutoReloadResult FireAttempt =
		Inventory->CommitItemUseWithAutoReload(Weapon);
	TestTrue(TEXT("Next trigger pull fires"), FireAttempt.UseResult.bSuccess);
	TestFalse(TEXT("Loaded weapon does not auto-reload"),
		FireAttempt.bAutoReloadAttempted);
	TestEqual(TEXT("Successful fire consumes one loaded round"),
		FireAttempt.UseResult.RemainingRounds, 3);
	TestEqual(TEXT("Successful fire consumes durability once"),
		FireAttempt.UseResult.RemainingDurability, 19.0f);

	UNI_InventoryBaseComponent* WrongAmmoInventory = MakeItemizedInventory();
	UNI_InventoryItem* WrongAmmoWeapon = AddManifest(WrongAmmoInventory,
		MakeStatefulManifest(WeaponTag, ENI_DurabilityConsumptionMode::PerUse,
			20.0f, 20.0f, 1.0f, CorrectAmmoTag, 6, 0));
	TestTrue(TEXT("Wrong reserve ammo was added"),
		AddStackableAmmo(WrongAmmoInventory, WrongAmmoTag, 2));
	const FNI_ItemUseWithAutoReloadResult WrongAmmoAttempt =
		WrongAmmoInventory->CommitItemUseWithAutoReload(WrongAmmoWeapon);
	TestFalse(TEXT("Wrong ammo cannot enable firing"),
		WrongAmmoAttempt.UseResult.bSuccess);
	TestTrue(TEXT("Wrong ammo path still attempts reload"),
		WrongAmmoAttempt.bAutoReloadAttempted);
	TestFalse(TEXT("Wrong ammo reload fails"),
		WrongAmmoAttempt.ReloadResult.bSuccess);
	TestTrue(TEXT("Wrong ammo reports no matching reserve"),
		WrongAmmoAttempt.ReloadResult.FailureReason ==
			ENI_ItemStateFailureReason::NoReserveAmmo);
	const FNI_DurabilityFragment* WrongAmmoDurability =
		WrongAmmoWeapon->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
	TestEqual(TEXT("Failed auto-reload preserves durability"),
		WrongAmmoDurability
			? WrongAmmoDurability->GetCurrentDurability()
			: -1.0f,
		20.0f);
	TestEqual(TEXT("Wrong reserve ammo remains untouched"),
		WrongAmmoInventory->GetItemCountByTag(WrongAmmoTag), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemPickupQuantityTest,
	"NormalInventory.Inventory.ItemState.PickupQuantity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemPickupQuantityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UNI_ItemComponent* ItemComponent = NewObject<UNI_ItemComponent>();
	TestEqual(TEXT("Pickup quantity defaults to one"),
		ItemComponent->GetPickupQuantity(), 1);
	ItemComponent->SetPickupQuantity(30);
	TestEqual(TEXT("Pickup quantity accepts configured stacks"),
		ItemComponent->GetPickupQuantity(), 30);
	ItemComponent->SetPickupQuantity(0);
	TestEqual(TEXT("Pickup quantity clamps invalid runtime values"),
		ItemComponent->GetPickupQuantity(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDurabilityRemovalTest,
	"NormalInventory.Inventory.ItemState.DepletedRemoval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDurabilityRemovalTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag ItemTag =
		GameItems::Tools::WateringCan.GetTag();
	UNI_InventoryBaseComponent* Inventory = MakeItemizedInventory();
	UNI_InventoryItem* Item = AddManifest(Inventory,
		MakeStatefulManifest(ItemTag, ENI_DurabilityConsumptionMode::Manual,
			1.0f, 1.0f, 0.0f));
	TestTrue(TEXT("First item is selected by hotbar fallback"),
		Inventory->GetSelectedHotbarItem() == Item);

	const FNI_ItemUseResult Result =
		Inventory->ApplyItemDurabilityLoss(Item, 1.0f);
	TestTrue(TEXT("Depleting durability succeeds"), Result.bSuccess);
	TestTrue(TEXT("Depleted item is reported removed"), Result.bItemRemoved);
	TestFalse(TEXT("Inventory no longer contains depleted item"),
		Inventory->ContainsInventoryItem(Item));
	TestNull(TEXT("Selected hotbar item is cleared"),
		Inventory->GetSelectedHotbarItem());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_StatefulItemStackGuardTest,
	"NormalInventory.Inventory.ItemState.StackGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_StatefulItemStackGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag ItemTag =
		GameItems::Tools::WateringCan.GetTag();
	FNI_ItemManifest Manifest = MakeStatefulManifest(ItemTag,
		ENI_DurabilityConsumptionMode::Manual, 10.0f, 10.0f, 0.0f);
	FNI_StackableFragment Stackable;
	Stackable.SetFragmentTag(FragmentTags::StackableFragment);
	Stackable.SetMaxStackSize(2);
	Stackable.SetStackCount(2);
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(
			Stackable));

	UNI_InventoryBaseComponent* Itemized = MakeItemizedInventory();
	const FNI_InventoryOperationResult StackResult =
		Itemized->TryAddItem(MakeItemComponent(Manifest));
	TestFalse(TEXT("Stateful item cannot use a stack size above one"),
		StackResult.bSuccess);
	TestEqual(TEXT("Single-instance failure is reported"),
		static_cast<uint8>(StackResult.FailureReason),
		static_cast<uint8>(
			ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance));

	UNI_InventoryBaseComponent* Lightweight =
		NewObject<UNI_InventoryBaseComponent>();
	Lightweight->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	FNI_ItemManifest SingleManifest = MakeStatefulManifest(ItemTag,
		ENI_DurabilityConsumptionMode::Manual, 10.0f, 10.0f, 0.0f);
	const FNI_InventoryOperationResult LightweightResult =
		Lightweight->TryAddItem(MakeItemComponent(SingleManifest));
	TestFalse(TEXT("Stateful item cannot enter lightweight storage"),
		LightweightResult.bSuccess);
	TestEqual(TEXT("Itemized requirement is reported"),
		static_cast<uint8>(LightweightResult.FailureReason),
		static_cast<uint8>(
			ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemStateSaveRestoreTest,
	"NormalInventory.Inventory.ItemState.SaveRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemStateSaveRestoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag WeaponTag =
		GameItems::Tools::WateringCan.GetTag();
	const FGameplayTag AmmoTag =
		GameItems::Consumables::Potions::Red::Small.GetTag();
	UNI_InventoryBaseComponent* Source = MakeItemizedInventory();
	Source->SetPersistentInventoryId(FName(TEXT("ItemStateTestInventory")));
	UNI_InventoryItem* Weapon = AddManifest(Source,
		MakeStatefulManifest(WeaponTag, ENI_DurabilityConsumptionMode::PerUse,
			50.0f, 37.0f, 2.0f, AmmoTag, 8, 3));
	TestNotNull(TEXT("Stateful item was added before save"), Weapon);
	if (!Weapon)
	{
		return false;
	}

	const FNI_InventorySaveData SaveData = Source->CaptureInventorySaveData();
	UNI_InventoryBaseComponent* Restored = MakeItemizedInventory();
	Restored->SetPersistentInventoryId(FName(TEXT("ItemStateTestInventory")));
	TestTrue(TEXT("Inventory save data applies"),
		Restored->ApplyInventorySaveData(SaveData));
	UNI_InventoryItem* RestoredWeapon = Restored->GetItemAtSlot(Weapon->GetSlotIndex());
	TestNotNull(TEXT("Stateful item restored"), RestoredWeapon);
	if (RestoredWeapon)
	{
		const FNI_DurabilityFragment* Durability =
			RestoredWeapon->GetItemManifest().GetFragment<FNI_DurabilityFragment>();
		const FNI_MagazineFragment* Magazine =
			RestoredWeapon->GetItemManifest().GetFragment<FNI_MagazineFragment>();
		TestEqual(TEXT("Current durability survives save/restore"),
			Durability ? Durability->GetCurrentDurability() : -1.0f, 37.0f);
		TestEqual(TEXT("Loaded rounds survive save/restore"),
			Magazine ? Magazine->GetRoundsInMagazine() : -1, 3);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDurabilityDisplayTest,
	"NormalInventory.Inventory.ItemState.DurabilityDisplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDurabilityDisplayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FLinearColor DepletedColor(0.90f, 0.06f, 0.03f, 1.0f);
	const FLinearColor FullColor(0.10f, 0.85f, 0.12f, 1.0f);

	const FNI_DurabilityDisplayState MissingState =
		UNI_SlottedItems::ResolveDurabilityDisplayState(
			nullptr, true, DepletedColor, FullColor);
	TestFalse(TEXT("Items without durability hide the bar"),
		MissingState.bShouldDisplay);

	FNI_DurabilityFragment Durability;
	Durability.SetMaxDurability(100.0f);
	Durability.SetCurrentDurability(100.0f);
	const FNI_DurabilityDisplayState FullState =
		UNI_SlottedItems::ResolveDurabilityDisplayState(
			&Durability, true, DepletedColor, FullColor);
	TestEqual(TEXT("Full durability resolves to one"), FullState.Percent, 1.0f);
	TestFalse(TEXT("Full durability is hidden in Minecraft mode"),
		FullState.bShouldDisplay);

	const FNI_DurabilityDisplayState AlwaysVisibleFullState =
		UNI_SlottedItems::ResolveDurabilityDisplayState(
			&Durability, false, DepletedColor, FullColor);
	TestTrue(TEXT("Designer can keep full durability visible"),
		AlwaysVisibleFullState.bShouldDisplay);

	Durability.SetCurrentDurability(50.0f);
	const FNI_DurabilityDisplayState HalfState =
		UNI_SlottedItems::ResolveDurabilityDisplayState(
			&Durability, true, DepletedColor, FullColor);
	TestTrue(TEXT("Damaged durability is visible"), HalfState.bShouldDisplay);
	TestEqual(TEXT("Half durability resolves to one half"),
		HalfState.Percent, 0.5f);
	TestTrue(TEXT("Mid durability blends through yellow"),
		HalfState.FillColor.R > 0.5f && HalfState.FillColor.G > 0.5f);

	Durability.SetCurrentDurability(10.0f);
	const FNI_DurabilityDisplayState CriticalState =
		UNI_SlottedItems::ResolveDurabilityDisplayState(
			&Durability, true, DepletedColor, FullColor);
	TestEqual(TEXT("Critical durability preserves percentage"),
		CriticalState.Percent, 0.1f);
	TestTrue(TEXT("Critical durability shifts toward red"),
		CriticalState.FillColor.R > CriticalState.FillColor.G);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ItemDurabilityLiveRefreshTest,
	"NormalInventory.Inventory.ItemState.DurabilityLiveRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_ItemDurabilityLiveRefreshTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag ItemTag =
		GameItems::Tools::WateringCan.GetTag();
	TestTrue(TEXT("Test item tag is registered"), ItemTag.IsValid());

	UNI_InventoryItem* Item = MakeStatefulManifest(ItemTag,
		ENI_DurabilityConsumptionMode::Manual, 100.0f, 100.0f, 0.0f)
		.Manifest(GetTransientPackage());
	UNI_SlottedItems* Widget = NewObject<UNI_SlottedItems>();
	UProgressBar* ProgressBar = NewObject<UProgressBar>(Widget);
	TestNotNull(TEXT("Stateful item was created"), Item);
	TestNotNull(TEXT("Native slotted-item widget was created"), Widget);
	TestNotNull(TEXT("Durability progress bar was created"), ProgressBar);
	if (!Item || !Widget || !ProgressBar)
	{
		return false;
	}

	Widget->Progress_Durability = ProgressBar;
	Widget->SetInventoryItem(Item);
	TestTrue(TEXT("Full durability begins hidden"),
		ProgressBar->GetVisibility() == ESlateVisibility::Collapsed);

	FNI_ItemManifest DamagedManifest = Item->GetItemManifest();
	FNI_DurabilityFragment* Durability =
		DamagedManifest.GetMutableFragment<FNI_DurabilityFragment>();
	TestNotNull(TEXT("Runtime durability fragment exists"), Durability);
	if (!Durability)
	{
		return false;
	}

	Durability->SetCurrentDurability(50.0f);
	Item->SetItemManifest(DamagedManifest);
	TestTrue(TEXT("Manifest change reveals the bar without opening inventory"),
		ProgressBar->GetVisibility() == ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("Manifest change immediately refreshes percentage"),
		ProgressBar->GetPercent(), 0.5f);

	Widget->SetInventoryItem(nullptr);
	Durability->SetCurrentDurability(25.0f);
	Item->SetItemManifest(DamagedManifest);
	TestTrue(TEXT("Unbound widget ignores later item changes"),
		ProgressBar->GetVisibility() == ESlateVisibility::Collapsed);
	TestEqual(TEXT("Unbound widget keeps its cleared percentage"),
		ProgressBar->GetPercent(), 0.0f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
