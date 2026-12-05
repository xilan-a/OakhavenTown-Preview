// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/EGA_MemorySubsystem.h"

#include "EmbodiedGameAgent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"

UEGA_MemorySubsystem::UEGA_MemorySubsystem()
	: SessionInstanceGuid(FGuid::NewGuid())
{
}

UEGA_MemorySubsystem* UEGA_MemorySubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject)) return DirectGI->GetSubsystem<UEGA_MemorySubsystem>();

	const UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: WorldContextObject->GetWorld();
	if (!IsValid(World)) return nullptr;

	UGameInstance* OwningGI = World->GetGameInstance();
	if (!IsValid(OwningGI)) return nullptr;
	return OwningGI->GetSubsystem<UEGA_MemorySubsystem>();
}

bool UEGA_MemorySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer);
}

void UEGA_MemorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!SessionInstanceGuid.IsValid()) SessionInstanceGuid = FGuid::NewGuid();
	bSessionExplicitlyClosed = false;
}

void UEGA_MemorySubsystem::Deinitialize()
{
	SessionStore.CloseDatabase();
	CleanupAutoTransientFiles();
	ActiveSessionDbPath.Reset();
	bSessionExplicitlyClosed = true;
	Super::Deinitialize();
}

bool UEGA_MemorySubsystem::HasMemoryAuthority(const UObject* WorldContextObject) const
{
	const UWorld* ResolvedWorld = nullptr;
	if (IsValid(WorldContextObject))
	{
		ResolvedWorld = GEngine
			? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
			: WorldContextObject->GetWorld();
	}

	if (!IsValid(ResolvedWorld))
	{
		if (const UGameInstance* GI = GetGameInstance()) ResolvedWorld = GI->GetWorld();
	}

	if (!IsValid(ResolvedWorld)) ResolvedWorld = GetWorld();
	if (IsValid(ResolvedWorld) && ResolvedWorld->GetNetMode() == NM_Client) return false;
	return true;
}

bool UEGA_MemorySubsystem::IsMemorySystemEnabled() const
{
	return FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool UEGA_MemorySubsystem::StartIsolatedSession(const FString& OptionalCustomDbPath, const FString& OptionalTemplateDbPath)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("StartIsolatedSession"))) return false;

	const bool bUsingAutoPath = OptionalCustomDbPath.IsEmpty();
	const FString TargetDbPath = bUsingAutoPath
		? BuildDefaultSessionDatabasePath()
		: FPaths::ConvertRelativePathToFull(OptionalCustomDbPath);

	// Idempotent guard: never wipe an already-open session database when called again without an explicit template reset.
	if (SessionStore.IsOpen() && OptionalTemplateDbPath.IsEmpty() && (bUsingAutoPath || ActiveSessionDbPath == TargetDbPath))
	{
		bSessionExplicitlyClosed = false;
		return true;
	}

	bool bOpened = false;
	if (!OptionalTemplateDbPath.IsEmpty() || bUsingAutoPath)
	{
		bOpened = SessionStore.InitializeSessionFromTemplateFile(OptionalTemplateDbPath, TargetDbPath);
	}
	else
	{
		bOpened = SessionStore.OpenOrCreateSessionDatabase(TargetDbPath);
	}

	if (!bOpened) return false;

	if (!bUsingAutoPath && !OwnedTransientDbPath.IsEmpty() && OwnedTransientDbPath != TargetDbPath)
	{
		CleanupAutoTransientFiles();
	}

	OwnedTransientDbPath = bUsingAutoPath ? TargetDbPath : FString();
	LastCustomSessionDbPath = bUsingAutoPath ? FString() : TargetDbPath;
	ActiveSessionDbPath = SessionStore.GetSessionDatabasePath();
	bSessionExplicitlyClosed = false;
	return true;
}

void UEGA_MemorySubsystem::CloseSession()
{
	SessionStore.CloseDatabase();
	ActiveSessionDbPath.Reset();
	bSessionExplicitlyClosed = true;
}

bool UEGA_MemorySubsystem::IsSessionOpen() const
{
	return SessionStore.IsOpen();
}

FString UEGA_MemorySubsystem::GetActiveSessionDatabasePath() const
{
	return SessionStore.GetSessionDatabasePath();
}

bool UEGA_MemorySubsystem::CaptureToSaveGame(UEGA_MemorySaveGame*& OutSaveGame)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("CaptureToSaveGame"))) return false;

	FEGA_SaveGameMemoryBlob SnapshotBlob;
	if (!CaptureSnapshotBlob(SnapshotBlob)) return false;

	if (!IsValid(OutSaveGame))
	{
		OutSaveGame = NewObject<UEGA_MemorySaveGame>(GetTransientPackage());
	}
	if (!IsValid(OutSaveGame)) return false;

	OutSaveGame->SaveSchemaVersion = UEGA_MemorySaveGame::CurrentSaveSchemaVersion;
	OutSaveGame->SessionMemoryBlob = MoveTemp(SnapshotBlob);
	OutSaveGame->SavedDayIndex = CurrentDayIndex;
	ExportAllPerceivedFactsForSaveGame(OutSaveGame->SavedPerceivedFacts);
	if (OutSaveGame->SaveDescription.IsEmpty())
	{
		OutSaveGame->SaveDescription = FString::Printf(TEXT("EGA Session Snapshot (Day %d)"), CurrentDayIndex);
	}
	return OutSaveGame->HasValidMemorySnapshot();
}

bool UEGA_MemorySubsystem::CaptureSnapshotBlob(FEGA_SaveGameMemoryBlob& OutBlob)
{
	OutBlob = FEGA_SaveGameMemoryBlob();
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("CaptureSnapshotBlob"))) return false;
	if (!EnsureSessionOpen()) return false;
	return SessionStore.ExportSnapshotToBlob(OutBlob);
}

bool UEGA_MemorySubsystem::RestoreFromSaveGame(const UEGA_MemorySaveGame* InSaveGame)
{
	if (!IsValid(InSaveGame)) return false;
	if (!RestoreSnapshotBlob(InSaveGame->SessionMemoryBlob)) return false;
	CurrentDayIndex = FMath::Max(1, InSaveGame->SavedDayIndex);
	if (InSaveGame->SaveSchemaVersion >= 3 || !InSaveGame->SavedPerceivedFacts.IsEmpty())
	{
		RestoreAllPerceivedFactsFromSaveGame(InSaveGame->SavedPerceivedFacts);
	}
	else
	{
		ClearAllPerceivedWorldFacts();
	}
	return true;
}

bool UEGA_MemorySubsystem::RestoreSnapshotBlob(const FEGA_SaveGameMemoryBlob& InBlob)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("RestoreSnapshotBlob"))) return false;
	if (!InBlob.IsValidSnapshot()) return false;

	const FString PreferredPath = !ActiveSessionDbPath.IsEmpty() ? ActiveSessionDbPath : LastCustomSessionDbPath;
	const bool bUseAutoTarget = PreferredPath.IsEmpty();
	const FString TargetDbPath = bUseAutoTarget ? BuildDefaultSessionDatabasePath() : PreferredPath;
	if (!SessionStore.RestoreSessionFromBlob(InBlob, TargetDbPath)) return false;

	if (bUseAutoTarget) OwnedTransientDbPath = TargetDbPath;
	ActiveSessionDbPath = SessionStore.GetSessionDatabasePath();
	bSessionExplicitlyClosed = false;
	OnMemoryTimelineRestored.Broadcast();
	OnCommitmentsChanged.Broadcast();
	OnDebtsChanged.Broadcast();
	return true;
}

