// Copyright @Xilan

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_QuestStateSolvers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_DialogueAction.h"
#include "UObject/UObjectIterator.h"

namespace
{
using SDQ::QuestStateSolvers::AreQuestAssetsEquivalent;

constexpr float SDQ_DefaultMaxBlockingDialogueDistance = 800.f;

bool ResolveDialogueSessionLocation(AActor* Actor, FVector& OutLocation)
{
	if (!IsValid(Actor)) return false;
	if (APlayerController* PlayerController = Cast<APlayerController>(Actor))
	{
		if (APawn* Pawn = PlayerController->GetPawn())
		{
			if (IsValid(Pawn))
			{
				OutLocation = Pawn->GetActorLocation();
				return true;
			}
		}
	}
	if (APlayerState* PlayerState = Cast<APlayerState>(Actor))
	{
		if (APawn* Pawn = PlayerState->GetPawn())
		{
			if (IsValid(Pawn))
			{
				OutLocation = Pawn->GetActorLocation();
				return true;
			}
		}
	}
	OutLocation = Actor->GetActorLocation();
	return true;
}

bool IsDialogueActorAlive(const AActor* Actor)
{
	return IsValid(Actor) && !Actor->IsActorBeingDestroyed();
}

void StopPawnMovementImmediately(AActor* Interactor)
{
	APawn* Pawn = Cast<APawn>(Interactor);
	if (!Pawn)
	{
		if (AController* Controller = Cast<AController>(Interactor)) Pawn = Controller->GetPawn();
		else if (APlayerState* PS = Cast<APlayerState>(Interactor)) Pawn = PS->GetPawn();
	}
	if (!IsValid(Pawn)) return;

	if (UPawnMovementComponent* MoveComp = Pawn->GetMovementComponent())
	{
		MoveComp->StopMovementImmediately();
	}
}

USDQ_NarrativeSubsystem* GetDialogueNarrativeSubsystem(const UWorld* World)
{
	if (!World) return nullptr;
	UGameInstance* GI = World->GetGameInstance();
	return GI ? GI->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
}
}

// ═══════════════════════════════════════════════════════════════════
// Dialogue Context Verification & One-Time Token Consumption (AUD-P0-01)
// ═══════════════════════════════════════════════════════════════════

int32 USDQ_PlayerQuestComponent::FindMatchingApprovedQuestActionIndex(
	ESDQ_ApprovedActionKind ExpectedKind,
	const USDQ_QuestAsset* QuestAsset,
	FGameplayTag RequestStageTag,
	ESDQ_QuestState ExpectedFinalState,
	bool bIsGlobalQuest) const
{
	if (!QuestAsset) return INDEX_NONE;

	for (int32 Index = 0; Index < ApprovedDialogueActions.Num(); ++Index)
	{
		const FInstancedStruct& ActionStruct = ApprovedDialogueActions[Index];
		if (ExpectedKind == ESDQ_ApprovedActionKind::StartQuest)
		{
			if (const FSDQ_Action_StartQuest* StartAction = ActionStruct.GetPtr<FSDQ_Action_StartQuest>())
			{
				if (StartAction->bIsGlobalQuest == bIsGlobalQuest &&
					AreQuestAssetsEquivalent(StartAction->QuestAsset, QuestAsset))
				{
					return Index;
				}
			}
		}
		else if (ExpectedKind == ESDQ_ApprovedActionKind::ChangeQuestStage)
		{
			if (const FSDQ_Action_ChangeQuestStage* ChangeAction = ActionStruct.GetPtr<FSDQ_Action_ChangeQuestStage>())
			{
				if (ChangeAction->bIsGlobalQuest == bIsGlobalQuest &&
					AreQuestAssetsEquivalent(ChangeAction->QuestAsset, QuestAsset) &&
					RequestStageTag.IsValid() &&
					ChangeAction->NewStageTag == RequestStageTag)
				{
					return Index;
				}
			}
		}
		else if (ExpectedKind == ESDQ_ApprovedActionKind::CompleteQuest)
		{
			// Never allow a StartQuest or non-terminal ChangeStage action to authorize CompleteQuest.
			if (const FSDQ_Action_ChangeQuestStage* ChangeAction = ActionStruct.GetPtr<FSDQ_Action_ChangeQuestStage>())
			{
				if (ChangeAction->bIsGlobalQuest == bIsGlobalQuest &&
					AreQuestAssetsEquivalent(ChangeAction->QuestAsset, QuestAsset))
				{
					if (const FSDQ_QuestStageDef* TargetStageDef = QuestAsset->Stages.Find(ChangeAction->NewStageTag))
					{
						if (TargetStageDef->QuestStateIfReachingThisStage == ExpectedFinalState &&
							(ExpectedFinalState == ESDQ_QuestState::Succeeded || ExpectedFinalState == ESDQ_QuestState::Failed))
						{
							return Index;
						}
					}
				}
			}
		}
	}

	return INDEX_NONE;
}

int32 USDQ_PlayerQuestComponent::FindMatchingApprovedRelationshipActionIndex(
	FGameplayTag NPCTag,
	int32 Amount,
	bool bIsSet) const
{
	if (!NPCTag.IsValid()) return INDEX_NONE;

	for (int32 Index = 0; Index < ApprovedDialogueActions.Num(); ++Index)
	{
		const FInstancedStruct& ActionStruct = ApprovedDialogueActions[Index];
		if (bIsSet)
		{
			if (const FSDQ_Action_SetRelationship* SetAction = ActionStruct.GetPtr<FSDQ_Action_SetRelationship>())
			{
				if (SetAction->GetResolvedNPCTag() == NPCTag && SetAction->NewValue == Amount) return Index;
			}
		}
		else
		{
			if (const FSDQ_Action_AddRelationship* AddAction = ActionStruct.GetPtr<FSDQ_Action_AddRelationship>())
			{
				if (AddAction->GetResolvedNPCTag() == NPCTag && AddAction->Amount == Amount) return Index;
			}
		}
	}

	return INDEX_NONE;
}

