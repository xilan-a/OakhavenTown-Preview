// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_BuildAuthorityService.h"

#include "Data/HB_AssetDefinitions.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HomelandBuilderLog.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Types/HB_ReplicationTypes.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Types/HBF_FarmingTypes.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Actors/HBF_SoilActor.h"
#include "Actors/HBF_PlantActor.h"
#include "Ports/IHB_SoilComponent.h"

#define LOCTEXT_NAMESPACE "HB_BuildAuthorityService"

namespace
{
	FBuildResult MakeFailureResult(EBuildValidationResult InResult, const FText& InMessage)
	{
		FBuildResult Result;
		Result.bSuccess = false;
		Result.ValidationResult = InResult;
		Result.Message = InMessage;
		return Result;
	}

	FBuildResult MakeSuccessResult()
	{
		FBuildResult Result;
		Result.bSuccess = true;
		Result.ValidationResult = EBuildValidationResult::Valid;
		return Result;
	}

	bool SanitizeAndValidateTransform(
		const FBuildTransform& InTransform,
		FBuildTransform& OutSanitized,
		FBuildResult& OutError)
	{
		const FVector& Loc = InTransform.Location;
		const FRotator& Rot = InTransform.Rotation;
		const FVector& Scale = InTransform.Scale3D;

		if (Loc.ContainsNaN() || Rot.ContainsNaN() || Scale.ContainsNaN()
			|| !FMath::IsFinite(Loc.X) || !FMath::IsFinite(Loc.Y) || !FMath::IsFinite(Loc.Z)
			|| !FMath::IsFinite(Rot.Pitch) || !FMath::IsFinite(Rot.Yaw) || !FMath::IsFinite(Rot.Roll)
			|| !FMath::IsFinite(Scale.X) || !FMath::IsFinite(Scale.Y) || !FMath::IsFinite(Scale.Z))
		{
			OutError = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("NonFiniteTransform", "Transform contains non-finite values (NaN/Inf)."));
			return false;
		}

		if (Loc.GetAbsMax() > HB_WireLimits::MaxValidCoordinateExtent)
		{
			OutError = MakeFailureResult(EBuildValidationResult::OutOfBounds,
				LOCTEXT("TransformCoordinateOutOfRange", "Transform location exceeds allowed world coordinate range."));
			return false;
		}

		if (Scale.X < HB_WireLimits::MinValidScaleComponent || Scale.X > HB_WireLimits::MaxValidScaleComponent
			|| Scale.Y < HB_WireLimits::MinValidScaleComponent || Scale.Y > HB_WireLimits::MaxValidScaleComponent
			|| Scale.Z < HB_WireLimits::MinValidScaleComponent || Scale.Z > HB_WireLimits::MaxValidScaleComponent)
		{
			OutError = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("TransformScaleOutOfRange", "Transform scale is outside allowed bounds."));
			return false;
		}

		OutSanitized.Location = Loc;
		OutSanitized.Rotation = Rot.GetNormalized();
		OutSanitized.Scale3D = Scale;
		return true;
	}

	bool HasHBS1Header(const TArray<uint8>& Bytes)
	{
		return Bytes.Num() >= 4
			&& Bytes[0] == 'H'
			&& Bytes[1] == 'B'
			&& Bytes[2] == 'S'
			&& Bytes[3] == '1';
	}

	bool IsAuthoritativeFarmingAsset(const UBuildingAssetDefinition* AssetDef)
	{
		if (!AssetDef) return false;
		if (AssetDef->IsA<UHBF_PlantAssetDefinition>()) return true;

		UClass* ActorCls = AssetDef->ActorClass.Get();
		if (!ActorCls && !AssetDef->ActorClass.IsNull()) ActorCls = AssetDef->ActorClass.LoadSynchronous();
		if (ActorCls
			&& (ActorCls->IsChildOf<AHBF_SoilActor>()
				|| ActorCls->IsChildOf<AHBF_PlantActor>()
				|| ActorCls->ImplementsInterface(UHB_SoilTarget::StaticClass())))
		{
			return true;
		}

		return false;
	}

	void AddPlayerOwnerIdCandidate(TArray<FName>& OutCandidates, FName Candidate)
	{
		if (!Candidate.IsNone())
		{
			OutCandidates.AddUnique(Candidate);
		}
	}

	void BuildPlayerOwnerIdCandidates(APlayerController* PC, TArray<FName>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!PC) return;

		if (const APlayerState* PS = PC->PlayerState)
		{
			const FUniqueNetIdRepl UniqueId = PS->GetUniqueId();
			if (UniqueId.IsValid())
			{
				AddPlayerOwnerIdCandidate(OutCandidates, FName(*UniqueId.ToString()));
			}
		}

		// In networked production games (DedicatedServer / ListenServer), ONLY trust authoritative UniqueNetId.
		// Mutable PlayerName / transient PlayerId / ObjectId fallback is strictly limited to Standalone or headless automation tests when UniqueId is invalid.
		const UWorld* World = PC->GetWorld();
		const bool bAllowMutableFallback = !World || World->GetNetMode() == NM_Standalone || GIsAutomationTesting;
		if (bAllowMutableFallback && OutCandidates.Num() == 0)
		{
			if (const APlayerState* PS = PC->PlayerState)
			{
				const FString PlayerName = PS->GetPlayerName();
				if (!PlayerName.IsEmpty())
				{
					AddPlayerOwnerIdCandidate(OutCandidates, FName(*PlayerName));
				}

				AddPlayerOwnerIdCandidate(
					OutCandidates,
					FName(*FString::Printf(TEXT("PlayerId_%d"), PS->GetPlayerId())));
				AddPlayerOwnerIdCandidate(OutCandidates, PS->GetFName());
			}

			AddPlayerOwnerIdCandidate(
				OutCandidates,
				FName(*FString::Printf(TEXT("ObjectId_%d"), PC->GetUniqueID())));
		}
	}

	FName ResolvePlayerOwnerId(APlayerController* PC)
	{
		TArray<FName> Candidates;
		BuildPlayerOwnerIdCandidates(PC, Candidates);
		return Candidates.Num() > 0 ? Candidates[0] : NAME_None;
	}

	FString DescribeInstigator(APlayerController* PC)
	{
		if (!PC)
		{
			return TEXT("<null PC>");
		}

		const FName OwnerId = ResolvePlayerOwnerId(PC);
		if (!OwnerId.IsNone())
		{
			return OwnerId.ToString();
		}

		return PC->GetName();
	}

	FString DescribeGuid(const FGuid& Guid)
	{
		return Guid.IsValid() ? Guid.ToString(EGuidFormats::DigitsWithHyphensInBraces) : TEXT("<invalid>");
	}

	void CollectCascadeAttachedObjectIds(
		const UWorld* World,
		const UHB_BuildReplicationComponent* RepComp,
		const FPlacedObjectId& RootObjectId,
		TArray<FPlacedObjectId>& OutAttachedIds)
	{
		OutAttachedIds.Reset();
		if (!RootObjectId.IsValid()) return;

		UHB_SnapRegistry* SnapRegistry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
		UHBF_FarmingSubsystem* FarmSubsystem = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;

		TSet<FGuid> Visited;
		TArray<FGuid> Queue;
		Visited.Add(RootObjectId.Value);
		Queue.Add(RootObjectId.Value);

		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const FGuid CurrentParentId = Queue[Head];

			if (SnapRegistry)
			{
				TArray<FPlacedObjectId> SnapAttached;
				SnapRegistry->GetAttachmentsOfProvider(CurrentParentId, SnapAttached);
				for (const FPlacedObjectId& ChildId : SnapAttached)
				{
					if (ChildId.IsValid() && !Visited.Contains(ChildId.Value))
					{
						Visited.Add(ChildId.Value);
						Queue.Add(ChildId.Value);
						OutAttachedIds.Add(ChildId);
					}
				}
			}

			if (RepComp)
			{
				for (const FPlacedObjectItem& Item : RepComp->GetItems())
				{
					if (!Item.InstanceId.IsValid() || Visited.Contains(Item.InstanceId)) continue;

					bool bAttachedToCurrent = Item.AttachedSocketHandle.IsValid() && Item.AttachedSocketHandle.ProviderId == CurrentParentId;
					if (!bAttachedToCurrent && FarmSubsystem)
					{
						FHBF_PlantInstanceData PlantData;
						if (FarmSubsystem->GetPlantData(FPlacedObjectId(Item.InstanceId), PlantData))
						{
							bAttachedToCurrent = PlantData.OwningProviderId.IsValid() && PlantData.OwningProviderId == CurrentParentId;
						}
					}

					if (bAttachedToCurrent)
					{
						Visited.Add(Item.InstanceId);
						Queue.Add(Item.InstanceId);
						OutAttachedIds.Add(FPlacedObjectId(Item.InstanceId));
					}
				}
			}
		}
	}
}

UHB_BuildAuthorityService* UHB_BuildAuthorityService::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}

	const UWorld* World = WorldContext->GetWorld();
	if (!World)
	{
		return nullptr;
	}

	return World->GetSubsystem<UHB_BuildAuthorityService>();
}

bool UHB_BuildAuthorityService::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview;
}

bool UHB_BuildAuthorityService::HasAuthority() const
{
	const UWorld* World = GetWorld();
	if (!World) return false;

	const ENetMode NetMode = World->GetNetMode();
	const bool bAuth = (NetMode == NM_Standalone || NetMode == NM_DedicatedServer || NetMode == NM_ListenServer);
	if (!bAuth) UE_LOG(LogHomelandBuilder, Verbose, TEXT("[DBG HasAuthority] World=%s NetMode=%d bAuth=false"), *GetNameSafe(World), (int32)NetMode);
	return bAuth;
}

bool UHB_BuildAuthorityService::CanPlayerModifyParcel(
	const FParcelId& ParcelId,
	APlayerController* Instigator) const
{
	if (!HasAuthority() || !ParcelId.IsValid() || !Instigator) return false;
	if (IsExternalBuildEditLocked()) return false;

	const AParcelRuntimeActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor || !ParcelActor->IsParcelEditable()) return false;

	const FParcelDefinition Definition = ParcelActor->GetParcelDefinition();
	if (Definition.IsCurrentlyLocked()) return false;
	return Definition.ParcelId.Value == ParcelId.Value
		&& CheckOwnership(Definition, Instigator);
}

int32 UHB_BuildAuthorityService::GetEffectiveBasePlacementBudgetCost() const
{
	if (WorldPlacementBudgetCostOverride >= 0) return WorldPlacementBudgetCostOverride;
	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	return Settings ? FMath::Max(0, Settings->PlacementBudgetCost) : 0;
}

void UHB_BuildAuthorityService::SetExternalBuildEditLock(FName Reason, bool bLocked)
{
	const FName EffectiveReason = Reason.IsNone() ? FName(TEXT("ExternalLock")) : Reason;
	if (bLocked)
	{
		ExternalEditLockReasons.Add(EffectiveReason);
	}
	else
	{
		ExternalEditLockReasons.Remove(EffectiveReason);
	}
}

bool UHB_BuildAuthorityService::IsExternalBuildEditLocked() const
{
	return ExternalEditLockReasons.Num() > 0;
}

FText UHB_BuildAuthorityService::GetExternalBuildEditLockReasonText() const
{
	if (ExternalEditLockReasons.Num() == 0) return FText::GetEmpty();

	TArray<FString> SortedReasons;
	SortedReasons.Reserve(ExternalEditLockReasons.Num());
	for (const FName& Reason : ExternalEditLockReasons)
	{
		SortedReasons.Add(Reason.ToString());
	}
	SortedReasons.Sort();

	return FText::Format(
		LOCTEXT("ExternalBuildEditLocked", "Building and editing are currently locked ({0})."),
		FText::FromString(FString::Join(SortedReasons, TEXT(", "))));
}

AParcelRuntimeActor* UHB_BuildAuthorityService::FindParcelActor(const FParcelId& ParcelId) const
{
	if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(this))
	{
		return Registry->FindParcel(ParcelId);
	}

	return nullptr;
}

UBuildingAssetDefinition* UHB_BuildAuthorityService::ResolveAssetDefinition(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid()) return nullptr;
	if (const UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(this))
	{
		if (UBuildingAssetDefinition* Found = Registry->FindAssetDefinition(AssetId)) return Found;
	}
	const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
	if (AssetPath.IsValid())
	{
		if (UBuildingAssetDefinition* Loaded = Cast<UBuildingAssetDefinition>(AssetPath.TryLoad())) return Loaded;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			return FarmSub->GetPlantDefinitionByAssetId(AssetId);
		}
	}
	return nullptr;
}

bool UHB_BuildAuthorityService::CheckOwnership(const FParcelDefinition& ParcelDefinition, APlayerController* Instigator) const
{
	if (ParcelDefinition.IsCurrentlyLocked()) return false;

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	const bool bRequireOwnership = (Settings ? Settings->bRequireOwnershipMatch : true) && ActiveConfig.NetworkAndSecurity.bRequireParcelOwnership;
	if (!bRequireOwnership) return true;
	if (ParcelDefinition.OwnerId == NAME_None) return true;
	if (!Instigator) return false;

	TArray<FName> OwnerIdCandidates;
	BuildPlayerOwnerIdCandidates(Instigator, OwnerIdCandidates);
	for (const FName OwnerIdCandidate : OwnerIdCandidates)
	{
		if (OwnerIdCandidate == ParcelDefinition.OwnerId) return true;
	}

	return false;
}

