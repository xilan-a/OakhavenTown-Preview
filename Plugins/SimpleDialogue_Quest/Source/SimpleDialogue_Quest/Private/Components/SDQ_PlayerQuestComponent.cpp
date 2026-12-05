// Copyright @Xilan

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/Submodules/SDQ_NarrativeBlackboardHelper.h"
#include "Components/Submodules/SDQ_QuestRuntimeEngine.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Net/UnrealNetwork.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Solvers/SDQ_QuestStateSolvers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"

namespace
{
using SDQ::QuestStateSolvers::AreQuestAssetsEquivalent;

constexpr int32 SDQ_MaxRelationshipRpcAbsValue = 1000000;
constexpr double SDQ_ServerRpcRateWindowSeconds = 1.0;
constexpr int32 SDQ_MaxServerRpcsPerWindow = 64;

bool ExecuteStageEnterActionsPlayer(
	const FSDQ_QuestStageDef* StageDef,
	USDQ_PlayerQuestComponent* QuestComponent,
	USDQ_QuestAsset* QuestAsset)
{
	if (!StageDef || StageDef->OnEnterActions.IsEmpty()) return true;
	if (!QuestComponent || !QuestComponent->GetOwner() || !QuestComponent->GetOwner()->HasAuthority()) return false;

	FSDQ_NarrativeExecutionContext Context;
	Context.QuestAsset = QuestAsset;
	Context.PlayerQuestComponent = QuestComponent;
	Context.QuestScope = ESDQ_QuestScope::Personal;
	Context.bAuthority = true;

	AActor* Owner = QuestComponent->GetOwner();
	if (APlayerState* PlayerState = Cast<APlayerState>(Owner))
	{
		Context.PlayerState = PlayerState;
		Context.PlayerController = Cast<APlayerController>(PlayerState->GetOwner());
		Context.Interactor = PlayerState->GetPawn();
	}
	else if (APlayerController* PlayerController = Cast<APlayerController>(Owner))
	{
		Context.PlayerController = PlayerController;
		Context.PlayerState = PlayerController->PlayerState;
		Context.Interactor = PlayerController->GetPawn()
			? static_cast<AActor*>(PlayerController->GetPawn())
			: static_cast<AActor*>(PlayerController);
	}
	else if (APawn* Pawn = Cast<APawn>(Owner))
	{
		Context.Interactor = Pawn;
		Context.PlayerState = Pawn->GetPlayerState();
		Context.PlayerController = Cast<APlayerController>(Pawn->GetController());
	}
	else
	{
		Context.Interactor = Owner;
	}

	const FSDQ_ActionBatchResult Result = SDQ_ExecuteActionBatch(
		StageDef->OnEnterActions,
		Context,
		ESDQ_ActionExecutionDomain::Authority);
	if (!Result.bSucceeded)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("PQC stage OnEnter action batch aborted for quest [%s]: %s"),
			QuestAsset ? *QuestAsset->GetName() : TEXT("None"),
			*Result.FailureReason.ToString());
		return false;
	}
	if (Result.SkippedCount > 0)
	{
		UE_LOG(LogSDQ, Verbose,
			TEXT("PQC stage OnEnter action batch skipped %d action(s) for quest [%s]."),
			Result.SkippedCount,
			QuestAsset ? *QuestAsset->GetName() : TEXT("None"));
	}
	return true;
}

bool IsActorOwnedByComponent(AActor* Candidate, UActorComponent* Component)
{
	if (!IsValid(Candidate) || !Component || !Component->GetOwner()) return false;
	AActor* CompOwner = Component->GetOwner();
	if (Candidate == CompOwner) return true;

	if (APawn* CandidatePawn = Cast<APawn>(Candidate))
	{
		if (CandidatePawn->GetPlayerState() == CompOwner || CandidatePawn->GetController() == CompOwner) return true;
	}
	if (APawn* OwnerPawn = Cast<APawn>(CompOwner))
	{
		if (Candidate == OwnerPawn->GetPlayerState() || Candidate == OwnerPawn->GetController()) return true;
	}
	if (APlayerState* PS = Cast<APlayerState>(CompOwner))
	{
		if (Candidate == PS->GetPawn() || Candidate == PS->GetPlayerController()) return true;
	}
	if (APlayerController* PC = Cast<APlayerController>(CompOwner))
	{
		if (Candidate == PC->GetPawn() || Candidate == PC->PlayerState) return true;
	}
	return false;
}

void BroadcastRelationshipDiff(
	const TArray<FSDQ_RelationshipEntry>& Current,
	TArray<FSDQ_RelationshipEntry>& LastSynced,
	FSDQOnPlayerRelationshipChanged& OnChanged)
{
	for (const FSDQ_RelationshipEntry& NewEntry : Current)
	{
		const FSDQ_RelationshipEntry* OldEntry = LastSynced.FindByPredicate(
			[&NewEntry](const FSDQ_RelationshipEntry& E) { return E.NPCTag == NewEntry.NPCTag; });
		const int32 OldVal = OldEntry ? OldEntry->Value : 0;
		if (!OldEntry || OldVal != NewEntry.Value)
		{
			OnChanged.Broadcast(NewEntry.NPCTag, OldVal, NewEntry.Value);
		}
	}
	for (const FSDQ_RelationshipEntry& OldEntry : LastSynced)
	{
		const FSDQ_RelationshipEntry* NewEntry = Current.FindByPredicate(
			[&OldEntry](const FSDQ_RelationshipEntry& E) { return E.NPCTag == OldEntry.NPCTag; });
		if (!NewEntry && OldEntry.Value != 0)
		{
			OnChanged.Broadcast(OldEntry.NPCTag, OldEntry.Value, 0);
		}
	}
	LastSynced = Current;
}
}

// ═══════════════════════════════════════════════════════════════════
// Lifecycle
// ═══════════════════════════════════════════════════════════════════

USDQ_PlayerQuestComponent::USDQ_PlayerQuestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	ActivePersonalQuests.OwningPlayerComponent = this;
}

void USDQ_PlayerQuestComponent::OnRegister()
{
	Super::OnRegister();
	ActivePersonalQuests.OwningPlayerComponent = this;
}

void USDQ_PlayerQuestComponent::BeginPlay()
{
	Super::BeginPlay();
	ActivePersonalQuests.OwningPlayerComponent = this;

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ActivePersonalQuests.MarkArrayDirty();
		EnsureSubsystemBindings();
	}
	else
	{
		SyncAllReplicatedQuestsOnClientBeginPlay();
	}
	RefreshStageDeadlineTimer();
}

void USDQ_PlayerQuestComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindSubsystemDelegates();

	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	}
	ClearActiveDialogueSession();
	Super::EndPlay(EndPlayReason);
}

void USDQ_PlayerQuestComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, ActivePersonalQuests, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, CompletedPersonalQuests, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, TrackedQuest, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, TrackedQuestGuid, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, TrackedDynamicQuestGuid, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, NPCRelationships, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, PlayedDialogueGuids, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, NarrativeFlags, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, NarrativeInts, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(USDQ_PlayerQuestComponent, ReadOptionGuids, COND_OwnerOnly);
}

void USDQ_PlayerQuestComponent::EnsureSubsystemBindings()
{
	if (bSubsystemDelegatesBound || !GetOwner() || !GetOwner()->HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->OnNarrativeGameplayEvent.RemoveDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemGameplayEvent);
				Subsystem->OnNarrativeGameplayEvent.AddDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemGameplayEvent);
				Subsystem->OnReachLocation.RemoveDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemLocationReached);
				Subsystem->OnReachLocation.AddDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemLocationReached);
				bSubsystemDelegatesBound = true;
			}
		}
	}
}

void USDQ_PlayerQuestComponent::UnbindSubsystemDelegates()
{
	if (!bSubsystemDelegatesBound) return;
	bSubsystemDelegatesBound = false;

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->OnNarrativeGameplayEvent.RemoveDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemGameplayEvent);
				Subsystem->OnReachLocation.RemoveDynamic(this, &USDQ_PlayerQuestComponent::HandleSubsystemLocationReached);
			}
		}
	}
}

void USDQ_PlayerQuestComponent::SyncAllReplicatedQuestsOnClientBeginPlay()
{
	TArray<FSoftObjectPath> PathsToLoad;
	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld()))
		{
			Entry.CachedQuestAsset = Loaded;
			HandleReplicatedQuestAddOrChange(Entry);
		}
		else if (!Entry.QuestAsset.IsNull())
		{
			PathsToLoad.AddUnique(Entry.QuestAsset.ToSoftObjectPath());
		}
	}

	if (TrackedQuestGuid.IsValid() && !TrackedQuest) ResolveTrackedQuestFromGuid();

	if (PathsToLoad.IsEmpty()) return;

	const TWeakObjectPtr<USDQ_PlayerQuestComponent> WeakThis(this);
	FStreamableManager& Manager = UAssetManager::GetStreamableManager();
	Manager.RequestAsyncLoad(
		PathsToLoad,
		FStreamableDelegate::CreateLambda([WeakThis]()
		{
			USDQ_PlayerQuestComponent* Self = WeakThis.Get();
			if (!Self) return;
			for (FSDQ_QuestStateEntry& Entry : Self->ActivePersonalQuests.Items)
			{
				if (USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(Self->GetWorld()))
				{
					Entry.CachedQuestAsset = Loaded;
					Self->HandleReplicatedQuestAddOrChange(Entry);
				}
			}
		}));
}

bool USDQ_PlayerQuestComponent::CheckServerRpcRateLimit()
{
	if (!GetOwner() || GetOwner()->GetNetMode() == NM_Standalone) return true;

	const double Now = FPlatformTime::Seconds();
	if (ServerRpcWindowStartTime <= 0.0 || (Now - ServerRpcWindowStartTime) >= SDQ_ServerRpcRateWindowSeconds)
	{
		ServerRpcWindowStartTime = Now;
		ServerRpcCountInWindow = 1;
		return true;
	}

	++ServerRpcCountInWindow;
	if (ServerRpcCountInWindow > SDQ_MaxServerRpcsPerWindow)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("PQC: Server RPC rate limit exceeded for [%s] (%d calls in %.2fs)."),
			*GetNameSafe(GetOwner()),
			ServerRpcCountInWindow,
			Now - ServerRpcWindowStartTime);
		return false;
	}
	return true;
}

// ═══════════════════════════════════════════════════════════════════
// Helpers & SeamlessTravel State Copy
// ═══════════════════════════════════════════════════════════════════

FSDQ_QuestStateEntry* USDQ_PlayerQuestComponent::GetActiveQuestEntry(const USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset) return nullptr;
	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return &Entry;
	}
	return nullptr;
}

bool USDQ_PlayerQuestComponent::HasCompletedQuest(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return false;
	for (const FSDQ_CompletedQuest& CQ : CompletedPersonalQuests)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid)) return true;
	}
	return false;
}

bool USDQ_PlayerQuestComponent::OwnsActiveObjective(const USDQ_QuestObjective* Objective) const
{
	if (!Objective) return false;
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (Entry.ActiveObjectives.Contains(Objective)) return true;
	}
	return false;
}