bool USDQ_PlayerQuestComponent::VerifyDialogueContextForQuestAction(
	USDQ_QuestAsset* QuestAsset,
	FGameplayTag RequestStageTag,
	bool bIsGlobalQuest,
	ESDQ_ApprovedActionKind ExpectedKind,
	ESDQ_QuestState ExpectedFinalState) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnforceDialogueContextForClientRPCs) return true;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	if (!IsValid(DialogueComp) || !ActiveDialogueSession.SessionGuid.IsValid() || !IsSessionInteractorValid(CurrentInteractor)) return false;

	return FindMatchingApprovedQuestActionIndex(
		ExpectedKind,
		QuestAsset,
		RequestStageTag,
		ExpectedFinalState,
		bIsGlobalQuest) != INDEX_NONE;
}

bool USDQ_PlayerQuestComponent::ConsumeDialogueContextForQuestAction(
	ESDQ_ApprovedActionKind ExpectedKind,
	USDQ_QuestAsset* QuestAsset,
	FGameplayTag RequestStageTag,
	ESDQ_QuestState ExpectedFinalState,
	bool bIsGlobalQuest)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnforceDialogueContextForClientRPCs) return true;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	if (!IsValid(DialogueComp) || !ActiveDialogueSession.SessionGuid.IsValid() || !IsSessionInteractorValid(CurrentInteractor)) return false;

	const int32 MatchedIndex = FindMatchingApprovedQuestActionIndex(
		ExpectedKind,
		QuestAsset,
		RequestStageTag,
		ExpectedFinalState,
		bIsGlobalQuest);
	if (MatchedIndex == INDEX_NONE) return false;

	ApprovedDialogueActions.RemoveAt(MatchedIndex);
	return true;
}

bool USDQ_PlayerQuestComponent::VerifyDialogueContextForRelationshipAction(FGameplayTag NPCTag, int32 Amount, bool bIsSet) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnforceDialogueContextForClientRPCs) return true;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	if (!IsValid(DialogueComp) || !ActiveDialogueSession.SessionGuid.IsValid() || !IsSessionInteractorValid(CurrentInteractor)) return false;

	return FindMatchingApprovedRelationshipActionIndex(NPCTag, Amount, bIsSet) != INDEX_NONE;
}

bool USDQ_PlayerQuestComponent::ConsumeDialogueContextForRelationshipAction(FGameplayTag NPCTag, int32 Amount, bool bIsSet)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnforceDialogueContextForClientRPCs) return true;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	if (!IsValid(DialogueComp) || !ActiveDialogueSession.SessionGuid.IsValid() || !IsSessionInteractorValid(CurrentInteractor)) return false;

	const int32 MatchedIndex = FindMatchingApprovedRelationshipActionIndex(NPCTag, Amount, bIsSet);
	if (MatchedIndex == INDEX_NONE) return false;

	ApprovedDialogueActions.RemoveAt(MatchedIndex);
	return true;
}

// ═══════════════════════════════════════════════════════════════════
// Dialogue Session Helpers
// ═══════════════════════════════════════════════════════════════════

AActor* USDQ_PlayerQuestComponent::GetActiveDialogueSpeaker() const
{
	if (USDQ_DialogueComponent* Comp = ActiveDialogueSession.DialogueComponent.Get()) return Comp->GetOwner();
	return nullptr;
}

bool USDQ_PlayerQuestComponent::IsSessionInteractorValid(AActor* Interactor) const
{
	if (!IsValid(Interactor) || !GetOwner()) return false;

	if (AActor* OwnerActor = GetOwner())
	{
		if (Interactor == OwnerActor) return true;
	}

	if (APlayerState* PlayerStateOwner = Cast<APlayerState>(GetOwner()))
	{
		if (Interactor == PlayerStateOwner->GetPawn() || Interactor == PlayerStateOwner->GetPlayerController()) return true;
		if (const APawn* Pawn = Cast<APawn>(Interactor))
		{
			if (Pawn->GetPlayerState() == PlayerStateOwner) return true;
			if (const AController* Controller = Pawn->GetController()) return Controller->GetPlayerState<APlayerState>() == PlayerStateOwner;
		}
		if (const AController* Controller = Cast<AController>(Interactor)) return Controller->GetPlayerState<APlayerState>() == PlayerStateOwner;
		return false;
	}

	if (APlayerController* PlayerControllerOwner = Cast<APlayerController>(GetOwner()))
	{
		if (Interactor == PlayerControllerOwner->GetPawn() || Interactor == PlayerControllerOwner->PlayerState) return true;
		if (const APawn* Pawn = Cast<APawn>(Interactor)) return Pawn->GetController() == PlayerControllerOwner;
		return false;
	}

	if (APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		if (Interactor == PawnOwner) return true;
		if (const AController* Controller = Cast<AController>(Interactor)) return PawnOwner->GetController() == Controller;
	}

	return false;
}

bool USDQ_PlayerQuestComponent::IsDialogueSessionInRange(const FSDQ_DialogueSession& Session, float ExtraSlack) const
{
	USDQ_DialogueComponent* DialogueComp = Session.DialogueComponent.Get();
	AActor* DialogueOwner = DialogueComp ? DialogueComp->GetOwner() : nullptr;
	AActor* Interactor = Session.Interactor.Get();
	if (!IsDialogueActorAlive(DialogueOwner) || !IsDialogueActorAlive(Interactor)) return false;

	FVector DialogueLocation;
	FVector InteractorLocation;
	if (!ResolveDialogueSessionLocation(DialogueOwner, DialogueLocation) ||
		!ResolveDialogueSessionLocation(Interactor, InteractorLocation))
	{
		return false;
	}

	const float BaseRange = (Session.BreakDistance > 0.f)
		? Session.BreakDistance
		: SDQ_DefaultMaxBlockingDialogueDistance;
	const float Range = FMath::Max(100.f, BaseRange + FMath::Max(0.f, ExtraSlack));
	return FVector::DistSquared(DialogueLocation, InteractorLocation) <= FMath::Square(Range);
}

