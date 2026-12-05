// Copyright @Xilan

#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/Submodules/SDQ_NarrativeBlackboardHelper.h"
#include "Components/Submodules/SDQ_QuestRuntimeEngine.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Net/UnrealNetwork.h"
#include "Data/SDQ_QuestAsset.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Solvers/SDQ_QuestStateSolvers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"

namespace
{
using SDQ::QuestStateSolvers::AreQuestAssetsEquivalent;

void PopulateContextFromPlayerActor(AActor* PlayerActor, FSDQ_NarrativeExecutionContext& OutContext)
{
	if (!IsValid(PlayerActor)) return;

	if (APlayerController* PC = Cast<APlayerController>(PlayerActor))
	{
		OutContext.PlayerController = PC;
		OutContext.PlayerState = PC->PlayerState;
		OutContext.PlayerQuestComponent = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC);
		OutContext.Interactor = PC->GetPawn() ? static_cast<AActor*>(PC->GetPawn()) : static_cast<AActor*>(PC);
		return;
	}
	if (APlayerState* PS = Cast<APlayerState>(PlayerActor))
	{
		OutContext.PlayerState = PS;
		OutContext.PlayerController = PS->GetPlayerController();
		OutContext.PlayerQuestComponent = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PS);
		OutContext.Interactor = PS->GetPawn() ? static_cast<AActor*>(PS->GetPawn()) : static_cast<AActor*>(PS);
		return;
	}
	if (APawn* Pawn = Cast<APawn>(PlayerActor))
	{
		OutContext.Interactor = Pawn;
		OutContext.PlayerState = Pawn->GetPlayerState();
		OutContext.PlayerController = Cast<APlayerController>(Pawn->GetController());
		OutContext.PlayerQuestComponent = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Pawn);
		return;
	}

	OutContext.Interactor = PlayerActor;
	OutContext.PlayerQuestComponent = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PlayerActor);
}

bool ExecuteStageEnterActionsWorld(
	const FSDQ_QuestStageDef* StageDef,
	USDQ_WorldQuestComponent* QuestComponent,
	USDQ_QuestAsset* QuestAsset,
	AActor* InstigatorActor)
{
	if (!StageDef || StageDef->OnEnterActions.IsEmpty()) return true;
	if (!QuestComponent || !QuestComponent->GetOwner() || !QuestComponent->GetOwner()->HasAuthority()) return false;

	auto RunForContext = [StageDef, QuestAsset](const FSDQ_NarrativeExecutionContext& Context) -> bool
	{
		const FSDQ_ActionBatchResult Result = SDQ_ExecuteActionBatch(
			StageDef->OnEnterActions,
			Context,
			ESDQ_ActionExecutionDomain::Authority);
		if (!Result.bSucceeded)
		{
			UE_LOG(LogSDQ, Warning,
				TEXT("WQC stage OnEnter action batch aborted for quest [%s]: %s"),
				QuestAsset ? *QuestAsset->GetName() : TEXT("None"),
				*Result.FailureReason.ToString());
			return false;
		}
		if (Result.SkippedCount > 0)
		{
			UE_LOG(LogSDQ, Verbose,
				TEXT("WQC stage OnEnter action batch skipped %d action(s) for quest [%s]."),
				Result.SkippedCount,
				QuestAsset ? *QuestAsset->GetName() : TEXT("None"));
		}
		return true;
	};

	auto MakeBaseContext = [QuestAsset, QuestComponent]() -> FSDQ_NarrativeExecutionContext
	{
		FSDQ_NarrativeExecutionContext Context;
		Context.QuestAsset = QuestAsset;
		Context.WorldQuestComponent = QuestComponent;
		Context.QuestScope = ESDQ_QuestScope::World;
		Context.bAuthority = true;
		Context.Interactor = QuestComponent->GetOwner();
		return Context;
	};

	if (StageDef->WorldActionTargetPolicy == ESDQ_WorldQuestActionTargetPolicy::WorldOnly) return RunForContext(MakeBaseContext());

	if (StageDef->WorldActionTargetPolicy == ESDQ_WorldQuestActionTargetPolicy::AllConnectedPlayers)
	{
		bool bExecutedForAnyPlayer = false;
		if (const UWorld* World = QuestComponent->GetWorld())
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				if (!IsValid(PC)) continue;
				bExecutedForAnyPlayer = true;
				FSDQ_NarrativeExecutionContext Context = MakeBaseContext();
				PopulateContextFromPlayerActor(PC, Context);
				if (!RunForContext(Context)) return false;
			}
		}
		if (!bExecutedForAnyPlayer) return RunForContext(MakeBaseContext());
		return true;
	}

	// TriggeringPlayer policy: use explicit InstigatorActor when supplied; fall back safely to WorldOnly
	// (never arbitrarily pick PlayerController 0 in multiplayer).
	FSDQ_NarrativeExecutionContext Context = MakeBaseContext();
	if (IsValid(InstigatorActor))
	{
		PopulateContextFromPlayerActor(InstigatorActor, Context);
	}
	return RunForContext(Context);
}
}

USDQ_WorldQuestComponent::USDQ_WorldQuestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	ActiveQuests.OwningComponent = this;
	DynamicQuests.OwningComponent = this;
}

void USDQ_WorldQuestComponent::OnRegister()
{
	Super::OnRegister();
	ActiveQuests.OwningComponent = this;
	DynamicQuests.OwningComponent = this;
}

void USDQ_WorldQuestComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USDQ_WorldQuestComponent, ActiveQuests);
	DOREPLIFETIME(USDQ_WorldQuestComponent, DynamicQuests);
	DOREPLIFETIME(USDQ_WorldQuestComponent, CompletedQuests);
	DOREPLIFETIME(USDQ_WorldQuestComponent, PlayedDialogueGuids);
	DOREPLIFETIME(USDQ_WorldQuestComponent, NarrativeFlags);
	DOREPLIFETIME(USDQ_WorldQuestComponent, NarrativeInts);
}

void USDQ_WorldQuestComponent::BeginPlay()
{
	Super::BeginPlay();

	ActiveQuests.OwningComponent = this;
	DynamicQuests.OwningComponent = this;

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ActiveQuests.MarkArrayDirty();
		DynamicQuests.MarkArrayDirty();
	}
	else
	{
		SyncAllReplicatedQuestsOnClientBeginPlay();
	}
	RefreshStageDeadlineTimer();
}

void USDQ_WorldQuestComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void USDQ_WorldQuestComponent::SyncAllReplicatedQuestsOnClientBeginPlay()
{
	TArray<FSoftObjectPath> PathsToLoad;
	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld()))
		{
			Entry.CachedQuestAsset = Loaded;
			SyncClientObjectives(&Entry);
			OnQuestUpdated.Broadcast(Loaded);
		}
		else if (!Entry.QuestAsset.IsNull())
		{
			PathsToLoad.AddUnique(Entry.QuestAsset.ToSoftObjectPath());
		}
	}

	if (PathsToLoad.IsEmpty()) return;

	const TWeakObjectPtr<USDQ_WorldQuestComponent> WeakThis(this);
	FStreamableManager& Manager = UAssetManager::GetStreamableManager();
	Manager.RequestAsyncLoad(
		PathsToLoad,
		FStreamableDelegate::CreateLambda([WeakThis]()
		{
			USDQ_WorldQuestComponent* Self = WeakThis.Get();
			if (!Self) return;
			for (FSDQ_QuestStateEntry& Entry : Self->ActiveQuests.Items)
			{
				if (USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(Self->GetWorld()))
				{
					Entry.CachedQuestAsset = Loaded;
					Self->SyncClientObjectives(&Entry);
					Self->OnQuestUpdated.Broadcast(Loaded);
				}
			}
		}));
}

