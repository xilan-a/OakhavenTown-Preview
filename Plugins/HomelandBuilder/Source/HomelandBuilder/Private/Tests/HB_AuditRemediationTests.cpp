// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Containers/StringConv.h"
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "SaveGame/HB_SaveGame.h"
#include "Settings/HB_ConfigDataAsset.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Tests/HB_TestScaffolding.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Types/HB_SnapTypes.h"
#include "Types/HB_Tags.h"
#include "Types/HBF_FarmingTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "UObject/UnrealType.h"

namespace HB_AuditRemediationTestsInternal
{
	struct FScopedStandaloneGameWorld
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;

		explicit FScopedStandaloneGameWorld(const TCHAR* WorldName)
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance) return;
			GameInstance->InitializeStandalone(WorldName);
			World = GameInstance->GetWorld();
		}

		FScopedStandaloneGameWorld(const FScopedStandaloneGameWorld&) = delete;
		FScopedStandaloneGameWorld& operator=(const FScopedStandaloneGameWorld&) = delete;

		~FScopedStandaloneGameWorld()
		{
			if (!GameInstance) return;
			GameInstance->Shutdown();
			GameInstance = nullptr;
			World = nullptr;
		}
	};

	struct FScopedFeatureConfigOverride
	{
		TWeakObjectPtr<const UObject> WorldContext;
		bool bHadContext = false;

		FScopedFeatureConfigOverride(const FHB_FeatureConfig& InConfig, const UObject* InWorldContext)
			: WorldContext(InWorldContext)
			, bHadContext(InWorldContext != nullptr)
		{
			UHB_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig, InWorldContext);
		}

		void Update(const FHB_FeatureConfig& InConfig)
		{
			UHB_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig, bHadContext ? WorldContext.Get() : nullptr);
		}

		FScopedFeatureConfigOverride(const FScopedFeatureConfigOverride&) = delete;
		FScopedFeatureConfigOverride& operator=(const FScopedFeatureConfigOverride&) = delete;

		~FScopedFeatureConfigOverride()
		{
			if (bHadContext)
			{
				const UObject* Ctx = WorldContext.Get();
				if (!Ctx || Ctx->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)) return;
				UHB_DeveloperSettings::ClearRuntimeConfigOverride(Ctx);
			}
			else
			{
				UHB_DeveloperSettings::ClearRuntimeConfigOverride(nullptr);
			}
		}
	};

	class FAuditMockInventoryAdapter final : public IHB_InventoryAdapter
	{
	public:
		int32 Money = 0;
		bool bAllowBuildingAfford = true;
		mutable bool bSawDuplicateTemplateTag = false;
		mutable int32 LastHasTemplateReqCount = 0;
		int32 LastConsumeTemplateReqCount = 0;
		TMap<FGameplayTag, int32> Items;
		FSimpleMulticastDelegate OnInventoryChanged;
		FSimpleMulticastDelegate OnMoneyChanged;

		int32 GetItemCount(const FGameplayTag& ItemTag) const
		{
			const int32* Found = Items.Find(ItemTag);
			return Found ? *Found : 0;
		}

		virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
			return GetItemCount(ItemTag) >= Quantity;
		}

		virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			if (!HasItem(PC, ItemTag, Quantity)) return false;
			int32& Count = Items.FindChecked(ItemTag);
			Count -= Quantity;
			if (Count <= 0) Items.Remove(ItemTag);
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override
		{
			if (!PC || !ItemTag.IsValid() || Quantity <= 0) return false;
			Items.FindOrAdd(ItemTag) += Quantity;
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& InItems) const override
		{
			(void)InItems;
			return PC != nullptr;
		}

		virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& InItems) override
		{
			if (!CanAddItems(PC, InItems)) return false;
			for (const TPair<FGameplayTag, int32>& Pair : InItems)
			{
				if (Pair.Key.IsValid() && Pair.Value > 0) Items.FindOrAdd(Pair.Key) += Pair.Value;
			}
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual bool CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const override
		{
			(void)AssetId;
			(void)ItemTag;
			return PC != nullptr && bAllowBuildingAfford;
		}

		virtual void OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
			(void)PC;
			(void)AssetId;
			(void)ItemTag;
		}

		virtual void OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override
		{
			(void)PC;
			(void)AssetId;
			(void)ItemTag;
		}

		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override
		{
			(void)PC;
			return {};
		}

		virtual bool HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 InMoney) const override
		{
			LastHasTemplateReqCount = Requirements.Num();
			TSet<FGameplayTag> SeenTags;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (SeenTags.Contains(Req.ItemTag)) bSawDuplicateTemplateTag = true;
				SeenTags.Add(Req.ItemTag);
			}
			if (!PC || Money < InMoney) return false;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0 && !HasItem(PC, Req.ItemTag, Req.Count)) return false;
			}
			return true;
		}

		virtual bool ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 InMoney) override
		{
			LastConsumeTemplateReqCount = Requirements.Num();
			if (!HasTemplateResources(PC, Requirements, InMoney)) return false;
			Money -= InMoney;
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				if (Req.ItemTag.IsValid() && Req.Count > 0) ConsumeItem(PC, Req.ItemTag, Req.Count);
			}
			if (InMoney > 0) OnMoneyChanged.Broadcast();
			return true;
		}

		virtual bool RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 InMoney, float RefundRatio) override
		{
			if (!PC) return false;
			const float ClampedRatio = FMath::Clamp(RefundRatio, 0.0f, 1.0f);
			Money += FMath::FloorToInt(static_cast<float>(InMoney) * ClampedRatio);
			for (const FHB_InventoryResourceRequirement& Req : Requirements)
			{
				const int32 RefundCount = FMath::FloorToInt(static_cast<float>(Req.Count) * ClampedRatio);
				if (Req.ItemTag.IsValid() && RefundCount > 0) Items.FindOrAdd(Req.ItemTag) += RefundCount;
			}
			OnMoneyChanged.Broadcast();
			OnInventoryChanged.Broadcast();
			return true;
		}

		virtual int32 GetPlayerMoney(APlayerController* PC) const override { return PC ? Money : 0; }

		virtual bool CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity = 1) const override
		{
			(void)AssetId;
			(void)ItemTag;
			(void)Quantity;
			return PC != nullptr && bAllowBuildingAfford;
		}

		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override { (void)PC; return OnInventoryChanged.Add(Callback); }
		virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override { (void)PC; OnInventoryChanged.Remove(Handle); }
		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override { (void)PC; return OnMoneyChanged.Add(Callback); }
		virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override { (void)PC; OnMoneyChanged.Remove(Handle); }
	};

	static void SetLargeSquareBoundary(AParcelRuntimeActor* Parcel, float HalfExtent = 20000.f)
	{
		if (!Parcel) return;
		FParcelDefinition Def = Parcel->GetParcelDefinition();
		Def.Boundary.bClosed = true;
		Def.Boundary.Points.Reset();
		Def.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-HalfExtent, -HalfExtent), 0.f));
		Def.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(HalfExtent, -HalfExtent), 0.f));
		Def.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(HalfExtent, HalfExtent), 0.f));
		Def.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-HalfExtent, HalfExtent), 0.f));
		Parcel->SetParcelDefinition(Def);
	}

	static bool RegisterTransientTemplateInRegistry(
		UHBT_TemplateRegistry* Registry,
		const FPrimaryAssetId& TemplateId,
		UHBT_TemplateAssetDefinition* TemplateDef)
	{
		if (!Registry || !TemplateId.IsValid() || !TemplateDef) return false;
		FMapProperty* MapProp = FindFProperty<FMapProperty>(UHBT_TemplateRegistry::StaticClass(), TEXT("AssetIdToDefinition"));
		if (!MapProp) return false;
		auto* MapPtr = MapProp->ContainerPtrToValuePtr<TMap<FPrimaryAssetId, TObjectPtr<UHBT_TemplateAssetDefinition>>>(Registry);
		if (!MapPtr) return false;
		MapPtr->Add(TemplateId, TemplateDef);
		return Registry->FindByAssetId(TemplateId) == TemplateDef;
	}

	static bool RegisterTransientBuildingAssetInRegistry(
		UHB_BuildAssetRegistry* Registry,
		const FPrimaryAssetId& AssetId,
		UBuildingAssetDefinition* AssetDef)
	{
		if (!Registry || !AssetId.IsValid() || !AssetDef) return false;
		FMapProperty* MapProp = FindFProperty<FMapProperty>(UHB_BuildAssetRegistry::StaticClass(), TEXT("CachedDefinitions"));
		if (!MapProp) return false;
		auto* MapPtr = MapProp->ContainerPtrToValuePtr<TMap<FPrimaryAssetId, TObjectPtr<UBuildingAssetDefinition>>>(Registry);
		if (!MapPtr) return false;
		MapPtr->Add(AssetId, AssetDef);
		return Registry->FindAssetDefinition(AssetId) == AssetDef;
	}

	static TArray<uint8> MakeRawHBS1Bytes(uint8 Flags, int32 FertDays, const FString& TagStr)
	{
		FTCHARToUTF8 Utf8(*TagStr);
		const uint16 TagLen = static_cast<uint16>(Utf8.Length());
		TArray<uint8> Bytes;
		Bytes.Reserve(11 + TagLen);
		Bytes.Add(static_cast<uint8>('H'));
		Bytes.Add(static_cast<uint8>('B'));
		Bytes.Add(static_cast<uint8>('S'));
		Bytes.Add(static_cast<uint8>('1'));
		Bytes.Add(Flags);
		const uint32 DaysLE = static_cast<uint32>(FertDays);
		Bytes.Add(static_cast<uint8>(DaysLE & 0xFF));
		Bytes.Add(static_cast<uint8>((DaysLE >> 8) & 0xFF));
		Bytes.Add(static_cast<uint8>((DaysLE >> 16) & 0xFF));
		Bytes.Add(static_cast<uint8>((DaysLE >> 24) & 0xFF));
		Bytes.Add(static_cast<uint8>(TagLen & 0xFF));
		Bytes.Add(static_cast<uint8>((TagLen >> 8) & 0xFF));
		if (TagLen > 0)
		{
			const int32 Offset = Bytes.AddUninitialized(TagLen);
			FMemory::Memcpy(Bytes.GetData() + Offset, Utf8.Get(), TagLen);
		}
		return Bytes;
	}
}

