// Copyright @Xilan

#include "Components/SDQ_PassiveDialogueComponent.h"

#include "CollisionQueryParams.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"

namespace
{
constexpr float PassiveQueuePollIntervalSeconds = 0.2f;

struct FSDQ_PassiveInterruptProtectionEntry
{
	TWeakObjectPtr<USDQ_PassiveDialogueComponent> SourceComp;
	int32 Priority = 0;
	double ExpireWorldTimeSeconds = 0.0;
};

TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, FSDQ_PassiveInterruptProtectionEntry>& GetInterruptProtectionMap()
{
	static TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, FSDQ_PassiveInterruptProtectionEntry> ProtectionMap;
	return ProtectionMap;
}

bool ResolvePassiveActorWorldLocation(const AActor* Actor, const APawn* AssociatedPawn, FVector& OutLocation)
{
	if (IsValid(AssociatedPawn))
	{
		OutLocation = AssociatedPawn->GetActorLocation();
		return true;
	}

	if (const APlayerController* PC = Cast<APlayerController>(Actor))
	{
		if (const APawn* PCPawn = PC->GetPawn(); IsValid(PCPawn))
		{
			OutLocation = PCPawn->GetActorLocation();
			return true;
		}
	}

	if (const APlayerState* PS = Cast<APlayerState>(Actor))
	{
		if (const APawn* PSPawn = PS->GetPawn(); IsValid(PSPawn))
		{
			OutLocation = PSPawn->GetActorLocation();
			return true;
		}
	}

	if (IsValid(Actor))
	{
		OutLocation = Actor->GetActorLocation();
		return true;
	}

	return false;
}

bool IsSamePassivePlayer(
	AActor* OtherInteractor,
	const USDQ_PlayerQuestComponent* TargetPQC,
	const AActor* TargetInteractor)
{
	if (!IsValid(OtherInteractor) || !IsValid(TargetPQC)) return false;
	if (OtherInteractor == TargetInteractor || OtherInteractor == TargetPQC->GetOwner()) return true;
	return SDQ_DialogueResolvers::ResolvePlayerQuestComponent(OtherInteractor) == TargetPQC;
}
}

USDQ_PassiveDialogueComponent::USDQ_PassiveDialogueComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USDQ_PassiveDialogueComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	PendingRequests.Empty();
	LastPlayerTriggerTimes.Empty();
	bHasGlobalTriggerTime = false;
	ClearInterruptProtectionOwnedBySelf();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(QueuePollTimerHandle);
	Super::EndPlay(EndPlayReason);
}

ESDQ_PassiveTriggerResult USDQ_PassiveDialogueComponent::TryTriggerPassiveDialogue(AActor* TargetPlayer, bool bBypassCooldown)
{
	return TryTriggerInternal(TargetPlayer, nullptr, false, true, bBypassCooldown, false, true);
}

ESDQ_PassiveTriggerResult USDQ_PassiveDialogueComponent::TryTriggerSpecificDialogue(
	AActor* TargetPlayer,
	USDQ_DialogueAsset* DialogueAsset,
	bool bEvaluateConditions,
	bool bBypassCooldown)
{
	return TryTriggerInternal(TargetPlayer, DialogueAsset, true, bEvaluateConditions, bBypassCooldown, false, true);
}