void USDQ_WorldQuestComponent::OnRep_CompletedQuests()
{
	TArray<FSoftObjectPath> PathsToLoad;
	for (FSDQ_CompletedQuest& CQ : CompletedQuests)
	{
		USDQ_QuestAsset* Loaded = CQ.TryGetLoadedQuestAsset(GetWorld());
		if (Loaded)
		{
			CQ.CachedQuestAsset = Loaded;
			// Authoritative completion arrived: unconditionally drop client prediction for this quest.
			PredictedQuestStates.Remove(Loaded);
			PredictedQuestStages.Remove(Loaded);
		}
		else if (!CQ.QuestAsset.IsNull())
		{
			PathsToLoad.AddUnique(CQ.QuestAsset.ToSoftObjectPath());
		}
	}

	if (PathsToLoad.Num() > 0)
	{
		TWeakObjectPtr<USDQ_WorldQuestComponent> WeakThis(this);
		FStreamableManager& Manager = UAssetManager::GetStreamableManager();
		Manager.RequestAsyncLoad(
			PathsToLoad,
			FStreamableDelegate::CreateLambda([WeakThis]()
			{
				USDQ_WorldQuestComponent* Self = WeakThis.Get();
				if (!Self) return;
				for (FSDQ_CompletedQuest& CQ : Self->CompletedQuests)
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

bool USDQ_WorldQuestComponent::HasPlayedDialogue(FGuid DialogueGuid) const
{
	return DialogueGuid.IsValid() && PlayedDialogueGuids.Contains(DialogueGuid);
}

bool USDQ_WorldQuestComponent::MarkDialoguePlayed(FGuid DialogueGuid)
{
	return SDQ::BlackboardHelper::MarkDialoguePlayed(this, PlayedDialogueGuids, DialogueGuid, OnDialogueMemoryChanged);
}

bool USDQ_WorldQuestComponent::RestorePlayedDialogueGuids(const TArray<FGuid>& SavedDialogueGuids)
{
	return SDQ::BlackboardHelper::RestorePlayedDialogues(this, PlayedDialogueGuids, SavedDialogueGuids, OnDialogueMemoryChanged);
}

void USDQ_WorldQuestComponent::OnRep_PlayedDialogueGuids()
{
	OnDialogueMemoryChanged.Broadcast(FGuid());
}

void USDQ_WorldQuestComponent::SetNarrativeFlag(FGameplayTag FlagTag, bool bValue)
{
	if (SDQ::BlackboardHelper::SetFlag(this, NarrativeFlags, LastSyncedNarrativeFlags, FlagTag, bValue, OnNarrativeFlagChanged))
	{
		EvaluateAllTransitions();
	}
}

bool USDQ_WorldQuestComponent::HasNarrativeFlag(FGameplayTag FlagTag) const
{
	return SDQ::BlackboardHelper::HasFlag(NarrativeFlags, FlagTag);
}

void USDQ_WorldQuestComponent::SetNarrativeInt(FGameplayTag IntTag, int32 Value)
{
	if (SDQ::BlackboardHelper::SetInt(this, NarrativeInts, LastSyncedNarrativeInts, IntTag, Value, OnNarrativeIntChanged))
	{
		EvaluateAllTransitions();
	}
}

int32 USDQ_WorldQuestComponent::GetNarrativeInt(FGameplayTag IntTag) const
{
	return SDQ::BlackboardHelper::GetInt(NarrativeInts, IntTag);
}

void USDQ_WorldQuestComponent::ModifyNarrativeInt(FGameplayTag IntTag, int32 Delta)
{
	if (!IntTag.IsValid() || Delta == 0 || !GetOwner() || !GetOwner()->HasAuthority()) return;
	SetNarrativeInt(IntTag, GetNarrativeInt(IntTag) + Delta);
}

void USDQ_WorldQuestComponent::OnRep_NarrativeFlags()
{
	SDQ::BlackboardHelper::BroadcastFlagDiff(NarrativeFlags, LastSyncedNarrativeFlags, OnNarrativeFlagChanged);
}

void USDQ_WorldQuestComponent::OnRep_NarrativeInts()
{
	SDQ::BlackboardHelper::BroadcastIntDiff(NarrativeInts, LastSyncedNarrativeInts, OnNarrativeIntChanged);
}

void USDQ_WorldQuestComponent::RestoreNarrativeFlags(const FGameplayTagContainer& InFlags)
{
	SDQ::BlackboardHelper::RestoreFlags(this, NarrativeFlags, LastSyncedNarrativeFlags, InFlags, OnNarrativeFlagChanged);
}

void USDQ_WorldQuestComponent::RestoreNarrativeInts(const TArray<FSDQ_NarrativeIntEntry>& InInts)
{
	SDQ::BlackboardHelper::RestoreInts(this, NarrativeInts, LastSyncedNarrativeInts, InInts, OnNarrativeIntChanged);
}

FSDQ_QuestStateEntry* USDQ_WorldQuestComponent::GetActiveQuestEntry(const USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset) return nullptr;
	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return &Entry;
	}
	return nullptr;
}

FGuid USDQ_WorldQuestComponent::FindQuestGuidForObjective(const USDQ_QuestObjective* Objective) const
{
	if (!Objective) return FGuid();
	for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (Entry.ActiveObjectives.Contains(Objective)) return Entry.QuestGuid;
	}
	return FGuid();
}

void USDQ_WorldQuestComponent::StartQuest(USDQ_QuestAsset* QuestAsset, AActor* InstigatorActor)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableWorldQuests) return;
	if (!GetOwner() || !GetOwner()->HasAuthority() || !QuestAsset) return;
	if (GetActiveQuestEntry(QuestAsset) != nullptr) return;

	const bool bHasSucceeded = CompletedQuests.ContainsByPredicate(
		[this, QuestAsset](const FSDQ_CompletedQuest& CQ)
		{
			return CQ.State == ESDQ_QuestState::Succeeded
				&& AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid);
		});
	if (bHasSucceeded) return;

	// Validate prerequisites and InitialStage BEFORE mutating CompletedQuests (AUD-P1-08).
	if (!SDQ::QuestRuntimeEngine::ArePrerequisitesSatisfied(QuestAsset, CompletedQuests, nullptr, TEXT("WQC::StartQuest"))) return;

	const FSDQ_QuestStageDef* InitialStage = QuestAsset->Stages.Find(QuestAsset->InitialStageTag);
	if (!InitialStage)
	{
		UE_LOG(LogSDQ, Warning,
			TEXT("WQC::StartQuest - Initial stage [%s] not found in quest [%s]."),
			*QuestAsset->InitialStageTag.ToString(),
			*QuestAsset->GetName());
		return;
	}

	CompletedQuests.RemoveAll(
		[this, QuestAsset](const FSDQ_CompletedQuest& CQ)
		{
			return AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid);
		});

	FSDQ_QuestStateEntry NewEntry;
	NewEntry.QuestAsset = QuestAsset;
	NewEntry.CachedQuestAsset = QuestAsset;
	NewEntry.CurrentStageTag = QuestAsset->InitialStageTag;
	NormalizeQuestEntryIdentity(NewEntry, QuestAsset);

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

	const int32 NewIndex = ActiveQuests.Items.Add(NewEntry);
	FSDQ_QuestStateEntry& AddedEntry = ActiveQuests.Items[NewIndex];
	InitializeStageDeadline(&AddedEntry, false);

	bool bActionsSucceeded = true;
	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		bActionsSucceeded = ExecuteStageEnterActionsWorld(InitialStage, this, QuestAsset, InstigatorActor);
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
		// Roll back newly started quest when AbortBatch initial actions fail (AUD-P1-03).
		for (int32 Idx = ActiveQuests.Items.Num() - 1; Idx >= 0; --Idx)
		{
			if (AreQuestAssetsEquivalent(QuestAsset, ActiveQuests.Items[Idx].TryGetLoadedQuestAsset(GetWorld()), ActiveQuests.Items[Idx].QuestGuid))
			{
				CleanupStageObjectives(&ActiveQuests.Items[Idx]);
				ActiveQuests.Items.RemoveAt(Idx);
				ActiveQuests.MarkArrayDirty();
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
			CompleteQuest(QuestAsset, InitialStage->QuestStateIfReachingThisStage);
			return;
		}
	}

	if (FSDQ_QuestStateEntry* CurrentEntry = GetActiveQuestEntry(QuestAsset))
	{
		ActiveQuests.MarkItemDirty(*CurrentEntry);
		RefreshStageDeadlineTimer();
		GetOwner()->ForceNetUpdate();
		OnQuestUpdated.Broadcast(QuestAsset);
		EvaluateTransitions(QuestAsset);
	}
}