bool UEGA_MemorySubsystem::RecordEpisodicMemory(
	FName NPCId,
	const FEGA_EpisodicMemorySlot& CandidateEvent,
	EEGA_EpistemicVerdict* OutVerdict)
{
	if (OutVerdict) *OutVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("RecordEpisodicMemory"))) return false;
	if (NPCId.IsNone() || CandidateEvent.IsEmptySlot()) return false;
	if (!EnsureSessionOpen()) return false;

	EnsureCognitiveProfileExists(NPCId);

	FEGA_EpisodicMemorySlot NormalizedCandidate = CandidateEvent;
	NormalizedCandidate.NPCId = NPCId;
	if (NormalizedCandidate.CreatedDay <= 0) NormalizedCandidate.CreatedDay = CurrentDayIndex;
	if (NormalizedCandidate.LastReinforcedDay <= 0) NormalizedCandidate.LastReinforcedDay = NormalizedCandidate.CreatedDay;
	FEGA_MemoryRetentionSolver::NormalizeEpisodicSlot(NormalizedCandidate, Config);

	TArray<FEGA_EpisodicMemorySlot> ExistingSlots;
	if (!SessionStore.GetEpisodicMemoriesForNPC(NPCId, ExistingSlots)) return false;

	const int32 ExistingIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(ExistingSlots, NormalizedCandidate.EventId);
	if (ExistingIdx != INDEX_NONE)
	{
		const FEGA_EpisodicMemorySlot& ExistingSlot = ExistingSlots[ExistingIdx];
		const EEGA_EpistemicVerdict Verdict = FEGA_MemoryRetentionSolver::EvaluateEpistemicChallenge(ExistingSlot, NormalizedCandidate, Config);
		if (OutVerdict) *OutVerdict = Verdict;

		if (Verdict == EEGA_EpistemicVerdict::AcceptInsertOrUpdate)
		{
			NormalizedCandidate.SlotIndex = ExistingSlot.SlotIndex;
			if (ExistingSlot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance))
			{
				NormalizedCandidate.bPermanentLocked = true;
			}
			return SessionStore.UpsertEpisodicMemorySlot(NormalizedCandidate);
		}

		if (Verdict == EEGA_EpistemicVerdict::ConflictRouteToInbox)
		{
			FEGA_PendingInboxEntry ConflictEntry;
			ConflictEntry.ReceiverNPCId = NPCId;
			ConflictEntry.SenderNPCId = NormalizedCandidate.SourceNPCId;
			ConflictEntry.EventId = NormalizedCandidate.EventId;
			ConflictEntry.SubjectKey = NormalizedCandidate.SubjectKey;
			ConflictEntry.RumorSummary = NormalizedCandidate.SummaryText;
			ConflictEntry.PerceivedImportance = NormalizedCandidate.InitialImportance;
			ConflictEntry.SourceType = NormalizedCandidate.SourceType;
			ConflictEntry.VerbTag = NormalizedCandidate.VerbTag;
			ConflictEntry.LocationTag = NormalizedCandidate.LocationTag;
			ConflictEntry.SubjectAppearanceTags = NormalizedCandidate.SubjectAppearanceTags;
			ConflictEntry.bConflictsWithExistingMemory = true;
			ConflictEntry.ReceivedDay = NormalizedCandidate.CreatedDay;

			if (!SessionStore.InsertPendingInboxEntry(ConflictEntry)) return false;
			return SessionStore.SetNeedsConsolidation(NPCId, true);
		}

		return false;
	}

	const int32 TargetSlotIdx = FEGA_MemoryRetentionSolver::SelectSlotForEpisodicInsert(ExistingSlots, NormalizedCandidate.InitialImportance, Config);
	if (TargetSlotIdx == INDEX_NONE)
	{
		if (OutVerdict) *OutVerdict = EEGA_EpistemicVerdict::RejectLowerCredibility;
		return false;
	}

	NormalizedCandidate.SlotIndex = TargetSlotIdx;
	if (OutVerdict) *OutVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	return SessionStore.UpsertEpisodicMemorySlot(NormalizedCandidate);
}

bool UEGA_MemorySubsystem::GetEpisodicMemories(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const
{
	OutSlots.Reset();
	if (!IsMemorySystemEnabled()) return false;
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return false;
	return SessionStore.GetEpisodicMemoriesForNPC(NPCId, OutSlots);
}

bool UEGA_MemorySubsystem::GetSubjectRelation(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRelation) const
{
	OutRelation = FEGA_NPCSubjectRelationRow();
	if (!IsMemorySystemEnabled()) return false;
	if (NPCId.IsNone() || SubjectKey.IsNone() || !SessionStore.IsOpen()) return false;
	return SessionStore.GetSubjectRelation(NPCId, SubjectKey, OutRelation);
}

bool UEGA_MemorySubsystem::UpsertSubjectRelation(const FEGA_NPCSubjectRelationRow& InRelation)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("UpsertSubjectRelation"))) return false;
	if (InRelation.NPCId.IsNone() || InRelation.SubjectKey.IsNone()) return false;
	if (!EnsureSessionOpen()) return false;

	EnsureCognitiveProfileExists(InRelation.NPCId);
	return SessionStore.UpsertSubjectRelation(InRelation);
}

bool UEGA_MemorySubsystem::RecordSubjectDialogueAttempt(
	FName NPCId,
	FName SubjectKey,
	bool bIsRepeatedInput,
	double CurrentWorldSeconds,
	bool& bOutNowIgnored)
{
	bOutNowIgnored = false;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("RecordSubjectDialogueAttempt"))) return false;
	if (NPCId.IsNone() || SubjectKey.IsNone()) return false;
	if (!EnsureSessionOpen()) return false;

	EnsureCognitiveProfileExists(NPCId);

	FEGA_NPCSubjectRelationRow Relation;
	if (!SessionStore.GetSubjectRelation(NPCId, SubjectKey, Relation))
	{
		Relation.NPCId = NPCId;
		Relation.SubjectKey = SubjectKey;
	}

	bOutNowIgnored = FEGA_MemoryRetentionSolver::UpdateSubjectRepeatQuarantine(Relation, bIsRepeatedInput, CurrentWorldSeconds, Config);
	Relation.SanitizeInPlace();
	return SessionStore.UpsertSubjectRelation(Relation);
}

bool UEGA_MemorySubsystem::IsSubjectCurrentlyIgnored(FName NPCId, FName SubjectKey, double CurrentWorldSeconds) const
{
	if (!IsMemorySystemEnabled()) return false;
	if (NPCId.IsNone() || SubjectKey.IsNone() || !SessionStore.IsOpen()) return false;

	FEGA_NPCSubjectRelationRow Relation;
	if (!SessionStore.GetSubjectRelation(NPCId, SubjectKey, Relation)) return false;
	return Relation.IsIgnoredAt(CurrentWorldSeconds);
}

