// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "SaveGame/NI_SaveGame.h"
#include "Settings/NI_ConfigDataAsset.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemInstanceId.h"
#include "Types/NI_ItemManifest.h"

namespace
{
AActor* CreateSettingsTestActor(UWorld* World, UNI_InventoryBaseComponent*& OutComp)
{
	if (!World) return nullptr;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestActor) return nullptr;

	OutComp = NewObject<UNI_InventoryBaseComponent>(TestActor, TEXT("SettingsTestInventoryComp"));
	if (!OutComp)
	{
		TestActor->Destroy();
		return nullptr;
	}
	OutComp->RegisterComponent();
	return TestActor;
}

class FSettingsMockEquipmentProvider : public INI_EquipmentProviderInterface
{
public:
	TMap<FGameplayTag, FNI_ItemManifest> EquippedSlots;

	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const override
	{
		(void)TargetActor;
		(void)Manifest;
		if (SlotTag.MatchesTag(Equipment::Slot::MainHand.GetTag())) return true;
		OutFailureTag = NI::Equipment::Failure::SlotMismatch.GetTag();
		return false;
	}

	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) override
	{
		(void)TargetActor;
		FNI_EquipmentOperationResult Result;
		Result.SlotTag = SlotTag;
		if (EquippedSlots.Contains(SlotTag)) Result.DisplacedManifest = EquippedSlots[SlotTag];
		EquippedSlots.Add(SlotTag, Manifest);
		Result.bSuccess = true;
		return Result;
	}

	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) override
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

	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const override
	{
		(void)TargetActor;
		if (const FNI_ItemManifest* Found = EquippedSlots.Find(SlotTag))
		{
			OutManifest = *Found;
			return true;
		}
		return false;
	}

	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const override
	{
		(void)TargetActor;
		EquippedSlots.GetKeys(OutSlots);
	}
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SettingsRegistrationAndOverridePriorityTest,
	"NormalInventory.Settings.RegistrationAndOverridePriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SettingsRegistrationAndOverridePriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT
	{
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	};

	const UNI_DeveloperSettings* Settings = UNI_DeveloperSettings::Get();
	if (!TestNotNull(TEXT("UNI_DeveloperSettings::Get() must return valid CDO"), Settings)) return false;

	TestEqual(TEXT("ContainerName must be Project"), Settings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName must be Plugins"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName must be NormalInventory"), Settings->GetSectionName(), FName(TEXT("NormalInventory")));

	// 1. Default baseline checks
	UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	const FNI_FeatureConfig& DefaultCfg = UNI_DeveloperSettings::GetActiveConfig();
	TestTrue(TEXT("Default bEnableInventorySorting is true"), DefaultCfg.StorageAndOrganization.bEnableInventorySorting);
	TestEqual(TEXT("Default GlobalMaxStackSizeScale is 1.0f"), DefaultCfg.StorageAndOrganization.GlobalMaxStackSizeScale, 1.0f);
	TestEqual(TEXT("Default GlobalShopBuyPriceScale is 1.0f"), DefaultCfg.ShopAndEconomy.GlobalShopBuyPriceScale, 1.0f);

	// 2. Preset DataAsset verification (Realistic / Arcade / MinimalPerformance)
	UNI_ConfigDataAsset* ArcadePreset = NewObject<UNI_ConfigDataAsset>(GetTransientPackage());
	ArcadePreset->Config = UNI_ConfigDataAsset::MakeArcadePreset();
	TestEqual(TEXT("Arcade preset stack scale is 2.0f"), ArcadePreset->Config.StorageAndOrganization.GlobalMaxStackSizeScale, 2.0f);
	TestFalse(TEXT("Arcade preset disables durability consumption"), ArcadePreset->Config.ItemStateAndEquipment.bEnableDurabilityConsumption);
	TestFalse(TEXT("Arcade preset disables LOS check"), ArcadePreset->Config.InteractionAndContainer.bEnableInteractionLineOfSightCheck);

	UNI_DeveloperSettings::GetMutable()->SetRuntimeConfigOverride(ArcadePreset);
	TestTrue(TEXT("HasRuntimeConfigOverride is true after SetRuntimeConfigOverride"), UNI_DeveloperSettings::Get()->HasRuntimeConfigOverride());
	TestEqual(TEXT("GetActiveConfig reflects ArcadePreset stack scale"), UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.GlobalMaxStackSizeScale, 2.0f);
	TestFalse(TEXT("GetActiveConfig reflects ArcadePreset durability toggle"), UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableDurabilityConsumption);

	// 3. Direct struct runtime override verification
	const FNI_FeatureConfig MinimalCfg = UNI_ConfigDataAsset::MakeMinimalPerformancePreset();
	UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(MinimalCfg);
	TestFalse(TEXT("Minimal preset disables HeldItemVisuals"), UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableHeldItemVisuals);
	TestFalse(TEXT("Minimal preset disables PickupActorPreloading"), UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupActorPreloading);

	// 4. Clear override restores default
	UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	TestFalse(TEXT("HasRuntimeConfigOverride is false after ClearRuntimeConfigOverride"), UNI_DeveloperSettings::Get()->HasRuntimeConfigOverride());
	TestTrue(TEXT("Default HeldItemVisuals restored"), UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableHeldItemVisuals);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_SettingsFullPipelineWiringTest,
	"NormalInventory.Settings.StorageShopAndStateToggles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNI_SettingsFullPipelineWiringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT
	{
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	};
	UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test World created"), World)) return false;
	ON_SCOPE_EXIT
	{
		if (World) World->DestroyWorld(false);
	};

	UNI_InventoryBaseComponent* PlayerComp = nullptr;
	AActor* PlayerActor = CreateSettingsTestActor(World, PlayerComp);
	UNI_InventoryBaseComponent* ChestComp = nullptr;
	AActor* ChestActor = CreateSettingsTestActor(World, ChestComp);
	if (!PlayerActor || !PlayerComp || !ChestActor || !ChestComp) return false;

	PlayerComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ChestComp->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	ChestComp->SetAllowExternalInteraction(true);
	ChestComp->SetInteractionPermissions(true, true, true);

	// =========================================================================
	// 1. Storage & Organization Toggles: GlobalMaxStackSizeScale & GlobalMaxSlotCountLimit
	// =========================================================================
	{
		UNI_ItemDefinition* Def = UNI_ItemDefinition::CreateMockDefinition(
			World, TEXT("MockSettingsSeedDef"), GameItems::Materials::Seed.GetTag(), 20);

		FNI_StackableFragment Frag;
		Frag.SetMaxStackSize(20);

		FNI_FeatureConfig Cfg;
		Cfg.StorageAndOrganization.GlobalMaxStackSizeScale = 2.5f;
		Cfg.StorageAndOrganization.GlobalMaxSlotCountLimit = 12;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(Cfg);

		TestEqual(TEXT("ItemDefinition::GetMaxStackSize scaled by 2.5x (20 -> 50)"), Def->GetMaxStackSize(), 50);
		TestEqual(TEXT("ItemDefinition::GetBaseMaxStackSize remains unscaled (20)"), Def->GetBaseMaxStackSize(), 20);
		TestEqual(TEXT("FNI_StackableFragment::GetMaxStackSize scaled by 2.5x (20 -> 50)"), Frag.GetMaxStackSize(), 50);
		TestEqual(TEXT("GetMaxInventorySlotCount clamped to GlobalMaxSlotCountLimit (12)"), PlayerComp->GetMaxInventorySlotCount(), 12);

		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	}

	// =========================================================================
	// 2. Storage & Organization Toggles: bEnableInventorySorting, bEnableQuickTransfer, bEnableSlotAndContainerFiltering
	// =========================================================================
	{
		FNI_ItemManifest SeedManifest;
		SeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
		SeedManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		FNI_StackableFragment StackFrag;
		StackFrag.SetStackCount(5);
		StackFrag.SetMaxStackSize(99);
		SeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
		PlayerComp->TryAddItemManifestAtomic(SeedManifest);

		FNI_FeatureConfig Cfg;
		Cfg.StorageAndOrganization.bEnableInventorySorting = false;
		Cfg.StorageAndOrganization.bEnableQuickTransfer = false;
		Cfg.StorageAndOrganization.bEnableSlotAndContainerFiltering = false;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(Cfg);

		TestFalse(TEXT("RequestSortInventory rejected when bEnableInventorySorting is false"),
			PlayerComp->RequestSortInventory(PlayerComp, ENI_InventorySortRule::ByTag, true));
		TestFalse(TEXT("ExecuteSortInventory rejected when bEnableInventorySorting is false"),
			PlayerComp->ExecuteSortInventory(ENI_InventorySortRule::ByTag, true));

		FNI_InventoryCommand SortCmd;
		SortCmd.CommandType = ENI_InventoryCommandType::Sort;
		const FNI_InventoryTransactionResult SortRes = PlayerComp->ExecuteInventoryCommand(SortCmd);
		TestFalse(TEXT("Sort command fails when bEnableInventorySorting is false"), SortRes.bSuccess);
		TestEqual(TEXT("Sort command failure reason is CommandTypeUnsupported"), SortRes.FailureReason, ENI_InventoryTransactionFailureReason::CommandTypeUnsupported);

		PlayerComp->TryBeginInventoryInteraction(ChestActor);
		TestFalse(TEXT("RequestQuickTransferItem rejected when bEnableQuickTransfer is false"),
			PlayerComp->RequestQuickTransferItem(PlayerComp, 0));

		// Container & Slot filter bypass when bEnableSlotAndContainerFiltering == false
		FGameplayTagContainer AllowedOnlyFruit;
		AllowedOnlyFruit.AddTag(GameItems::Craftables::FireFernFruit.GetTag());
		ChestComp->SetContainerAllowedItemTags(AllowedOnlyFruit);
		TestTrue(TEXT("CanAcceptManifestAsItem bypasses tag filter when bEnableSlotAndContainerFiltering is false"),
			ChestComp->CanAcceptManifestAsItem(SeedManifest));

		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
		TestFalse(TEXT("CanAcceptManifestAsItem enforces tag filter when bEnableSlotAndContainerFiltering is restored"),
			ChestComp->CanAcceptManifestAsItem(SeedManifest));
		ChestComp->SetContainerAllowedItemTags(FGameplayTagContainer());
		PlayerComp->EndInventoryInteraction();
	}

	// =========================================================================
	// 3. Shop & Economy Toggles: bEnableShopTransactions, GlobalShopBuyPriceScale, GlobalShopSellPriceScale
	// =========================================================================
	{
		ChestComp->SetShopInventoryEnabled(true);
		ChestComp->SetShopRules(true, true, true, false, false);
		PlayerComp->SetMoney(1000);

		FNI_ItemManifest ShopSeedManifest;
		ShopSeedManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
		ShopSeedManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		FNI_StackableFragment StackFrag;
		StackFrag.SetStackCount(10);
		StackFrag.SetMaxStackSize(99);
		ShopSeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
		FNI_PriceFragment BuyPrice;
		BuyPrice.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
		BuyPrice.SetPrice(20);
		ShopSeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyPrice));
		FNI_PriceFragment SellPrice;
		SellPrice.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
		SellPrice.SetPrice(10);
		ShopSeedManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellPrice));
		ChestComp->TryAddItemManifestAtomic(ShopSeedManifest);

		UNI_InventoryItem* ShopItem = ChestComp->GetItemAtSlot(0);
		TestNotNull(TEXT("Shop item exists at slot 0"), ShopItem);

		FNI_FeatureConfig PriceCfg;
		PriceCfg.ShopAndEconomy.GlobalShopBuyPriceScale = 1.5f;
		PriceCfg.ShopAndEconomy.GlobalShopSellPriceScale = 2.0f;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(PriceCfg);

		PlayerComp->TryBeginInventoryInteraction(ChestActor);
		FNI_InventoryTransactionRequest BuyReq;
		BuyReq.SourceInventory = ChestComp;
		BuyReq.SourceSlotIndex = 0;
		BuyReq.TargetInventory = PlayerComp;
		BuyReq.TargetSlotIndex = 1;
		BuyReq.StackCount = 1;
		const FNI_InventoryTransactionResult ScaledBuyRes = PlayerComp->ExecuteInventoryTransaction(BuyReq);
		TestTrue(TEXT("Shop purchase succeeds when bEnableShopTransactions is true"), ScaledBuyRes.bSuccess);
		TestEqual(TEXT("Buy unit price scaled by 1.5x (20 -> 30)"), ScaledBuyRes.UnitPrice, 30);

		FNI_InventoryTransactionRequest SellReq;
		SellReq.SourceInventory = PlayerComp;
		SellReq.SourceSlotIndex = 1;
		SellReq.TargetInventory = ChestComp;
		SellReq.TargetSlotIndex = 0;
		SellReq.StackCount = 1;
		const FNI_InventoryTransactionResult ScaledSellRes = PlayerComp->ExecuteInventoryTransaction(SellReq);
		TestTrue(TEXT("Shop sale succeeds when bEnableShopTransactions is true"), ScaledSellRes.bSuccess);
		TestEqual(TEXT("Sell unit price scaled by 2.0x (10 -> 20)"), ScaledSellRes.UnitPrice, 20);

		// Disable shop transactions globally
		PriceCfg.ShopAndEconomy.bEnableShopTransactions = false;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(PriceCfg);

		const FNI_InventoryTransactionResult BuyRes = PlayerComp->ExecuteInventoryTransaction(BuyReq);
		TestFalse(TEXT("Shop purchase blocked when bEnableShopTransactions is false"), BuyRes.bSuccess);
		TestEqual(TEXT("Failure reason is ShopDoesNotSell"), BuyRes.FailureReason, ENI_InventoryTransactionFailureReason::ShopDoesNotSell);

		PlayerComp->EndInventoryInteraction();
		ChestComp->SetShopInventoryEnabled(false);
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	}

	// =========================================================================
	// 4. Item State & Equipment Toggles: Durability, Magazine, Consumption, Equipment
	// =========================================================================
	{
		FSettingsMockEquipmentProvider MockEquip;
		PlayerComp->SetOverrideEquipmentProvider(&MockEquip);

		FNI_ItemManifest WeaponManifest;
		WeaponManifest.SetItemTypeTag(GameItems::Tools::WateringCan.GetTag());
		WeaponManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		FNI_MagazineFragment MagFrag;
		MagFrag.SetMagazineCapacity(10);
		MagFrag.SetRoundsInMagazine(10);
		MagFrag.SetRoundsPerUse(2);
		MagFrag.SetAmmoItemTag(GameItems::Materials::Seed.GetTag());
		WeaponManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_MagazineFragment>(MagFrag));
		FNI_DurabilityFragment DurFrag;
		DurFrag.SetConsumptionMode(ENI_DurabilityConsumptionMode::PerUse);
		DurFrag.SetMaxDurability(100.0f);
		DurFrag.SetCurrentDurability(100.0f);
		DurFrag.SetDurabilityPerUse(10.0f);
		WeaponManifest.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_DurabilityFragment>(DurFrag));

		MockEquip.EquipItem(PlayerActor, Equipment::Slot::MainHand.GetTag(), WeaponManifest);

		FNI_FeatureConfig StateCfg;
		StateCfg.ItemStateAndEquipment.bEnableMagazineAmmoConsumption = false;
		StateCfg.ItemStateAndEquipment.bEnableDurabilityConsumption = true;
		StateCfg.ItemStateAndEquipment.GlobalDurabilityLossScale = 0.5f;
		StateCfg.ItemStateAndEquipment.bEnableEquipmentOperations = false;
		StateCfg.ItemStateAndEquipment.bEnableItemConsumption = false;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(StateCfg);

		const FNI_ItemUseResult UseRes = PlayerComp->CommitEquippedItemUse(
			PlayerActor, Equipment::Slot::MainHand.GetTag(), true, true);
		TestTrue(TEXT("CommitEquippedItemUse succeeds"), UseRes.bSuccess);
		TestEqual(TEXT("RoundsConsumed is 0 when bEnableMagazineAmmoConsumption is false"), UseRes.RoundsConsumed, 0);
		TestEqual(TEXT("RemainingRounds remains 10"), UseRes.RemainingRounds, 10);
		TestEqual(TEXT("DurabilityConsumed is scaled by 0.5x (10 -> 5)"), UseRes.DurabilityConsumed, 5.0f);
		TestEqual(TEXT("RemainingDurability is 95.0f"), UseRes.RemainingDurability, 95.0f);

		// Disable durability completely
		StateCfg.ItemStateAndEquipment.bEnableDurabilityConsumption = false;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(StateCfg);
		const FNI_ItemUseResult NoDurRes = PlayerComp->CommitEquippedItemUse(
			PlayerActor, Equipment::Slot::MainHand.GetTag(), true, true);
		TestTrue(TEXT("CommitEquippedItemUse succeeds with durability disabled"), NoDurRes.bSuccess);
		TestEqual(TEXT("DurabilityConsumed is 0 when bEnableDurabilityConsumption is false"), NoDurRes.DurabilityConsumed, 0.0f);
		TestEqual(TEXT("RemainingDurability remains 95.0f"), NoDurRes.RemainingDurability, 95.0f);

		// Equipment command blocked when bEnableEquipmentOperations == false
		FNI_InventoryCommand UnequipCmd;
		UnequipCmd.CommandType = ENI_InventoryCommandType::Unequip;
		UnequipCmd.EquipmentSlotTag = Equipment::Slot::MainHand.GetTag();
		const FNI_InventoryTransactionResult UnequipRes = PlayerComp->ExecuteInventoryCommand(UnequipCmd);
		TestFalse(TEXT("Unequip command blocked when bEnableEquipmentOperations is false"), UnequipRes.bSuccess);
		TestEqual(TEXT("Unequip failure reason is CommandTypeUnsupported"), UnequipRes.FailureReason, ENI_InventoryTransactionFailureReason::CommandTypeUnsupported);

		// Item consumption blocked when bEnableItemConsumption == false
		TestFalse(TEXT("RequestConsumeItemFromInventory blocked when bEnableItemConsumption is false"),
			PlayerComp->RequestConsumeItemFromInventory(PlayerComp, 0));

		PlayerComp->SetOverrideEquipmentProvider(nullptr);
		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
	}

	// =========================================================================
	// 5. Interaction, World Drop, Persistence & Network Toggles
	// =========================================================================
	{
		FNI_FeatureConfig WorldNetCfg;
		WorldNetCfg.InteractionAndContainer.bEnableExternalContainerInteraction = false;
		WorldNetCfg.WorldDropAndPickup.bEnableWorldItemDrop = false;
		WorldNetCfg.WorldDropAndPickup.bEnablePickupPersistence = false;
		WorldNetCfg.NetworkAndPersistence.bEnableCommandIdempotencyCache = false;
		WorldNetCfg.NetworkAndPersistence.bEnableLostAndFoundRecovery = false;
		UNI_DeveloperSettings::GetMutable()->SetRuntimeFeatureConfigOverride(WorldNetCfg);

		TestFalse(TEXT("CanActorInteract returns false when bEnableExternalContainerInteraction is false"),
			ChestComp->CanActorInteract(PlayerActor));
		TestFalse(TEXT("RequestDropItemFromInventory returns false when bEnableWorldItemDrop is false"),
			PlayerComp->RequestDropItemFromInventory(PlayerComp, 0, 1));

		if (UNI_PickupPersistenceSubsystem* PersistenceSub = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
		{
			PersistenceSub->RecordPickedUpActor(ChestActor);
			TestFalse(TEXT("IsActorRecordedPickedUp returns false when bEnablePickupPersistence is false"),
				PersistenceSub->IsActorRecordedPickedUp(ChestActor));
		}

		// LostAndFound recovery toggle
		FNI_InventorySaveData SaveData;
		SaveData.InventoryId = TEXT("SettingsTestInv");
		FNI_LostAndFoundEntry LostEntry;
		LostEntry.OriginalTag = GameItems::Materials::Seed.GetTag();
		LostEntry.StackCount = 3;
		LostEntry.RawManifestSnapshot.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
		LostEntry.RawManifestSnapshot.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		SaveData.LostAndFoundItems.Add(LostEntry);

		PlayerComp->ApplyInventorySaveData(SaveData);
		TestEqual(TEXT("LostAndFoundItems not populated when bEnableLostAndFoundRecovery is false"),
			PlayerComp->GetLostAndFoundItems().Num(), 0);

		UNI_DeveloperSettings::GetMutable()->ClearRuntimeConfigOverride();
		PlayerComp->ApplyInventorySaveData(SaveData);
		TestEqual(TEXT("LostAndFoundItems populated when bEnableLostAndFoundRecovery is true"),
			PlayerComp->GetLostAndFoundItems().Num(), 1);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