void USDQ_PlayerQuestComponent::ClearAllActiveQuests()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}
	ActivePersonalQuests.Items.Empty();
	ActivePersonalQuests.MarkArrayDirty();

	const bool bHadTracked = (TrackedQuest != nullptr || TrackedQuestGuid.IsValid());
	TrackedQuest = nullptr;
	TrackedQuestGuid.Invalidate();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	}
	GetOwner()->ForceNetUpdate();
	if (bHadTracked) OnTrackedQuestChanged.Broadcast(nullptr);
	OnQuestUpdated.Broadcast(nullptr);
}

void USDQ_PlayerQuestComponent::CopyPersistentStateFrom(const USDQ_PlayerQuestComponent* Source)
{
	if (!Source || Source == this) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	// Restore blackboards, memory, and relationships BEFORE quests so EvaluateAllTransitions sees full state.
	SetAllRelationships(Source->GetAllRelationships());
	RestorePlayedDialogueGuids(Source->GetPlayedDialogueGuids());
	RestoreNarrativeFlags(Source->GetNarrativeFlags());
	RestoreNarrativeInts(Source->GetNarrativeInts());
	RestoreReadOptionGuids(Source->GetReadOptionGuids());

	TArray<FSDQ_QuestStateEntry> CapturedActive;
	TArray<FSDQ_CompletedQuest> CapturedCompleted;
	Source->CaptureQuestSaveData(CapturedActive, CapturedCompleted);
	RestoreQuestSaveData(CapturedActive, CapturedCompleted);

	if (Source->TrackedQuestGuid.IsValid())
	{
		TrackedQuestGuid = Source->TrackedQuestGuid;
		ResolveTrackedQuestFromGuid();
	}
	else if (Source->TrackedQuest)
	{
		SetTrackedQuest(Source->TrackedQuest);
	}
	if (Source->TrackedDynamicQuestGuid.IsValid())
	{
		RestoreTrackedDynamicQuestGuid(Source->TrackedDynamicQuestGuid);
	}
	GetOwner()->ForceNetUpdate();
}

// ═══════════════════════════════════════════════════════════════════
// Public API — auto-routes to Server RPC on clients
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::StartQuest(USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset || !GetOwner() || !USDQ_DeveloperSettings::GetActiveConfig().bEnablePersonalQuests) return;

	if (!GetOwner()->HasAuthority())
	{
		Server_StartPersonalQuest(QuestAsset);
		return;
	}
	Internal_StartQuest(QuestAsset);
}

void USDQ_PlayerQuestComponent::ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	if (!QuestAsset || !GetOwner()) return;

	if (!GetOwner()->HasAuthority())
	{
		Server_ChangePersonalStage(QuestAsset, NewStageTag);
		return;
	}
	Internal_ChangeStage(QuestAsset, NewStageTag);
}

void USDQ_PlayerQuestComponent::CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState)
{
	if (!QuestAsset || !GetOwner()) return;

	if (!GetOwner()->HasAuthority())
	{
		Server_CompletePersonalQuest(QuestAsset, FinalState);
		return;
	}
	Internal_CompleteQuest(QuestAsset, FinalState);
}

void USDQ_PlayerQuestComponent::FailQuest(USDQ_QuestAsset* QuestAsset)
{
	CompleteQuest(QuestAsset, ESDQ_QuestState::Failed);
}

float USDQ_PlayerQuestComponent::GetRemainingStageTimeSeconds(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset)
	{
		for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
		{
			if (Entry.StageDeadlineServerTime > 0.0) return SDQ_ComputeQuestRemainingTimeSeconds(Entry.StageDeadlineServerTime, GetServerQuestTimeSeconds());
		}
		return 0.0f;
	}

	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return SDQ_ComputeQuestRemainingTimeSeconds(Entry.StageDeadlineServerTime, GetServerQuestTimeSeconds());
	}
	return 0.0f;
}

void USDQ_PlayerQuestComponent::SetTrackedQuest(USDQ_QuestAsset* QuestAsset)
{
	if (!GetOwner()) return;
	const FGuid NewGuid = QuestAsset ? QuestAsset->GetStableQuestGuid() : FGuid();
	if (!GetOwner()->HasAuthority())
	{
		if (QuestAsset && TrackedDynamicQuestGuid.IsValid())
		{
			TrackedDynamicQuestGuid.Invalidate();
			OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
			OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
		}
		if (TrackedQuest != QuestAsset || TrackedQuestGuid != NewGuid)
		{
			TrackedQuest = QuestAsset;
			TrackedQuestGuid = NewGuid;
			OnTrackedQuestChanged.Broadcast(TrackedQuest);
		}
		Server_SetTrackedQuestByGuid(NewGuid);
		return;
	}
	if (QuestAsset && TrackedDynamicQuestGuid.IsValid())
	{
		TrackedDynamicQuestGuid.Invalidate();
		OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
		OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
	}
	if (TrackedQuest != QuestAsset || TrackedQuestGuid != NewGuid)
	{
		TrackedQuest = QuestAsset;
		TrackedQuestGuid = NewGuid;
		GetOwner()->ForceNetUpdate();
		OnTrackedQuestChanged.Broadcast(TrackedQuest);
	}
}

// ═══════════════════════════════════════════════════════════════════
// Internal quest logic (server-side authority)
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::Internal_StartQuest(USDQ_QuestAsset* QuestAsset)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnablePersonalQuests) return;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !QuestAsset || GetActiveQuestEntry(QuestAsset)) return;

	const bool bHasSucceeded = CompletedPersonalQuests.ContainsByPredicate(
		[this, QuestAsset](const FSDQ_CompletedQuest& CQ)
		{
			return CQ.State == ESDQ_QuestState::Succeeded
				&& AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid);
		});
	if (bHasSucceeded) return;

	const TArray<FSDQ_CompletedQuest>* WorldCompleted = nullptr;
	if (UWorld* World = GetWorld())
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			if (USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
			{
				WorldCompleted = &WQC->CompletedQuests;
			}
		}
	}

	// Validate prerequisites and InitialStage BEFORE clearing old Failed entries (AUD-P1-08).
	if (!SDQ::QuestRuntimeEngine::ArePrerequisitesSatisfied(QuestAsset, CompletedPersonalQuests, WorldCompleted, TEXT("PQC::StartQuest"))) return;

	const FSDQ_QuestStageDef* InitialStage = QuestAsset->Stages.Find(QuestAsset->InitialStageTag);
	if (!InitialStage)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("PQC::StartQuest - Initial stage [%s] not found in quest [%s]"),
			*QuestAsset->InitialStageTag.ToString(),
			*QuestAsset->GetName());
		return;
	}

	CompletedPersonalQuests.RemoveAll(
		[this, QuestAsset](const FSDQ_CompletedQuest& CQ)
		{
			return AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid);
		});

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->RegisterQuestAssetGuid(QuestAsset);
			}
		}
	}

	FSDQ_QuestStateEntry NewEntry;
	NewEntry.QuestAsset = QuestAsset;
	NewEntry.CachedQuestAsset = QuestAsset;
	NewEntry.CurrentStageTag = QuestAsset->InitialStageTag;
	NormalizeQuestEntryIdentity(NewEntry, QuestAsset);

	const int32 NewIndex = ActivePersonalQuests.Items.Add(NewEntry);
	FSDQ_QuestStateEntry& AddedEntry = ActivePersonalQuests.Items[NewIndex];
	InitializeStageDeadline(&AddedEntry, false);

	bool bActionsSucceeded = true;
	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		bActionsSucceeded = ExecuteStageEnterActionsPlayer(InitialStage, this, QuestAsset);
		if (bActionsSucceeded && InitialStage->QuestStateIfReachingThisStage == ESDQ_QuestState::Active)
		{
			if (FSDQ_QuestStateEntry* StillActive = GetActiveQuestEntry(QuestAsset))
			{
				if (StillActive->CurrentStageTag == QuestAsset->InitialStageTag)
				{
					InitializeStageObjectives(StillActive);
				}
			}
		}
	}

	if (!bActionsSucceeded)
	{
		for (int32 Idx = ActivePersonalQuests.Items.Num() - 1; Idx >= 0; --Idx)
		{
			if (AreQuestAssetsEquivalent(QuestAsset, ActivePersonalQuests.Items[Idx].TryGetLoadedQuestAsset(GetWorld()), ActivePersonalQuests.Items[Idx].QuestGuid))
			{
				CleanupStageObjectives(&ActivePersonalQuests.Items[Idx]);
				ActivePersonalQuests.Items.RemoveAt(Idx);
				ActivePersonalQuests.MarkArrayDirty();
				break;
			}
		}
		RefreshStageDeadlineTimer();
		return;
	}

	if (FSDQ_QuestStateEntry* CurrentEntry = GetActiveQuestEntry(QuestAsset))
	{
		if (CurrentEntry->CurrentStageTag == QuestAsset->InitialStageTag &&
			InitialStage->QuestStateIfReachingThisStage != ESDQ_QuestState::Active)
		{
			Internal_CompleteQuest(QuestAsset, InitialStage->QuestStateIfReachingThisStage);
			return;
		}
	}

	if (FSDQ_QuestStateEntry* CurrentEntry = GetActiveQuestEntry(QuestAsset))
	{
		ActivePersonalQuests.MarkItemDirty(*CurrentEntry);
		if (USDQ_DeveloperSettings::GetActiveConfig().bAutoTrackNewPersonalQuest || !TrackedQuest)
		{
			SetTrackedQuest(QuestAsset);
		}
		RefreshStageDeadlineTimer();
		GetOwner()->ForceNetUpdate();
		OnQuestUpdated.Broadcast(QuestAsset);

		// Local TalkToNPC satisfaction check for ONLY this newly started quest if currently conversing with its target NPC (AUD-P1-06).
		if (USDQ_DialogueComponent* ActiveDialogueComp = ActiveDialogueSession.DialogueComponent.Get())
		{
			if (ActiveDialogueComp->NPCTag.IsValid() && IsSessionInteractorValid(ActiveDialogueSession.Interactor.Get()))
			{
				const FGameplayTag TalkingNPCTag = ActiveDialogueComp->NPCTag;
				const FGameplayTag SavedStage = CurrentEntry->CurrentStageTag;
				TArray<TObjectPtr<USDQ_QuestObjective>> ObjectivesCopy = CurrentEntry->ActiveObjectives;
				for (USDQ_QuestObjective* Obj : ObjectivesCopy)
				{
					UQuestObjective_TalkToNPC* TalkObj = Cast<UQuestObjective_TalkToNPC>(Obj);
					if (!TalkObj || TalkObj->IsCompleted()) continue;
					const FGameplayTag RequiredNPCTag = TalkObj->GetResolvedTargetNPCTag();
					if (RequiredNPCTag.IsValid() && TalkingNPCTag.MatchesTagExact(RequiredNPCTag))
					{
						TalkObj->SetProgress(1);
						TalkObj->SetCompleted(true);
						FSDQ_QuestStateEntry* CheckEntry = GetActiveQuestEntry(QuestAsset);
						if (!CheckEntry || CheckEntry->CurrentStageTag != SavedStage) break;
					}
				}
			}
		}

		if (GetActiveQuestEntry(QuestAsset))
		{
			EvaluateTransitions(QuestAsset);
		}
	}
}