void USDQ_WorldQuestComponent::ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag, AActor* InstigatorActor)
{
	if (!ChangeStageSingleStep(QuestAsset, NewStageTag, InstigatorActor)) return;
	if (GetActiveQuestEntry(QuestAsset))
	{
		EvaluateTransitions(QuestAsset);
	}
}

bool USDQ_WorldQuestComponent::ChangeStageSingleStep(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag, AActor* InstigatorActor)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !QuestAsset) return false;

	FSDQ_QuestStateEntry* Entry = GetActiveQuestEntry(QuestAsset);
	if (!Entry) return false;

	const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(NewStageTag);
	if (!StageDef)
	{
		UE_LOG(LogSDQ, Warning, TEXT("WQC::ChangeStage: Stage [%s] not found in QuestAsset [%s]. Ignoring."),
			*NewStageTag.ToString(), *QuestAsset->GetName());
		return false;
	}

	const FGameplayTag PreviousStageTag = Entry->CurrentStageTag;

	// Execute OnEnterActions BEFORE tearing down current stage / completing so AbortBatch failures
	// cleanly leave the quest in its previous valid stage (AUD-P1-03).
	bool bActionsSucceeded = true;
	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		bActionsSucceeded = ExecuteStageEnterActionsWorld(StageDef, this, QuestAsset, InstigatorActor);
	}
	if (!bActionsSucceeded) return false;

	// Re-fetch entry in case an OnEnterAction already moved or completed this quest.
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
		CompleteQuest(QuestAsset, StageDef->QuestStateIfReachingThisStage);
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
			ActiveQuests.MarkItemDirty(*CurrentEntry);
			RefreshStageDeadlineTimer();
			GetOwner()->ForceNetUpdate();
			OnQuestUpdated.Broadcast(QuestAsset);
		}
	}
	return true;
}

void USDQ_WorldQuestComponent::CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState)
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

	bool bAlreadyCompleted = false;
	for (FSDQ_CompletedQuest& CQ : CompletedQuests)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid))
		{
			CQ = CompletedQuest;
			bAlreadyCompleted = true;
			break;
		}
	}
	if (!bAlreadyCompleted) CompletedQuests.Add(CompletedQuest);

	for (int32 i = 0; i < ActiveQuests.Items.Num(); ++i)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, ActiveQuests.Items[i].TryGetLoadedQuestAsset(GetWorld()), ActiveQuests.Items[i].QuestGuid))
		{
			ActiveQuests.Items.RemoveAt(i);
			ActiveQuests.MarkArrayDirty();
			break;
		}
	}

	RefreshStageDeadlineTimer();
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(QuestAsset);

	if (FinalState == ESDQ_QuestState::Succeeded && !QuestAsset->ItemRewards.IsEmpty())
	{
		if (UWorld* World = GetWorld())
		{
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				APlayerController* PC = It->Get();
				if (!IsValid(PC)) continue;
				UObject* InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(PC);
				if (!InvTarget && PC->GetPawn()) InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(PC->GetPawn());
				if (!InvTarget && PC->PlayerState) InvTarget = SDQ_DialogueResolvers::ResolveNarrativeInventoryFromObject(PC->PlayerState);

				SDQ::QuestRuntimeEngine::GrantQuestItemRewardsToTarget(
					QuestAsset,
					InvTarget,
					PC,
					OnQuestRewardDeliveryFailed,
					TEXT("WQC::CompleteQuest"));
			}
		}
	}
}

void USDQ_WorldQuestComponent::FailQuest(USDQ_QuestAsset* QuestAsset)
{
	CompleteQuest(QuestAsset, ESDQ_QuestState::Failed);
}

float USDQ_WorldQuestComponent::GetRemainingStageTimeSeconds(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset)
	{
		for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
		{
			if (Entry.StageDeadlineServerTime > 0.0) return SDQ_ComputeQuestRemainingTimeSeconds(Entry.StageDeadlineServerTime, GetServerQuestTimeSeconds());
		}
		return 0.0f;
	}

	for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return SDQ_ComputeQuestRemainingTimeSeconds(Entry.StageDeadlineServerTime, GetServerQuestTimeSeconds());
	}
	return 0.0f;
}

void USDQ_WorldQuestComponent::NormalizeQuestEntryIdentity(FSDQ_QuestStateEntry& Entry, USDQ_QuestAsset* QuestAsset) const
{
	SDQ::QuestStateSolvers::NormalizeQuestEntryIdentity(Entry, QuestAsset);
}

void USDQ_WorldQuestComponent::NormalizeCompletedQuestIdentity(FSDQ_CompletedQuest& CompletedQuest, USDQ_QuestAsset* QuestAsset) const
{
	SDQ::QuestStateSolvers::NormalizeCompletedQuestIdentity(CompletedQuest, QuestAsset);
}

double USDQ_WorldQuestComponent::GetServerQuestTimeSeconds() const
{
	return SDQ::QuestStateSolvers::GetServerQuestTimeSeconds(GetWorld());
}

void USDQ_WorldQuestComponent::InitializeStageDeadline(FSDQ_QuestStateEntry* Entry, bool bRestoringFromSave)
{
	SDQ::QuestStateSolvers::InitializeStageDeadline(Entry, this, bRestoringFromSave);
}

void USDQ_WorldQuestComponent::RefreshStageDeadlineTimer()
{
	UWorld* World = GetWorld();
	if (!World) return;
	World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	const double EarliestDeadline = SDQ::QuestRuntimeEngine::FindEarliestDeadline(ActiveQuests.Items);
	if (EarliestDeadline == TNumericLimits<double>::Max()) return;

	const float Delay = static_cast<float>(FMath::Max(0.01, EarliestDeadline - GetServerQuestTimeSeconds()));
	World->GetTimerManager().SetTimer(
		StageDeadlineTimerHandle,
		this,
		&USDQ_WorldQuestComponent::HandleStageDeadlineTimer,
		Delay,
		false);
}

