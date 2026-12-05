// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Types/SDQ_QuestTypes.h"
#include "SDQ_SaveGame.generated.h"

namespace ESDQSaveVersion
{
	enum Type : int32
	{
		Initial = 0,
		LegacyLatest = 3,
		StableNarrativeGuids = 4,
		CleanAuthoritativeClosure = 5,
		ResilientQuestSave = 6,
		DynamicQuestBoard = 7,
		VersionPlusOne,
		Latest = VersionPlusOne - 1
	};
}

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueSaveData
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadWrite, Category = "SaveData", SaveGame)
	TSet<FGuid> PlayedDialogueGuids;
};

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_PlayerSaveData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_QuestStateEntry> ActivePersonalQuests;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_CompletedQuest> CompletedPersonalQuests;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TSoftObjectPtr<USDQ_QuestAsset> TrackedQuest;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	FGuid TrackedQuestGuid;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	FGuid TrackedDynamicQuestGuid;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData", meta = (Categories = "NPC"))
	TMap<FGameplayTag, int32> NPCRelationships;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FGuid> PlayedDialogueGuids;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTagContainer NarrativeFlags;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_NarrativeIntEntry> NarrativeInts;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FGuid> ReadOptionGuids;
};

/**
 * SaveGame object designed to hold the entire state of the SDQ system.
 * The main game can instantiate this, have the NarrativeSubsystem populate it,
 * and then save it to a slot alongside other game data.
 */
UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static bool IsVersionSupported(int32 InVersion);
	bool MigrateToLatestVersion();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	int32 SaveVersion = ESDQSaveVersion::Latest;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_QuestStateEntry> ActiveWorldQuests;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_CompletedQuest> CompletedWorldQuests;

	/** Runtime dynamic quests & official town bounties (SaveVersion >= 7; empty on legacy v0..v6 saves). */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_DynamicQuestEntry> DynamicQuests;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FGuid> SharedWorldPlayedDialogueGuids;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTagContainer WorldNarrativeFlags;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TArray<FSDQ_NarrativeIntEntry> WorldNarrativeInts;

	// Maps a unique player ID (or "LocalPlayer" for SP) to their personal quests
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData")
	TMap<FString, FSDQ_PlayerSaveData> PlayerQuestData;

	// Maps each dialogue component's NPC tag to its per-NPC dialogue runtime state.
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "SaveData", meta = (Categories = "NPC"))
	TMap<FGameplayTag, FSDQ_DialogueSaveData> DialogueStateByNPC;
};
