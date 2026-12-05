// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Settings/NI_ConfigDataAsset.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Types/NI_InventoryData.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemInstanceId.h"
#include "Types/NI_ItemManifest.h"
#include "UObject/UnrealType.h"

namespace
{
AActor* CreateReviewFixTestActor(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
{
	if (!World) return nullptr;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(
		AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!Actor) return nullptr;

	OutComp = NewObject<UNI_InventoryBaseComponent>(Actor, TEXT("ComprehensiveReviewFixInvComp"));
	if (!OutComp)
	{
		Actor->Destroy();
		return nullptr;
	}
	Actor->AddInstanceComponent(OutComp);
	OutComp->RegisterComponent();
	OutComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	return Actor;
}

UNI_ItemDefinition* CreateUniqueMockDef(
	const FGameplayTag& ItemTag,
	int32 MaxStackSize,
	int32 BuyPrice = 0,
	int32 SellPrice = 0,
	ENI_ItemCategory Category = ENI_ItemCategory::None)
{
	const FName UniqueName = MakeUniqueObjectName(
		GetTransientPackage(), UNI_ItemDefinition::StaticClass(), TEXT("NIReviewFixMockDef"));
	return UNI_ItemDefinition::CreateMockDefinition(
		GetTransientPackage(), UniqueName, ItemTag, MaxStackSize, BuyPrice, SellPrice, Category);
}

FNI_ItemManifest MakePricedStackManifest(
	const FGameplayTag& ItemTag,
	int32 StackCount,
	int32 MaxStackSize,
	int32 BuyPrice,
	int32 SellPrice,
	ENI_ItemCategory Category = ENI_ItemCategory::Craftable)
{
	UNI_ItemDefinition* Def = CreateUniqueMockDef(ItemTag, MaxStackSize, BuyPrice, SellPrice, Category);
	FNI_ItemManifest Manifest = Def->BuildManifest(StackCount);
	Manifest.EnsureValidInstanceId();
	return Manifest;
}

FNI_ItemManifest MakePortableBagManifest(
	int32 BuyPrice,
	int32 SellPrice,
	bool bWithStoredPayload)
{
	UNI_ItemDefinition* Def = CreateUniqueMockDef(
		GameItems::Container.GetTag(), 1, BuyPrice, SellPrice, ENI_ItemCategory::None);
	FNI_ItemManifest Manifest = Def->BuildManifest(1);
	Manifest.EnsureValidInstanceId();

	FNI_ContainerFragment ContainerFrag;
	ContainerFrag.SetSlotCount(4);
	ContainerFrag.SetGridColumns(2);
	if (bWithStoredPayload)
	{
		ContainerFrag.SetStoredInventoryPayload(TEXT("(StorageMode=Itemized)"), true);
	}
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_ContainerFragment>(ContainerFrag));
	return Manifest;
}

class FCompReviewMockEquipmentProvider : public INI_EquipmentProviderInterface
{
public:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

	virtual bool CanEquipItem(
		AActor* TargetActor,
		const FGameplayTag& SlotTag,
		const FNI_ItemManifest& Manifest,
		FGameplayTag& OutFailureTag) const override
	{
		(void)TargetActor;
		(void)Manifest;
		if (SlotTag.MatchesTag(Equipment::Slot::MainHand.GetTag())) return true;
		OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
		return false;
	}

	virtual FNI_EquipmentOperationResult EquipItem(
		AActor* TargetActor,
		const FGameplayTag& SlotTag,
		const FNI_ItemManifest& Manifest) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag)) Result.DisplacedManifest = EquippedSlots[SlotTag];
		EquippedSlots.Add(SlotTag, Manifest);
		Result.bSuccess = true;
		return Result;
	}

	virtual FNI_EquipmentOperationResult UnequipItem(
		AActor* TargetActor,
		const FGameplayTag& SlotTag) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag))
		{
			Result.DisplacedManifest = EquippedSlots[SlotTag];
			EquippedSlots.Remove(SlotTag);
			Result.bSuccess = true;
		}
		return Result;
	}

	virtual bool GetEquippedItemManifest(
		AActor* TargetActor,
		const FGameplayTag& SlotTag,
		FNI_ItemManifest& OutManifest) const override
	{
		(void)TargetActor;
		if (const FNI_ItemManifest* Found = EquippedSlots.Find(SlotTag))
		{
			OutManifest = *Found;
			return true;
		}
		return false;
	}

	virtual void GetAllEquippedSlots(
		AActor* TargetActor,
		TArray<FGameplayTag>& OutSlots) const override
	{
		(void)TargetActor;
		EquippedSlots.GetKeys(OutSlots);
	}
};
} // namespace