// =====================================================================================================
// Test 1: P0-03 / P0-04 — Transform Sanitization & Cascade Bounds / Sibling Socket Double-Occupancy
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P0_TransformSanitizationAndCascadeBoundsTest,
	"HomelandBuilder.Audit.P0_TransformSanitizationAndCascadeBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P0_TransformSanitizationAndCascadeBoundsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateStandaloneTestWorld();
	if (!TestNotNull(TEXT("Standalone test world"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Test parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}
	HB_AuditRemediationTestsInternal::SetLargeSquareBoundary(Parcel);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	UBuildingAssetDefinition* WallDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Wall.DA_HB_Wall"));
	UBuildingAssetDefinition* CeilingDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Ceiling.DA_HB_Ceiling"));
	UBuildingAssetDefinition* CeilingDecorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_CeilingDecor.DA_HB_CeilingDecor"));
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("SnapReg"), SnapReg) || !TestNotNull(TEXT("RepComp"), RepComp)
		|| !TestNotNull(TEXT("DA_HB_Wall"), WallDef) || !TestNotNull(TEXT("DA_HB_Ceiling"), CeilingDef) || !TestNotNull(TEXT("DA_HB_CeilingDecor"), CeilingDecorDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	auto MakeBaseWallReq = [&]() -> FBuildAuthorityPlacementRequest
	{
		FBuildAuthorityPlacementRequest Req;
		Req.ParcelId = FParcelId(ParcelGuid);
		Req.ObjectId = FPlacedObjectId(FGuid::NewGuid());
		Req.AssetId = WallDef->GetPrimaryAssetId();
		Req.RequestedTransform.Location = FVector(100.0, 200.0, 0.0);
		Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
		Req.RequestedTransform.Scale3D = FVector::OneVector;
		return Req;
	};

	int32 OutRev = 0;

	// 1. Reject NaN Location
	{
		FBuildAuthorityPlacementRequest Req = MakeBaseWallReq();
		Req.RequestedTransform.Location = FVector(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0);
		const FBuildResult Res = Authority->TryApplySystemPlacement(Req, OutRev);
		TestFalse(TEXT("NaN location rejected"), Res.bSuccess);
		TestEqual(TEXT("NaN location returns Invalid"), Res.ValidationResult, EBuildValidationResult::Invalid);
	}

	// 2. Reject +Inf Location
	{
		FBuildAuthorityPlacementRequest Req = MakeBaseWallReq();
		Req.RequestedTransform.Location = FVector(std::numeric_limits<double>::infinity(), 0.0, 0.0);
		const FBuildResult Res = Authority->TryApplySystemPlacement(Req, OutRev);
		TestFalse(TEXT("Inf location rejected"), Res.bSuccess);
		TestEqual(TEXT("Inf location returns Invalid"), Res.ValidationResult, EBuildValidationResult::Invalid);
	}

	// 3. Reject extreme Scale3D (0.0001 and 1000.0)
	{
		FBuildAuthorityPlacementRequest TinyReq = MakeBaseWallReq();
		TinyReq.RequestedTransform.Scale3D = FVector(0.0001, 0.0001, 0.0001);
		const FBuildResult TinyRes = Authority->TryApplySystemPlacement(TinyReq, OutRev);
		TestFalse(TEXT("Tiny Scale3D (0.0001) rejected"), TinyRes.bSuccess);
		TestEqual(TEXT("Tiny Scale3D returns Invalid"), TinyRes.ValidationResult, EBuildValidationResult::Invalid);

		FBuildAuthorityPlacementRequest HugeReq = MakeBaseWallReq();
		HugeReq.RequestedTransform.Scale3D = FVector(1000.0, 1000.0, 1000.0);
		const FBuildResult HugeRes = Authority->TryApplySystemPlacement(HugeReq, OutRev);
		TestFalse(TEXT("Huge Scale3D (1000.0) rejected"), HugeRes.bSuccess);
		TestEqual(TEXT("Huge Scale3D returns Invalid"), HugeRes.ValidationResult, EBuildValidationResult::Invalid);
	}

	// 4. Reject CascadeChildren exceeding HB_WireLimits::MaxCascadeChildren (32)
	{
		FBuildAuthorityPlacementRequest OverflowReq = MakeBaseWallReq();
		for (int32 i = 0; i < HB_WireLimits::MaxCascadeChildren + 1; ++i)
		{
			FPlacedObjectRecord Child;
			Child.ParcelId = FParcelId(ParcelGuid);
			Child.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			Child.AssetId = CeilingDecorDef->GetPrimaryAssetId();
			Child.Transform.Scale3D = FVector::OneVector;
			OverflowReq.CascadeChildren.Add(Child);
		}
		const FBuildResult OverflowRes = Authority->TryApplySystemPlacement(OverflowReq, OutRev);
		TestFalse(TEXT("CascadeChildren > 32 rejected"), OverflowRes.bSuccess);
		TestEqual(TEXT("CascadeChildren > 32 returns Invalid"), OverflowRes.ValidationResult, EBuildValidationResult::Invalid);
	}

	// 5. Reject sibling socket double-occupancy on SingleExclusive Ceiling_Lamp_Center and roll back SnapRegistry
	{
		const FPlacedObjectId WallId(FGuid::NewGuid());
		const FPlacedObjectId CeilingId(FGuid::NewGuid());
		const FPlacedObjectId LampAId(FGuid::NewGuid());
		const FPlacedObjectId LampBId(FGuid::NewGuid());

		FBuildAuthorityPlacementRequest DupSocketReq = MakeBaseWallReq();
		DupSocketReq.ObjectId = WallId;

		FPlacedObjectRecord CeilingRec;
		CeilingRec.ParcelId = FParcelId(ParcelGuid);
		CeilingRec.ObjectId = CeilingId;
		CeilingRec.AssetId = CeilingDef->GetPrimaryAssetId();
		CeilingRec.Transform.Location = FVector(100.0, 10.0, 300.0);
		CeilingRec.Transform.Rotation = FRotator::ZeroRotator;
		CeilingRec.Transform.Scale3D = FVector::OneVector;
		DupSocketReq.CascadeChildren.Add(CeilingRec);

		// Two sibling CeilingDecor children competing for the single Ceiling_Lamp_Center socket
		for (const FPlacedObjectId& LampId : { LampAId, LampBId })
		{
			FPlacedObjectRecord LampRec;
			LampRec.ParcelId = FParcelId(ParcelGuid);
			LampRec.ObjectId = LampId;
			LampRec.AssetId = CeilingDecorDef->GetPrimaryAssetId();
			LampRec.Transform.Location = FVector(100.0, 10.0, 290.0);
			LampRec.Transform.Rotation = FRotator::ZeroRotator;
			LampRec.Transform.Scale3D = FVector::OneVector;
			DupSocketReq.CascadeChildren.Add(LampRec);
		}

		const FBuildResult DupSocketRes = Authority->TryApplySystemPlacement(DupSocketReq, OutRev);
		TestFalse(TEXT("Sibling socket double-occupancy rejected"), DupSocketRes.bSuccess);
		TestEqual(TEXT("Sibling socket double-occupancy returns RuleRejected"), DupSocketRes.ValidationResult, EBuildValidationResult::RuleRejected);
		TestEqual(TEXT("Rejected cascade leaves 0 items in RepComp"), RepComp->GetItemCount(), 0);
		TestFalse(TEXT("Rejected cascade unregisters Wall from SnapRegistry"), SnapReg->IsProviderRegistered(WallId.Value));
		TestFalse(TEXT("Rejected cascade unregisters Ceiling from SnapRegistry"), SnapReg->IsProviderRegistered(CeilingId.Value));

		// Positive control: identical Wall -> Ceiling -> 1x CeilingDecor succeeds cleanly
		FBuildAuthorityPlacementRequest ValidCascadeReq = DupSocketReq;
		ValidCascadeReq.CascadeChildren.Pop();
		const FBuildResult ValidCascadeRes = Authority->TryApplySystemPlacement(ValidCascadeReq, OutRev);
		TestTrue(TEXT("Valid 3-level cascade (Wall -> Ceiling -> 1x CeilingDecor) succeeds"), ValidCascadeRes.bSuccess);
		TestEqual(TEXT("Valid cascade stores 3 items in RepComp"), RepComp->GetItemCount(), 3);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// =====================================================================================================
// Test 2: P0-09 — SystemPlaced Budget No-Refund & Basic Crop Harvest When bEnableDemolish=false
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P0_SystemPlacedBudgetNoRefundAndBasicHarvestTest,
	"HomelandBuilder.Audit.P0_SystemPlacedBudgetNoRefundAndBasicHarvest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P0_SystemPlacedBudgetNoRefundAndBasicHarvestTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	HB_AuditRemediationTestsInternal::FScopedStandaloneGameWorld ScopedWorld(TEXT("HBAuditBudgetHarvestWorld"));
	UWorld* World = ScopedWorld.World;
	if (!TestNotNull(TEXT("World"), World)) return false;

	TSharedRef<HB_AuditRemediationTestsInternal::FAuditMockInventoryAdapter> MockInv =
		MakeShared<HB_AuditRemediationTestsInternal::FAuditMockInventoryAdapter>();
	FHB_ScopedInventoryAdapter ScopedInv(MockInv, World);

	FHB_FeatureConfig Config;
	Config.BuildPlacement.bEnablePlacementBudget = true;
	Config.BuildPlacement.GlobalPlacementBudgetCostScale = 1.0f;
	Config.BuildEditing.bEnableDemolish = true;
	Config.Farming.bEnableFarmingSystem = true;
	HB_AuditRemediationTestsInternal::FScopedFeatureConfigOverride ScopedConfig(Config, World);

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 100);
	if (!TestNotNull(TEXT("Parcel"), Parcel)) return false;
	HB_AuditRemediationTestsInternal::SetLargeSquareBoundary(Parcel);

	FParcelRuntimeState InitialState = Parcel->GetRuntimeState();
	InitialState.BudgetTotal = 100;
	InitialState.BudgetRemaining = 50;
	Parcel->SetRuntimeState(InitialState);

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	UBuildingAssetDefinition* FloorDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Floor.DA_HB_Floor"));
	if (!TestNotNull(TEXT("Authority"), Authority) || !TestNotNull(TEXT("FarmSub"), FarmSub)
		|| !TestNotNull(TEXT("RepComp"), RepComp) || !TestNotNull(TEXT("DA_HB_Floor"), FloorDef))
	{
		return false;
	}

	Authority->SetWorldPlacementBudgetCostOverride(10);
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	// Part A: SystemPlaced deducts 0 budget and refunds 0 budget on player removal
	const FPlacedObjectId SysFloorId(FGuid::NewGuid());
	FBuildAuthorityPlacementRequest SysReq;
	SysReq.ParcelId = FParcelId(ParcelGuid);
	SysReq.ObjectId = SysFloorId;
	SysReq.AssetId = FloorDef->GetPrimaryAssetId();
	SysReq.RequestedTransform.Location = FVector(0.0, 0.0, 0.0);
	SysReq.RequestedTransform.Rotation = FRotator::ZeroRotator;
	SysReq.RequestedTransform.Scale3D = FVector::OneVector;

	int32 OutRev = 0;
	const FBuildResult SysPlaceRes = Authority->TryApplySystemPlacement(SysReq, OutRev);
	TestTrue(TEXT("SystemPlaced floor succeeds"), SysPlaceRes.bSuccess);
	TestEqual(TEXT("SystemPlaced deducts 0 parcel budget"), Parcel->GetRuntimeState().BudgetRemaining, 50);

	FPlacedObjectRecord SysRecord;
	if (TestTrue(TEXT("SystemPlaced record stored in RepComp"), RepComp->FindRecord(SysFloorId, SysRecord)))
	{
		TestTrue(TEXT("SystemPlaced flag stamped"), (SysRecord.Flags & HB_PlacedObjectFlags::SystemPlaced) != 0);
		TestFalse(TEXT("ConsumedParcelBudget flag NOT stamped on SystemPlaced"), (SysRecord.Flags & HB_PlacedObjectFlags::ConsumedParcelBudget) != 0);
	}

	FBuildAuthorityRemovalRequest RemSysReq;
	RemSysReq.ParcelId = FParcelId(ParcelGuid);
	RemSysReq.ObjectId = SysFloorId;
	RemSysReq.AssetId = FloorDef->GetPrimaryAssetId();
	RemSysReq.ClientRevision = RepComp->GetLayoutRevision();
	const FBuildResult RemSysRes = Authority->TryApplyRemoval(RemSysReq, PC, OutRev);
	TestTrue(TEXT("Removing SystemPlaced floor succeeds"), RemSysRes.bSuccess);
	TestEqual(TEXT("Removing SystemPlaced object refunds 0 parcel budget"), Parcel->GetRuntimeState().BudgetRemaining, 50);

	// Contrast check: player placement deducts 10 and refunds 10 on removal
	const FPlacedObjectId PlayerFloorId(FGuid::NewGuid());
	FBuildAuthorityPlacementRequest PlayerReq = SysReq;
	PlayerReq.ObjectId = PlayerFloorId;
	PlayerReq.ClientRevision = RepComp->GetLayoutRevision();
	const FBuildResult PlayerPlaceRes = Authority->TryApplyPlacement(PlayerReq, PC, OutRev);
	TestTrue(TEXT("Player-placed floor succeeds"), PlayerPlaceRes.bSuccess);
	TestEqual(TEXT("Player-placed floor deducts 10 parcel budget"), Parcel->GetRuntimeState().BudgetRemaining, 40);

	FBuildAuthorityRemovalRequest RemPlayerReq;
	RemPlayerReq.ParcelId = FParcelId(ParcelGuid);
	RemPlayerReq.ObjectId = PlayerFloorId;
	RemPlayerReq.AssetId = FloorDef->GetPrimaryAssetId();
	RemPlayerReq.ClientRevision = RepComp->GetLayoutRevision();
	const FBuildResult RemPlayerRes = Authority->TryApplyRemoval(RemPlayerReq, PC, OutRev);
	TestTrue(TEXT("Removing player-placed floor succeeds"), RemPlayerRes.bSuccess);
	TestEqual(TEXT("Removing player-placed floor refunds 10 parcel budget"), Parcel->GetRuntimeState().BudgetRemaining, 50);

	// Part B: Basic crop harvest succeeds even when bEnableDemolish = false
	Config.BuildEditing.bEnableDemolish = false;
	ScopedConfig.Update(Config);

	const FGameplayTag YieldTag = HB_Tags::Asset::Decoration;
	UHBF_PlantAssetDefinition* BasicCropDef = NewObject<UHBF_PlantAssetDefinition>(GetTransientPackage(), TEXT("DA_AuditP0BasicCrop"));
	BasicCropDef->CropCategory = EHBF_CropCategory::Basic;
	BasicCropDef->NumGrowthStages = 2;
	BasicCropDef->GrowthDaysPerStage = 1;
	BasicCropDef->bRequiresWater = false;
	FHBF_HarvestYield Yield;
	Yield.ItemTag = YieldTag;
	Yield.MinCount = 2;
	Yield.MaxCount = 2;
	Yield.DropChance = 1.0f;
	BasicCropDef->HarvestYields.Add(Yield);
	FarmSub->RegisterPlantDefinition(BasicCropDef);

	const FPlacedObjectId PlantId(FGuid::NewGuid());
	FPlacedObjectRecord PlantRecord;
	PlantRecord.ParcelId = FParcelId(ParcelGuid);
	PlantRecord.ObjectId = PlantId;
	PlantRecord.AssetId = BasicCropDef->GetPrimaryAssetId();
	PlantRecord.Transform.Location = FVector(0.0, 0.0, 20.0);
	PlantRecord.Transform.Scale3D = FVector::OneVector;
	PlantRecord.Flags = HB_PlacedObjectFlags::SystemPlaced;
	TestTrue(TEXT("Seed mature Basic crop into RepComp"), RepComp->ServerAddItem(PlantRecord));

	FHBF_PlantInstanceData PlantData;
	PlantData.OwningObjectId = PlantId;
	PlantData.OwningParcel = FParcelId(ParcelGuid);
	PlantData.AssetId = BasicCropDef->GetPrimaryAssetId();
	PlantData.DaysGrown = 2;
	PlantData.bIsDead = false;
	PlantData.bSystemSpawned = false;
	FarmSub->SetPlantData(PlantId, PlantData);
	TestTrue(TEXT("Basic crop is ready to harvest"), FarmSub->IsPlantReadyToHarvest(PlantId));

	// Sanity check: regular demolish IS blocked when bEnableDemolish = false
	FBuildAuthorityRemovalRequest BlockedDemolishReq;
	BlockedDemolishReq.ParcelId = FParcelId(ParcelGuid);
	BlockedDemolishReq.ObjectId = PlantId;
	BlockedDemolishReq.AssetId = BasicCropDef->GetPrimaryAssetId();
	BlockedDemolishReq.ClientRevision = RepComp->GetLayoutRevision();
	const FBuildResult BlockedRes = Authority->TryApplyRemoval(BlockedDemolishReq, PC, OutRev);
	TestFalse(TEXT("Player demolish blocked while bEnableDemolish=false"), BlockedRes.bSuccess);

	const bool bHarvested = FarmSub->TryHarvestPlant(PlantId, PC, nullptr);
	TestTrue(TEXT("Basic crop harvest succeeds despite bEnableDemolish=false"), bHarvested);
	TestFalse(TEXT("Basic crop removed from layout after harvest"), RepComp->ContainsObject(PlantId));
	TestEqual(TEXT("Basic crop harvest granted expected yield"), MockInv->GetItemCount(YieldTag), 2);
	TestEqual(TEXT("Basic crop harvest refunded 0 parcel budget"), Parcel->GetRuntimeState().BudgetRemaining, 50);

	return true;
}

// =====================================================================================================
// Test 3: P0-10 — HBT Paid Snapshot Refund & Duplicate ItemTag Aggregation
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P0_TemplatePaidSnapshotRefundAndDuplicateTagsTest,
	"HomelandBuilder.Audit.P0_TemplatePaidSnapshotRefundAndDuplicateTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P0_TemplatePaidSnapshotRefundAndDuplicateTagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	HB_AuditRemediationTestsInternal::FScopedStandaloneGameWorld ScopedWorld(TEXT("HBAuditTemplateSnapshotWorld"));
	UWorld* World = ScopedWorld.World;
	if (!TestNotNull(TEXT("World"), World)) return false;

	TSharedRef<HB_AuditRemediationTestsInternal::FAuditMockInventoryAdapter> MockInv =
		MakeShared<HB_AuditRemediationTestsInternal::FAuditMockInventoryAdapter>();
	FHB_ScopedInventoryAdapter ScopedInv(MockInv, World);

	FHB_FeatureConfig Config;
	Config.TemplateConstruction.bEnableTemplateSystem = true;
	Config.TemplateConstruction.bEnableTemplateResourceCost = true;
	Config.TemplateConstruction.bEnableTemplateOrderCancellation = true;
	Config.TemplateConstruction.GlobalTemplateCostScale = 1.0f;
	Config.TemplateConstruction.GlobalTemplateRefundRatioScale = 1.0f;
	HB_AuditRemediationTestsInternal::FScopedFeatureConfigOverride ScopedConfig(Config, World);

	UHBT_TemplateRegistry* TemplateRegistry = ScopedWorld.GameInstance->GetSubsystem<UHBT_TemplateRegistry>();
	UHBT_TemplateAuthorityService* AuthorityService = World->GetSubsystem<UHBT_TemplateAuthorityService>();
	UHBT_TemplateParcelRegistry* ParcelRegistry = UHBT_TemplateParcelRegistry::Get(World);
	if (!TestNotNull(TEXT("TemplateRegistry"), TemplateRegistry)
		|| !TestNotNull(TEXT("AuthorityService"), AuthorityService)
		|| !TestNotNull(TEXT("ParcelRegistry"), ParcelRegistry))
	{
		return false;
	}

	const FGameplayTag WoodTag = HB_Tags::Surface::Table;
	UHBT_TemplateAssetDefinition* TemplateDef =
		NewObject<UHBT_TemplateAssetDefinition>(TemplateRegistry, TEXT("DA_AuditP0PaidSnapshotTemplate"));
	TemplateDef->PriceMoney = 200;
	TemplateDef->RefundRatio = 1.0f;
	TemplateDef->DaysToBuild = 2;

	// Intentionally declare duplicate ItemTags (3 + 5 = 8 total) to verify aggregation
	FHBT_ResourceRequirement ReqA;
	ReqA.ItemTag = WoodTag;
	ReqA.Count = 3;
	FHBT_ResourceRequirement ReqB;
	ReqB.ItemTag = WoodTag;
	ReqB.Count = 5;
	TemplateDef->Resources.Add(ReqA);
	TemplateDef->Resources.Add(ReqB);

	const FPrimaryAssetId TemplateId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_AuditP0PaidSnapshotTemplate")));
	if (!TestTrue(TEXT("Registered transient template definition"),
		HB_AuditRemediationTestsInternal::RegisterTransientTemplateInRegistry(TemplateRegistry, TemplateId, TemplateDef)))
	{
		return false;
	}

	const FParcelId ParcelId(FGuid::NewGuid());
	AHBT_TemplateParcelActor* Parcel = World->SpawnActor<AHBT_TemplateParcelActor>();
	if (!TestNotNull(TEXT("TemplateParcel"), Parcel)) return false;
	FParcelDefinition ParcelDef;
	ParcelDef.ParcelId = ParcelId;
	Parcel->SetParcelDefinition(ParcelDef);
	ParcelRegistry->RegisterParcel(Parcel);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;
	PC->Possess(Pawn);

	UHBT_OrderReplicationComponent* OrderComp = Parcel->GetTemplateOrderReplicationComponent();
	if (!TestNotNull(TEXT("OrderComp"), OrderComp)) return false;

	// 1. Duplicate ItemTag aggregation: 5 items >= 3 and >= 5 individually, but < 8 aggregated -> MUST reject!
	MockInv->Money = 500;
	MockInv->Items.Add(WoodTag, 5);
	const FHBT_TemplateResult InsufficientRes = AuthorityService->TryPlaceOrder(ParcelId, TemplateId, PC);
	TestFalse(TEXT("Insufficient aggregated duplicate ItemTag rejected"), InsufficientRes.bSuccess);
	TestFalse(TEXT("Adapter never received duplicate ItemTags"), MockInv->bSawDuplicateTemplateTag);
	TestEqual(TEXT("Adapter received 1 aggregated requirement entry"), MockInv->LastHasTemplateReqCount, 1);
	TestEqual(TEXT("Money untouched on rejection"), MockInv->Money, 500);
	TestEqual(TEXT("Items untouched on rejection"), MockInv->GetItemCount(WoodTag), 5);

	// 2. Place order at GlobalTemplateCostScale = 0.5 (pays 100 money + 4 aggregated wood)
	Config.TemplateConstruction.GlobalTemplateCostScale = 0.5f;
	ScopedConfig.Update(Config);
	MockInv->Money = 500;
	MockInv->Items.Add(WoodTag, 10);

	const FHBT_TemplateResult PlaceRes = AuthorityService->TryPlaceOrder(ParcelId, TemplateId, PC);
	TestTrue(TEXT("Place order succeeds at 0.5x cost scale"), PlaceRes.bSuccess);
	TestEqual(TEXT("Money deducted at 0.5x scale (500 -> 400)"), MockInv->Money, 400);
	TestEqual(TEXT("Aggregated items deducted at 0.5x scale (10 -> 6)"), MockInv->GetItemCount(WoodTag), 6);

	const FHBT_TemplateOrder ActiveOrder = OrderComp->GetOrder();
	TestTrue(TEXT("Order recorded paid snapshot"), ActiveOrder.bHasPaidSnapshot);
	TestEqual(TEXT("Order persisted PaidMoney=100"), ActiveOrder.PaidMoney, 100);
	TestEqual(TEXT("Order persisted 1 aggregated PaidResources entry"), ActiveOrder.PaidResources.Num(), 1);
	if (ActiveOrder.PaidResources.Num() == 1)
	{
		TestEqual(TEXT("PaidResources[0].ItemTag matches WoodTag"), ActiveOrder.PaidResources[0].ItemTag, WoodTag);
		TestEqual(TEXT("PaidResources[0].Count equals 4"), ActiveOrder.PaidResources[0].Count, 4);
	}

	// 3. Raise GlobalTemplateCostScale to 2.0 before cancelling -> refund MUST use paid snapshot (100 money, 4 wood), NOT 400 money / 16 wood!
	Config.TemplateConstruction.GlobalTemplateCostScale = 2.0f;
	ScopedConfig.Update(Config);

	const FHBT_TemplateResult CancelRes = AuthorityService->TryCancelOrder(ParcelId, PC);
	TestTrue(TEXT("Cancel order succeeds after cost scale increase"), CancelRes.bSuccess);
	TestFalse(TEXT("Order cleared after cancel"), OrderComp->HasActiveOrder());
	TestEqual(TEXT("Money refunded strictly from paid snapshot (400 + 100 = 500)"), MockInv->Money, 500);
	TestEqual(TEXT("Items refunded strictly from paid snapshot (6 + 4 = 10)"), MockInv->GetItemCount(WoodTag), 10);

	return true;
}