void USDQ_PlayerQuestComponent::Internal_ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	if (!Internal_ChangeStageSingleStep(QuestAsset, NewStageTag)) return;
	if (GetActiveQuestEntry(QuestAsset))
	{
		EvaluateTransitions(QuestAsset);
	}
}

bool USDQ_PlayerQuestComponent::Internal_ChangeStageSingleStep(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !QuestAsset) return false;

	FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
	if (!Entry) return false;

	const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(NewStageTag);
	if (!StageDef)
	{
		UE_LOG(LogSDQ, Warning, TEXT("PQC::ChangeStage - Stage [%s] not found in quest [%s]"),
			*NewStageTag.ToString(), *QuestAsset->GetName());
		return false;
	}

	const FGameplayTag PreviousStageTag = Entry->CurrentStageTag;

	// Run OnEnterActions BEFORE tearing down current stage or completing so AbortBatch failures abort cleanly (AUD-P1-03).
	bool bActionsSucceeded = true;
	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		bActionsSucceeded = ExecuteStageEnterActionsPlayer(StageDef, this, QuestAsset);
	}
	if (!bActionsSucceeded) return false;

	Entry = GetActiveQuestEntry(QuestAsset);
	if (!Entry || Entry->CurrentStageTag != PreviousStageTag) return true;

	CleanupStageObjectives(Entry);
	if (PreviousStageTag.IsValid())
	{
		Entry->CompletedStages.AddUnique(PreviousStageTag);
		const FGuid PreviousStageGuid = QuestAsset->ResolveStageGuid(PreviousStageTag);
		if (PreviousStageGuid.IsValid()) Entry->CompletedStageGuids.AddUnique(PreviousStageGuid);
	}
	Entry->CurrentStageTag = NewStageTag;
	Entry->CurrentStageGuid = QuestAsset->ResolveStageGuid(NewStageTag);
	Entry->StageDeadlineServerTime = 0.0;
	Entry->SavedRemainingTimeSeconds = 0.0f;
	Entry->bHasSavedDeadline = false;

	if (StageDef->QuestStateIfReachingThisStage != ESDQ_QuestState::Active)
	{
		if (NewStageTag.IsValid())
		{
			Entry->CompletedStages.AddUnique(NewStageTag);
			if (Entry->CurrentStageGuid.IsValid()) Entry->CompletedStageGuids.AddUnique(Entry->CurrentStageGuid);
		}
		Internal_CompleteQuest(QuestAsset, StageDef->QuestStateIfReachingThisStage);
		return true;
	}

	InitializeStageDeadline(Entry, false);
	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		InitializeStageObjectives(Entry);
	}

	if (FSDQ_QuestStateEntry* CurrentEntry = GetActiveQuestEntry(QuestAsset))
	{
		if (CurrentEntry->CurrentStageTag == NewStageTag)
		{
			ActivePersonalQuests.MarkItemDirty(*CurrentEntry);
			RefreshStageDeadlineTimer();
			GetOwner()->ForceNetUpdate();
			OnQuestUpdated.Broadcast(QuestAsset);
		}
	}
	return true;
}

void USDQ_PlayerQuestComponent::Internal_CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !QuestAsset) return;
	if (FinalState != ESDQ_QuestState::Succeeded && FinalState != ESDQ_QuestState::Failed) return;

	FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
	if (!Entry) return;

	if (Entry->CurrentStageTag.IsValid())
	{
		Entry->CompletedStages.AddUnique(Entry->CurrentStageTag);
		const FGuid CurrentStageGuid = QuestAsset->ResolveStageGuid(Entry->CurrentStageTag);
		if (CurrentStageGuid.IsValid()) Entry->CompletedStageGuids.AddUnique(CurrentStageGuid);
	}

	CleanupStageObjectives(Entry);
	Entry->StageDeadlineServerTime = 0.0;
	Entry->SavedRemainingTimeSeconds = 0.0f;
	Entry->bHasSavedDeadline = false;

	FSDQ_CompletedQuest CompletedQuest(QuestAsset, FinalState, Entry->CompletedStages);
	CompletedQuest.CompletedStageGuids = Entry->CompletedStageGuids;
	CompletedQuest.CachedQuestAsset = QuestAsset;
	NormalizeCompletedQuestIdentity(CompletedQuest, QuestAsset);

	const int32 ExistingCompletedIndex = CompletedPersonalQuests.IndexOfByPredicate(
		[this, QuestAsset](const FSDQ_CompletedQuest& CQ)
		{
			return AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid);
		});
	if (ExistingCompletedIndex != INDEX_NONE)
	{
		CompletedPersonalQuests[ExistingCompletedIndex] = CompletedQuest;
	}
	else
	{
		CompletedPersonalQuests.Add(CompletedQuest);
	}

	for (int32 i = 0; i < ActivePersonalQuests.Items.Num(); ++i)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, ActivePersonalQuests.Items[i].TryGetLoadedQuestAsset(GetWorld()), ActivePersonalQuests.Items[i].QuestGuid))
		{
			ActivePersonalQuests.Items.RemoveAt(i);
			ActivePersonalQuests.MarkArrayDirty();
			break;
		}
	}

	if (AreQuestAssetsEquivalent(QuestAsset, TrackedQuest, TrackedQuestGuid))
	{
		TrackedQuest = nullptr;
		TrackedQuestGuid.Invalidate();
		OnTrackedQuestChanged.Broadcast(nullptr);
	}

	RefreshStageDeadlineTimer();
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(QuestAsset);

	if (FinalState == ESDQ_QuestState::Succeeded && !QuestAsset->ItemRewards.IsEmpty())
	{
		UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(GetOwner());
		SDQ::QuestRuntimeEngine::GrantQuestItemRewardsToTarget(
			QuestAsset,
			InvTarget,
			GetOwner(),
			OnQuestRewardDeliveryFailed,
			TEXT("PQC::Internal_CompleteQuest"));
	}
}

void USDQ_PlayerQuestComponent::NormalizeQuestEntryIdentity(FSDQ_QuestStateEntry& Entry, USDQ_QuestAsset* QuestAsset) const
{
	SDQ::QuestStateSolvers::NormalizeQuestEntryIdentity(Entry, QuestAsset);
}

void USDQ_PlayerQuestComponent::NormalizeCompletedQuestIdentity(FSDQ_CompletedQuest& CompletedQuest, USDQ_QuestAsset* QuestAsset) const
{
	SDQ::QuestStateSolvers::NormalizeCompletedQuestIdentity(CompletedQuest, QuestAsset);
}

double USDQ_PlayerQuestComponent::GetServerQuestTimeSeconds() const
{
	return SDQ::QuestStateSolvers::GetServerQuestTimeSeconds(GetWorld());
}

void USDQ_PlayerQuestComponent::InitializeStageDeadline(FSDQ_QuestStateEntry* Entry, bool bRestoringFromSave)
{
	SDQ::QuestStateSolvers::InitializeStageDeadline(Entry, this, bRestoringFromSave);
}

void USDQ_PlayerQuestComponent::RefreshStageDeadlineTimer()
{
	UWorld* World = GetWorld();
	if (!World) return;
	World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	const double EarliestDeadline = SDQ::QuestRuntimeEngine::FindEarliestDeadline(ActivePersonalQuests.Items);
	if (EarliestDeadline == TNumericLimits<double>::Max()) return;

	const float Delay = static_cast<float>(FMath::Max(0.01, EarliestDeadline - GetServerQuestTimeSeconds()));
	World->GetTimerManager().SetTimer(
		StageDeadlineTimerHandle,
		this,
		&USDQ_PlayerQuestComponent::HandleStageDeadlineTimer,
		Delay,
		false);
}

void USDQ_PlayerQuestComponent::HandleStageDeadlineTimer()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	TArray<TObjectPtr<USDQ_QuestAsset>> ExpiredQuests;
	SDQ::QuestRuntimeEngine::CollectExpiredQuests(
		ActivePersonalQuests.Items,
		GetServerQuestTimeSeconds(),
		GetWorld(),
		ExpiredQuests);

	for (USDQ_QuestAsset* QuestAsset : ExpiredQuests)
	{
		HandleStageTimeout(QuestAsset);
	}
	RefreshStageDeadlineTimer();
}

void USDQ_PlayerQuestComponent::HandleStageTimeout(USDQ_QuestAsset* QuestAsset)
{
	FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
	if (!Entry || Entry->StageDeadlineServerTime <= 0.0 ||
		Entry->StageDeadlineServerTime > GetServerQuestTimeSeconds() + 0.001)
	{
		return;
	}

	const FGameplayTag TimedOutStage = Entry->CurrentStageTag;
	Entry->StageDeadlineServerTime = 0.0;
	Entry->SavedRemainingTimeSeconds = 0.0f;
	Entry->bHasSavedDeadline = false;

	const FGameplayTag TimeoutTarget = SDQ::QuestRuntimeEngine::ResolveTimeoutTargetStage(QuestAsset, TimedOutStage);
	if (TimeoutTarget.IsValid())
	{
		Internal_ChangeStage(QuestAsset, TimeoutTarget);
		return;
	}
	Internal_CompleteQuest(QuestAsset, ESDQ_QuestState::Failed);
}

void USDQ_PlayerQuestComponent::CaptureQuestSaveData(
	TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
	TArray<FSDQ_CompletedQuest>& OutCompletedQuests) const
{
	SDQ::QuestStateSolvers::CaptureQuestSaveData(
		ActivePersonalQuests.Items,
		CompletedPersonalQuests,
		GetWorld(),
		OutActiveQuests,
		OutCompletedQuests);
}

bool USDQ_PlayerQuestComponent::RestoreQuestSaveData(
	const TArray<FSDQ_QuestStateEntry>& SavedActiveQuests,
	const TArray<FSDQ_CompletedQuest>& SavedCompletedQuests)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;

	// Terminate any lingering active dialogue session before replacing quest state (AUD-P1-01).
	EndActiveDialogueSession(false);

	TArray<FSDQ_QuestStateEntry> ValidatedActive;
	TArray<FSDQ_CompletedQuest> ValidatedCompleted;
	SDQ::QuestRuntimeEngine::ValidateAndFilterSaveData(
		SavedActiveQuests,
		SavedCompletedQuests,
		GetWorld(),
		TEXT("PQC"),
		ValidatedActive,
		ValidatedCompleted);

	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}
	ActivePersonalQuests.Items = MoveTemp(ValidatedActive);
	ActivePersonalQuests.OwningPlayerComponent = this;
	CompletedPersonalQuests = MoveTemp(ValidatedCompleted);

	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
		{
			RestoreLoadedObjectives(&Entry);
		}
	}

	if (TrackedQuest && !GetActiveQuestEntry(TrackedQuest))
	{
		TrackedQuest = nullptr;
		TrackedQuestGuid.Invalidate();
		OnTrackedQuestChanged.Broadcast(nullptr);
	}
	else if (TrackedQuestGuid.IsValid() && !TrackedQuest)
	{
		ResolveTrackedQuestFromGuid();
		if (!TrackedQuest) TrackedQuestGuid.Invalidate();
	}

	ActivePersonalQuests.MarkArrayDirty();
	RefreshStageDeadlineTimer();
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(nullptr);
	EvaluateAllTransitions();
	return true;
}