// ============================================================================
// 1. P0-01 & P1-40: 商店便携容器打开阻断、非空袋禁售、无限库存商店不回存状态容器
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveShopPortableContainerTest,
	"NormalInventory.ComprehensiveReviewFix.ShopPortableContainerSecurity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveShopPortableContainerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateReviewFixTestActor(World, PlayerComp);
	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateReviewFixTestActor(World, ShopComp);
	if (!TestNotNull(TEXT("PlayerComp"), PlayerComp) || !TestNotNull(TEXT("ShopComp"), ShopComp)) return false;

	PlayerComp->SetInventorySlotCount(6);
	PlayerComp->SetMoney(0);
	ShopComp->SetInventorySlotCount(6);
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);
	ShopComp->SetMaxInteractionDistance(0.0f);
	ShopComp->SetRequireInteractionLineOfSight(false);
	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(
		/*bCanSellToPlayers*/ true,
		/*bCanBuyFromPlayers*/ true,
		/*bHasInfiniteStock*/ true,
		/*bStoresPurchasedItems*/ true,
		/*bRequiresMoneyToBuyFromPlayers*/ false);

	TestTrue(TEXT("Shop bag added to shelf"),
		ShopComp->TryAddItemManifestAtomic(MakePortableBagManifest(100, 50, false)).bSuccess);
	UNI_InventoryItem* ShopBag = ShopComp->GetItemAtSlot(0);
	if (!TestNotNull(TEXT("Shop bag exists at slot 0"), ShopBag)) return false;

	TestTrue(TEXT("Player begins shop interaction"),
		PlayerComp->TryBeginInventoryInteraction(ShopActor));

	// P0-01: 严禁直接打开商店货架上的便携容器
	TestFalse(TEXT("Opening portable container directly on shop shelf must be blocked"),
		PlayerComp->RequestOpenItemContainer(ShopComp, ShopBag->GetItemInstanceId()));

	// P0-01: 玩家携带非空便携容器出售给商店必须被拒绝
	TestTrue(TEXT("Non-empty portable bag added to player"),
		PlayerComp->TryAddItemManifestAtomic(MakePortableBagManifest(100, 50, true)).bSuccess);
	UNI_InventoryItem* PlayerBag = PlayerComp->GetItemAtSlot(0);
	if (!TestNotNull(TEXT("Player bag exists at slot 0"), PlayerBag)) return false;

	TestFalse(TEXT("Non-empty portable bag must report IsItemSellableToShop == false"),
		ShopComp->IsItemSellableToShop(PlayerBag));

	FNI_InventoryTransactionRequest SellReq;
	SellReq.SourceInventory = PlayerComp;
	SellReq.SourceSlotIndex = 0;
	SellReq.TargetInventory = ShopComp;
	SellReq.TargetSlotIndex = INDEX_NONE;
	SellReq.StackCount = 1;

	const FNI_InventoryTransactionResult NonEmptySellRes = PlayerComp->ExecuteInventoryTransaction(SellReq);
	TestFalse(TEXT("Selling non-empty portable container must fail"), NonEmptySellRes.bSuccess);
	TestEqual(TEXT("Non-empty container sale failure reason must be NonSellable"),
		NonEmptySellRes.FailureReason, ENI_InventoryTransactionFailureReason::NonSellable);
	TestNotNull(TEXT("Rejected non-empty container stays in player inventory"), PlayerComp->GetItemAtSlot(0));
	TestEqual(TEXT("Player money unchanged after rejected sale"), PlayerComp->GetMoney(), 0);

	// P1-40: 清空内容后出售成功，但无限库存商店即使开启 StoresPurchasedItems 也不得回存状态容器
	FNI_ItemManifest EmptiedManifest = PlayerBag->GetItemManifest();
	if (FNI_ContainerFragment* MutableBagFrag = EmptiedManifest.GetMutableFragment<FNI_ContainerFragment>())
	{
		MutableBagFrag->SetStoredInventoryPayload(FString(), false);
	}
	TestTrue(TEXT("Updating player bag manifest to empty succeeds"),
		PlayerComp->SetInventoryItemManifest(PlayerBag, EmptiedManifest));
	TestTrue(TEXT("Empty portable bag is sellable to shop"),
		ShopComp->IsItemSellableToShop(PlayerBag));

	const int32 ShopItemCountBefore = ShopComp->GetAllInventoryItems().Num();
	const FNI_InventoryTransactionResult EmptySellRes = PlayerComp->ExecuteInventoryTransaction(SellReq);
	TestTrue(TEXT("Selling emptied portable container succeeds"), EmptySellRes.bSuccess);
	TestEqual(TEXT("Player receives sell price"), PlayerComp->GetMoney(), 50);
	TestNull(TEXT("Sold bag removed from player inventory"), PlayerComp->GetItemAtSlot(0));
	TestEqual(TEXT("Infinite-stock shop must not store sold stateful container onto shelf"),
		ShopComp->GetAllInventoryItems().Num(), ShopItemCountBefore);

	return true;
}

