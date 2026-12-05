// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/SDQ_QuestTypes.h"

class AActor;
class UActorComponent;
class USDQ_QuestAsset;
class USDQ_QuestObjective;
class UWorld;

namespace SDQ::QuestRuntimeEngine
{
	inline constexpr int32 MaxTransitionHops = 16;

	enum class ETransitionDecision : uint8
	{
		None,
		ChangeStage,
		FailQuest
	};

	struct FTransitionStepResult
	{
		ETransitionDecision Decision = ETransitionDecision::None;
		FGameplayTag TargetStageTag;
	};

	bool ArePrerequisitesSatisfied(
		const USDQ_QuestAsset* QuestAsset,
		const TArray<FSDQ_CompletedQuest>& PrimaryCompletedQuests,
		const TArray<FSDQ_CompletedQuest>* SecondaryCompletedQuests,
		const TCHAR* CallerTag);

	bool AreStageObjectivesComplete(
		const FSDQ_QuestStateEntry& Entry,
		bool bTransitionConditionsEmpty);

	FTransitionStepResult EvaluateSingleTransitionStep(
		const USDQ_QuestAsset* QuestAsset,
		const FSDQ_QuestStateEntry& Entry,
		UObject* ConditionContextObject);

	void RunIterativeTransitionLoop(
		USDQ_QuestAsset* QuestAsset,
		UObject* ConditionContextObject,
		TSet<FGuid>& ActiveEvalQuestGuids,
		TFunctionRef<FSDQ_QuestStateEntry*()> FindEntryFn,
		TFunctionRef<bool(FGameplayTag)> ChangeStageSingleStepFn,
		TFunctionRef<void(ESDQ_QuestState)> CompleteQuestFn,
		const TCHAR* CallerTag);

	void CleanupStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UObject* ContextObject,
		TFunctionRef<void(USDQ_QuestObjective*)> UnbindProgressCallback);

	void BuildStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp,
		TFunctionRef<void(USDQ_QuestObjective*)> BindProgressCallback);

	void RestoreStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp,
		bool bIsAuthority,
		TFunctionRef<void(USDQ_QuestObjective*)> BindProgressCallback);

	bool SyncClientStageObjectives(
		FSDQ_QuestStateEntry* Entry,
		UActorComponent* OwningComp);

	void ValidateAndFilterSaveData(
		const TArray<FSDQ_QuestStateEntry>& SavedActive,
		const TArray<FSDQ_CompletedQuest>& SavedCompleted,
		const UWorld* World,
		const TCHAR* CallerTag,
		TArray<FSDQ_QuestStateEntry>& OutActive,
		TArray<FSDQ_CompletedQuest>& OutCompleted);

	double FindEarliestDeadline(const TArray<FSDQ_QuestStateEntry>& ActiveQuests);

	void CollectExpiredQuests(
		const TArray<FSDQ_QuestStateEntry>& ActiveQuests,
		double CurrentServerTime,
		const UWorld* World,
		TArray<TObjectPtr<USDQ_QuestAsset>>& OutExpiredQuests);

	FGameplayTag ResolveTimeoutTargetStage(
		const USDQ_QuestAsset* QuestAsset,
		FGameplayTag TimedOutStage);

	void GrantQuestItemRewardsToTarget(
		USDQ_QuestAsset* QuestAsset,
		UObject* InvTarget,
		AActor* TargetActor,
		FSDQOnQuestRewardDeliveryFailed& FailureDelegate,
		const TCHAR* CallerTag);
}