bool UHB_BuildAuthorityService::ValidateVariantBits(
	const UBuildingAssetDefinition* AssetDefinition,
	int32 VariantBits,
	bool bSystemDriven,
	bool bGameplayDriven,
	bool bIsPlacement,
	const FPlacedObjectId& ObjectId,
	FBuildResult& OutResult) const
{
	if (!AssetDefinition)
	{
		OutResult = MakeFailureResult(EBuildValidationResult::AssetMissing,
			LOCTEXT("AssetMissing", "Asset definition could not be resolved."));
		return false;
	}

	if (const UHBF_PlantAssetDefinition* PlantDef = Cast<UHBF_PlantAssetDefinition>(AssetDefinition))
	{
		// Plant growth/dead/season variants are strictly server/system-driven.
		// Players may only place a fresh plant at default VariantBits == 0.
		if (!bSystemDriven)
		{
			if (bIsPlacement && VariantBits == 0) return true;

			OutResult = MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("PlantVariantPlayerProhibited", "Players cannot directly change plant growth stage variants."));
			return false;
		}

		const int32 AllowedMask = HBF_CropVariantFlags::StageMask
			| HBF_CropVariantFlags::ReadyToHarvest
			| HBF_CropVariantFlags::Dead
			| HBF_CropVariantFlags::SeasonMask;
		const int32 Stage = HBF_CropVariantFlags::GetStage(VariantBits);
		const bool bMatchesDeadBits = (PlantDef->DeadVariantBits > 0 && VariantBits == PlantDef->DeadVariantBits);
		if (!bMatchesDeadBits && ((VariantBits & ~AllowedMask) != 0 || Stage < 0 || Stage >= FMath::Max(1, PlantDef->NumGrowthStages)))
		{
			OutResult = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("InvalidPlantGrowthStage", "Requested variant bits is not a valid growth stage for this plant."));
			return false;
		}

		return true;
	}

	if (VariantBits == 0) return true;

	const bool bIsDeclaredVariant = AssetDefinition->Variants.ContainsByPredicate(
		[&](const FBuildVariantDefinition& VarDef) { return VarDef.VariantBits == VariantBits; });
	if (bIsDeclaredVariant) return true;

	if (bGameplayDriven || bSystemDriven)
	{
		if (ObjectId.IsValid())
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
				{
					FHBF_SoilData SoilData;
					if (FarmSub->GetSoilData(ObjectId.Value, SoilData)
						&& (VariantBits == SoilData.DryVariantBits || VariantBits == SoilData.WateredVariantBits))
					{
						return true;
					}
				}
			}
		}

		UClass* ActorCls = AssetDefinition->ActorClass.Get();
		if (!ActorCls && !AssetDefinition->ActorClass.IsNull()) ActorCls = AssetDefinition->ActorClass.LoadSynchronous();
		if (ActorCls)
		{
			if (const IHB_SoilTarget* SoilCDO = Cast<IHB_SoilTarget>(ActorCls->GetDefaultObject()))
			{
				if (VariantBits == SoilCDO->GetDryVariantBits() || VariantBits == SoilCDO->GetWateredVariantBits()) return true;
			}
		}
	}

	OutResult = MakeFailureResult(EBuildValidationResult::Invalid,
		LOCTEXT("InvalidVariantBits", "Requested variant bits contains undefined bits for this asset."));
	return false;
}

bool UHB_BuildAuthorityService::ShouldRefundBudgetForRecord(const FPlacedObjectRecord& Record, bool bSystemDriven) const
{
	if (bSystemDriven) return false;
	if ((Record.Flags & HB_PlacedObjectFlags::SystemPlaced) != 0) return false;

	// Legacy saves (Flags == 0): also consult FarmingSubsystem for system-spawned plants.
	if (Record.ObjectId.IsValid())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FHBF_PlantInstanceData PlantData;
				if (FarmSub->GetPlantData(Record.ObjectId, PlantData) && PlantData.bSystemSpawned) return false;
			}
		}
	}

	return true;
}

bool UHB_BuildAuthorityService::ShouldRefundInventoryForRecord(const FPlacedObjectRecord& Record) const
{
	if ((Record.Flags & HB_PlacedObjectFlags::SystemPlaced) != 0) return false;

	if (Record.ObjectId.IsValid())
	{
		if (const UWorld* World = GetWorld())
		{
			if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FHBF_PlantInstanceData PlantData;
				if (FarmSub->GetPlantData(Record.ObjectId, PlantData) && PlantData.bSystemSpawned) return false;
			}
		}
	}

	if (const UBuildingAssetDefinition* AssetDef = ResolveAssetDefinition(Record.AssetId))
	{
		if (!AssetDef->bRefundOnDemolish) return false;
	}

	return true;
}

bool UHB_BuildAuthorityService::ValidatePlacementCommon(
	AParcelRuntimeActor* ParcelActor,
	APlayerController* Instigator,
	const FParcelId& ParcelId,
	const FPrimaryAssetId& AssetId,
	const FPlacedObjectId& ObjectId,
	const FBuildTransform& RequestedTransform,
	int32 VariantBits,
	int32 ClientRevision,
	bool bCheckRevision,
	bool bRunPlacementRules,
	FBuildResult& OutResult,
	bool bSkipOwnershipCheck) const
{
	if (!ParcelActor)
	{
		OutResult = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcel", "Parcel could not be resolved on server."));
		return false;
	}

	const FParcelDefinition Definition = ParcelActor->GetParcelDefinition();
	if (Definition.ParcelId.Value != ParcelId.Value)
	{
		OutResult = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("ParcelMismatch", "Parcel id mismatch on server."));
		return false;
	}

	if (!bSkipOwnershipCheck && IsExternalBuildEditLocked())
	{
		OutResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		return false;
	}

	if (!bSkipOwnershipCheck && Definition.IsCurrentlyLocked())
	{
		OutResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLocked", "Parcel is currently locked."));
		return false;
	}

	if (!bSkipOwnershipCheck && !CheckOwnership(Definition, Instigator))
	{
		OutResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
		return false;
	}

	// 地皮当前是否允许编辑（设计师可在 ParcelDefinition / 任务流程里把 RuntimeState.bEditable 置 false 来"封场"）。
	// 默认 true。Place / Remove / Variant 三条权威路径都会经过 ValidatePlacementCommon，所以此处统一检查。
	if (!ParcelActor->IsParcelEditable())
	{
		OutResult = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditable", "Parcel is currently not editable."));
		return false;
	}

	const UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	const int32 ServerRevision = RepComp ? RepComp->GetLayoutRevision() : 0;
	if (bCheckRevision && ServerRevision != ClientRevision)
	{
		OutResult = MakeFailureResult(EBuildValidationResult::InvalidRevision,
			LOCTEXT("InvalidRevision", "Layout revision mismatch; please retry with the latest state."));
		UE_LOG(LogHomelandBuilder, Verbose,
			TEXT("Authority: revision mismatch for parcel %s (server=%d, client=%d)."),
			*DescribeGuid(ParcelId.Value), ServerRevision, ClientRevision);
		return false;
	}

	if (bRunPlacementRules)
	{
		FBuildTransform SanitizedTransform;
		if (!SanitizeAndValidateTransform(RequestedTransform, SanitizedTransform, OutResult)) return false;

		UBuildingAssetDefinition* AssetDefinition = ResolveAssetDefinition(AssetId);
		if (!AssetDefinition)
		{
			OutResult = MakeFailureResult(EBuildValidationResult::AssetMissing,
				LOCTEXT("AssetMissing", "Asset definition could not be resolved."));
			return false;
		}

		FBuildPlacementRequest PlacementRequest;
		PlacementRequest.ParcelId = ParcelId;
		PlacementRequest.AssetId = AssetId;
		PlacementRequest.ObjectId = ObjectId;
		PlacementRequest.RequestedTransform = SanitizedTransform;
		PlacementRequest.VariantBits = VariantBits;

		FBuildPlacementQuery Query;
		Query.PlacementContext = ParcelActor->MakePlacementContext();
		Query.PlacementContext.World = GetWorld();
		Query.PlacementRequest = PlacementRequest;
		Query.AssetDefinition = AssetDefinition;
		Query.World = GetWorld();
		if (Instigator)
		{
			if (APawn* InstigatorPawn = Instigator->GetPawn())
			{
				Query.IgnoredActors.Add(InstigatorPawn);
			}
		}
		if (ParcelActor)
		{
			if (UHB_ActorLayoutRendererComponent* ActorRenderer = ParcelActor->GetActorLayoutRenderer())
			{
				if (AActor* SelfActor = ActorRenderer->FindSpawnedActor(ObjectId.Value))
				{
					Query.IgnoredActors.Add(SelfActor);
				}
				TArray<FPlacedObjectId> AttachedIds;
				CollectCascadeAttachedObjectIds(GetWorld(), ParcelActor->GetBuildReplicationComponent(), ObjectId, AttachedIds);
				for (const FPlacedObjectId& ChildId : AttachedIds)
				{
					if (AActor* ChildActor = ActorRenderer->FindSpawnedActor(ChildId.Value))
					{
						Query.IgnoredActors.Add(ChildActor);
					}
				}
			}
		}
		Query.PreviewTransform = FTransform(
			SanitizedTransform.Rotation,
			SanitizedTransform.Location,
			SanitizedTransform.Scale3D);

		const FBuildPlacementValidationResult Validation = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
		if (!Validation.IsAllowed())
		{
			OutResult.bSuccess = false;
			OutResult.ValidationResult = Validation.FinalResult;
			OutResult.Message = Validation.FinalMessage;
			UE_LOG(LogHomelandBuilder, Verbose,
				TEXT("Authority: placement rule rejected parcel=%s asset=%s (Result=%d)."),
				*DescribeGuid(ParcelId.Value), *AssetId.ToString(), static_cast<int32>(Validation.FinalResult));
			return false;
		}

		// 通过，透传 Snap 类规则的 ResolvedSnapTransform 给调用方（TryApplyPlacement 据此调整 RequestedTransform）。
		OutResult = MakeSuccessResult();
		OutResult.bResolvedSnapTransformValid = Validation.bResolvedSnapTransformValid;
		OutResult.ResolvedSnapTransform = Validation.ResolvedSnapTransform;
		OutResult.ResolvedSnapHandle = Validation.ResolvedSnapHandle;
		return true;
	}

	OutResult = MakeSuccessResult();
	return true;
}

FBuildResult UHB_BuildAuthorityService::TryApplyPlacement(
	const FBuildAuthorityPlacementRequest& Request,
	APlayerController* Instigator,
	int32& OutServerRevision)
{
	return ApplyPlacementInternal(Request, Instigator, /*bSystemDriven*/ false, OutServerRevision);
}

FBuildResult UHB_BuildAuthorityService::TryApplySystemPlacement(
	const FBuildAuthorityPlacementRequest& Request,
	int32& OutServerRevision)
{
	return ApplyPlacementInternal(Request, /*Instigator*/ nullptr, /*bSystemDriven*/ true, OutServerRevision);
}