// =====================================================================================================
// Test 4: P0-11 — Deterministic Layout Hash & UHB_SaveGame::ApplyToParcel Sanitization + Migration
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P0_SaveGameRecoveryAndDeterministicHashTest,
	"HomelandBuilder.Audit.P0_SaveGameRecoveryAndDeterministicHash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P0_SaveGameRecoveryAndDeterministicHashTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Part A: CalculateLayoutHash() is deterministic and sensitive to Rotation, Scale3D, Flags, and RuntimeState
	FBuildLayoutState BaseLayout;
	BaseLayout.ParcelId = FParcelId(FGuid::NewGuid());
	BaseLayout.Revision = 3;

	FPlacedObjectRecord BaseRec;
	BaseRec.ParcelId = BaseLayout.ParcelId;
	BaseRec.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	BaseRec.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_AuditHashAsset")));
	BaseRec.Transform.Location = FVector(100.0, 200.0, 0.0);
	BaseRec.Transform.Rotation = FRotator(0.0, 0.0, 0.0);
	BaseRec.Transform.Scale3D = FVector::OneVector;
	BaseRec.VariantBits = 1;
	BaseRec.Flags = HB_PlacedObjectFlags::None;
	BaseRec.Revision = 1;
	BaseRec.RuntimeState = { 1, 2, 3 };
	BaseLayout.PlacedObjects.Add(BaseRec);

	const int64 Hash1 = BaseLayout.CalculateLayoutHash();
	const int64 Hash2 = BaseLayout.CalculateLayoutHash();
	TestEqual(TEXT("CalculateLayoutHash is deterministic"), Hash1, Hash2);
	TestTrue(TEXT("CalculateLayoutHash is non-zero"), Hash1 != 0);

	{
		FBuildLayoutState MutRot = BaseLayout;
		MutRot.PlacedObjects[0].Transform.Rotation.Yaw = 90.0;
		TestTrue(TEXT("Rotation change alters layout hash"), MutRot.CalculateLayoutHash() != Hash1);
	}
	{
		FBuildLayoutState MutScale = BaseLayout;
		MutScale.PlacedObjects[0].Transform.Scale3D = FVector(2.0, 1.0, 1.0);
		TestTrue(TEXT("Scale3D change alters layout hash"), MutScale.CalculateLayoutHash() != Hash1);
	}
	{
		FBuildLayoutState MutFlags = BaseLayout;
		MutFlags.PlacedObjects[0].Flags = HB_PlacedObjectFlags::SystemPlaced;
		TestTrue(TEXT("Flags change alters layout hash"), MutFlags.CalculateLayoutHash() != Hash1);
	}
	{
		FBuildLayoutState MutState = BaseLayout;
		MutState.PlacedObjects[0].RuntimeState = { 1, 2, 4 };
		TestTrue(TEXT("RuntimeState change alters layout hash"), MutState.CalculateLayoutHash() != Hash1);
	}

	// Part B: UHB_SaveGame::ApplyToParcel automatically runs sanitization & migration (in-memory, zero disk writes)
	UWorld* World = FHB_TestScaffolding::CreateStandaloneTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 100);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_SaveGame* SaveGame = NewObject<UHB_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), SaveGame))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FGuid SharedDuplicateGuid = FGuid::NewGuid();
	FHB_ParcelSaveEntry CorruptedEntry;
	CorruptedEntry.ParcelId = FParcelId(ParcelGuid);
	CorruptedEntry.BudgetTotal = 100;
	CorruptedEntry.BudgetRemaining = 250; // exceeds BudgetTotal -> clamped to 100
	CorruptedEntry.LayoutRevision = -5;   // negative -> clamped
	CorruptedEntry.LayoutChecksum = 0u;   // legacy unchecked entry entering recovery pipeline

	// Record 0: NaN location, extreme scale (500.0), oversized RuntimeState (>4096 bytes)
	FPlacedObjectRecord RecBadTransform;
	RecBadTransform.ParcelId = FParcelId(ParcelGuid);
	RecBadTransform.ObjectId = FPlacedObjectId(SharedDuplicateGuid);
	RecBadTransform.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_AuditValidA")));
	RecBadTransform.Transform.Location = FVector(std::numeric_limits<double>::quiet_NaN(), 10.0, 0.0);
	RecBadTransform.Transform.Scale3D = FVector(500.0, 500.0, 500.0);
	RecBadTransform.RuntimeState.SetNumZeroed(HB_WireLimits::MaxRuntimeStateBytes + 128);
	CorruptedEntry.PlacedObjects.Add(RecBadTransform);

	// Record 1: duplicate ObjectId + dangling AttachedSocketHandle
	FPlacedObjectRecord RecDupAndDangling;
	RecDupAndDangling.ParcelId = FParcelId(ParcelGuid);
	RecDupAndDangling.ObjectId = FPlacedObjectId(SharedDuplicateGuid);
	RecDupAndDangling.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_AuditValidB")));
	RecDupAndDangling.Transform.Location = FVector(50.0, 50.0, 0.0);
	RecDupAndDangling.Transform.Scale3D = FVector::OneVector;
	RecDupAndDangling.AttachedSocketHandle = FHB_SnapSocketHandle(FGuid::NewGuid(), 0);
	CorruptedEntry.PlacedObjects.Add(RecDupAndDangling);

	// Record 2: invalid empty AssetId -> must be dropped
	FPlacedObjectRecord RecInvalidAsset;
	RecInvalidAsset.ParcelId = FParcelId(ParcelGuid);
	RecInvalidAsset.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	RecInvalidAsset.AssetId = FPrimaryAssetId();
	CorruptedEntry.PlacedObjects.Add(RecInvalidAsset);

	SaveGame->Parcels.Add(CorruptedEntry);

	const bool bApplied = SaveGame->ApplyToParcel(Parcel);
	TestTrue(TEXT("ApplyToParcel succeeds after sanitizing corrupted records"), bApplied);

	const FBuildLayoutState RestoredLayout = Parcel->GetLayoutState();
	TestEqual(TEXT("Invalid AssetId dropped; 2 valid records retained"), RestoredLayout.PlacedObjects.Num(), 2);
	TestEqual(TEXT("BudgetRemaining clamped to BudgetTotal (100)"), Parcel->GetRuntimeState().BudgetRemaining, 100);
	TestTrue(TEXT("Restored layout revision is positive/monotonic"), RestoredLayout.Revision >= 1);

	if (RestoredLayout.PlacedObjects.Num() == 2)
	{
		const FPlacedObjectRecord& R0 = RestoredLayout.PlacedObjects[0];
		const FPlacedObjectRecord& R1 = RestoredLayout.PlacedObjects[1];
		TestTrue(TEXT("Duplicate ObjectIds remapped to distinct GUIDs"), R0.ObjectId.Value != R1.ObjectId.Value);
		TestFalse(TEXT("NaN location repaired"), R0.Transform.Location.ContainsNaN());
		TestTrue(TEXT("Extreme Scale3D clamped to <= 100.0"), R0.Transform.Scale3D.X <= 100.0 && R0.Transform.Scale3D.Y <= 100.0 && R0.Transform.Scale3D.Z <= 100.0);
		TestEqual(TEXT("Oversized RuntimeState cleared"), R0.RuntimeState.Num(), 0);
		TestFalse(TEXT("Dangling AttachedSocketHandle cleared"), R1.AttachedSocketHandle.IsValid());
	}

	// Verify CRC checksum tampering detection
	TestTrue(TEXT("CaptureParcel writes non-zero checksum"), SaveGame->CaptureParcel(Parcel));
	if (SaveGame->Parcels.Num() > 0)
	{
		TestTrue(TEXT("Captured LayoutChecksum is non-zero"), SaveGame->Parcels[0].LayoutChecksum != 0u);
		SaveGame->Parcels[0].BudgetRemaining = 1;
		AddExpectedError(TEXT("rejected corrupted save entry"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("ApplyToParcel rejects tampered checksum"), SaveGame->ApplyToParcel(Parcel));
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// =====================================================================================================
// Test 5: P1-10 / P1-11 — SnapRegistry Strict Weak Ordering & AHB_PlacedCeiling Lamp SurfaceNormal
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P1_SnapRegistryStrictWeakOrderingAndCeilingLampTest,
	"HomelandBuilder.Audit.P1_SnapRegistryStrictWeakOrderingAndCeilingLamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P1_SnapRegistryStrictWeakOrderingAndCeilingLampTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Part A: QuerySnapCandidatesPure strict weak ordering across dense nearly-equal angles/distances
	TMap<FGuid, FHB_SnapProviderEntry> Providers;
	constexpr int32 NumProviders = 40;
	for (int32 i = 0; i < NumProviders; ++i)
	{
		const FGuid ProvId(1000u + static_cast<uint32>(i), 2000u, 3000u, static_cast<uint32>(NumProviders - i));
		FHB_SnapProviderEntry Entry;
		// Slightly vary pitch (0.2 deg steps) and X distance (0.4 cm steps) across the old 0.5deg/1cm tolerance chain
		const double PitchDeg = static_cast<double>(i % 15) * 0.2;
		const double DistX = 10.0 + static_cast<double>(i) * 0.4;
		Entry.OwnerTransform = FTransform(FRotator(PitchDeg, 0.0, 0.0), FVector(DistX, 0.0, 0.0), FVector::OneVector);

		FHB_SnapSocket Sock;
		Sock.SocketId = FName(TEXT("SharedSocketName"));
		Sock.LocalOffset = FVector::ZeroVector;
		Sock.SurfaceNormal = EHB_AttachDirection::Up;
		Sock.CategoryTag = HB_Tags::Surface::Table;
		Sock.Priority = 0;
		Entry.SocketLocalDefs.Add(Sock);
		Providers.Add(ProvId, MoveTemp(Entry));
	}

	FHB_SnapQuery Query;
	Query.QueryLocation = FVector::ZeroVector;
	Query.RequiredDirection = EHB_AttachDirection::Down;
	Query.RequiredCategoryTag = HB_Tags::Surface::Table;
	Query.MaxSearchDistance = 500.f;
	Query.MaxAngleDeviationDegrees = 45.f;
	Query.bRequireFree = true;

	TArray<FHB_SnapCandidate> CandidatesA;
	TArray<FHB_SnapCandidate> CandidatesB;
	UHB_SnapRegistry::QuerySnapCandidatesPure(Query, Providers, CandidatesA);
	UHB_SnapRegistry::QuerySnapCandidatesPure(Query, Providers, CandidatesB);

	TestEqual(TEXT("All 40 nearly-equal candidates returned"), CandidatesA.Num(), NumProviders);
	TestEqual(TEXT("Repeated pure query count matches"), CandidatesB.Num(), NumProviders);

	bool bMonotonicOrder = true;
	bool bDeterministicMatch = (CandidatesA.Num() == CandidatesB.Num());
	for (int32 i = 0; i < CandidatesA.Num(); ++i)
	{
		TestTrue(TEXT("Candidate is valid"), CandidatesA[i].bIsValid);
		if (bDeterministicMatch && CandidatesA[i].Handle.ProviderId != CandidatesB[i].Handle.ProviderId)
		{
			bDeterministicMatch = false;
		}
		if (i > 0)
		{
			const int32 PrevAngle = FMath::RoundToInt(CandidatesA[i - 1].AngleDeviation * 2.0f);
			const int32 CurrAngle = FMath::RoundToInt(CandidatesA[i].AngleDeviation * 2.0f);
			const int32 PrevDist = FMath::RoundToInt(CandidatesA[i - 1].Distance);
			const int32 CurrDist = FMath::RoundToInt(CandidatesA[i].Distance);
			if (PrevAngle > CurrAngle || (PrevAngle == CurrAngle && PrevDist > CurrDist))
			{
				bMonotonicOrder = false;
			}
		}
	}
	TestTrue(TEXT("Sorted candidates obey quantized strict weak ordering"), bMonotonicOrder);
	TestTrue(TEXT("Repeated QuerySnapCandidatesPure runs produce identical deterministic order"), bDeterministicMatch);

	// Part B: AHB_PlacedCeiling::Ceiling_Lamp_Center produces world -Z (Down) surface normal
	UWorld* World = FHB_TestScaffolding::CreateStandaloneTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AHB_PlacedCeiling* Ceiling = World->SpawnActor<AHB_PlacedCeiling>(
		AHB_PlacedCeiling::StaticClass(),
		FVector(0.f, 0.f, 300.f),
		FRotator::ZeroRotator);
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Ceiling actor"), Ceiling) || !TestNotNull(TEXT("SnapRegistry"), SnapReg))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const UHB_SnapProviderComponent* SnapProvider = Ceiling->FindComponentByClass<UHB_SnapProviderComponent>();
	if (!TestNotNull(TEXT("Ceiling SnapProvider"), SnapProvider))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const TArray<FHB_SnapSocket> ResolvedSockets = SnapProvider->GetResolvedSockets();
	const FHB_SnapSocket* LampSocket = ResolvedSockets.FindByPredicate(
		[](const FHB_SnapSocket& S) { return S.SocketId == FName(TEXT("Ceiling_Lamp_Center")); });
	if (!TestNotNull(TEXT("Ceiling_Lamp_Center socket exists"), LampSocket))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	TestEqual(TEXT("Ceiling_Lamp_Center SurfaceNormal is Down"), LampSocket->SurfaceNormal, EHB_AttachDirection::Down);
	TestEqual(TEXT("Ceiling_Lamp_Center CategoryTag is Surface.Ceiling"), LampSocket->CategoryTag, FGameplayTag(HB_Tags::Surface::Ceiling));

	const FGuid CeilingId = FGuid::NewGuid();
	SnapReg->RegisterProvider(CeilingId, Ceiling->GetActorTransform(), ResolvedSockets, Ceiling);

	// Ceiling lamp attaches with RequiredDirection=Up (base ceiling is above -> expected socket normal = -Z = Down)
	FHB_SnapQuery LampQuery;
	LampQuery.QueryLocation = FVector(0.f, 0.f, 290.f);
	LampQuery.RequiredDirection = EHB_AttachDirection::Up;
	LampQuery.RequiredCategoryTag = HB_Tags::Surface::Ceiling;
	LampQuery.MaxSearchDistance = 100.f;
	LampQuery.MaxAngleDeviationDegrees = 15.f;
	LampQuery.bRequireFree = true;

	TArray<FHB_SnapCandidate> LampCandidates;
	SnapReg->QuerySnapCandidates(LampQuery, LampCandidates);
	const FHB_SnapCandidate* LampMatch = LampCandidates.FindByPredicate(
		[CeilingId](const FHB_SnapCandidate& C)
		{
			return C.Handle.ProviderId == CeilingId && C.SocketId == FName(TEXT("Ceiling_Lamp_Center"));
		});
	if (TestNotNull(TEXT("Ceiling_Lamp_Center matched for Up attachment"), LampMatch))
	{
		TestTrue(TEXT("Ceiling_Lamp_Center candidate is valid"), LampMatch->bIsValid);
		TestEqual(TEXT("Ceiling_Lamp_Center world normal aligns with -Z (0 deg deviation)"), LampMatch->AngleDeviation, 0.0f, 1e-2f);
	}

	// Negative check: Down attachment expects +Z normal, so Ceiling_Lamp_Center (-Z) must be 180 deg / invalid
	FHB_SnapQuery InvertedQuery = LampQuery;
	InvertedQuery.RequiredDirection = EHB_AttachDirection::Down;
	TArray<FHB_SnapCandidate> InvertedCandidates;
	SnapReg->QuerySnapCandidates(InvertedQuery, InvertedCandidates);
	const FHB_SnapCandidate* InvertedMatch = InvertedCandidates.FindByPredicate(
		[CeilingId](const FHB_SnapCandidate& C)
		{
			return C.Handle.ProviderId == CeilingId && C.SocketId == FName(TEXT("Ceiling_Lamp_Center"));
		});
	if (TestNotNull(TEXT("Ceiling_Lamp_Center inspected under inverted query"), InvertedMatch))
	{
		TestFalse(TEXT("Ceiling_Lamp_Center rejected for Down attachment"), InvertedMatch->bIsValid);
		TestEqual(TEXT("Ceiling_Lamp_Center deviation against +Z is 180 deg"), InvertedMatch->AngleDeviation, 180.0f, 1e-2f);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

// =====================================================================================================
// Test 6: P1-15 — UHB_InstancedLayoutRendererComponent HISM Lifecycle & Reset Without PendingKill Clash
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P1_InstancedLayoutRendererHismLifecycleTest,
	"HomelandBuilder.Audit.P1_InstancedLayoutRendererHismLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P1_InstancedLayoutRendererHismLifecycleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	HB_AuditRemediationTestsInternal::FScopedStandaloneGameWorld ScopedWorld(TEXT("HBAuditHismLifecycleWorld"));
	UWorld* World = ScopedWorld.World;
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(World);
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("BuildAssetRegistry"), AssetReg) || !TestNotNull(TEXT("Engine BasicShapes Cube"), CubeMesh)) return false;

	UBuildingAssetDefinition* IsmAsset = NewObject<UBuildingAssetDefinition>(AssetReg, TEXT("DA_AuditP1HismTestAsset"));
	IsmAsset->RenderMode = EHB_RenderMode::ISM;
	IsmAsset->PreviewMesh = CubeMesh;
	IsmAsset->CollisionProfileName = FName(TEXT("BlockAllDynamic"));
	const FPrimaryAssetId IsmAssetId = IsmAsset->GetPrimaryAssetId();
	if (!TestTrue(TEXT("Registered transient ISM asset definition"),
		HB_AuditRemediationTestsInternal::RegisterTransientBuildingAssetInRegistry(AssetReg, IsmAssetId, IsmAsset)))
	{
		return false;
	}

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel)) return false;

	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	UHB_InstancedLayoutRendererComponent* InstRenderer = Parcel->GetInstancedLayoutRenderer();
	if (!TestNotNull(TEXT("RepComp"), RepComp) || !TestNotNull(TEXT("InstRenderer"), InstRenderer)) return false;

	InstRenderer->BindToReplicationComponent(RepComp);

	const FPlacedObjectId Id0(FGuid::NewGuid());
	const FPlacedObjectId Id1(FGuid::NewGuid());
	const FPlacedObjectId Id2(FGuid::NewGuid());

	auto MakeIsmRec = [&](const FPlacedObjectId& ObjId, const FVector& Loc, int32 VariantBits = 0) -> FPlacedObjectRecord
	{
		FPlacedObjectRecord Rec;
		Rec.ParcelId = FParcelId(ParcelGuid);
		Rec.ObjectId = ObjId;
		Rec.AssetId = IsmAssetId;
		Rec.Transform.Location = Loc;
		Rec.Transform.Rotation = FRotator::ZeroRotator;
		Rec.Transform.Scale3D = FVector::OneVector;
		Rec.VariantBits = VariantBits;
		return Rec;
	};

	// 1. Add 3 ISM instances into bucket (AssetId, Variant=0)
	TestTrue(TEXT("Add ISM instance 0"), RepComp->ServerAddItem(MakeIsmRec(Id0, FVector(0.0, 0.0, 0.0))));
	TestTrue(TEXT("Add ISM instance 1"), RepComp->ServerAddItem(MakeIsmRec(Id1, FVector(200.0, 0.0, 0.0))));
	TestTrue(TEXT("Add ISM instance 2"), RepComp->ServerAddItem(MakeIsmRec(Id2, FVector(400.0, 0.0, 0.0))));
	TestEqual(TEXT("Bucket count is 1"), InstRenderer->GetBucketCount(), 1);
	TestEqual(TEXT("Instance count is 3"), InstRenderer->GetInstanceCount(), 3);
	TestEqual(TEXT("Id0 index is 0"), InstRenderer->FindInstanceIndex(Id0.Value), 0);
	TestEqual(TEXT("Id1 index is 1"), InstRenderer->FindInstanceIndex(Id1.Value), 1);
	TestEqual(TEXT("Id2 index is 2"), InstRenderer->FindInstanceIndex(Id2.Value), 2);

	// 2. Update transform of Id1
	const FVector UpdatedLoc(250.0, 50.0, 0.0);
	TestTrue(TEXT("Update Id1 transform"), RepComp->ServerUpdateTransform(Id1, FTransform(FRotator::ZeroRotator, UpdatedLoc, FVector::OneVector)));
	TestEqual(TEXT("Instance count stays 3 after update"), InstRenderer->GetInstanceCount(), 3);

	TInlineComponentArray<UHierarchicalInstancedStaticMeshComponent*> InitialHisMs;
	Parcel->GetComponents(InitialHisMs);
	if (TestEqual(TEXT("Parcel owns 1 active HISM component"), InitialHisMs.Num(), 1))
	{
		FTransform InstWorldT;
		const int32 Id1Idx = InstRenderer->FindInstanceIndex(Id1.Value);
		if (TestTrue(TEXT("Query Id1 HISM transform"), InitialHisMs[0]->GetInstanceTransform(Id1Idx, InstWorldT, /*bWorldSpace*/ true)))
		{
			TestTrue(TEXT("Id1 HISM transform matches updated location"), InstWorldT.GetLocation().Equals(UpdatedLoc, 1.0));
		}
	}

	// 3. Swap-remove Id0 (index 0) -> Id2 (was index 2) swaps into slot 0 cleanly
	TestTrue(TEXT("Remove Id0"), RepComp->ServerRemoveItem(Id0));
	TestEqual(TEXT("Instance count drops to 2"), InstRenderer->GetInstanceCount(), 2);
	TestEqual(TEXT("Removed Id0 index is INDEX_NONE"), InstRenderer->FindInstanceIndex(Id0.Value), INDEX_NONE);
	TestEqual(TEXT("Id2 swapped into index 0"), InstRenderer->FindInstanceIndex(Id2.Value), 0);
	TestEqual(TEXT("Id1 remains at index 1"), InstRenderer->FindInstanceIndex(Id1.Value), 1);
	if (InitialHisMs.Num() == 1)
	{
		FGuid LookupGuid;
		TestTrue(TEXT("FindGuidByInstance(0) resolves swapped Id2"), InstRenderer->FindGuidByInstance(InitialHisMs[0], 0, LookupGuid));
		TestTrue(TEXT("FindGuidByInstance(0) equals Id2"), LookupGuid == Id2.Value);
	}

	// 4. Switch variant of Id1 to 1 -> spawns second bucket (AssetId, Variant=1)
	TestTrue(TEXT("Switch Id1 to VariantBits=1"), RepComp->ServerUpdateVariant(Id1, 1));
	TestEqual(TEXT("Bucket count grows to 2"), InstRenderer->GetBucketCount(), 2);
	TestEqual(TEXT("Instance count remains 2"), InstRenderer->GetInstanceCount(), 2);

	// 5. ResetRendering and recreate buckets multiple times WITHOUT GC (verifies no PendingKill naming collision)
	for (int32 Cycle = 0; Cycle < 3; ++Cycle)
	{
		InstRenderer->ResetRendering();
		TestEqual(TEXT("Bucket count is 0 after ResetRendering"), InstRenderer->GetBucketCount(), 0);
		TestEqual(TEXT("Instance count is 0 after ResetRendering"), InstRenderer->GetInstanceCount(), 0);

		InstRenderer->BindToReplicationComponent(nullptr);
		InstRenderer->BindToReplicationComponent(RepComp);
		TestEqual(TEXT("Buckets cleanly recreated after reset without GC"), InstRenderer->GetBucketCount(), 2);
		TestEqual(TEXT("Instances cleanly recreated after reset without GC"), InstRenderer->GetInstanceCount(), 2);
		TestTrue(TEXT("Id1 tracked after reset/rebind"), InstRenderer->FindInstanceIndex(Id1.Value) != INDEX_NONE);
		TestTrue(TEXT("Id2 tracked after reset/rebind"), InstRenderer->FindInstanceIndex(Id2.Value) != INDEX_NONE);
	}

	return true;
}