// ═══════════════════════════════════════════════════════════════════
// Dialogue Memory & Blackboard & Option Read Memory
// ═══════════════════════════════════════════════════════════════════

bool USDQ_PlayerQuestComponent::HasPlayedDialogue(FGuid DialogueGuid) const
{
	return DialogueGuid.IsValid() && PlayedDialogueGuids.Contains(DialogueGuid);
}

bool USDQ_PlayerQuestComponent::MarkDialoguePlayed(FGuid DialogueGuid)
{
	return SDQ::BlackboardHelper::MarkDialoguePlayed(this, PlayedDialogueGuids, DialogueGuid, OnDialogueMemoryChanged);
}

bool USDQ_PlayerQuestComponent::RestorePlayedDialogueGuids(const TArray<FGuid>& SavedDialogueGuids)
{
	return SDQ::BlackboardHelper::RestorePlayedDialogues(this, PlayedDialogueGuids, SavedDialogueGuids, OnDialogueMemoryChanged);
}

void USDQ_PlayerQuestComponent::SetNarrativeFlag(FGameplayTag FlagTag, bool bValue)
{
	if (SDQ::BlackboardHelper::SetFlag(this, NarrativeFlags, LastSyncedNarrativeFlags, FlagTag, bValue, OnNarrativeFlagChanged))
	{
		EvaluateAllTransitions();
	}
}

bool USDQ_PlayerQuestComponent::HasNarrativeFlag(FGameplayTag FlagTag) const
{
	return SDQ::BlackboardHelper::HasFlag(NarrativeFlags, FlagTag);
}

void USDQ_PlayerQuestComponent::SetNarrativeInt(FGameplayTag IntTag, int32 Value)
{
	if (SDQ::BlackboardHelper::SetInt(this, NarrativeInts, LastSyncedNarrativeInts, IntTag, Value, OnNarrativeIntChanged))
	{
		EvaluateAllTransitions();
	}
}

int32 USDQ_PlayerQuestComponent::GetNarrativeInt(FGameplayTag IntTag) const
{
	return SDQ::BlackboardHelper::GetInt(NarrativeInts, IntTag);
}

void USDQ_PlayerQuestComponent::ModifyNarrativeInt(FGameplayTag IntTag, int32 Delta)
{
	if (!IntTag.IsValid() || Delta == 0 || !GetOwner() || !GetOwner()->HasAuthority()) return;
	SetNarrativeInt(IntTag, GetNarrativeInt(IntTag) + Delta);
}

void USDQ_PlayerQuestComponent::OnRep_NarrativeFlags()
{
	SDQ::BlackboardHelper::BroadcastFlagDiff(NarrativeFlags, LastSyncedNarrativeFlags, OnNarrativeFlagChanged);
}

void USDQ_PlayerQuestComponent::OnRep_NarrativeInts()
{
	SDQ::BlackboardHelper::BroadcastIntDiff(NarrativeInts, LastSyncedNarrativeInts, OnNarrativeIntChanged);
}

void USDQ_PlayerQuestComponent::RestoreNarrativeFlags(const FGameplayTagContainer& InFlags)
{
	SDQ::BlackboardHelper::RestoreFlags(this, NarrativeFlags, LastSyncedNarrativeFlags, InFlags, OnNarrativeFlagChanged);
}

void USDQ_PlayerQuestComponent::RestoreNarrativeInts(const TArray<FSDQ_NarrativeIntEntry>& InInts)
{
	SDQ::BlackboardHelper::RestoreInts(this, NarrativeInts, LastSyncedNarrativeInts, InInts, OnNarrativeIntChanged);
}

bool USDQ_PlayerQuestComponent::HasReadOption(const FGuid& OptionGuid) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableOptionReadMemory) return false;
	if (!OptionGuid.IsValid()) return false;
	return ReadOptionGuids.Contains(OptionGuid) || ClientPredictedReadOptionGuids.Contains(OptionGuid);
}

void USDQ_PlayerQuestComponent::MarkOptionRead(const FGuid& OptionGuid)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableOptionReadMemory) return;
	if (!OptionGuid.IsValid() || !GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!ReadOptionGuids.Contains(OptionGuid))
	{
		ReadOptionGuids.Add(OptionGuid);
		GetOwner()->ForceNetUpdate();
	}
}

void USDQ_PlayerQuestComponent::AddClientPredictedReadOptionGuid(const FGuid& OptionGuid)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableOptionReadMemory) return;
	if (!OptionGuid.IsValid()) return;
	if (!ReadOptionGuids.Contains(OptionGuid))
	{
		ClientPredictedReadOptionGuids.AddUnique(OptionGuid);
	}
}

void USDQ_PlayerQuestComponent::OnRep_ReadOptionGuids()
{
	ClientPredictedReadOptionGuids.RemoveAll(
		[this](const FGuid& PredictedGuid)
		{
			return !PredictedGuid.IsValid() || ReadOptionGuids.Contains(PredictedGuid);
		});
}

void USDQ_PlayerQuestComponent::RestoreReadOptionGuids(const TArray<FGuid>& InGuids)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	ReadOptionGuids.Reset();
	for (const FGuid& Guid : InGuids)
	{
		if (Guid.IsValid()) ReadOptionGuids.AddUnique(Guid);
	}
	ClientPredictedReadOptionGuids.Reset();
	GetOwner()->ForceNetUpdate();
}

// ═══════════════════════════════════════════════════════════════════
// Relationship API
// ═══════════════════════════════════════════════════════════════════

int32 USDQ_PlayerQuestComponent::FindRelationshipIndex(FGameplayTag NPCTag) const
{
	for (int32 i = 0; i < NPCRelationships.Num(); ++i)
	{
		if (NPCRelationships[i].NPCTag == NPCTag) return i;
	}
	return INDEX_NONE;
}

int32 USDQ_PlayerQuestComponent::GetRelationship(FGameplayTag NPCTag) const
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		if (const int32* PredictedVal = PredictedRelationships.Find(NPCTag)) return *PredictedVal;
	}
	const int32 Idx = FindRelationshipIndex(NPCTag);
	return (Idx != INDEX_NONE) ? NPCRelationships[Idx].Value : 0;
}

void USDQ_PlayerQuestComponent::AddRelationship(FGameplayTag NPCTag, int32 Amount)
{
	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableRelationshipSystem || !GetOwner() || !NPCTag.IsValid()) return;

	if (!GetOwner()->HasAuthority())
	{
		Server_AddRelationship(NPCTag, Amount);
		return;
	}

	const float Scale = Amount >= 0
		? FMath::Max(0.0f, Config.GlobalPositiveRelationshipGainScale)
		: FMath::Max(0.0f, Config.GlobalNegativeRelationshipLossScale);
	const int32 ScaledAmount = FMath::RoundToInt(static_cast<float>(Amount) * Scale);
	const int32 OldValue = GetRelationship(NPCTag);
	const int32 ClampedMin = FMath::Min(Config.MinRelationshipValue, Config.MaxRelationshipValue);
	const int32 ClampedMax = FMath::Max(Config.MinRelationshipValue, Config.MaxRelationshipValue);
	const int32 NewValue = FMath::Clamp(OldValue + ScaledAmount, ClampedMin, ClampedMax);

	const int32 Idx = FindRelationshipIndex(NPCTag);
	if (Idx != INDEX_NONE) NPCRelationships[Idx].Value = NewValue;
	else NPCRelationships.Add(FSDQ_RelationshipEntry(NPCTag, NewValue));

	LastSyncedNPCRelationships = NPCRelationships;
	GetOwner()->ForceNetUpdate();
	OnRelationshipChanged.Broadcast(NPCTag, OldValue, NewValue);
	EvaluateAllTransitions();
}

void USDQ_PlayerQuestComponent::SetRelationship(FGameplayTag NPCTag, int32 NewValue)
{
	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableRelationshipSystem || !GetOwner() || !NPCTag.IsValid()) return;

	if (!GetOwner()->HasAuthority())
	{
		Server_SetRelationship(NPCTag, NewValue);
		return;
	}

	const int32 ClampedMin = FMath::Min(Config.MinRelationshipValue, Config.MaxRelationshipValue);
	const int32 ClampedMax = FMath::Max(Config.MinRelationshipValue, Config.MaxRelationshipValue);
	const int32 ClampedNewValue = FMath::Clamp(NewValue, ClampedMin, ClampedMax);
	const int32 OldValue = GetRelationship(NPCTag);
	if (OldValue == ClampedNewValue) return;

	const int32 Idx = FindRelationshipIndex(NPCTag);
	if (Idx != INDEX_NONE) NPCRelationships[Idx].Value = ClampedNewValue;
	else NPCRelationships.Add(FSDQ_RelationshipEntry(NPCTag, ClampedNewValue));

	LastSyncedNPCRelationships = NPCRelationships;
	GetOwner()->ForceNetUpdate();
	OnRelationshipChanged.Broadcast(NPCTag, OldValue, ClampedNewValue);
	EvaluateAllTransitions();
}

TMap<FGameplayTag, int32> USDQ_PlayerQuestComponent::GetAllRelationships() const
{
	TMap<FGameplayTag, int32> Result;
	for (const FSDQ_RelationshipEntry& E : NPCRelationships)
	{
		Result.Add(E.NPCTag, E.Value);
	}
	return Result;
}

void USDQ_PlayerQuestComponent::SetAllRelationships(const TMap<FGameplayTag, int32>& InRelationships)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	NPCRelationships.Empty(InRelationships.Num());
	for (const TPair<FGameplayTag, int32>& Pair : InRelationships)
	{
		if (Pair.Key.IsValid()) NPCRelationships.Add(FSDQ_RelationshipEntry(Pair.Key, Pair.Value));
	}
	BroadcastRelationshipDiff(NPCRelationships, LastSyncedNPCRelationships, OnRelationshipChanged);
	GetOwner()->ForceNetUpdate();
	OnRelationshipsSynced.Broadcast();
	EvaluateAllTransitions();
}

// ═══════════════════════════════════════════════════════════════════
// Personal Quest, World Quest & Relationship Server RPCs (WithValidation)
// ═══════════════════════════════════════════════════════════════════

bool USDQ_PlayerQuestComponent::Server_StartPersonalQuest_Validate(USDQ_QuestAsset* QuestAsset)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_StartPersonalQuest_Implementation(USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset || !USDQ_DeveloperSettings::GetActiveConfig().bEnablePersonalQuests) return;
	if (!ConsumeDialogueContextForQuestAction(ESDQ_ApprovedActionKind::StartQuest, QuestAsset, FGameplayTag(), ESDQ_QuestState::Unstarted, false))
	{
		Client_RejectQuestPrediction(QuestAsset);
		return;
	}
	Internal_StartQuest(QuestAsset);
}