FBuildResult UHB_BuildAuthorityService::ApplyPlacementInternal(
	const FBuildAuthorityPlacementRequest& Request,
	APlayerController* Instigator,
	bool bSystemDriven,
	int32& OutServerRevision)
{
	OutServerRevision = 0;
	if (!HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("[DBG ApplyPlacementInternal] HasAuthority failed!"));
		return MakeFailureResult(EBuildValidationResult::Invalid, LOCTEXT("NoAuthority", "Authority service called without server authority."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(Request.ParcelId);
	if (!ParcelActor)
	{
		FBuildResult UnknownParcel = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcel", "Parcel could not be resolved on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, UnknownParcel);
		return UnknownParcel;
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	OutServerRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (ParcelDef.ParcelId.Value != Request.ParcelId.Value)
	{
		FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("ParcelMismatch", "Parcel id mismatch on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ParcelMismatch);
		return ParcelMismatch;
	}

	// Enforce lock/ownership/editable checks BEFORE consulting the idempotency cache (P1-05).
	if (!bSystemDriven && IsExternalBuildEditLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSystemDriven && ParcelDef.IsCurrentlyLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLocked", "Parcel is currently locked."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSystemDriven && !CheckOwnership(ParcelDef, Instigator))
	{
		FBuildResult DeniedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, DeniedResult);
		return DeniedResult;
	}

	if (!ParcelActor->IsParcelEditable())
	{
		FBuildResult NotEditable = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditable", "Parcel is currently not editable."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotEditable);
		return NotEditable;
	}

	if (!RepComp)
	{
		FBuildResult NoRep = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponent", "Parcel has no BuildReplicationComponent."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NoRep);
		return NoRep;
	}

	const EHB_BuildCommandType CacheCommandType = bSystemDriven ? EHB_BuildCommandType::System : EHB_BuildCommandType::Place;

	// Partitioned idempotency cache hit (checked AFTER ownership/lock, BEFORE revision/rules) (P1-05).
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CachedResult;
		if (TryGetPartitionedCommandResult(Instigator, CacheCommandType, Request.CommandId, CachedResult))
		{
			OutServerRevision = CachedResult.ServerRevision;
			return CachedResult.BuildResult;
		}
	}

	if (Request.CascadeChildren.Num() > HB_WireLimits::MaxCascadeChildren)
	{
		FBuildResult TooManyChildren = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("TooManyCascadeChildren", "Cascade children count exceeds maximum server limit."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, TooManyChildren);
		return TooManyChildren;
	}

	FBuildAuthorityPlacementRequest EffectiveRequest = Request;
	{
		FBuildResult TransformError;
		FBuildTransform SanitizedMainT;
		if (!SanitizeAndValidateTransform(EffectiveRequest.RequestedTransform, SanitizedMainT, TransformError))
		{
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, TransformError);
			return TransformError;
		}
		EffectiveRequest.RequestedTransform = SanitizedMainT;
	}

	FBuildResult ValidationResult;
	if (!ValidatePlacementCommon(
			ParcelActor,
			Instigator,
			EffectiveRequest.ParcelId,
			EffectiveRequest.AssetId,
			EffectiveRequest.ObjectId,
			EffectiveRequest.RequestedTransform,
			EffectiveRequest.VariantBits,
			EffectiveRequest.ClientRevision,
			/*bCheckRevision*/ !bSystemDriven,
			/*bRunPlacementRules*/ true,
			ValidationResult,
			/*bSkipOwnershipCheck*/ bSystemDriven))
	{
		UE_LOG(LogHomelandBuilder, Verbose, TEXT("[DBG ApplyPlacementInternal] ValidatePlacementCommon failed: Result=%d Message=%s ParcelActor=%s"),
			(int32)ValidationResult.ValidationResult, *ValidationResult.Message.ToString(), *GetNameSafe(ParcelActor));
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, ValidationResult);
		return ValidationResult;
	}

	const UBuildingAssetDefinition* MainAssetDef = ResolveAssetDefinition(EffectiveRequest.AssetId);
	{
		FBuildResult VariantError;
		if (!ValidateVariantBits(
				MainAssetDef,
				EffectiveRequest.VariantBits,
				bSystemDriven,
				/*bGameplayDriven*/ false,
				/*bIsPlacement*/ true,
				EffectiveRequest.ObjectId,
				VariantError))
		{
			OutServerRevision = RepComp->GetLayoutRevision();
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, VariantError);
			return VariantError;
		}
	}

	// Snap 规则若解析出更精确的 transform（例如 Plant 应吸附到 Soil socket），用其替换 RequestedTransform。
	// Validate 通过 + bResolvedSnapTransformValid=true 时 ResolvedSnapTransform 是世界 transform。
	if (ValidationResult.bResolvedSnapTransformValid)
	{
		const FTransform& SnapT = ValidationResult.ResolvedSnapTransform;
		EffectiveRequest.RequestedTransform.Location = SnapT.GetLocation();
		EffectiveRequest.RequestedTransform.Rotation = SnapT.Rotator();
		// Scale 保持调用方传入的；Snap socket 的 scale 通常为 1。
	}

	// Pre-check main & cascade child ObjectIds for validity & duplicates BEFORE mutating RepComp (P0-04).
	TSet<FGuid> BatchObjectIds;
	{
		FPlacedObjectRecord ExistingRec;
		if (!EffectiveRequest.ObjectId.IsValid() || RepComp->FindRecord(EffectiveRequest.ObjectId, ExistingRec))
		{
			FBuildResult Conflict = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("DuplicateObjectId", "Object id already present in layout."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, Conflict);
			OutServerRevision = RepComp->GetLayoutRevision();
			return Conflict;
		}
		BatchObjectIds.Add(EffectiveRequest.ObjectId.Value);

		for (const FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
		{
			if (!ChildRecord.IsValid())
			{
				FBuildResult InvalidChild = MakeFailureResult(EBuildValidationResult::Invalid,
					LOCTEXT("InvalidCascadeChildRecord", "Cascade child record is missing required identifiers."));
				OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, InvalidChild);
				OutServerRevision = RepComp->GetLayoutRevision();
				return InvalidChild;
			}
			if (BatchObjectIds.Contains(ChildRecord.ObjectId.Value) || RepComp->FindRecord(ChildRecord.ObjectId, ExistingRec))
			{
				FBuildResult DuplicateChild = MakeFailureResult(EBuildValidationResult::Invalid,
					LOCTEXT("DuplicateCascadeChildId", "Cascade child object id conflicts with an existing or sibling object."));
				OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, DuplicateChild);
				OutServerRevision = RepComp->GetLayoutRevision();
				return DuplicateChild;
			}
			BatchObjectIds.Add(ChildRecord.ObjectId.Value);
		}
	}

	// 撤销拆除/级联放置时：在校验子物体前先预注册父物体及通过校验的子物体 SnapProvider，
	// 同时在校验循环中临时占坑以阻止两个兄弟子物体争抢同一独占插槽 (P0-04, HB-WP2)
	struct FSnapRegistrationGuard
	{
		UHB_SnapRegistry* SnapRegistry = nullptr;
		TArray<FGuid> RegisteredProviderIds;
		TArray<TPair<FHB_SnapSocketHandle, FPlacedObjectId>> TemporaryOccupancies;
		bool bNeedsCleanup = false;

		~FSnapRegistrationGuard()
		{
			if (!bNeedsCleanup || !SnapRegistry) return;
			for (int32 i = TemporaryOccupancies.Num() - 1; i >= 0; --i)
			{
				SnapRegistry->ReleaseSocket(TemporaryOccupancies[i].Key, TemporaryOccupancies[i].Value);
			}
			for (int32 i = RegisteredProviderIds.Num() - 1; i >= 0; --i)
			{
				SnapRegistry->UnregisterProvider(RegisteredProviderIds[i]);
			}
		}

		void Dismiss()
		{
			bNeedsCleanup = false;
		}

		bool OccupyTemp(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttacherId)
		{
			if (!SnapRegistry || !Handle.IsValid() || !AttacherId.IsValid()) return false;
			if (!SnapRegistry->OccupySocket(Handle, AttacherId)) return false;
			TemporaryOccupancies.Emplace(Handle, AttacherId);
			bNeedsCleanup = true;
			return true;
		}

		void AddRecord(const FPrimaryAssetId& AssetId, const FTransform& WorldTransform, const FPlacedObjectId& ObjectId)
		{
			if (!SnapRegistry || !AssetId.IsValid() || !ObjectId.IsValid()) return;
			if (SnapRegistry->IsProviderRegistered(ObjectId.Value)) return;

			RegisterSnapProviderFromCDO(SnapRegistry, AssetId, WorldTransform, ObjectId);
			if (SnapRegistry->IsProviderRegistered(ObjectId.Value))
			{
				RegisteredProviderIds.Add(ObjectId.Value);
				bNeedsCleanup = true;
			}
		}

		void AddRecord(const FPlacedObjectRecord& Record)
		{
			if (!Record.IsValid()) return;
			const FTransform WorldT(Record.Transform.Rotation, Record.Transform.Location, Record.Transform.Scale3D);
			AddRecord(Record.AssetId, WorldT, Record.ObjectId);
		}
	};

	UWorld* World = GetWorld();
	UHB_SnapRegistry* SnapReg = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	FSnapRegistrationGuard SnapGuard;
	SnapGuard.SnapRegistry = SnapReg;

	TSet<FGuid> AllowedCascadeProviders;
	AllowedCascadeProviders.Add(EffectiveRequest.ObjectId.Value);

	if (SnapReg && !SnapReg->IsProviderRegistered(EffectiveRequest.ObjectId.Value) && EffectiveRequest.CascadeChildren.Num() > 0)
	{
		const FTransform ParentWorldT(EffectiveRequest.RequestedTransform.Rotation, EffectiveRequest.RequestedTransform.Location, EffectiveRequest.RequestedTransform.Scale3D);
		SnapGuard.AddRecord(EffectiveRequest.AssetId, ParentWorldT, EffectiveRequest.ObjectId);
	}

	// 严格校验所有级联子物体的合法性、地皮归属、RuntimeState、变体位、父子层级与物理规则 (P0-04)
	for (FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
	{
		if (ChildRecord.ParcelId.Value != EffectiveRequest.ParcelId.Value)
		{
			FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
				LOCTEXT("CascadeChildParcelMismatch", "Cascade child parcel does not match request parcel."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ParcelMismatch);
			OutServerRevision = RepComp->GetLayoutRevision();
			return ParcelMismatch;
		}

		FBuildResult ChildTransformError;
		FBuildTransform SanitizedChildT;
		if (!SanitizeAndValidateTransform(ChildRecord.Transform, SanitizedChildT, ChildTransformError))
		{
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ChildTransformError);
			OutServerRevision = RepComp->GetLayoutRevision();
			return ChildTransformError;
		}
		ChildRecord.Transform = SanitizedChildT;

		const UBuildingAssetDefinition* ChildAssetDef = ResolveAssetDefinition(ChildRecord.AssetId);
		if (!ChildAssetDef)
		{
			FBuildResult MissingChildAsset = MakeFailureResult(EBuildValidationResult::AssetMissing,
				LOCTEXT("CascadeChildAssetMissing", "Cascade child asset definition could not be resolved."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, MissingChildAsset);
			OutServerRevision = RepComp->GetLayoutRevision();
			return MissingChildAsset;
		}

		// Strict RuntimeState validation on cascade children (P0-04).
		if (ChildRecord.RuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes)
		{
			FBuildResult StateTooLarge = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("CascadeChildRuntimeStateTooLarge", "Cascade child runtime state exceeds maximum allowed size."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, StateTooLarge);
			OutServerRevision = RepComp->GetLayoutRevision();
			return StateTooLarge;
		}
		if (ChildAssetDef->RenderMode == EHB_RenderMode::ISM && ChildRecord.RuntimeState.Num() > 0)
		{
			FBuildResult InvalidIsmState = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("CascadeChildISMHasRuntimeState", "ISM cascade children cannot carry runtime state."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, InvalidIsmState);
			OutServerRevision = RepComp->GetLayoutRevision();
			return InvalidIsmState;
		}
		if (!bSystemDriven && ChildRecord.RuntimeState.Num() > 0
			&& (IsAuthoritativeFarmingAsset(ChildAssetDef) || HasHBS1Header(ChildRecord.RuntimeState)))
		{
			FBuildResult ProtectedState = MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("CascadeChildFarmingStateProhibited", "Clients cannot inject authoritative farming runtime state via cascade placement."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ProtectedState);
			OutServerRevision = RepComp->GetLayoutRevision();
			return ProtectedState;
		}

		FBuildResult ChildVariantError;
		if (!ValidateVariantBits(
				ChildAssetDef,
				ChildRecord.VariantBits,
				bSystemDriven,
				/*bGameplayDriven*/ false,
				/*bIsPlacement*/ true,
				ChildRecord.ObjectId,
				ChildVariantError))
		{
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ChildVariantError);
			OutServerRevision = RepComp->GetLayoutRevision();
			return ChildVariantError;
		}

		FBuildResult ChildValidationResult;
		if (!ValidatePlacementCommon(
				ParcelActor,
				Instigator,
				ChildRecord.ParcelId,
				ChildRecord.AssetId,
				ChildRecord.ObjectId,
				ChildRecord.Transform,
				ChildRecord.VariantBits,
				EffectiveRequest.ClientRevision,
				/*bCheckRevision*/ false,
				/*bRunPlacementRules*/ true,
				ChildValidationResult,
				/*bSkipOwnershipCheck*/ bSystemDriven))
		{
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, ChildValidationResult);
			OutServerRevision = RepComp->GetLayoutRevision();
			return ChildValidationResult;
		}

		if (ChildValidationResult.bResolvedSnapTransformValid)
		{
			const FTransform& SnapT = ChildValidationResult.ResolvedSnapTransform;
			ChildRecord.Transform.Location = SnapT.GetLocation();
			ChildRecord.Transform.Rotation = SnapT.Rotator();
		}

		// Enforce that every cascade child attaches to {MainObjectId} U {validated preceding ChildIds} (P0-04).
		const FHB_SnapSocketHandle EffectiveChildHandle = ChildValidationResult.ResolvedSnapHandle.IsValid()
			? ChildValidationResult.ResolvedSnapHandle
			: ChildRecord.AttachedSocketHandle;
		if (!EffectiveChildHandle.IsValid() || !AllowedCascadeProviders.Contains(EffectiveChildHandle.ProviderId))
		{
			FBuildResult DetachedChild = MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("CascadeChildNotAttachedToHierarchy", "Cascade child must attach to the placed parent or a preceding cascade child."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, DetachedChild);
			OutServerRevision = RepComp->GetLayoutRevision();
			return DetachedChild;
		}

		if (!ChildValidationResult.ResolvedSnapHandle.IsValid())
		{
			FHB_SnapSocket UnusedSocketDef;
			if (!SnapReg || !SnapReg->GetSocketDefinition(EffectiveChildHandle, UnusedSocketDef))
			{
				FBuildResult InvalidChildSocket = MakeFailureResult(EBuildValidationResult::RuleRejected,
					LOCTEXT("CascadeChildInvalidSocket", "Cascade child references a non-existent parent socket."));
				OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, InvalidChildSocket);
				OutServerRevision = RepComp->GetLayoutRevision();
				return InvalidChildSocket;
			}
		}

		ChildRecord.AttachedSocketHandle = EffectiveChildHandle;

		// Reserve temporary socket occupancy during the cascade validation loop so sibling children cannot double-occupy a SingleExclusive socket (P0-04).
		if (SnapReg && !SnapGuard.OccupyTemp(EffectiveChildHandle, ChildRecord.ObjectId))
		{
			FBuildResult SocketConflict = MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("CascadeChildSocketConflict", "Cascade child socket is already occupied by another object."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, ChildRecord.ObjectId, SocketConflict);
			OutServerRevision = RepComp->GetLayoutRevision();
			return SocketConflict;
		}

		// 递进预注册：ChildRecord 校验通过后，也将其作为 SnapProvider 预注册到 SnapGuard 中，
		// 天然支持三层及以上无限层级的级联校验（如 地板 -> 墙壁 -> 墙面挂饰 打包在同一个 CascadeChildren 数组里）
		AllowedCascadeProviders.Add(ChildRecord.ObjectId.Value);
		SnapGuard.AddRecord(ChildRecord);
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	// 系统驱动放置不占用地皮预算：预算表达的是「玩家能在这块地上建多少东西」，
	// 作物自然蔓延/野生生成不应该挤占玩家的建造额度。
	const int32 BaseBudgetCost = (!bSystemDriven && ActiveConfig.BuildPlacement.bEnablePlacementBudget) ? GetEffectiveBasePlacementBudgetCost() : 0;
	const int32 BudgetCost = FMath::Max(0, FMath::RoundToInt(static_cast<float>(BaseBudgetCost) * FMath::Max(0.0f, ActiveConfig.BuildPlacement.GlobalPlacementBudgetCostScale)));
	FParcelRuntimeState UpdatedRuntimeState = ParcelActor->GetRuntimeState();

	const int32 ValidChildrenCount = EffectiveRequest.CascadeChildren.Num();
	const int32 TotalBudgetCost = BudgetCost * (1 + ValidChildrenCount);
	if (TotalBudgetCost > 0 && UpdatedRuntimeState.BudgetTotal > 0 && UpdatedRuntimeState.BudgetRemaining < TotalBudgetCost)
	{
		FBuildResult BudgetFail = MakeFailureResult(EBuildValidationResult::BudgetExceeded,
			LOCTEXT("BudgetExceeded", "Parcel budget is insufficient for this placement."));
		OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, BudgetFail);
		OutServerRevision = RepComp->GetLayoutRevision();
		return BudgetFail;
	}

	const UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(Instigator ? static_cast<const UObject*>(Instigator) : static_cast<const UObject*>(this));
	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);

	// 预先汇总校验父物体与所有 CascadeChildren 的背包库存，按 Tag 聚合数量，杜绝多子物体绕过检查与半提交 (P0-2, P1-4)
	if (!bSystemDriven && InvAdapter.IsValid() && Instigator)
	{
		struct FPlacementDemand
		{
			FPrimaryAssetId AssetId;
			FGameplayTag ItemTag;
			int32 Quantity = 0;
		};
		TMap<FGameplayTag, FPlacementDemand> Demands;

		// 1. 父构件需求
		const FGameplayTag ParentTag = AssetReg ? AssetReg->FindItemTagByAssetId(EffectiveRequest.AssetId) : FGameplayTag();
		if (ParentTag.IsValid())
		{
			FPlacementDemand& Demand = Demands.FindOrAdd(ParentTag);
			Demand.AssetId = EffectiveRequest.AssetId;
			Demand.ItemTag = ParentTag;
			Demand.Quantity += 1;
		}
		else
		{
			if (!InvAdapter->CanAffordBuildingPlacement(Instigator, EffectiveRequest.AssetId, ParentTag))
			{
				FBuildResult LackItemResult = MakeFailureResult(EBuildValidationResult::Invalid,
					LOCTEXT("LackItem", "Player does not have enough items in backpack."));
				OutServerRevision = RepComp->GetLayoutRevision();
				OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, LackItemResult);
				return LackItemResult;
			}
		}

		// 2. 级联子构件需求
		for (const FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
		{
			const FGameplayTag ChildTag = AssetReg ? AssetReg->FindItemTagByAssetId(ChildRecord.AssetId) : FGameplayTag();
			if (ChildTag.IsValid())
			{
				FPlacementDemand& Demand = Demands.FindOrAdd(ChildTag);
				Demand.AssetId = ChildRecord.AssetId;
				Demand.ItemTag = ChildTag;
				Demand.Quantity += 1;
			}
			else
			{
				if (!InvAdapter->CanAffordBuildingPlacement(Instigator, ChildRecord.AssetId, ChildTag))
				{
					FBuildResult Insufficient = MakeFailureResult(EBuildValidationResult::Invalid,
						LOCTEXT("InsufficientChildInventory", "Not enough inventory for attached child objects."));
					OutServerRevision = RepComp->GetLayoutRevision();
					OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, Insufficient);
					return Insufficient;
				}
			}
		}

		// 3. 校验聚合数量
		for (const auto& Pair : Demands)
		{
			const FPlacementDemand& Demand = Pair.Value;
			if (!InvAdapter->CanAffordBuildingPlacementCount(Instigator, Demand.AssetId, Demand.ItemTag, Demand.Quantity))
			{
				FBuildResult LackItemResult = MakeFailureResult(EBuildValidationResult::Invalid,
					LOCTEXT("InsufficientTotalInventory", "Not enough inventory items for this building and its attachments."));
				OutServerRevision = RepComp->GetLayoutRevision();
				OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, LackItemResult);
				return LackItemResult;
			}
		}
	}

	const bool bDeductsBudget = (!bSystemDriven && TotalBudgetCost > 0 && UpdatedRuntimeState.BudgetTotal > 0);
	uint8 StampedFlags = HB_PlacedObjectFlags::None;
	if (bSystemDriven)
	{
		StampedFlags |= HB_PlacedObjectFlags::SystemPlaced;
	}
	else if (bDeductsBudget)
	{
		StampedFlags |= HB_PlacedObjectFlags::ConsumedParcelBudget;
	}

	FPlacedObjectRecord Record;
	Record.ParcelId = EffectiveRequest.ParcelId;
	Record.ObjectId = EffectiveRequest.ObjectId;
	Record.AssetId = EffectiveRequest.AssetId;
	Record.Transform = EffectiveRequest.RequestedTransform;
	Record.VariantBits = EffectiveRequest.VariantBits;
	Record.Flags = StampedFlags;
	Record.AttachedSocketHandle = ValidationResult.ResolvedSnapHandle.IsValid() ? ValidationResult.ResolvedSnapHandle : EffectiveRequest.AttachedSocketHandle;
	if (!RepComp->ServerAddItem(Record))
	{
		FBuildResult Conflict = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("DuplicateObjectId", "Object id already present in layout."));
		OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, Conflict);
		OutServerRevision = RepComp->GetLayoutRevision();
		return Conflict;
	}

	if (bDeductsBudget)
	{
		UpdatedRuntimeState.BudgetRemaining = FMath::Max(0, UpdatedRuntimeState.BudgetRemaining - TotalBudgetCost);
		ParcelActor->SetRuntimeState(UpdatedRuntimeState);
	}

	OutServerRevision = RepComp->GetLayoutRevision();

	TArray<FPlacedObjectId> SuccessfullyAddedChildren;
	TArray<FPrimaryAssetId> PlacedChildAssets;
	TArray<FGameplayTag> PlacedChildTags;

	if (EffectiveRequest.CascadeChildren.Num() > 0)
	{
		bool bCascadeFailed = false;
		for (FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
		{
			ChildRecord.Flags = StampedFlags;
			if (!RepComp->ServerAddItem(ChildRecord))
			{
				bCascadeFailed = true;
				break;
			}
			SuccessfullyAddedChildren.Add(ChildRecord.ObjectId);
			const FGameplayTag ChildTag = AssetReg ? AssetReg->FindItemTagByAssetId(ChildRecord.AssetId) : FGameplayTag();
			PlacedChildAssets.Add(ChildRecord.AssetId);
			PlacedChildTags.Add(ChildTag);
		}

		if (bCascadeFailed)
		{
			// 原子回滚已放置的子物体与主物体 (P0-2)
			for (const FPlacedObjectId& AddedChildId : SuccessfullyAddedChildren)
			{
				RepComp->ServerRemoveItem(AddedChildId);
			}
			RepComp->ServerRemoveItem(EffectiveRequest.ObjectId);
			if (bDeductsBudget)
			{
				UpdatedRuntimeState.BudgetRemaining = FMath::Min(UpdatedRuntimeState.BudgetTotal, UpdatedRuntimeState.BudgetRemaining + TotalBudgetCost);
				ParcelActor->SetRuntimeState(UpdatedRuntimeState);
			}
			FBuildResult Conflict = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("CascadeChildConflict", "Failed to add child object during cascade placement."));
			OnPlacementRejected.Broadcast(Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, Conflict);
			OutServerRevision = RepComp->GetLayoutRevision();
			return Conflict;
		}
		OutServerRevision = RepComp->GetLayoutRevision();
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted %s placement parcel=%s object=%s asset=%s by %s (NewRevision=%d, CascadeChildren=%d)."),
		bSystemDriven ? TEXT("system") : TEXT("player"),
		*DescribeGuid(EffectiveRequest.ParcelId.Value),
		*DescribeGuid(EffectiveRequest.ObjectId.Value),
		*EffectiveRequest.AssetId.ToString(),
		*DescribeInstigator(Instigator),
		OutServerRevision,
		SuccessfullyAddedChildren.Num());

	// 建造背包桥接：主物体与所有级联子物体扣减库存 (P0-2)
	if (!bSystemDriven && InvAdapter.IsValid() && Instigator)
	{
		const FGameplayTag CommittedTag = AssetReg ? AssetReg->FindItemTagByAssetId(EffectiveRequest.AssetId) : FGameplayTag();
		InvAdapter->OnBuildingPlacementCommitted(Instigator, EffectiveRequest.AssetId, CommittedTag);

		for (int32 i = 0; i < SuccessfullyAddedChildren.Num(); ++i)
		{
			InvAdapter->OnBuildingPlacementCommitted(Instigator, PlacedChildAssets[i], PlacedChildTags[i]);
		}
	}

	// 服务端权威 SnapRegistry 占位：为父物体及所有子物体正确调用 OccupySocket (P0-2)
	if (SnapReg && ActiveConfig.BuildPlacement.bEnableSnapSockets)
	{
		auto OccupySocketForAsset = [this, SnapReg](const FPrimaryAssetId& AssetId, const FTransform& Transform, const FPlacedObjectId& ObjectId, const FHB_SnapSocketHandle& AttachedHandle = FHB_SnapSocketHandle())
			{
				if (AttachedHandle.IsValid())
				{
					SnapReg->OccupySocket(AttachedHandle, ObjectId);
					return;
				}

				if (const UBuildingAssetDefinition* AssetDef = ResolveAssetDefinition(AssetId))
				{
					for (UBuildPlacementRuleBase* Rule : AssetDef->PlacementRules)
					{
						if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
						{
							FHB_SnapSocketHandle SnapHandle;
							FTransform UnusedT;
							if (SnapReg->FindCompatibleFreeSocket(
								Transform.GetLocation(),
								RequireSnap->AttachDirection,
								RequireSnap->RequiredSocketCategoryTag,
								RequireSnap->SearchDistance * 1.5f + 50.0f,
								ObjectId,
								SnapHandle, UnusedT))
							{
								SnapReg->OccupySocket(SnapHandle, ObjectId);
								break;
							}
						}
					}
				}
			};

		const FTransform ParentWorldT(EffectiveRequest.RequestedTransform.Rotation, EffectiveRequest.RequestedTransform.Location, EffectiveRequest.RequestedTransform.Scale3D);

		// 专用服务器/服务端权威 SnapProvider 插槽注册 (P0-1)：先解析注册所有基座与子构件的 SnapProvider 插槽，确保后续占位能找到插槽
		RegisterSnapProviderFromCDO(SnapReg, EffectiveRequest.AssetId, ParentWorldT, EffectiveRequest.ObjectId);
		for (const FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
		{
			const FTransform ChildWorldT(ChildRecord.Transform.Rotation, ChildRecord.Transform.Location, ChildRecord.Transform.Scale3D);
			RegisterSnapProviderFromCDO(SnapReg, ChildRecord.AssetId, ChildWorldT, ChildRecord.ObjectId);
		}

		// 服务端权威 SnapRegistry 占位：为父物体及所有子物体正确调用 OccupySocket (P0-2)
		OccupySocketForAsset(EffectiveRequest.AssetId, ParentWorldT, EffectiveRequest.ObjectId, Record.AttachedSocketHandle);
		for (const FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
		{
			const FTransform ChildWorldT(ChildRecord.Transform.Rotation, ChildRecord.Transform.Location, ChildRecord.Transform.Scale3D);
			OccupySocketForAsset(ChildRecord.AssetId, ChildWorldT, ChildRecord.ObjectId, ChildRecord.AttachedSocketHandle);
		}
	}

	SnapGuard.Dismiss();

	FBuildResult SuccessResult = MakeSuccessResult();
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CmdResult;
		CmdResult.BuildResult = SuccessResult;
		CmdResult.CommandId = Request.CommandId;
		CmdResult.ServerRevision = OutServerRevision;
		CmdResult.FinalObjectId = EffectiveRequest.ObjectId;
		CmdResult.PreviewId = Request.PreviewId;
		CmdResult.FinalTransform = EffectiveRequest.RequestedTransform;
		CmdResult.ResourceDelta = -1 * (1 + SuccessfullyAddedChildren.Num());
		StorePartitionedCommandResult(Instigator, CacheCommandType, CmdResult);
	}
	RecordAudit(Request.CommandId, CacheCommandType, Instigator, EffectiveRequest.ParcelId, EffectiveRequest.ObjectId, OutServerRevision, true);

	OnPlacementCommitted.Broadcast(Instigator, ParcelActor, EffectiveRequest, OutServerRevision);

	// 为所有成功级联放置的子物体触发 OnPlacementCommitted 回调 (P0-2)
	for (const FPlacedObjectRecord& ChildRecord : EffectiveRequest.CascadeChildren)
	{
		FBuildAuthorityPlacementRequest ChildReq;
		ChildReq.ParcelId = EffectiveRequest.ParcelId;
		ChildReq.ObjectId = ChildRecord.ObjectId;
		ChildReq.AssetId = ChildRecord.AssetId;
		ChildReq.RequestedTransform = ChildRecord.Transform;
		ChildReq.VariantBits = ChildRecord.VariantBits;
		ChildReq.ClientRevision = OutServerRevision;
		OnPlacementCommitted.Broadcast(Instigator, ParcelActor, ChildReq, OutServerRevision);
	}
	return SuccessResult;
}

