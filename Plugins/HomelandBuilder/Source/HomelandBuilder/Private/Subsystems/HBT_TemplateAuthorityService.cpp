// Copyright @Xilan

#include "Subsystems/HBT_TemplateAuthorityService.h"

#include "Ports/IHB_InventoryAdapter.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Types/HBT_Tags.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Engine/AssetManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HomelandBuilderLog.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Subsystems/HBT_TemplateParcelRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"

#define LOCTEXT_NAMESPACE "HBT_TemplateAuthorityService"

namespace
{
	FHBT_TemplateResult MakeFailure(const FGameplayTag& Tag, const FText& Message, EHBT_OrderActionType ActionType = EHBT_OrderActionType::Unknown)
	{
		FHBT_TemplateResult Result;
		Result.bSuccess = false;
		Result.ActionType = ActionType;
		Result.ResultTag = Tag;
		Result.Message = Message;
		return Result;
	}

	bool CheckExternalBuildEditLock(const UObject* WorldContext, EHBT_OrderActionType ActionType, FHBT_TemplateResult& OutFailure)
	{
		if (const UHB_BuildAuthorityService* BuildAuthority = UHB_BuildAuthorityService::Get(WorldContext))
		{
			if (BuildAuthority->IsExternalBuildEditLocked())
			{
				OutFailure = MakeFailure(HBT_Tags::Result::TemplateRejected, BuildAuthority->GetExternalBuildEditLockReasonText(), ActionType);
				return true;
			}
		}
		return false;
	}

	FHBT_TemplateResult MakeSuccess(EHBT_OrderActionType ActionType = EHBT_OrderActionType::Unknown)
	{
		FHBT_TemplateResult Result;
		Result.bSuccess = true;
		Result.ActionType = ActionType;
		Result.ResultTag = HBT_Tags::Result::Success;
		return Result;
	}

	void AddTemplatePlayerOwnerIdCandidate(TArray<FName>& OutCandidates, FName Candidate)
	{
		if (!Candidate.IsNone())
		{
			OutCandidates.AddUnique(Candidate);
		}
	}

	void BuildTemplatePlayerOwnerIdCandidates(const UWorld* World, APlayerController* PC, TArray<FName>& OutCandidates)
	{
		OutCandidates.Reset();
		if (!PC) return;

		const bool bAllowLocalFallback = (!World || World->GetNetMode() == NM_Standalone || GIsAutomationTesting);

		if (const APlayerState* PS = PC->PlayerState)
		{
			const FUniqueNetIdRepl UniqueId = PS->GetUniqueId();
			if (UniqueId.IsValid())
			{
				AddTemplatePlayerOwnerIdCandidate(OutCandidates, FName(*UniqueId.ToString()));
			}

			if (bAllowLocalFallback)
			{
				const FString PlayerName = PS->GetPlayerName();
				if (!PlayerName.IsEmpty())
				{
					AddTemplatePlayerOwnerIdCandidate(OutCandidates, FName(*PlayerName));
				}

				AddTemplatePlayerOwnerIdCandidate(
					OutCandidates,
					FName(*FString::Printf(TEXT("PlayerId_%d"), PS->GetPlayerId())));
				AddTemplatePlayerOwnerIdCandidate(OutCandidates, PS->GetFName());
			}
		}

		if (bAllowLocalFallback)
		{
			AddTemplatePlayerOwnerIdCandidate(
				OutCandidates,
				FName(*FString::Printf(TEXT("ObjectId_%d"), PC->GetUniqueID())));
		}
	}

	FName ResolveTemplatePlayerOwnerId(const UWorld* World, APlayerController* PC)
	{
		TArray<FName> Candidates;
		BuildTemplatePlayerOwnerIdCandidates(World, PC, Candidates);
		return Candidates.Num() > 0 ? Candidates[0] : NAME_None;
	}

	TArray<FHB_InventoryResourceRequirement> ConvertToInventoryRequirements(const TArray<FHBT_ResourceRequirement>& InResources)
	{
		TArray<FHB_InventoryResourceRequirement> OutRequirements;
		OutRequirements.Reserve(InResources.Num());
		for (const FHBT_ResourceRequirement& Req : InResources)
		{
			if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
			FHB_InventoryResourceRequirement InvReq;
			InvReq.ItemTag = Req.ItemTag;
			InvReq.Count = Req.Count;
			OutRequirements.Add(InvReq);
		}
		return OutRequirements;
	}
}