void USDQ_WorldQuestComponent::HandleStageDeadlineTimer()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	TArray<TObjectPtr<USDQ_QuestAsset>> ExpiredQuests;
	SDQ::QuestRuntimeEngine::CollectExpiredQuests(
		ActiveQuests.Items,
		GetServerQuestTimeSeconds(),
		GetWorld(),
		ExpiredQuests);

	for (USDQ_QuestAsset* QuestAsset : ExpiredQuests)
	{
		HandleStageTimeout(QuestAsset);
	}
	RefreshStageDeadlineTimer();
}

void USDQ_WorldQuestComponent::HandleStageTimeout(USDQ_QuestAsset* QuestAsset)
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
		ChangeStage(QuestAsset, TimeoutTarget);
		return;
	}
	CompleteQuest(QuestAsset, ESDQ_QuestState::Failed);
}

void USDQ_WorldQuestComponent::CaptureQuestSaveData(
	TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
	TArray<FSDQ_CompletedQuest>& OutCompletedQuests) const
{
	SDQ::QuestStateSolvers::CaptureQuestSaveData(
		ActiveQuests.Items,
		CompletedQuests,
		GetWorld(),
		OutActiveQuests,
		OutCompletedQuests);
}

bool USDQ_WorldQuestComponent::RestoreQuestSaveData(
	const TArray<FSDQ_QuestStateEntry>& SavedActiveQuests,
	const TArray<FSDQ_CompletedQuest>& SavedCompletedQuests)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;

	TArray<FSDQ_QuestStateEntry> ValidatedActive;
	TArray<FSDQ_CompletedQuest> ValidatedCompleted;
	SDQ::QuestRuntimeEngine::ValidateAndFilterSaveData(
		SavedActiveQuests,
		SavedCompletedQuests,
		GetWorld(),
		TEXT("WQC"),
		ValidatedActive,
		ValidatedCompleted);

	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}
	ActiveQuests.Items = MoveTemp(ValidatedActive);
	ActiveQuests.OwningComponent = this;
	CompletedQuests = MoveTemp(ValidatedCompleted);

	{
		TGuardValue<bool> InitGuard(bIsInitializingStage, true);
		for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
		{
			RestoreLoadedObjectives(&Entry);
		}
	}

	ActiveQuests.MarkArrayDirty();
	RefreshStageDeadlineTimer();
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(nullptr);
	EvaluateAllTransitions();
	return true;
}

void USDQ_WorldQuestComponent::InitializeStageObjectives(FSDQ_QuestStateEntry* Entry)
{
	if (!Entry || !GetOwner() || !GetOwner()->HasAuthority()) return;
	SDQ::QuestRuntimeEngine::BuildStageObjectives(
		Entry,
		this,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.AddDynamic(this, &USDQ_WorldQuestComponent::OnObjectiveProgressChanged);
		});
}

void USDQ_WorldQuestComponent::RestoreLoadedObjectives(FSDQ_QuestStateEntry* Entry)
{
	if (!Entry) return;
	const bool bIsAuth = GetOwner() && GetOwner()->HasAuthority();
	SDQ::QuestRuntimeEngine::RestoreStageObjectives(
		Entry,
		this,
		bIsAuth,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.AddDynamic(this, &USDQ_WorldQuestComponent::OnObjectiveProgressChanged);
		});

	if (bIsAuth && Entry->StageDeadlineServerTime <= 0.0)
	{
		InitializeStageDeadline(Entry, true);
		RefreshStageDeadlineTimer();
	}
}

void USDQ_WorldQuestComponent::CleanupStageObjectives(FSDQ_QuestStateEntry* Entry)
{
	SDQ::QuestRuntimeEngine::CleanupStageObjectives(
		Entry,
		this,
		[this](USDQ_QuestObjective* Obj)
		{
			Obj->OnProgressChanged.RemoveDynamic(this, &USDQ_WorldQuestComponent::OnObjectiveProgressChanged);
		});
}

void USDQ_WorldQuestComponent::ClearAllActiveQuests()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		CleanupStageObjectives(&Entry);
	}
	ActiveQuests.Items.Empty();
	ActiveQuests.MarkArrayDirty();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(StageDeadlineTimerHandle);
	}
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(nullptr);
}

bool USDQ_WorldQuestComponent::HasCompletedQuest(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return false;
	for (const FSDQ_CompletedQuest& CQ : CompletedQuests)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid)) return true;
	}
	return false;
}

void USDQ_WorldQuestComponent::SyncClientObjectives(FSDQ_QuestStateEntry* Entry)
{
	if (!Entry) return;

	if (USDQ_QuestAsset* Loaded = Entry->TryGetLoadedQuestAsset(GetWorld()))
	{
		// Authoritative entry arrived: unconditionally clear local prediction cache (AUD-P1-05).
		PredictedQuestStages.Remove(Loaded);
		PredictedQuestStates.Remove(Loaded);
	}

	SDQ::QuestRuntimeEngine::SyncClientStageObjectives(Entry, this);
}

void USDQ_WorldQuestComponent::HandleReplicatedQuestRemove(FSDQ_QuestStateEntry& Entry)
{
	USDQ_QuestAsset* Loaded = Entry.TryGetLoadedQuestAsset(GetWorld());
	if (Loaded)
	{
		PredictedQuestStages.Remove(Loaded);
		PredictedQuestStates.Remove(Loaded);
	}
	CleanupStageObjectives(&Entry);
	OnQuestUpdated.Broadcast(Loaded);
}

void USDQ_WorldQuestComponent::OnObjectiveProgressChanged(USDQ_QuestObjective* Objective)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Objective) return;

	USDQ_QuestAsset* OwningQuest = nullptr;
	FSDQ_QuestStateEntry* FoundEntry = nullptr;

	for (FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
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

	ActiveQuests.MarkItemDirty(*FoundEntry);
	GetOwner()->ForceNetUpdate();
	OnQuestUpdated.Broadcast(OwningQuest);
	if (!bIsInitializingStage && OwningQuest)
	{
		EvaluateTransitions(OwningQuest);
	}
}

void USDQ_WorldQuestComponent::PredictStartQuest(const USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset) return;
	PredictedQuestStates.Add(const_cast<USDQ_QuestAsset*>(QuestAsset), ESDQ_QuestState::Active);
	PredictedQuestStages.Add(const_cast<USDQ_QuestAsset*>(QuestAsset), QuestAsset->InitialStageTag);
	OnQuestUpdated.Broadcast(const_cast<USDQ_QuestAsset*>(QuestAsset));
}

void USDQ_WorldQuestComponent::PredictChangeStage(const USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag)
{
	if (!QuestAsset) return;
	PredictedQuestStages.Add(const_cast<USDQ_QuestAsset*>(QuestAsset), NewStageTag);
	OnQuestUpdated.Broadcast(const_cast<USDQ_QuestAsset*>(QuestAsset));
}

void USDQ_WorldQuestComponent::ClearPrediction(const USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset) return;
	PredictedQuestStages.Remove(const_cast<USDQ_QuestAsset*>(QuestAsset));
	PredictedQuestStates.Remove(const_cast<USDQ_QuestAsset*>(QuestAsset));
	OnQuestUpdated.Broadcast(const_cast<USDQ_QuestAsset*>(QuestAsset));
}

ESDQ_QuestState USDQ_WorldQuestComponent::GetQuestState(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return ESDQ_QuestState::Unstarted;

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		if (const ESDQ_QuestState* PredictedState = PredictedQuestStates.Find(QuestAsset)) return *PredictedState;
		if (PredictedQuestStages.Contains(QuestAsset)) return ESDQ_QuestState::Active;
	}

	for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return ESDQ_QuestState::Active;
	}

	for (const FSDQ_CompletedQuest& CQ : CompletedQuests)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, CQ.TryGetLoadedQuestAsset(GetWorld()), CQ.QuestGuid)) return CQ.State;
	}

	return ESDQ_QuestState::Unstarted;
}