ESDQ_PassiveTriggerResult USDQ_PassiveDialogueComponent::TryTriggerPassiveDialogueForNearestPlayer(
	float MaxSearchRadius,
	bool bCheckLineOfSight,
	bool bBypassCooldown)
{
	auto RejectAndReturn = [this](AActor* Target, ESDQ_PassiveTriggerResult Reason) -> ESDQ_PassiveTriggerResult
	{
		OnPassiveDialogueRejected.Broadcast(Target, Reason);
		return Reason;
	};

	if (!bEnablePassiveDialogue || !USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return RejectAndReturn(nullptr, ESDQ_PassiveTriggerResult::RejectedDisabled);

	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return RejectAndReturn(nullptr, ESDQ_PassiveTriggerResult::RejectedNoAuthority);

	UWorld* World = GetWorld();
	if (!World) return RejectAndReturn(nullptr, ESDQ_PassiveTriggerResult::RejectedInvalidTarget);

	const FVector OwnerLocation = OwnerActor->GetActorLocation();
	const float MaxRadiusSq = MaxSearchRadius > 0.0f ? FMath::Square(MaxSearchRadius) : MAX_FLT;

	struct FCandidatePlayer
	{
		AActor* TargetActor = nullptr;
		USDQ_PlayerQuestComponent* PQC = nullptr;
		float DistSq = 0.0f;
	};

	TArray<FCandidatePlayer> InRangeCandidates;
	TSet<const USDQ_PlayerQuestComponent*> VisitedPQCs;
	AActor* NearestOverallPlayer = nullptr;
	float NearestOverallDistSq = MAX_FLT;

	auto ConsiderActor = [&](AActor* CandidateActor)
	{
		if (!IsValid(CandidateActor) || CandidateActor == OwnerActor) return;
		USDQ_PlayerQuestComponent* PQC = nullptr;
		AActor* Interactor = nullptr;
		APawn* TargetPawn = nullptr;
		if (!ResolveTargetContext(CandidateActor, PQC, Interactor, TargetPawn) || !IsValid(PQC)) return;
		if (VisitedPQCs.Contains(PQC)) return;
		VisitedPQCs.Add(PQC);

		FVector TargetLocation = FVector::ZeroVector;
		if (!ResolvePassiveActorWorldLocation(Interactor, TargetPawn, TargetLocation)) return;

		const float DistSq = FVector::DistSquared(OwnerLocation, TargetLocation);
		AActor* BestHandleActor = IsValid(TargetPawn) ? static_cast<AActor*>(TargetPawn) : CandidateActor;
		if (DistSq < NearestOverallDistSq)
		{
			NearestOverallDistSq = DistSq;
			NearestOverallPlayer = BestHandleActor;
		}

		if (MaxSearchRadius > 0.0f && DistSq > MaxRadiusSq) return;

		FCandidatePlayer Entry;
		Entry.TargetActor = BestHandleActor;
		Entry.PQC = PQC;
		Entry.DistSq = DistSq;
		InRangeCandidates.Add(Entry);
	};

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get()) ConsiderActor(PC);
	}

	if (const AGameStateBase* GS = World->GetGameState())
	{
		for (APlayerState* PS : GS->PlayerArray) ConsiderActor(PS);
	}

	if (VisitedPQCs.IsEmpty()) return RejectAndReturn(nullptr, ESDQ_PassiveTriggerResult::RejectedInvalidTarget);
	if (InRangeCandidates.IsEmpty()) return RejectAndReturn(NearestOverallPlayer, ESDQ_PassiveTriggerResult::RejectedOutOfRange);

	InRangeCandidates.Sort([](const FCandidatePlayer& A, const FCandidatePlayer& B)
	{
		return A.DistSq < B.DistSq;
	});

	AActor* FirstCandidateActor = InRangeCandidates[0].TargetActor;
	ESDQ_PassiveTriggerResult FirstFailureReason = ESDQ_PassiveTriggerResult::RejectedInvalidTarget;
	bool bRecordedFirstFailure = false;

	// 第一轮优先尝试范围内空闲且通过资格过滤的最近玩家，避免最近繁忙玩家阻断身旁空闲玩家
	TArray<const FCandidatePlayer*> BusyDeferredCandidates;
	for (const FCandidatePlayer& Cand : InRangeCandidates)
	{
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree &&
			(!PassesTargetEligibilityFilter(Cand.TargetActor) || IsTargetPlayerBusy(Cand.PQC)))
		{
			BusyDeferredCandidates.Add(&Cand);
			continue;
		}

		USDQ_DialogueAsset* SelectedAsset = nullptr;
		const ESDQ_PassiveTriggerResult Result = TryTriggerInternal(
			Cand.TargetActor,
			nullptr,
			false,
			true,
			bBypassCooldown,
			bCheckLineOfSight,
			false,
			&SelectedAsset);

		if (Result == ESDQ_PassiveTriggerResult::Triggered ||
			Result == ESDQ_PassiveTriggerResult::QueuedWaitingForFree)
		{
			OnPassiveDialogueTriggered.Broadcast(Cand.TargetActor, SelectedAsset, Result);
			return Result;
		}

		if (!bRecordedFirstFailure)
		{
			bRecordedFirstFailure = true;
			FirstCandidateActor = Cand.TargetActor;
			FirstFailureReason = Result;
		}
	}

	// 第二轮：若无空闲玩家可直接触发，再按最近顺序尝试延后的繁忙玩家（如 WaitUntilFree 入队）
	for (const FCandidatePlayer* CandPtr : BusyDeferredCandidates)
	{
		USDQ_DialogueAsset* SelectedAsset = nullptr;
		const ESDQ_PassiveTriggerResult Result = TryTriggerInternal(
			CandPtr->TargetActor,
			nullptr,
			false,
			true,
			bBypassCooldown,
			bCheckLineOfSight,
			false,
			&SelectedAsset);

		if (Result == ESDQ_PassiveTriggerResult::Triggered ||
			Result == ESDQ_PassiveTriggerResult::QueuedWaitingForFree)
		{
			OnPassiveDialogueTriggered.Broadcast(CandPtr->TargetActor, SelectedAsset, Result);
			return Result;
		}

		if (!bRecordedFirstFailure)
		{
			bRecordedFirstFailure = true;
			FirstCandidateActor = CandPtr->TargetActor;
			FirstFailureReason = Result;
		}
	}

	return RejectAndReturn(FirstCandidateActor, FirstFailureReason);
}

void USDQ_PassiveDialogueComponent::CancelPendingRequestsForPlayer(AActor* TargetPlayer)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	AActor* DummyInteractor = nullptr;
	APawn* DummyPawn = nullptr;
	ResolveTargetContext(TargetPlayer, PQC, DummyInteractor, DummyPawn);

	PendingRequests.RemoveAll([PQC, TargetPlayer](const FSDQ_PendingPassiveRequest& Entry)
	{
		if (!Entry.PlayerQuestComp.IsValid()) return true;
		if (PQC && Entry.PlayerQuestComp.Get() == PQC) return true;
		if (TargetPlayer && Entry.OriginalTargetActor.Get() == TargetPlayer) return true;
		return false;
	});

	StopQueuePollTimerIfIdle();
}

void USDQ_PassiveDialogueComponent::CancelAllPendingRequests()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	PendingRequests.Empty();
	StopQueuePollTimerIfIdle();
}

void USDQ_PassiveDialogueComponent::ResetCooldowns()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	LastPlayerTriggerTimes.Empty();
	bHasGlobalTriggerTime = false;
	LastGlobalTriggerTime = 0.0;
}