bool UEGA_MemorySubsystem::ClearSubjectQuarantine(FName NPCId, FName SubjectKey)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("ClearSubjectQuarantine"))) return false;
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return false;

	if (!SubjectKey.IsNone())
	{
		FEGA_NPCSubjectRelationRow Relation;
		if (!SessionStore.GetSubjectRelation(NPCId, SubjectKey, Relation)) return false;
		if (Relation.IgnoreUntilWorldSeconds <= 0.0 && Relation.ConsecutiveRepeatCount <= 0) return true;

		Relation.IgnoreUntilWorldSeconds = 0.0;
		Relation.ConsecutiveRepeatCount = 0;
		Relation.SanitizeInPlace();
		return SessionStore.UpsertSubjectRelation(Relation);
	}

	TArray<FEGA_NPCSubjectRelationRow> AllRelations;
	if (!SessionStore.GetAllSubjectRelationsForNPC(NPCId, AllRelations)) return false;

	bool bClearedAny = false;
	for (FEGA_NPCSubjectRelationRow& Relation : AllRelations)
	{
		if (Relation.IgnoreUntilWorldSeconds <= 0.0 && Relation.ConsecutiveRepeatCount <= 0) continue;
		Relation.IgnoreUntilWorldSeconds = 0.0;
		Relation.ConsecutiveRepeatCount = 0;
		Relation.SanitizeInPlace();
		if (SessionStore.UpsertSubjectRelation(Relation)) bClearedAny = true;
	}
	return bClearedAny;
}

bool UEGA_MemorySubsystem::GetCognitiveProfile(FName NPCId, FEGA_NPCCognitiveProfileRow& OutProfile) const
{
	OutProfile = FEGA_NPCCognitiveProfileRow();
	if (!IsMemorySystemEnabled()) return false;
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return false;
	return SessionStore.GetCognitiveProfile(NPCId, OutProfile);
}

bool UEGA_MemorySubsystem::UpsertCognitiveProfile(const FEGA_NPCCognitiveProfileRow& InProfile)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("UpsertCognitiveProfile"))) return false;
	if (!InProfile.IsValidRow()) return false;
	if (!EnsureSessionOpen()) return false;
	return SessionStore.UpsertCognitiveProfile(InProfile);
}

bool UEGA_MemorySubsystem::PropagateEncounterGossip(
	FName SenderNPCId,
	FName ReceiverNPCId,
	int32 CurrentDay,
	int32* OutTransferredCount,
	int32* OutConflictInboxCount)
{
	if (OutTransferredCount) *OutTransferredCount = 0;
	if (OutConflictInboxCount) *OutConflictInboxCount = 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("PropagateEncounterGossip"))) return false;
	if (SenderNPCId.IsNone() || ReceiverNPCId.IsNone() || SenderNPCId == ReceiverNPCId) return false;
	if (!EnsureSessionOpen()) return false;

	TArray<FEGA_EpisodicMemorySlot> SenderSlots;
	TArray<FEGA_EpisodicMemorySlot> ReceiverSlots;
	TArray<FEGA_PendingInboxEntry> ReceiverInbox;
	if (!SessionStore.GetEpisodicMemoriesForNPC(SenderNPCId, SenderSlots)) return false;
	if (!SessionStore.GetEpisodicMemoriesForNPC(ReceiverNPCId, ReceiverSlots)) return false;
	if (!SessionStore.GetPendingInboxForNPC(ReceiverNPCId, ReceiverInbox)) return false;

	const TArray<FEGA_GossipTransferDecision> Decisions = FEGA_MemoryRetentionSolver::EvaluateZeroComputeGossip(
		SenderNPCId,
		SenderSlots,
		ReceiverNPCId,
		ReceiverSlots,
		ReceiverInbox,
		CurrentDay,
		Config);

	EnsureCognitiveProfileExists(ReceiverNPCId);
	bool bNeedsConsolidationMarked = false;

	for (const FEGA_GossipTransferDecision& Decision : Decisions)
	{
		if (!Decision.bShouldTransfer) continue;

		if (Decision.bRouteToPendingInbox)
		{
			if (!SessionStore.InsertPendingInboxEntry(Decision.InboxPayload)) return false;
			if (OutConflictInboxCount) ++(*OutConflictInboxCount);
			if (Decision.bMarkNeedsConsolidation) bNeedsConsolidationMarked = true;
		}
		else if (Decision.DirectTargetSlotIndex != INDEX_NONE)
		{
			if (!SessionStore.UpsertEpisodicMemorySlot(Decision.DirectSlotPayload)) return false;
			if (OutTransferredCount) ++(*OutTransferredCount);
		}
	}

	if (bNeedsConsolidationMarked && !SessionStore.SetNeedsConsolidation(ReceiverNPCId, true)) return false;

	return true;
}

bool UEGA_MemorySubsystem::CorrectRumorDiscrepancy(FName NPCId, const FString& EventId, const FString& CorrectedSummary, int32 CurrentDay)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("CorrectRumorDiscrepancy"))) return false;
	if (NPCId.IsNone() || EventId.IsEmpty()) return false;
	const FString TrimmedSummary = CorrectedSummary.TrimStartAndEnd();
	if (TrimmedSummary.IsEmpty()) return false;
	if (!EnsureSessionOpen()) return false;

	TArray<FEGA_EpisodicMemorySlot> ExistingSlots;
	if (!SessionStore.GetEpisodicMemoriesForNPC(NPCId, ExistingSlots)) return false;

	const int32 ExistingIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(ExistingSlots, EventId);
	if (ExistingIdx == INDEX_NONE) return false;

	FEGA_EpisodicMemorySlot TargetSlot = ExistingSlots[ExistingIdx];
	if (TargetSlot.HearsayHopCount <= 0) return false;

	TargetSlot.SummaryText = TrimmedSummary;
	TargetSlot.RumorDistortionTag = FName(TEXT("VerifiedCorrected"));
	TargetSlot.SourceCredibilityWeight = 0.85f;
	TargetSlot.LastReinforcedDay = (CurrentDay > 0) ? CurrentDay : CurrentDayIndex;
	return SessionStore.UpsertEpisodicMemorySlot(TargetSlot);
}

bool UEGA_MemorySubsystem::PropagateEncounterGossipWithPersonaBias(
	FName SenderNPCId,
	FGameplayTag SenderArchetypeTag,
	FName ReceiverNPCId,
	int32 CurrentDay,
	int32* OutTransferredCount,
	int32* OutConflictInboxCount)
{
	if (OutTransferredCount) *OutTransferredCount = 0;
	if (OutConflictInboxCount) *OutConflictInboxCount = 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("PropagateEncounterGossipWithPersonaBias"))) return false;
	if (SenderNPCId.IsNone() || ReceiverNPCId.IsNone() || SenderNPCId == ReceiverNPCId) return false;
	if (!EnsureSessionOpen()) return false;

	TArray<FEGA_EpisodicMemorySlot> SenderSlots;
	TArray<FEGA_EpisodicMemorySlot> ReceiverSlots;
	TArray<FEGA_PendingInboxEntry> ReceiverInbox;
	TArray<FEGA_NPCSubjectRelationRow> SenderRelationRows;
	if (!SessionStore.GetEpisodicMemoriesForNPC(SenderNPCId, SenderSlots)) return false;
	if (!SessionStore.GetEpisodicMemoriesForNPC(ReceiverNPCId, ReceiverSlots)) return false;
	if (!SessionStore.GetPendingInboxForNPC(ReceiverNPCId, ReceiverInbox)) return false;
	if (!SessionStore.GetAllSubjectRelationsForNPC(SenderNPCId, SenderRelationRows)) return false;

	TMap<FName, FEGA_NPCSubjectRelationRow> SenderRelationsMap;
	SenderRelationsMap.Reserve(SenderRelationRows.Num());
	for (const FEGA_NPCSubjectRelationRow& RelRow : SenderRelationRows)
	{
		if (!RelRow.SubjectKey.IsNone())
		{
			SenderRelationsMap.Add(RelRow.SubjectKey, RelRow);
		}
	}

	const TArray<FEGA_GossipTransferDecision> Decisions = FEGA_MemoryRetentionSolver::EvaluatePersonaBiasedZeroComputeGossip(
		SenderNPCId,
		SenderArchetypeTag,
		SenderRelationsMap,
		SenderSlots,
		ReceiverNPCId,
		ReceiverSlots,
		ReceiverInbox,
		CurrentDay,
		Config);

	EnsureCognitiveProfileExists(ReceiverNPCId);
	bool bNeedsConsolidationMarked = false;

	for (const FEGA_GossipTransferDecision& Decision : Decisions)
	{
		if (!Decision.bShouldTransfer) continue;

		if (Decision.bRouteToPendingInbox)
		{
			if (!SessionStore.InsertPendingInboxEntry(Decision.InboxPayload)) return false;
			if (OutConflictInboxCount) ++(*OutConflictInboxCount);
			if (Decision.bMarkNeedsConsolidation) bNeedsConsolidationMarked = true;
		}
		else if (Decision.DirectTargetSlotIndex != INDEX_NONE)
		{
			if (!SessionStore.UpsertEpisodicMemorySlot(Decision.DirectSlotPayload)) return false;
			if (OutTransferredCount) ++(*OutTransferredCount);
		}
	}

	if (bNeedsConsolidationMarked && !SessionStore.SetNeedsConsolidation(ReceiverNPCId, true)) return false;

	return true;
}