FGameplayTag USDQ_WorldQuestComponent::GetQuestStageTag(const USDQ_QuestAsset* QuestAsset) const
{
	if (!QuestAsset) return FGameplayTag::EmptyTag;

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		if (const FGameplayTag* PredictedTag = PredictedQuestStages.Find(QuestAsset)) return *PredictedTag;
	}

	for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
	{
		if (AreQuestAssetsEquivalent(QuestAsset, Entry.TryGetLoadedQuestAsset(GetWorld()), Entry.QuestGuid)) return Entry.CurrentStageTag;
	}

	return FGameplayTag::EmptyTag;
}

void USDQ_WorldQuestComponent::EvaluateAllTransitions()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	// Snapshot active quests before iterating so starting/completing quests mid-evaluation is safe (AUD-P0-05).
	TArray<TObjectPtr<USDQ_QuestAsset>> SnapshotQuests;
	SnapshotQuests.Reserve(ActiveQuests.Items.Num());
	for (const FSDQ_QuestStateEntry& Entry : ActiveQuests.Items)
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

void USDQ_WorldQuestComponent::EvaluateTransitions(USDQ_QuestAsset* QuestAsset)
{
	if (!QuestAsset || !GetOwner() || !GetOwner()->HasAuthority()) return;

	SDQ::QuestRuntimeEngine::RunIterativeTransitionLoop(
		QuestAsset,
		this,
		ActiveTransitionEvalQuestGuids,
		[this, QuestAsset]() { return GetActiveQuestEntry(QuestAsset); },
		[this, QuestAsset](FGameplayTag TargetStage) { return ChangeStageSingleStep(QuestAsset, TargetStage, nullptr); },
		[this, QuestAsset](ESDQ_QuestState FinalState) { CompleteQuest(QuestAsset, FinalState); },
		TEXT("WQC::EvaluateTransitions"));
}

// ═══════════════════════════════════════════════════════════════════
// Native Runtime Dynamic Quests & Official Bounties
// ═══════════════════════════════════════════════════════════════════

USDQ_WorldQuestComponent* USDQ_WorldQuestComponent::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;

	const UWorld* World = Cast<UWorld>(WorldContextObject);
	if (!World) World = WorldContextObject->GetWorld();
	if (!World && GEngine) World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	if (!World) return nullptr;

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return nullptr;
	return GS->FindComponentByClass<USDQ_WorldQuestComponent>();
}

FName USDQ_WorldQuestComponent::ResolvePlayerEntityId(const APlayerState* PlayerState, FText& OutDisplayName) const
{
	if (ResolvePlayerEntityIdNative.IsBound())
	{
		FText HostDisplayName;
		const FName HostEntityId = ResolvePlayerEntityIdNative.Execute(PlayerState, HostDisplayName);
		if (!HostEntityId.IsNone())
		{
			OutDisplayName = HostDisplayName.IsEmpty() ? FText::FromName(HostEntityId) : HostDisplayName;
			return HostEntityId;
		}
	}

	if (!PlayerState)
	{
		OutDisplayName = NSLOCTEXT("SDQ_DynamicQuest", "DefaultPlayerName", "Player");
		return FName(TEXT("Player_Local"));
	}

	const FString PlayerName = PlayerState->GetPlayerName();
	OutDisplayName = FText::FromString(PlayerName.IsEmpty() ? TEXT("Player") : PlayerName);

	if (PlayerState->GetUniqueId().IsValid())
	{
		return FName(*(TEXT("Player_") + PlayerState->GetUniqueId().ToString()));
	}
	if (!PlayerName.IsEmpty())
	{
		return FName(*(TEXT("Player_") + PlayerName));
	}
	if (PlayerState->GetPlayerId() != 0)
	{
		return FName(*FString::Printf(TEXT("PlayerId_%d"), PlayerState->GetPlayerId()));
	}
	return FName(*FString::Printf(TEXT("Player_Obj_%u"), PlayerState->GetUniqueID()));
}

bool USDQ_WorldQuestComponent::PublishDynamicQuest(
	const FSDQ_DynamicQuestPublishRequest& Request,
	FName IssuerEntityId,
	const FText& IssuerDisplayName,
	bool bIssuerIsPlayer,
	double CurrentSimTimeHours,
	FGuid& OutQuestId,
	FString& OutError)
{
	OutQuestId.Invalidate();
	OutError.Reset();

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("NotAuthority");
		return false;
	}
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableWorldQuests)
	{
		OutError = TEXT("WorldQuestsDisabled");
		return false;
	}
	if (IssuerEntityId.IsNone())
	{
		OutError = TEXT("InvalidIssuer");
		return false;
	}
	if (!Request.ValidateBasicFormat(&OutError)) return false;

	if (Request.Visibility == ESDQ_DynamicQuestVisibility::DirectOffer && Request.DirectOfferTargetEntityId == IssuerEntityId)
	{
		OutError = TEXT("CannotOfferToSelf");
		return false;
	}
	if (Request.Category == ESDQ_DynamicQuestCategory::BountyWanted && Request.ObjectiveTargetEntityId == IssuerEntityId)
	{
		OutError = TEXT("CannotBountySelf");
		return false;
	}

	int32 ActiveWorldCount = 0;
	int32 IssuerOpenCount = 0;
	for (const FSDQ_DynamicQuestEntry& Existing : DynamicQuests.Items)
	{
		if (Existing.IsActiveStatus()) ++ActiveWorldCount;
		if (Existing.IssuerEntityId == IssuerEntityId && Existing.Status == ESDQ_DynamicQuestStatus::Open) ++IssuerOpenCount;
	}

	if (ActiveWorldCount >= FSDQ_DynamicQuestLimits::MaxActiveDynamicQuestsWorldWide)
	{
		OutError = TEXT("WorldDynamicQuestCapReached");
		return false;
	}
	if (IssuerOpenCount >= FSDQ_DynamicQuestLimits::MaxOpenQuestsPerIssuer)
	{
		OutError = TEXT("IssuerOpenQuestCapReached");
		return false;
	}

	FSDQ_DynamicQuestEntry NewEntry;
	NewEntry.DynamicQuestId = FGuid::NewGuid();
	NewEntry.Title = Request.Title;
	NewEntry.Description = Request.Description;
	NewEntry.Category = Request.Category;
	NewEntry.Visibility = Request.Visibility;
	NewEntry.Status = ESDQ_DynamicQuestStatus::Open;
	NewEntry.BoardId = Request.BoardId;
	NewEntry.IssuerEntityId = IssuerEntityId;
	NewEntry.IssuerDisplayName = IssuerDisplayName.IsEmpty() ? FText::FromName(IssuerEntityId) : IssuerDisplayName;
	NewEntry.bIssuerIsPlayer = bIssuerIsPlayer;
	NewEntry.DirectOfferTargetEntityId = Request.DirectOfferTargetEntityId;
	NewEntry.ObjectiveTargetEntityId = Request.ObjectiveTargetEntityId;
	NewEntry.ObjectiveItemQuery = Request.ObjectiveItemQuery;
	NewEntry.RequiredQuantity = Request.RequiredQuantity;
	NewEntry.CurrentProgress = 0;
	NewEntry.PromisedRewardGold = Request.PromisedRewardGold;
	NewEntry.bIsOfficialTownBounty = Request.bIsOfficialTownBounty;
	NewEntry.BountyCrimeReason = Request.BountyCrimeReason;
	NewEntry.CreatedSimTimeHours = CurrentSimTimeHours;
	NewEntry.DeadlineSimTimeHours = Request.DeadlineSimTimeHours;
	NewEntry.SanitizeInPlace();

	FSDQ_DynamicQuestEntry& AddedEntry = DynamicQuests.Items.Add_GetRef(MoveTemp(NewEntry));
	DynamicQuests.OwningComponent = this;
	DynamicQuests.MarkItemDirty(AddedEntry);
	GetOwner()->ForceNetUpdate();

	OutQuestId = AddedEntry.DynamicQuestId;
	const FSDQ_DynamicQuestEntry PublishedSnapshot = AddedEntry;
	OnDynamicQuestPublishedNative.Broadcast(PublishedSnapshot);
	OnDynamicQuestsChanged.Broadcast(OutQuestId);
	OnDynamicQuestsChangedNative.Broadcast(OutQuestId);
	return true;
}