bool USDQ_PassiveDialogueComponent::CanTriggerPassiveDialogue(AActor* TargetPlayer, bool bIgnoreCooldown) const
{
	if (!bEnablePassiveDialogue || !USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return false;

	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	AActor* Interactor = nullptr;
	APawn* TargetPawn = nullptr;
	if (!ResolveTargetContext(TargetPlayer, PQC, Interactor, TargetPawn)) return false;
	if (!IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority()) return false;
	if (!bIgnoreCooldown && IsPlayerOnCooldownInternal(PQC)) return false;

	const USDQ_DialogueComponent* DialogueComp = ResolveDialogueComponent();
	if (!IsValid(DialogueComp)) return false;

	if (MaxTriggerDistance > 0.0f && !IsDialogueWithinAllowedRange(nullptr, Interactor, TargetPawn)) return false;

	const USDQ_DialogueAsset* BestAsset = SelectBestPassiveDialogueForTarget(DialogueComp, Interactor, TargetPawn, true);
	if (!IsValid(BestAsset)) return false;
	if (bRequireLineOfSight && !HasLineOfSightToTarget(Interactor, TargetPawn)) return false;

	if (IsNPCLockedByOther(DialogueComp, PQC, Interactor)) return BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree;
	if (!PassesTargetEligibilityFilter(TargetPlayer)) return BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree;
	if (PQC->GetActiveDialogueComponent() == DialogueComp && PQC->GetActiveDialogueAsset() == BestAsset) return false;
	if (IsTargetPlayerBusy(PQC))
	{
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::Skip) return false;
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::ForceInterrupt && IsBlockedByInterruptProtection(PQC)) return false;
	}

	return true;
}

bool USDQ_PassiveDialogueComponent::HasPendingRequestForPlayer(AActor* TargetPlayer) const
{
	if (!IsValid(TargetPlayer)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	AActor* DummyInteractor = nullptr;
	APawn* DummyPawn = nullptr;
	ResolveTargetContext(TargetPlayer, PQC, DummyInteractor, DummyPawn);

	for (const FSDQ_PendingPassiveRequest& Entry : PendingRequests)
	{
		if (PQC && Entry.PlayerQuestComp.Get() == PQC) return true;
		if (Entry.OriginalTargetActor.Get() == TargetPlayer) return true;
	}
	return false;
}

bool USDQ_PassiveDialogueComponent::IsPlayerOnCooldown(AActor* TargetPlayer) const
{
	USDQ_PlayerQuestComponent* PQC = nullptr;
	AActor* DummyInteractor = nullptr;
	APawn* DummyPawn = nullptr;
	if (!ResolveTargetContext(TargetPlayer, PQC, DummyInteractor, DummyPawn)) return false;
	return IsPlayerOnCooldownInternal(PQC);
}

USDQ_DialogueAsset* USDQ_PassiveDialogueComponent::SelectBestPassiveDialogue(AActor* Interactor) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return nullptr;

	const USDQ_DialogueComponent* DialogueComp = ResolveDialogueComponent();
	if (!IsValid(DialogueComp)) return nullptr;

	USDQ_PlayerQuestComponent* DummyPQC = nullptr;
	AActor* ResolvedInteractor = nullptr;
	APawn* TargetPawn = nullptr;
	AActor* EffectiveInteractor = ResolveTargetContext(Interactor, DummyPQC, ResolvedInteractor, TargetPawn)
		? ResolvedInteractor
		: Interactor;

	return SelectBestPassiveDialogueForTarget(DialogueComp, EffectiveInteractor, TargetPawn, false);
}

USDQ_DialogueAsset* USDQ_PassiveDialogueComponent::SelectBestPassiveDialogueForTarget(
	const USDQ_DialogueComponent* DialogueComp,
	AActor* Interactor,
	const APawn* TargetPawn,
	bool bRequireRangeAndStartNode,
	ESDQ_PassiveTriggerResult* OutRejectReason) const
{
	if (OutRejectReason) *OutRejectReason = ESDQ_PassiveTriggerResult::RejectedNoValidDialogue;
	if (!IsValid(DialogueComp)) return nullptr;

	auto PickBestFromPool = [&](const TArray<TObjectPtr<USDQ_DialogueAsset>>& Pool, bool& bOutHadOutOfRange, bool& bOutHadInvalidStart) -> USDQ_DialogueAsset*
	{
		TArray<USDQ_DialogueAsset*> CandidateAssets;
		int32 HighestPriority = MIN_int32;

		for (USDQ_DialogueAsset* Asset : Pool)
		{
			if (!DialogueComp->CanPlayDialogueAsset(Asset, Interactor, true)) continue;

			if (bRequireRangeAndStartNode)
			{
				if (!IsDialogueWithinAllowedRange(Asset, Interactor, TargetPawn))
				{
					bOutHadOutOfRange = true;
					continue;
				}
				FGuid StartNodeGuid;
				if (!DialogueComp->ResolveDialogueStartNode(Asset, Interactor, StartNodeGuid))
				{
					bOutHadInvalidStart = true;
					continue;
				}
			}

			if (Asset->Priority > HighestPriority)
			{
				HighestPriority = Asset->Priority;
				CandidateAssets.Reset();
				CandidateAssets.Add(Asset);
			}
			else if (Asset->Priority == HighestPriority)
			{
				CandidateAssets.Add(Asset);
			}
		}

		if (CandidateAssets.Num() > 0) return CandidateAssets[FMath::RandRange(0, CandidateAssets.Num() - 1)];
		return nullptr;
	};

	bool bHadOutOfRange = false;
	bool bHadInvalidStart = false;

	if (USDQ_DialogueAsset* PassiveBest = PickBestFromPool(PassiveDialogues, bHadOutOfRange, bHadInvalidStart)) return PassiveBest;

	if (bFallbackToAvailableDialogues)
	{
		if (USDQ_DialogueAsset* FallbackBest = PickBestFromPool(DialogueComp->AvailableDialogues, bHadOutOfRange, bHadInvalidStart)) return FallbackBest;
	}

	if (OutRejectReason)
	{
		if (bHadOutOfRange) *OutRejectReason = ESDQ_PassiveTriggerResult::RejectedOutOfRange;
		else if (bHadInvalidStart) *OutRejectReason = ESDQ_PassiveTriggerResult::RejectedSessionStartFailed;
		else *OutRejectReason = ESDQ_PassiveTriggerResult::RejectedNoValidDialogue;
	}
	return nullptr;
}