bool UEGA_MemorySubsystem::UpsertCommitment(const FEGA_CommitmentRow& CommitmentRow)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("UpsertCommitment"))) return false;
	if (!CommitmentRow.IsValidRow()) return false;
	if (!EnsureSessionOpen()) return false;

	if (!SessionStore.UpsertCommitmentRow(CommitmentRow)) return false;
	OnCommitmentsChanged.Broadcast();
	return true;
}

TArray<FEGA_CommitmentRow> UEGA_MemorySubsystem::GetCommitmentsForPromisor(FName PromisorId, bool bOnlyOpen) const
{
	TArray<FEGA_CommitmentRow> OutRows;
	if (!IsMemorySystemEnabled()) return OutRows;
	if (PromisorId.IsNone() || !SessionStore.IsOpen()) return OutRows;
	SessionStore.LoadCommitmentsByPromisor(PromisorId, bOnlyOpen, OutRows);
	return OutRows;
}

TArray<FEGA_CommitmentRow> UEGA_MemorySubsystem::GetCommitmentsForPromisee(FName PromiseeKey, bool bOnlyOpen) const
{
	TArray<FEGA_CommitmentRow> OutRows;
	if (!IsMemorySystemEnabled()) return OutRows;
	if (PromiseeKey.IsNone() || !SessionStore.IsOpen()) return OutRows;
	SessionStore.LoadCommitmentsByPromisee(PromiseeKey, bOnlyOpen, OutRows);
	return OutRows;
}

TArray<FEGA_CommitmentRow> UEGA_MemorySubsystem::GetAllOpenCommitments() const
{
	TArray<FEGA_CommitmentRow> OutRows;
	if (!IsMemorySystemEnabled()) return OutRows;
	if (!SessionStore.IsOpen()) return OutRows;
	SessionStore.LoadAllOpenCommitments(OutRows);
	return OutRows;
}

bool UEGA_MemorySubsystem::MarkCommitmentReadyToClaim(const FString& CommitmentId)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("MarkCommitmentReadyToClaim"))) return false;
	if (CommitmentId.IsEmpty()) return false;
	if (!EnsureSessionOpen()) return false;

	FEGA_CommitmentRow ExistingRow;
	if (!SessionStore.GetCommitmentById(CommitmentId, ExistingRow)) return false;
	if (!ExistingRow.IsOpenCommitment()) return false;

	if (!SessionStore.UpdateCommitmentStatus(CommitmentId, EEGA_CommitmentStatus::ReadyToClaim)) return false;
	OnCommitmentsChanged.Broadcast();
	return true;
}

bool UEGA_MemorySubsystem::FulfillCommitment(const FString& CommitmentId, int32 CurrentDay)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("FulfillCommitment"))) return false;
	if (CommitmentId.IsEmpty()) return false;
	if (!EnsureSessionOpen()) return false;

	FEGA_CommitmentRow Row;
	if (!SessionStore.GetCommitmentById(CommitmentId, Row)) return false;
	if (!Row.IsOpenCommitment()) return false;

	if (!SessionStore.UpdateCommitmentStatus(CommitmentId, EEGA_CommitmentStatus::Fulfilled)) return false;

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : CurrentDayIndex;
	const FString ItemOrNotes = !Row.ItemId.IsNone()
		? Row.ItemId.ToString()
		: (Row.Notes.IsEmpty() ? TEXT("约定") : Row.Notes);

	auto ApplyFulfillmentEffects = [this, &Row, EffectiveDay, &ItemOrNotes](FName OwnerId, FName OtherKey, const TCHAR* EventSuffix)
	{
		if (OwnerId.IsNone() || OtherKey.IsNone()) return;

		EnsureCognitiveProfileExists(OwnerId);
		FEGA_NPCSubjectRelationRow Relation;
		if (!SessionStore.GetSubjectRelation(OwnerId, OtherKey, Relation))
		{
			Relation.NPCId = OwnerId;
			Relation.SubjectKey = OtherKey;
		}
		Relation.RespectScore = FMath::Clamp(Relation.RespectScore + 12.0f, 0.0f, 100.0f);
		Relation.SanitizeInPlace();
		SessionStore.UpsertSubjectRelation(Relation);

		FEGA_EpisodicMemorySlot FulfillSlot;
		FulfillSlot.NPCId = OwnerId;
		FulfillSlot.EventId = FString::Printf(TEXT("CommitFulfill_%s%s"), *Row.CommitmentId, EventSuffix);
		FulfillSlot.SubjectKey = OtherKey;
		FulfillSlot.SummaryText = FString::Printf(TEXT("与%s的承诺已按期履行（%s）。"), *OtherKey.ToString(), *ItemOrNotes);
		FulfillSlot.InitialImportance = 72.0f;
		FulfillSlot.CurrentRetentionScore = 72.0f;
		FulfillSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
		FulfillSlot.SourceCredibilityWeight = 1.0f;
		FulfillSlot.VerbTag = EGA_Tags::Verb_FulfillCommitment;
		FulfillSlot.LocationTag = Row.LocationTag;
		FulfillSlot.CreatedDay = EffectiveDay;
		FulfillSlot.LastReinforcedDay = EffectiveDay;
		RecordEpisodicMemory(OwnerId, FulfillSlot);
	};

	ApplyFulfillmentEffects(Row.PromiseeKey, Row.PromisorId, TEXT(""));
	if (Row.PromisorId != Row.PromiseeKey)
	{
		ApplyFulfillmentEffects(Row.PromisorId, Row.PromiseeKey, TEXT("_Promisor"));
	}

	OnCommitmentsChanged.Broadcast();
	return true;
}

