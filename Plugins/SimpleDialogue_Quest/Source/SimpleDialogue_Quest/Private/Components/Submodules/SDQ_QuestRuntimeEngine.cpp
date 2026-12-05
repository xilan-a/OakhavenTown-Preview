// Copyright @Xilan

#include "Components/Submodules/SDQ_QuestRuntimeEngine.h"
#include "Components/ActorComponent.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_QuestStateSolvers.h"

namespace SDQ::QuestRuntimeEngine
{
	namespace Private
	{
		bool HasSucceededInList(
			const USDQ_QuestAsset* Prereq,
			const TArray<FSDQ_CompletedQuest>& CompletedList)
		{
			return CompletedList.ContainsByPredicate(
				[Prereq](const FSDQ_CompletedQuest& CQ)
				{
					return CQ.State == ESDQ_QuestState::Succeeded
						&& SDQ::QuestStateSolvers::AreQuestAssetsEquivalent(Prereq, CQ.TryGetLoadedQuestAsset(), CQ.QuestGuid);
				});
		}

		int32 CountValidObjectiveTemplates(const FSDQ_QuestStageDef& StageDef)
		{
			int32 ValidCount = 0;
			for (const TObjectPtr<USDQ_QuestObjective>& ObjTemplate : StageDef.Objectives)
			{
				if (ObjTemplate) ++ValidCount;
			}
			return ValidCount;
		}
	}