USDQ_DialogueComponent* USDQ_PassiveDialogueComponent::ResolveDialogueComponent() const
{
	if (const AActor* OwnerActor = GetOwner()) return OwnerActor->FindComponentByClass<USDQ_DialogueComponent>();
	return nullptr;
}

bool USDQ_PassiveDialogueComponent::ResolveTargetContext(
	AActor* TargetPlayer,
	USDQ_PlayerQuestComponent*& OutPQC,
	AActor*& OutInteractor,
	APawn*& OutPawn) const
{
	OutPQC = nullptr;
	OutInteractor = nullptr;
	OutPawn = nullptr;

	if (!IsValid(TargetPlayer) || TargetPlayer == GetOwner()) return false;

	APawn* Pawn = Cast<APawn>(TargetPlayer);
	AController* Controller = Cast<AController>(TargetPlayer);
	APlayerState* PlayerState = Cast<APlayerState>(TargetPlayer);

	if (Pawn)
	{
		if (!Controller) Controller = Pawn->GetController();
		if (!PlayerState) PlayerState = Pawn->GetPlayerState();
	}
	if (Controller)
	{
		if (!Pawn) Pawn = Controller->GetPawn();
		if (!PlayerState) PlayerState = Controller->GetPlayerState<APlayerState>();
	}
	if (PlayerState)
	{
		if (!Controller) Controller = PlayerState->GetPlayerController();
		if (!Pawn) Pawn = PlayerState->GetPawn();
	}
	if (Controller && !Pawn) Pawn = Controller->GetPawn();
	if (Controller && !PlayerState) PlayerState = Controller->GetPlayerState<APlayerState>();
	if (PlayerState && !Pawn) Pawn = PlayerState->GetPawn();

	const bool bIsOtherDialogueNPC =
		TargetPlayer->FindComponentByClass<USDQ_DialogueComponent>() != nullptr &&
		TargetPlayer->FindComponentByClass<USDQ_PlayerQuestComponent>() == nullptr &&
		!IsValid(PlayerState) &&
		!Cast<APlayerController>(Controller);
	if (bIsOtherDialogueNPC) return false;

	OutPQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(TargetPlayer);
	if (!OutPQC && IsValid(PlayerState)) OutPQC = PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>();
	if (!OutPQC && IsValid(Controller)) OutPQC = Controller->FindComponentByClass<USDQ_PlayerQuestComponent>();
	if (!OutPQC && IsValid(Pawn)) OutPQC = Pawn->FindComponentByClass<USDQ_PlayerQuestComponent>();
	if (!OutPQC) OutPQC = TargetPlayer->FindComponentByClass<USDQ_PlayerQuestComponent>();

	if (!IsValid(OutPQC) || !IsValid(OutPQC->GetOwner())) return false;

	if (!Pawn) Pawn = Cast<APawn>(OutPQC->GetOwner());
	if (!Pawn)
	{
		if (APlayerController* OwnerPC = Cast<APlayerController>(OutPQC->GetOwner())) Pawn = OwnerPC->GetPawn();
	}
	if (!Pawn)
	{
		if (APlayerState* OwnerPS = Cast<APlayerState>(OutPQC->GetOwner())) Pawn = OwnerPS->GetPawn();
	}

	OutPawn = IsValid(Pawn) ? Pawn : nullptr;
	if (OutPawn)
	{
		OutInteractor = OutPawn;
	}
	else if (IsValid(Controller))
	{
		OutInteractor = Controller;
	}
	else
	{
		OutInteractor = TargetPlayer;
	}

	return IsValid(OutInteractor);
}

bool USDQ_PassiveDialogueComponent::IsOnGlobalCooldownInternal() const
{
	if (GlobalCooldownSeconds <= 0.0f || !bHasGlobalTriggerTime) return false;
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	return (Now - LastGlobalTriggerTime) < static_cast<double>(GlobalCooldownSeconds);
}

bool USDQ_PassiveDialogueComponent::IsPlayerOnCooldownInternal(const USDQ_PlayerQuestComponent* PQC) const
{
	if (!IsValid(PQC)) return false;
	if (IsOnGlobalCooldownInternal()) return true;

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	if (PerPlayerCooldownSeconds > 0.0f)
	{
		if (const double* LastTime = LastPlayerTriggerTimes.Find(PQC))
		{
			if ((Now - *LastTime) < static_cast<double>(PerPlayerCooldownSeconds)) return true;
		}
	}

	return false;
}