int32 UEGA_MemorySubsystem::EvaluateOverdueCommitments(int32 CurrentDay, float CurrentHour, TArray<FEGA_CommitmentRow>& OutNewlyBroken)
{
	OutNewlyBroken.Reset();
	if (!IsMemorySystemEnabled()) return 0;
	if (!CheckMutationAuthority(TEXT("EvaluateOverdueCommitments"))) return 0;
	if (!EnsureSessionOpen()) return 0;

	TArray<FEGA_CommitmentRow> OpenRows;
	if (!SessionStore.LoadAllOpenCommitments(OpenRows)) return 0;

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : CurrentDayIndex;
	for (FEGA_CommitmentRow& Row : OpenRows)
	{
		if (!Row.IsOverdueAt(CurrentDay, CurrentHour)) continue;
		if (!SessionStore.UpdateCommitmentStatus(Row.CommitmentId, EEGA_CommitmentStatus::Broken)) continue;

		Row.Status = EEGA_CommitmentStatus::Broken;
		const FString ItemOrNotes = !Row.ItemId.IsNone()
			? Row.ItemId.ToString()
			: (Row.Notes.IsEmpty() ? TEXT("约定") : Row.Notes);

		// Drop RespectScore by 25 for the breaching party (PromisorId) on PromiseeKey's relation row
		EnsureCognitiveProfileExists(Row.PromiseeKey);
		FEGA_NPCSubjectRelationRow PromiseeRel;
		if (!SessionStore.GetSubjectRelation(Row.PromiseeKey, Row.PromisorId, PromiseeRel))
		{
			PromiseeRel.NPCId = Row.PromiseeKey;
			PromiseeRel.SubjectKey = Row.PromisorId;
		}
		PromiseeRel.RespectScore = FMath::Clamp(PromiseeRel.RespectScore - 25.0f, 0.0f, 100.0f);
		PromiseeRel.SanitizeInPlace();
		SessionStore.UpsertSubjectRelation(PromiseeRel);

		FEGA_EpisodicMemorySlot PromiseeBreachSlot;
		PromiseeBreachSlot.NPCId = Row.PromiseeKey;
		PromiseeBreachSlot.EventId = FString::Printf(TEXT("CommitBreach_%s"), *Row.CommitmentId);
		PromiseeBreachSlot.SubjectKey = Row.PromisorId;
		PromiseeBreachSlot.SummaryText = FString::Printf(
			TEXT("%s违背了截止第%d天%.1f时的承诺（%s）。"),
			*Row.PromisorId.ToString(),
			Row.DueDay,
			Row.DueHour,
			*ItemOrNotes);
		PromiseeBreachSlot.InitialImportance = 82.0f;
		PromiseeBreachSlot.CurrentRetentionScore = 82.0f;
		PromiseeBreachSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
		PromiseeBreachSlot.SourceCredibilityWeight = 1.0f;
		PromiseeBreachSlot.VerbTag = EGA_Tags::Verb_BreachCommitment;
		PromiseeBreachSlot.LocationTag = Row.LocationTag;
		PromiseeBreachSlot.CreatedDay = EffectiveDay;
		PromiseeBreachSlot.LastReinforcedDay = EffectiveDay;
		RecordEpisodicMemory(Row.PromiseeKey, PromiseeBreachSlot);

		if (Row.PromisorId != Row.PromiseeKey)
		{
			FEGA_EpisodicMemorySlot PromisorBreachSlot;
			PromisorBreachSlot.NPCId = Row.PromisorId;
			PromisorBreachSlot.EventId = FString::Printf(TEXT("CommitBreach_%s_Self"), *Row.CommitmentId);
			PromisorBreachSlot.SubjectKey = Row.PromiseeKey;
			PromisorBreachSlot.SummaryText = FString::Printf(
				TEXT("未能按期履行对%s截止第%d天%.1f时的承诺（%s）。"),
				*Row.PromiseeKey.ToString(),
				Row.DueDay,
				Row.DueHour,
				*ItemOrNotes);
			PromisorBreachSlot.InitialImportance = 82.0f;
			PromisorBreachSlot.CurrentRetentionScore = 82.0f;
			PromisorBreachSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
			PromisorBreachSlot.SourceCredibilityWeight = 1.0f;
			PromisorBreachSlot.VerbTag = EGA_Tags::Verb_BreachCommitment;
			PromisorBreachSlot.LocationTag = Row.LocationTag;
			PromisorBreachSlot.CreatedDay = EffectiveDay;
			PromisorBreachSlot.LastReinforcedDay = EffectiveDay;
			RecordEpisodicMemory(Row.PromisorId, PromisorBreachSlot);
		}

		OutNewlyBroken.Add(Row);
	}

	if (!OutNewlyBroken.IsEmpty()) OnCommitmentsChanged.Broadcast();
	return OutNewlyBroken.Num();
}

bool UEGA_MemorySubsystem::RecordDebt(const FEGA_DebtLedgerRow& DebtRow)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("RecordDebt"))) return false;
	if (!DebtRow.IsValidRow()) return false;
	if (!EnsureSessionOpen()) return false;

	if (!SessionStore.UpsertDebtRow(DebtRow)) return false;
	OnDebtsChanged.Broadcast();
	return true;
}

TArray<FEGA_DebtLedgerRow> UEGA_MemorySubsystem::GetDebtsForDebtor(FName DebtorId, bool bOnlyUnpaid) const
{
	TArray<FEGA_DebtLedgerRow> OutRows;
	if (!IsMemorySystemEnabled()) return OutRows;
	if (DebtorId.IsNone() || !SessionStore.IsOpen()) return OutRows;
	SessionStore.LoadDebtsByDebtor(DebtorId, bOnlyUnpaid, OutRows);
	return OutRows;
}

TArray<FEGA_DebtLedgerRow> UEGA_MemorySubsystem::GetDebtsForCreditor(FName CreditorId, bool bOnlyUnpaid) const
{
	TArray<FEGA_DebtLedgerRow> OutRows;
	if (!IsMemorySystemEnabled()) return OutRows;
	if (CreditorId.IsNone() || !SessionStore.IsOpen()) return OutRows;
	SessionStore.LoadDebtsByCreditor(CreditorId, bOnlyUnpaid, OutRows);
	return OutRows;
}

bool UEGA_MemorySubsystem::RepayDebt(const FString& DebtId, int32 CurrentDay)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("RepayDebt"))) return false;
	if (DebtId.IsEmpty()) return false;
	if (!EnsureSessionOpen()) return false;

	FEGA_DebtLedgerRow Row;
	if (!SessionStore.GetDebtById(DebtId, Row)) return false;
	if (!Row.IsUnpaid()) return false;

	if (!SessionStore.UpdateDebtStatus(DebtId, EEGA_DebtStatus::Paid)) return false;

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : CurrentDayIndex;
	FEGA_EpisodicMemorySlot RepaySlot;
	RepaySlot.NPCId = Row.CreditorId;
	RepaySlot.EventId = FString::Printf(TEXT("DebtRepaid_%s"), *Row.DebtId);
	RepaySlot.SubjectKey = Row.DebtorId;
	RepaySlot.SummaryText = FString::Printf(
		TEXT("%s清偿了%d金币欠款（%s）。"),
		*Row.DebtorId.ToString(),
		Row.AmountCoins,
		Row.ItemReason.IsEmpty() ? TEXT("赊账") : *Row.ItemReason);
	RepaySlot.InitialImportance = 55.0f;
	RepaySlot.CurrentRetentionScore = 55.0f;
	RepaySlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	RepaySlot.SourceCredibilityWeight = 1.0f;
	RepaySlot.VerbTag = EGA_Tags::Verb_FulfillCommitment;
	RepaySlot.CreatedDay = EffectiveDay;
	RepaySlot.LastReinforcedDay = EffectiveDay;
	RecordEpisodicMemory(Row.CreditorId, RepaySlot);

	OnDebtsChanged.Broadcast();
	return true;
}

