// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Types/SDQ_QuestTypes.h"
#include "SDQ_QuestListObject.generated.h"

class USDQ_QuestAsset;

/**
 * A wrapper object used to pass quest data to a UListView.
 */
UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestListObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	UPROPERTY(BlueprintReadOnly, Category = "Quest Data")
	FText FormattedQuestName;

	UPROPERTY(BlueprintReadOnly, Category = "Quest Data", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag CurrentStageTag;

	UPROPERTY(BlueprintReadOnly, Category = "Quest Data")
	bool bIsCompleted = false;

	/** The sequence of stages completed to reach the current point */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TArray<FGameplayTag> CompletedStages;

	/** State of the quest (Active, Succeeded, Failed) */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data")
	ESDQ_QuestState State = ESDQ_QuestState::Active;

	/** Progress string (e.g., "1/3") to show on the list or detail view */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data")
	FString ProgressString;

	/** 地图中分配的任务追踪颜色 (由 GWM_QuestTrackingSubsystem 提供，蓝图层填充) */
	UPROPERTY(BlueprintReadWrite, Category = "Quest Data|MapTracking")
	FLinearColor MapTrackingColor = FLinearColor::White;

	/** 地图中分配的任务编号 */
	UPROPERTY(BlueprintReadWrite, Category = "Quest Data|MapTracking")
	int32 MapTrackingNumber = 0;

	/** True when this entry represents a runtime dynamic quest / town bounty instead of a static USDQ_QuestAsset. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data|Dynamic")
	bool bIsDynamicQuest = false;

	/** Runtime GUID of the dynamic quest when bIsDynamicQuest is true. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data|Dynamic")
	FGuid DynamicQuestId;

	/** Snapshot of the dynamic quest entry for journal detail display. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest Data|Dynamic")
	FSDQ_DynamicQuestEntry DynamicQuestData;
};