// ============================================================================
// 2. P0-02 & P0-03: 外部箱子便携袋打开拦截 + ContainerFragment 单实例堆叠不变量
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveExternalPortableAndSingleStackTest,
	"NormalInventory.ComprehensiveReviewFix.ExternalPortableAndSingleStack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveExternalPortableAndSingleStackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// P0-03: FNI_ContainerFragment 静态契约与 BuildManifest 强制 MaxStackSize == 1
	FNI_ContainerFragment ContainerFrag;
	TestTrue(TEXT("ContainerFragment must require single instance stack"),
		ContainerFrag.RequiresSingleInstanceStack());
	TestTrue(TEXT("ContainerFragment must report mutable instance state"),
		ContainerFrag.HasMutableInstanceState());

	UNI_ItemDefinition* BagDef = CreateUniqueMockDef(
		GameItems::Container.GetTag(), /*MaxStackSize*/ 10, 0, 0, ENI_ItemCategory::None);
	FArrayProperty* DefaultFragsProp = FindFProperty<FArrayProperty>(
		UNI_ItemDefinition::StaticClass(), TEXT("DefaultFragments"));
	if (!TestNotNull(TEXT("DefaultFragments UProperty must exist"), DefaultFragsProp)) return false;

	FScriptArrayHelper DefFragHelper(DefaultFragsProp, DefaultFragsProp->ContainerPtrToValuePtr<void>(BagDef));
	const int32 FragIdx = DefFragHelper.AddValue();
	reinterpret_cast<TInstancedStruct<FNI_ItemFragment>*>(DefFragHelper.GetRawPtr(FragIdx))
		->InitializeAs<FNI_ContainerFragment>(ContainerFrag);

	TestEqual(TEXT("ItemDefinition with ContainerFragment clamps GetMaxStackSize to 1"),
		BagDef->GetMaxStackSize(), 1);

	const FNI_ItemManifest BuiltBagManifest = BagDef->BuildManifest(5);
	TestTrue(TEXT("Built container manifest requires single instance stack"),
		BuiltBagManifest.RequiresSingleInstanceStack());
	TestEqual(TEXT("Built container manifest clamps stack count to 1"),
		BuiltBagManifest.GetTotalStackCount(), 1);
	if (const FNI_StackableFragment* StackFrag = BuiltBagManifest.GetFragment<FNI_StackableFragment>())
	{
		TestEqual(TEXT("Built container stackable fragment MaxStackSize clamped to 1"),
			StackFrag->GetMaxStackSize(), 1);
		TestEqual(TEXT("Built container stackable fragment StackCount clamped to 1"),
			StackFrag->GetStackCount(), 1);
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateReviewFixTestActor(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateReviewFixTestActor(World, ChestComp);
	if (!TestNotNull(TEXT("PlayerComp"), PlayerComp) || !TestNotNull(TEXT("ChestComp"), ChestComp)) return false;

	// P0-03: 构造恶意堆叠容器（StackCount=2, MaxStackSize=2）必须被入库守卫拒绝
	FNI_ItemManifest ForgedStackedBag = MakePortableBagManifest(0, 0, false);
	FNI_StackableFragment ForgedStack;
	ForgedStack.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	ForgedStack.SetMaxStackSize(2);
	ForgedStack.SetStackCount(2);
	ForgedStackedBag.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(ForgedStack));

	const FNI_InventoryOperationResult StackedBagRes = PlayerComp->TryAddItemManifestAtomic(ForgedStackedBag);
	TestFalse(TEXT("Stacked portable container must be rejected"), StackedBagRes.bSuccess);
	TestEqual(TEXT("Stacked container failure reason must be StatefulItemMustBeSingleInstance"),
		static_cast<uint8>(StackedBagRes.FailureReason),
		static_cast<uint8>(ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance));

	// P0-03: Lightweight 存储必须拒绝有状态便携容器
	UNI_InventoryBaseComponent* LightweightComp = NewObject<UNI_InventoryBaseComponent>();
	LightweightComp->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	const FNI_InventoryOperationResult LightRes =
		LightweightComp->TryAddItemManifestAtomic(MakePortableBagManifest(0, 0, false));
	TestFalse(TEXT("Lightweight inventory must reject stateful portable container"), LightRes.bSuccess);
	TestEqual(TEXT("Lightweight container failure reason must be StatefulItemRequiresItemized"),
		static_cast<uint8>(LightRes.FailureReason),
		static_cast<uint8>(ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized));

	// P0-02: 外部共享箱子中的便携容器禁止直接打开
	ChestComp->SetAllowExternalInteraction(true);
	ChestComp->SetInteractionPermissions(true, true, true);
	ChestComp->SetMaxInteractionDistance(0.0f);
	ChestComp->SetRequireInteractionLineOfSight(false);
	TestTrue(TEXT("Chest accepts single portable bag"),
		ChestComp->TryAddItemManifestAtomic(MakePortableBagManifest(0, 0, false)).bSuccess);
	UNI_InventoryItem* ChestBag = ChestComp->GetItemAtSlot(0);
	if (!TestNotNull(TEXT("Chest bag exists"), ChestBag)) return false;

	TestTrue(TEXT("Player interacts with chest"), PlayerComp->TryBeginInventoryInteraction(ChestActor));
	TestFalse(TEXT("Opening portable bag inside external chest must be blocked"),
		PlayerComp->RequestOpenItemContainer(ChestComp, ChestBag->GetItemInstanceId()));

	return true;
}

// ============================================================================
// 3. P0-04 & P0-05: CloseInventoryMenu 空 ViewerInventory 安全 + Save 容错空条目防死循环
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveCloseMenuNullViewerAndSaveNullEntryTest,
	"NormalInventory.ComprehensiveReviewFix.CloseMenuAndSaveNullEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveCloseMenuNullViewerAndSaveNullEntryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	// P0-04: PlayerController 上无 AutoResolveTarget 库存时关闭菜单不得空指针解引用崩溃
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	UNI_InventoryBaseComponent* NonAutoInv = NewObject<UNI_InventoryBaseComponent>(PC, TEXT("NonAutoResolveInv"));
	PC->AddInstanceComponent(NonAutoInv);
	NonAutoInv->RegisterComponent();
	NonAutoInv->SetAutoResolveTarget(false);

	TestNull(TEXT("ResolveAutoResolveTargetFor must return nullptr when all PC inventories opt out"),
		UNI_InventoryStatics::ResolveAutoResolveTargetFor(PC));

	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateReviewFixTestActor(World, ChestComp);
	if (!TestNotNull(TEXT("ChestComp"), ChestComp)) return false;

	ChestComp->OpenInventoryMenuForViewer(PC);
	ChestComp->CloseInventoryMenuForViewer();
	NonAutoInv->CloseInventoryMenuForViewer();
	TestFalse(TEXT("Chest menu is closed safely without ViewerInventory"), ChestComp->IsMenuOpen());
	TestFalse(TEXT("Non-auto inventory menu is closed safely"), NonAutoInv->IsMenuOpen());

	// P0-05: InventoryList 含空指针脏条目时 ApplyInventorySaveData 不得死循环并能正确恢复存档
	UNI_InventoryBaseComponent* SaveComp = nullptr;
	AActor* SaveActor = CreateReviewFixTestActor(World, SaveComp);
	if (!TestNotNull(TEXT("SaveComp"), SaveComp)) return false;
	(void)SaveActor;

	SaveComp->SetPersistentInventoryId(FName(TEXT("P0_05_NullEntrySaveInv")));
	SaveComp->SetInventorySlotCount(5);
	TestTrue(TEXT("Seed item added before capture"),
		SaveComp->TryAddItemManifestAtomic(
			MakePricedStackManifest(GameItems::Materials::Seed.GetTag(), 3, 20, 10, 5)).bSuccess);
	const FNI_InventorySaveData CapturedSave = SaveComp->CaptureInventorySaveData();

	FStructProperty* ListProp = FindFProperty<FStructProperty>(
		UNI_InventoryBaseComponent::StaticClass(), TEXT("InventoryList"));
	FArrayProperty* EntriesProp = FindFProperty<FArrayProperty>(
		FNI_InventoryFastArray::StaticStruct(), TEXT("Entries"));
	if (!TestNotNull(TEXT("InventoryList property"), ListProp) ||
		!TestNotNull(TEXT("Entries property"), EntriesProp))
	{
		return false;
	}

	void* ListPtr = ListProp->ContainerPtrToValuePtr<void>(SaveComp);
	FScriptArrayHelper EntriesHelper(EntriesProp, EntriesProp->ContainerPtrToValuePtr<void>(ListPtr));
	EntriesHelper.AddValue(); // 注入 Item == nullptr 的无效条目

	TestTrue(TEXT("ApplyInventorySaveData completes cleanly despite null InventoryList entry"),
		SaveComp->ApplyInventorySaveData(CapturedSave));
	TestEqual(TEXT("Restored inventory contains exactly 1 valid item"),
		SaveComp->GetAllInventoryItems().Num(), 1);
	UNI_InventoryItem* RestoredSeed = SaveComp->GetItemAtSlot(0);
	if (TestNotNull(TEXT("Restored item at slot 0"), RestoredSeed))
	{
		TestEqual(TEXT("Restored seed stack count"), RestoredSeed->GetTotalStackCount(), 3);
	}

	return true;
}