int32 UEGA_MemorySubsystem::EvaluateOverdueDebts(int32 CurrentDay, TArray<FEGA_DebtLedgerRow>& OutNewlyOverdue)
{
	OutNewlyOverdue.Reset();
	if (!IsMemorySystemEnabled()) return 0;
	if (!CheckMutationAuthority(TEXT("EvaluateOverdueDebts"))) return 0;
	if (!EnsureSessionOpen()) return 0;

	TArray<FEGA_DebtLedgerRow> UnpaidRows;
	if (!SessionStore.LoadAllUnpaidDebts(UnpaidRows)) return 0;

	const int32 EffectiveDay = (CurrentDay > 0) ? CurrentDay : CurrentDayIndex;
	for (FEGA_DebtLedgerRow& Row : UnpaidRows)
	{
		if (Row.Status != EEGA_DebtStatus::Open || CurrentDay < Row.DueDay) continue;
		if (!SessionStore.UpdateDebtStatus(Row.DebtId, EEGA_DebtStatus::Overdue)) continue;

		Row.Status = EEGA_DebtStatus::Overdue;

		FEGA_EpisodicMemorySlot OverdueSlot;
		OverdueSlot.NPCId = Row.CreditorId;
		OverdueSlot.EventId = FString::Printf(TEXT("DebtOverdue_%s"), *Row.DebtId);
		OverdueSlot.SubjectKey = Row.DebtorId;
		OverdueSlot.SummaryText = FString::Printf(
			TEXT("%s拖欠%d金币欠款已逾期（%s）。"),
			*Row.DebtorId.ToString(),
			Row.AmountCoins,
			Row.ItemReason.IsEmpty() ? TEXT("赊账") : *Row.ItemReason);
		OverdueSlot.InitialImportance = 78.0f;
		OverdueSlot.CurrentRetentionScore = 78.0f;
		OverdueSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
		OverdueSlot.SourceCredibilityWeight = 1.0f;
		OverdueSlot.VerbTag = EGA_Tags::Verb_UnpaidDebt;
		OverdueSlot.CreatedDay = EffectiveDay;
		OverdueSlot.LastReinforcedDay = EffectiveDay;
		RecordEpisodicMemory(Row.CreditorId, OverdueSlot);

		OutNewlyOverdue.Add(Row);
	}

	if (!OutNewlyOverdue.IsEmpty()) OnDebtsChanged.Broadcast();
	return OutNewlyOverdue.Num();
}

bool UEGA_MemorySubsystem::GetPendingInbox(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutInbox) const
{
	OutInbox.Reset();
	if (!IsMemorySystemEnabled()) return false;
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return false;
	return SessionStore.GetPendingInboxForNPC(NPCId, OutInbox);
}

int32 UEGA_MemorySubsystem::GetPendingInboxCount(FName NPCId) const
{
	if (!IsMemorySystemEnabled()) return 0;
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return 0;
	return SessionStore.CountPendingInboxEntries(NPCId);
}

bool UEGA_MemorySubsystem::ApplyLazyConsolidation(
	FName NPCId,
	FName SubjectKey,
	const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
	int32 CurrentDay,
	FEGA_ConsolidationApplyResult* OutResult,
	int64 MaxConsumedInboxRowId,
	bool bIsSleepRumination)
{
	if (OutResult) *OutResult = FEGA_ConsolidationApplyResult();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsLazyConsolidationEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("ApplyLazyConsolidation"))) return false;
	if (NPCId.IsNone()) return false;
	if (!EnsureSessionOpen()) return false;

	FEGA_ConsolidationApplyResult CapturedApplyResult;
	const bool bCommitted = SessionStore.ExecuteAtomicConsolidationTransaction(
		NPCId,
		SubjectKey,
		MaxConsumedInboxRowId,
		[&](
			TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
			FEGA_NPCSubjectRelationRow& InOutRelation,
			FEGA_NPCCognitiveProfileRow& InOutProfile,
			const TArray<FEGA_PendingInboxEntry>& AllPendingInbox,
			bool& bOutWriteSlots,
			bool& bOutWriteRelation,
			bool& bOutDeleteConsumedInbox) -> bool
		{
			TArray<FEGA_PendingInboxEntry> ConsumedInbox;
			if (MaxConsumedInboxRowId > 0)
			{
				ConsumedInbox.Reserve(AllPendingInbox.Num());
				for (const FEGA_PendingInboxEntry& Entry : AllPendingInbox)
				{
					if (Entry.InboxRowId <= MaxConsumedInboxRowId)
					{
						ConsumedInbox.Add(Entry);
					}
				}
			}

			TOptional<FEGA_EpisodicMemorySlot> MatchedInboxCandidate;
			// Direct conversation departure summaries created by the NPC's own Hippocampus consolidation (no pending hearsay inbox)
			// represent first-hand lived dialogue experience (1.0), NOT UnverifiedPlayerClaim (0.2).
			// EGA v4.1.2: Updating an existing non-locked DialogueSummary slot (empty/DialogueSummary_ EventId, same SubjectKey)
			// is also a benign first-hand update — NEVER a player gaslighting lie — while witnessed world events (non-empty EventId)
			// and permanently locked slots remain strictly protected by UnverifiedPlayerClaim sovereignty!
			bool bIsBenignDialogueSummaryOverwrite = false;
			if (ConsumedInbox.IsEmpty()
				&& !bIsSleepRumination
				&& ConsolidationOutput.Operation == EEGA_MemoryOperation::Overwrite
				&& ConsolidationOutput.TargetSlotIndex >= 0)
			{
				const int32 TargetArrIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexBySlotNumber(InOutSlots, ConsolidationOutput.TargetSlotIndex);
				if (TargetArrIdx != INDEX_NONE)
				{
					const FEGA_EpisodicMemorySlot& TargetSlot = InOutSlots[TargetArrIdx];
					const bool bIsDialogueSummarySlot = TargetSlot.EventId.IsEmpty()
						|| TargetSlot.EventId.StartsWith(TEXT("DialogueSummary_"));
					const bool bSameSubject = !SubjectKey.IsNone() && TargetSlot.SubjectKey == SubjectKey;
					const bool bNotLocked = !TargetSlot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance);
					bIsBenignDialogueSummaryOverwrite = bIsDialogueSummarySlot && bSameSubject && bNotLocked;
				}
			}
			const bool bIsDirectConversationRecord =
				ConsumedInbox.IsEmpty()
				&& !bIsSleepRumination
				&& (ConsolidationOutput.Operation == EEGA_MemoryOperation::Add || bIsBenignDialogueSummaryOverwrite);
			EEGA_EpistemicSourceType ChallengingSource = bIsDirectConversationRecord
				? EEGA_EpistemicSourceType::FirstHandWitnessed
				: EEGA_EpistemicSourceType::UnverifiedPlayerClaim;

			if (!ConsumedInbox.IsEmpty())
			{
				const FEGA_PendingInboxEntry* BestEntry = nullptr;
				if (ConsolidationOutput.Operation == EEGA_MemoryOperation::Overwrite && ConsolidationOutput.TargetSlotIndex >= 0)
				{
					const int32 TargetArrIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexBySlotNumber(InOutSlots, ConsolidationOutput.TargetSlotIndex);
					if (TargetArrIdx != INDEX_NONE && !InOutSlots[TargetArrIdx].EventId.IsEmpty())
					{
						for (const FEGA_PendingInboxEntry& Entry : ConsumedInbox)
						{
							if (Entry.EventId == InOutSlots[TargetArrIdx].EventId)
							{
								BestEntry = &Entry;
								break;
							}
						}
					}
				}

				if (!BestEntry)
				{
					for (const FEGA_PendingInboxEntry& Entry : ConsumedInbox)
					{
						if (!SubjectKey.IsNone() && Entry.SubjectKey == SubjectKey)
						{
							BestEntry = &Entry;
							break;
						}
					}
				}

				if (!BestEntry) BestEntry = &ConsumedInbox[0];

				MatchedInboxCandidate = BestEntry->ToCandidateMemorySlot();
				ChallengingSource = BestEntry->SourceType;
			}

			FEGA_MemoryConsolidationOutput EffectiveOutput = ConsolidationOutput;
			if (bIsSleepRumination && ConsumedInbox.IsEmpty() && EffectiveOutput.Operation == EEGA_MemoryOperation::Overwrite)
			{
				// Private overnight rumination with empty Pending_Inbox is NOT an unverified player gaslighting claim:
				// protect locked/witness slots by downgrading the slot write to Ignore so TomorrowAutonomousGoalTag & impression still commit.
				const int32 TargetArrIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexBySlotNumber(InOutSlots, EffectiveOutput.TargetSlotIndex);
				if (TargetArrIdx != INDEX_NONE)
				{
					const FEGA_EpisodicMemorySlot& TargetSlot = InOutSlots[TargetArrIdx];
					if (TargetSlot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed
						|| TargetSlot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance))
					{
						EffectiveOutput.Operation = EEGA_MemoryOperation::Ignore;
						EffectiveOutput.TargetSlotIndex = -1;
					}
				}
			}

			CapturedApplyResult = FEGA_MemoryRetentionSolver::ApplyConsolidationOutput(
				EffectiveOutput,
				InOutSlots,
				InOutRelation,
				CurrentDay,
				Config,
				MatchedInboxCandidate.GetPtrOrNull(),
				ChallengingSource,
				&InOutProfile);

			if (!CapturedApplyResult.bExecuted || CapturedApplyResult.bSovereigntyBlockedOverwrite)
			{
				return false;
			}

			bOutWriteSlots = CapturedApplyResult.bSlotsModified;
			bOutWriteRelation = CapturedApplyResult.bRelationUpdated;
			bOutDeleteConsumedInbox = (MaxConsumedInboxRowId > 0 && !ConsumedInbox.IsEmpty());
			return true;
		});

	if (!bCommitted)
	{
		// Preserve sovereignty/rejection diagnostics while ensuring caller never treats a rolled-back DB error as committed!
		if (OutResult)
		{
			if (CapturedApplyResult.bSovereigntyBlockedOverwrite || !CapturedApplyResult.bExecuted)
			{
				*OutResult = CapturedApplyResult;
			}
			else
			{
				*OutResult = CapturedApplyResult;
				OutResult->bExecuted = false;
				OutResult->bSlotsModified = false;
				OutResult->bRelationUpdated = false;
				UE_LOG(LogTemp, Warning,
					TEXT("[EGA_MemorySubsystem] ApplyLazyConsolidation transaction rolled back for NPC '%s': %s"),
					*NPCId.ToString(),
					*SessionStore.GetLastError());
			}
		}
		return false;
	}

	if (OutResult) *OutResult = CapturedApplyResult;
	return true;
}