AActor* USDQ_PlayerQuestComponent::ResolveClientDialogueInteractor() const
{
	if (APlayerController* PlayerControllerOwner = Cast<APlayerController>(GetOwner())) return PlayerControllerOwner->GetPawn() ? Cast<AActor>(PlayerControllerOwner->GetPawn()) : Cast<AActor>(PlayerControllerOwner);

	if (APlayerState* PlayerStateOwner = Cast<APlayerState>(GetOwner()))
	{
		if (APawn* Pawn = PlayerStateOwner->GetPawn()) return Pawn;
		if (APlayerController* PlayerController = PlayerStateOwner->GetPlayerController()) return PlayerController;
		return PlayerStateOwner;
	}

	return GetOwner();
}

bool USDQ_PlayerQuestComponent::IsDialogueSessionRequestValid(
	USDQ_DialogueComponent* DialogueComp,
	const FGuid& SessionGuid) const
{
	return IsValid(DialogueComp) && SessionGuid.IsValid() &&
		ActiveDialogueSession.SessionGuid == SessionGuid &&
		ActiveDialogueSession.DialogueComponent.Get() == DialogueComp &&
		IsValid(ActiveDialogueSession.DialogueAsset.Get()) &&
		IsSessionInteractorValid(ActiveDialogueSession.Interactor.Get());
}

bool USDQ_PlayerQuestComponent::ExecuteAuthoritativeDialoguePath(
	USDQ_DialogueComponent* DialogueComp,
	const FSDQ_ResolvedDialoguePath& Path)
{
	if (!IsValid(DialogueComp) || !GetOwner() || !GetOwner()->HasAuthority() || !ActiveDialogueSession.SessionGuid.IsValid()) return false;

	// Clear any stale approved tokens before & after executing authority actions so clients
	// cannot replay or escalate server-already-executed actions via Server_* RPCs (AUD-P0-01).
	ApprovedDialogueActions.Reset();

	const FSDQ_ActionBatchResult Result = DialogueComp->ExecuteResolvedDialoguePath(
		ActiveDialogueSession.DialogueAsset.Get(),
		ActiveDialogueSession.Interactor.Get(),
		Path,
		ESDQ_ActionExecutionDomain::Authority,
		ActiveDialogueSession.SessionGuid);

	ApprovedDialogueActions.Reset();

	if (!Result.bSucceeded)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("Authority dialogue action batch rejected without advancing: %s"),
			*Result.FailureReason.ToString());
		return false;
	}

	return true;
}

void USDQ_PlayerQuestComponent::MarkDialoguePlayedForSession(const FSDQ_ResolvedDialoguePath& Path)
{
	if (!Path.bMarkDialoguePlayed) return;

	USDQ_DialogueAsset* DialogueAsset = ActiveDialogueSession.DialogueAsset.Get();
	const FGuid DialogueGuid = DialogueAsset ? DialogueAsset->GetStableDialogueGuid() : FGuid();
	if (!DialogueAsset || !DialogueGuid.IsValid())
	{
		UE_LOG(LogSDQ, Warning, TEXT("Cannot mark dialogue played: stable dialogue GUID is invalid."));
		return;
	}

	bool bMarked = false;
	if (DialogueAsset->MemoryScope == ESDQ_DialogueMemoryScope::PerPlayer)
	{
		bMarked = MarkDialoguePlayed(DialogueGuid);
	}
	else if (UWorld* World = GetWorld())
	{
		AGameStateBase* GameState = World->GetGameState();
		USDQ_WorldQuestComponent* WorldQuestComponent = GameState
			? GameState->FindComponentByClass<USDQ_WorldQuestComponent>()
			: nullptr;
		bMarked = WorldQuestComponent && WorldQuestComponent->MarkDialoguePlayed(DialogueGuid);
	}

	if (!bMarked)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("Dialogue [%s] requested played-memory commit, but its %s memory store was unavailable."),
			*GetNameSafe(DialogueAsset),
			DialogueAsset->MemoryScope == ESDQ_DialogueMemoryScope::PerPlayer
				? TEXT("per-player")
				: TEXT("shared-world"));
	}
}

void USDQ_PlayerQuestComponent::ReportActiveDialogueInteractionOnce()
{
	if (ActiveDialogueSession.bInteractionReported) return;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	if (!IsValid(DialogueComp) || !DialogueComp->NPCTag.IsValid() ||
		!IsSessionInteractorValid(ActiveDialogueSession.Interactor.Get()))
	{
		return;
	}

	if (USDQ_NarrativeSubsystem* NarrativeSubsystem = GetDialogueNarrativeSubsystem(GetWorld()))
	{
		NarrativeSubsystem->BroadcastInteractNPC(GetOwner(), DialogueComp->NPCTag);
		ActiveDialogueSession.bInteractionReported = true;
	}
}

void USDQ_PlayerQuestComponent::ClearActiveDialogueSession()
{
	if (USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get())
	{
		// Release server exclusive lock without mutating DS/LS local presentation state (AUD-P0-08).
		DialogueComp->ClearExclusiveInteractor(ActiveDialogueSession.Interactor.Get());
		if (GetOwner() && GetOwner()->GetNetMode() == NM_Standalone)
		{
			DialogueComp->SetDialogueSessionState(nullptr, nullptr, NAME_None);
		}
	}
	ApprovedDialogueActions.Reset();
	ActiveDialogueSession = FSDQ_DialogueSession();
}

// ═══════════════════════════════════════════════════════════════════
// Authoritative Session Lifecycle API
// ═══════════════════════════════════════════════════════════════════

bool USDQ_PlayerQuestComponent::BeginAuthoritativeDialogueSession(USDQ_DialogueComponent* DialogueComp, AActor* Interactor)
{
	return BeginAuthoritativeDialogueSessionWithAsset(DialogueComp, Interactor, nullptr, true, true, false, false);
}