// =====================================================================================================
// Test 7: P1-22 — DecodeSoilRuntimeState Strict Validation & Zero Untrusted FName Allocation
// =====================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit_P1_SoilRuntimeStateStrictDecodeTest,
	"HomelandBuilder.Audit.P1_SoilRuntimeStateStrictDecode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit_P1_SoilRuntimeStateStrictDecodeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Transient FarmingRegistry"), Registry)) return false;

	const FGameplayTag KnownFertTag = HB_Tags::Variant::Visual;
	FHBF_FertilizerEffect FertEffect;
	FertEffect.BonusGrowthDaysPerDay = 1;
	FertEffect.bRetainWater = true;
	Registry->FertilizerEffects.Add(KnownFertTag, FertEffect);

	// 1. Valid encode -> decode round-trip
	FHBF_SoilData SoilData;
	SoilData.bIsWatered = true;
	SoilData.bIsOutdoor = true;
	SoilData.ActiveFertilizerTag = KnownFertTag;
	SoilData.FertilizerDaysRemaining = 5;
	const TArray<uint8> ValidBytes = UHBF_FarmingSubsystem::EncodeSoilRuntimeState(SoilData, /*bWildPreferred*/ true);

	bool bWatered = false;
	bool bOutdoor = false;
	bool bWild = false;
	FGameplayTag OutTag;
	int32 OutDays = -1;
	TestTrue(TEXT("Valid HBS1 payload decodes"),
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(ValidBytes, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	TestTrue(TEXT("Decoded bWatered"), bWatered);
	TestTrue(TEXT("Decoded bOutdoor"), bOutdoor);
	TestTrue(TEXT("Decoded bWildPreferred"), bWild);
	TestEqual(TEXT("Decoded FertilizerTag matches"), OutTag, KnownFertTag);
	TestEqual(TEXT("Decoded FertilizerDays equals 5"), OutDays, 5);

	// 2. Reject bad magic header
	{
		TArray<uint8> BadMagic = ValidBytes;
		BadMagic[0] = static_cast<uint8>('X');
		TestFalse(TEXT("Bad magic header rejected"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(BadMagic, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	}

	// 3. Reject truncated header and truncated tag bytes
	{
		TArray<uint8> TruncHeader = ValidBytes;
		TruncHeader.SetNum(10);
		TestFalse(TEXT("Truncated header (<11 bytes) rejected"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(TruncHeader, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));

		TArray<uint8> TruncTag = ValidBytes;
		TruncTag.Pop();
		TestFalse(TEXT("Truncated tag payload rejected"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(TruncTag, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	}

	// 4. Reject trailing junk bytes
	{
		TArray<uint8> TrailingJunk = ValidBytes;
		TrailingJunk.Add(0xAA);
		TestFalse(TEXT("Trailing junk bytes rejected"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(TrailingJunk, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	}

	// 5. Reject negative fertilizer days
	{
		TArray<uint8> NegativeDays = ValidBytes;
		NegativeDays[5] = 0xFF;
		NegativeDays[6] = 0xFF;
		NegativeDays[7] = 0xFF;
		NegativeDays[8] = 0xFF;
		TestFalse(TEXT("Negative FertDays rejected"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(NegativeDays, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	}

	// 6. Unregistered tag allocates ZERO FNames and zeros OutFertilizerDays (both with and without Registry)
	const FString UnregisteredTagStr = FString::Printf(
		TEXT("HB.Audit.UnregisteredTag.%s"),
		*FGuid::NewGuid().ToString(EGuidFormats::Digits));
	TestTrue(TEXT("Precondition: UnregisteredTagStr does not exist in FName table"),
		FName(*UnregisteredTagStr, FNAME_Find).IsNone());

	const TArray<uint8> UnknownTagBytes = HB_AuditRemediationTestsInternal::MakeRawHBS1Bytes(0x05, 99, UnregisteredTagStr);

	OutTag = KnownFertTag;
	OutDays = 777;
	TestTrue(TEXT("Decode with Registry preserves base soil flags on unknown tag"),
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(UnknownTagBytes, bWatered, bOutdoor, bWild, OutTag, OutDays, Registry));
	TestTrue(TEXT("bWatered preserved on unknown tag (with Registry)"), bWatered);
	TestTrue(TEXT("bOutdoor preserved on unknown tag (with Registry)"), bOutdoor);
	TestFalse(TEXT("bWildPreferred preserved on unknown tag (with Registry)"), bWild);
	TestFalse(TEXT("Unknown tag cleared OutFertilizerTag (with Registry)"), OutTag.IsValid());
	TestEqual(TEXT("Unknown tag zeroed OutFertilizerDays (with Registry)"), OutDays, 0);
	TestTrue(TEXT("No FName allocated for unregistered tag (with Registry)"),
		FName(*UnregisteredTagStr, FNAME_Find).IsNone());

	OutTag = KnownFertTag;
	OutDays = 777;
	TestTrue(TEXT("Decode without Registry preserves base soil flags on unknown tag"),
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(UnknownTagBytes, bWatered, bOutdoor, bWild, OutTag, OutDays, nullptr));
	TestTrue(TEXT("bWatered preserved on unknown tag (without Registry)"), bWatered);
	TestTrue(TEXT("bOutdoor preserved on unknown tag (without Registry)"), bOutdoor);
	TestFalse(TEXT("bWildPreferred preserved on unknown tag (without Registry)"), bWild);
	TestFalse(TEXT("Unknown tag cleared OutFertilizerTag (without Registry)"), OutTag.IsValid());
	TestEqual(TEXT("Unknown tag zeroed OutFertilizerDays (without Registry)"), OutDays, 0);
	TestTrue(TEXT("No FName allocated for unregistered tag (without Registry)"),
		FName(*UnregisteredTagStr, FNAME_Find).IsNone());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