bool USDQ_PlayerQuestComponent::Server_ChangePersonalStage_Validate(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_ChangePersonalStage_Implementation(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	if (!QuestAsset || !NewStageTag.IsValid()) return;
	if (!GetActiveQuestEntry(QuestAsset))
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_ChangePersonalStage: quest [%s] is not active"), *QuestAsset->GetName());
		Client_RejectQuestPrediction(QuestAsset);
		return;
	}
	if (!QuestAsset->Stages.Contains(NewStageTag))
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_ChangePersonalStage: stage [%s] not found in [%s]"),
			*NewStageTag.ToString(), *QuestAsset->GetName());
		Client_RejectQuestPrediction(QuestAsset);
		return;
	}
	if (!ConsumeDialogueContextForQuestAction(ESDQ_ApprovedActionKind::ChangeQuestStage, QuestAsset, NewStageTag, ESDQ_QuestState::Unstarted, false))
	{
		Client_RejectQuestPrediction(QuestAsset);
		return;
	}

	Internal_ChangeStage(QuestAsset, NewStageTag);
}

bool USDQ_PlayerQuestComponent::Server_CompletePersonalQuest_Validate(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState)
{
	return static_cast<uint8>(FinalState) <= static_cast<uint8>(ESDQ_QuestState::Failed) && CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_CompletePersonalQuest_Implementation(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState)
{
	if (!QuestAsset) return;
	if (FinalState != ESDQ_QuestState::Succeeded && FinalState != ESDQ_QuestState::Failed) return;
	if (!ConsumeDialogueContextForQuestAction(ESDQ_ApprovedActionKind::CompleteQuest, QuestAsset, FGameplayTag(), FinalState, false))
	{
		Client_RejectQuestPrediction(QuestAsset);
		return;
	}
	Internal_CompleteQuest(QuestAsset, FinalState);
}

bool USDQ_PlayerQuestComponent::Server_SetTrackedQuestByGuid_Validate(const FGuid& InQuestGuid)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_SetTrackedQuestByGuid_Implementation(const FGuid& InQuestGuid)
{
	if (!InQuestGuid.IsValid())
	{
		SetTrackedQuest(nullptr);
		return;
	}

	// Only search active personal/world quests (never global TObjectIterator) to prevent DoS & invalid tracking (AUD-P2-02).
	USDQ_QuestAsset* ResolvedAsset = nullptr;
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (Entry.QuestGuid == InQuestGuid)
		{
			ResolvedAsset = Entry.TryGetLoadedQuestAsset(GetWorld());
			if (ResolvedAsset) break;
		}
	}
	if (!ResolvedAsset)
	{
		if (UWorld* World = GetWorld())
		{
			if (const AGameStateBase* GS = World->GetGameState())
			{
				if (USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
				{
					for (const FSDQ_QuestStateEntry& Entry : WQC->ActiveQuests.Items)
					{
						if (Entry.QuestGuid == InQuestGuid)
						{
							ResolvedAsset = Entry.TryGetLoadedQuestAsset(World);
							if (ResolvedAsset) break;
						}
					}
				}
			}
		}
	}

	if (!ResolvedAsset) return;
	SetTrackedQuest(ResolvedAsset);
}

bool USDQ_PlayerQuestComponent::Server_AddRelationship_Validate(FGameplayTag NPCTag, int32 Amount)
{
	return FMath::Abs(Amount) <= SDQ_MaxRelationshipRpcAbsValue && CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_AddRelationship_Implementation(FGameplayTag NPCTag, int32 Amount)
{
	if (!NPCTag.IsValid()) return;
	if (!ConsumeDialogueContextForRelationshipAction(NPCTag, Amount, false))
	{
		Client_RejectRelationshipPrediction(NPCTag);
		return;
	}
	AddRelationship(NPCTag, Amount);
}

bool USDQ_PlayerQuestComponent::Server_SetRelationship_Validate(FGameplayTag NPCTag, int32 NewValue)
{
	return FMath::Abs(NewValue) <= SDQ_MaxRelationshipRpcAbsValue && CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_SetRelationship_Implementation(FGameplayTag NPCTag, int32 NewValue)
{
	if (!NPCTag.IsValid()) return;
	if (!ConsumeDialogueContextForRelationshipAction(NPCTag, NewValue, true))
	{
		Client_RejectRelationshipPrediction(NPCTag);
		return;
	}
	SetRelationship(NPCTag, NewValue);
}

bool USDQ_PlayerQuestComponent::Server_RequestStartWorldQuest_Validate(USDQ_QuestAsset* QuestAsset)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_RequestStartWorldQuest_Implementation(USDQ_QuestAsset* QuestAsset)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableWorldQuests) return;
	UWorld* World = GetWorld();
	if (!World || !QuestAsset) return;
	if (!ConsumeDialogueContextForQuestAction(ESDQ_ApprovedActionKind::StartQuest, QuestAsset, FGameplayTag(), ESDQ_QuestState::Unstarted, true))
	{
		Client_RejectWorldQuestPrediction(QuestAsset);
		return;
	}

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return;
	USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
	if (!WQC) return;

	if (WQC->GetActiveQuestEntry(QuestAsset))
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_RequestStartWorldQuest: quest [%s] already active"), *QuestAsset->GetName());
		return;
	}
	if (WQC->GetQuestState(QuestAsset) == ESDQ_QuestState::Succeeded)
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_RequestStartWorldQuest: quest [%s] already succeeded"), *QuestAsset->GetName());
		return;
	}
	if (!QuestAsset->InitialStageTag.IsValid())
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_RequestStartWorldQuest: quest [%s] has no valid InitialStageTag"), *QuestAsset->GetName());
		return;
	}

	WQC->StartQuest(QuestAsset, ResolveClientDialogueInteractor());
}

bool USDQ_PlayerQuestComponent::Server_RequestChangeWorldQuestStage_Validate(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_RequestChangeWorldQuestStage_Implementation(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	UWorld* World = GetWorld();
	if (!World || !QuestAsset || !NewStageTag.IsValid()) return;
	if (!ConsumeDialogueContextForQuestAction(ESDQ_ApprovedActionKind::ChangeQuestStage, QuestAsset, NewStageTag, ESDQ_QuestState::Unstarted, true))
	{
		Client_RejectWorldQuestPrediction(QuestAsset);
		return;
	}

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return;
	USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>();
	if (!WQC) return;

	FSDQ_QuestStateEntry* Entry = WQC->GetActiveQuestEntry(QuestAsset);
	if (!Entry)
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_RequestChangeWorldQuestStage: quest [%s] is not active"), *QuestAsset->GetName());
		return;
	}
	if (!QuestAsset->Stages.Contains(NewStageTag))
	{
		UE_LOG(LogSDQ, Warning, TEXT("Server_RequestChangeWorldQuestStage: stage [%s] not found in [%s]"),
			*NewStageTag.ToString(), *QuestAsset->GetName());
		return;
	}
	if (Entry->CurrentStageTag == NewStageTag) return;

	WQC->ChangeStage(QuestAsset, NewStageTag, ResolveClientDialogueInteractor());
}

// ═══════════════════════════════════════════════════════════════════
// Replication Callbacks & FastArray Handlers
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::HandleReplicatedQuestAddOrChange(FSDQ_QuestStateEntry& Entry)
{
	USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld());
	if (Loaded)
	{
		Entry.CachedQuestAsset = Loaded;
		// Authoritative state arrived: unconditionally drop client prediction cache (AUD-P1-05).
		PredictedQuestStages.Remove(Loaded);
		PredictedQuestStates.Remove(Loaded);
	}

	SDQ::QuestRuntimeEngine::SyncClientStageObjectives(&Entry, this);
	LastSyncedActiveQuestsNum = ActivePersonalQuests.Items.Num();

	if (!TrackedQuest && TrackedQuestGuid.IsValid())
	{
		ResolveTrackedQuestFromGuid();
	}

	OnQuestUpdated.Broadcast(Loaded);
}

void USDQ_PlayerQuestComponent::HandleReplicatedQuestRemove(FSDQ_QuestStateEntry& Entry)
{
	USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld());
	if (Loaded)
	{
		PredictedQuestStages.Remove(Loaded);
		PredictedQuestStates.Remove(Loaded);
	}
	CleanupStageObjectives(&Entry);
	LastSyncedActiveQuestsNum = ActivePersonalQuests.Items.Num();
	OnQuestUpdated.Broadcast(Loaded);
}

void USDQ_PlayerQuestComponent::OnRep_ActivePersonalQuests()
{
	bool bAnyChanged = false;
	if (LastSyncedActiveQuestsNum != ActivePersonalQuests.Items.Num())
	{
		bAnyChanged = true;
		LastSyncedActiveQuestsNum = ActivePersonalQuests.Items.Num();
	}

	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld());
		if (Loaded)
		{
			Entry.CachedQuestAsset = Loaded;
			PredictedQuestStages.Remove(Loaded);
			PredictedQuestStates.Remove(Loaded);
		}

		if (SDQ::QuestRuntimeEngine::SyncClientStageObjectives(&Entry, this))
		{
			bAnyChanged = true;
			OnQuestUpdated.Broadcast(Loaded);
		}
	}

	if (bAnyChanged) OnQuestUpdated.Broadcast(nullptr);

	// Never send Server_SetTrackedQuestByGuid RPC from OnRep (AUD-P0-04); only resolve existing authoritative TrackedQuestGuid.
	if (!TrackedQuest && TrackedQuestGuid.IsValid())
	{
		ResolveTrackedQuestFromGuid();
	}
}

void USDQ_PlayerQuestComponent::OnRep_CompletedPersonalQuests()
{
	TArray<FSoftObjectPath> PathsToLoad;
	for (FSDQ_CompletedQuest& CQ : CompletedPersonalQuests)
	{
		if (USDQ_QuestAsset* Loaded = CQ.TryGetLoadedQuestAsset(GetWorld()))
		{
			CQ.CachedQuestAsset = Loaded;
			PredictedQuestStates.Remove(Loaded);
			PredictedQuestStages.Remove(Loaded);
		}
		else if (!CQ.QuestAsset.IsNull())
		{
			PathsToLoad.AddUnique(CQ.QuestAsset.ToSoftObjectPath());
		}
	}

	if (!PathsToLoad.IsEmpty())
	{
		const TWeakObjectPtr<USDQ_PlayerQuestComponent> WeakThis(this);
		FStreamableManager& Manager = UAssetManager::GetStreamableManager();
		Manager.RequestAsyncLoad(
			PathsToLoad,
			FStreamableDelegate::CreateLambda([WeakThis]()
			{
				USDQ_PlayerQuestComponent* Self = WeakThis.Get();
				if (!Self) return;
				for (FSDQ_CompletedQuest& CQ : Self->CompletedPersonalQuests)
				{
					if (USDQ_QuestAsset* Loaded = CQ.TryGetLoadedQuestAsset(Self->GetWorld()))
					{
						CQ.CachedQuestAsset = Loaded;
						Self->PredictedQuestStates.Remove(Loaded);
						Self->PredictedQuestStages.Remove(Loaded);
					}
				}
				Self->OnQuestUpdated.Broadcast(nullptr);
			}));
	}

	OnQuestUpdated.Broadcast(nullptr);
}