bool UEGA_MemorySubsystem::AdvanceDayAndDecayMemories(int32 DaysElapsed, int32 NewDayIndex, int32* OutPurgedSlotsCount)
{
	if (OutPurgedSlotsCount) *OutPurgedSlotsCount = 0;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled(Config)) return false;
	if (!CheckMutationAuthority(TEXT("AdvanceDayAndDecayMemories"))) return false;
	if (!EnsureSessionOpen()) return false;

	CurrentDayIndex = FMath::Max(CurrentDayIndex, NewDayIndex);
	if (DaysElapsed <= 0) return true;

	TArray<FName> DistinctNPCIds;
	if (!SessionStore.GetDistinctEpisodicNPCIds(DistinctNPCIds)) return false;

	int32 TotalPurged = 0;
	for (const FName& NPCId : DistinctNPCIds)
	{
		TArray<FEGA_EpisodicMemorySlot> Slots;
		if (!SessionStore.GetEpisodicMemoriesForNPC(NPCId, Slots)) return false;

		TArray<int32> PurgedIndices;
		const int32 PurgedCount = FEGA_MemoryRetentionSolver::ApplyDailyDecayToSlots(Slots, DaysElapsed, PurgedIndices, Config);
		if (!SessionStore.ReplaceAllEpisodicMemoriesForNPC(NPCId, Slots)) return false;
		TotalPurged += PurgedCount;
	}

	if (OutPurgedSlotsCount) *OutPurgedSlotsCount = TotalPurged;
	return true;
}

bool UEGA_MemorySubsystem::UpsertRegionEpithet(const FEGA_RegionEpithetRow& InEpithet)
{
	if (!IsMemorySystemEnabled()) return false;
	if (!CheckMutationAuthority(TEXT("UpsertRegionEpithet"))) return false;
	if (!InEpithet.RegionTag.IsValid() || InEpithet.SubjectKey.IsNone()) return false;
	if (!EnsureSessionOpen()) return false;
	return SessionStore.UpsertRegionEpithet(InEpithet);
}

bool UEGA_MemorySubsystem::GetRegionEpithetForSubject(FGameplayTag RegionTag, FName SubjectKey, FEGA_RegionEpithetRow& OutEpithet) const
{
	OutEpithet = FEGA_RegionEpithetRow();
	if (!IsMemorySystemEnabled()) return false;
	if (!RegionTag.IsValid() || SubjectKey.IsNone() || !SessionStore.IsOpen()) return false;
	return SessionStore.GetRegionEpithet(RegionTag, SubjectKey, OutEpithet);
}

bool UEGA_MemorySubsystem::RecordPerceivedWorldFact(FName ObserverNPCId, const FEGA_PerceivedWorldFact& Fact)
{
	if (ObserverNPCId.IsNone() || Fact.SubjectId.IsNone() || Fact.FactKey.IsNone()) return false;
	if (!CheckMutationAuthority(TEXT("RecordPerceivedWorldFact"))) return false;

	FEGA_PerceivedWorldFact Normalized = Fact;
	Normalized.ObserverNPCId = ObserverNPCId;
	if (Normalized.SourceEntityId.IsNone()) Normalized.SourceEntityId = ObserverNPCId;
	Normalized.Confidence01 = FMath::Clamp(Normalized.Confidence01, 0.0f, 1.0f);

	TArray<FEGA_PerceivedWorldFact>& Facts = PerceivedFactsByNPC.FindOrAdd(ObserverNPCId);
	for (int32 Idx = 0; Idx < Facts.Num(); ++Idx)
	{
		FEGA_PerceivedWorldFact& Existing = Facts[Idx];
		if (Existing.SubjectId != Normalized.SubjectId || Existing.FactKey != Normalized.FactKey) continue;

		// Epistemic guard: a rumor / lower-confidence claim MUST NEVER overwrite a fresher direct 1.0 sensory sighting!
		const bool bExistingIsDirectSight = Existing.Confidence01 >= 0.99f;
		const bool bIncomingIsDirectSight = Normalized.Confidence01 >= 0.99f;
		if (bExistingIsDirectSight && !bIncomingIsDirectSight && Existing.ObservedSimHours >= Normalized.ObservedSimHours - 0.001)
		{
			return false;
		}
		// Never overwrite a newer observation with a strictly older observation of equal or lower confidence.
		if (Normalized.ObservedSimHours < Existing.ObservedSimHours - 0.001 && Normalized.Confidence01 <= Existing.Confidence01)
		{
			return false;
		}

		Existing = MoveTemp(Normalized);
		// Move touched entry to the front for LRU eviction order.
		if (Idx > 0)
		{
			FEGA_PerceivedWorldFact Moved = MoveTemp(Facts[Idx]);
			Facts.RemoveAt(Idx);
			Facts.Insert(MoveTemp(Moved), 0);
		}
		return true;
	}

	Facts.Insert(MoveTemp(Normalized), 0);
	if (Facts.Num() > MaxPerceivedFactsPerNPC)
	{
		Facts.SetNum(MaxPerceivedFactsPerNPC);
	}
	return true;
}