// ============================================================================
// 4. P0-06: FNI_ItemManifest::Manifest 与 FNI_ConsumableFragment 容错空 InstancedStruct
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveInvalidInstancedStructSafetyTest,
	"NormalInventory.ComprehensiveReviewFix.InvalidInstancedStructSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveInvalidInstancedStructSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1) FNI_ItemManifest 含空 TInstancedStruct<FNI_ItemFragment> 时 Manifest() 与工具方法不得崩溃
	FNI_ItemManifest Manifest;
	Manifest.SetItemTypeTag(GameItems::Consumables::Potions::Red::Small.GetTag());
	Manifest.SetItemCategory(ENI_ItemCategory::Consumable);
	Manifest.GetFragmentsMutable().AddDefaulted(); // 空/无效 InstancedStruct

	FNI_StackableFragment StackFrag;
	StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
	StackFrag.SetMaxStackSize(10);
	StackFrag.SetStackCount(3);
	Manifest.GetFragmentsMutable().Add(
		TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));

	UNI_InventoryItem* ManifestedItem = Manifest.Manifest(GetTransientPackage());
	if (!TestNotNull(TEXT("Manifest with empty InstancedStruct produces valid item"), ManifestedItem)) return false;
	TestEqual(TEXT("Manifested item preserves tag"),
		ManifestedItem->GetItemTypeTag(), GameItems::Consumables::Potions::Red::Small.GetTag());
	TestEqual(TEXT("Manifested item preserves stack count"), ManifestedItem->GetTotalStackCount(), 3);
	Manifest.AssimilateInventoryFragments(nullptr);
	(void)Manifest.BuildStackCompatibilityKey();
	TestFalse(TEXT("Non-stateful manifest does not require single instance stack"),
		Manifest.RequiresSingleInstanceStack());

	// 2) FNI_ConsumableFragment 含空 TInstancedStruct<FNI_ConsumeModifier> 时全路径容错不崩溃
	FNI_ConsumableFragment ConsumableFrag;
	FArrayProperty* ModifiersProp = FindFProperty<FArrayProperty>(
		FNI_ConsumableFragment::StaticStruct(), TEXT("ConsumeModifiers"));
	if (!TestNotNull(TEXT("ConsumeModifiers UProperty must exist"), ModifiersProp)) return false;

	FScriptArrayHelper ModHelper(ModifiersProp, ModifiersProp->ContainerPtrToValuePtr<void>(&ConsumableFrag));
	ModHelper.AddValue(); // 索引 0：空/无效 TInstancedStruct<FNI_ConsumeModifier>

	FNI_GameplayEventConsumeModifier HealEventMod;
	HealEventMod.EventTag = GameplayEvent::Potion::Heal.GetTag();
	HealEventMod.EventMagnitude = 25.0f;
	const int32 ValidModIdx = ModHelper.AddValue();
	reinterpret_cast<TInstancedStruct<FNI_ConsumeModifier>*>(ModHelper.GetRawPtr(ValidModIdx))
		->InitializeAs<FNI_GameplayEventConsumeModifier>(HealEventMod);

	FNI_ConsumableFragment ConsumableCopy = ConsumableFrag;
	ConsumableFrag.Manifest();
	ConsumableFrag.Assimilate(nullptr);
	(void)ConsumableFrag.CanConsume(nullptr);
	(void)ConsumableFrag.OnConsume(nullptr);
	const uint32 HashA = ConsumableFrag.ComputeStackStateHash();
	const uint32 HashB = ConsumableCopy.ComputeStackStateHash();
	TestEqual(TEXT("Consumable fragments with identical modifiers hash identically"), HashA, HashB);
	TestTrue(TEXT("Consumable fragment stack compatibility tolerates empty modifier entries"),
		ConsumableFrag.IsStackCompatible(&ConsumableCopy));

	return true;
}