bool USDQ_PassiveDialogueComponent::IsDialogueWithinAllowedRange(
	const USDQ_DialogueAsset* SelectedAsset,
	const AActor* Interactor,
	const APawn* TargetPawn) const
{
	const AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return false;

	FVector OwnerLocation = OwnerActor->GetActorLocation();
	FVector TargetLocation = FVector::ZeroVector;
	if (!ResolvePassiveActorWorldLocation(Interactor, TargetPawn, TargetLocation)) return false;

	const float DistSq = FVector::DistSquared(OwnerLocation, TargetLocation);
	if (MaxTriggerDistance > 0.0f && DistSq > FMath::Square(MaxTriggerDistance)) return false;

	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (IsValid(SelectedAsset) &&
		Config.bEnableNonBlockingDialogue &&
		SelectedAsset->PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking)
	{
		const float Scale = FMath::Max(0.1f, Config.GlobalNonBlockingDistanceScale);
		const float BreakDist = FMath::Max(100.0f, FMath::Max(100.0f, SelectedAsset->NonBlockingBreakDistance) * Scale);
		const float ResumeDist = FMath::Clamp(SelectedAsset->NonBlockingResumeDistance * Scale, 100.0f, BreakDist);
		if (DistSq > FMath::Square(ResumeDist)) return false;
	}

	return true;
}

bool USDQ_PassiveDialogueComponent::HasLineOfSightToTarget(const AActor* Interactor, const APawn* TargetPawn) const
{
	const UWorld* World = GetWorld();
	const AActor* OwnerActor = GetOwner();
	if (!World || !IsValid(OwnerActor)) return false;

	const AActor* TraceTarget = IsValid(TargetPawn) ? static_cast<const AActor*>(TargetPawn) : Interactor;
	if (!IsValid(TraceTarget)) return false;

	const FVector NonPawnOffset(0.0f, 0.0f, FMath::Max(0.0f, NonPawnEyeHeightOffset));
	const FVector StartLocation = Cast<APawn>(OwnerActor)
		? Cast<APawn>(OwnerActor)->GetPawnViewLocation()
		: OwnerActor->GetActorLocation() + NonPawnOffset;
	const FVector EndLocation = Cast<APawn>(TraceTarget)
		? Cast<APawn>(TraceTarget)->GetPawnViewLocation()
		: TraceTarget->GetActorLocation() + NonPawnOffset;

	if (FVector::DistSquared(StartLocation, EndLocation) <= KINDA_SMALL_NUMBER) return true;

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SDQ_PassiveDialogueLOS), false, OwnerActor);
	QueryParams.AddIgnoredActor(OwnerActor);
	QueryParams.AddIgnoredActor(TraceTarget);
	if (IsValid(Interactor)) QueryParams.AddIgnoredActor(Interactor);

	TArray<AActor*> AttachedActors;
	OwnerActor->GetAttachedActors(AttachedActors, false, true);
	QueryParams.AddIgnoredActors(AttachedActors);

	AttachedActors.Reset();
	TraceTarget->GetAttachedActors(AttachedActors, false, true);
	QueryParams.AddIgnoredActors(AttachedActors);

	FHitResult HitResult;
	const bool bHit = World->LineTraceSingleByChannel(
		HitResult,
		StartLocation,
		EndLocation,
		LineOfSightTraceChannel.GetValue(),
		QueryParams);
	if (!bHit) return true;

	const AActor* HitActor = HitResult.GetActor();
	return HitActor == TraceTarget || HitActor == Interactor;
}

bool USDQ_PassiveDialogueComponent::IsNPCLockedByOther(
	const USDQ_DialogueComponent* DialogueComp,
	const USDQ_PlayerQuestComponent* TargetPQC,
	const AActor* TargetInteractor) const
{
	if (!IsValid(DialogueComp) || !DialogueComp->bExclusiveSingleInteractor) return false;

	if (AActor* ExclusiveInteractor = DialogueComp->GetExclusiveInteractor())
	{
		if (!IsSamePassivePlayer(ExclusiveInteractor, TargetPQC, TargetInteractor)) return true;
	}

	return false;
}

bool USDQ_PassiveDialogueComponent::PassesTargetEligibilityFilter(AActor* TargetPlayer) const
{
	if (!IsValid(TargetPlayer)) return false;
	if (OnCanTriggerTargetFilter.IsBound() && !OnCanTriggerTargetFilter.Execute(TargetPlayer)) return false;
	return true;
}

bool USDQ_PassiveDialogueComponent::IsTargetPlayerBusy(const USDQ_PlayerQuestComponent* TargetPQC) const
{
	if (!IsValid(TargetPQC)) return false;
	return TargetPQC->GetActiveDialogueComponent() != nullptr;
}

bool USDQ_PassiveDialogueComponent::IsBlockedByInterruptProtection(const USDQ_PlayerQuestComponent* TargetPQC) const
{
	if (!IsValid(TargetPQC)) return false;
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, FSDQ_PassiveInterruptProtectionEntry>& Map = GetInterruptProtectionMap();
	if (const FSDQ_PassiveInterruptProtectionEntry* Existing = Map.Find(TargetPQC))
	{
		if (Existing->SourceComp.IsValid() &&
			Existing->SourceComp.Get() != this &&
			Existing->SourceComp->GetWorld() == World &&
			Now < Existing->ExpireWorldTimeSeconds &&
			InterruptPriority <= Existing->Priority)
		{
			return true;
		}
	}
	return false;
}

void USDQ_PassiveDialogueComponent::RecordInterruptProtectionNow(const USDQ_PlayerQuestComponent* TargetPQC)
{
	if (!IsValid(TargetPQC) || InterruptProtectionSeconds <= 0.0f) return;
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, FSDQ_PassiveInterruptProtectionEntry>& Map = GetInterruptProtectionMap();
	if (Map.Num() > 32)
	{
		for (auto It = Map.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid() || !It.Value().SourceComp.IsValid()) It.RemoveCurrent();
		}
	}

	FSDQ_PassiveInterruptProtectionEntry Entry;
	Entry.SourceComp = this;
	Entry.Priority = InterruptPriority;
	Entry.ExpireWorldTimeSeconds = Now + static_cast<double>(InterruptProtectionSeconds);
	Map.Add(TargetPQC, Entry);
}