TArray<FEGA_PerceivedWorldFact> UEGA_MemorySubsystem::GetPerceivedWorldFacts(
	FName ObserverNPCId,
	FName OptionalSubjectFilter,
	int32 MaxCount) const
{
	TArray<FEGA_PerceivedWorldFact> Out;
	if (ObserverNPCId.IsNone() || MaxCount <= 0) return Out;

	const TArray<FEGA_PerceivedWorldFact>* Facts = PerceivedFactsByNPC.Find(ObserverNPCId);
	if (!Facts || Facts->IsEmpty()) return Out;

	for (const FEGA_PerceivedWorldFact& Fact : *Facts)
	{
		if (!OptionalSubjectFilter.IsNone() && Fact.SubjectId != OptionalSubjectFilter) continue;
		Out.Add(Fact);
		if (Out.Num() >= MaxCount) break;
	}
	Out.Sort([](const FEGA_PerceivedWorldFact& A, const FEGA_PerceivedWorldFact& B)
	{
		if (!FMath::IsNearlyEqual(A.ObservedSimHours, B.ObservedSimHours, 0.0001))
		{
			return A.ObservedSimHours > B.ObservedSimHours;
		}
		return A.Confidence01 > B.Confidence01;
	});
	return Out;
}

bool UEGA_MemorySubsystem::FindPerceivedWorldFact(
	FName ObserverNPCId,
	FName SubjectId,
	FName FactKey,
	FEGA_PerceivedWorldFact& OutFact) const
{
	OutFact = FEGA_PerceivedWorldFact();
	if (ObserverNPCId.IsNone() || SubjectId.IsNone() || FactKey.IsNone()) return false;

	const TArray<FEGA_PerceivedWorldFact>* Facts = PerceivedFactsByNPC.Find(ObserverNPCId);
	if (!Facts) return false;

	for (const FEGA_PerceivedWorldFact& Fact : *Facts)
	{
		if (Fact.SubjectId == SubjectId && Fact.FactKey == FactKey)
		{
			OutFact = Fact;
			return true;
		}
	}
	return false;
}

bool UEGA_MemorySubsystem::IngestDialogueRumorFact(
	FName ListenerNPCId,
	FName SpeakerEntityId,
	FName SubjectId,
	FName FactKey,
	const FString& ClaimedValue,
	double CurrentSimHours,
	float SpeakerTrust01)
{
	if (ListenerNPCId.IsNone() || SubjectId.IsNone() || FactKey.IsNone() || ClaimedValue.IsEmpty()) return false;
	if (SpeakerEntityId == ListenerNPCId) return false;

	FEGA_PerceivedWorldFact Existing;
	if (FindPerceivedWorldFact(ListenerNPCId, SubjectId, FactKey, Existing))
	{
		if (Existing.Confidence01 >= 0.99f && Existing.ObservedSimHours >= CurrentSimHours - 0.001)
		{
			return false;
		}
	}

	FEGA_PerceivedWorldFact Rumor;
	Rumor.ObserverNPCId = ListenerNPCId;
	Rumor.SubjectId = SubjectId;
	Rumor.FactKey = FactKey;
	Rumor.SourceEntityId = !SpeakerEntityId.IsNone() ? SpeakerEntityId : FName(TEXT("UnknownSpeaker"));
	Rumor.ObservedValue = ClaimedValue;
	Rumor.ObservedSimHours = CurrentSimHours;
	Rumor.Confidence01 = FMath::Clamp(0.15f + FMath::Clamp(SpeakerTrust01, 0.0f, 1.0f) * 0.75f, 0.15f, 0.90f);
	Rumor.bHasLastKnownLocation = false;
	return RecordPerceivedWorldFact(ListenerNPCId, Rumor);
}

void UEGA_MemorySubsystem::ExportAllPerceivedFactsForSaveGame(TArray<FEGA_SavedPerceivedFactsRecord>& OutRecords) const
{
	OutRecords.Reset();
	for (const TPair<FName, TArray<FEGA_PerceivedWorldFact>>& Pair : PerceivedFactsByNPC)
	{
		if (Pair.Key.IsNone() || Pair.Value.IsEmpty()) continue;
		FEGA_SavedPerceivedFactsRecord Rec;
		Rec.NPCId = Pair.Key;
		Rec.Facts = Pair.Value;
		if (Rec.Facts.Num() > MaxPerceivedFactsPerNPC) Rec.Facts.SetNum(MaxPerceivedFactsPerNPC);
		OutRecords.Add(MoveTemp(Rec));
	}
}

void UEGA_MemorySubsystem::RestoreAllPerceivedFactsFromSaveGame(const TArray<FEGA_SavedPerceivedFactsRecord>& InRecords)
{
	PerceivedFactsByNPC.Reset();
	for (const FEGA_SavedPerceivedFactsRecord& Rec : InRecords)
	{
		if (Rec.NPCId.IsNone() || Rec.Facts.IsEmpty()) continue;
		TArray<FEGA_PerceivedWorldFact> Restored = Rec.Facts;
		if (Restored.Num() > MaxPerceivedFactsPerNPC) Restored.SetNum(MaxPerceivedFactsPerNPC);
		PerceivedFactsByNPC.Add(Rec.NPCId, MoveTemp(Restored));
	}
}

void UEGA_MemorySubsystem::ClearAllPerceivedWorldFacts()
{
	PerceivedFactsByNPC.Reset();
}

bool UEGA_MemorySubsystem::CheckMutationAuthority(const TCHAR* OperationName, const UObject* WorldContextObject) const
{
	if (HasMemoryAuthority(WorldContextObject)) return true;
	UE_LOG(LogEGA, Warning, TEXT("[EGA_MemorySubsystem] Rejected client-side mutation '%s' (NM_Client has no authority)."), OperationName);
	return false;
}

bool UEGA_MemorySubsystem::EnsureSessionOpen()
{
	if (SessionStore.IsOpen()) return true;
	if (bSessionExplicitlyClosed) return false;
	return StartIsolatedSession();
}

void UEGA_MemorySubsystem::EnsureCognitiveProfileExists(FName NPCId)
{
	if (NPCId.IsNone() || !SessionStore.IsOpen()) return;
	FEGA_NPCCognitiveProfileRow ExistingProfile;
	if (SessionStore.GetCognitiveProfile(NPCId, ExistingProfile)) return;

	ExistingProfile.NPCId = NPCId;
	SessionStore.UpsertCognitiveProfile(ExistingProfile);
}

FString UEGA_MemorySubsystem::BuildDefaultSessionDatabasePath() const
{
	const FString FileName = FString::Printf(TEXT("Session_Working_Memory_%s.db"), *SessionInstanceGuid.ToString(EGuidFormats::Digits));
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("EGA/Sessions") / FileName);
}

void UEGA_MemorySubsystem::CleanupAutoTransientFiles()
{
	if (OwnedTransientDbPath.IsEmpty()) return;

	IFileManager& FileMgr = IFileManager::Get();
	FileMgr.Delete(*OwnedTransientDbPath, false, true, true);
	FileMgr.Delete(*(OwnedTransientDbPath + TEXT("-wal")), false, true, true);
	FileMgr.Delete(*(OwnedTransientDbPath + TEXT("-shm")), false, true, true);
	FileMgr.Delete(*(OwnedTransientDbPath + TEXT("-journal")), false, true, true);
	OwnedTransientDbPath.Reset();
}
