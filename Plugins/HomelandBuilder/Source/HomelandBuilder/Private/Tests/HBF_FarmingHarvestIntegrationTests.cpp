// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Ports/IHB_ItemDefinition.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Types/HB_Tags.h"

namespace HBF_HarvestIntegrationTests
{
	class FMockCapacityInventoryAdapter final : public IHB_InventoryAdapter
	{
	public:
		int32 MaxDistinctSlots = 1;
		int32 MaxStackPerSlot = 1;
		TMap<FGameplayTag, int32> ItemsByTag;

		bool CanFitMap(const TMap<FGameplayTag, int32>& CandidateAdditions) const
		{
			TMap<FGameplayTag, int32> Simulated = ItemsByTag;
			for (const TPair<FGameplayTag, int32>& Pair : CandidateAdditions)
			{
				if (!Pair.Key.IsValid() || Pair.Value <= 0) return false;
				Simulated.FindOrAdd(Pair.Key) += Pair.Value;
			}

			int32 UsedSlots = 0;
			for (const TPair<FGameplayTag, int32>& Pair : Simulated)
			{
				if (Pair.Value <= 0) continue;
				UsedSlots += FMath::DivideAndRoundUp(Pair.Value, FMath::Max(1, MaxStackPerSlot));
			}
			return UsedSlots <= MaxDistinctSlots;
		}

		virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
			const int32* Found = ItemsByTag.Find(ItemTag);
			return Found && *Found >= Quantity;
		}

		virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			if (!HasItem(PC, ItemTag, Quantity)) return false;
			int32& Count = ItemsByTag.FindChecked(ItemTag);
			Count -= Quantity;
			if (Count <= 0) ItemsByTag.Remove(ItemTag);
			return true;
		}

		virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
			TMap<FGameplayTag, int32> Single;
			Single.Add(ItemTag, Quantity);
			return AddItems(PC, Single);
		}

		virtual int32 GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			return GrantItem(PC, ItemTag, Quantity) ? Quantity : 0;
		}

		virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const override
		{
			if (!PC) return false;
			if (Items.Num() == 0) return true;
			return CanFitMap(Items);
		}

		virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) override
		{
			if (!CanAddItems(PC, Items)) return false;
			for (const TPair<FGameplayTag, int32>& Pair : Items)
			{
				ItemsByTag.FindOrAdd(Pair.Key) += Pair.Value;
			}
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool CanAffordBuildingPlacement(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) const override
		{
			return CanAffordBuildingPlacementCount(PC, AssetId, ItemTag, 1);
		}

		virtual void OnBuildingPlacementCommitted(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) override
		{
			(void)AssetId;
			if (ItemTag.IsValid()) ConsumeItem(PC, ItemTag, 1);
		}

		virtual void OnBuildingRemovalCommitted(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag) override
		{
			(void)AssetId;
			if (ItemTag.IsValid()) GrantItem(PC, ItemTag, 1);
		}

		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override
		{
			(void)PC;
			return {};
		}

		virtual bool HasTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney) const override
		{
			if (!PC || Money < InMoney) return false;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0 && !HasItem(PC, Req.ItemTag, Req.Count)) return false;
			}
			return true;
		}

		virtual bool ConsumeTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney) override
		{
			if (!HasTemplateResources(PC, Requirements, InMoney)) return false;
			Money -= InMoney;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0) ConsumeItem(PC, Req.ItemTag, Req.Count);
			}
			if (InMoney > 0) OnMoneyChanged.Broadcast();
			return true;
		}

		virtual bool RefundTemplateResources(
			APlayerController* PC,
			const TArray<FHB_InventoryResourceRequirement>& Requirements,
			int32 InMoney,
			float RefundRatio) override
		{
			if (!PC) return false;
			const float ClampedRatio = FMath::Clamp(RefundRatio, 0.f, 1.f);
			TMap<FGameplayTag, int32> RefundItems;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
				const int32 RefundCount = FMath::FloorToInt(Req.Count * ClampedRatio);
				if (RefundCount > 0) RefundItems.FindOrAdd(Req.ItemTag) += RefundCount;
			}
			if (RefundItems.Num() > 0 && !AddItems(PC, RefundItems)) return false;
			const int32 RefundMoney = FMath::FloorToInt(InMoney * ClampedRatio);
			if (RefundMoney > 0)
			{
				Money += RefundMoney;
				OnMoneyChanged.Broadcast();
			}
			return true;
		}

		virtual int32 GetPlayerMoney(APlayerController* PC) const override
		{
			return PC ? Money : 0;
		}

		virtual bool CanAffordBuildingPlacementCount(
			APlayerController* PC,
			const FPrimaryAssetId& AssetId,
			const FGameplayTag& ItemTag,
			int32 Quantity = 1) const override
		{
			(void)AssetId;
			if (!PC) return false;
			if (!ItemTag.IsValid() || Quantity <= 0) return true;
			return HasItem(PC, ItemTag, Quantity);
		}

		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			(void)PC;
			return OnInventoryChanged.Add(Callback);
		}

		virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
			(void)PC;
			OnInventoryChanged.Remove(Handle);
		}

		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override
		{
			(void)PC;
			return OnMoneyChanged.Add(Callback);
		}

		virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override
		{
			(void)PC;
			OnMoneyChanged.Remove(Handle);
		}

		int32 GetItemCount(const FGameplayTag& ItemTag) const
		{
			const int32* Found = ItemsByTag.Find(ItemTag);
			return Found ? *Found : 0;
		}

		int32 Money = 0;
		FSimpleMulticastDelegate OnInventoryChanged;
		FSimpleMulticastDelegate OnMoneyChanged;
	};

	struct FScopedInventoryAdapter
	{
		TSharedPtr<IHB_InventoryAdapter> SavedAdapter;

		explicit FScopedInventoryAdapter(TSharedPtr<IHB_InventoryAdapter> NewAdapter)
		{
			SavedAdapter = FHB_BridgeRegistry::GetInventoryAdapter();
			FHB_BridgeRegistry::RegisterInventoryAdapter(NewAdapter);
		}

		~FScopedInventoryAdapter()
		{
			if (SavedAdapter.IsValid())
			{
				FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);
			}
			else
			{
				FHB_BridgeRegistry::UnregisterInventoryAdapter();
			}
		}
	};

	static UWorld* CreateStandaloneTestWorld(UGameInstance*& OutGameInstance)
	{
		OutGameInstance = NewObject<UGameInstance>(GEngine);
		if (!OutGameInstance) return nullptr;
		OutGameInstance->InitializeStandalone(TEXT("HBFHarvestIntegrationWorld"));
		return OutGameInstance->GetWorld();
	}

	static void DestroyStandaloneTestWorld(UGameInstance* GameInstance)
	{
		if (GameInstance) GameInstance->Shutdown();
	}

	static UHBF_PlantAssetDefinition* MakePlantDef(UObject* Outer, FName Name, int32 GrowthDaysPerStage, int32 NumStages, bool bRequiresWater)
	{
		UHBF_PlantAssetDefinition* PlantDef = NewObject<UHBF_PlantAssetDefinition>(Outer, Name);
		if (!PlantDef) return nullptr;
		PlantDef->GrowthDaysPerStage = GrowthDaysPerStage;
		PlantDef->NumGrowthStages = NumStages;
		PlantDef->bRequiresWater = bRequiresWater;
		return PlantDef;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_HarvestInventoryFullKeepsPlantTest,
	"HomelandBuilderFarming.Harvest.InventoryFullKeepsPlant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_HarvestInventoryFullKeepsPlantTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TSharedRef<HBF_HarvestIntegrationTests::FMockCapacityInventoryAdapter> MockAdapter =
		MakeShared<HBF_HarvestIntegrationTests::FMockCapacityInventoryAdapter>();
	MockAdapter->MaxDistinctSlots = 1;
	MockAdapter->MaxStackPerSlot = 1;
	HBF_HarvestIntegrationTests::FScopedInventoryAdapter ScopedAdapter(MockAdapter);

	UGameInstance* GameInstance = nullptr;
	UWorld* World = HBF_HarvestIntegrationTests::CreateStandaloneTestWorld(GameInstance);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGameplayTag HarvestTag = HB_Tags::Surface::Soil;
	const FGameplayTag FillerTag = HB_Tags::Surface::Table;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	PC->Possess(Pawn);
	TestTrue(TEXT("Fill one-slot inventory"), MockAdapter->GrantItem(PC, FillerTag, 1));

	UHBF_FarmingSubsystem* FarmSubsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSubsystem"), FarmSubsystem))
	{
		HBF_HarvestIntegrationTests::DestroyStandaloneTestWorld(GameInstance);
		return false;
	}

	UHBF_FarmingRegistry* FarmingRegistry = NewObject<UHBF_FarmingRegistry>(FarmSubsystem);
	UHBF_PlantAssetDefinition* PlantDef =
		HBF_HarvestIntegrationTests::MakePlantDef(FarmingRegistry, TEXT("DA_HBFHarvestFullPlant"), 1, 2, false);
	FHBF_HarvestYield Yield;
	Yield.ItemTag = HarvestTag;
	Yield.MinCount = 1;
	Yield.MaxCount = 1;
	Yield.DropChance = 1.f;
	PlantDef->HarvestYields.Add(Yield);
	PlantDef->SeedItemTag = HarvestTag;
	FarmingRegistry->Plants.Add(PlantDef);
	FarmSubsystem->SetFarmingRegistry(FarmingRegistry);

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	AParcelRuntimeActor* Parcel = World->SpawnActor<AParcelRuntimeActor>();
	FParcelDefinition ParcelDef;
	ParcelDef.ParcelId = ParcelId;
	Parcel->SetParcelDefinition(ParcelDef);
	UHB_ParcelRegistry::Get(World)->RegisterParcel(Parcel);

	FBuildLayoutState Layout;
	Layout.ParcelId = ParcelId;
	FPlacedObjectRecord Record;
	Record.ParcelId = ParcelId;
	Record.ObjectId = ObjectId;
	Record.AssetId = PlantDef->GetPrimaryAssetId();
	Layout.PlacedObjects.Add(Record);
	Parcel->SetLayoutState(Layout);

	FHBF_PlantInstanceData PlantData;
	PlantData.AssetId = PlantDef->GetPrimaryAssetId();
	PlantData.OwningObjectId = ObjectId;
	PlantData.OwningParcel = ParcelId;
	PlantData.DaysGrown = 1;
	FarmSubsystem->SetPlantData(ObjectId, PlantData);

	TestFalse(TEXT("Harvest fails when inventory has no room"),
		FarmSubsystem->TryHarvestPlant(ObjectId, PC, Pawn));
	FHBF_PlantInstanceData StillPlant;
	TestTrue(TEXT("Plant data remains after failed harvest"),
		FarmSubsystem->GetPlantData(ObjectId, StillPlant));
	TestEqual(TEXT("Layout record remains after failed harvest"),
		Parcel->GetLayoutState().PlacedObjects.Num(), 1);
	TestEqual(TEXT("Harvest item was not granted"),
		MockAdapter->GetItemCount(HarvestTag), 0);
	TestEqual(TEXT("Existing filler item remains"),
		MockAdapter->GetItemCount(FillerTag), 1);

	HBF_HarvestIntegrationTests::DestroyStandaloneTestWorld(GameInstance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_HarvestPartialYieldFailureKeepsPlantTest,
	"HomelandBuilderFarming.Harvest.PartialYieldFailureKeepsPlant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_HarvestPartialYieldFailureKeepsPlantTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TSharedRef<HBF_HarvestIntegrationTests::FMockCapacityInventoryAdapter> MockAdapter =
		MakeShared<HBF_HarvestIntegrationTests::FMockCapacityInventoryAdapter>();
	MockAdapter->MaxDistinctSlots = 1;
	MockAdapter->MaxStackPerSlot = 1;
	HBF_HarvestIntegrationTests::FScopedInventoryAdapter ScopedAdapter(MockAdapter);

	UGameInstance* GameInstance = nullptr;
	UWorld* World = HBF_HarvestIntegrationTests::CreateStandaloneTestWorld(GameInstance);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGameplayTag RedTag = HB_Tags::Surface::Soil;
	const FGameplayTag BlueTag = HB_Tags::Surface::Table;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	PC->Possess(Pawn);

	UHBF_FarmingSubsystem* FarmSubsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSubsystem"), FarmSubsystem))
	{
		HBF_HarvestIntegrationTests::DestroyStandaloneTestWorld(GameInstance);
		return false;
	}

	UHBF_FarmingRegistry* FarmingRegistry = NewObject<UHBF_FarmingRegistry>(FarmSubsystem);
	UHBF_PlantAssetDefinition* PlantDef =
		HBF_HarvestIntegrationTests::MakePlantDef(FarmingRegistry, TEXT("DA_HBFPartialPlant"), 1, 2, false);
	const FGameplayTag YieldTags[] = { RedTag, BlueTag };
	for (const FGameplayTag& YieldTag : YieldTags)
	{
		FHBF_HarvestYield Yield;
		Yield.ItemTag = YieldTag;
		Yield.MinCount = 1;
		Yield.MaxCount = 1;
		Yield.DropChance = 1.f;
		PlantDef->HarvestYields.Add(Yield);
	}
	PlantDef->SeedItemTag = RedTag;
	FarmingRegistry->Plants.Add(PlantDef);
	FarmSubsystem->SetFarmingRegistry(FarmingRegistry);

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	AParcelRuntimeActor* Parcel = World->SpawnActor<AParcelRuntimeActor>();
	FParcelDefinition ParcelDef;
	ParcelDef.ParcelId = ParcelId;
	Parcel->SetParcelDefinition(ParcelDef);
	UHB_ParcelRegistry::Get(World)->RegisterParcel(Parcel);

	FBuildLayoutState Layout;
	Layout.ParcelId = ParcelId;
	FPlacedObjectRecord Record;
	Record.ParcelId = ParcelId;
	Record.ObjectId = ObjectId;
	Record.AssetId = PlantDef->GetPrimaryAssetId();
	Layout.PlacedObjects.Add(Record);
	Parcel->SetLayoutState(Layout);

	FHBF_PlantInstanceData PlantData;
	PlantData.AssetId = PlantDef->GetPrimaryAssetId();
	PlantData.OwningObjectId = ObjectId;
	PlantData.OwningParcel = ParcelId;
	PlantData.DaysGrown = 1;
	FarmSubsystem->SetPlantData(ObjectId, PlantData);

	TestFalse(TEXT("Harvest fails when only part of the yield batch fits"),
		FarmSubsystem->TryHarvestPlant(ObjectId, PC, Pawn));
	FHBF_PlantInstanceData StillPlant;
	TestTrue(TEXT("Plant data remains after partial-yield failure"),
		FarmSubsystem->GetPlantData(ObjectId, StillPlant));
	TestEqual(TEXT("Layout record remains after partial-yield failure"),
		Parcel->GetLayoutState().PlacedObjects.Num(), 1);
	TestEqual(TEXT("Red yield was not granted"), MockAdapter->GetItemCount(RedTag), 0);
	TestEqual(TEXT("Blue yield was not granted"), MockAdapter->GetItemCount(BlueTag), 0);

	HBF_HarvestIntegrationTests::DestroyStandaloneTestWorld(GameInstance);
	return true;
}

#if WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_ItemDefinitionLinkSynchronizationTest,
	"HomelandBuilderFarming.Authoring.ItemDefinitionLinkSynchronization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_ItemDefinitionLinkSynchronizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_MockItemDefinition* SeedDefinition = NewObject<UHB_MockItemDefinition>(World, TEXT("DA_SeedDefinition"));
	SeedDefinition->ItemTag = HB_Tags::Surface::Soil;

	UHB_MockItemDefinition* YieldDefinition = NewObject<UHB_MockItemDefinition>(World, TEXT("DA_YieldDefinition"));
	YieldDefinition->ItemTag = HB_Tags::Surface::Table;

	UHBF_PlantAssetDefinition* PlantDefinition =
		HBF_HarvestIntegrationTests::MakePlantDef(World, TEXT("DA_LinkedCrop"), 1, 3, true);

	PlantDefinition->SeedItemDefinition = SeedDefinition;
	FHBF_HarvestYield Yield;
	Yield.ItemDefinition = YieldDefinition;
	PlantDefinition->HarvestYields.Add(Yield);
	PlantDefinition->SynchronizeItemDefinitionTags();

	TestTrue(TEXT("Seed tag is derived from its IHB_ItemDefinitionInterface"),
		PlantDefinition->SeedItemTag.MatchesTagExact(HB_Tags::Surface::Soil));
	TestTrue(TEXT("Yield tag is derived from its IHB_ItemDefinitionInterface"),
		PlantDefinition->HarvestYields[0].ItemTag.MatchesTagExact(HB_Tags::Surface::Table));

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