// ============================================================================
// 5. P1-01 & P1-08: 客户端 Buy/Sell 不阻断 RPC + Shop QuickTransfer + 买不起返回 false
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveClientShopRpcAndQuickBuyTest,
	"NormalInventory.ComprehensiveReviewFix.ClientShopRpcAndQuickBuy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveClientShopRpcAndQuickBuyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* PlayerPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PlayerPawn"), PlayerPawn)) return false;
	PC->Possess(PlayerPawn);
	PlayerPawn->SetOwner(PC);

	UNI_InventoryBaseComponent* PlayerComp = NewObject<UNI_InventoryBaseComponent>(PlayerPawn, TEXT("P1_01_PlayerInv"));
	PlayerPawn->AddInstanceComponent(PlayerComp);
	PlayerComp->RegisterComponent();
	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	PlayerComp->SetInventorySlotCount(8);
	PlayerComp->SetPersistentInventoryId(FName(TEXT("P1_01_PlayerInvId")));
	PlayerComp->SetMoney(500);

	UNI_InventoryBaseComponent* ShopComp = nullptr;
	AActor* ShopActor = CreateReviewFixTestActor(World, ShopComp);
	if (!TestNotNull(TEXT("ShopComp"), ShopComp)) return false;
	ShopComp->SetInventorySlotCount(8);
	ShopComp->SetPersistentInventoryId(FName(TEXT("P1_01_ShopInvId")));
	ShopComp->SetAllowExternalInteraction(true);
	ShopComp->SetInteractionPermissions(true, true, true);
	ShopComp->SetMaxInteractionDistance(0.0f);
	ShopComp->SetRequireInteractionLineOfSight(false);
	ShopComp->SetShopInventoryEnabled(true);
	ShopComp->SetShopRules(true, true, true, false, false);

	const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
	TestTrue(TEXT("Shop seeded with 5 priced seeds"),
		ShopComp->TryAddItemManifestAtomic(MakePricedStackManifest(SeedTag, 5, 20, 50, 20)).bSuccess);
	TestTrue(TEXT("Player seeded with 2 priced seeds"),
		PlayerComp->TryAddItemManifestAtomic(MakePricedStackManifest(SeedTag, 2, 20, 50, 20)).bSuccess);

	UNI_InventoryItem* ShopItem = ShopComp->GetItemAtSlot(0);
	UNI_InventoryItem* PlayerItem = PlayerComp->GetItemAtSlot(0);
	if (!TestNotNull(TEXT("ShopItem"), ShopItem) || !TestNotNull(TEXT("PlayerItem"), PlayerItem)) return false;

	TestTrue(TEXT("Player begins shop interaction"), PlayerComp->TryBeginInventoryInteraction(ShopActor));

	// P1-01: 非权威客户端提交 Buy / Sell 命令必须放行发包且不产生无效本地槽位预测覆盖
	PlayerPawn->SetRole(ROLE_AutonomousProxy);
	TestFalse(TEXT("PlayerPawn is non-authority client"), PlayerPawn->HasAuthority());

	FNI_InventoryCommand ClientBuyCmd;
	ClientBuyCmd.CommandType = ENI_InventoryCommandType::Buy;
	ClientBuyCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	ClientBuyCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	ClientBuyCmd.SourceInventoryId = FName(TEXT("P1_01_ShopInvId"));
	ClientBuyCmd.TargetInventoryId = FName(TEXT("P1_01_PlayerInvId"));
	ClientBuyCmd.TargetInventory = PlayerComp;
	ClientBuyCmd.SourceSlotIndex = 0;
	ClientBuyCmd.TargetSlotIndex = 1;
	ClientBuyCmd.Quantity = 1;
	ClientBuyCmd.TargetInstanceId = ShopItem->GetItemInstanceId();

	TestTrue(TEXT("Client SubmitInventoryCommand(Buy) must not be blocked by prediction layer"),
		PlayerComp->SubmitInventoryCommand(ClientBuyCmd));
	TestEqual(TEXT("Client Buy skips fake slot prediction entries"),
		PlayerComp->GetPendingPredictionsCount(), 0);

	FNI_InventoryCommand ClientSellCmd;
	ClientSellCmd.CommandType = ENI_InventoryCommandType::Sell;
	ClientSellCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	ClientSellCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	ClientSellCmd.SourceInventoryId = FName(TEXT("P1_01_PlayerInvId"));
	ClientSellCmd.TargetInventoryId = FName(TEXT("P1_01_ShopInvId"));
	ClientSellCmd.TargetInventory = ShopComp;
	ClientSellCmd.SourceSlotIndex = 0;
	ClientSellCmd.TargetSlotIndex = INDEX_NONE;
	ClientSellCmd.Quantity = 1;
	ClientSellCmd.TargetInstanceId = PlayerItem->GetItemInstanceId();

	TestTrue(TEXT("Client SubmitInventoryCommand(Sell) must not be blocked by prediction layer"),
		PlayerComp->SubmitInventoryCommand(ClientSellCmd));
	TestEqual(TEXT("Client Sell skips fake slot prediction entries"),
		PlayerComp->GetPendingPredictionsCount(), 0);

	// 恢复服务端权威，验证 P1-01 Shop QuickTransfer 与 P1-08 0 件买不起返回 false
	PlayerPawn->SetRole(ROLE_Authority);

	FNI_InventoryCommand QuickBuyCmd;
	QuickBuyCmd.CommandType = ENI_InventoryCommandType::QuickTransfer;
	QuickBuyCmd.SourceSide = ENI_InventoryInteractionSide::Target;
	QuickBuyCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	QuickBuyCmd.SourceInventoryId = FName(TEXT("P1_01_ShopInvId"));
	QuickBuyCmd.TargetInventoryId = FName(TEXT("P1_01_PlayerInvId"));
	QuickBuyCmd.TargetInventory = PlayerComp;
	QuickBuyCmd.SourceSlotIndex = 0;
	QuickBuyCmd.Quantity = 5;
	QuickBuyCmd.TargetInstanceId = ShopItem->GetItemInstanceId();

	const FNI_InventoryTransactionResult QuickBuyRes = PlayerComp->ExecuteInventoryCommand(QuickBuyCmd);
	TestTrue(TEXT("ExecuteInventoryCommand supports Shop QuickTransfer Buy"), QuickBuyRes.bSuccess);
	TestEqual(TEXT("QuickBuy transaction type is Buy"),
		static_cast<uint8>(QuickBuyRes.TransactionType),
		static_cast<uint8>(ENI_InventoryTransactionType::Buy));
	TestEqual(TEXT("QuickBuy purchased 5 seeds"), QuickBuyRes.ChangedStackCount, 5);
	TestEqual(TEXT("Player money deducted by 250"), PlayerComp->GetMoney(), 250);

	FNI_InventoryCommand QuickSellCmd;
	QuickSellCmd.CommandType = ENI_InventoryCommandType::QuickTransfer;
	QuickSellCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	QuickSellCmd.TargetSide = ENI_InventoryInteractionSide::Target;
	QuickSellCmd.SourceInventoryId = FName(TEXT("P1_01_PlayerInvId"));
	QuickSellCmd.TargetInventoryId = FName(TEXT("P1_01_ShopInvId"));
	QuickSellCmd.TargetInventory = ShopComp;
	QuickSellCmd.SourceSlotIndex = 0;
	QuickSellCmd.Quantity = 7;

	const FNI_InventoryTransactionResult QuickSellRes = PlayerComp->ExecuteInventoryCommand(QuickSellCmd);
	TestTrue(TEXT("ExecuteInventoryCommand supports Shop QuickTransfer Sell"), QuickSellRes.bSuccess);
	TestEqual(TEXT("QuickSell transaction type is Sell"),
		static_cast<uint8>(QuickSellRes.TransactionType),
		static_cast<uint8>(ENI_InventoryTransactionType::Sell));
	TestTrue(TEXT("QuickSell increased player money"), PlayerComp->GetMoney() > 250);

	// P1-08: 余额不足以购买 1 件时，QuickTransfer 必须返回 false 且 FailureReason == InsufficientFunds
	PlayerComp->SetMoney(5);
	const int32 SeedsBefore = PlayerComp->GetItemCountByTag(SeedTag);
	const FNI_InventoryTransactionResult UnaffordableRes = PlayerComp->ExecuteInventoryCommand(QuickBuyCmd);
	TestFalse(TEXT("Unaffordable 0-item QuickBuy must return false"), UnaffordableRes.bSuccess);
	TestEqual(TEXT("Unaffordable QuickBuy failure reason must be InsufficientFunds"),
		UnaffordableRes.FailureReason, ENI_InventoryTransactionFailureReason::InsufficientFunds);
	TestEqual(TEXT("Unaffordable QuickBuy changed count must be 0"), UnaffordableRes.ChangedStackCount, 0);
	TestEqual(TEXT("Player money unchanged on unaffordable QuickBuy"), PlayerComp->GetMoney(), 5);
	TestEqual(TEXT("Player received 0 items on unaffordable QuickBuy"),
		PlayerComp->GetItemCountByTag(SeedTag), SeedsBefore);

	return true;
}

