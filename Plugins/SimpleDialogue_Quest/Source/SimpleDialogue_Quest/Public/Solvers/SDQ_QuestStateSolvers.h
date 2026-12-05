// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/SDQ_QuestTypes.h"

class UActorComponent;
class USDQ_QuestAsset;
class UWorld;

namespace SDQ::QuestStateSolvers
{
	SIMPLEDIALOGUE_QUEST_API bool AreQuestAssetsEquivalent(
		const USDQ_QuestAsset* A,
		const USDQ_QuestAsset* B,
		const FGuid& FallbackGuid = FGuid());

	SIMPLEDIALOGUE_QUEST_API USDQ_QuestAsset* ResolveQuestAssetByGuid(
		const FGuid& InQuestGuid,
		const UWorld* World = nullptr);

	SIMPLEDIALOGUE_QUEST_API USDQ_QuestAsset* ResolveQuestAssetFromSaveEntry(
		const TSoftObjectPtr<USDQ_QuestAsset>& SoftAsset,
		const FGuid& QuestGuid,
		const UWorld* World = nullptr);

	SIMPLEDIALOGUE_QUEST_API void NormalizeQuestEntryIdentity(
		FSDQ_QuestStateEntry& Entry,
		USDQ_QuestAsset* QuestAsset);

	SIMPLEDIALOGUE_QUEST_API void NormalizeCompletedQuestIdentity(
		FSDQ_CompletedQuest& CompletedQuest,
		USDQ_QuestAsset* QuestAsset);

	SIMPLEDIALOGUE_QUEST_API double GetServerQuestTimeSeconds(const UWorld* World);

	SIMPLEDIALOGUE_QUEST_API void InitializeStageDeadline(
		FSDQ_QuestStateEntry* Entry,
		const UActorComponent* OwningComponent,
		bool bRestoringFromSave);

	SIMPLEDIALOGUE_QUEST_API void CaptureQuestSaveData(
		const TArray<FSDQ_QuestStateEntry>& SourceActiveQuests,
		const TArray<FSDQ_CompletedQuest>& SourceCompletedQuests,
		const UWorld* World,
		TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
		TArray<FSDQ_CompletedQuest>& OutCompletedQuests);
}