void USDQ_PassiveDialogueComponent::ClearInterruptProtectionOwnedBySelf()
{
	TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, FSDQ_PassiveInterruptProtectionEntry>& Map = GetInterruptProtectionMap();
	for (auto It = Map.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().SourceComp.IsValid() || It.Value().SourceComp.Get() == this)
		{
			It.RemoveCurrent();
		}
	}
}

ESDQ_PassiveTriggerResult USDQ_PassiveDialogueComponent::TryTriggerInternal(
	AActor* TargetPlayer,
	USDQ_DialogueAsset* ExplicitDialogueAsset,
	bool bUseExplicitAsset,
	bool bEvaluateConditions,
	bool bBypassCooldown,
	bool bForceCheckLineOfSight,
	bool bBroadcastEvents,
	USDQ_DialogueAsset** OutSelectedAsset)
{
	if (OutSelectedAsset) *OutSelectedAsset = nullptr;

	auto RejectWith = [&](ESDQ_PassiveTriggerResult Reason) -> ESDQ_PassiveTriggerResult
	{
		if (bBroadcastEvents) OnPassiveDialogueRejected.Broadcast(TargetPlayer, Reason);
		return Reason;
	};

	if (!bEnablePassiveDialogue || !USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return RejectWith(ESDQ_PassiveTriggerResult::RejectedDisabled);

	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return RejectWith(ESDQ_PassiveTriggerResult::RejectedNoAuthority);

	USDQ_PlayerQuestComponent* PQC = nullptr;
	AActor* Interactor = nullptr;
	APawn* TargetPawn = nullptr;
	if (!ResolveTargetContext(TargetPlayer, PQC, Interactor, TargetPawn)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedInvalidTarget);
	if (!IsValid(PQC->GetOwner()) || !PQC->GetOwner()->HasAuthority()) return RejectWith(ESDQ_PassiveTriggerResult::RejectedNoAuthority);
	if (!bBypassCooldown && IsPlayerOnCooldownInternal(PQC)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedOnCooldown);

	USDQ_DialogueComponent* DialogueComp = ResolveDialogueComponent();
	if (!IsValid(DialogueComp)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedSessionStartFailed);
	if (MaxTriggerDistance > 0.0f && !IsDialogueWithinAllowedRange(nullptr, Interactor, TargetPawn)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedOutOfRange);

	USDQ_DialogueAsset* SelectedAsset = nullptr;
	if (bUseExplicitAsset)
	{
		if (!IsValid(ExplicitDialogueAsset)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedNoValidDialogue);
		if (!DialogueComp->CanPlayDialogueAsset(ExplicitDialogueAsset, Interactor, bEvaluateConditions)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedNoValidDialogue);
		if (!IsDialogueWithinAllowedRange(ExplicitDialogueAsset, Interactor, TargetPawn)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedOutOfRange);

		FGuid ValidatedStartNodeGuid;
		if (!DialogueComp->ResolveDialogueStartNode(ExplicitDialogueAsset, Interactor, ValidatedStartNodeGuid)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedSessionStartFailed);
		SelectedAsset = ExplicitDialogueAsset;
	}
	else
	{
		ESDQ_PassiveTriggerResult SelectionRejectReason = ESDQ_PassiveTriggerResult::RejectedNoValidDialogue;
		SelectedAsset = SelectBestPassiveDialogueForTarget(DialogueComp, Interactor, TargetPawn, true, &SelectionRejectReason);
		if (!IsValid(SelectedAsset)) return RejectWith(SelectionRejectReason);
	}

	if ((bRequireLineOfSight || bForceCheckLineOfSight) && !HasLineOfSightToTarget(Interactor, TargetPawn)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedLineOfSightBlocked);

	if (OutSelectedAsset) *OutSelectedAsset = SelectedAsset;

	if (IsNPCLockedByOther(DialogueComp, PQC, Interactor))
	{
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree)
		{
			EnqueuePendingRequest(PQC, TargetPlayer, ExplicitDialogueAsset, bUseExplicitAsset, bEvaluateConditions, bBypassCooldown, bForceCheckLineOfSight);
			if (bBroadcastEvents) OnPassiveDialogueTriggered.Broadcast(TargetPlayer, SelectedAsset, ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
			return ESDQ_PassiveTriggerResult::QueuedWaitingForFree;
		}
		return RejectWith(ESDQ_PassiveTriggerResult::RejectedNPCLocked);
	}

	// 外部资格过滤硬门槛：不可被 ForceInterrupt 绕过（仅 WaitUntilFree 允许入队等待）
	if (!PassesTargetEligibilityFilter(TargetPlayer))
	{
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree)
		{
			EnqueuePendingRequest(PQC, TargetPlayer, ExplicitDialogueAsset, bUseExplicitAsset, bEvaluateConditions, bBypassCooldown, bForceCheckLineOfSight);
			if (bBroadcastEvents) OnPassiveDialogueTriggered.Broadcast(TargetPlayer, SelectedAsset, ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
			return ESDQ_PassiveTriggerResult::QueuedWaitingForFree;
		}
		return RejectWith(ESDQ_PassiveTriggerResult::RejectedBusySkipped);
	}

	// 区分同 NPC 同资产重入：禁止误扣冷却、急停移动并重复广播 Triggered
	if (PQC->GetActiveDialogueComponent() == DialogueComp && PQC->GetActiveDialogueAsset() == SelectedAsset) return RejectWith(ESDQ_PassiveTriggerResult::RejectedBusySkipped);

	if (IsTargetPlayerBusy(PQC))
	{
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::WaitUntilFree)
		{
			EnqueuePendingRequest(PQC, TargetPlayer, ExplicitDialogueAsset, bUseExplicitAsset, bEvaluateConditions, bBypassCooldown, bForceCheckLineOfSight);
			if (bBroadcastEvents) OnPassiveDialogueTriggered.Broadcast(TargetPlayer, SelectedAsset, ESDQ_PassiveTriggerResult::QueuedWaitingForFree);
			return ESDQ_PassiveTriggerResult::QueuedWaitingForFree;
		}
		if (BusyPolicy == ESDQ_PassiveBusyPolicy::Skip) return RejectWith(ESDQ_PassiveTriggerResult::RejectedBusySkipped);
		if (IsBlockedByInterruptProtection(PQC)) return RejectWith(ESDQ_PassiveTriggerResult::RejectedBusySkipped);
	}

	const bool bStarted = PQC->BeginAuthoritativeDialogueSessionWithAsset(
		DialogueComp,
		Interactor,
		SelectedAsset,
		bEvaluateConditions,
		false,
		bSoftFocusSpeakerOnTrigger,
		bStopTargetMovementOnTrigger);
	if (!bStarted) return RejectWith(ESDQ_PassiveTriggerResult::RejectedSessionStartFailed);

	RemovePendingRequestForPQC(PQC);
	RecordTriggerCooldownNow(PQC);
	RecordInterruptProtectionNow(PQC);

	if (bStopTargetMovementOnTrigger && IsValid(TargetPawn))
	{
		if (UPawnMovementComponent* MovementComp = TargetPawn->GetMovementComponent())
		{
			MovementComp->StopMovementImmediately();
		}
	}

	if (bBroadcastEvents) OnPassiveDialogueTriggered.Broadcast(TargetPlayer, SelectedAsset, ESDQ_PassiveTriggerResult::Triggered);
	return ESDQ_PassiveTriggerResult::Triggered;
}