// ============================================================================
// 6. P1-10, P1-11, P1-12: 堆叠倍率不二次缩放 + 排序严格弱序与过滤合规 + 读档清装备且版本号单调
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveStackScaleSortAndSaveInvariantsTest,
	"NormalInventory.ComprehensiveReviewFix.StackScaleSortAndSaveInvariants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveStackScaleSortAndSaveInvariantsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ON_SCOPE_EXIT
	{
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	};

	// P1-10: GlobalMaxStackSizeScale = 2.0f 不得在 BuildManifest 与 GetMaxStackSize 之间二次叠乘
	{
		FNI_FeatureConfig ScaleCfg;
		ScaleCfg.StorageAndOrganization.GlobalMaxStackSizeScale = 2.0f;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(ScaleCfg);

		UNI_ItemDefinition* StackDef = CreateUniqueMockDef(
			GameItems::Materials::Seed.GetTag(), /*MaxStackSize*/ 10, 0, 0, ENI_ItemCategory::Craftable);
		TestEqual(TEXT("Base max stack size remains 10"), StackDef->GetBaseMaxStackSize(), 10);
		TestEqual(TEXT("Scaled Definition GetMaxStackSize is 20"), StackDef->GetMaxStackSize(), 20);

		FNI_ItemManifest BuiltManifest = StackDef->BuildManifest(1);
		const FNI_StackableFragment* StackFrag = BuiltManifest.GetFragment<FNI_StackableFragment>();
		if (TestNotNull(TEXT("Built manifest has StackableFragment"), StackFrag))
		{
			TestEqual(TEXT("StackableFragment stores unscaled base 10"), StackFrag->GetBaseMaxStackSize(), 10);
			TestEqual(TEXT("StackableFragment GetMaxStackSize is 20 (not double-scaled 40)"),
				StackFrag->GetMaxStackSize(), 20);
		}

		UNI_InventoryItem* Manifested = BuiltManifest.Manifest(GetTransientPackage());
		if (TestNotNull(TEXT("Manifested item exists"), Manifested))
		{
			TestEqual(TEXT("Manifested item GetMaxStackSize is 20 (not double-scaled 40)"),
				Manifested->GetMaxStackSize(), 20);
		}
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	// P1-11: 严格弱序排序比较器（同 Tag/同耐久不同 GUID）+ 排序落槽满足 SlotFilterRule
	{
		UNI_InventoryBaseComponent* SortComp = nullptr;
		AActor* SortActor = CreateReviewFixTestActor(World, SortComp);
		if (!TestNotNull(TEXT("SortComp"), SortComp)) return false;
		(void)SortActor;

		SortComp->SetInventorySlotCount(6);

		FNI_SlotFilterRule Slot0ToolOnly;
		Slot0ToolOnly.StartSlotIndex = 0;
		Slot0ToolOnly.EndSlotIndex = 0;
		Slot0ToolOnly.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
		SortComp->AddSlotFilterRule(Slot0ToolOnly);

		FNI_SlotFilterRule Slot1MatOnly;
		Slot1MatOnly.StartSlotIndex = 1;
		Slot1MatOnly.EndSlotIndex = 1;
		Slot1MatOnly.AllowedItemTags.AddTag(GameItems::Materials::Category.GetTag());
		SortComp->AddSlotFilterRule(Slot1MatOnly);

		auto MakeToolWithEqualDurability = []() -> FNI_ItemManifest
		{
			FNI_ItemManifest M;
			M.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
			M.SetItemCategory(ENI_ItemCategory::None);
			M.EnsureValidInstanceId();
			FNI_DurabilityFragment Dur;
			Dur.SetMaxDurability(100.0f);
			Dur.SetCurrentDurability(50.0f);
			M.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(Dur));
			return M;
		};

		TestTrue(TEXT("Add tool 1"), SortComp->TryAddItemManifestAtomic(MakeToolWithEqualDurability()).bSuccess);
		TestTrue(TEXT("Add tool 2"), SortComp->TryAddItemManifestAtomic(MakeToolWithEqualDurability()).bSuccess);
		TestTrue(TEXT("Add seed stack"),
			SortComp->TryAddItemManifestAtomic(
				MakePricedStackManifest(GameItems::Materials::Seed.GetTag(), 4, 20, 0, 0)).bSuccess);
		TestTrue(TEXT("Add potion stack"),
			SortComp->TryAddItemManifestAtomic(
				MakePricedStackManifest(
					GameItems::Consumables::Potions::Red::Small.GetTag(), 2, 20, 0, 0, ENI_ItemCategory::Consumable)).bSuccess);

		const int32 TotalItemsBefore = SortComp->GetAllInventoryItems().Num();
		const ENI_InventorySortRule RulesToVerify[] = {
			ENI_InventorySortRule::CategoryThenTag,
			ENI_InventorySortRule::TagAlphabetical,
			ENI_InventorySortRule::QualityDescending,
			ENI_InventorySortRule::StackCountDesc
		};

		for (const ENI_InventorySortRule Rule : RulesToVerify)
		{
			TestTrue(TEXT("ExecuteSortInventory succeeds"), SortComp->ExecuteSortInventory(Rule, true));
			TestEqual(TEXT("Sort preserves item count"), SortComp->GetAllInventoryItems().Num(), TotalItemsBefore);
			for (int32 SlotIdx = 0; SlotIdx < SortComp->GetInventorySlotCount(); ++SlotIdx)
			{
				if (const UNI_InventoryItem* Item = SortComp->GetItemAtSlot(SlotIdx); IsValid(Item))
				{
					TestTrue(TEXT("Sorted placement must satisfy CanSlotAcceptManifest"),
						SortComp->CanSlotAcceptManifest(SlotIdx, Item->GetItemManifest()));
				}
			}
		}
	}

	// P1-12: ApplyInventorySaveData 先卸载当前装备杜绝装备复制，且 ServerRevision 严格单调递增
	{
		UNI_InventoryBaseComponent* SaveComp = nullptr;
		AActor* SaveActor = CreateReviewFixTestActor(World, SaveComp);
		if (!TestNotNull(TEXT("SaveComp"), SaveComp)) return false;

		FCompReviewMockEquipmentProvider MockEquip;
		SaveComp->SetOverrideEquipmentProvider(&MockEquip);
		ON_SCOPE_EXIT { SaveComp->SetOverrideEquipmentProvider(nullptr); };

		FNI_ItemManifest WeaponManifest;
		WeaponManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
		WeaponManifest.EnsureValidInstanceId();
		MockEquip.EquipItem(SaveActor, Equipment::Slot::MainHand.GetTag(), WeaponManifest);

		FNI_ItemManifest EquippedBefore;
		TestTrue(TEXT("Weapon equipped before load"),
			MockEquip.GetEquippedItemManifest(SaveActor, Equipment::Slot::MainHand.GetTag(), EquippedBefore));

		for (int32 Step = 0; Step < 10; ++Step)
		{
			SaveComp->IncrementServerRevision();
		}
		const int64 RevisionBeforeLoad = SaveComp->GetServerRevision();
		TestTrue(TEXT("Revision advanced before loading older save"), RevisionBeforeLoad >= 10);

		FNI_InventorySaveData OlderSave;
		OlderSave.StorageMode = ENI_InventoryStorageMode::Itemized;
		OlderSave.InventorySlotCount = 10;
		OlderSave.ServerRevision = 1;

		TestTrue(TEXT("Applying older save succeeds"), SaveComp->ApplyInventorySaveData(OlderSave));

		FNI_ItemManifest EquippedAfter;
		TestFalse(TEXT("Active equipment must be unequipped when loading save without equipped gear"),
			MockEquip.GetEquippedItemManifest(SaveActor, Equipment::Slot::MainHand.GetTag(), EquippedAfter));
		TestTrue(TEXT("ServerRevision must monotonically advance past pre-load revision"),
			SaveComp->GetServerRevision() > RevisionBeforeLoad);
	}

	return true;
}