bool USDQ_PlayerQuestComponent::BeginAuthoritativeDialogueSessionWithAsset(
	USDQ_DialogueComponent* DialogueComp,
	AActor* Interactor,
	USDQ_DialogueAsset* ExplicitDialogueAsset,
	bool bEvaluateAssetConditions,
	bool bRegisterInAvailableDialogues,
	bool bSoftFocusOnClient,
	bool bStopTargetMovement)
{
	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableDialogueSystem) return false;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsValid(DialogueComp) || !IsDialogueActorAlive(Interactor)) return false;
	if (!IsSessionInteractorValid(Interactor)) return false;

	AActor* DialogueOwner = DialogueComp->GetOwner();
	if (!IsDialogueActorAlive(DialogueOwner) || !DialogueOwner->HasAuthority()) return false;

	// Verify spatial location and initial blocking range (AUD-P1-06).
	FVector DialogueLocation;
	FVector InteractorLocation;
	if (!ResolveDialogueSessionLocation(DialogueOwner, DialogueLocation) ||
		!ResolveDialogueSessionLocation(Interactor, InteractorLocation))
	{
		return false;
	}
	const float InitialDistance = FVector::Dist(DialogueLocation, InteractorLocation);
	const float RangeTolerance = FMath::Max(0.f, Config.ServerDialogueRangeTolerance);

	if (!ExplicitDialogueAsset)
	{
		if (USDQ_DialogueComponent* PreviousDialogueComp = ActiveDialogueSession.DialogueComponent.Get())
		{
			if (PreviousDialogueComp == DialogueComp &&
				ActiveDialogueSession.Interactor.Get() == Interactor &&
				ActiveDialogueSession.SessionGuid.IsValid())
			{
				return true;
			}

			EndActiveDialogueSession(false);
		}
	}

	USDQ_DialogueAsset* BestDialogue = nullptr;
	if (ExplicitDialogueAsset)
	{
		if (!IsValid(ExplicitDialogueAsset)) return false;
		if (!DialogueComp->CanPlayDialogueAsset(ExplicitDialogueAsset, Interactor, bEvaluateAssetConditions)) return false;
		BestDialogue = ExplicitDialogueAsset;
	}
	else
	{
		BestDialogue = DialogueComp->GetBestDialogue(Interactor);
	}
	if (!BestDialogue) return false;

	if (USDQ_NarrativeSubsystem* Subsystem = GetDialogueNarrativeSubsystem(GetWorld()))
	{
		Subsystem->RegisterDialogueAssetGuid(BestDialogue);
	}

	const ESDQ_DialoguePresentationMode EffectiveMode = Config.bEnableNonBlockingDialogue
		? BestDialogue->PresentationMode
		: ESDQ_DialoguePresentationMode::Blocking;

	// Enforce server-side maximum start distance for active Blocking dialogues (AUD-P1-06).
	if (!ExplicitDialogueAsset && EffectiveMode == ESDQ_DialoguePresentationMode::Blocking)
	{
		if (InitialDistance > SDQ_DefaultMaxBlockingDialogueDistance + RangeTolerance)
		{
			UE_LOG(LogSDQ, Warning,
				TEXT("PQC: Rejecting blocking dialogue start [%s] - distance %.1f exceeds max %.1f."),
				*BestDialogue->GetName(),
				InitialDistance,
				SDQ_DefaultMaxBlockingDialogueDistance + RangeTolerance);
			return false;
		}
	}

	// Check exclusive lock via decoupled API (AUD-P0-08).
	if (DialogueComp->bExclusiveSingleInteractor)
	{
		AActor* CurrentExclusive = DialogueComp->GetExclusiveInteractor();
		if (IsValid(CurrentExclusive) && CurrentExclusive != Interactor) return false;
	}

	FGuid StartNodeGuid;
	if (!DialogueComp->ResolveDialogueStartNode(BestDialogue, Interactor, StartNodeGuid)) return false;

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!DialogueComp->ResolveDialogueStartPath(BestDialogue, StartNodeGuid, Path, FailureReason))
	{
		UE_LOG(LogSDQ, Warning, TEXT("Dialogue start path rejected: %s"), *FailureReason.ToString());
		return false;
	}

	if (ExplicitDialogueAsset)
	{
		if (USDQ_DialogueComponent* PreviousDialogueComp = ActiveDialogueSession.DialogueComponent.Get())
		{
			if (PreviousDialogueComp == DialogueComp &&
				ActiveDialogueSession.DialogueAsset.Get() == BestDialogue &&
				ActiveDialogueSession.Interactor.Get() == Interactor &&
				ActiveDialogueSession.SessionGuid.IsValid())
			{
				return true;
			}

			EndActiveDialogueSession(false);
		}
	}

	if (DialogueComp->bExclusiveSingleInteractor)
	{
		DialogueComp->SetExclusiveInteractor(Interactor);
	}

	const FName StartNodeID = BestDialogue->ResolveNodeID(StartNodeGuid);
	const FGuid SessionGuid = FGuid::NewGuid();

	ActiveDialogueSession.DialogueComponent = DialogueComp;
	ActiveDialogueSession.DialogueAsset = BestDialogue;
	ActiveDialogueSession.CurrentNodeID = StartNodeID;
	ActiveDialogueSession.CurrentNodeGuid = StartNodeGuid;
	ActiveDialogueSession.Interactor = Interactor;
	ActiveDialogueSession.PresentationMode = EffectiveMode;
	ActiveDialogueSession.bPaused = false;
	ActiveDialogueSession.bInteractionReported = false;
	ActiveDialogueSession.bRegisterInAvailableDialogues = bRegisterInAvailableDialogues;
	ActiveDialogueSession.BreakDistance = (EffectiveMode == ESDQ_DialoguePresentationMode::NonBlocking)
		? FMath::Max(100.f, BestDialogue->NonBlockingBreakDistance * FMath::Max(0.1f, Config.GlobalNonBlockingDistanceScale))
		: FMath::Max(SDQ_DefaultMaxBlockingDialogueDistance, ExplicitDialogueAsset ? (InitialDistance + 150.f) : SDQ_DefaultMaxBlockingDialogueDistance);
	ActiveDialogueSession.SessionGuid = SessionGuid;

	// Never mutate DialogueComp local presentation slots on DS or remote LS clients (AUD-P0-08).
	if (GetOwner()->GetNetMode() == NM_Standalone)
	{
		DialogueComp->SetDialogueSessionState(Interactor, BestDialogue, StartNodeID, bRegisterInAvailableDialogues);
		DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
	}

	if (!ExecuteAuthoritativeDialoguePath(DialogueComp, Path))
	{
		ClearActiveDialogueSession();
		return false;
	}

	// Report interaction ONLY after authoritative path execution succeeds (AUD-P1-06).
	if (Path.bEndsDialogue) ReportActiveDialogueInteractionOnce();

	MarkDialoguePlayedForSession(Path);
	ActiveDialogueSession.CurrentNodeID = Path.PresentedNodeID;
	ActiveDialogueSession.CurrentNodeGuid = Path.PresentedNodeGuid;

	const bool bUsePassiveClientStart = (ExplicitDialogueAsset != nullptr) || !bRegisterInAvailableDialogues || bSoftFocusOnClient || bStopTargetMovement;
	if (GetOwner()->GetNetMode() != NM_Standalone)
	{
		if (bUsePassiveClientStart)
		{
			Client_StartPassiveDialogueSessionByGuid(
				DialogueComp,
				BestDialogue,
				BestDialogue->GetStableDialogueGuid(),
				StartNodeGuid,
				SessionGuid,
				bSoftFocusOnClient,
				bStopTargetMovement);
		}
		else
		{
			Client_StartDialogueSessionByGuid(DialogueComp, BestDialogue, StartNodeGuid, SessionGuid);
		}
	}
	else
	{
		DialogueComp->StartAuthoritativeDialogueSession(
			Interactor,
			BestDialogue,
			StartNodeGuid,
			SessionGuid,
			bRegisterInAvailableDialogues,
			true);
	}

	if (ActiveDialogueSession.SessionGuid == SessionGuid)
	{
		if (Path.bEndsDialogue)
		{
			ClearActiveDialogueSession();
		}
		else if (GetOwner()->GetNetMode() == NM_Standalone)
		{
			DialogueComp->SetDialogueSessionState(Interactor, BestDialogue, Path.PresentedNodeID, bRegisterInAvailableDialogues);
			DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
		}
	}

	if (GetOwner()->GetNetMode() == NM_Standalone && !Path.bEndsDialogue)
	{
		if (bStopTargetMovement) StopPawnMovementImmediately(Interactor);
		if (bSoftFocusOnClient) DialogueComp->RequestDialogueSoftFocus();
	}

	return true;
}