FBuildResult UHB_BuildAuthorityService::TryApplyRemoval(
	const FBuildAuthorityRemovalRequest& Request,
	APlayerController* Instigator,
	int32& OutServerRevision)
{
	OutServerRevision = 0;
	if (!HasAuthority()) return MakeFailureResult(EBuildValidationResult::Invalid, LOCTEXT("NoAuthority", "Authority service called without server authority."));

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (Instigator != nullptr && !ActiveConfig.BuildEditing.bEnableDemolish)
	{
		return MakeFailureResult(EBuildValidationResult::RuleRejected, LOCTEXT("DemolishDisabled", "Demolishing placed buildings is disabled in global settings."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(Request.ParcelId);
	if (!ParcelActor)
	{
		FBuildResult UnknownParcel = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcel", "Parcel could not be resolved on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, UnknownParcel);
		return UnknownParcel;
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	OutServerRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (ParcelDef.ParcelId.Value != Request.ParcelId.Value)
	{
		FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("ParcelMismatch", "Parcel id mismatch on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ParcelMismatch);
		return ParcelMismatch;
	}

	const bool bSkipOwnershipCheck = (Instigator == nullptr);
	if (!bSkipOwnershipCheck && IsExternalBuildEditLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && ParcelDef.IsCurrentlyLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLocked", "Parcel is currently locked."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && !CheckOwnership(ParcelDef, Instigator))
	{
		FBuildResult DeniedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, DeniedResult);
		return DeniedResult;
	}

	if (!ParcelActor->IsParcelEditable())
	{
		FBuildResult NotEditable = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditable", "Parcel is currently not editable."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotEditable);
		return NotEditable;
	}

	if (!RepComp)
	{
		FBuildResult NoRep = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponent", "Parcel has no BuildReplicationComponent."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NoRep);
		return NoRep;
	}

	// Partitioned idempotency cache hit (checked AFTER ownership/lock, BEFORE revision) (P1-05).
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CachedResult;
		if (TryGetPartitionedCommandResult(Instigator, EHB_BuildCommandType::Remove, Request.CommandId, CachedResult))
		{
			OutServerRevision = CachedResult.ServerRevision;
			return CachedResult.BuildResult;
		}
	}

	FBuildResult ValidationResult;
	if (!ValidatePlacementCommon(
			ParcelActor,
			Instigator,
			Request.ParcelId,
			Request.AssetId,
			Request.ObjectId,
			Request.PreviousTransform,
			Request.PreviousVariantBits,
			Request.ClientRevision,
			/*bCheckRevision*/ true,
			/*bRunPlacementRules*/ false,
			ValidationResult,
			bSkipOwnershipCheck))
	{
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ValidationResult);
		return ValidationResult;
	}

	// 必须在 ServerRemoveItem **之前** 抓 attachments：ServerRemoveItem 会同步触发
	// ActorLayoutRenderer::HandleItemRemoved → DespawnActor → SnapProviderComponent::EndPlay →
	// SnapRegistry::UnregisterProvider，之后 attachments 信息就丢失了。同时并集扫描
	// RepComp 的 AttachedSocketHandle / FarmingSubsystem，防止多层级联或 SnapRegistry 失步遗漏子物体。
	TArray<FPlacedObjectId> RemovedAttachments;
	CollectCascadeAttachedObjectIds(GetWorld(), RepComp, Request.ObjectId, RemovedAttachments);

	FPlacedObjectRecord RemovedRecord;
	if (!RepComp->ServerRemoveItem(Request.ObjectId, &RemovedRecord))
	{
		FBuildResult NotFound = MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFound", "Object id not found in layout."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotFound);
		OutServerRevision = RepComp->GetLayoutRevision();
		return NotFound;
	}

	OutServerRevision = RepComp->GetLayoutRevision();

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted removal parcel=%s object=%s by %s (NewRevision=%d)."),
		*DescribeGuid(Request.ParcelId.Value),
		*DescribeGuid(Request.ObjectId.Value),
		*DescribeInstigator(Instigator),
		OutServerRevision);

	const UHB_BuildAssetRegistry* AssetRegRemoval = UHB_BuildAssetRegistry::Get(Instigator ? static_cast<const UObject*>(Instigator) : static_cast<const UObject*>(this));
	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (ActiveConfig.BuildEditing.bEnableDemolishRefundOrDrop && InvAdapter.IsValid() && ShouldRefundInventoryForRecord(RemovedRecord))
	{
		const FGameplayTag RemovedTag = AssetRegRemoval ? AssetRegRemoval->FindItemTagByAssetId(RemovedRecord.AssetId) : FGameplayTag();
		InvAdapter->OnBuildingRemovalCommitted(Instigator, RemovedRecord.AssetId, RemovedTag);
	}

	// 级联拆除所有依附于该基座的子物体（如桌上的装饰物、墙上的挂饰等）(P0-2, P0-09)
	int32 CascadeRemovedCount = 0;
	int32 RefundableBudgetCount = ShouldRefundBudgetForRecord(RemovedRecord, /*bSystemDriven*/ false) ? 1 : 0;
	for (const FPlacedObjectId& ChildId : RemovedAttachments)
	{
		FPlacedObjectRecord RemovedChildRecord;
		if (RepComp->ServerRemoveItem(ChildId, &RemovedChildRecord))
		{
			++CascadeRemovedCount;
			if (ShouldRefundBudgetForRecord(RemovedChildRecord, /*bSystemDriven*/ false)) ++RefundableBudgetCount;

			UE_LOG(LogHomelandBuilder, Log,
				TEXT("Authority: cascade removed attached child object %s from parent %s."),
				*DescribeGuid(ChildId.Value),
				*DescribeGuid(Request.ObjectId.Value));

			if (ActiveConfig.BuildEditing.bEnableDemolishRefundOrDrop && InvAdapter.IsValid() && ShouldRefundInventoryForRecord(RemovedChildRecord))
			{
				const FGameplayTag ChildTag = AssetRegRemoval ? AssetRegRemoval->FindItemTagByAssetId(RemovedChildRecord.AssetId) : FGameplayTag();
				InvAdapter->OnBuildingRemovalCommitted(Instigator, RemovedChildRecord.AssetId, ChildTag);
			}
		}
	}

	const int32 BaseBudgetCost = ActiveConfig.BuildPlacement.bEnablePlacementBudget ? GetEffectiveBasePlacementBudgetCost() : 0;
	const int32 BudgetCost = FMath::Max(0, FMath::RoundToInt(static_cast<float>(BaseBudgetCost) * FMath::Max(0.0f, ActiveConfig.BuildPlacement.GlobalPlacementBudgetCostScale)));
	const int32 TotalRefundBudget = BudgetCost * RefundableBudgetCount;
	if (TotalRefundBudget > 0)
	{
		FParcelRuntimeState UpdatedRuntimeState = ParcelActor->GetRuntimeState();
		if (UpdatedRuntimeState.BudgetTotal > 0)
		{
			UpdatedRuntimeState.BudgetRemaining = FMath::Min(UpdatedRuntimeState.BudgetTotal, UpdatedRuntimeState.BudgetRemaining + TotalRefundBudget);
			ParcelActor->SetRuntimeState(UpdatedRuntimeState);
		}
	}

	// 服务端权威 SnapRegistry 释放附着并注销 Provider (P0-1)
	if (UWorld* AuthorityWorld = GetWorld())
	{
		if (UHB_SnapRegistry* SnapRegistry = AuthorityWorld->GetSubsystem<UHB_SnapRegistry>())
		{
			SnapRegistry->ReleaseAttachment(Request.ObjectId);
			SnapRegistry->UnregisterProvider(Request.ObjectId.Value);
			for (const FPlacedObjectId& ChildId : RemovedAttachments)
			{
				SnapRegistry->ReleaseAttachment(ChildId);
				SnapRegistry->UnregisterProvider(ChildId.Value);
			}
		}
	}

	OutServerRevision = RepComp->GetLayoutRevision();

	OnRemovalCommitted.Broadcast(Instigator, ParcelActor, RemovedRecord, OutServerRevision, RemovedAttachments);

	FBuildResult SuccessResult = MakeSuccessResult();
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CmdResult;
		CmdResult.BuildResult = SuccessResult;
		CmdResult.CommandId = Request.CommandId;
		CmdResult.ServerRevision = OutServerRevision;
		CmdResult.FinalObjectId = Request.ObjectId;
		CmdResult.ResourceDelta = 1 + CascadeRemovedCount;
		StorePartitionedCommandResult(Instigator, EHB_BuildCommandType::Remove, CmdResult);
	}
	RecordAudit(Request.CommandId, EHB_BuildCommandType::Remove, Instigator, Request.ParcelId, Request.ObjectId, OutServerRevision, true);

	return SuccessResult;
}