// ============================================================================
// 7. P1-39 (NEW-P1-1) & P1-41 (XC-1): 堆叠 RepNotify 幂等性 + Equip 校验 TargetInstanceId
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_ComprehensiveRepCountIdempotencyAndEquipIdTest,
	"NormalInventory.ComprehensiveReviewFix.RepCountIdempotencyAndEquipId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_ComprehensiveRepCountIdempotencyAndEquipIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	// P1-39 (NEW-P1-1): HandleReplicatedItemManifestChanged 后紧跟 HandleReplicatedItemStackCountChanged 不得二次扣减归零
	{
		UNI_InventoryBaseComponent* Comp = nullptr;
		AActor* Actor = CreateReviewFixTestActor(World, Comp);
		if (!TestNotNull(TEXT("Comp"), Comp)) return false;
		(void)Actor;

		const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
		TestTrue(TEXT("Add 2 seeds"),
			Comp->TryAddItemManifestAtomic(MakePricedStackManifest(SeedTag, 2, 20, 0, 0)).bSuccess);
		UNI_InventoryItem* SeedItem = Comp->GetItemAtSlot(0);
		if (!TestNotNull(TEXT("SeedItem exists"), SeedItem)) return false;

		TestEqual(TEXT("Initial count is 2"), Comp->GetItemCountByTag(SeedTag), 2);

		// 修改 TotalStackCount 为 1（且不污染 ItemManifest 内嵌 StackCount，由 Snapshot 同步）
		SeedItem->SetTotalStackCount(1);
		if (const FNI_StackableFragment* InnerStack = SeedItem->GetItemManifest().GetFragment<FNI_StackableFragment>())
		{
			TestEqual(TEXT("SetTotalStackCount does not dirty inner ItemManifest stack count"),
				InnerStack->GetStackCount(), 2);
		}
		TestEqual(TEXT("Snapshot manifest reflects authoritative TotalStackCount 1"),
			SeedItem->GetItemManifestSnapshotWithStackCount().GetTotalStackCount(), 1);

		// 模拟 UE 同一帧先回调 OnRep_ItemManifest 再回调 OnRep_TotalStackCount(Old=2)
		Comp->HandleReplicatedItemManifestChanged(SeedItem);
		Comp->HandleReplicatedItemStackCountChanged(SeedItem, 2);
		Comp->HandleReplicatedItemStackCountChanged(SeedItem, 2);
		TestEqual(TEXT("Idempotent replicated stack handler keeps count at 1 (not 0)"),
			Comp->GetItemCountByTag(SeedTag), 1);
	}

	// P1-41 (XC-1): ExecuteInventoryCommand::Equip 必须拒绝 TargetInstanceId 不匹配的命令
	{
		UNI_InventoryBaseComponent* EquipComp = nullptr;
		AActor* EquipActor = CreateReviewFixTestActor(World, EquipComp);
		if (!TestNotNull(TEXT("EquipComp"), EquipComp)) return false;

		FCompReviewMockEquipmentProvider MockEquip;
		EquipComp->SetOverrideEquipmentProvider(&MockEquip);
		ON_SCOPE_EXIT { EquipComp->SetOverrideEquipmentProvider(nullptr); };

		FNI_ItemManifest ToolManifest;
		ToolManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
		ToolManifest.SetItemCategory(ENI_ItemCategory::None);
		ToolManifest.EnsureValidInstanceId();
		TestTrue(TEXT("Tool added to slot 0"), EquipComp->TryAddItemManifestAtomic(ToolManifest).bSuccess);

		UNI_InventoryItem* ToolItem = EquipComp->GetItemAtSlot(0);
		if (!TestNotNull(TEXT("ToolItem at slot 0"), ToolItem)) return false;

		FNI_InventoryCommand EquipCmd;
		EquipCmd.CommandType = ENI_InventoryCommandType::Equip;
		EquipCmd.SourceSlotIndex = 0;
		EquipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
		EquipCmd.TargetInstanceId = FNI_ItemInstanceId::GenerateNew(); // 故意伪造/不匹配

		const FNI_InventoryTransactionResult MismatchRes = EquipComp->ExecuteInventoryCommand(EquipCmd);
		TestFalse(TEXT("Equip with mismatched TargetInstanceId must be rejected"), MismatchRes.bSuccess);
		TestEqual(TEXT("Mismatched Equip failure reason must be StaleClientView"),
			MismatchRes.FailureReason, ENI_InventoryTransactionFailureReason::StaleClientView);
		TestTrue(TEXT("Rejected Equip leaves item in slot 0"), EquipComp->GetItemAtSlot(0) == ToolItem);

		FNI_ItemManifest EquippedAfterReject;
		TestFalse(TEXT("MainHand remains empty after rejected Equip"),
			MockEquip.GetEquippedItemManifest(EquipActor, Equipment::Slot::MainHand.GetTag(), EquippedAfterReject));

		// 使用匹配的 TargetInstanceId 重试应成功装备
		EquipCmd.TargetInstanceId = ToolItem->GetItemInstanceId();
		const FNI_InventoryTransactionResult MatchRes = EquipComp->ExecuteInventoryCommand(EquipCmd);
		TestTrue(TEXT("Equip with matching TargetInstanceId succeeds"), MatchRes.bSuccess);
		TestNull(TEXT("Equipped item removed from slot 0"), EquipComp->GetItemAtSlot(0));

		FNI_ItemManifest EquippedAfterSuccess;
		TestTrue(TEXT("MainHand holds equipped tool"),
			MockEquip.GetEquippedItemManifest(EquipActor, Equipment::Slot::MainHand.GetTag(), EquippedAfterSuccess));
		TestEqual(TEXT("Equipped tool tag matches"),
			EquippedAfterSuccess.GetItemTypeTag(), GameItems::Tools::WateringCan.GetTag());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