	bool ArePrerequisitesSatisfied(
		const USDQ_QuestAsset* QuestAsset,
		const TArray<FSDQ_CompletedQuest>& PrimaryCompletedQuests,
		const TArray<FSDQ_CompletedQuest>* SecondaryCompletedQuests,
		const TCHAR* CallerTag)
	{
		if (!QuestAsset) return false;

		for (const TObjectPtr<USDQ_QuestAsset>& Prereq : QuestAsset->PrerequisiteQuests)
		{
			if (!Prereq) continue;
			const bool bCompletedPrimary = Private::HasSucceededInList(Prereq, PrimaryCompletedQuests);
			const bool bCompletedSecondary = SecondaryCompletedQuests
				&& Private::HasSucceededInList(Prereq, *SecondaryCompletedQuests);
			if (!bCompletedPrimary && !bCompletedSecondary)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s - Cannot start quest [%s]: Prerequisite quest [%s] is not completed!"),
					CallerTag,
					*QuestAsset->GetName(),
					*Prereq->GetName());
				return false;
			}
		}
		return true;
	}

	bool AreStageObjectivesComplete(
		const FSDQ_QuestStateEntry& Entry,
		bool bTransitionConditionsEmpty)
	{
		if (Entry.ActiveObjectives.IsEmpty()) return !bTransitionConditionsEmpty;

		int32 MandatoryCount = 0;
		bool bAllMandatoryCompleted = true;
		bool bAnyCompleted = false;

		for (const USDQ_QuestObjective* Obj : Entry.ActiveObjectives)
		{
			if (!Obj) continue;
			if (Obj->IsCompleted()) bAnyCompleted = true;
			if (!Obj->IsOptional())
			{
				++MandatoryCount;
				if (!Obj->IsCompleted()) bAllMandatoryCompleted = false;
			}
		}

		return (MandatoryCount > 0) ? bAllMandatoryCompleted : bAnyCompleted;
	}

	FTransitionStepResult EvaluateSingleTransitionStep(
		const USDQ_QuestAsset* QuestAsset,
		const FSDQ_QuestStateEntry& Entry,
		UObject* ConditionContextObject)
	{
		FTransitionStepResult Result;
		if (!QuestAsset) return Result;

		const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(Entry.CurrentStageTag);
		if (!StageDef) return Result;

		// 0. Global Failure Conditions
		if (QuestAsset->GlobalFailureConditions.Num() > 0 &&
			SDQ_AreQuestConditionsSatisfied(QuestAsset->GlobalFailureConditions, ConditionContextObject))
		{
			Result.Decision = ETransitionDecision::FailQuest;
			return Result;
		}

		// 0.5 Local Failure Conditions
		if (StageDef->FailureConditions.Num() > 0 &&
			SDQ_AreQuestConditionsSatisfied(StageDef->FailureConditions, ConditionContextObject))
		{
			Result.Decision = ETransitionDecision::FailQuest;
			return Result;
		}

		// 1. Global Transitions
		for (const FSDQ_QuestTransition& Transition : QuestAsset->GlobalTransitions)
		{
			FGameplayTag TargetStage = Transition.TargetStageGuid.IsValid()
				? QuestAsset->ResolveStageTag(Transition.TargetStageGuid)
				: Transition.TargetStageTag;
			if (!TargetStage.IsValid()) TargetStage = Transition.TargetStageTag;

			if (!TargetStage.IsValid() || TargetStage == Entry.CurrentStageTag || !QuestAsset->Stages.Contains(TargetStage)) continue;
			if (SDQ_AreQuestConditionsSatisfied(Transition.Conditions, ConditionContextObject))
			{
				Result.Decision = ETransitionDecision::ChangeStage;
				Result.TargetStageTag = TargetStage;
				return Result;
			}
		}

		// 2. Local Stage Transitions
		for (const FSDQ_QuestTransition& Transition : StageDef->Transitions)
		{
			FGameplayTag TargetStage = Transition.TargetStageGuid.IsValid()
				? QuestAsset->ResolveStageTag(Transition.TargetStageGuid)
				: Transition.TargetStageTag;
			if (!TargetStage.IsValid()) TargetStage = Transition.TargetStageTag;

			// Block local self-loops (AUD-P0-05) and dangling targets.
			if (!TargetStage.IsValid() || TargetStage == Entry.CurrentStageTag || !QuestAsset->Stages.Contains(TargetStage)) continue;

			if (Transition.bRequireAllStageObjectivesComplete &&
				!AreStageObjectivesComplete(Entry, Transition.Conditions.IsEmpty()))
			{
				continue;
			}

			if (SDQ_AreQuestConditionsSatisfied(Transition.Conditions, ConditionContextObject))
			{
				Result.Decision = ETransitionDecision::ChangeStage;
				Result.TargetStageTag = TargetStage;
				return Result;
			}
		}

		return Result;
	}

	void RunIterativeTransitionLoop(
		USDQ_QuestAsset* QuestAsset,
		UObject* ConditionContextObject,
		TSet<FGuid>& ActiveEvalQuestGuids,
		TFunctionRef<FSDQ_QuestStateEntry*()> FindEntryFn,
		TFunctionRef<bool(FGameplayTag)> ChangeStageSingleStepFn,
		TFunctionRef<void(ESDQ_QuestState)> CompleteQuestFn,
		const TCHAR* CallerTag)
	{
		if (!QuestAsset) return;

		const FGuid QuestGuid = QuestAsset->GetStableQuestGuid();
		if (QuestGuid.IsValid() && ActiveEvalQuestGuids.Contains(QuestGuid)) return;
		if (QuestGuid.IsValid()) ActiveEvalQuestGuids.Add(QuestGuid);
		ON_SCOPE_EXIT
		{
			if (QuestGuid.IsValid()) ActiveEvalQuestGuids.Remove(QuestGuid);
		};

		FSDQ_QuestStateEntry* InitialEntry = FindEntryFn();
		if (!InitialEntry) return;

		TSet<FGameplayTag> VisitedStages;
		if (InitialEntry->CurrentStageTag.IsValid()) VisitedStages.Add(InitialEntry->CurrentStageTag);

		int32 HopCount = 0;
		while (HopCount < MaxTransitionHops)
		{
			FSDQ_QuestStateEntry* CurrentEntry = FindEntryFn();
			if (!CurrentEntry) break;

			const FTransitionStepResult Step = EvaluateSingleTransitionStep(QuestAsset, *CurrentEntry, ConditionContextObject);
			if (Step.Decision == ETransitionDecision::None) break;

			if (Step.Decision == ETransitionDecision::FailQuest)
			{
				CompleteQuestFn(ESDQ_QuestState::Failed);
				break;
			}

			if (VisitedStages.Contains(Step.TargetStageTag))
			{
				UE_LOG(LogSDQ, Error,
					TEXT("%s - Transition cycle detected in quest [%s] revisiting stage [%s]. Aborting transition loop."),
					CallerTag,
					*QuestAsset->GetName(),
					*Step.TargetStageTag.ToString());
				break;
			}

			VisitedStages.Add(Step.TargetStageTag);
			++HopCount;

			if (!ChangeStageSingleStepFn(Step.TargetStageTag)) break;
		}

		if (HopCount >= MaxTransitionHops)
		{
			UE_LOG(LogSDQ, Error,
				TEXT("%s - Quest [%s] exceeded max transition hops (%d). Aborting transition loop."),
				CallerTag,
				*QuestAsset->GetName(),
				MaxTransitionHops);
		}
	}

	void CleanupStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UObject* ContextObject,
		TFunctionRef<void(USDQ_QuestObjective*)> UnbindProgressCallback)
	{
		if (!Entry) return;

		TArray<TObjectPtr<USDQ_QuestObjective>> TempObjectives = MoveTemp(Entry->ActiveObjectives);
		Entry->ActiveObjectives.Reset();
		for (USDQ_QuestObjective* Obj : TempObjectives)
		{
			if (!Obj) continue;
			Obj->DeactivateObjective(ContextObject);
			UnbindProgressCallback(Obj);
		}
	}

	void BuildStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp,
		TFunctionRef<void(USDQ_QuestObjective*)> BindProgressCallback)
	{
		if (!Entry || !OwningComp) return;

		USDQ_QuestAsset* QuestAsset = Entry->TryGetLoadedQuestAsset(OwningComp->GetWorld());
		if (!QuestAsset) QuestAsset = Entry->GetQuestAsset();
		if (!QuestAsset) return;

		const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(Entry->CurrentStageTag);
		if (!StageDef) return;

		Entry->ActiveObjectives.Reset();
		Entry->ObjectiveProgresses.Reset();
		Entry->LastSyncedStageTag = Entry->CurrentStageTag;

		for (const TObjectPtr<USDQ_QuestObjective>& ObjTemplate : StageDef->Objectives)
		{
			if (!ObjTemplate) continue;
			USDQ_QuestObjective* InstancedObj = DuplicateObject<USDQ_QuestObjective>(ObjTemplate, OwningComp);
			if (!InstancedObj) continue;

			BindProgressCallback(InstancedObj);
			Entry->ActiveObjectives.Add(InstancedObj);
			Entry->ObjectiveProgresses.Add(InstancedObj->GetProgress());
			InstancedObj->ActivateObjective(OwningComp);
		}
	}

	void RestoreStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp,
		bool bIsAuthority,
		TFunctionRef<void(USDQ_QuestObjective*)> BindProgressCallback)
	{
		if (!Entry || !OwningComp) return;

		const UWorld* World = OwningComp->GetWorld();
		USDQ_QuestAsset* QuestAsset = Entry->TryGetLoadedQuestAsset(World);
		if (!QuestAsset && bIsAuthority)
		{
			QuestAsset = SDQ::QuestStateSolvers::ResolveQuestAssetFromSaveEntry(
				Entry->QuestAsset,
				Entry->QuestGuid,
				World);
		}
		if (!QuestAsset) return;

		Entry->CachedQuestAsset = QuestAsset;
		if (bIsAuthority)
		{
			SDQ::QuestStateSolvers::NormalizeQuestEntryIdentity(*Entry, QuestAsset);
		}

		const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(Entry->CurrentStageTag);
		if (!StageDef) return;

		Entry->ActiveObjectives.Reset();
		Entry->LastSyncedStageTag = Entry->CurrentStageTag;

		const int32 ValidTemplateCount = Private::CountValidObjectiveTemplates(*StageDef);
		if (bIsAuthority && Entry->ObjectiveProgresses.Num() != ValidTemplateCount)
		{
			Entry->ObjectiveProgresses.SetNumZeroed(ValidTemplateCount);
		}

		int32 CompactIndex = 0;
		for (const TObjectPtr<USDQ_QuestObjective>& ObjTemplate : StageDef->Objectives)
		{
			if (!ObjTemplate) continue;
			USDQ_QuestObjective* InstancedObj = DuplicateObject<USDQ_QuestObjective>(ObjTemplate, OwningComp);
			if (!InstancedObj)
			{
				++CompactIndex;
				continue;
			}

			const int32 RepProgress = Entry->ObjectiveProgresses.IsValidIndex(CompactIndex)
				? Entry->ObjectiveProgresses[CompactIndex]
				: 0;
			InstancedObj->SetProgress(RepProgress);
			if (RepProgress >= InstancedObj->GetMaxProgress()) InstancedObj->SetCompleted(true);

			Entry->ActiveObjectives.Add(InstancedObj);
			if (bIsAuthority)
			{
				if (Entry->ObjectiveProgresses.IsValidIndex(CompactIndex))
				{
					Entry->ObjectiveProgresses[CompactIndex] = InstancedObj->GetProgress();
				}
				BindProgressCallback(InstancedObj);
				InstancedObj->ActivateObjective(OwningComp);
			}
			++CompactIndex;
		}
	}

	bool SyncClientStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp)
	{
		if (!Entry || !OwningComp) return false;

		// Non-blocking lookup only: never hitch client game thread with LoadSynchronous() in OnRep!
		USDQ_QuestAsset* QuestAsset = Entry->TryGetLoadedQuestAsset(OwningComp->GetWorld());
		if (!QuestAsset) return false;

		const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(Entry->CurrentStageTag);
		if (!StageDef) return false;

		bool bAnyChanged = false;
		const int32 ExpectedCount = Private::CountValidObjectiveTemplates(*StageDef);
		const bool bStageChanged = (Entry->LastSyncedStageTag != Entry->CurrentStageTag);
		const bool bCountMismatch = (Entry->ActiveObjectives.Num() != ExpectedCount);

		if (bStageChanged || bCountMismatch)
		{
			bAnyChanged = true;
			Entry->LastSyncedStageTag = Entry->CurrentStageTag;
			TArray<TObjectPtr<USDQ_QuestObjective>> OldObjectives = MoveTemp(Entry->ActiveObjectives);
			Entry->ActiveObjectives.Reset();
			for (USDQ_QuestObjective* OldObj : OldObjectives)
			{
				if (OldObj) OldObj->DeactivateObjective(OwningComp);
			}

			for (const TObjectPtr<USDQ_QuestObjective>& ObjTemplate : StageDef->Objectives)
			{
				if (!ObjTemplate) continue;
				if (USDQ_QuestObjective* InstancedObj = DuplicateObject<USDQ_QuestObjective>(ObjTemplate, OwningComp))
				{
					Entry->ActiveObjectives.Add(InstancedObj);
				}
			}
		}

		for (int32 Index = 0; Index < Entry->ActiveObjectives.Num(); ++Index)
		{
			USDQ_QuestObjective* Obj = Entry->ActiveObjectives[Index];
			if (!Obj || !Entry->ObjectiveProgresses.IsValidIndex(Index)) continue;

			const int32 RepProgress = Entry->ObjectiveProgresses[Index];
			if (Obj->GetProgress() != RepProgress)
			{
				Obj->SetProgress(RepProgress);
				bAnyChanged = true;
			}
			if (RepProgress >= Obj->GetMaxProgress() && !Obj->IsCompleted())
			{
				Obj->SetCompleted(true);
				bAnyChanged = true;
			}
		}

		return bAnyChanged;
	}

	void ValidateAndFilterSaveData(
		const TArray<FSDQ_QuestStateEntry>& SavedActive,
		const TArray<FSDQ_CompletedQuest>& SavedCompleted,
		const UWorld* World,
		const TCHAR* CallerTag,
		TArray<FSDQ_QuestStateEntry>& OutActive,
		TArray<FSDQ_CompletedQuest>& OutCompleted)
	{
		OutActive.Reset();
		OutCompleted.Reset();

		TSet<FGuid> SeenQuestGuids;

		for (const FSDQ_QuestStateEntry& SourceEntry : SavedActive)
		{
			FSDQ_QuestStateEntry Entry = SourceEntry;
			USDQ_QuestAsset* QuestAsset = SDQ::QuestStateSolvers::ResolveQuestAssetFromSaveEntry(
				Entry.QuestAsset,
				Entry.QuestGuid,
				World);
			if (!QuestAsset)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping missing active quest [%s] (Guid=%s)."),
					CallerTag,
					*Entry.QuestAsset.ToString(),
					*Entry.QuestGuid.ToString());
				continue;
			}
			if (Entry.QuestGuid.IsValid() && Entry.QuestGuid != QuestAsset->GetStableQuestGuid())
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping active quest [%s] with mismatched GUID (Saved=%s, Asset=%s)."),
					CallerTag,
					*QuestAsset->GetName(),
					*Entry.QuestGuid.ToString(),
					*QuestAsset->GetStableQuestGuid().ToString());
				continue;
			}

			SDQ::QuestStateSolvers::NormalizeQuestEntryIdentity(Entry, QuestAsset);
			const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(Entry.CurrentStageTag);
			if (!StageDef || StageDef->QuestStateIfReachingThisStage != ESDQ_QuestState::Active)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping active quest [%s] with invalid/non-active stage [%s]."),
					CallerTag,
					*QuestAsset->GetName(),
					*Entry.CurrentStageTag.ToString());
				continue;
			}
			if (SeenQuestGuids.Contains(Entry.QuestGuid))
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping duplicate active quest [%s] (Guid=%s)."),
					CallerTag,
					*QuestAsset->GetName(),
					*Entry.QuestGuid.ToString());
				continue;
			}

			SeenQuestGuids.Add(Entry.QuestGuid);
			OutActive.Add(MoveTemp(Entry));
		}

		for (const FSDQ_CompletedQuest& SourceCompleted : SavedCompleted)
		{
			FSDQ_CompletedQuest CompletedQuest = SourceCompleted;
			USDQ_QuestAsset* QuestAsset = SDQ::QuestStateSolvers::ResolveQuestAssetFromSaveEntry(
				CompletedQuest.QuestAsset,
				CompletedQuest.QuestGuid,
				World);
			if (!QuestAsset)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping missing completed quest [%s] (Guid=%s)."),
					CallerTag,
					*CompletedQuest.QuestAsset.ToString(),
					*CompletedQuest.QuestGuid.ToString());
				continue;
			}
			if (CompletedQuest.QuestGuid.IsValid() &&
				CompletedQuest.QuestGuid != QuestAsset->GetStableQuestGuid())
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping completed quest [%s] with mismatched GUID."),
					CallerTag,
					*QuestAsset->GetName());
				continue;
			}
			if (CompletedQuest.State != ESDQ_QuestState::Succeeded &&
				CompletedQuest.State != ESDQ_QuestState::Failed)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping completed quest [%s] with invalid final state."),
					CallerTag,
					*QuestAsset->GetName());
				continue;
			}

			SDQ::QuestStateSolvers::NormalizeCompletedQuestIdentity(CompletedQuest, QuestAsset);
			if (SeenQuestGuids.Contains(CompletedQuest.QuestGuid))
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s::RestoreQuestSaveData - Skipping duplicate completed quest [%s] (Guid=%s)."),
					CallerTag,
					*QuestAsset->GetName(),
					*CompletedQuest.QuestGuid.ToString());
				continue;
			}

			SeenQuestGuids.Add(CompletedQuest.QuestGuid);
			OutCompleted.Add(MoveTemp(CompletedQuest));
		}
	}

	double FindEarliestDeadline(const TArray<FSDQ_QuestStateEntry>& ActiveQuests)
	{
		double EarliestDeadline = TNumericLimits<double>::Max();
		for (const FSDQ_QuestStateEntry& Entry : ActiveQuests)
		{
			if (Entry.StageDeadlineServerTime > 0.0)
			{
				EarliestDeadline = FMath::Min(EarliestDeadline, Entry.StageDeadlineServerTime);
			}
		}
		return EarliestDeadline;
	}

	void CollectExpiredQuests(
		const TArray<FSDQ_QuestStateEntry>& ActiveQuests,
		double CurrentServerTime,
		const UWorld* World,
		TArray<TObjectPtr<USDQ_QuestAsset>>& OutExpiredQuests)
	{
		for (const FSDQ_QuestStateEntry& Entry : ActiveQuests)
		{
			if (Entry.StageDeadlineServerTime > 0.0 &&
				Entry.StageDeadlineServerTime <= CurrentServerTime + 0.001)
			{
				if (USDQ_QuestAsset* QuestAsset = Entry.TryGetLoadedQuestAsset(World))
				{
					OutExpiredQuests.AddUnique(QuestAsset);
				}
			}
		}
	}

	FGameplayTag ResolveTimeoutTargetStage(
		const USDQ_QuestAsset* QuestAsset,
		FGameplayTag TimedOutStage)
	{
		if (!QuestAsset) return FGameplayTag();
		const FSDQ_QuestStageDef* StageDef = QuestAsset->Stages.Find(TimedOutStage);
		if (!StageDef) return FGameplayTag();

		FGameplayTag TimeoutTarget;
		if (StageDef->TimeoutStageGuid.IsValid())
		{
			TimeoutTarget = QuestAsset->ResolveStageTag(StageDef->TimeoutStageGuid);
		}
		if (!TimeoutTarget.IsValid()) TimeoutTarget = StageDef->TimeoutStageTag;

		if (TimeoutTarget.IsValid() && TimeoutTarget != TimedOutStage && QuestAsset->Stages.Contains(TimeoutTarget)) return TimeoutTarget;
		return FGameplayTag();
	}

	void GrantQuestItemRewardsToTarget(
		USDQ_QuestAsset* QuestAsset,
		UObject* InvTarget,
		AActor* TargetActor,
		FSDQOnQuestRewardDeliveryFailed& FailureDelegate,
		const TCHAR* CallerTag)
	{
		const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
		if (!QuestAsset || !Config.bEnableQuestItemRewards || QuestAsset->ItemRewards.IsEmpty() || Config.GlobalQuestRewardQuantityScale <= 0.0f) return;

		for (const FSDQ_QuestItemReward& Reward : QuestAsset->ItemRewards)
		{
			const FGameplayTag ResolvedItemTag = Reward.GetResolvedItemTag();
			const int32 ScaledQty = FMath::Max(1, FMath::RoundToInt(static_cast<float>(Reward.Quantity) * Config.GlobalQuestRewardQuantityScale));
			if (!ResolvedItemTag.IsValid() || Reward.Quantity <= 0 || ScaledQty <= 0) continue;

			if (!InvTarget)
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s - Failed to grant reward [%s x%d] for quest [%s]: No ISDQ_NarrativeInventoryInterface on [%s]."),
					CallerTag,
					*ResolvedItemTag.ToString(),
					ScaledQty,
					*QuestAsset->GetName(),
					*GetNameSafe(TargetActor));
				FailureDelegate.Broadcast(QuestAsset, ResolvedItemTag, ScaledQty, TargetActor);
				continue;
			}

			if (!ISDQ_NarrativeInventoryInterface::SafeCanAddItem(InvTarget, ResolvedItemTag, ScaledQty))
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s - Inventory capacity check failed for reward [%s x%d] on quest [%s] (Target=%s)."),
					CallerTag,
					*ResolvedItemTag.ToString(),
					ScaledQty,
					*QuestAsset->GetName(),
					*GetNameSafe(TargetActor));
				FailureDelegate.Broadcast(QuestAsset, ResolvedItemTag, ScaledQty, TargetActor);
				continue;
			}

			if (!ISDQ_NarrativeInventoryInterface::SafeAddItem(InvTarget, ResolvedItemTag, ScaledQty))
			{
				UE_LOG(LogSDQ, Warning,
					TEXT("%s - SafeAddItem returned false for reward [%s x%d] on quest [%s] (Target=%s)."),
					CallerTag,
					*ResolvedItemTag.ToString(),
					ScaledQty,
					*QuestAsset->GetName(),
					*GetNameSafe(TargetActor));
				FailureDelegate.Broadcast(QuestAsset, ResolvedItemTag, ScaledQty, TargetActor);
			}
		}
	}
}