FBuildResult UHB_BuildAuthorityService::TryApplyVariantChange(
	const FBuildAuthorityVariantRequest& Request,
	APlayerController* Instigator,
	int32& OutServerRevision)
{
	OutServerRevision = 0;
	if (!HasAuthority()) return MakeFailureResult(EBuildValidationResult::Invalid, LOCTEXT("NoAuthority", "Authority service called without server authority."));

	if (Instigator != nullptr && !UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableVariantCycling)
	{
		return MakeFailureResult(EBuildValidationResult::RuleRejected, LOCTEXT("VariantCyclingDisabled", "Variant cycling is disabled in global settings."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(Request.ParcelId);
	if (!ParcelActor)
	{
		FBuildResult UnknownParcel = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcel", "Parcel could not be resolved on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, UnknownParcel);
		return UnknownParcel;
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	OutServerRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (ParcelDef.ParcelId.Value != Request.ParcelId.Value)
	{
		FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("ParcelMismatch", "Parcel id mismatch on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ParcelMismatch);
		return ParcelMismatch;
	}

	const bool bSkipOwnershipCheck = (Instigator == nullptr);
	if (!bSkipOwnershipCheck && IsExternalBuildEditLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && ParcelDef.IsCurrentlyLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLocked", "Parcel is currently locked."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && !CheckOwnership(ParcelDef, Instigator))
	{
		FBuildResult DeniedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, DeniedResult);
		return DeniedResult;
	}

	if (!ParcelActor->IsParcelEditable())
	{
		FBuildResult NotEditable = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditable", "Parcel is currently not editable."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotEditable);
		return NotEditable;
	}

	if (!RepComp)
	{
		FBuildResult NoRep = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponent", "Parcel has no BuildReplicationComponent."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NoRep);
		return NoRep;
	}

	// Partitioned idempotency cache hit (checked AFTER ownership/lock, BEFORE revision) (P1-05).
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CachedResult;
		if (TryGetPartitionedCommandResult(Instigator, EHB_BuildCommandType::VariantChange, Request.CommandId, CachedResult))
		{
			OutServerRevision = CachedResult.ServerRevision;
			return CachedResult.BuildResult;
		}
	}

	FBuildResult ValidationResult;
	if (!ValidatePlacementCommon(
			ParcelActor,
			Instigator,
			Request.ParcelId,
			Request.AssetId,
			Request.ObjectId,
			Request.ObjectTransform,
			Request.NewVariantBits,
			Request.ClientRevision,
			/*bCheckRevision*/ true,
			/*bRunPlacementRules*/ false,
			ValidationResult,
			bSkipOwnershipCheck))
	{
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ValidationResult);
		return ValidationResult;
	}

	// Resolve target record's authoritative AssetId (fallback to Request.AssetId if record lookup deferred)
	FPlacedObjectRecord ExistingRecord;
	const FPrimaryAssetId AuthoritativeAssetId = RepComp->FindRecord(Request.ObjectId, ExistingRecord)
		? ExistingRecord.AssetId
		: Request.AssetId;

	UBuildingAssetDefinition* AssetDefinition = ResolveAssetDefinition(AuthoritativeAssetId);
	FBuildResult VariantError;
	if (!ValidateVariantBits(
			AssetDefinition,
			Request.NewVariantBits,
			/*bSystemDriven*/ bSkipOwnershipCheck,
			/*bGameplayDriven*/ false,
			/*bIsPlacement*/ false,
			Request.ObjectId,
			VariantError))
	{
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, VariantError);
		return VariantError;
	}

	FPlacedObjectRecord PreviousRecord;
	if (!RepComp->ServerUpdateVariant(Request.ObjectId, Request.NewVariantBits, &PreviousRecord))
	{
		FBuildResult NotFound = MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundVariant", "Object id not found in layout for variant change."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotFound);
		OutServerRevision = RepComp->GetLayoutRevision();
		return NotFound;
	}

	OutServerRevision = RepComp->GetLayoutRevision();

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted variant change parcel=%s object=%s old=%d new=%d by %s (NewRevision=%d)."),
		*DescribeGuid(Request.ParcelId.Value),
		*DescribeGuid(Request.ObjectId.Value),
		Request.PreviousVariantBits,
		Request.NewVariantBits,
		*DescribeInstigator(Instigator),
		OutServerRevision);

	OnVariantCommitted.Broadcast(Instigator, ParcelActor, Request, OutServerRevision);

	FBuildResult SuccessResult = MakeSuccessResult();
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CmdResult;
		CmdResult.BuildResult = SuccessResult;
		CmdResult.CommandId = Request.CommandId;
		CmdResult.ServerRevision = OutServerRevision;
		CmdResult.FinalObjectId = Request.ObjectId;
		CmdResult.FinalTransform = Request.ObjectTransform;
		StorePartitionedCommandResult(Instigator, EHB_BuildCommandType::VariantChange, CmdResult);
	}
	RecordAudit(Request.CommandId, EHB_BuildCommandType::VariantChange, Instigator, Request.ParcelId, Request.ObjectId, OutServerRevision, true);

	return SuccessResult;
}

void UHB_BuildAuthorityService::RegisterSnapProviderFromCDO(
	UHB_SnapRegistry* SnapReg,
	const FPrimaryAssetId& AssetId,
	const FTransform& Transform,
	const FPlacedObjectId& ObjectId)
{
	if (!SnapReg || !AssetId.IsValid() || !ObjectId.IsValid()) return;
	if (SnapReg->IsProviderRegistered(ObjectId.Value)) return;

	UBuildingAssetDefinition* AssetDef = nullptr;
	if (const UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(SnapReg))
	{
		AssetDef = Registry->FindAssetDefinition(AssetId);
	}
	if (!AssetDef)
	{
		const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
		if (AssetPath.IsValid()) AssetDef = Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
	}
	if (!AssetDef)
	{
		if (const UWorld* SnapWorld = SnapReg->GetWorld())
		{
			if (const UHBF_FarmingSubsystem* FarmSub = SnapWorld->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				AssetDef = FarmSub->GetPlantDefinitionByAssetId(AssetId);
			}
		}
	}
	if (!AssetDef) return;

	UClass* ActorClass = AssetDef->ActorClass.Get();
	if (!ActorClass && !AssetDef->ActorClass.IsNull()) ActorClass = AssetDef->ActorClass.LoadSynchronous();
	if (!ActorClass) return;

	if (const AActor* CDO = ActorClass->GetDefaultObject<AActor>())
	{
		if (const UHB_SnapProviderComponent* ProviderCDO = CDO->FindComponentByClass<UHB_SnapProviderComponent>())
		{
			const TArray<FHB_SnapSocket> Sockets = ProviderCDO->GetResolvedSockets();
			if (Sockets.Num() > 0)
			{
				SnapReg->RegisterProvider(ObjectId.Value, Transform, Sockets, nullptr);
			}
		}
	}
}

void UHB_BuildAuthorityService::RestoreSocketsAndOccupancyForLayout(
	UWorld* World,
	const TArray<FPlacedObjectRecord>& PlacedObjects)
{
	if (!World) return;
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!SnapReg) return;
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();

	// Pass 1: 先注册所有 Provider
	for (const FPlacedObjectRecord& Record : PlacedObjects)
	{
		if (!Record.IsValid()) continue;
		const FTransform WorldT(Record.Transform.Rotation, Record.Transform.Location, Record.Transform.Scale3D);
		RegisterSnapProviderFromCDO(SnapReg, Record.AssetId, WorldT, Record.ObjectId);
	}

	// Pass 2: 对带有 RequireSnap 的物体恢复 OccupySocket 占用（若为植物则同步绑定 OwningProviderId）
	const UHB_BuildAssetRegistry* BuildAssetRegistry = UHB_BuildAssetRegistry::Get(World);
	for (const FPlacedObjectRecord& Record : PlacedObjects)
	{
		if (!Record.IsValid()) continue;

		const UBuildingAssetDefinition* AssetDef = BuildAssetRegistry ? BuildAssetRegistry->FindAssetDefinition(Record.AssetId) : nullptr;
		if (!AssetDef)
		{
			const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(Record.AssetId);
			if (AssetPath.IsValid()) AssetDef = Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
		}
		if (!AssetDef && FarmSub) AssetDef = FarmSub->GetPlantDefinitionByAssetId(Record.AssetId);
		if (!AssetDef) continue;

		for (UBuildPlacementRuleBase* Rule : AssetDef->PlacementRules)
		{
			if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
			{
				FHB_SnapSocketHandle SnapHandle = Record.AttachedSocketHandle;
				bool bHaveHandle = SnapHandle.IsValid();
				if (!bHaveHandle)
				{
					FTransform UnusedT;
					bHaveHandle = SnapReg->FindCompatibleFreeSocket(
						Record.Transform.Location,
						RequireSnap->AttachDirection,
						RequireSnap->RequiredSocketCategoryTag,
						RequireSnap->SearchDistance * 1.5f + 50.0f,
						Record.ObjectId,
						SnapHandle,
						UnusedT);
				}
				if (bHaveHandle)
				{
					SnapReg->OccupySocket(SnapHandle, Record.ObjectId);

					if (FarmSub)
					{
						FHBF_PlantInstanceData PlantData;
						if (FarmSub->GetPlantData(Record.ObjectId, PlantData))
						{
							if (!PlantData.OwningProviderId.IsValid())
							{
								PlantData.OwningProviderId = SnapHandle.ProviderId;
								FarmSub->SetPlantData(Record.ObjectId, PlantData);
							}
						}
					}
					break;
				}
			}
		}
	}
}

