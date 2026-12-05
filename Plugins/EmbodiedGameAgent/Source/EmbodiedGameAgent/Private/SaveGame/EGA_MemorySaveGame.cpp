// Copyright Cooker Project. All Rights Reserved.

#include "SaveGame/EGA_MemorySaveGame.h"

UEGA_MemorySaveGame::UEGA_MemorySaveGame()
	: SaveSchemaVersion(CurrentSaveSchemaVersion)
{
}

FEGA_WorldSaveData UEGA_MemorySaveGame::ToWorldSaveData() const
{
	FEGA_WorldSaveData OutData;
	OutData.SaveSchemaVersion = SaveSchemaVersion;
	OutData.SessionMemoryBlob = SessionMemoryBlob;
	OutData.SavedAgentTasks = SavedAgentTasks;
	OutData.SavedPerceivedFacts = SavedPerceivedFacts;
	OutData.SavedProposals = SavedProposals;
	OutData.SavedAuthorizations = SavedAuthorizations;
	OutData.SavedLearnedRoutines = SavedLearnedRoutines;
	OutData.SavedDayIndex = SavedDayIndex;
	return OutData;
}

void UEGA_MemorySaveGame::ApplyWorldSaveData(const FEGA_WorldSaveData& InData)
{
	SaveSchemaVersion = InData.SaveSchemaVersion > 0 ? InData.SaveSchemaVersion : CurrentSaveSchemaVersion;
	SessionMemoryBlob = InData.SessionMemoryBlob;
	SavedAgentTasks = InData.SavedAgentTasks;
	SavedPerceivedFacts = InData.SavedPerceivedFacts;
	SavedProposals = InData.SavedProposals;
	SavedAuthorizations = InData.SavedAuthorizations;
	SavedLearnedRoutines = InData.SavedLearnedRoutines;
	SavedDayIndex = InData.SavedDayIndex;
}

bool UEGA_MemorySaveGame::HasValidMemorySnapshot() const
{
	return SessionMemoryBlob.IsValidSnapshot();
}

int32 UEGA_MemorySaveGame::GetSnapshotByteSize() const
{
	return SessionMemoryBlob.DatabaseBytes.Num();
}