void USDQ_PlayerQuestComponent::EndActiveDialogueSession(bool bReportInteraction)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	if (!ActiveDialogueSession.SessionGuid.IsValid())
	{
		ClearActiveDialogueSession();
		return;
	}

	if (bReportInteraction) ReportActiveDialogueInteractionOnce();

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	const FGuid SessionGuid = ActiveDialogueSession.SessionGuid;

	if (GetOwner()->GetNetMode() != NM_Standalone)
	{
		if (IsValid(DialogueComp)) Client_EndDialogueSessionByGuid(DialogueComp, SessionGuid);
	}
	else if (IsValid(DialogueComp))
	{
		DialogueComp->EndDialogue();
	}

	ClearActiveDialogueSession();
}

bool USDQ_PlayerQuestComponent::TryResumePausedDialogueSession(USDQ_DialogueComponent* DialogueComp, AActor* Interactor)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
	if (!IsValid(DialogueComp) || !IsDialogueActorAlive(Interactor)) return false;
	if (!ActiveDialogueSession.SessionGuid.IsValid()) return false;
	if (ActiveDialogueSession.DialogueComponent.Get() != DialogueComp) return false;
	if (ActiveDialogueSession.Interactor.Get() != Interactor) return false;
	if (ActiveDialogueSession.PresentationMode != ESDQ_DialoguePresentationMode::NonBlocking) return false;
	if (!ActiveDialogueSession.bPaused) return false;

	const float Tolerance = FMath::Max(0.f, USDQ_DeveloperSettings::GetActiveConfig().ServerDialogueRangeTolerance);
	if (!IsDialogueSessionInRange(ActiveDialogueSession, Tolerance)) return false;

	ActiveDialogueSession.bPaused = false;
	if (GetOwner()->GetNetMode() != NM_Standalone)
	{
		Client_ResumeDialogueSessionByGuid(DialogueComp, ActiveDialogueSession.SessionGuid);
	}
	else
	{
		DialogueComp->ResumeDialogue();
	}
	return true;
}

// ═══════════════════════════════════════════════════════════════════
// Dialogue State Sync Server RPCs (WithValidation)
// ═══════════════════════════════════════════════════════════════════

bool USDQ_PlayerQuestComponent::Server_ReportNPCInteractionByGuid_Validate(FGameplayTag NPCTag, FGuid SessionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_ReportNPCInteractionByGuid_Implementation(
	FGameplayTag NPCTag,
	FGuid SessionGuid)
{
	// Strictly require a valid SessionGuid (AUD-P1-06).
	if (!NPCTag.IsValid() || !SessionGuid.IsValid()) return;

	USDQ_DialogueComponent* DialogueComp = ActiveDialogueSession.DialogueComponent.Get();
	if (!IsDialogueSessionRequestValid(DialogueComp, SessionGuid) || DialogueComp->NPCTag != NPCTag) return;

	ReportActiveDialogueInteractionOnce();
}

bool USDQ_PlayerQuestComponent::Server_NotifyStartDialogueByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifyStartDialogueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	// Strictly require a valid SessionGuid (AUD-P1-06).
	if (!SessionGuid.IsValid() || !IsDialogueSessionRequestValid(DialogueComp, SessionGuid)) return;

	ActiveDialogueSession.bPaused = false;
	if (GetOwner() && GetOwner()->GetNetMode() == NM_Standalone)
	{
		DialogueComp->SetDialogueSessionState(
			ActiveDialogueSession.Interactor.Get(),
			ActiveDialogueSession.DialogueAsset.Get(),
			ActiveDialogueSession.CurrentNodeID,
			ActiveDialogueSession.bRegisterInAvailableDialogues);
		DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
	}
}