FBuildResult UHB_BuildAuthorityService::TryApplyMove(
	const FBuildAuthorityMoveRequest& Request,
	APlayerController* Instigator,
	int32& OutServerRevision)
{
	OutServerRevision = 0;
	if (!HasAuthority()) return MakeFailureResult(EBuildValidationResult::Invalid, LOCTEXT("NoAuthority", "Authority service called without server authority."));

	if (Instigator != nullptr && !UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnablePickupAndMove)
	{
		return MakeFailureResult(EBuildValidationResult::RuleRejected, LOCTEXT("PickupAndMoveDisabled", "Picking up and moving placed buildings is disabled in global settings."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(Request.ParcelId);
	if (!ParcelActor)
	{
		FBuildResult UnknownParcel = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcel", "Parcel actor not found on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, UnknownParcel);
		return UnknownParcel;
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	OutServerRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (ParcelDef.ParcelId.Value != Request.ParcelId.Value)
	{
		FBuildResult ParcelMismatch = MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("ParcelMismatch", "Parcel id mismatch on server."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ParcelMismatch);
		return ParcelMismatch;
	}

	const bool bSkipOwnershipCheck = (Instigator == nullptr);
	if (!bSkipOwnershipCheck && IsExternalBuildEditLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && ParcelDef.IsCurrentlyLocked())
	{
		FBuildResult LockedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLocked", "Parcel is currently locked."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, LockedResult);
		return LockedResult;
	}

	if (!bSkipOwnershipCheck && !CheckOwnership(ParcelDef, Instigator))
	{
		FBuildResult DeniedResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, DeniedResult);
		return DeniedResult;
	}

	if (!ParcelActor->IsParcelEditable())
	{
		FBuildResult NotEditable = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditableMove", "Parcel is currently not editable."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotEditable);
		return NotEditable;
	}

	if (!RepComp)
	{
		FBuildResult NoRep = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponent", "Parcel has no BuildReplicationComponent."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NoRep);
		return NoRep;
	}

	// Partitioned idempotency cache hit (checked AFTER ownership/lock, BEFORE revision) (P1-05).
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CachedResult;
		if (TryGetPartitionedCommandResult(Instigator, EHB_BuildCommandType::Move, Request.CommandId, CachedResult))
		{
			OutServerRevision = CachedResult.ServerRevision;
			return CachedResult.BuildResult;
		}
	}

	if (Request.CascadeMovedChildren.Num() > HB_WireLimits::MaxCascadeChildren)
	{
		FBuildResult TooManyChildren = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("TooManyCascadeMoveChildren", "Cascade moved children count exceeds maximum server limit."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, TooManyChildren);
		return TooManyChildren;
	}

	FBuildTransform SanitizedNewTransform;
	{
		FBuildResult TransformError;
		if (!SanitizeAndValidateTransform(Request.NewTransform, SanitizedNewTransform, TransformError))
		{
			OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, TransformError);
			return TransformError;
		}
	}

	// 强制乐观锁修订版本校验，防止并发冲突与作弊绕过 (P0-3)
	if (OutServerRevision != Request.ClientRevision)
	{
		FBuildResult RevMismatch = MakeFailureResult(EBuildValidationResult::InvalidRevision,
			LOCTEXT("RevisionMismatch", "Client layout revision is out of date."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, RevMismatch);
		return RevMismatch;
	}

	FPlacedObjectRecord PrevRecord;
	if (!RepComp->FindRecord(Request.ObjectId, PrevRecord))
	{
		FBuildResult NotFound = MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFound", "Object id not found in layout."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotFound);
		return NotFound;
	}

	UWorld* World = GetWorld();
	UHB_SnapRegistry* SnapReg = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	TArray<FPlacedObjectId> ServerAttachments;
	CollectCascadeAttachedObjectIds(World, RepComp, Request.ObjectId, ServerAttachments);

	// 缺陷 3 修复：在服务端校验新位置前临时隐藏自身及子物体的 HISM 实例，避免与旧位置自身碰撞 (HB-WP3)
	UHB_InstancedLayoutRendererComponent* InstancedRenderer = ParcelActor->GetInstancedLayoutRenderer();
	struct FHISMVisibilityGuard
	{
		UHB_InstancedLayoutRendererComponent* Renderer = nullptr;
		FPlacedObjectId MainId;
		TArray<FPlacedObjectId> ChildIds;
		bool bSuppressed = false;

		~FHISMVisibilityGuard()
		{
			if (bSuppressed && Renderer)
			{
				Renderer->SetInstanceHidden(MainId.Value, false);
				for (const FPlacedObjectId& ChildId : ChildIds)
				{
					Renderer->SetInstanceHidden(ChildId.Value, false);
				}
			}
		}

		void Dismiss()
		{
			bSuppressed = false;
		}
	};

	FHISMVisibilityGuard HISMGuard;
	if (InstancedRenderer)
	{
		InstancedRenderer->SetInstanceHidden(Request.ObjectId.Value, true);
		for (const FPlacedObjectId& ChildId : ServerAttachments)
		{
			InstancedRenderer->SetInstanceHidden(ChildId.Value, true);
		}
		HISMGuard.Renderer = InstancedRenderer;
		HISMGuard.MainId = Request.ObjectId;
		HISMGuard.ChildIds = ServerAttachments;
		HISMGuard.bSuppressed = true;
	}

	FBuildResult ValidationResult;
	if (!ValidatePlacementCommon(
			ParcelActor,
			Instigator,
			Request.ParcelId,
			PrevRecord.AssetId,
			Request.ObjectId,
			SanitizedNewTransform,
			PrevRecord.VariantBits,
			Request.ClientRevision,
			/*bCheckRevision*/ true,
			/*bRunPlacementRules*/ true,
			ValidationResult,
			bSkipOwnershipCheck))
	{
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, ValidationResult);
		return ValidationResult;
	}

	FTransform MainNewTransform(SanitizedNewTransform.Rotation, SanitizedNewTransform.Location, SanitizedNewTransform.Scale3D);
	if (ValidationResult.bResolvedSnapTransformValid)
	{
		MainNewTransform.SetLocation(ValidationResult.ResolvedSnapTransform.GetLocation());
		MainNewTransform.SetRotation(ValidationResult.ResolvedSnapTransform.GetRotation());
	}

	// 缺陷 2 修复：在校验级联子物体前先更新父物体及通过校验的子物体插槽坐标，天然支持三层及以上级联移动吸附校验 (HB-WP2)
	struct FSnapMoveEntry
	{
		FGuid ProviderId;
		FTransform OldTransform;
	};

	struct FSnapMoveGuard
	{
		UHB_SnapRegistry* SnapRegistry = nullptr;
		TArray<FSnapMoveEntry> MovedEntries;
		bool bMoved = false;

		~FSnapMoveGuard()
		{
			if (!bMoved || !SnapRegistry) return;
			for (int32 i = MovedEntries.Num() - 1; i >= 0; --i)
			{
				SnapRegistry->RefreshProviderTransform(MovedEntries[i].ProviderId, MovedEntries[i].OldTransform);
			}
		}

		void Dismiss()
		{
			bMoved = false;
		}

		void RefreshAndTrack(const FGuid& ProviderId, const FTransform& OldTransform, const FTransform& NewTransform)
		{
			if (!SnapRegistry || !ProviderId.IsValid()) return;
			if (!SnapRegistry->IsProviderRegistered(ProviderId)) return;

			for (const FSnapMoveEntry& Entry : MovedEntries)
			{
				if (Entry.ProviderId == ProviderId)
				{
					SnapRegistry->RefreshProviderTransform(ProviderId, NewTransform);
					return;
				}
			}

			SnapRegistry->RefreshProviderTransform(ProviderId, NewTransform);
			MovedEntries.Add({ ProviderId, OldTransform });
			bMoved = true;
		}

		void AddRecord(const FPlacedObjectRecord& OldRecord, const FPlacedObjectRecord& NewRecord)
		{
			if (!OldRecord.IsValid() || !NewRecord.IsValid()) return;
			const FTransform OldT(OldRecord.Transform.Rotation, OldRecord.Transform.Location, OldRecord.Transform.Scale3D);
			const FTransform NewT(NewRecord.Transform.Rotation, NewRecord.Transform.Location, NewRecord.Transform.Scale3D);
			RefreshAndTrack(NewRecord.ObjectId.Value, OldT, NewT);
		}
	};

	const FTransform PrevParentTransform(PrevRecord.Transform.Rotation, PrevRecord.Transform.Location, PrevRecord.Transform.Scale3D);
	FSnapMoveGuard SnapMoveGuard;
	SnapMoveGuard.SnapRegistry = SnapReg;
	if (SnapReg)
	{
		SnapMoveGuard.RefreshAndTrack(Request.ObjectId.Value, PrevParentTransform, MainNewTransform);
	}

	const FTransform DeltaTransform = PrevParentTransform.Inverse() * MainNewTransform;

	// 校验客户端上传的 CascadeMovedChildren 中是否有非法或不属于该 Provider 的子物体
	for (const FPlacedObjectRecord& ClientChild : Request.CascadeMovedChildren)
	{
		if (!ClientChild.IsValid() || !ServerAttachments.Contains(ClientChild.ObjectId))
		{
			FBuildResult InvalidChild = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("InvalidCascadeChild", "Cascade moved child does not belong to provider or parcel."));
			OutServerRevision = RepComp->GetLayoutRevision();
			OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, ClientChild.ObjectId, InvalidChild);
			return InvalidChild;
		}
	}

	// 服务端权威构建所有附着子物体列表与目标坐标，防止客户端漏传悬空或篡改属性 (P0-4 / P0-7)
	TArray<FPlacedObjectRecord> EffectiveCascadeMovedChildren;
	for (const FPlacedObjectId& ChildId : ServerAttachments)
	{
		FPlacedObjectRecord OriginalChildRec;
		if (RepComp->FindRecord(ChildId, OriginalChildRec))
		{
			const FTransform ChildOldT(OriginalChildRec.Transform.Rotation, OriginalChildRec.Transform.Location, OriginalChildRec.Transform.Scale3D);
			const FTransform ComputedNewT = ChildOldT * DeltaTransform;

			FPlacedObjectRecord ChildRecord = OriginalChildRec;
			// 始终使用服务端权威属性 (AssetId, VariantBits, Flags, RuntimeState)。
			// 若客户端指定了子物体坐标，采用客户端坐标校验（脱离插槽、非法缩放或越界将被拦截）；
			// 若客户端未传，则使用服务端权威计算的相对位移坐标，防止漏传悬空。
			const FPlacedObjectRecord* ClientChild = Request.CascadeMovedChildren.FindByPredicate(
				[&](const FPlacedObjectRecord& R) { return R.ObjectId == ChildId; });

			if (ClientChild)
			{
				FBuildResult ChildTransformError;
				FBuildTransform SanitizedChildT;
				if (!SanitizeAndValidateTransform(ClientChild->Transform, SanitizedChildT, ChildTransformError))
				{
					OutServerRevision = RepComp->GetLayoutRevision();
					OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, ChildId, ChildTransformError);
					return ChildTransformError;
				}
				ChildRecord.Transform = SanitizedChildT;
			}
			else
			{
				ChildRecord.Transform.Location = ComputedNewT.GetLocation();
				ChildRecord.Transform.Rotation = ComputedNewT.Rotator().GetNormalized();
				ChildRecord.Transform.Scale3D = ComputedNewT.GetScale3D();
			}

			EffectiveCascadeMovedChildren.Add(ChildRecord);
		}
	}

	for (FPlacedObjectRecord& ChildRecord : EffectiveCascadeMovedChildren)
	{
		if (!ChildRecord.IsValid()) continue;
		if (ChildRecord.ParcelId.Value != Request.ParcelId.Value)
		{
			FBuildResult InvalidChild = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("InvalidCascadeChild", "Cascade moved child does not belong to provider or parcel."));
			OutServerRevision = RepComp->GetLayoutRevision();
			OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, ChildRecord.ObjectId, InvalidChild);
			return InvalidChild;
		}

		FBuildResult ChildValidation;
		if (!ValidatePlacementCommon(
				ParcelActor,
				Instigator,
				Request.ParcelId,
				ChildRecord.AssetId,
				ChildRecord.ObjectId,
				ChildRecord.Transform,
				ChildRecord.VariantBits,
				Request.ClientRevision,
				/*bCheckRevision*/ false,
				/*bRunPlacementRules*/ true,
				ChildValidation,
				bSkipOwnershipCheck))
		{
			OutServerRevision = RepComp->GetLayoutRevision();
			OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, ChildRecord.ObjectId, ChildValidation);
			return ChildValidation;
		}

		if (ChildValidation.bResolvedSnapTransformValid)
		{
			const FTransform& SnapT = ChildValidation.ResolvedSnapTransform;
			ChildRecord.Transform.Location = SnapT.GetLocation();
			ChildRecord.Transform.Rotation = SnapT.Rotator();
		}

		if (ChildValidation.ResolvedSnapHandle.IsValid())
		{
			ChildRecord.AttachedSocketHandle = ChildValidation.ResolvedSnapHandle;
		}
		else if (!(ChildRecord.AttachedSocketHandle.IsValid()
			&& (ChildRecord.AttachedSocketHandle.ProviderId == Request.ObjectId.Value
				|| ServerAttachments.Contains(FPlacedObjectId(ChildRecord.AttachedSocketHandle.ProviderId)))))
		{
			ChildRecord.AttachedSocketHandle = FHB_SnapSocketHandle();
		}

		// 递进刷新：若 ChildRecord 自身也是 SnapProvider（如多层级结构中的桌上搁架、墙体等），
		// 在其通过校验后，将其在 SnapRegistry 中的插槽坐标刷新为新位置，天然支持三层及以上无限层级级联移动校验
		if (SnapReg && SnapReg->IsProviderRegistered(ChildRecord.ObjectId.Value))
		{
			FPlacedObjectRecord PrevChildRecord;
			if (RepComp->FindRecord(ChildRecord.ObjectId, PrevChildRecord))
			{
				SnapMoveGuard.AddRecord(PrevChildRecord, ChildRecord);
			}
		}
	}

	const FHB_SnapSocketHandle MainSocketHandle = ValidationResult.ResolvedSnapHandle;
	if (!RepComp->ServerUpdateTransform(Request.ObjectId, MainNewTransform, nullptr, &MainSocketHandle))
	{
		FBuildResult NotFound = MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFound", "Object id not found in layout."));
		OutServerRevision = RepComp->GetLayoutRevision();
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, NotFound);
		return NotFound;
	}

	TArray<FPlacedObjectId> SuccessfullyMovedChildren;
	TMap<FPlacedObjectId, FTransform> OriginalChildTransforms;
	TMap<FPlacedObjectId, FHB_SnapSocketHandle> OriginalChildSockets;
	bool bCascadeMoveFailed = false;

	for (const FPlacedObjectRecord& ChildRecord : EffectiveCascadeMovedChildren)
	{
		if (!ChildRecord.IsValid()) continue;
		FPlacedObjectRecord OriginalChildRec;
		if (RepComp->FindRecord(ChildRecord.ObjectId, OriginalChildRec))
		{
			OriginalChildTransforms.Add(ChildRecord.ObjectId,
				FTransform(OriginalChildRec.Transform.Rotation, OriginalChildRec.Transform.Location, OriginalChildRec.Transform.Scale3D));
			OriginalChildSockets.Add(ChildRecord.ObjectId, OriginalChildRec.AttachedSocketHandle);
		}

		const FTransform ChildTransform(ChildRecord.Transform.Rotation, ChildRecord.Transform.Location, ChildRecord.Transform.Scale3D);
		if (!RepComp->ServerUpdateTransform(ChildRecord.ObjectId, ChildTransform, nullptr, &ChildRecord.AttachedSocketHandle))
		{
			bCascadeMoveFailed = true;
			break;
		}
		SuccessfullyMovedChildren.Add(ChildRecord.ObjectId);
	}

	if (bCascadeMoveFailed)
	{
		for (const FPlacedObjectId& MovedChildId : SuccessfullyMovedChildren)
		{
			if (const FTransform* OriginalT = OriginalChildTransforms.Find(MovedChildId))
			{
				const FHB_SnapSocketHandle* OrigSocket = OriginalChildSockets.Find(MovedChildId);
				RepComp->ServerUpdateTransform(MovedChildId, *OriginalT, nullptr, OrigSocket);
			}
		}
		RepComp->ServerUpdateTransform(Request.ObjectId, PrevParentTransform, nullptr, &PrevRecord.AttachedSocketHandle);
		OutServerRevision = RepComp->GetLayoutRevision();
		FBuildResult CascadeFail = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("CascadeChildMoveFailed", "Failed to update transform for child object during cascade move."));
		OnPlacementRejected.Broadcast(Instigator, Request.ParcelId, Request.ObjectId, CascadeFail);
		return CascadeFail;
	}

	SnapMoveGuard.Dismiss();
	HISMGuard.Dismiss();

	// 若有部分附件未包含在级联移动中，恢复其 HISM 显隐状态，避免被永久隐藏为零缩放 (P1-Robustness)
	for (const FPlacedObjectId& ChildId : ServerAttachments)
	{
		const bool bWasMoved = EffectiveCascadeMovedChildren.ContainsByPredicate(
			[&ChildId](const FPlacedObjectRecord& Record) { return Record.ObjectId == ChildId; });
		if (!bWasMoved && InstancedRenderer) InstancedRenderer->SetInstanceHidden(ChildId.Value, false);
	}

	OutServerRevision = RepComp->GetLayoutRevision();

	if (SnapReg)
	{
		// 释放原有的插槽附着，并直接复用校验通过的 ResolvedSnapHandle 占用新插槽 (HB-WP)
		SnapReg->ReleaseAttachment(Request.ObjectId);
		if (ValidationResult.ResolvedSnapHandle.IsValid()) SnapReg->OccupySocket(ValidationResult.ResolvedSnapHandle, Request.ObjectId);

		SnapReg->RefreshProviderTransform(Request.ObjectId.Value, MainNewTransform);
		for (const FPlacedObjectRecord& ChildRecord : EffectiveCascadeMovedChildren)
		{
			if (!ChildRecord.IsValid()) continue;
			SnapReg->ReleaseAttachment(ChildRecord.ObjectId);
			if (ChildRecord.AttachedSocketHandle.IsValid()) SnapReg->OccupySocket(ChildRecord.AttachedSocketHandle, ChildRecord.ObjectId);
			const FTransform ChildTransform(ChildRecord.Transform.Rotation, ChildRecord.Transform.Location, ChildRecord.Transform.Scale3D);
			SnapReg->RefreshProviderTransform(ChildRecord.ObjectId.Value, ChildTransform);
		}
	}

	FBuildTransform FinalMainBuildTransform;
	FinalMainBuildTransform.Location = MainNewTransform.GetLocation();
	FinalMainBuildTransform.Rotation = MainNewTransform.Rotator();
	FinalMainBuildTransform.Scale3D = MainNewTransform.GetScale3D();

	FBuildAuthorityMoveRequest EffectiveMoveRequest = Request;
	EffectiveMoveRequest.NewTransform = FinalMainBuildTransform;
	EffectiveMoveRequest.CascadeMovedChildren = EffectiveCascadeMovedChildren;

	FBuildResult SuccessResult = MakeSuccessResult();
	if (Request.CommandId.IsValid())
	{
		FHB_BuildCommandResult CmdResult;
		CmdResult.BuildResult = SuccessResult;
		CmdResult.CommandId = Request.CommandId;
		CmdResult.ServerRevision = OutServerRevision;
		CmdResult.FinalObjectId = Request.ObjectId;
		CmdResult.FinalTransform = FinalMainBuildTransform;
		StorePartitionedCommandResult(Instigator, EHB_BuildCommandType::Move, CmdResult);
	}

	RecordAudit(Request.CommandId, EHB_BuildCommandType::Move, Instigator, Request.ParcelId, Request.ObjectId, OutServerRevision, true);
	OnMoveCommitted.Broadcast(Instigator, ParcelActor, EffectiveMoveRequest, OutServerRevision);
	return SuccessResult;
}