void USDQ_PlayerQuestComponent::OnRep_NPCRelationships()
{
	// Authoritative array arrived: unconditionally clear stale client predictions and diff-broadcast changes (AUD-P1-05).
	PredictedRelationships.Reset();
	BroadcastRelationshipDiff(NPCRelationships, LastSyncedNPCRelationships, OnRelationshipChanged);
	OnRelationshipsSynced.Broadcast();
}

void USDQ_PlayerQuestComponent::OnRep_PlayedDialogueGuids()
{
	OnDialogueMemoryChanged.Broadcast(FGuid());
}

void USDQ_PlayerQuestComponent::OnRep_TrackedQuest()
{
	if (!TrackedQuest && TrackedQuestGuid.IsValid())
	{
		ResolveTrackedQuestFromGuid();
		return;
	}
	OnTrackedQuestChanged.Broadcast(TrackedQuest);
}

void USDQ_PlayerQuestComponent::OnRep_TrackedQuestGuid()
{
	ResolveTrackedQuestFromGuid();
}

void USDQ_PlayerQuestComponent::ResolveTrackedQuestFromGuid()
{
	if (!TrackedQuestGuid.IsValid())
	{
		if (TrackedQuest != nullptr)
		{
			TrackedQuest = nullptr;
			OnTrackedQuestChanged.Broadcast(nullptr);
		}
		return;
	}

	// Non-blocking lookup strictly scoped to active personal/world quests (AUD-P2-02).
	USDQ_QuestAsset* Resolved = nullptr;
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (Entry.QuestGuid == TrackedQuestGuid)
		{
			Resolved = Entry.TryGetLoadedQuestAsset(GetWorld());
			if (Resolved) break;
		}
	}
	if (!Resolved)
	{
		if (UWorld* World = GetWorld())
		{
			if (const AGameStateBase* GS = World->GetGameState())
			{
				if (USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
				{
					for (const FSDQ_QuestStateEntry& Entry : WQC->ActiveQuests.Items)
					{
						if (Entry.QuestGuid == TrackedQuestGuid)
						{
							Resolved = Entry.TryGetLoadedQuestAsset(World);
							if (Resolved) break;
						}
					}
				}
			}
		}
	}

	if (TrackedQuest != Resolved)
	{
		TrackedQuest = Resolved;
		OnTrackedQuestChanged.Broadcast(TrackedQuest);
	}
}

void USDQ_PlayerQuestComponent::Client_RejectQuestPrediction_Implementation(USDQ_QuestAsset* QuestAsset)
{
	PredictedQuestStages.Remove(QuestAsset);
	PredictedQuestStates.Remove(QuestAsset);
	OnQuestUpdated.Broadcast(QuestAsset);
}

void USDQ_PlayerQuestComponent::Client_RejectRelationshipPrediction_Implementation(FGameplayTag NPCTag)
{
	PredictedRelationships.Remove(NPCTag);
	OnRelationshipChanged.Broadcast(NPCTag, 0, GetRelationship(NPCTag));
}

void USDQ_PlayerQuestComponent::Client_RejectWorldQuestPrediction_Implementation(USDQ_QuestAsset* QuestAsset)
{
	if (UWorld* World = GetWorld())
	{
		if (AGameStateBase* GS = World->GetGameState())
		{
			if (USDQ_WorldQuestComponent* WQC = GS->FindComponentByClass<USDQ_WorldQuestComponent>())
			{
				WQC->ClearPrediction(QuestAsset);
			}
		}
	}
}

// ═══════════════════════════════════════════════════════════════════
// Objective Management & Queries
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::InitializeStageObjectives(FSDQ_QuestStateEntry* Entry)
{
	if (!Entry || !GetOwner() || !GetOwner()->HasAuthority()) return;
	EnsureSubsystemBindings();
	SDQ::QuestRuntimeEngine::BuildStageObjectives(
		Entry,
		this,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.AddDynamic(this, &USDQ_PlayerQuestComponent::OnObjectiveProgressChanged);
		});
}

void USDQ_PlayerQuestComponent::RestoreLoadedObjectives(FSDQ_QuestStateEntry* Entry)
{
	if (!Entry) return;
	const bool bIsAuth = GetOwner() && GetOwner()->HasAuthority();
	if (bIsAuth) EnsureSubsystemBindings();

	SDQ::QuestRuntimeEngine::RestoreStageObjectives(
		Entry,
		this,
		bIsAuth,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.AddDynamic(this, &USDQ_PlayerQuestComponent::OnObjectiveProgressChanged);
		});

	if (bIsAuth && Entry->StageDeadlineServerTime <= 0.0)
	{
		InitializeStageDeadline(Entry, true);
		RefreshStageDeadlineTimer();
	}
}

void USDQ_PlayerQuestComponent::CleanupStageObjectives(FSDQ_QuestStateEntry* Entry)
{
	SDQ::QuestRuntimeEngine::CleanupStageObjectives(
		Entry,
		this,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.RemoveDynamic(this, &USDQ_PlayerQuestComponent::OnObjectiveProgressChanged);
		});
}

void USDQ_PlayerQuestComponent::OnObjectiveProgressChanged(USDQ_QuestObjective* Objective)
{
	if (!Objective || !GetOwner() || !GetOwner()->HasAuthority()) return;

	USDQ_QuestAsset* OwningQuest = nullptr;
	FSDQ_QuestStateEntry* FoundEntry = nullptr;
	for (FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		const int32 ObjIndex = Entry.ActiveObjectives.IndexOfByKey(Objective);
		if (ObjIndex != INDEX_NONE)
		{
			if (!Entry.ObjectiveProgresses.IsValidIndex(ObjIndex))
			{
				Entry.ObjectiveProgresses.SetNumZeroed(Entry.ActiveObjectives.Num());
			}
			Entry.ObjectiveProgresses[ObjIndex] = Objective->GetProgress();
			OwningQuest = Entry.TryGetLoadedQuestAsset(GetWorld());
			if (!OwningQuest) OwningQuest = Entry.GetQuestAsset();
			FoundEntry = &Entry;
			break;
		}
	}

	if (!FoundEntry) return;

	ActivePersonalQuests.MarkItemDirty(*FoundEntry);
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(OwningQuest);
	if (!bIsInitializingStage && OwningQuest)
	{
		EvaluateTransitions(OwningQuest);
	}
}

ESDQ_QuestState USDQ_PlayerQuestComponent::GetQuestState(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return ESDQ_QuestState::Unstarted;
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		if (const ESDQ_QuestState* PredictedState = PredictedQuestStates.Find(QuestAsset)) return *PredictedState;
		if (PredictedQuestStages.Contains(QuestAsset)) return ESDQ_QuestState::Active;
	}
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return ESDQ_QuestState::Active;
	}
	for (const FSDQ_CompletedQuest& CQ : CompletedPersonalQuests)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid)) return CQ.State;
	}
	return ESDQ_QuestState::Unstarted;
}

FGameplayTag USDQ_PlayerQuestComponent::GetQuestStageTag(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return FGameplayTag::EmptyTag;
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		if (const FGameplayTag* PredictedTag = PredictedQuestStages.Find(QuestAsset)) return *PredictedTag;
	}
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return Entry.CurrentStageTag;
	}
	return FGameplayTag::EmptyTag;
}

// ═══════════════════════════════════════════════════════════════════
// Transition Evaluation & Gameplay/Location Events & Out-Of-Order Skip
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::EvaluateAllTransitions()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	// Snapshot active quests before iterating (AUD-P0-05).
	TArray<TObjectPtr<USDQ_QuestAsset>> SnapshotQuests;
	SnapshotQuests.Reserve(ActivePersonalQuests.Items.Num());
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (USDQ_QuestAsset* Asset = Entry.TryGetLoadedQuestAsset(GetWorld()))
		{
			SnapshotQuests.AddUnique(Asset);
		}
	}

	for (USDQ_QuestAsset* QuestAsset : SnapshotQuests)
	{
		if (IsValid(QuestAsset)) EvaluateTransitions(QuestAsset);
	}
}

void USDQ_PlayerQuestComponent::EvaluateTransitions(USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset || !GetOwner() || !GetOwner()->HasAuthority()) return;

	SDQ::QuestRuntimeEngine::RunIterativeTransitionLoop(
		QuestAsset,
		this,
		ActiveTransitionEvalQuestGuids,
		[this, QuestAsset]() { return GetActiveQuestEntry(QuestAsset); },
		[this, QuestAsset](FGameplayTag TargetStage) { return Internal_ChangeStageSingleStep(QuestAsset, TargetStage); },
		[this, QuestAsset](ESDQ_QuestState FinalState) { Internal_CompleteQuest(QuestAsset, FinalState); },
		TEXT("PQC::EvaluateTransitions"));
}

void USDQ_PlayerQuestComponent::HandleSubsystemGameplayEvent(AActor* Instigator, FGameplayTag EventTag, FGameplayTag TargetTag, int32 Count)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !EventTag.IsValid() || Count <= 0) return;
	// Strictly require valid Instigator owned by this player to prevent global cross-player broadcast leaks (AUD-P0-02).
	if (!IsValid(Instigator) || !IsActorOwnedByComponent(Instigator, this)) return;
	ReportGameplayEvent(EventTag, Count, TargetTag);
}

void USDQ_PlayerQuestComponent::HandleSubsystemLocationReached(AActor* Instigator, AActor* Volume, FGameplayTag LocationTag)
{
	(void)Volume;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !LocationTag.IsValid()) return;
	// Strictly require valid Instigator owned by this player (AUD-P0-02).
	if (!IsValid(Instigator) || !IsActorOwnedByComponent(Instigator, this)) return;
	ReportLocationReached(LocationTag);
}