bool USDQ_WorldQuestComponent::AcceptDynamicQuest(
	const FGuid& QuestId,
	FName AssigneeEntityId,
	const FText& AssigneeDisplayName,
	bool bAssigneeIsPlayer,
	FString& OutError)
{
	OutError.Reset();
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("NotAuthority");
		return false;
	}
	if (!QuestId.IsValid() || AssigneeEntityId.IsNone())
	{
		OutError = TEXT("InvalidArguments");
		return false;
	}

	FSDQ_DynamicQuestEntry* Entry = FindDynamicQuestPtr(QuestId);
	if (!Entry)
	{
		OutError = TEXT("QuestNotFound");
		return false;
	}
	if (!Entry->IsOpenForAcceptance())
	{
		OutError = TEXT("QuestNotOpen");
		return false;
	}
	if (Entry->IssuerEntityId == AssigneeEntityId)
	{
		OutError = TEXT("CannotAcceptOwnQuest");
		return false;
	}
	if (Entry->Visibility == ESDQ_DynamicQuestVisibility::DirectOffer && Entry->DirectOfferTargetEntityId != AssigneeEntityId)
	{
		OutError = TEXT("NotDirectOfferTarget");
		return false;
	}
	if (Entry->Category == ESDQ_DynamicQuestCategory::BountyWanted && Entry->ObjectiveTargetEntityId == AssigneeEntityId)
	{
		OutError = TEXT("CannotAcceptOwnBounty");
		return false;
	}

	const ESDQ_DynamicQuestStatus OldStatus = Entry->Status;
	Entry->Status = ESDQ_DynamicQuestStatus::Accepted;
	Entry->AssigneeEntityId = AssigneeEntityId;
	Entry->AssigneeDisplayName = AssigneeDisplayName.IsEmpty() ? FText::FromName(AssigneeEntityId) : AssigneeDisplayName;
	Entry->bAssigneeIsPlayer = bAssigneeIsPlayer;

	DynamicQuests.MarkItemDirty(*Entry);
	GetOwner()->ForceNetUpdate();

	const FSDQ_DynamicQuestEntry Snapshot = *Entry;
	OnDynamicQuestStateChangedNative.Broadcast(Snapshot, OldStatus, Snapshot.Status);
	OnDynamicQuestsChanged.Broadcast(QuestId);
	OnDynamicQuestsChangedNative.Broadcast(QuestId);
	return true;
}

bool USDQ_WorldQuestComponent::UpdateDynamicQuestProgress(
	const FGuid& QuestId,
	int32 ProgressDelta,
	const FString& Note,
	bool bAbsoluteValue,
	FString& OutError)
{
	OutError.Reset();
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("NotAuthority");
		return false;
	}
	if (!QuestId.IsValid())
	{
		OutError = TEXT("InvalidQuestId");
		return false;
	}

	FSDQ_DynamicQuestEntry* Entry = FindDynamicQuestPtr(QuestId);
	if (!Entry)
	{
		OutError = TEXT("QuestNotFound");
		return false;
	}
	if (Entry->Status != ESDQ_DynamicQuestStatus::Accepted && Entry->Status != ESDQ_DynamicQuestStatus::ReadyToTurnIn)
	{
		OutError = TEXT("QuestNotAccepted");
		return false;
	}

	const ESDQ_DynamicQuestStatus OldStatus = Entry->Status;
	const int32 TargetQty = FMath::Max(1, Entry->RequiredQuantity);
	const int32 NewProgress = bAbsoluteValue ? ProgressDelta : (Entry->CurrentProgress + ProgressDelta);
	Entry->CurrentProgress = FMath::Clamp(NewProgress, 0, TargetQty);
	if (!Note.IsEmpty())
	{
		Entry->ResolutionNote = Note.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);
	}
	Entry->Status = (Entry->CurrentProgress >= TargetQty)
		? ESDQ_DynamicQuestStatus::ReadyToTurnIn
		: ESDQ_DynamicQuestStatus::Accepted;

	DynamicQuests.MarkItemDirty(*Entry);
	GetOwner()->ForceNetUpdate();

	const FSDQ_DynamicQuestEntry Snapshot = *Entry;
	if (OldStatus != Snapshot.Status)
	{
		OnDynamicQuestStateChangedNative.Broadcast(Snapshot, OldStatus, Snapshot.Status);
	}
	OnDynamicQuestsChanged.Broadcast(QuestId);
	OnDynamicQuestsChangedNative.Broadcast(QuestId);
	return true;
}

bool USDQ_WorldQuestComponent::ResolveDynamicQuest(
	const FGuid& QuestId,
	ESDQ_DynamicQuestStatus FinalStatus,
	const FString& ResolutionNote,
	FString& OutError)
{
	OutError.Reset();
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("NotAuthority");
		return false;
	}
	if (!QuestId.IsValid())
	{
		OutError = TEXT("InvalidQuestId");
		return false;
	}

	const bool bFinalIsTerminal = (FinalStatus == ESDQ_DynamicQuestStatus::Completed
		|| FinalStatus == ESDQ_DynamicQuestStatus::Failed
		|| FinalStatus == ESDQ_DynamicQuestStatus::Cancelled
		|| FinalStatus == ESDQ_DynamicQuestStatus::Expired);
	if (!bFinalIsTerminal)
	{
		OutError = TEXT("NonTerminalFinalStatus");
		return false;
	}

	FSDQ_DynamicQuestEntry* Entry = FindDynamicQuestPtr(QuestId);
	if (!Entry)
	{
		OutError = TEXT("QuestNotFound");
		return false;
	}
	if (Entry->IsTerminalStatus())
	{
		OutError = TEXT("QuestAlreadyResolved");
		return false;
	}

	const ESDQ_DynamicQuestStatus OldStatus = Entry->Status;
	Entry->Status = FinalStatus;
	if (!ResolutionNote.IsEmpty())
	{
		Entry->ResolutionNote = ResolutionNote.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);
	}
	if (FinalStatus == ESDQ_DynamicQuestStatus::Completed)
	{
		Entry->CurrentProgress = FMath::Max(Entry->CurrentProgress, FMath::Max(1, Entry->RequiredQuantity));
	}

	DynamicQuests.MarkItemDirty(*Entry);
	GetOwner()->ForceNetUpdate();

	const FSDQ_DynamicQuestEntry Snapshot = *Entry;
	OnDynamicQuestStateChangedNative.Broadcast(Snapshot, OldStatus, Snapshot.Status);
	OnDynamicQuestsChanged.Broadcast(QuestId);
	OnDynamicQuestsChangedNative.Broadcast(QuestId);
	return true;
}