void USDQ_PassiveDialogueComponent::EnqueuePendingRequest(
	USDQ_PlayerQuestComponent* PQC,
	AActor* OriginalTargetActor,
	USDQ_DialogueAsset* ExplicitDialogueAsset,
	bool bUseExplicitAsset,
	bool bEvaluateConditions,
	bool bBypassCooldown,
	bool bForceCheckLineOfSight)
{
	if (!IsValid(PQC)) return;

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	for (FSDQ_PendingPassiveRequest& Existing : PendingRequests)
	{
		if (Existing.PlayerQuestComp.Get() == PQC)
		{
			Existing.OriginalTargetActor = OriginalTargetActor;
			Existing.ExplicitDialogueAsset = ExplicitDialogueAsset;
			Existing.bUseExplicitAsset = bUseExplicitAsset;
			Existing.bEvaluateConditions = bEvaluateConditions;
			Existing.bBypassCooldown = bBypassCooldown;
			Existing.bForceCheckLineOfSight = bForceCheckLineOfSight;
			Existing.EnqueueWorldTimeSeconds = Now;
			Existing.AccumulatedPollSeconds = 0.0;
			StartQueuePollTimerIfNeeded();
			return;
		}
	}

	FSDQ_PendingPassiveRequest NewRequest;
	NewRequest.PlayerQuestComp = PQC;
	NewRequest.OriginalTargetActor = OriginalTargetActor;
	NewRequest.ExplicitDialogueAsset = ExplicitDialogueAsset;
	NewRequest.bUseExplicitAsset = bUseExplicitAsset;
	NewRequest.bEvaluateConditions = bEvaluateConditions;
	NewRequest.bBypassCooldown = bBypassCooldown;
	NewRequest.bForceCheckLineOfSight = bForceCheckLineOfSight;
	NewRequest.EnqueueWorldTimeSeconds = Now;
	NewRequest.AccumulatedPollSeconds = 0.0;
	PendingRequests.Add(NewRequest);

	StartQueuePollTimerIfNeeded();
}

void USDQ_PassiveDialogueComponent::RemovePendingRequestForPQC(const USDQ_PlayerQuestComponent* PQC)
{
	if (!PQC) return;

	PendingRequests.RemoveAll([PQC](const FSDQ_PendingPassiveRequest& Entry)
	{
		return !Entry.PlayerQuestComp.IsValid() || Entry.PlayerQuestComp.Get() == PQC;
	});

	StopQueuePollTimerIfIdle();
}