bool USDQ_PlayerQuestComponent::ReportGameplayEvent(FGameplayTag EventTag, int32 Count, FGameplayTag TargetTag)
{
	if (!EventTag.IsValid() || Count <= 0 || !GetOwner() || !GetOwner()->HasAuthority()) return false;

	// Snapshot quest list before iterating so completing/starting quests mid-loop cannot corrupt indices (AUD-P0-02).
	TArray<TObjectPtr<USDQ_QuestAsset>> SnapshotQuests;
	SnapshotQuests.Reserve(ActivePersonalQuests.Items.Num());
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (USDQ_QuestAsset* Asset = Entry.TryGetLoadedQuestAsset(GetWorld()))
		{
			SnapshotQuests.AddUnique(Asset);
		}
	}

	bool bHandledAny = false;
	for (USDQ_QuestAsset* QuestAsset : SnapshotQuests)
	{
		FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
		if (!Entry) continue;

		bool bCurrentStageMatched = false;
		const FGameplayTag SavedCurrentStage = Entry->CurrentStageTag;
		TArray<TObjectPtr<USDQ_QuestObjective>> CachedObjectives = Entry->ActiveObjectives;
		for (USDQ_QuestObjective* Obj : CachedObjectives)
		{
			UQuestObjective_GameplayEvent* GE = Cast<UQuestObjective_GameplayEvent>(Obj);
			if (!GE || GE->IsCompleted() || !GE->EventTag.IsValid() || !EventTag.MatchesTag(GE->EventTag)) continue;
			if (GE->TargetTag.IsValid() && (!TargetTag.IsValid() || !TargetTag.MatchesTag(GE->TargetTag))) continue;

			bCurrentStageMatched = true;
			bHandledAny = true;
			GE->SetProgress(FMath::Min(GE->GetProgress() + Count, FMath::Max(1, GE->RequiredCount)));

			FSDQ_QuestStateEntry* Cur = GetActiveQuestEntry(QuestAsset);
			if (!Cur || Cur->CurrentStageTag != SavedCurrentStage) break;
		}

		if (bCurrentStageMatched)
		{
			if (GetActiveQuestEntry(QuestAsset)) EvaluateTransitions(QuestAsset);
			continue;
		}

		// Re-locate current index for out-of-order skip check.
		int32 LiveIndex = INDEX_NONE;
		for (int32 Idx = 0; Idx < ActivePersonalQuests.Items.Num(); ++Idx)
		{
			if (AreQuestAssetsEquivalent(QuestAsset, ActivePersonalQuests.Items[Idx].TryGetLoadedQuestAsset(GetWorld()), ActivePersonalQuests.Items[Idx].QuestGuid))
			{
				LiveIndex = Idx;
				break;
			}
		}
		if (LiveIndex != INDEX_NONE && TryOutOfOrderStageSkipForEvent(LiveIndex, EventTag, TargetTag, Count, false))
		{
			bHandledAny = true;
		}
	}

	return bHandledAny;
}

bool USDQ_PlayerQuestComponent::ReportLocationReached(FGameplayTag LocationTag)
{
	if (!LocationTag.IsValid() || !GetOwner() || !GetOwner()->HasAuthority()) return false;

	TArray<TObjectPtr<USDQ_QuestAsset>> SnapshotQuests;
	SnapshotQuests.Reserve(ActivePersonalQuests.Items.Num());
	for (const FSDQ_QuestStateEntry& Entry : ActivePersonalQuests.Items)
	{
		if (USDQ_QuestAsset* Asset = Entry.TryGetLoadedQuestAsset(GetWorld()))
		{
			SnapshotQuests.AddUnique(Asset);
		}
	}

	bool bHandledAny = false;
	for (USDQ_QuestAsset* QuestAsset : SnapshotQuests)
	{
		FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
		if (!Entry) continue;

		bool bCurrentStageMatched = false;
		const FGameplayTag SavedCurrentStage = Entry->CurrentStageTag;
		TArray<TObjectPtr<USDQ_QuestObjective>> CachedObjectives = Entry->ActiveObjectives;
		for (USDQ_QuestObjective* Obj : CachedObjectives)
		{
			UQuestObjective_ReachLocation* RL = Cast<UQuestObjective_ReachLocation>(Obj);
			if (!RL || RL->IsCompleted() || !RL->GetTargetLocationTag().IsValid() || !LocationTag.MatchesTag(RL->GetTargetLocationTag())) continue;

			bCurrentStageMatched = true;
			bHandledAny = true;
			RL->SetProgress(1);

			FSDQ_QuestStateEntry* Cur = GetActiveQuestEntry(QuestAsset);
			if (!Cur || Cur->CurrentStageTag != SavedCurrentStage) break;
		}

		if (bCurrentStageMatched)
		{
			if (GetActiveQuestEntry(QuestAsset)) EvaluateTransitions(QuestAsset);
			continue;
		}

		int32 LiveIndex = INDEX_NONE;
		for (int32 Idx = 0; Idx < ActivePersonalQuests.Items.Num(); ++Idx)
		{
			if (AreQuestAssetsEquivalent(QuestAsset, ActivePersonalQuests.Items[Idx].TryGetLoadedQuestAsset(GetWorld()), ActivePersonalQuests.Items[Idx].QuestGuid))
			{
				LiveIndex = Idx;
				break;
			}
		}
		if (LiveIndex != INDEX_NONE && TryOutOfOrderStageSkipForEvent(LiveIndex, LocationTag, FGameplayTag(), 1, true))
		{
			bHandledAny = true;
		}
	}

	return bHandledAny;
}

bool USDQ_PlayerQuestComponent::TryOutOfOrderStageSkipForEvent(int32 InstanceIndex, FGameplayTag InEventTag, FGameplayTag InTargetTag, int32 Count, bool bIsLocationEvent)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableOutOfOrderStageSkip) return false;
	if (!ActivePersonalQuests.Items.IsValidIndex(InstanceIndex)) return false;

	FSDQ_QuestStateEntry& Entry = ActivePersonalQuests.Items[InstanceIndex];
	USDQ_QuestAsset* QuestAsset = Entry.TryGetLoadedQuestAsset(GetWorld());
	if (!QuestAsset) return false;

	// BFS across reachable downstream stages while respecting Transition.Conditions and intermediate skip gates (AUD-P1-04).
	TArray<FGameplayTag> Queue;
	TSet<FGameplayTag> Visited;
	Queue.Add(Entry.CurrentStageTag);
	Visited.Add(Entry.CurrentStageTag);

	FGameplayTag FoundTargetStageTag = FGameplayTag::EmptyTag;

	while (!Queue.IsEmpty())
	{
		const FGameplayTag CurrentSearchTag = Queue[0];
		Queue.RemoveAt(0);

		const FSDQ_QuestStageDef* CurrentSearchDef = QuestAsset->Stages.Find(CurrentSearchTag);
		if (!CurrentSearchDef) continue;

		for (const FSDQ_QuestTransition& Transition : CurrentSearchDef->Transitions)
		{
			// Do not traverse edges whose branch conditions are unsatisfied (prevents jumping into locked branches).
			if (!Transition.Conditions.IsEmpty() && !SDQ_AreQuestConditionsSatisfied(Transition.Conditions, this)) continue;

			FGameplayTag NextTag = Transition.TargetStageGuid.IsValid()
				? QuestAsset->ResolveStageTag(Transition.TargetStageGuid)
				: Transition.TargetStageTag;
			if (!NextTag.IsValid()) NextTag = Transition.TargetStageTag;

			if (!NextTag.IsValid() || Visited.Contains(NextTag)) continue;
			Visited.Add(NextTag);

			const FSDQ_QuestStageDef* CandidateDef = QuestAsset->Stages.Find(NextTag);
			if (!CandidateDef) continue;

			// Stop traversal past any gate stage that explicitly disallows out-of-order skipping (AUD-P1-04).
			if (!CandidateDef->bAllowOutOfOrderSkipToStage) continue;

			bool bCandidateMatches = false;
			for (const TObjectPtr<USDQ_QuestObjective>& Obj : CandidateDef->Objectives)
			{
				if (!Obj) continue;
				if (bIsLocationEvent)
				{
					if (const UQuestObjective_ReachLocation* RL = Cast<UQuestObjective_ReachLocation>(Obj))
					{
						if (RL->GetTargetLocationTag().IsValid() && InEventTag.MatchesTag(RL->GetTargetLocationTag()))
						{
							bCandidateMatches = true;
							break;
						}
					}
				}
				else
				{
					if (const UQuestObjective_GameplayEvent* GE = Cast<UQuestObjective_GameplayEvent>(Obj))
					{
						if (GE->EventTag.IsValid() && InEventTag.MatchesTag(GE->EventTag))
						{
							if (!GE->TargetTag.IsValid() || (InTargetTag.IsValid() && InTargetTag.MatchesTag(GE->TargetTag)))
							{
								bCandidateMatches = true;
								break;
							}
						}
					}
				}
			}

			if (bCandidateMatches)
			{
				FoundTargetStageTag = NextTag;
				break;
			}

			Queue.Add(NextTag);
		}

		if (FoundTargetStageTag.IsValid()) break;
	}

	if (!FoundTargetStageTag.IsValid()) return false;

	UE_LOG(LogSDQ, Log, TEXT("PQC OutOfOrderSkip: Quest [%s] skipping from [%s] to [%s] due to direct event trigger [%s]"),
		*QuestAsset->GetName(), *Entry.CurrentStageTag.ToString(), *FoundTargetStageTag.ToString(), *InEventTag.ToString());

	if (!Internal_ChangeStageSingleStep(QuestAsset, FoundTargetStageTag)) return false;

	FSDQ_QuestStateEntry* NewEntry = GetActiveQuestEntry(QuestAsset);
	if (!NewEntry) return true;

	TArray<TObjectPtr<USDQ_QuestObjective>> CachedObjectives = NewEntry->ActiveObjectives;
	const FGameplayTag TargetStageSaved = NewEntry->CurrentStageTag;
	for (USDQ_QuestObjective* Obj : CachedObjectives)
	{
		if (!Obj || Obj->IsCompleted()) continue;
		if (bIsLocationEvent)
		{
			if (UQuestObjective_ReachLocation* RL = Cast<UQuestObjective_ReachLocation>(Obj))
			{
				if (RL->GetTargetLocationTag().IsValid() && InEventTag.MatchesTag(RL->GetTargetLocationTag()))
				{
					RL->SetProgress(1);
					FSDQ_QuestStateEntry* Cur = GetActiveQuestEntry(QuestAsset);
					if (!Cur || Cur->CurrentStageTag != TargetStageSaved) break;
				}
			}
		}
		else
		{
			if (UQuestObjective_GameplayEvent* GE = Cast<UQuestObjective_GameplayEvent>(Obj))
			{
				if (GE->EventTag.IsValid() && InEventTag.MatchesTag(GE->EventTag))
				{
					if (!GE->TargetTag.IsValid() || (InTargetTag.IsValid() && InTargetTag.MatchesTag(GE->TargetTag)))
					{
						GE->SetProgress(FMath::Min(GE->GetProgress() + Count, FMath::Max(1, GE->RequiredCount)));
						FSDQ_QuestStateEntry* Cur = GetActiveQuestEntry(QuestAsset);
						if (!Cur || Cur->CurrentStageTag != TargetStageSaved) break;
					}
				}
			}
		}
	}

	if (GetActiveQuestEntry(QuestAsset))
	{
		EvaluateTransitions(QuestAsset);
		GetOwner()->ForceNetUpdate();
		OnQuestUpdated.Broadcast(QuestAsset);
	}

	return true;
}

// ═══════════════════════════════════════════════════════════════════
// Runtime Dynamic Quests (Owner-Only Tracking & Validated Server RPCs)
// ═══════════════════════════════════════════════════════════════════

void USDQ_PlayerQuestComponent::RequestPublishDynamicQuest(const FSDQ_DynamicQuestPublishRequest& Request)
{
	if (!GetOwner()) return;
	if (!GetOwner()->HasAuthority())
	{
		Server_RequestPublishDynamicQuest(Request);
		return;
	}
	Server_RequestPublishDynamicQuest_Implementation(Request);
}

void USDQ_PlayerQuestComponent::RequestAcceptDynamicQuest(const FGuid& QuestId)
{
	if (!GetOwner() || !QuestId.IsValid()) return;
	if (!GetOwner()->HasAuthority())
	{
		Server_RequestAcceptDynamicQuest(QuestId);
		return;
	}
	Server_RequestAcceptDynamicQuest_Implementation(QuestId);
}