void UHBT_TemplateAuthorityService::Deinitialize()
{
	OrderResultsCache.Reset();
	OrderResultsQueue.Reset();
	RefundResultsCache.Reset();
	RefundResultsQueue.Reset();
	Super::Deinitialize();
}

int32 UHBT_TemplateAuthorityService::ComputeEffectiveMoneyCost(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject)
{
	if (!Definition) return 0;
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(WorldContextObject);
	const float CostScale = FMath::Max(0.0f, ActiveConfig.TemplateConstruction.GlobalTemplateCostScale);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateResourceCost || CostScale <= 0.0f) return 0;
	return FMath::Max(0, FMath::RoundToInt(static_cast<float>(FMath::Max(0, Definition->PriceMoney)) * CostScale));
}

void UHBT_TemplateAuthorityService::ComputeEffectiveResources(
	const UHBT_TemplateAssetDefinition* Definition,
	TArray<FHBT_ResourceRequirement>& OutResources,
	const UObject* WorldContextObject)
{
	OutResources.Reset();
	if (!Definition) return;

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(WorldContextObject);
	const float CostScale = FMath::Max(0.0f, ActiveConfig.TemplateConstruction.GlobalTemplateCostScale);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateResourceCost || CostScale <= 0.0f) return;

	// 按 ItemTag 聚合重复需求项，避免双条目拆分导致预检误放行或舍入误差
	TMap<FGameplayTag, int32> IndexByTag;
	OutResources.Reserve(Definition->Resources.Num());
	for (const FHBT_ResourceRequirement& Req : Definition->Resources)
	{
		if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
		if (const int32* ExistingIdx = IndexByTag.Find(Req.ItemTag))
		{
			OutResources[*ExistingIdx].Count += Req.Count;
		}
		else
		{
			FHBT_ResourceRequirement Agg;
			Agg.ItemTag = Req.ItemTag;
			Agg.Count = Req.Count;
			IndexByTag.Add(Req.ItemTag, OutResources.Add(Agg));
		}
	}

	for (FHBT_ResourceRequirement& Agg : OutResources)
	{
		Agg.Count = FMath::Max(1, FMath::RoundToInt(static_cast<float>(Agg.Count) * CostScale));
	}
}

int32 UHBT_TemplateAuthorityService::ComputeEffectiveBuildDays(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject)
{
	if (!Definition) return 0;
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(WorldContextObject);
	const float BuildDaysScale = FMath::Max(0.0f, ActiveConfig.TemplateConstruction.GlobalTemplateBuildDaysScale);
	return FMath::Max(0, FMath::RoundToInt(static_cast<float>(FMath::Max(0, Definition->DaysToBuild)) * BuildDaysScale));
}

float UHBT_TemplateAuthorityService::ComputeEffectiveRefundRatio(const UHBT_TemplateAssetDefinition* Definition, const UObject* WorldContextObject)
{
	if (!Definition) return 0.0f;
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(WorldContextObject);
	return FMath::Clamp(
		Definition->RefundRatio * FMath::Max(0.0f, ActiveConfig.TemplateConstruction.GlobalTemplateRefundRatioScale),
		0.0f,
		1.0f);
}

UHBT_TemplateAuthorityService* UHBT_TemplateAuthorityService::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	if (UWorld* World = WorldContext->GetWorld())
	{
		return World->GetSubsystem<UHBT_TemplateAuthorityService>();
	}
	return nullptr;
}

bool UHBT_TemplateAuthorityService::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game
		|| WorldType == EWorldType::PIE
		|| WorldType == EWorldType::GamePreview;
}

bool UHBT_TemplateAuthorityService::HasAuthority() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const ENetMode NetMode = World->GetNetMode();
	return NetMode == NM_Standalone || NetMode == NM_DedicatedServer || NetMode == NM_ListenServer;
}

AHBT_TemplateParcelActor* UHBT_TemplateAuthorityService::FindParcelActor(const FParcelId& ParcelId) const
{
	if (UHBT_TemplateParcelRegistry* Registry = UHBT_TemplateParcelRegistry::Get(this))
	{
		return Registry->FindParcel(ParcelId);
	}
	return nullptr;
}