FBuildResult UHB_BuildAuthorityService::TryApplyMove(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	const FTransform& NewTransform,
	APlayerController* Instigator,
	int32& OutServerRevision)
{
	FBuildAuthorityMoveRequest Req;
	Req.ParcelId = ParcelId;
	Req.ObjectId = ObjectId;
	Req.NewTransform.Location = NewTransform.GetLocation();
	Req.NewTransform.Rotation = NewTransform.Rotator();
	Req.NewTransform.Scale3D = NewTransform.GetScale3D();
	if (AParcelRuntimeActor* ParcelActor = FindParcelActor(ParcelId))
	{
		if (const UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
		{
			Req.ClientRevision = RepComp->GetLayoutRevision();
			FPlacedObjectRecord PrevRecord;
			if (RepComp->FindRecord(ObjectId, PrevRecord)) Req.PreviousTransform = PrevRecord.Transform;
		}
	}
	return TryApplyMove(Req, Instigator, OutServerRevision);
}


FBuildResult UHB_BuildAuthorityService::TryApplyRuntimeStateUpdate(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	const TArray<uint8>& InRuntimeState,
	APlayerController* Instigator)
{
	if (!HasAuthority())
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoAuthority", "Authority service called without server authority."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor)
	{
		return MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcelRuntimeState", "Parcel not found for runtime state update."));
	}

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (Instigator != nullptr)
	{
		if (IsExternalBuildEditLocked())
		{
			return MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		}

		if (ParcelDef.IsCurrentlyLocked())
		{
			return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("ParcelLockedRuntimeState", "Parcel is currently locked."));
		}

		if (!CheckOwnership(ParcelDef, Instigator))
		{
			return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("OwnershipDeniedRuntimeState", "Player does not own this parcel."));
		}

		if (!ParcelActor->IsParcelEditable())
		{
			return MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("ParcelNotEditableRuntimeState", "Parcel is currently not editable."));
		}
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	if (!RepComp)
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponentRuntimeState", "Parcel has no BuildReplicationComponent."));
	}

	if (InRuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes)
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("RuntimeStateTooLarge", "Runtime state payload exceeds maximum size limit (4KB)."));
	}

	FPlacedObjectRecord PrevRecord;
	if (!RepComp->FindRecord(ObjectId, PrevRecord))
	{
		return MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundRuntimeState", "Object id not found in layout for runtime state update."));
	}

	UBuildingAssetDefinition* AssetDefinition = ResolveAssetDefinition(PrevRecord.AssetId);
	if (!AssetDefinition)
	{
		return MakeFailureResult(EBuildValidationResult::AssetMissing,
			LOCTEXT("AssetMissing", "Asset definition could not be resolved."));
	}

	if (AssetDefinition->RenderMode == EHB_RenderMode::ISM && InRuntimeState.Num() > 0)
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ISMHasNoRuntimeState", "ISM assets cannot have a runtime state."));
	}

	// Reject client attempts to directly overwrite authoritative farming runtime states (P1-22).
	if (Instigator != nullptr)
	{
		bool bIsAuthoritativeFarmingObject = IsAuthoritativeFarmingAsset(AssetDefinition) || HasHBS1Header(InRuntimeState);
		if (!bIsAuthoritativeFarmingObject)
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
				{
					FHBF_SoilData UnusedSoil;
					FHBF_PlantInstanceData UnusedPlant;
					if (FarmSub->GetSoilData(ObjectId.Value, UnusedSoil) || FarmSub->GetPlantData(ObjectId, UnusedPlant))
					{
						bIsAuthoritativeFarmingObject = true;
					}
				}
			}
		}

		if (bIsAuthoritativeFarmingObject)
		{
			return MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("FarmingRuntimeStateProtected", "Authoritative farming runtime state cannot be directly overwritten by clients."));
		}
	}

	if (!RepComp->ServerUpdateRuntimeState(ObjectId, InRuntimeState))
	{
		return MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundRuntimeState", "Object id not found in layout for runtime state update."));
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted runtime state update parcel=%s object=%s bytes=%d by %s."),
		*DescribeGuid(ParcelId.Value),
		*DescribeGuid(ObjectId.Value),
		InRuntimeState.Num(),
		*DescribeInstigator(Instigator));

	return MakeSuccessResult();
}

FBuildResult UHB_BuildAuthorityService::TryApplyObjectVariantBits(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	int32 NewVariantBits,
	APlayerController* Instigator,
	bool bGameplayDriven)
{
	if (!HasAuthority())
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoAuthorityVariantBits", "Authority service called without server authority."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor)
	{
		return MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcelVariantBits", "Parcel not found for variant update."));
	}

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (Instigator != nullptr)
	{
		if (IsExternalBuildEditLocked())
		{
			return MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
		}

		if (!ParcelActor->IsParcelEditable())
		{
			return MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("ParcelNotEditableVariantBits", "Parcel is currently not editable."));
		}

		if (ParcelDef.IsCurrentlyLocked())
		{
			return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("ParcelLockedVariantBits", "Parcel is currently locked."));
		}

		if (!CheckOwnership(ParcelDef, Instigator))
		{
			return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("OwnershipDeniedVariantBits", "Player does not own this parcel."));
		}

		if (!bGameplayDriven && !UHB_DeveloperSettings::GetActiveConfig(this).BuildEditing.bEnableVariantCycling)
		{
			return MakeFailureResult(EBuildValidationResult::RuleRejected,
				LOCTEXT("VariantCyclingDisabledObject", "Variant cycling is disabled in global settings."));
		}
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	if (!RepComp)
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponentVariantBits", "Parcel has no BuildReplicationComponent."));
	}

	FPlacedObjectRecord Record;
	if (!RepComp->FindRecord(ObjectId, Record))
	{
		return MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundVariantBits", "Object id not found in layout for variant update."));
	}

	const UBuildingAssetDefinition* AssetDef = ResolveAssetDefinition(Record.AssetId);
	if (AssetDef)
	{
		FBuildResult VariantError;
		if (!ValidateVariantBits(
				AssetDef,
				NewVariantBits,
				/*bSystemDriven*/ Instigator == nullptr,
				bGameplayDriven,
				/*bIsPlacement*/ false,
				ObjectId,
				VariantError))
		{
			return VariantError;
		}
	}
	else if (Instigator != nullptr)
	{
		return MakeFailureResult(EBuildValidationResult::AssetMissing,
			LOCTEXT("AssetMissingVariantBits", "Asset definition could not be resolved for variant update."));
	}

	if (!RepComp->ServerUpdateVariant(ObjectId, NewVariantBits))
	{
		return MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundVariantBits", "Object id not found in layout for variant update."));
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted object variant update parcel=%s object=%s variant=%d by %s."),
		*DescribeGuid(ParcelId.Value),
		*DescribeGuid(ObjectId.Value),
		NewVariantBits,
		*DescribeInstigator(Instigator));

	return MakeSuccessResult();
}

FBuildResult UHB_BuildAuthorityService::TryRemovePlacedObject(
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	APlayerController* Instigator,
	bool bRefundToBackpack,
	FPlacedObjectRecord* OutRemovedRecord,
	int32* OutServerRevision,
	bool bSystemDriven)
{
	if (OutServerRevision)
	{
		*OutServerRevision = 0;
	}

	if (!HasAuthority())
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoAuthorityObjectRemoval", "Authority service called without server authority."));
	}

	AParcelRuntimeActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor)
	{
		return MakeFailureResult(EBuildValidationResult::UnknownParcel,
			LOCTEXT("UnknownParcelObjectRemoval", "Parcel not found for object removal."));
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);

	if (!bSystemDriven && Instigator != nullptr && IsExternalBuildEditLocked())
	{
		return MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
	}

	if (!bSystemDriven && !ParcelActor->IsParcelEditable())
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("ParcelNotEditableObjectRemoval", "Parcel is currently not editable."));
	}

	if (!bSystemDriven && Instigator != nullptr && !ActiveConfig.BuildEditing.bEnableDemolish)
	{
		return MakeFailureResult(EBuildValidationResult::RuleRejected,
			LOCTEXT("DemolishDisabledObjectRemoval", "Demolishing placed buildings is disabled in global settings."));
	}

	const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
	if (!bSystemDriven && ParcelDef.IsCurrentlyLocked())
	{
		return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("ParcelLockedObjectRemoval", "Parcel is currently locked."));
	}

	if (!bSystemDriven && !CheckOwnership(ParcelDef, Instigator))
	{
		return MakeFailureResult(EBuildValidationResult::OwnershipDenied,
			LOCTEXT("OwnershipDeniedObjectRemoval", "Player does not own this parcel."));
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	if (!RepComp)
	{
		return MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoReplicationComponentObjectRemoval", "Parcel has no BuildReplicationComponent."));
	}

	// 必须在 ServerRemoveItem **之前** 抓 attachments：ServerRemoveItem 会同步触发
	// ActorLayoutRenderer::HandleItemRemoved → DespawnActor → SnapProviderComponent::EndPlay →
	// SnapRegistry::UnregisterProvider，之后 attachments 信息就丢失了。同时并集扫描
	// RepComp 的 AttachedSocketHandle / FarmingSubsystem，防止多层级联或 SnapRegistry 失步遗漏子物体。
	TArray<FPlacedObjectId> RemovedAttachments;
	CollectCascadeAttachedObjectIds(GetWorld(), RepComp, ObjectId, RemovedAttachments);

	FPlacedObjectRecord RemovedRecord;
	if (!RepComp->ServerRemoveItem(ObjectId, &RemovedRecord))
	{
		if (OutServerRevision)
		{
			*OutServerRevision = RepComp->GetLayoutRevision();
		}
		return MakeFailureResult(EBuildValidationResult::NotFound,
			LOCTEXT("ObjectNotFoundObjectRemoval", "Object id not found in layout for object removal."));
	}

	if (OutRemovedRecord)
	{
		*OutRemovedRecord = RemovedRecord;
	}

	const bool bEffectiveRefund = bRefundToBackpack && ActiveConfig.BuildEditing.bEnableDemolishRefundOrDrop;
	const UHB_BuildAssetRegistry* AssetRegRemoval = UHB_BuildAssetRegistry::Get(Instigator ? static_cast<const UObject*>(Instigator) : static_cast<const UObject*>(this));
	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (bEffectiveRefund && InvAdapter.IsValid() && ShouldRefundInventoryForRecord(RemovedRecord))
	{
		const FGameplayTag RemovedTag = AssetRegRemoval ? AssetRegRemoval->FindItemTagByAssetId(RemovedRecord.AssetId) : FGameplayTag();
		InvAdapter->OnBuildingRemovalCommitted(Instigator, RemovedRecord.AssetId, RemovedTag);
	}

	// 级联拆除所有依附于该基座的子物体（如桌上的装饰物、墙上的挂饰等）(P0-09)
	int32 RefundableBudgetCount = ShouldRefundBudgetForRecord(RemovedRecord, bSystemDriven) ? 1 : 0;
	for (const FPlacedObjectId& ChildId : RemovedAttachments)
	{
		FPlacedObjectRecord RemovedChildRecord;
		if (RepComp->ServerRemoveItem(ChildId, &RemovedChildRecord))
		{
			if (ShouldRefundBudgetForRecord(RemovedChildRecord, bSystemDriven)) ++RefundableBudgetCount;

			UE_LOG(LogHomelandBuilder, Log,
				TEXT("Authority: cascade removed attached child object %s from parent %s."),
				*DescribeGuid(ChildId.Value),
				*DescribeGuid(ObjectId.Value));

			if (bEffectiveRefund && InvAdapter.IsValid() && ShouldRefundInventoryForRecord(RemovedChildRecord))
			{
				const FGameplayTag ChildTag = AssetRegRemoval ? AssetRegRemoval->FindItemTagByAssetId(RemovedChildRecord.AssetId) : FGameplayTag();
				InvAdapter->OnBuildingRemovalCommitted(Instigator, RemovedChildRecord.AssetId, ChildTag);
			}
		}
	}

	// 系统驱动放置或带有 SystemPlaced 标记的对象没有扣过预算，移除时绝不能退还 (P0-09)。
	const int32 BaseBudgetCost = (!bSystemDriven && ActiveConfig.BuildPlacement.bEnablePlacementBudget) ? GetEffectiveBasePlacementBudgetCost() : 0;
	const int32 BudgetCost = FMath::Max(0, FMath::RoundToInt(static_cast<float>(BaseBudgetCost) * FMath::Max(0.0f, ActiveConfig.BuildPlacement.GlobalPlacementBudgetCostScale)));
	const int32 TotalRefundBudget = BudgetCost * RefundableBudgetCount;
	if (TotalRefundBudget > 0)
	{
		FParcelRuntimeState UpdatedRuntimeState = ParcelActor->GetRuntimeState();
		if (UpdatedRuntimeState.BudgetTotal > 0)
		{
			UpdatedRuntimeState.BudgetRemaining = FMath::Min(UpdatedRuntimeState.BudgetTotal, UpdatedRuntimeState.BudgetRemaining + TotalRefundBudget);
			ParcelActor->SetRuntimeState(UpdatedRuntimeState);
		}
	}

	// 服务端权威 SnapRegistry 释放附着并注销 Provider (P0-1)
	if (UWorld* AuthorityWorld = GetWorld())
	{
		if (UHB_SnapRegistry* SnapRegistry = AuthorityWorld->GetSubsystem<UHB_SnapRegistry>())
		{
			SnapRegistry->ReleaseAttachment(ObjectId);
			SnapRegistry->UnregisterProvider(ObjectId.Value);
			for (const FPlacedObjectId& ChildId : RemovedAttachments)
			{
				SnapRegistry->ReleaseAttachment(ChildId);
				SnapRegistry->UnregisterProvider(ChildId.Value);
			}
		}
	}

	const int32 ServerRevision = RepComp->GetLayoutRevision();
	if (OutServerRevision)
	{
		*OutServerRevision = ServerRevision;
	}

	OnRemovalCommitted.Broadcast(Instigator, ParcelActor, RemovedRecord, ServerRevision, RemovedAttachments);

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Authority: accepted object removal parcel=%s object=%s refund=%d by %s (NewRevision=%d)."),
		*DescribeGuid(ParcelId.Value),
		*DescribeGuid(ObjectId.Value),
		bRefundToBackpack ? 1 : 0,
		*DescribeInstigator(Instigator),
		ServerRevision);

	return MakeSuccessResult();
}