void USDQ_PassiveDialogueComponent::StartQueuePollTimerIfNeeded()
{
	if (PendingRequests.IsEmpty()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	FTimerManager& TimerManager = World->GetTimerManager();
	if (!TimerManager.IsTimerActive(QueuePollTimerHandle))
	{
		TimerManager.SetTimer(
			QueuePollTimerHandle,
			this,
			&USDQ_PassiveDialogueComponent::ProcessPendingQueue,
			PassiveQueuePollIntervalSeconds,
			true);
	}
}

void USDQ_PassiveDialogueComponent::StopQueuePollTimerIfIdle()
{
	if (!PendingRequests.IsEmpty()) return;
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(QueuePollTimerHandle);
}

void USDQ_PassiveDialogueComponent::ProcessPendingQueue()
{
	if (bIsProcessingPendingQueue) return;
	TGuardValue<bool> ProcessingGuard(bIsProcessingPendingQueue, true);

	if (PendingRequests.IsEmpty())
	{
		StopQueuePollTimerIfIdle();
		return;
	}

	if (!bEnablePassiveDialogue ||
		!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem ||
		!GetOwner() ||
		!GetOwner()->HasAuthority())
	{
		PendingRequests.Empty();
		StopQueuePollTimerIfIdle();
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		PendingRequests.Empty();
		return;
	}

	const double Now = World->GetTimeSeconds();
	const double EffectiveMaxWait = FMath::Max(0.0, static_cast<double>(MaxQueueWaitSeconds));

	// 第一阶段：累加轮询时长、剔除失效/超时项，并把通知延后至结构变更完成后广播，彻底防范重入破坏
	TArray<TPair<TWeakObjectPtr<AActor>, ESDQ_PassiveTriggerResult>> DeferredRejections;
	TArray<TWeakObjectPtr<USDQ_PlayerQuestComponent>> CandidatePQCSnapshot;

	for (int32 Index = PendingRequests.Num() - 1; Index >= 0; --Index)
	{
		FSDQ_PendingPassiveRequest& Entry = PendingRequests[Index];
		Entry.AccumulatedPollSeconds += static_cast<double>(PassiveQueuePollIntervalSeconds);

		USDQ_PlayerQuestComponent* PQC = Entry.PlayerQuestComp.Get();
		if (!IsValid(PQC) || !IsValid(PQC->GetOwner()))
		{
			PendingRequests.RemoveAt(Index);
			continue;
		}

		AActor* TargetActor = Entry.OriginalTargetActor.IsValid() ? Entry.OriginalTargetActor.Get() : PQC->GetOwner();
		const double WaitedSeconds = FMath::Max(Now - Entry.EnqueueWorldTimeSeconds, Entry.AccumulatedPollSeconds);
		if (WaitedSeconds > EffectiveMaxWait)
		{
			PendingRequests.RemoveAt(Index);
			DeferredRejections.Emplace(TargetActor, ESDQ_PassiveTriggerResult::RejectedBusySkipped);
		}
	}

	// 保持先入先出顺序构建本轮快照
	CandidatePQCSnapshot.Reserve(PendingRequests.Num());
	for (const FSDQ_PendingPassiveRequest& Entry : PendingRequests)
	{
		CandidatePQCSnapshot.Add(Entry.PlayerQuestComp);
	}

	for (const TPair<TWeakObjectPtr<AActor>, ESDQ_PassiveTriggerResult>& Rej : DeferredRejections)
	{
		OnPassiveDialogueRejected.Broadcast(Rej.Key.Get(), Rej.Value);
	}

	const USDQ_DialogueComponent* DialogueComp = ResolveDialogueComponent();

	// 第二阶段：按快照顺序逐个尝试出队触发；全局冷却或单人冷却期间保留排队者继续等待
	for (const TWeakObjectPtr<USDQ_PlayerQuestComponent>& WeakPQC : CandidatePQCSnapshot)
	{
		USDQ_PlayerQuestComponent* SnapshotPQC = WeakPQC.Get();
		if (!IsValid(SnapshotPQC)) continue;

		const int32 FoundIndex = PendingRequests.IndexOfByPredicate([SnapshotPQC](const FSDQ_PendingPassiveRequest& Entry)
		{
			return Entry.PlayerQuestComp.Get() == SnapshotPQC;
		});
		if (FoundIndex == INDEX_NONE) continue;

		const FSDQ_PendingPassiveRequest Request = PendingRequests[FoundIndex];
		AActor* TargetActor = Request.OriginalTargetActor.IsValid() ? Request.OriginalTargetActor.Get() : SnapshotPQC->GetOwner();

		USDQ_PlayerQuestComponent* ResolvedPQC = nullptr;
		AActor* Interactor = nullptr;
		APawn* TargetPawn = nullptr;
		if (!ResolveTargetContext(TargetActor, ResolvedPQC, Interactor, TargetPawn))
		{
			PendingRequests.RemoveAt(FoundIndex);
			OnPassiveDialogueRejected.Broadcast(TargetActor, ESDQ_PassiveTriggerResult::RejectedInvalidTarget);
			continue;
		}

		if (!Request.bBypassCooldown && IsPlayerOnCooldownInternal(ResolvedPQC)) continue;
		if (IsNPCLockedByOther(DialogueComp, ResolvedPQC, Interactor)) continue;
		if (!PassesTargetEligibilityFilter(TargetActor) || IsTargetPlayerBusy(ResolvedPQC)) continue;

		PendingRequests.RemoveAt(FoundIndex);

		TryTriggerInternal(
			TargetActor,
			Request.ExplicitDialogueAsset.Get(),
			Request.bUseExplicitAsset,
			Request.bEvaluateConditions,
			Request.bBypassCooldown,
			Request.bForceCheckLineOfSight,
			true);
	}

	StopQueuePollTimerIfIdle();
}

void USDQ_PassiveDialogueComponent::RecordTriggerCooldownNow(const USDQ_PlayerQuestComponent* PQC)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	if (LastPlayerTriggerTimes.Num() > 32)
	{
		for (auto It = LastPlayerTriggerTimes.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
	}

	if (IsValid(PQC)) LastPlayerTriggerTimes.Add(PQC, Now);
	bHasGlobalTriggerTime = true;
	LastGlobalTriggerTime = Now;
}