UHBT_OrderReplicationComponent* UHBT_TemplateAuthorityService::FindOrderComponent(AHBT_TemplateParcelActor* ParcelActor) const
{
	if (!ParcelActor)
	{
		return nullptr;
	}
	return ParcelActor->FindComponentByClass<UHBT_OrderReplicationComponent>();
}

bool UHBT_TemplateAuthorityService::CheckOwnership(const FParcelDefinition& ParcelDefinition, APlayerController* Instigator) const
{
	if (ParcelDefinition.bLocked)
	{
		const bool bExpired = ParcelDefinition.LockExpiresAt.GetTicks() > 0
			&& FDateTime::UtcNow() >= ParcelDefinition.LockExpiresAt;
		if (!bExpired) return false;
	}

	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	const bool bRequireOwnership = (Settings ? Settings->bRequireOwnershipMatch : true)
		&& UHB_DeveloperSettings::GetActiveConfig(this).NetworkAndSecurity.bRequireParcelOwnership;
	if (!bRequireOwnership) return true;
	if (ParcelDefinition.OwnerId == NAME_None) return true;
	if (!Instigator) return false;

	TArray<FName> OwnerIdCandidates;
	BuildTemplatePlayerOwnerIdCandidates(GetWorld(), Instigator, OwnerIdCandidates);
	for (const FName OwnerIdCandidate : OwnerIdCandidates)
	{
		if (OwnerIdCandidate == ParcelDefinition.OwnerId) return true;
	}
	return false;
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::ConsumeResources(
	APlayerController* Instigator,
	const UHBT_TemplateAssetDefinition* Definition,
	bool bDryRun) const
{
	int32 UnusedPaidMoney = 0;
	TArray<FHBT_ResourceRequirement> UnusedPaidResources;
	return ConsumeResourcesWithSnapshot(Instigator, Definition, bDryRun, UnusedPaidMoney, UnusedPaidResources);
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::ConsumeResourcesWithSnapshot(
	APlayerController* Instigator,
	const UHBT_TemplateAssetDefinition* Definition,
	bool bDryRun,
	int32& OutPaidMoney,
	TArray<FHBT_ResourceRequirement>& OutPaidResources) const
{
	OutPaidMoney = 0;
	OutPaidResources.Reset();

	if (!Instigator || !Definition)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoInventoryOrDef", "Instigator or template definition not resolved on server."),
			EHBT_OrderActionType::Place);
	}

	const int32 ScaledPriceMoney = ComputeEffectiveMoneyCost(Definition, this);
	TArray<FHBT_ResourceRequirement> AggregatedResources;
	ComputeEffectiveResources(Definition, AggregatedResources, this);

	if (ScaledPriceMoney <= 0 && AggregatedResources.Num() == 0)
	{
		return MakeSuccess(EHBT_OrderActionType::Place);
	}

	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (!InvAdapter.IsValid())
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoAdapter", "Inventory adapter not available."),
			EHBT_OrderActionType::Place);
	}

	const TArray<FHB_InventoryResourceRequirement> Requirements = ConvertToInventoryRequirements(AggregatedResources);
	if (!InvAdapter->HasTemplateResources(Instigator, Requirements, ScaledPriceMoney))
	{
		return MakeFailure(HBT_Tags::Result::InsufficientItems,
			LOCTEXT("InsufficientResources", "Not enough money or items to place this template order."),
			EHBT_OrderActionType::Place);
	}

	if (bDryRun)
	{
		OutPaidMoney = ScaledPriceMoney;
		OutPaidResources = MoveTemp(AggregatedResources);
		return MakeSuccess(EHBT_OrderActionType::Place);
	}

	if (!InvAdapter->ConsumeTemplateResources(Instigator, Requirements, ScaledPriceMoney))
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("ConsumeFailed", "Failed to consume resources for template order."),
			EHBT_OrderActionType::Place);
	}

	OutPaidMoney = ScaledPriceMoney;
	OutPaidResources = MoveTemp(AggregatedResources);
	return MakeSuccess(EHBT_OrderActionType::Place);
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::RefundResources(
	APlayerController* Instigator,
	const UHBT_TemplateAssetDefinition* Definition) const
{
	if (!Instigator || !Definition)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoInventoryOrDefRefund", "Instigator or template definition not resolved for refund."),
			EHBT_OrderActionType::Cancel);
	}

	const int32 ScaledPriceMoney = ComputeEffectiveMoneyCost(Definition, this);
	TArray<FHBT_ResourceRequirement> AggregatedResources;
	ComputeEffectiveResources(Definition, AggregatedResources, this);
	const float EffectiveRefundRatio = ComputeEffectiveRefundRatio(Definition, this);
	return RefundResourcesFromSnapshot(Instigator, ScaledPriceMoney, AggregatedResources, EffectiveRefundRatio, EHBT_OrderActionType::Cancel);
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::RefundResourcesFromSnapshot(
	APlayerController* Instigator,
	int32 PaidMoney,
	const TArray<FHBT_ResourceRequirement>& PaidResources,
	float EffectiveRefundRatio,
	EHBT_OrderActionType ActionType) const
{
	if (!Instigator)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoInventoryOrDefRefund", "Instigator or template definition not resolved for refund."),
			ActionType);
	}

	const float ClampedRatio = FMath::Clamp(EffectiveRefundRatio, 0.0f, 1.0f);
	const int32 SafePaidMoney = FMath::Max(0, PaidMoney);
	const TArray<FHB_InventoryResourceRequirement> Requirements = ConvertToInventoryRequirements(PaidResources);
	if (ClampedRatio <= 0.0f || (SafePaidMoney <= 0 && Requirements.Num() == 0))
	{
		return MakeSuccess(ActionType);
	}

	TSharedPtr<IHB_InventoryAdapter> InvAdapter = FHB_BridgeRegistry::GetInventoryAdapter(this);
	if (!InvAdapter.IsValid())
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoAdapterRefund", "Inventory adapter not available for refund."),
			ActionType);
	}

	const bool bRefundOk = InvAdapter->RefundTemplateResources(Instigator, Requirements, SafePaidMoney, ClampedRatio);
	if (!bRefundOk)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("RefundFailed", "Failed to refund template resources (inventory may be full)."),
			ActionType);
	}
	return MakeSuccess(ActionType);
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::TryPlaceOrder(
	const FParcelId& ParcelId,
	const FPrimaryAssetId& TemplateAssetId,
	APlayerController* Instigator)
{
	return TryPlaceOrderWithId(ParcelId, TemplateAssetId, FGuid::NewGuid(), FGuid::NewGuid(), Instigator);
}