bool USDQ_PlayerQuestComponent::Server_NotifySelectOptionByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid ExpectedSourceNodeGuid,
	FGuid OptionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifySelectOptionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid ExpectedSourceNodeGuid,
	FGuid OptionGuid)
{
	if (!IsDialogueSessionRequestValid(DialogueComp, SessionGuid) ||
		!ExpectedSourceNodeGuid.IsValid() ||
		ExpectedSourceNodeGuid != ActiveDialogueSession.CurrentNodeGuid ||
		!OptionGuid.IsValid() || ActiveDialogueSession.bPaused)
	{
		return;
	}

	const float RangeTolerance = FMath::Max(0.f, USDQ_DeveloperSettings::GetActiveConfig().ServerDialogueRangeTolerance);
	if (!IsDialogueSessionInRange(ActiveDialogueSession, RangeTolerance))
	{
		if (ActiveDialogueSession.PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking)
		{
			ActiveDialogueSession.bPaused = true;
			if (GetOwner()->GetNetMode() != NM_Standalone) Client_PauseDialogueSessionByGuid(DialogueComp, SessionGuid);
			else DialogueComp->ApplyAuthoritativeDialoguePause(SessionGuid);
		}
		else
		{
			EndActiveDialogueSession(false);
		}
		return;
	}

	USDQ_DialogueAsset* CurrentDialogue = ActiveDialogueSession.DialogueAsset.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	if (!IsValid(CurrentInteractor)) CurrentInteractor = ResolveClientDialogueInteractor();

	TArray<FGuid> VisibleOptionGuids;
	DialogueComp->GetVisibleOptionGuidsForNode(
		CurrentDialogue,
		ActiveDialogueSession.CurrentNodeGuid,
		CurrentInteractor,
		VisibleOptionGuids);
	if (!VisibleOptionGuids.Contains(OptionGuid)) return;

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!DialogueComp->ResolveDialogueOptionPath(
		CurrentDialogue,
		ActiveDialogueSession.CurrentNodeGuid,
		OptionGuid,
		CurrentInteractor,
		Path,
		FailureReason))
	{
		return;
	}

	if (!ExecuteAuthoritativeDialoguePath(DialogueComp, Path)) return;

	if (Path.bEndsDialogue) ReportActiveDialogueInteractionOnce();

	MarkDialoguePlayedForSession(Path);
	if (Path.bTrackOptionReadState) MarkOptionRead(OptionGuid);

	ActiveDialogueSession.CurrentNodeID = Path.PresentedNodeID;
	ActiveDialogueSession.CurrentNodeGuid = Path.PresentedNodeGuid;

	if (GetOwner()->GetNetMode() != NM_Standalone)
	{
		Client_AcceptDialogueOptionByGuid(DialogueComp, SessionGuid, OptionGuid, Path.PresentedNodeGuid);
	}
	else
	{
		DialogueComp->ApplyAuthoritativeDialogueOption(SessionGuid, OptionGuid, Path.PresentedNodeGuid);
	}

	if (ActiveDialogueSession.SessionGuid == SessionGuid)
	{
		if (Path.bEndsDialogue)
		{
			ClearActiveDialogueSession();
		}
		else if (GetOwner()->GetNetMode() == NM_Standalone)
		{
			DialogueComp->SetDialogueSessionState(
				CurrentInteractor,
				CurrentDialogue,
				Path.PresentedNodeID,
				ActiveDialogueSession.bRegisterInAvailableDialogues);
			DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
		}
	}
}

bool USDQ_PlayerQuestComponent::Server_NotifyContinueDialogueByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid ExpectedSourceNodeGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifyContinueDialogueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid ExpectedSourceNodeGuid)
{
	if (!IsDialogueSessionRequestValid(DialogueComp, SessionGuid) ||
		!ExpectedSourceNodeGuid.IsValid() ||
		ExpectedSourceNodeGuid != ActiveDialogueSession.CurrentNodeGuid ||
		ActiveDialogueSession.bPaused)
	{
		return;
	}

	const float RangeTolerance = FMath::Max(0.f, USDQ_DeveloperSettings::GetActiveConfig().ServerDialogueRangeTolerance);
	if (!IsDialogueSessionInRange(ActiveDialogueSession, RangeTolerance))
	{
		if (ActiveDialogueSession.PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking)
		{
			ActiveDialogueSession.bPaused = true;
			if (GetOwner()->GetNetMode() != NM_Standalone) Client_PauseDialogueSessionByGuid(DialogueComp, SessionGuid);
			else DialogueComp->ApplyAuthoritativeDialoguePause(SessionGuid);
		}
		else
		{
			EndActiveDialogueSession(false);
		}
		return;
	}

	USDQ_DialogueAsset* CurrentDialogue = ActiveDialogueSession.DialogueAsset.Get();
	AActor* CurrentInteractor = ActiveDialogueSession.Interactor.Get();
	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!DialogueComp->ResolveDialogueContinuePath(
		CurrentDialogue,
		ActiveDialogueSession.CurrentNodeGuid,
		CurrentInteractor,
		Path,
		FailureReason))
	{
		return;
	}

	if (!ExecuteAuthoritativeDialoguePath(DialogueComp, Path)) return;

	MarkDialoguePlayedForSession(Path);
	ActiveDialogueSession.CurrentNodeID = Path.PresentedNodeID;
	ActiveDialogueSession.CurrentNodeGuid = Path.PresentedNodeGuid;
	if (Path.bEndsDialogue) ReportActiveDialogueInteractionOnce();

	if (GetOwner()->GetNetMode() != NM_Standalone)
	{
		Client_AcceptDialogueContinueByGuid(DialogueComp, SessionGuid, Path.PresentedNodeGuid);
	}
	else
	{
		DialogueComp->ApplyAuthoritativeDialogueContinue(SessionGuid, Path.PresentedNodeGuid);
	}

	if (ActiveDialogueSession.SessionGuid == SessionGuid)
	{
		if (Path.bEndsDialogue)
		{
			ClearActiveDialogueSession();
		}
		else if (GetOwner()->GetNetMode() == NM_Standalone)
		{
			DialogueComp->SetDialogueSessionState(
				CurrentInteractor,
				CurrentDialogue,
				Path.PresentedNodeID,
				ActiveDialogueSession.bRegisterInAvailableDialogues);
			DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
		}
	}
}