bool USDQ_WorldQuestComponent::RequestTurnInDynamicQuest(
	const FGuid& QuestId,
	AActor* TurnInActor,
	FName TurnInEntityId,
	FSDQ_DynamicQuestSettlementResult& OutSettlement)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("NotAuthority"), TEXT("Turn-in requires server authority."));
		return false;
	}
	if (!QuestId.IsValid() || TurnInEntityId.IsNone())
	{
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("InvalidArguments"), TEXT("Invalid quest ID or entity ID."));
		return false;
	}

	FSDQ_DynamicQuestEntry* Entry = FindDynamicQuestPtr(QuestId);
	if (!Entry)
	{
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("QuestNotFound"), TEXT("Dynamic quest not found."));
		return false;
	}
	if (Entry->Status != ESDQ_DynamicQuestStatus::Accepted && Entry->Status != ESDQ_DynamicQuestStatus::ReadyToTurnIn)
	{
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("QuestNotTurnInEligible"), TEXT("Quest is not currently accepted."));
		return false;
	}
	if (Entry->AssigneeEntityId != TurnInEntityId)
	{
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("NotQuestAssignee"), TEXT("Only the quest assignee can turn in this quest."));
		return false;
	}

	if (OnDynamicQuestTurnInSettlementNative.IsBound())
	{
		const FSDQ_DynamicQuestEntry EntrySnapshot = *Entry;
		OutSettlement = OnDynamicQuestTurnInSettlementNative.Execute(EntrySnapshot, TurnInActor, TurnInEntityId);
		if (!OutSettlement.bApproved) return false;
	}
	else
	{
		if (Entry->CurrentProgress < FMath::Max(1, Entry->RequiredQuantity))
		{
			OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(TEXT("ObjectiveIncomplete"), TEXT("Objective progress has not reached required quantity."));
			return false;
		}
		OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeApproved(Entry->PromisedRewardGold, 0, TEXT("Verified standalone turn-in."));
	}

	// Re-fetch in case callback modified array; if still active, finalize as Completed atomically.
	FSDQ_DynamicQuestEntry* PostVerifyEntry = FindDynamicQuestPtr(QuestId);
	if (PostVerifyEntry && !PostVerifyEntry->IsTerminalStatus())
	{
		FString ResolveError;
		if (!ResolveDynamicQuest(QuestId, ESDQ_DynamicQuestStatus::Completed, OutSettlement.ResolutionNote, ResolveError))
		{
			OutSettlement = FSDQ_DynamicQuestSettlementResult::MakeRejected(ResolveError, TEXT("Failed to finalize quest completion."));
			return false;
		}
	}

	return true;
}

bool USDQ_WorldQuestComponent::CancelOrAbandonDynamicQuest(
	const FGuid& QuestId,
	FName RequesterEntityId,
	const FString& Reason,
	ESDQ_DynamicQuestStatus& OutResultStatus,
	FString& OutError)
{
	OutResultStatus = ESDQ_DynamicQuestStatus::Cancelled;
	OutError.Reset();

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		OutError = TEXT("NotAuthority");
		return false;
	}
	if (!QuestId.IsValid() || RequesterEntityId.IsNone())
	{
		OutError = TEXT("InvalidArguments");
		return false;
	}

	FSDQ_DynamicQuestEntry* Entry = FindDynamicQuestPtr(QuestId);
	if (!Entry)
	{
		OutError = TEXT("QuestNotFound");
		return false;
	}
	if (Entry->IsTerminalStatus())
	{
		OutError = TEXT("QuestAlreadyResolved");
		return false;
	}

	const FString CleanReason = Reason.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);
	if (Entry->IssuerEntityId == RequesterEntityId)
	{
		OutResultStatus = ESDQ_DynamicQuestStatus::Cancelled;
		return ResolveDynamicQuest(
			QuestId,
			ESDQ_DynamicQuestStatus::Cancelled,
			CleanReason.IsEmpty() ? TEXT("Cancelled by issuer") : CleanReason,
			OutError);
	}

	if (Entry->AssigneeEntityId == RequesterEntityId &&
		(Entry->Status == ESDQ_DynamicQuestStatus::Accepted || Entry->Status == ESDQ_DynamicQuestStatus::ReadyToTurnIn))
	{
		if (Entry->Visibility == ESDQ_DynamicQuestVisibility::NoticeBoardPublic)
		{
			const ESDQ_DynamicQuestStatus OldStatus = Entry->Status;
			Entry->Status = ESDQ_DynamicQuestStatus::Open;
			Entry->AssigneeEntityId = NAME_None;
			Entry->AssigneeDisplayName = FText::GetEmpty();
			Entry->bAssigneeIsPlayer = false;
			Entry->CurrentProgress = 0;
			Entry->ResolutionNote = CleanReason.IsEmpty() ? TEXT("Abandoned by assignee; reopened on notice board") : CleanReason;

			DynamicQuests.MarkItemDirty(*Entry);
			GetOwner()->ForceNetUpdate();

			OutResultStatus = ESDQ_DynamicQuestStatus::Open;
			const FSDQ_DynamicQuestEntry Snapshot = *Entry;
			OnDynamicQuestStateChangedNative.Broadcast(Snapshot, OldStatus, Snapshot.Status);
			OnDynamicQuestsChanged.Broadcast(QuestId);
			OnDynamicQuestsChangedNative.Broadcast(QuestId);
			return true;
		}

		OutResultStatus = ESDQ_DynamicQuestStatus::Cancelled;
		return ResolveDynamicQuest(
			QuestId,
			ESDQ_DynamicQuestStatus::Cancelled,
			CleanReason.IsEmpty() ? TEXT("Declined or abandoned by assignee") : CleanReason,
			OutError);
	}

	if (Entry->Visibility == ESDQ_DynamicQuestVisibility::DirectOffer
		&& Entry->Status == ESDQ_DynamicQuestStatus::Open
		&& Entry->DirectOfferTargetEntityId == RequesterEntityId)
	{
		OutResultStatus = ESDQ_DynamicQuestStatus::Cancelled;
		return ResolveDynamicQuest(
			QuestId,
			ESDQ_DynamicQuestStatus::Cancelled,
			CleanReason.IsEmpty() ? TEXT("Declined by direct offer target") : CleanReason,
			OutError);
	}

	OutError = TEXT("NotAuthorizedToCancelOrAbandon");
	return false;
}