static double ComputeDistanceToParcel(const FVector& Point, const AHBT_TemplateParcelActor* ParcelActor)
{
	if (!ParcelActor) return TNumericLimits<double>::Max();
	const FBox Bounds = ParcelActor->GetParcelWorldBounds();
	if (Bounds.IsValid)
	{
		return FMath::Sqrt(Bounds.ComputeSquaredDistanceToPoint(Point));
	}
	return FVector::Dist(Point, ParcelActor->GetActorLocation());
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::TryPlaceOrderWithId(
	const FParcelId& ParcelId,
	const FPrimaryAssetId& TemplateAssetId,
	const FGuid& OrderId,
	const FGuid& PlayerPersistentId,
	APlayerController* Instigator)
{
	constexpr EHBT_OrderActionType Action = EHBT_OrderActionType::Place;

	if (!HasAuthority())
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoAuthority", "Authority service called without server authority."), Action);
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("TemplateSystemDisabled", "Template construction system is disabled."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	if (Instigator != nullptr)
	{
		FHBT_TemplateResult LockFailure;
		if (CheckExternalBuildEditLock(this, Action, LockFailure))
		{
			OnOrderRejected.Broadcast(Instigator, ParcelId, LockFailure);
			return LockFailure;
		}
	}

	AHBT_TemplateParcelActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::InvalidParcel,
			LOCTEXT("InvalidParcel", "Parcel could not be resolved on server."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	const FParcelDefinition Definition = ParcelActor->GetParcelDefinition();
	if (!CheckOwnership(Definition, Instigator))
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	const FName PlayerOwnerKey = ResolveTemplatePlayerOwnerId(GetWorld(), Instigator);

	// 1. 幂等性缓存检查（按 (PlayerOwnerKey, ParcelId, OrderId) 分区，且在校验地块与所有权之后）
	if (OrderId.IsValid())
	{
		const FHBT_IdempotencyCacheKey LookupKey{ PlayerOwnerKey, ParcelId, OrderId };
		if (const FHBT_TemplateResult* Cached = OrderResultsCache.Find(LookupKey))
		{
			FHBT_TemplateResult ReturnResult = *Cached;
			ReturnResult.bFromCache = true;
			ReturnResult.ActionType = Action;
			return ReturnResult;
		}
	}

	// 2. Fail-Closed 距离校验：存在 Instigator 时必须具备有效 Pawn 且在交互半径内
	if (Instigator)
	{
		const APawn* Pawn = Instigator->GetPawn();
		if (!IsValid(Pawn))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("NoPawnToPlace", "Player has no active pawn to place template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
		const float MaxInteractionDistance = 1500.0f * FMath::Max(0.1f, ActiveConfig.TemplateConstruction.GlobalTemplateInteractionDistanceScale);
		const double Dist = ComputeDistanceToParcel(Pawn->GetActorLocation(), ParcelActor);
		if (Dist > static_cast<double>(MaxInteractionDistance))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("TooFarToPlace", "Player is too far from parcel to place template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
	}

	UHBT_OrderReplicationComponent* OrderComp = FindOrderComponent(ParcelActor);
	if (!OrderComp)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoOrderComp", "Parcel has no UHBT_OrderReplicationComponent attached."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	if (OrderComp->HasActiveOrder())
	{
		if (OrderId.IsValid() && OrderComp->GetOrder().OrderId == OrderId)
		{
			FHBT_TemplateResult IdempotentResult = MakeSuccess(Action);
			IdempotentResult.OrderId = OrderId;
			IdempotentResult.PaymentToken = OrderComp->GetOrder().PaymentToken;
			IdempotentResult.bFromCache = true;
			return IdempotentResult;
		}

		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::AlreadyOccupied,
			LOCTEXT("AlreadyOccupied", "Parcel already has an active template order."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(this);
	UHBT_TemplateAssetDefinition* TemplateDef = Registry ? Registry->FindByAssetId(TemplateAssetId) : nullptr;
	if (!TemplateDef)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("TemplateMissing", "Template asset definition could not be resolved."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	if (Definition.AllowedTemplateTypes.Num() > 0)
	{
		const FPrimaryAssetType ThisType = TemplateDef->GetPrimaryAssetId().PrimaryAssetType;
		if (!Definition.AllowedTemplateTypes.Contains(ThisType))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("TemplateTypeRejected", "Template type is not allowed on this parcel."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
	}
	if (!Definition.AllowedTemplateTags.IsEmpty()
		&& !TemplateDef->TemplateTags.HasAny(Definition.AllowedTemplateTags))
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("TemplateTagRejected", "Template tag is not allowed on this parcel."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	// 扣资源并记录实付快照
	int32 PaidMoney = 0;
	TArray<FHBT_ResourceRequirement> PaidResources;
	const FHBT_TemplateResult DryRun = ConsumeResourcesWithSnapshot(Instigator, TemplateDef, /*bDryRun*/ true, PaidMoney, PaidResources);
	if (!DryRun.bSuccess)
	{
		OnOrderRejected.Broadcast(Instigator, ParcelId, DryRun);
		return DryRun;
	}
	const FHBT_TemplateResult Consumed = ConsumeResourcesWithSnapshot(Instigator, TemplateDef, /*bDryRun*/ false, PaidMoney, PaidResources);
	if (!Consumed.bSuccess)
	{
		OnOrderRejected.Broadcast(Instigator, ParcelId, Consumed);
		return Consumed;
	}

	const FGuid FinalOrderId = OrderId.IsValid() ? OrderId : FGuid::NewGuid();
	const FGuid PaymentToken = FGuid::NewGuid();
	const int32 ScaledDaysTotal = ComputeEffectiveBuildDays(TemplateDef, this);

	int32 CurrentDayIndex = 0;
	if (UWorld* World = GetWorld())
	{
		if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			CurrentDayIndex = FarmSub->GetLastProcessedTimeVersion().DayIndex;
		}
	}

	FHBT_TemplateOrder NewOrder;
	NewOrder.OrderId = FinalOrderId;
	NewOrder.ParcelId = ParcelId;
	NewOrder.TemplateAssetId = TemplateAssetId;
	NewOrder.OwnerPlayerId = PlayerOwnerKey;
	NewOrder.PlayerPersistentId = PlayerPersistentId;
	NewOrder.PaymentToken = PaymentToken;
	NewOrder.SchemaVersion = 1;
	NewOrder.CreationDayIndex = CurrentDayIndex;
	NewOrder.DaysTotal = ScaledDaysTotal;
	NewOrder.DaysRemaining = NewOrder.DaysTotal;
	NewOrder.State = NewOrder.DaysTotal > 0 ? EHBT_OrderState::Building : EHBT_OrderState::Completed;
	NewOrder.PaidMoney = PaidMoney;
	NewOrder.PaidResources = PaidResources;
	NewOrder.bHasPaidSnapshot = true;

	if (!OrderComp->ServerSetOrder(NewOrder))
	{
		// 写入失败立即按 100% 实付快照回滚资源，杜绝白扣材料
		if (PaidMoney > 0 || PaidResources.Num() > 0)
		{
			const FHBT_TemplateResult RollbackRes = RefundResourcesFromSnapshot(Instigator, PaidMoney, PaidResources, 1.0f, Action);
			if (!RollbackRes.bSuccess)
			{
				UE_LOG(LogHomelandBuilder, Error,
					TEXT("HBT_TemplateAuthorityService: ServerSetOrder failed AND rollback refund failed for parcel %s order %s!"),
					*ParcelId.Value.ToString(), *FinalOrderId.ToString());
			}
		}

		FHBT_TemplateResult WriteFail = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("SetOrderFailed", "Failed to write template order to replication component."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, WriteFail);
		return WriteFail;
	}

	// 重读权威组件中的最终订单（DaysToBuild==0 时同步重入 TransitionTo(Completed) 可能已切为 RepairNeeded）
	const FHBT_TemplateOrder CommittedOrder = OrderComp->GetOrder();

	FHBT_TemplateResult Ok = MakeSuccess(Action);
	Ok.OrderId = FinalOrderId;
	Ok.PaymentToken = PaymentToken;

	const FHBT_IdempotencyCacheKey StoreKey{ PlayerOwnerKey, ParcelId, FinalOrderId };
	if (!OrderResultsCache.Contains(StoreKey))
	{
		while (OrderResultsQueue.Num() >= MaxIdempotencyCacheSize)
		{
			const FHBT_IdempotencyCacheKey OldestKey = OrderResultsQueue[0];
			OrderResultsQueue.RemoveAt(0);
			OrderResultsCache.Remove(OldestKey);
		}
		OrderResultsQueue.Add(StoreKey);
	}
	OrderResultsCache.Add(StoreKey, Ok);

	OnOrderCommitted.Broadcast(Instigator, ParcelActor, CommittedOrder, Ok);
	return Ok;
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::TryCancelOrder(const FParcelId& ParcelId, APlayerController* Instigator)
{
	return TryCancelOrderWithToken(ParcelId, FGuid::NewGuid(), Instigator);
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::TryCancelOrderWithToken(
	const FParcelId& ParcelId,
	const FGuid& RefundToken,
	APlayerController* Instigator)
{
	constexpr EHBT_OrderActionType Action = EHBT_OrderActionType::Cancel;

	if (!HasAuthority())
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("NoAuthority", "Authority service called without server authority."), Action);
	}

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem || !ActiveConfig.TemplateConstruction.bEnableTemplateOrderCancellation)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("CancelDisabled", "Template order cancellation is disabled."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	if (Instigator != nullptr)
	{
		FHBT_TemplateResult LockFailure;
		if (CheckExternalBuildEditLock(this, Action, LockFailure))
		{
			OnOrderRejected.Broadcast(Instigator, ParcelId, LockFailure);
			return LockFailure;
		}
	}

	AHBT_TemplateParcelActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::InvalidParcel,
			LOCTEXT("InvalidParcel", "Parcel could not be resolved on server."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	const FParcelDefinition Definition = ParcelActor->GetParcelDefinition();
	if (!CheckOwnership(Definition, Instigator))
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::OwnershipDenied,
			LOCTEXT("OwnershipDenied", "Player does not own this parcel."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	const FName PlayerOwnerKey = ResolveTemplatePlayerOwnerId(GetWorld(), Instigator);

	if (RefundToken.IsValid())
	{
		const FHBT_IdempotencyCacheKey LookupKey{ PlayerOwnerKey, ParcelId, RefundToken };
		if (const FHBT_TemplateResult* Cached = RefundResultsCache.Find(LookupKey))
		{
			FHBT_TemplateResult ReturnResult = *Cached;
			ReturnResult.bFromCache = true;
			ReturnResult.ActionType = Action;
			return ReturnResult;
		}
	}

	// Fail-Closed 距离校验：存在 Instigator 时必须具备有效 Pawn 且在交互半径内
	if (Instigator)
	{
		const APawn* Pawn = Instigator->GetPawn();
		if (!IsValid(Pawn))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("NoPawnToCancel", "Player has no active pawn to cancel template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
		const float MaxInteractionDistance = 1500.0f * FMath::Max(0.1f, ActiveConfig.TemplateConstruction.GlobalTemplateInteractionDistanceScale);
		const double Dist = ComputeDistanceToParcel(Pawn->GetActorLocation(), ParcelActor);
		if (Dist > static_cast<double>(MaxInteractionDistance))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("TooFarToCancel", "Player is too far from parcel to cancel template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
	}

	UHBT_OrderReplicationComponent* OrderComp = FindOrderComponent(ParcelActor);
	if (!OrderComp || !OrderComp->HasActiveOrder())
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::NoActiveOrder,
			LOCTEXT("NoActiveOrder", "Parcel has no active order to cancel."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	FHBT_TemplateOrder Snapshot = OrderComp->GetOrder();
	UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(this);
	const UHBT_TemplateAssetDefinition* TemplateDef = Registry ? Registry->FindByAssetId(Snapshot.TemplateAssetId) : nullptr;

	// 缺失模板资产且无实付快照时，拒绝取消而非静默销毁玩家订单
	if (!TemplateDef && !Snapshot.bHasPaidSnapshot)
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("TemplateMissingOnCancel", "Cannot cancel order: template asset definition missing and no paid snapshot recorded."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	if (!Snapshot.bRefundProcessed)
	{
		FHBT_TemplateResult RefundResult = MakeSuccess(Action);
		if (Snapshot.bHasPaidSnapshot)
		{
			const float EffectiveRefundRatio = TemplateDef ? ComputeEffectiveRefundRatio(TemplateDef, this) : 1.0f;
			RefundResult = RefundResourcesFromSnapshot(Instigator, Snapshot.PaidMoney, Snapshot.PaidResources, EffectiveRefundRatio, Action);
		}
		else if (TemplateDef)
		{
			RefundResult = RefundResources(Instigator, TemplateDef);
		}

		if (!RefundResult.bSuccess)
		{
			OnOrderRejected.Broadcast(Instigator, ParcelId, RefundResult);
			return RefundResult;
		}

		// 在清空订单前先持久化 bRefundProcessed，防止后续清空失败被重复领退款
		Snapshot.bRefundProcessed = true;
		Snapshot.RefundToken = RefundToken;
		OrderComp->ServerSetOrder(Snapshot);
	}

	const bool bCleared = OrderComp->ServerClearOrder();
	if (!bCleared && OrderComp->HasActiveOrder())
	{
		FHBT_TemplateResult ClearFail = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("ClearOrderFailed", "Failed to clear template order on server."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, ClearFail);
		return ClearFail;
	}

	FHBT_TemplateResult Ok = MakeSuccess(Action);
	Ok.OrderId = Snapshot.OrderId;
	Ok.RefundToken = RefundToken;
	if (RefundToken.IsValid())
	{
		const FHBT_IdempotencyCacheKey StoreKey{ PlayerOwnerKey, ParcelId, RefundToken };
		if (!RefundResultsCache.Contains(StoreKey))
		{
			while (RefundResultsQueue.Num() >= MaxIdempotencyCacheSize)
			{
				const FHBT_IdempotencyCacheKey OldestKey = RefundResultsQueue[0];
				RefundResultsQueue.RemoveAt(0);
				RefundResultsCache.Remove(OldestKey);
			}
			RefundResultsQueue.Add(StoreKey);
		}
		RefundResultsCache.Add(StoreKey, Ok);
	}

	OnOrderCommitted.Broadcast(Instigator, ParcelActor, FHBT_TemplateOrder(), Ok);
	return Ok;
}

FHBT_TemplateResult UHBT_TemplateAuthorityService::TryRepairOrder(const FParcelId& ParcelId, APlayerController* Instigator)
{
	constexpr EHBT_OrderActionType Action = EHBT_OrderActionType::Repair;

	if (!HasAuthority()) return MakeFailure(HBT_Tags::Result::TemplateRejected, LOCTEXT("NoAuthority", "No authority"), Action);

	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem || !ActiveConfig.TemplateConstruction.bEnableTemplateOrderRepair)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected, LOCTEXT("RepairDisabled", "Template order repair is disabled."), Action);
	}

	if (Instigator != nullptr)
	{
		FHBT_TemplateResult LockFailure;
		if (CheckExternalBuildEditLock(this, Action, LockFailure))
		{
			OnOrderRejected.Broadcast(Instigator, ParcelId, LockFailure);
			return LockFailure;
		}
	}

	AHBT_TemplateParcelActor* ParcelActor = FindParcelActor(ParcelId);
	if (!ParcelActor) return MakeFailure(HBT_Tags::Result::InvalidParcel, LOCTEXT("InvalidParcel", "Parcel not resolved."), Action);

	if (!CheckOwnership(ParcelActor->GetParcelDefinition(), Instigator))
	{
		FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::OwnershipDenied, LOCTEXT("NotOwner", "Player does not own this parcel."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
		return Failure;
	}

	// Fail-Closed 距离校验
	if (Instigator)
	{
		const APawn* Pawn = Instigator->GetPawn();
		if (!IsValid(Pawn))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("NoPawnToRepair", "Player has no active pawn to repair template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
		const float MaxInteractionDistance = 1500.0f * FMath::Max(0.1f, ActiveConfig.TemplateConstruction.GlobalTemplateInteractionDistanceScale);
		const double Dist = ComputeDistanceToParcel(Pawn->GetActorLocation(), ParcelActor);
		if (Dist > static_cast<double>(MaxInteractionDistance))
		{
			FHBT_TemplateResult Failure = MakeFailure(HBT_Tags::Result::TemplateRejected,
				LOCTEXT("TooFarToRepair", "Player is too far from parcel to repair template order."), Action);
			OnOrderRejected.Broadcast(Instigator, ParcelId, Failure);
			return Failure;
		}
	}

	UHBT_OrderReplicationComponent* OrderComp = FindOrderComponent(ParcelActor);
	if (!OrderComp || !OrderComp->HasActiveOrder()) return MakeFailure(HBT_Tags::Result::NoActiveOrder, LOCTEXT("NoOrderToRepair", "No active order to repair."), Action);

	FHBT_TemplateOrder Order = OrderComp->GetOrder();
	if (Order.State != EHBT_OrderState::RepairNeeded)
	{
		return MakeFailure(HBT_Tags::Result::TemplateRejected, LOCTEXT("OrderNotRepairNeeded", "Order is not in RepairNeeded state."), Action);
	}

	Order.bRepairedFallback = true;
	Order.State = EHBT_OrderState::Completed;
	if (!OrderComp->ServerSetOrder(Order))
	{
		FHBT_TemplateResult WriteFail = MakeFailure(HBT_Tags::Result::TemplateRejected,
			LOCTEXT("RepairWriteFailed", "Failed to write repaired order state."), Action);
		OnOrderRejected.Broadcast(Instigator, ParcelId, WriteFail);
		return WriteFail;
	}

	const FHBT_TemplateOrder CommittedOrder = OrderComp->GetOrder();
	FHBT_TemplateResult Ok = MakeSuccess(Action);
	Ok.OrderId = CommittedOrder.OrderId;
	Ok.Message = LOCTEXT("RepairSuccess", "订单已通过应急修复完成交付。");
	OnOrderCommitted.Broadcast(Instigator, ParcelActor, CommittedOrder, Ok);
	return Ok;
}

#undef LOCTEXT_NAMESPACE