bool USDQ_PlayerQuestComponent::Server_NotifyPauseDialogueByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifyPauseDialogueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	if (!IsDialogueSessionRequestValid(DialogueComp, SessionGuid) ||
		ActiveDialogueSession.PresentationMode != ESDQ_DialoguePresentationMode::NonBlocking)
	{
		return;
	}
	ActiveDialogueSession.bPaused = true;
}

bool USDQ_PlayerQuestComponent::Server_NotifyResumeDialogueByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifyResumeDialogueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	if (!IsDialogueSessionRequestValid(DialogueComp, SessionGuid) ||
		ActiveDialogueSession.PresentationMode != ESDQ_DialoguePresentationMode::NonBlocking)
	{
		return;
	}

	if (!IsDialogueSessionInRange(ActiveDialogueSession))
	{
		if (GetOwner()->GetNetMode() != NM_Standalone) Client_PauseDialogueSessionByGuid(DialogueComp, SessionGuid);
		return;
	}

	ActiveDialogueSession.bPaused = false;
	if (GetOwner() && GetOwner()->GetNetMode() == NM_Standalone)
	{
		DialogueComp->SetDialogueSessionState(
			ActiveDialogueSession.Interactor.Get(),
			ActiveDialogueSession.DialogueAsset.Get(),
			ActiveDialogueSession.CurrentNodeID,
			ActiveDialogueSession.bRegisterInAvailableDialogues);
		DialogueComp->SetCurrentDialogueSessionGuid(SessionGuid);
	}
}

bool USDQ_PlayerQuestComponent::Server_NotifyEndDialogueByGuid_Validate(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_NotifyEndDialogueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	// Strictly require valid SessionGuid and do NOT auto-report NPC interaction on early client cancel (AUD-P1-06).
	if (!IsValid(DialogueComp) || !SessionGuid.IsValid()) return;
	if (ActiveDialogueSession.DialogueComponent.Get() != DialogueComp ||
		ActiveDialogueSession.SessionGuid != SessionGuid)
	{
		return;
	}

	ClearActiveDialogueSession();
}

// ═══════════════════════════════════════════════════════════════════
// Dialogue Client RPCs
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::Client_StartDialogueSessionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	USDQ_DialogueAsset* DialogueAsset,
	FGuid StartNodeGuid,
	FGuid SessionGuid)
{
	if (!IsValid(DialogueComp) || !SessionGuid.IsValid()) return;

	if (!IsValid(DialogueAsset))
	{
		if (StartNodeGuid.IsValid())
		{
			if (USDQ_DialogueAsset* Current = DialogueComp->GetCurrentDialogue())
			{
				if (Current->FindNodeByGuid(StartNodeGuid)) DialogueAsset = Current;
			}
			if (!IsValid(DialogueAsset))
			{
				for (USDQ_DialogueAsset* Cand : DialogueComp->AvailableDialogues)
				{
					if (IsValid(Cand) && Cand->FindNodeByGuid(StartNodeGuid))
					{
						DialogueAsset = Cand;
						break;
					}
				}
			}
			if (!IsValid(DialogueAsset))
			{
				for (TObjectIterator<USDQ_DialogueAsset> It; It; ++It)
				{
					if (IsValid(*It) && It->FindNodeByGuid(StartNodeGuid))
					{
						DialogueAsset = *It;
						break;
					}
				}
			}
		}

		if (!IsValid(DialogueAsset))
		{
			DialogueAsset = DialogueComp->GetCurrentDialogue();
			if (!IsValid(DialogueAsset) && DialogueComp->AvailableDialogues.Num() > 0)
			{
				DialogueAsset = DialogueComp->AvailableDialogues[0];
			}
		}
	}

	if (!IsValid(DialogueAsset)) return;

	if (USDQ_NarrativeSubsystem* Subsystem = GetDialogueNarrativeSubsystem(GetWorld()))
	{
		Subsystem->RegisterDialogueAssetGuid(DialogueAsset);
	}

	if (!StartNodeGuid.IsValid() || DialogueAsset->FindNodeByGuid(StartNodeGuid) == nullptr)
	{
		const FGuid ResolvedStart = DialogueAsset->ResolveNodeGuid(DialogueAsset->StartNodeID);
		if (ResolvedStart.IsValid())
		{
			StartNodeGuid = ResolvedStart;
		}
		else
		{
			for (const TPair<FName, FSDQ_DialogueNode>& Pair : DialogueAsset->GraphNodes)
			{
				if (Pair.Value.NodeGuid.IsValid())
				{
					StartNodeGuid = Pair.Value.NodeGuid;
					break;
				}
			}
		}
	}

	if (!StartNodeGuid.IsValid()) return;

	const FGuid ExistingSessionGuid = DialogueComp->GetCurrentDialogueSessionGuid();
	if (ExistingSessionGuid.IsValid() && ExistingSessionGuid != SessionGuid)
	{
		DialogueComp->EndDialogue();
	}

	if (AActor* Interactor = ResolveClientDialogueInteractor())
	{
		DialogueComp->StartAuthoritativeDialogueSession(
			Interactor,
			DialogueAsset,
			StartNodeGuid,
			SessionGuid,
			true,
			true);
	}
}