int32 USDQ_WorldQuestComponent::RevokeBountiesForTarget(
	FName TargetEntityId,
	const FGuid& OptionalSpecificQuestId,
	const FString& Reason,
	TArray<FGuid>& OutRevokedQuestIds)
{
	OutRevokedQuestIds.Reset();
	if (!GetOwner() || !GetOwner()->HasAuthority()) return 0;
	if (TargetEntityId.IsNone() && !OptionalSpecificQuestId.IsValid()) return 0;

	const FString CleanReason = Reason.TrimStartAndEnd().Left(FSDQ_DynamicQuestLimits::MaxReasonLength);
	TArray<TPair<FSDQ_DynamicQuestEntry, ESDQ_DynamicQuestStatus>> RevokedSnapshots;

	for (FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (!Entry.IsActiveStatus()) continue;
		const bool bIsBounty = (Entry.Category == ESDQ_DynamicQuestCategory::BountyWanted || Entry.bIsOfficialTownBounty);
		if (!bIsBounty) continue;

		if (OptionalSpecificQuestId.IsValid())
		{
			if (Entry.DynamicQuestId != OptionalSpecificQuestId) continue;
			if (!TargetEntityId.IsNone() && Entry.ObjectiveTargetEntityId != TargetEntityId) continue;
		}
		else
		{
			if (Entry.ObjectiveTargetEntityId != TargetEntityId) continue;
		}

		const ESDQ_DynamicQuestStatus OldStatus = Entry.Status;
		Entry.Status = ESDQ_DynamicQuestStatus::Cancelled;
		Entry.ResolutionNote = CleanReason.IsEmpty() ? TEXT("Bounty revoked") : CleanReason;
		DynamicQuests.MarkItemDirty(Entry);
		OutRevokedQuestIds.Add(Entry.DynamicQuestId);
		RevokedSnapshots.Emplace(Entry, OldStatus);
	}

	if (OutRevokedQuestIds.IsEmpty()) return 0;

	GetOwner()->ForceNetUpdate();
	for (const TPair<FSDQ_DynamicQuestEntry, ESDQ_DynamicQuestStatus>& Pair : RevokedSnapshots)
	{
		OnDynamicQuestStateChangedNative.Broadcast(Pair.Key, Pair.Value, Pair.Key.Status);
		OnDynamicQuestsChanged.Broadcast(Pair.Key.DynamicQuestId);
		OnDynamicQuestsChangedNative.Broadcast(Pair.Key.DynamicQuestId);
	}

	return OutRevokedQuestIds.Num();
}

int32 USDQ_WorldQuestComponent::ExpireOverdueDynamicQuests(double CurrentSimTimeHours)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return 0;
	if (!FMath::IsFinite(CurrentSimTimeHours) || CurrentSimTimeHours <= 0.0) return 0;

	TArray<TPair<FSDQ_DynamicQuestEntry, ESDQ_DynamicQuestStatus>> ExpiredSnapshots;
	for (FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (!Entry.IsActiveStatus()) continue;
		if (Entry.DeadlineSimTimeHours <= 0.0 || CurrentSimTimeHours < Entry.DeadlineSimTimeHours) continue;

		const ESDQ_DynamicQuestStatus OldStatus = Entry.Status;
		Entry.Status = ESDQ_DynamicQuestStatus::Expired;
		Entry.ResolutionNote = TEXT("Expired");
		DynamicQuests.MarkItemDirty(Entry);
		ExpiredSnapshots.Emplace(Entry, OldStatus);
	}

	if (ExpiredSnapshots.IsEmpty()) return 0;

	GetOwner()->ForceNetUpdate();
	for (const TPair<FSDQ_DynamicQuestEntry, ESDQ_DynamicQuestStatus>& Pair : ExpiredSnapshots)
	{
		OnDynamicQuestStateChangedNative.Broadcast(Pair.Key, Pair.Value, Pair.Key.Status);
		OnDynamicQuestsChanged.Broadcast(Pair.Key.DynamicQuestId);
		OnDynamicQuestsChangedNative.Broadcast(Pair.Key.DynamicQuestId);
	}

	return ExpiredSnapshots.Num();
}

bool USDQ_WorldQuestComponent::FindDynamicQuest(const FGuid& QuestId, FSDQ_DynamicQuestEntry& OutEntry) const
{
	const FSDQ_DynamicQuestEntry* Found = FindDynamicQuestPtr(QuestId);
	if (!Found) return false;
	OutEntry = *Found;
	return true;
}

const FSDQ_DynamicQuestEntry* USDQ_WorldQuestComponent::FindDynamicQuestPtr(const FGuid& QuestId) const
{
	if (!QuestId.IsValid()) return nullptr;
	for (const FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (Entry.DynamicQuestId == QuestId) return &Entry;
	}
	return nullptr;
}

FSDQ_DynamicQuestEntry* USDQ_WorldQuestComponent::FindDynamicQuestPtr(const FGuid& QuestId)
{
	if (!QuestId.IsValid()) return nullptr;
	for (FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (Entry.DynamicQuestId == QuestId) return &Entry;
	}
	return nullptr;
}

TArray<FSDQ_DynamicQuestEntry> USDQ_WorldQuestComponent::QueryDynamicQuests(const FSDQ_DynamicQuestQueryFilter& Filter) const
{
	TArray<FSDQ_DynamicQuestEntry> OutResults;
	if (Filter.MaxResults <= 0) return OutResults;

	OutResults.Reserve(FMath::Min(Filter.MaxResults, DynamicQuests.Items.Num()));
	for (const FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (!Filter.MatchesEntry(Entry)) continue;
		OutResults.Add(Entry);
		if (OutResults.Num() >= Filter.MaxResults) break;
	}
	return OutResults;
}

void USDQ_WorldQuestComponent::CaptureDynamicQuestSaveData(TArray<FSDQ_DynamicQuestEntry>& OutDynamicQuests) const
{
	OutDynamicQuests.Reset();
	OutDynamicQuests.Reserve(DynamicQuests.Items.Num());
	for (const FSDQ_DynamicQuestEntry& Entry : DynamicQuests.Items)
	{
		if (!Entry.DynamicQuestId.IsValid()) continue;
		FSDQ_DynamicQuestEntry Copy = Entry;
		Copy.SanitizeInPlace();
		OutDynamicQuests.Add(MoveTemp(Copy));
	}
}

bool USDQ_WorldQuestComponent::RestoreDynamicQuestSaveData(const TArray<FSDQ_DynamicQuestEntry>& SavedDynamicQuests)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;

	DynamicQuests.Items.Reset();
	DynamicQuests.OwningComponent = this;

	TSet<FGuid> SeenGuids;
	for (const FSDQ_DynamicQuestEntry& Saved : SavedDynamicQuests)
	{
		FSDQ_DynamicQuestEntry Restored = Saved;
		if (!Restored.DynamicQuestId.IsValid()) Restored.DynamicQuestId = FGuid::NewGuid();
		if (SeenGuids.Contains(Restored.DynamicQuestId)) continue;
		SeenGuids.Add(Restored.DynamicQuestId);

		Restored.SanitizeInPlace();
		// Reset FastArray item replication metadata so UE assigns fresh replication IDs on full restore.
		Restored.ReplicationID = INDEX_NONE;
		Restored.ReplicationKey = INDEX_NONE;
		Restored.MostRecentArrayReplicationKey = INDEX_NONE;
		DynamicQuests.Items.Add(MoveTemp(Restored));
	}

	DynamicQuests.MarkArrayDirty();
	GetOwner()->ForceNetUpdate();
	OnDynamicQuestsChanged.Broadcast(FGuid());
	OnDynamicQuestsChangedNative.Broadcast(FGuid());
	return true;
}

void USDQ_WorldQuestComponent::ClearAllDynamicQuests()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	DynamicQuests.Items.Reset();
	DynamicQuests.MarkArrayDirty();
	GetOwner()->ForceNetUpdate();
	OnDynamicQuestsChanged.Broadcast(FGuid());
	OnDynamicQuestsChangedNative.Broadcast(FGuid());
}

void USDQ_WorldQuestComponent::HandleReplicatedDynamicQuestChanged(const FGuid& ChangedQuestId)
{
	OnDynamicQuestsChanged.Broadcast(ChangedQuestId);
	OnDynamicQuestsChangedNative.Broadcast(ChangedQuestId);
}
