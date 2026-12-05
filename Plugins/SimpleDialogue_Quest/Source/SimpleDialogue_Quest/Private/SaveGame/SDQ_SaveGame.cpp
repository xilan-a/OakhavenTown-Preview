// Copyright @Xilan

#include "SaveGame/SDQ_SaveGame.h"
#include "Data/SDQ_QuestAsset.h"

bool USDQ_SaveGame::IsVersionSupported(int32 InVersion)
{
	return InVersion >= ESDQSaveVersion::CleanAuthoritativeClosure
		&& InVersion <= ESDQSaveVersion::Latest;
}

bool USDQ_SaveGame::MigrateToLatestVersion()
{
	if (!IsVersionSupported(SaveVersion)) return false;
	if (SaveVersion == ESDQSaveVersion::Latest) return true;

	if (SaveVersion < ESDQSaveVersion::ResilientQuestSave)
	{
		for (FSDQ_QuestStateEntry& Entry : ActiveWorldQuests)
		{
			if (!Entry.bHasSavedDeadline && Entry.SavedRemainingTimeSeconds > 0.0f)
			{
				Entry.bHasSavedDeadline = true;
			}
		}

		for (TPair<FString, FSDQ_PlayerSaveData>& Pair : PlayerQuestData)
		{
			FSDQ_PlayerSaveData& PlayerData = Pair.Value;
			for (FSDQ_QuestStateEntry& Entry : PlayerData.ActivePersonalQuests)
			{
				if (!Entry.bHasSavedDeadline && Entry.SavedRemainingTimeSeconds > 0.0f)
				{
					Entry.bHasSavedDeadline = true;
				}
			}

			if (!PlayerData.TrackedQuestGuid.IsValid() && !PlayerData.TrackedQuest.IsNull())
			{
				if (USDQ_QuestAsset* Tracked = PlayerData.TrackedQuest.Get())
				{
					PlayerData.TrackedQuestGuid = Tracked->GetStableQuestGuid();
				}
			}
		}

		SaveVersion = ESDQSaveVersion::ResilientQuestSave;
	}

	if (SaveVersion < ESDQSaveVersion::DynamicQuestBoard)
	{
		for (FSDQ_DynamicQuestEntry& Entry : DynamicQuests)
		{
			if (!Entry.DynamicQuestId.IsValid()) Entry.DynamicQuestId = FGuid::NewGuid();
			Entry.SanitizeInPlace();
		}
		SaveVersion = ESDQSaveVersion::DynamicQuestBoard;
	}

	return true;
}