void USDQ_PlayerQuestComponent::Client_StartPassiveDialogueSessionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	USDQ_DialogueAsset* DialogueAsset,
	FGuid DialogueAssetGuid,
	FGuid StartNodeGuid,
	FGuid SessionGuid,
	bool bSoftFocusSpeaker,
	bool bStopTargetMovement)
{
	if (!IsValid(DialogueComp) || !SessionGuid.IsValid()) return;

	auto MatchesAssetIdentity = [&DialogueAssetGuid, &StartNodeGuid](const USDQ_DialogueAsset* Cand) -> bool
	{
		if (!IsValid(Cand)) return false;
		if (DialogueAssetGuid.IsValid() && Cand->GetStableDialogueGuid() == DialogueAssetGuid) return true;
		if (StartNodeGuid.IsValid() && Cand->FindNodeByGuid(StartNodeGuid) != nullptr) return true;
		return false;
	};

	USDQ_NarrativeSubsystem* Subsystem = GetDialogueNarrativeSubsystem(GetWorld());
	if (!IsValid(DialogueAsset) && Subsystem && DialogueAssetGuid.IsValid())
	{
		DialogueAsset = Subsystem->FindCachedDialogueAssetByGuid(DialogueAssetGuid);
	}

	if (!IsValid(DialogueAsset))
	{
		if (AActor* OwnerActor = DialogueComp->GetOwner())
		{
			if (USDQ_PassiveDialogueComponent* PassiveComp = OwnerActor->FindComponentByClass<USDQ_PassiveDialogueComponent>())
			{
				for (USDQ_DialogueAsset* Cand : PassiveComp->PassiveDialogues)
				{
					if (MatchesAssetIdentity(Cand))
					{
						DialogueAsset = Cand;
						break;
					}
				}
			}
		}

		if (!IsValid(DialogueAsset))
		{
			for (USDQ_DialogueAsset* Cand : DialogueComp->AvailableDialogues)
			{
				if (MatchesAssetIdentity(Cand))
				{
					DialogueAsset = Cand;
					break;
				}
			}
		}

		if (!IsValid(DialogueAsset))
		{
			for (TObjectIterator<USDQ_DialogueAsset> It; It; ++It)
			{
				if (MatchesAssetIdentity(*It))
				{
					DialogueAsset = *It;
					break;
				}
			}
		}
	}

	if (!IsValid(DialogueAsset)) return;
	if (Subsystem) Subsystem->RegisterDialogueAssetGuid(DialogueAsset);

	if (!StartNodeGuid.IsValid() || DialogueAsset->FindNodeByGuid(StartNodeGuid) == nullptr)
	{
		const FGuid ResolvedStart = DialogueAsset->ResolveNodeGuid(DialogueAsset->StartNodeID);
		if (ResolvedStart.IsValid())
		{
			StartNodeGuid = ResolvedStart;
		}
		else
		{
			for (const TPair<FName, FSDQ_DialogueNode>& Pair : DialogueAsset->GraphNodes)
			{
				if (Pair.Value.NodeGuid.IsValid())
				{
					StartNodeGuid = Pair.Value.NodeGuid;
					break;
				}
			}
		}
	}

	if (!StartNodeGuid.IsValid()) return;

	const FGuid ExistingSessionGuid = DialogueComp->GetCurrentDialogueSessionGuid();
	if ((ExistingSessionGuid.IsValid() || DialogueComp->HasActiveDialogue()) && ExistingSessionGuid != SessionGuid)
	{
		DialogueComp->EndDialogue();
	}

	if (AActor* Interactor = ResolveClientDialogueInteractor())
	{
		if (bStopTargetMovement) StopPawnMovementImmediately(Interactor);

		DialogueComp->StartAuthoritativeDialogueSession(
			Interactor,
			DialogueAsset,
			StartNodeGuid,
			SessionGuid,
			false,
			true);

		if (bSoftFocusSpeaker) DialogueComp->RequestDialogueSoftFocus();
	}
}

void USDQ_PlayerQuestComponent::Client_PauseDialogueSessionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	if (IsValid(DialogueComp) && SessionGuid.IsValid() &&
		DialogueComp->GetCurrentDialogueSessionGuid() == SessionGuid &&
		DialogueComp->IsCurrentDialogueNonBlocking() &&
		!DialogueComp->IsDialoguePaused())
	{
		DialogueComp->ApplyAuthoritativeDialoguePause(SessionGuid);
	}
}

void USDQ_PlayerQuestComponent::Client_ResumeDialogueSessionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	if (IsValid(DialogueComp) && SessionGuid.IsValid() &&
		DialogueComp->GetCurrentDialogueSessionGuid() == SessionGuid &&
		DialogueComp->IsCurrentDialogueNonBlocking() &&
		DialogueComp->IsDialoguePaused())
	{
		DialogueComp->ResumeDialogue();
	}
}

void USDQ_PlayerQuestComponent::Client_EndDialogueSessionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid)
{
	if (IsValid(DialogueComp) && SessionGuid.IsValid() &&
		DialogueComp->GetCurrentDialogueSessionGuid() == SessionGuid)
	{
		DialogueComp->EndDialogue();
	}
}

void USDQ_PlayerQuestComponent::Client_AcceptDialogueOptionByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid OptionGuid,
	FGuid PresentedNodeGuid)
{
	if (IsValid(DialogueComp) && SessionGuid.IsValid() && OptionGuid.IsValid() &&
		DialogueComp->GetCurrentDialogueSessionGuid() == SessionGuid &&
		!DialogueComp->IsDialoguePaused())
	{
		DialogueComp->ApplyAuthoritativeDialogueOption(SessionGuid, OptionGuid, PresentedNodeGuid);
	}
}

void USDQ_PlayerQuestComponent::Client_AcceptDialogueContinueByGuid_Implementation(
	USDQ_DialogueComponent* DialogueComp,
	FGuid SessionGuid,
	FGuid PresentedNodeGuid)
{
	if (IsValid(DialogueComp) && SessionGuid.IsValid() &&
		DialogueComp->GetCurrentDialogueSessionGuid() == SessionGuid &&
		!DialogueComp->IsDialoguePaused())
	{
		DialogueComp->ApplyAuthoritativeDialogueContinue(SessionGuid, PresentedNodeGuid);
	}
}