void USDQ_PlayerQuestComponent::RequestCancelOrAbandonDynamicQuest(const FGuid& QuestId, const FString& Reason)
{
	if (!GetOwner() || !QuestId.IsValid()) return;
	if (!GetOwner()->HasAuthority())
	{
		Server_RequestCancelOrAbandonDynamicQuest(QuestId, Reason);
		return;
	}
	Server_RequestCancelOrAbandonDynamicQuest_Implementation(QuestId, Reason);
}

void USDQ_PlayerQuestComponent::RequestTurnInDynamicQuest(const FGuid& QuestId)
{
	if (!GetOwner() || !QuestId.IsValid()) return;
	if (!GetOwner()->HasAuthority())
	{
		Server_RequestTurnInDynamicQuest(QuestId);
		return;
	}
	Server_RequestTurnInDynamicQuest_Implementation(QuestId);
}

void USDQ_PlayerQuestComponent::SetTrackedDynamicQuest(const FGuid& QuestId)
{
	if (!GetOwner()) return;

	if (!GetOwner()->HasAuthority())
	{
		if (QuestId.IsValid() && (TrackedQuest != nullptr || TrackedQuestGuid.IsValid()))
		{
			TrackedQuest = nullptr;
			TrackedQuestGuid.Invalidate();
			OnTrackedQuestChanged.Broadcast(nullptr);
		}
		if (TrackedDynamicQuestGuid != QuestId)
		{
			TrackedDynamicQuestGuid = QuestId;
			OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
			OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
		}
		Server_SetTrackedDynamicQuest(QuestId);
		return;
	}

	FGuid EffectiveGuid = QuestId;
	if (EffectiveGuid.IsValid())
	{
		const USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
		const FSDQ_DynamicQuestEntry* Entry = WQC ? WQC->FindDynamicQuestPtr(EffectiveGuid) : nullptr;
		if (!Entry || !Entry->IsActiveStatus())
		{
			EffectiveGuid.Invalidate();
		}
	}

	if (EffectiveGuid.IsValid() && (TrackedQuest != nullptr || TrackedQuestGuid.IsValid()))
	{
		TrackedQuest = nullptr;
		TrackedQuestGuid.Invalidate();
		OnTrackedQuestChanged.Broadcast(nullptr);
	}

	if (TrackedDynamicQuestGuid != EffectiveGuid)
	{
		TrackedDynamicQuestGuid = EffectiveGuid;
		GetOwner()->ForceNetUpdate();
		OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
		OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
	}
}

void USDQ_PlayerQuestComponent::RestoreTrackedDynamicQuestGuid(const FGuid& SavedGuid)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	FGuid EffectiveGuid = SavedGuid;
	if (EffectiveGuid.IsValid())
	{
		const USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
		const FSDQ_DynamicQuestEntry* Entry = WQC ? WQC->FindDynamicQuestPtr(EffectiveGuid) : nullptr;
		if (!Entry || !Entry->IsActiveStatus())
		{
			EffectiveGuid.Invalidate();
		}
	}

	if (EffectiveGuid.IsValid() && (TrackedQuest != nullptr || TrackedQuestGuid.IsValid()))
	{
		TrackedQuest = nullptr;
		TrackedQuestGuid.Invalidate();
		OnTrackedQuestChanged.Broadcast(nullptr);
	}

	if (TrackedDynamicQuestGuid != EffectiveGuid)
	{
		TrackedDynamicQuestGuid = EffectiveGuid;
		GetOwner()->ForceNetUpdate();
		OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
		OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
	}
}

void USDQ_PlayerQuestComponent::OnRep_TrackedDynamicQuestGuid()
{
	OnTrackedDynamicQuestChanged.Broadcast(TrackedDynamicQuestGuid);
	OnTrackedDynamicQuestChangedNative.Broadcast(TrackedDynamicQuestGuid);
}

bool USDQ_PlayerQuestComponent::Server_RequestPublishDynamicQuest_Validate(const FSDQ_DynamicQuestPublishRequest& Request)
{
	return CheckServerRpcRateLimit()
		&& Request.Title.Len() <= FSDQ_DynamicQuestLimits::MaxTitleLength * 2
		&& Request.Description.Len() <= FSDQ_DynamicQuestLimits::MaxDescriptionLength * 2
		&& Request.ObjectiveItemQuery.Len() <= FSDQ_DynamicQuestLimits::MaxItemQueryLength * 2
		&& Request.BountyCrimeReason.Len() <= FSDQ_DynamicQuestLimits::MaxReasonLength * 2
		&& FMath::IsFinite(Request.DeadlineSimTimeHours);
}

void USDQ_PlayerQuestComponent::Server_RequestPublishDynamicQuest_Implementation(const FSDQ_DynamicQuestPublishRequest& Request)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	if (Request.bIsOfficialTownBounty || Request.Category == ESDQ_DynamicQuestCategory::BountyWanted)
	{
		Client_NotifyDynamicQuestActionResult(FGuid(), false, TEXT("OfficialTownBountyForbiddenForPlayer"));
		return;
	}

	USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
	if (!WQC)
	{
		Client_NotifyDynamicQuestActionResult(FGuid(), false, TEXT("WorldQuestComponentMissing"));
		return;
	}

	FSDQ_DynamicQuestPublishRequest SafeRequest = Request;
	SafeRequest.bIsOfficialTownBounty = false;

	FText DisplayName;
	const FName PlayerEntityId = WQC->ResolvePlayerEntityId(Cast<APlayerState>(GetOwner()), DisplayName);

	FGuid NewQuestId;
	FString Error;
	const bool bPublished = WQC->PublishDynamicQuest(
		SafeRequest,
		PlayerEntityId,
		DisplayName,
		/*bIssuerIsPlayer=*/true,
		/*CurrentSimTimeHours=*/0.0,
		NewQuestId,
		Error);

	Client_NotifyDynamicQuestActionResult(NewQuestId, bPublished, bPublished ? TEXT("Published") : Error);
}

bool USDQ_PlayerQuestComponent::Server_RequestAcceptDynamicQuest_Validate(const FGuid& QuestId)
{
	return QuestId.IsValid() && CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_RequestAcceptDynamicQuest_Implementation(const FGuid& QuestId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
	if (!WQC)
	{
		Client_NotifyDynamicQuestActionResult(QuestId, false, TEXT("WorldQuestComponentMissing"));
		return;
	}

	FText DisplayName;
	const FName PlayerEntityId = WQC->ResolvePlayerEntityId(Cast<APlayerState>(GetOwner()), DisplayName);

	FString Error;
	const bool bAccepted = WQC->AcceptDynamicQuest(
		QuestId,
		PlayerEntityId,
		DisplayName,
		/*bAssigneeIsPlayer=*/true,
		Error);

	if (bAccepted)
	{
		const bool bShouldAutoTrack = USDQ_DeveloperSettings::GetActiveConfig().bAutoTrackNewPersonalQuest
			|| (!TrackedQuest && !TrackedDynamicQuestGuid.IsValid());
		if (bShouldAutoTrack)
		{
			SetTrackedDynamicQuest(QuestId);
		}
	}

	Client_NotifyDynamicQuestActionResult(QuestId, bAccepted, bAccepted ? TEXT("Accepted") : Error);
}

bool USDQ_PlayerQuestComponent::Server_RequestCancelOrAbandonDynamicQuest_Validate(const FGuid& QuestId, const FString& Reason)
{
	return QuestId.IsValid()
		&& Reason.Len() <= FSDQ_DynamicQuestLimits::MaxReasonLength * 2
		&& CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_RequestCancelOrAbandonDynamicQuest_Implementation(const FGuid& QuestId, const FString& Reason)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
	if (!WQC)
	{
		Client_NotifyDynamicQuestActionResult(QuestId, false, TEXT("WorldQuestComponentMissing"));
		return;
	}

	FText DisplayName;
	const FName PlayerEntityId = WQC->ResolvePlayerEntityId(Cast<APlayerState>(GetOwner()), DisplayName);

	ESDQ_DynamicQuestStatus OutStatus = ESDQ_DynamicQuestStatus::Cancelled;
	FString Error;
	const bool bUpdated = WQC->CancelOrAbandonDynamicQuest(QuestId, PlayerEntityId, Reason, OutStatus, Error);

	if (bUpdated && TrackedDynamicQuestGuid == QuestId)
	{
		SetTrackedDynamicQuest(FGuid());
	}

	Client_NotifyDynamicQuestActionResult(
		QuestId,
		bUpdated,
		bUpdated ? (OutStatus == ESDQ_DynamicQuestStatus::Open ? TEXT("Abandoned") : TEXT("Cancelled")) : Error);
}

bool USDQ_PlayerQuestComponent::Server_RequestTurnInDynamicQuest_Validate(const FGuid& QuestId)
{
	return QuestId.IsValid() && CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_RequestTurnInDynamicQuest_Implementation(const FGuid& QuestId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	USDQ_WorldQuestComponent* WQC = USDQ_WorldQuestComponent::Get(GetWorld());
	if (!WQC)
	{
		Client_NotifyDynamicQuestActionResult(QuestId, false, TEXT("WorldQuestComponentMissing"));
		return;
	}

	APlayerState* PS = Cast<APlayerState>(GetOwner());
	FText DisplayName;
	const FName PlayerEntityId = WQC->ResolvePlayerEntityId(PS, DisplayName);
	AActor* TurnInActor = (PS && PS->GetPawn()) ? static_cast<AActor*>(PS->GetPawn()) : GetOwner();

	FSDQ_DynamicQuestSettlementResult Settlement;
	const bool bCompleted = WQC->RequestTurnInDynamicQuest(QuestId, TurnInActor, PlayerEntityId, Settlement);

	if (bCompleted && TrackedDynamicQuestGuid == QuestId)
	{
		SetTrackedDynamicQuest(FGuid());
	}

	const FString FeedbackMsg = bCompleted
		? (Settlement.ResolutionNote.IsEmpty() ? TEXT("Completed") : Settlement.ResolutionNote)
		: (Settlement.ResolutionNote.IsEmpty() ? Settlement.ErrorCode : Settlement.ResolutionNote);
	Client_NotifyDynamicQuestActionResult(QuestId, bCompleted, FeedbackMsg);
}

bool USDQ_PlayerQuestComponent::Server_SetTrackedDynamicQuest_Validate(const FGuid& QuestId)
{
	(void)QuestId;
	return CheckServerRpcRateLimit();
}

void USDQ_PlayerQuestComponent::Server_SetTrackedDynamicQuest_Implementation(const FGuid& QuestId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	SetTrackedDynamicQuest(QuestId);
}

void USDQ_PlayerQuestComponent::Client_NotifyDynamicQuestActionResult_Implementation(
	const FGuid& QuestId,
	bool bSuccess,
	const FString& Message)
{
	OnDynamicQuestActionFeedback.Broadcast(QuestId, bSuccess, Message);
	OnDynamicQuestActionFeedbackNative.Broadcast(QuestId, bSuccess, Message);
}