FName UHB_BuildAuthorityService::ResolveCommandCacheOwnerKey(APlayerController* Instigator) const
{
	if (!Instigator) return FName(TEXT("__System__"));
	const FName OwnerId = ResolvePlayerOwnerId(Instigator);
	if (!OwnerId.IsNone()) return OwnerId;
	return FName(*FString::Printf(TEXT("PC_%u"), Instigator->GetUniqueID()));
}

bool UHB_BuildAuthorityService::TryGetPartitionedCommandResult(
	APlayerController* Instigator,
	EHB_BuildCommandType CommandType,
	const FHB_BuildCommandId& CommandId,
	FHB_BuildCommandResult& OutResult) const
{
	if (!CommandId.IsValid()) return false;
	const FName OwnerKey = ResolveCommandCacheOwnerKey(Instigator);
	const FPlayerCommandCacheBucket* Bucket = PartitionedCommandCache.Find(OwnerKey);
	if (!Bucket) return false;

	FCommandCacheKey Key;
	Key.PlayerOwnerKey = OwnerKey;
	Key.CommandType = CommandType;
	Key.CommandId = CommandId;

	if (const FHB_BuildCommandResult* Found = Bucket->Results.Find(Key))
	{
		OutResult = *Found;
		OutResult.bFromCache = true;
		return true;
	}
	return false;
}

void UHB_BuildAuthorityService::StorePartitionedCommandResult(
	APlayerController* Instigator,
	EHB_BuildCommandType CommandType,
	const FHB_BuildCommandResult& Result)
{
	if (!Result.CommandId.IsValid() || !Result.BuildResult.bSuccess) return;

	const FName OwnerKey = ResolveCommandCacheOwnerKey(Instigator);
	if (!PartitionedCommandCache.Contains(OwnerKey))
	{
		PartitionedCommandPlayerOrder.Add(OwnerKey);
		while (PartitionedCommandPlayerOrder.Num() > MaxTrackedPlayersInCache)
		{
			const FName EvictedOwner = PartitionedCommandPlayerOrder[0];
			PartitionedCommandPlayerOrder.RemoveAt(0);
			PartitionedCommandCache.Remove(EvictedOwner);
		}
	}

	FPlayerCommandCacheBucket& Bucket = PartitionedCommandCache.FindOrAdd(OwnerKey);
	FCommandCacheKey Key;
	Key.PlayerOwnerKey = OwnerKey;
	Key.CommandType = CommandType;
	Key.CommandId = Result.CommandId;

	if (!Bucket.Results.Contains(Key))
	{
		Bucket.Order.Add(Key);
		while (Bucket.Order.Num() > MaxCommandResultCachePerPlayer)
		{
			const FCommandCacheKey EvictedKey = Bucket.Order[0];
			Bucket.Order.RemoveAt(0);
			Bucket.Results.Remove(EvictedKey);
		}
	}
	Bucket.Results.Add(Key, Result);

	// Keep legacy global lookup table synchronized for direct TryGetCachedCommandResult callers (successes only).
	StoreCommandResult(Result);
}

bool UHB_BuildAuthorityService::TryGetCachedCommandResult(const FHB_BuildCommandId& CommandId, FHB_BuildCommandResult& OutResult) const
{
	if (!CommandId.IsValid()) return false;
	if (const FHB_BuildCommandResult* Found = CommandResultCache.Find(CommandId))
	{
		OutResult = *Found;
		OutResult.bFromCache = true;
		return true;
	}
	return false;
}

void UHB_BuildAuthorityService::StoreCommandResult(const FHB_BuildCommandResult& Result)
{
	if (!Result.CommandId.IsValid() || !Result.BuildResult.bSuccess) return;

	if (!CommandResultCache.Contains(Result.CommandId))
	{
		CommandResultOrder.Add(Result.CommandId);
		while (CommandResultOrder.Num() > MaxCommandResultCacheSize)
		{
			const FHB_BuildCommandId Evicted = CommandResultOrder[0];
			CommandResultOrder.RemoveAt(0);
			CommandResultCache.Remove(Evicted);
		}
	}
	CommandResultCache.Add(Result.CommandId, Result);
}

void UHB_BuildAuthorityService::ClearCommandResultCache()
{
	PartitionedCommandCache.Empty();
	PartitionedCommandPlayerOrder.Empty();
	CommandResultCache.Empty();
	CommandResultOrder.Empty();
	CommandAuditTrail.Empty();
}

void UHB_BuildAuthorityService::RecordAudit(
	const FHB_BuildCommandId& CommandId,
	EHB_BuildCommandType CommandType,
	APlayerController* Instigator,
	const FParcelId& ParcelId,
	const FPlacedObjectId& ObjectId,
	int32 ServerRevision,
	bool bSuccess)
{
	FHB_CommandAuditRecord Record;
	Record.CommandId = CommandId;
	Record.CommandType = CommandType;
	Record.InstigatorName = DescribeInstigator(Instigator);
	Record.ParcelId = ParcelId;
	Record.ObjectId = ObjectId;
	Record.ServerRevision = ServerRevision;
	Record.bSuccess = bSuccess;
	Record.Timestamp = FDateTime::UtcNow();

	CommandAuditTrail.Add(Record);
	if (CommandAuditTrail.Num() > MaxCommandAuditTrailSize)
	{
		CommandAuditTrail.RemoveAt(0);
	}
}

FHB_BuildCommandResult UHB_BuildAuthorityService::ExecuteBuildCommand(
	const FHB_BuildCommandContext& Context,
	APlayerController* Instigator)
{
	FHB_BuildCommandResult OutCmdResult;
	OutCmdResult.CommandId = Context.CommandId;
	OutCmdResult.PreviewId = Context.PreviewId;
	OutCmdResult.FinalObjectId = Context.ObjectId;
	OutCmdResult.FinalTransform = Context.RequestedTransform;

	if (!HasAuthority())
	{
		OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::Invalid,
			LOCTEXT("NoAuthority", "Authority service called without server authority."));
		return OutCmdResult;
	}

	const bool bIsSystemCommand = (Context.CommandType == EHB_BuildCommandType::System);
	APlayerController* EffectiveInstigator = bIsSystemCommand ? nullptr : Instigator;

	// Enforce ownership & lock checks BEFORE consulting the partitioned command cache (P1-05).
	if (EffectiveInstigator != nullptr)
	{
		if (IsExternalBuildEditLocked())
		{
			OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::Invalid, GetExternalBuildEditLockReasonText());
			return OutCmdResult;
		}

		AParcelRuntimeActor* ParcelActor = FindParcelActor(Context.ParcelId);
		if (!ParcelActor)
		{
			OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::UnknownParcel,
				LOCTEXT("UnknownParcel", "Parcel could not be resolved on server."));
			return OutCmdResult;
		}

		const FParcelDefinition ParcelDef = ParcelActor->GetParcelDefinition();
		if (ParcelDef.IsCurrentlyLocked())
		{
			OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("ParcelLocked", "Parcel is currently locked."));
			return OutCmdResult;
		}

		if (!CheckOwnership(ParcelDef, EffectiveInstigator))
		{
			OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::OwnershipDenied,
				LOCTEXT("OwnershipDenied", "Player does not own this parcel."));
			return OutCmdResult;
		}

		if (!ParcelActor->IsParcelEditable())
		{
			OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::Invalid,
				LOCTEXT("ParcelNotEditable", "Parcel is currently not editable."));
			return OutCmdResult;
		}
	}

	if (Context.CommandId.IsValid()
		&& TryGetPartitionedCommandResult(EffectiveInstigator, Context.CommandType, Context.CommandId, OutCmdResult))
	{
		return OutCmdResult;
	}

	int32 ServerRevision = 0;
	switch (Context.CommandType)
	{
	case EHB_BuildCommandType::Place:
	case EHB_BuildCommandType::System:
	{
		FBuildAuthorityPlacementRequest Req;
		Req.CommandId = Context.CommandId;
		Req.PreviewId = Context.PreviewId;
		Req.ParcelId = Context.ParcelId;
		Req.ObjectId = Context.ObjectId;
		Req.AssetId = Context.AssetId;
		Req.RequestedTransform = Context.RequestedTransform;
		Req.VariantBits = Context.VariantBits;
		Req.ClientRevision = Context.ClientRevision;

		OutCmdResult.BuildResult = bIsSystemCommand
			? TryApplySystemPlacement(Req, ServerRevision)
			: TryApplyPlacement(Req, EffectiveInstigator, ServerRevision);
		OutCmdResult.ServerRevision = ServerRevision;
		break;
	}
	case EHB_BuildCommandType::Remove:
	{
		FBuildAuthorityRemovalRequest Req;
		Req.CommandId = Context.CommandId;
		Req.ParcelId = Context.ParcelId;
		Req.ObjectId = Context.ObjectId;
		Req.AssetId = Context.AssetId;
		Req.PreviousTransform = Context.RequestedTransform;
		Req.PreviousVariantBits = Context.VariantBits;
		Req.ClientRevision = Context.ClientRevision;

		OutCmdResult.BuildResult = TryApplyRemoval(Req, EffectiveInstigator, ServerRevision);
		OutCmdResult.ServerRevision = ServerRevision;
		break;
	}
	case EHB_BuildCommandType::VariantChange:
	{
		FBuildAuthorityVariantRequest Req;
		Req.CommandId = Context.CommandId;
		Req.ParcelId = Context.ParcelId;
		Req.ObjectId = Context.ObjectId;
		Req.AssetId = Context.AssetId;
		Req.ObjectTransform = Context.RequestedTransform;
		Req.NewVariantBits = Context.VariantBits;
		Req.ClientRevision = Context.ClientRevision;

		OutCmdResult.BuildResult = TryApplyVariantChange(Req, EffectiveInstigator, ServerRevision);
		OutCmdResult.ServerRevision = ServerRevision;
		break;
	}
	case EHB_BuildCommandType::RuntimeStateUpdate:
	{
		OutCmdResult.BuildResult = TryApplyRuntimeStateUpdate(Context.ParcelId, Context.ObjectId, Context.CustomPayload, EffectiveInstigator);
		AParcelRuntimeActor* ParcelActor = FindParcelActor(Context.ParcelId);
		UHB_BuildReplicationComponent* Rep = ParcelActor ? ParcelActor->GetBuildReplicationComponent() : nullptr;
		OutCmdResult.ServerRevision = Rep ? Rep->GetLayoutRevision() : 0;
		if (OutCmdResult.BuildResult.bSuccess && Context.CommandId.IsValid())
		{
			StorePartitionedCommandResult(EffectiveInstigator, Context.CommandType, OutCmdResult);
		}
		break;
	}
	case EHB_BuildCommandType::Move:
	{
		FBuildAuthorityMoveRequest Req;
		Req.CommandId = Context.CommandId;
		Req.ParcelId = Context.ParcelId;
		Req.ObjectId = Context.ObjectId;
		Req.NewTransform = Context.RequestedTransform;
		Req.ClientRevision = Context.ClientRevision;

		OutCmdResult.BuildResult = TryApplyMove(Req, EffectiveInstigator, ServerRevision);
		OutCmdResult.ServerRevision = ServerRevision;
		break;
	}
	default:
		OutCmdResult.BuildResult = MakeFailureResult(EBuildValidationResult::Invalid, LOCTEXT("UnsupportedCommandType", "Unsupported command type."));
		break;
	}

	// Preserve authoritative snapped FinalTransform / ResourceDelta stored by the inner TryApply* without overwriting it (P1-05).
	if (OutCmdResult.BuildResult.bSuccess && Context.CommandId.IsValid()
		&& Context.CommandType != EHB_BuildCommandType::RuntimeStateUpdate)
	{
		FHB_BuildCommandResult AuthoritativeStored;
		if (TryGetPartitionedCommandResult(EffectiveInstigator, Context.CommandType, Context.CommandId, AuthoritativeStored))
		{
			OutCmdResult = AuthoritativeStored;
			OutCmdResult.bFromCache = false;
		}
	}

	return OutCmdResult;
}

#undef LOCTEXT_NAMESPACE
