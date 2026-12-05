// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "SaveGame/EGA_MemorySessionStore.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_MemoryTestFlags
{
	static constexpr EAutomationTestFlags Flags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	/**
	 * RAII harness instantiating a transient UGameInstance with GEngine as Outer (AGENTS.md Pitfall #1),
	 * opening an isolated per-test SQLite WAL database under Saved/EGA/Tests_<Guid>/, and purging all
	 * database/WAL/SHM files cleanly on scope exit.
	 */
	struct FEGA_ScopedMemoryTestHarness final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UEGA_MemorySubsystem* Subsystem = nullptr;
		FString TempTestDir;
		FString SessionDbPath;

		FEGA_ScopedMemoryTestHarness() = default;
		FEGA_ScopedMemoryTestHarness(const FEGA_ScopedMemoryTestHarness&) = delete;
		FEGA_ScopedMemoryTestHarness& operator=(const FEGA_ScopedMemoryTestHarness&) = delete;

		bool Initialize(bool bOpenIsolatedSession = true)
		{
			if (!GEngine) return false;

			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_") + FGuid::NewGuid().ToString()));
			IFileManager::Get().MakeDirectory(*TempTestDir, true);
			SessionDbPath = TempTestDir / TEXT("Session_Working_Memory.db");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			Subsystem = UEGA_MemorySubsystem::Get(TestGI.Get());
			if (!Subsystem) return false;
			if (!bOpenIsolatedSession) return true;

			return Subsystem->StartIsolatedSession(SessionDbPath);
		}

		~FEGA_ScopedMemoryTestHarness()
		{
			if (Subsystem)
			{
				Subsystem->CloseSession();
				Subsystem = nullptr;
			}

			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI->MarkAsGarbage();
				TestGI.Reset();
			}

			if (!TempTestDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempTestDir, false, true);
			}
		}
	};

	static FEGA_EpisodicMemorySlot MakeEpisodicCandidate(
		const FString& InEventId,
		FName InSubjectKey,
		const FString& InSummary,
		float InImportance,
		EEGA_EpistemicSourceType InSourceType,
		FGameplayTag InVerbTag,
		FGameplayTag InLocationTag,
		int32 InDay = 1)
	{
		FEGA_EpisodicMemorySlot Slot;
		Slot.EventId = InEventId;
		Slot.SubjectKey = InSubjectKey;
		Slot.SummaryText = InSummary;
		Slot.InitialImportance = InImportance;
		Slot.CurrentRetentionScore = InImportance;
		Slot.SourceType = InSourceType;
		Slot.VerbTag = InVerbTag;
		Slot.LocationTag = InLocationTag;
		Slot.CreatedDay = InDay;
		Slot.LastReinforcedDay = InDay;
		return Slot;
	}
}

// ================================================================================================
// 1. EmbodiedGameAgent.Memory.SQLiteWALAndSaveLoadRollback
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemorySQLiteWALAndSaveLoadRollbackTest,
	"EmbodiedGameAgent.Memory.SQLiteWALAndSaveLoadRollback",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemorySQLiteWALAndSaveLoadRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Transient UGameInstance + isolated SQLite WAL session initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	TestTrue(TEXT("Server/Standalone authority active in headless GI test"), MemSub->HasMemoryAuthority());
	TestTrue(TEXT("SQLite session is open"), MemSub->IsSessionOpen());
	TestTrue(TEXT("Session DB file exists on disk"), IFileManager::Get().FileExists(*Harness.SessionDbPath));

	const FName BartenderId(TEXT("NPC_Bartender"));
	const FName GuardId(TEXT("NPC_GuardCaptain"));
	const FName PlayerA(TEXT("Subject_PlayerA"));
	const FName GhostPlayerT2(TEXT("Subject_GhostTimeline2"));

	// --- Timeline T1 (Day 1): Record witness murder memory + unlocked gift memory + profile + impression + region epithet ---
	FEGA_EpisodicMemorySlot T1MurderSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Murder_Alley_Day1_VictimA"),
		PlayerA,
		TEXT("亲眼目睹红斗篷刀疤客在后巷刺杀受害者A"),
		95.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_LethalAttack,
		EGA_Tags::Location_AlleyBack,
		1);
	T1MurderSlot.SubjectAppearanceTags.AddTag(EGA_Tags::Appearance_ScarLeftFace);
	T1MurderSlot.SubjectAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);

	EEGA_EpistemicVerdict T1MurderVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	TestTrue(TEXT("T1 murder witness memory recorded"), MemSub->RecordEpisodicMemory(BartenderId, T1MurderSlot, &T1MurderVerdict));
	TestEqual(TEXT("T1 murder verdict == AcceptInsertOrUpdate"), T1MurderVerdict, EEGA_EpistemicVerdict::AcceptInsertOrUpdate);

	const FEGA_EpisodicMemorySlot T1GiftSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Gift_Tavern_Day1_Ale"),
		PlayerA,
		TEXT("旅人请全场酒客喝了一轮麦酒"),
		45.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_Gift,
		EGA_Tags::Location_Tavern,
		1);
	TestTrue(TEXT("T1 unlocked gift memory recorded"), MemSub->RecordEpisodicMemory(BartenderId, T1GiftSlot));

	FEGA_NPCCognitiveProfileRow T1Profile;
	T1Profile.NPCId = BartenderId;
	T1Profile.TomorrowAutonomousGoalTag = EGA_Tags::Goal_ReportCrime;
	T1Profile.bNeedsConsolidation = false;
	T1Profile.LastConsolidatedDay = 1;
	TestTrue(TEXT("T1 cognitive profile upserted"), MemSub->UpsertCognitiveProfile(T1Profile));

	FEGA_NPCSubjectRelationRow T1Relation;
	T1Relation.NPCId = BartenderId;
	T1Relation.SubjectKey = PlayerA;
	T1Relation.ImpressionSummary80 = TEXT("出手阔绰但身带血腥气的危险红衣旅人");
	T1Relation.FearScore = 68.0f;
	T1Relation.RespectScore = 42.0f;
	T1Relation.DisgustScore = 15.0f;
	TestTrue(TEXT("T1 player impression upserted"), MemSub->UpsertSubjectRelation(T1Relation));

	FEGA_RegionEpithetRow T1Epithet;
	T1Epithet.RegionTag = EGA_Tags::Location_Tavern;
	T1Epithet.SubjectKey = PlayerA;
	T1Epithet.EpithetTitle = TEXT("红衣暗巷客");
	T1Epithet.ReputationScore = -55.0f;
	T1Epithet.AssociatedAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);
	T1Epithet.AssociatedAppearanceTags.AddTag(EGA_Tags::Appearance_ScarLeftFace);
	T1Epithet.UpdatedDay = 1;
	TestTrue(TEXT("T1 regional epithet upserted"), MemSub->UpsertRegionEpithet(T1Epithet));

	// --- Capture T1 Snapshot into UEGA_MemorySaveGame (PRAGMA wal_checkpoint(TRUNCATE) + CRC32 seal) ---
	UEGA_MemorySaveGame* SaveGameT1 = nullptr;
	TestTrue(TEXT("CaptureToSaveGame succeeds"), MemSub->CaptureToSaveGame(SaveGameT1));
	TestNotNull(TEXT("UEGA_MemorySaveGame allocated"), SaveGameT1);
	if (!SaveGameT1) return false;

	TestTrue(TEXT("SaveGameT1 holds valid CRC32-sealed SQLite image"), SaveGameT1->HasValidMemorySnapshot());
	TestTrue(TEXT("Snapshot byte size > SQLite header minimum"), SaveGameT1->GetSnapshotByteSize() > 100);
	TestEqual(TEXT("SavedDayIndex == 1"), SaveGameT1->SavedDayIndex, 1);
	TestTrue(TEXT("Live SQLite session remains seamlessly open after capture"), MemSub->IsSessionOpen());

	// Verify CRC32 tamper detection rejects corrupted snapshot blobs without breaking live DB
	FEGA_SaveGameMemoryBlob CorruptedBlob = SaveGameT1->SessionMemoryBlob;
	CorruptedBlob.DatabaseBytes[CorruptedBlob.DatabaseBytes.Num() - 1] ^= 0x5A;
	TestFalse(TEXT("Tampered blob fails IsValidSnapshot() CRC32 check"), CorruptedBlob.IsValidSnapshot());
	TestFalse(TEXT("RestoreSnapshotBlob rejects corrupted CRC32 blob"), MemSub->RestoreSnapshotBlob(CorruptedBlob));

	// --- Mutate Timeline T2 Heavily (Save-Scum Rampage Simulation) ---
	const FEGA_EpisodicMemorySlot T2BrawlSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("T2_TavernMassacre_Day2"),
		PlayerA,
		TEXT("T2时间线：砸毁整座酒馆柜台"),
		88.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_NonLethalAttack,
		EGA_Tags::Location_Tavern,
		2);
	TestTrue(TEXT("T2 bartender memory added"), MemSub->RecordEpisodicMemory(BartenderId, T2BrawlSlot));

	const FEGA_EpisodicMemorySlot T2GuardSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("T2_GuardPostRaid_Day3"),
		PlayerA,
		TEXT("T2时间线：冲击卫兵哨所"),
		92.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_DrawWeapon,
		EGA_Tags::Location_GuardPost,
		3);
	TestTrue(TEXT("T2 new NPC guard memory added"), MemSub->RecordEpisodicMemory(GuardId, T2GuardSlot));

	FEGA_PendingInboxEntry T2Rumor;
	T2Rumor.ReceiverNPCId = BartenderId;
	T2Rumor.SenderNPCId = GuardId;
	T2Rumor.EventId = TEXT("T2_FakeRumor_Day4");
	T2Rumor.SubjectKey = PlayerA;
	T2Rumor.RumorSummary = TEXT("T2时间线冲突传闻");
	T2Rumor.PerceivedImportance = 70.0f;
	T2Rumor.bConflictsWithExistingMemory = true;
	T2Rumor.ReceivedDay = 4;
	TestTrue(TEXT("T2 pending inbox rumor inserted"), MemSub->GetSessionStore().InsertPendingInboxEntry(T2Rumor));
	TestTrue(TEXT("T2 dirty consolidation flag set"), MemSub->GetSessionStore().SetNeedsConsolidation(BartenderId, true));

	FEGA_NPCSubjectRelationRow T2MutatedRelation = T1Relation;
	T2MutatedRelation.ImpressionSummary80 = TEXT("T2时间线十恶不赦的酒馆毁灭者");
	T2MutatedRelation.FearScore = 100.0f;
	T2MutatedRelation.RespectScore = 0.0f;
	T2MutatedRelation.DisgustScore = 99.0f;
	TestTrue(TEXT("T2 overwrote PlayerA relation"), MemSub->UpsertSubjectRelation(T2MutatedRelation));

	FEGA_NPCSubjectRelationRow T2GhostRelation;
	T2GhostRelation.NPCId = BartenderId;
	T2GhostRelation.SubjectKey = GhostPlayerT2;
	T2GhostRelation.ImpressionSummary80 = TEXT("T2时间线独有路人");
	T2GhostRelation.RespectScore = 50.0f;
	TestTrue(TEXT("T2 inserted extra subject relation"), MemSub->UpsertSubjectRelation(T2GhostRelation));

	FEGA_RegionEpithetRow T2Epithet = T1Epithet;
	T2Epithet.EpithetTitle = TEXT("T2酒馆屠夫");
	T2Epithet.ReputationScore = -100.0f;
	T2Epithet.UpdatedDay = 6;
	TestTrue(TEXT("T2 overwrote region epithet"), MemSub->UpsertRegionEpithet(T2Epithet));

	int32 T2Purged = 0;
	TestTrue(TEXT("T2 advanced 5 days of decay"), MemSub->AdvanceDayAndDecayMemories(5, 6, &T2Purged));
	TestEqual(TEXT("T2 day index advanced to 6"), MemSub->GetCurrentDayIndex(), 6);

	// Confirm T2 mutations are genuinely live in SQLite before rollback
	TArray<FEGA_EpisodicMemorySlot> PreRollbackBartenderSlots;
	TestTrue(TEXT("Read T2 bartender slots"), MemSub->GetEpisodicMemories(BartenderId, PreRollbackBartenderSlots));
	TestEqual(TEXT("T2 bartender holds 3 episodic slots before rollback"), PreRollbackBartenderSlots.Num(), 3);

	// --- Restore T1 Snapshot -> Verify 100% of T2 timeline bleed is purged! ---
	TestTrue(TEXT("RestoreFromSaveGame rolls back SQLite DB & purges WAL/SHM sidecars"), MemSub->RestoreFromSaveGame(SaveGameT1));
	TestEqual(TEXT("Day index rolled back to 1"), MemSub->GetCurrentDayIndex(), 1);

	TArray<FEGA_EpisodicMemorySlot> RestoredGuardSlots;
	TestTrue(TEXT("Query restored Guard slots succeeds"), MemSub->GetEpisodicMemories(GuardId, RestoredGuardSlots));
	TestEqual(TEXT("T2 NPC_GuardCaptain memories 100% erased"), RestoredGuardSlots.Num(), 0);

	TArray<FEGA_EpisodicMemorySlot> RestoredBartenderSlots;
	TestTrue(TEXT("Query restored Bartender slots succeeds"), MemSub->GetEpisodicMemories(BartenderId, RestoredBartenderSlots));
	TestEqual(TEXT("Bartender restored to exact 2 T1 slots"), RestoredBartenderSlots.Num(), 2);
	if (RestoredBartenderSlots.Num() != 2) return false;

	TestEqual(TEXT("Slot 0 EventId matches T1 murder"), RestoredBartenderSlots[0].EventId, FString(TEXT("Murder_Alley_Day1_VictimA")));
	TestEqual(TEXT("Slot 0 retention == 95.0f"), RestoredBartenderSlots[0].CurrentRetentionScore, 95.0f);
	TestTrue(TEXT("Slot 0 permanent lock preserved"), RestoredBartenderSlots[0].bPermanentLocked);
	TestEqual(TEXT("Slot 0 VerbTag preserved"), RestoredBartenderSlots[0].VerbTag, EGA_Tags::Verb_LethalAttack.GetTag());
	TestEqual(TEXT("Slot 0 LocationTag preserved"), RestoredBartenderSlots[0].LocationTag, EGA_Tags::Location_AlleyBack.GetTag());
	TestTrue(TEXT("Slot 0 Appearance_ScarLeftFace preserved"),
		RestoredBartenderSlots[0].SubjectAppearanceTags.HasTagExact(EGA_Tags::Appearance_ScarLeftFace));
	TestTrue(TEXT("Slot 0 Appearance_RedCloak preserved"),
		RestoredBartenderSlots[0].SubjectAppearanceTags.HasTagExact(EGA_Tags::Appearance_RedCloak));

	TestEqual(TEXT("Slot 1 EventId matches T1 gift"), RestoredBartenderSlots[1].EventId, FString(TEXT("Gift_Tavern_Day1_Ale")));
	TestEqual(TEXT("Slot 1 pre-decay retention restored to exact 45.0f (T2 5-day decay undone)"),
		RestoredBartenderSlots[1].CurrentRetentionScore, 45.0f);

	TArray<FEGA_PendingInboxEntry> RestoredInbox;
	TestTrue(TEXT("Query restored inbox succeeds"), MemSub->GetPendingInbox(BartenderId, RestoredInbox));
	TestEqual(TEXT("T2 pending inbox rumors 100% erased"), RestoredInbox.Num(), 0);

	FEGA_NPCCognitiveProfileRow RestoredProfile;
	TestTrue(TEXT("Restored cognitive profile found"), MemSub->GetCognitiveProfile(BartenderId, RestoredProfile));
	TestFalse(TEXT("Restored bNeedsConsolidation == false"), RestoredProfile.bNeedsConsolidation);
	TestEqual(TEXT("Restored TomorrowAutonomousGoalTag == Goal_ReportCrime"),
		RestoredProfile.TomorrowAutonomousGoalTag, EGA_Tags::Goal_ReportCrime.GetTag());

	FEGA_NPCSubjectRelationRow GhostLookup;
	TestFalse(TEXT("T2 ghost subject relation completely absent after rollback"),
		MemSub->GetSubjectRelation(BartenderId, GhostPlayerT2, GhostLookup));

	FEGA_NPCSubjectRelationRow RestoredRelation;
	TestTrue(TEXT("Restored PlayerA relation found"), MemSub->GetSubjectRelation(BartenderId, PlayerA, RestoredRelation));
	TestEqual(TEXT("Restored ImpressionSummary80 matches T1"), RestoredRelation.ImpressionSummary80, T1Relation.ImpressionSummary80);
	TestEqual(TEXT("Restored FearScore == 68.0f"), RestoredRelation.FearScore, 68.0f);
	TestEqual(TEXT("Restored RespectScore == 42.0f"), RestoredRelation.RespectScore, 42.0f);
	TestEqual(TEXT("Restored DisgustScore == 15.0f"), RestoredRelation.DisgustScore, 15.0f);

	FEGA_RegionEpithetRow RestoredEpithet;
	TestTrue(TEXT("Restored Tavern epithet found"),
		MemSub->GetRegionEpithetForSubject(EGA_Tags::Location_Tavern, PlayerA, RestoredEpithet));
	TestEqual(TEXT("Restored EpithetTitle matches T1"), RestoredEpithet.EpithetTitle, FString(TEXT("红衣暗巷客")));
	TestEqual(TEXT("Restored ReputationScore == -55.0f"), RestoredEpithet.ReputationScore, -55.0f);
	TestTrue(TEXT("Restored epithet appearance tags intact"),
		RestoredEpithet.AssociatedAppearanceTags.HasTagExact(EGA_Tags::Appearance_RedCloak));

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.Memory.MultiplayerSubjectImpressionIsolation
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemoryMultiplayerSubjectImpressionIsolationTest,
	"EmbodiedGameAgent.Memory.MultiplayerSubjectImpressionIsolation",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemoryMultiplayerSubjectImpressionIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Isolated memory harness initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	const FName BartenderId(TEXT("NPC_Bartender"));
	const FName PlayerA(TEXT("Subject_PlayerA"));
	const FName PlayerB(TEXT("Subject_PlayerB"));

	// Seed Player A: respected regular patron with 0 repeated inputs
	FEGA_NPCSubjectRelationRow RelationA;
	RelationA.NPCId = BartenderId;
	RelationA.SubjectKey = PlayerA;
	RelationA.ImpressionSummary80 = TEXT("帮酒馆解围的仗义剑客，说话得体守信");
	RelationA.FearScore = 5.0f;
	RelationA.RespectScore = 88.0f;
	RelationA.DisgustScore = 0.0f;
	TestTrue(TEXT("Upsert PlayerA relation succeeds"), MemSub->UpsertSubjectRelation(RelationA));

	bool bIgnoredA = true;
	TestTrue(TEXT("Record PlayerA normal utterance succeeds"),
		MemSub->RecordSubjectDialogueAttempt(BartenderId, PlayerA, false, 100.0, bIgnoredA));
	TestFalse(TEXT("PlayerA is NOT ignored"), bIgnoredA);

	// Seed Player B on the SAME NPC_Bartender: obnoxious spammer with high disgust
	FEGA_NPCSubjectRelationRow RelationB;
	RelationB.NPCId = BartenderId;
	RelationB.SubjectKey = PlayerB;
	RelationB.ImpressionSummary80 = TEXT("满嘴胡话纠缠不休的醉汉闹事者");
	RelationB.FearScore = 0.0f;
	RelationB.RespectScore = 3.0f;
	RelationB.DisgustScore = 91.0f;
	TestTrue(TEXT("Upsert PlayerB relation succeeds"), MemSub->UpsertSubjectRelation(RelationB));

	// Player B triggers 3 consecutive repeated inputs (RepeatIgnoreCount == 3 -> 180s IgnoreUntilWorldSeconds quarantine)
	bool bIgnoredB1 = true;
	bool bIgnoredB2 = true;
	bool bIgnoredB3 = false;
	TestTrue(TEXT("PlayerB repeat #1 recorded"), MemSub->RecordSubjectDialogueAttempt(BartenderId, PlayerB, true, 100.0, bIgnoredB1));
	TestFalse(TEXT("PlayerB repeat #1 not yet quarantined"), bIgnoredB1);

	TestTrue(TEXT("PlayerB repeat #2 recorded"), MemSub->RecordSubjectDialogueAttempt(BartenderId, PlayerB, true, 102.0, bIgnoredB2));
	TestFalse(TEXT("PlayerB repeat #2 not yet quarantined"), bIgnoredB2);

	TestTrue(TEXT("PlayerB repeat #3 recorded"), MemSub->RecordSubjectDialogueAttempt(BartenderId, PlayerB, true, 105.0, bIgnoredB3));
	TestTrue(TEXT("PlayerB 3rd repeat triggers 180s quarantine"), bIgnoredB3);

	// Verify quarantine isolation at t = 200.0s (within [105.0, 285.0))
	TestTrue(TEXT("IsSubjectCurrentlyIgnored == true for Player B at t=200s"),
		MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerB, 200.0));
	TestFalse(TEXT("IsSubjectCurrentlyIgnored == false for Player A at t=200s"),
		MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerA, 200.0));

	// Verify impressions, reflex scores, and repeat counters never overwrote each other
	FEGA_NPCSubjectRelationRow LoadedA;
	FEGA_NPCSubjectRelationRow LoadedB;
	TestTrue(TEXT("Load PlayerA relation"), MemSub->GetSubjectRelation(BartenderId, PlayerA, LoadedA));
	TestTrue(TEXT("Load PlayerB relation"), MemSub->GetSubjectRelation(BartenderId, PlayerB, LoadedB));

	TestEqual(TEXT("PlayerA ImpressionSummary80 intact"), LoadedA.ImpressionSummary80, RelationA.ImpressionSummary80);
	TestEqual(TEXT("PlayerA RespectScore == 88.0f"), LoadedA.RespectScore, 88.0f);
	TestEqual(TEXT("PlayerA DisgustScore == 0.0f"), LoadedA.DisgustScore, 0.0f);
	TestEqual(TEXT("PlayerA ConsecutiveRepeatCount == 0"), LoadedA.ConsecutiveRepeatCount, 0);
	TestEqual(TEXT("PlayerA IgnoreUntilWorldSeconds == 0.0"), LoadedA.IgnoreUntilWorldSeconds, 0.0);

	TestEqual(TEXT("PlayerB ImpressionSummary80 intact"), LoadedB.ImpressionSummary80, RelationB.ImpressionSummary80);
	TestEqual(TEXT("PlayerB RespectScore == 3.0f"), LoadedB.RespectScore, 3.0f);
	TestEqual(TEXT("PlayerB DisgustScore == 91.0f"), LoadedB.DisgustScore, 91.0f);
	TestEqual(TEXT("PlayerB ConsecutiveRepeatCount == 3"), LoadedB.ConsecutiveRepeatCount, 3);
	TestEqual(TEXT("PlayerB IgnoreUntilWorldSeconds == 285.0 (105 + 180)"), LoadedB.IgnoreUntilWorldSeconds, 285.0);

	// Verify quarantine expires cleanly after 180s (t = 286.0s)
	TestFalse(TEXT("PlayerB quarantine expires after 180s cooldown (t=286s)"),
		MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerB, 286.0));

	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.Memory.EightSlotEvictionAndPermanentTraumaLock
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemoryEightSlotEvictionAndPermanentTraumaLockTest,
	"EmbodiedGameAgent.Memory.EightSlotEvictionAndPermanentTraumaLock",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemoryEightSlotEvictionAndPermanentTraumaLockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Isolated memory harness initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	const FName WitnessNPC(TEXT("NPC_AlleyWitness"));

	// 1. Populate all 8 episodic slots [0..7]: Slot 0 is a 95.0f FirstHandWitnessed murder trauma (bPermanentLocked = true)
	FEGA_EpisodicMemorySlot TraumaMurderSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Trauma_Murder_Day1"),
		TEXT("Subject_Killer"),
		TEXT("亲眼目睹暗巷致命凶杀惨案，终生难忘"),
		95.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_LethalAttack,
		EGA_Tags::Location_AlleyBack,
		1);
	TraumaMurderSlot.bPermanentLocked = true;
	TestTrue(TEXT("Slot 0 trauma murder memory recorded"), MemSub->RecordEpisodicMemory(WitnessNPC, TraumaMurderSlot));

	const float UnlockedInitialScores[7] = { 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 88.0f };
	for (int32 Idx = 0; Idx < 7; ++Idx)
	{
		const FEGA_EpisodicMemorySlot FillerSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
			FString::Printf(TEXT("Day1_Filler_%d"), Idx + 1),
			TEXT("Subject_Patron"),
			FString::Printf(TEXT("第一天日常事件_%d"), Idx + 1),
			UnlockedInitialScores[Idx],
			EEGA_EpistemicSourceType::FirstHandWitnessed,
			EGA_Tags::Verb_Gift,
			EGA_Tags::Location_Tavern,
			1);
		TestTrue(TEXT("Initial unlocked slot recorded"), MemSub->RecordEpisodicMemory(WitnessNPC, FillerSlot));
	}

	TArray<FEGA_EpisodicMemorySlot> InitialSlots;
	TestTrue(TEXT("Read initial 8 slots"), MemSub->GetEpisodicMemories(WitnessNPC, InitialSlots));
	TestEqual(TEXT("All 8 episodic slots populated"), InitialSlots.Num(), 8);

	// Verify 8-slot boundary rejects weaker incoming memory (20.0f < 30.0f lowest unlocked) when full
	const FEGA_EpisodicMemorySlot TooWeakSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Day1_TooWeak_Rejected"),
		TEXT("Subject_Patron"),
		TEXT("无关紧要的寒暄"),
		20.0f,
		EEGA_EpistemicSourceType::SecondHandGossip,
		EGA_Tags::Verb_Gift,
		EGA_Tags::Location_Tavern,
		1);
	EEGA_EpistemicVerdict WeakVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	TestFalse(TEXT("9th weaker memory rejected when 8 slots occupied"),
		MemSub->RecordEpisodicMemory(WitnessNPC, TooWeakSlot, &WeakVerdict));
	TestEqual(TEXT("Rejected weak memory verdict == RejectLowerCredibility"), WeakVerdict, EEGA_EpistemicVerdict::RejectLowerCredibility);

	// 2. Advance 15 days of Ebbinghaus decay (15 * 5.0 = 75.0 decay -> all 7 unlocked Day-1 slots drop < 15.0 and purge!)
	int32 PurgedCount = 0;
	TestTrue(TEXT("Advance 15 days of Ebbinghaus decay"), MemSub->AdvanceDayAndDecayMemories(15, 16, &PurgedCount));
	TestEqual(TEXT("All 7 unlocked Day-1 memories decayed < 15.0 and purged"), PurgedCount, 7);

	TArray<FEGA_EpisodicMemorySlot> PostDecaySlots;
	TestTrue(TEXT("Read post-decay slots"), MemSub->GetEpisodicMemories(WitnessNPC, PostDecaySlots));
	TestEqual(TEXT("Only locked trauma memory survives 15-day decay"), PostDecaySlots.Num(), 1);
	if (PostDecaySlots.Num() != 1) return false;

	TestEqual(TEXT("Surviving slot is Trauma_Murder_Day1"), PostDecaySlots[0].EventId, FString(TEXT("Trauma_Murder_Day1")));
	TestEqual(TEXT("Locked trauma memory suffered 0.0f decay (retains 95.0f)"), PostDecaySlots[0].CurrentRetentionScore, 95.0f);
	TestTrue(TEXT("bPermanentLocked remains true"), PostDecaySlots[0].bPermanentLocked);

	// 3. Seed 2 low-retention unlocked memories (25.0f, 35.0f) and then insert 6 fresh 50.0f memories to exercise eviction under trauma lock!
	for (int32 LowIdx = 0; LowIdx < 2; ++LowIdx)
	{
		const FEGA_EpisodicMemorySlot LowSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
			FString::Printf(TEXT("Day16_LowUnlocked_%d"), LowIdx),
			TEXT("Subject_Passerby"),
			TEXT("短暂路人闲聊"),
			25.0f + static_cast<float>(LowIdx) * 10.0f,
			EEGA_EpistemicSourceType::SecondHandGossip,
			EGA_Tags::Verb_Sneak,
			EGA_Tags::Location_TownSquare,
			16);
		TestTrue(TEXT("Day16 low-retention unlocked slot recorded"), MemSub->RecordEpisodicMemory(WitnessNPC, LowSlot));
	}

	for (int32 FreshIdx = 0; FreshIdx < 6; ++FreshIdx)
	{
		const FEGA_EpisodicMemorySlot FreshSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
			FString::Printf(TEXT("Day16_Fresh50_%d"), FreshIdx),
			TEXT("Subject_Merchant"),
			FString::Printf(TEXT("第16天重要市集见闻_%d"), FreshIdx),
			50.0f,
			EEGA_EpistemicSourceType::FirstHandWitnessed,
			EGA_Tags::Verb_Gift,
			EGA_Tags::Location_TownSquare,
			16);
		TestTrue(TEXT("Fresh 50.0f memory inserted/evicted cleanly"), MemSub->RecordEpisodicMemory(WitnessNPC, FreshSlot));
	}

	TArray<FEGA_EpisodicMemorySlot> FinalSlots;
	TestTrue(TEXT("Read final 8 slots"), MemSub->GetEpisodicMemories(WitnessNPC, FinalSlots));
	TestEqual(TEXT("Bounded strictly at 8 episodic slots"), FinalSlots.Num(), 8);

	const int32 TraumaIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(FinalSlots, TEXT("Trauma_Murder_Day1"));
	TestTrue(TEXT("95.0f trauma murder memory NEVER evicted"), TraumaIdx != INDEX_NONE);
	if (TraumaIdx != INDEX_NONE)
	{
		TestEqual(TEXT("Trauma slot retains exact 95.0f score"), FinalSlots[TraumaIdx].CurrentRetentionScore, 95.0f);
		TestTrue(TEXT("Trauma slot remains permanently locked"), FinalSlots[TraumaIdx].bPermanentLocked);
	}

	TestEqual(TEXT("Lowest 25.0f unlocked slot was evicted by 6th fresh 50.0f memory"),
		FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(FinalSlots, TEXT("Day16_LowUnlocked_0")),
		INDEX_NONE);

	for (int32 FreshIdx = 0; FreshIdx < 6; ++FreshIdx)
	{
		const FString ExpectedId = FString::Printf(TEXT("Day16_Fresh50_%d"), FreshIdx);
		TestTrue(TEXT("All 6 fresh 50.0f memories retained"),
			FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(FinalSlots, ExpectedId) != INDEX_NONE);
	}

	// Verify solver hard-blocks eviction if all 8 slots are permanently locked trauma memories
	TArray<FEGA_EpisodicMemorySlot> AllLockedSlots;
	for (int32 LockIdx = 0; LockIdx < 8; ++LockIdx)
	{
		FEGA_EpisodicMemorySlot LockedSlot = TraumaMurderSlot;
		LockedSlot.SlotIndex = LockIdx;
		LockedSlot.EventId = FString::Printf(TEXT("Locked_%d"), LockIdx);
		AllLockedSlots.Add(LockedSlot);
	}
	TestEqual(TEXT("SelectSlotForEpisodicInsert returns INDEX_NONE when all 8 slots are locked"),
		FEGA_MemoryRetentionSolver::SelectSlotForEpisodicInsert(AllLockedSlots, 100.0f),
		INDEX_NONE);

	return true;
}

// ================================================================================================
// 4. EmbodiedGameAgent.Memory.EpistemicAntiGaslightingAndCorpseVsWitness
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemoryEpistemicAntiGaslightingAndCorpseVsWitnessTest,
	"EmbodiedGameAgent.Memory.EpistemicAntiGaslightingAndCorpseVsWitness",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemoryEpistemicAntiGaslightingAndCorpseVsWitnessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Isolated memory harness initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	const FName GuardNPC(TEXT("NPC_PatrolGuard"));
	const FName WitnessNPC(TEXT("NPC_EyewitnessTom"));
	const FName KillerPlayer(TEXT("Subject_KillerPlayer"));
	const FName FramedInnocent(TEXT("NPC_InnocentBeggar"));
	const FString SharedMurderEventId(TEXT("Murder_BackAlley_Midnight"));

	// --- Part A: CorpseOrSceneDiscovered (0.85f) enforces empty culprit SubjectKey until corroborated ---
	FEGA_PhysicalEventAtom CorpseAtom;
	CorpseAtom.InstigatorId = KillerPlayer; // Even if passed accidentally, corpse discovery MUST strip unseen perpetrator!
	CorpseAtom.InstigatorAppearanceTags.AddTag(EGA_Tags::Appearance_BloodyArmor);
	CorpseAtom.VerbTag = EGA_Tags::Verb_LethalAttack;
	CorpseAtom.TargetId = TEXT("NPC_MerchantVictim");
	CorpseAtom.TargetStateTag = EGA_Tags::State_CorpseViolent;
	CorpseAtom.LocationTag = EGA_Tags::Location_AlleyBack;
	CorpseAtom.SourceType = EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
	CorpseAtom.WorldDayIndex = 1;

	const FEGA_EpisodicMemorySlot CorpseSlot = FEGA_EpisodicMemorySlot::MakeFromPhysicalAtom(
		GuardNPC,
		SharedMurderEventId,
		CorpseAtom,
		85.0f,
		TEXT("巡逻发现后巷商人遇害尸体，凶手未见踪影"));
	TestTrue(TEXT("Guard records CorpseOrSceneDiscovered (0.85f) slot"), MemSub->RecordEpisodicMemory(GuardNPC, CorpseSlot));

	TArray<FEGA_EpisodicMemorySlot> GuardSlots;
	TestTrue(TEXT("Read Guard episodic slots"), MemSub->GetEpisodicMemories(GuardNPC, GuardSlots));
	TestEqual(TEXT("Guard holds 1 corpse discovery slot"), GuardSlots.Num(), 1);
	if (GuardSlots.Num() != 1) return false;

	TestEqual(TEXT("Corpse discovery SourceCredibilityWeight == 0.85f"), GuardSlots[0].SourceCredibilityWeight, 0.85f);
	TestTrue(TEXT("Corpse discovery enforces SubjectKey == NAME_None (no omniscient culprit cheat)"), GuardSlots[0].SubjectKey.IsNone());
	TestTrue(TEXT("Corpse discovery strips unseen perpetrator appearance tags"), GuardSlots[0].SubjectAppearanceTags.IsEmpty());

	// Player's unverified 0.2f claim trying to pin the corpse on an innocent beggar is rejected (0.2 < 0.85)
	const FEGA_EpisodicMemorySlot PlayerBlameOnCorpse = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		SharedMurderEventId,
		FramedInnocent,
		TEXT("我听说是个乞丐干的！"),
		70.0f,
		EEGA_EpistemicSourceType::UnverifiedPlayerClaim,
		EGA_Tags::Verb_LethalAttack,
		EGA_Tags::Location_AlleyBack,
		1);
	EEGA_EpistemicVerdict CorpseClaimVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	TestFalse(TEXT("UnverifiedPlayerClaim (0.2f) cannot overwrite CorpseOrSceneDiscovered (0.85f)"),
		MemSub->RecordEpisodicMemory(GuardNPC, PlayerBlameOnCorpse, &CorpseClaimVerdict));
	TestEqual(TEXT("Corpse claim verdict == RejectLowerCredibility"), CorpseClaimVerdict, EEGA_EpistemicVerdict::RejectLowerCredibility);

	// --- Part B: FirstHandWitnessed (1.0f) vs UnverifiedPlayerClaim (0.2f) -> LieDetected_RejectOverwrite ---
	FEGA_EpisodicMemorySlot EyewitnessMurderSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		SharedMurderEventId,
		KillerPlayer,
		TEXT("我亲眼看见穿染血铠甲的外乡人刺死了商人"),
		95.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_LethalAttack,
		EGA_Tags::Location_AlleyBack,
		1);
	EyewitnessMurderSlot.SubjectAppearanceTags.AddTag(EGA_Tags::Appearance_BloodyArmor);

	EEGA_EpistemicVerdict WitnessInsertVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	TestTrue(TEXT("Witness records FirstHandWitnessed (1.0f) locked murder slot"),
		MemSub->RecordEpisodicMemory(WitnessNPC, EyewitnessMurderSlot, &WitnessInsertVerdict));
	TestEqual(TEXT("Witness insert verdict == AcceptInsertOrUpdate"), WitnessInsertVerdict, EEGA_EpistemicVerdict::AcceptInsertOrUpdate);

	// Killer player attempts verbal gaslighting (0.2f contradicting 1.0f witnessed culprit)
	const FEGA_EpisodicMemorySlot GaslightAttempt = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		SharedMurderEventId,
		FramedInnocent,
		TEXT("胡说！人明明是街角乞丐杀的，我根本没去过后巷！"),
		90.0f,
		EEGA_EpistemicSourceType::UnverifiedPlayerClaim,
		EGA_Tags::Verb_LethalAttack,
		EGA_Tags::Location_AlleyBack,
		1);
	EEGA_EpistemicVerdict GaslightVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	TestFalse(TEXT("Player gaslighting claim rejected by epistemic gate"),
		MemSub->RecordEpisodicMemory(WitnessNPC, GaslightAttempt, &GaslightVerdict));
	TestEqual(TEXT("Contradicting 0.2f claim against 1.0f witness returns LieDetected_RejectOverwrite"),
		GaslightVerdict,
		EEGA_EpistemicVerdict::LieDetected_RejectOverwrite);

	// --- Part C: Hallucinated FEGA_MemoryConsolidationOutput (Overwrite) blocked by C++ Engine Sovereignty ---
	FEGA_MemoryConsolidationOutput HallucinatedOverwrite;
	HallucinatedOverwrite.Operation = EEGA_MemoryOperation::Overwrite;
	HallucinatedOverwrite.TargetSlotIndex = 0;
	HallucinatedOverwrite.RewrittenImpression80 = TEXT("是我老眼昏花看错了，他其实是个无辜的大善人");
	HallucinatedOverwrite.FearScore = 0.0f;
	HallucinatedOverwrite.RespectScore = 99.0f;
	HallucinatedOverwrite.DisgustScore = 0.0f;

	FEGA_ConsolidationApplyResult SovereigntyReport;
	const bool bConsolidationAllowed = MemSub->ApplyLazyConsolidation(
		WitnessNPC,
		KillerPlayer,
		HallucinatedOverwrite,
		1,
		&SovereigntyReport);
	TestFalse(TEXT("ApplyLazyConsolidation rejects hallucinated Overwrite on locked 1.0f witness slot"), bConsolidationAllowed);
	TestTrue(TEXT("bSovereigntyBlockedOverwrite == true"), SovereigntyReport.bSovereigntyBlockedOverwrite);
	TestFalse(TEXT("bSlotsModified == false"), SovereigntyReport.bSlotsModified);
	TestEqual(TEXT("Sovereignty block verdict == LieDetected_RejectOverwrite"),
		SovereigntyReport.SlotVerdict,
		EEGA_EpistemicVerdict::LieDetected_RejectOverwrite);

	// Verify SQLite eyewitness memory remained 100% untampered after both gaslighting & hallucinated consolidation
	TArray<FEGA_EpisodicMemorySlot> WitnessSlotsAfter;
	TestTrue(TEXT("Read Witness slots after attacks"), MemSub->GetEpisodicMemories(WitnessNPC, WitnessSlotsAfter));
	TestEqual(TEXT("Witness still holds 1 slot"), WitnessSlotsAfter.Num(), 1);
	if (WitnessSlotsAfter.Num() != 1) return false;

	TestEqual(TEXT("Witness culprit SubjectKey still KillerPlayer"), WitnessSlotsAfter[0].SubjectKey, KillerPlayer);
	TestEqual(TEXT("Witness SourceCredibilityWeight still 1.0f"), WitnessSlotsAfter[0].SourceCredibilityWeight, 1.0f);
	TestEqual(TEXT("Witness retention still 95.0f"), WitnessSlotsAfter[0].CurrentRetentionScore, 95.0f);
	TestTrue(TEXT("Witness slot still permanently locked"), WitnessSlotsAfter[0].bPermanentLocked);
	TestTrue(TEXT("Original eyewitness summary preserved"), WitnessSlotsAfter[0].SummaryText.Contains(TEXT("亲眼看见")));

	return true;
}

// ================================================================================================
// 5. EmbodiedGameAgent.Memory.ZeroComputeGossipAndConflictInbox
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemoryZeroComputeGossipAndConflictInboxTest,
	"EmbodiedGameAgent.Memory.ZeroComputeGossipAndConflictInbox",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemoryZeroComputeGossipAndConflictInboxTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Isolated memory harness initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	UEGA_StubLLMBackendObject* StubLLM = NewObject<UEGA_StubLLMBackendObject>(GetTransientPackage());

	const FName WitnessA(TEXT("NPC_WitnessA"));
	const FName TownsfolkB(TEXT("NPC_TownsfolkB"));
	const FName RumorC(TEXT("NPC_RumorC"));
	const FString SharedHeistEventId(TEXT("Heist_Blacksmith_Sword_Day1"));

	// Seed NPC_WitnessA with one >=60 importance theft memory (80.0f) and one <60 trivial memory (35.0f)
	FEGA_EpisodicMemorySlot HighImportanceTheft = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		SharedHeistEventId,
		TEXT("Suspect_ScarRogue"),
		TEXT("左脸刀疤盗贼潜入铁匠铺偷走了精钢长剑"),
		80.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_Steal,
		EGA_Tags::Location_Blacksmith,
		1);
	HighImportanceTheft.SubjectAppearanceTags.AddTag(EGA_Tags::Appearance_ScarLeftFace);
	TestTrue(TEXT("Seed WitnessA >=60 theft memory"), MemSub->RecordEpisodicMemory(WitnessA, HighImportanceTheft));

	const FEGA_EpisodicMemorySlot TrivialMemory = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Trivial_MorningSoup_Day1"),
		NAME_None,
		TEXT("今早麦粥稍微有点咸"),
		35.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_Gift,
		EGA_Tags::Location_Tavern,
		1);
	TestTrue(TEXT("Seed WitnessA <60 trivial memory"), MemSub->RecordEpisodicMemory(WitnessA, TrivialMemory));

	// Step 1: NPC_WitnessA meets NPC_TownsfolkB -> transfers >=60 memory as SecondHandGossip (0.5f) with attenuated importance
	int32 TransferredAB = 0;
	int32 ConflictsAB = 0;
	TestTrue(TEXT("PropagateEncounterGossip A -> B succeeds"),
		MemSub->PropagateEncounterGossip(WitnessA, TownsfolkB, 1, &TransferredAB, &ConflictsAB));
	TestEqual(TEXT("Exactly 1 (>=60) memory transferred A -> B"), TransferredAB, 1);
	TestEqual(TEXT("0 conflicts on clean receiver B"), ConflictsAB, 0);

	TArray<FEGA_EpisodicMemorySlot> SlotsB;
	TestTrue(TEXT("Read TownsfolkB episodic slots"), MemSub->GetEpisodicMemories(TownsfolkB, SlotsB));
	TestEqual(TEXT("TownsfolkB holds 1 gossip slot (<60 trivial skipped)"), SlotsB.Num(), 1);
	if (SlotsB.Num() != 1) return false;

	TestEqual(TEXT("Transferred EventId matches"), SlotsB[0].EventId, SharedHeistEventId);
	TestEqual(TEXT("Downgraded to SecondHandGossip"), SlotsB[0].SourceType, EEGA_EpistemicSourceType::SecondHandGossip);
	TestEqual(TEXT("SourceCredibilityWeight == 0.5f"), SlotsB[0].SourceCredibilityWeight, 0.5f);
	TestEqual(TEXT("SourceNPCId records WitnessA"), SlotsB[0].SourceNPCId, WitnessA);
	TestEqual(TEXT("Attenuated importance == 64.0f (80.0f * 0.8f)"), SlotsB[0].InitialImportance, 64.0f);
	TestTrue(TEXT("Attenuated importance strictly < sender's 80.0f"), SlotsB[0].CurrentRetentionScore < 80.0f);
	TestFalse(TEXT("Gossip copy is never permanently locked"), SlotsB[0].bPermanentLocked);
	TestTrue(TEXT("Appearance signature tag transferred intact"),
		SlotsB[0].SubjectAppearanceTags.HasTagExact(EGA_Tags::Appearance_ScarLeftFace));

	FEGA_NPCCognitiveProfileRow ProfileBAfterFirst;
	TestTrue(TEXT("Read TownsfolkB profile after A->B"), MemSub->GetCognitiveProfile(TownsfolkB, ProfileBAfterFirst));
	TestFalse(TEXT("bNeedsConsolidation remains false before conflict"), ProfileBAfterFirst.bNeedsConsolidation);

	// Step 2: NPC_RumorC holds a conflicting culprit & summary for the SAME EventId and meets NPC_TownsfolkB
	FEGA_EpisodicMemorySlot ConflictingRumorSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		SharedHeistEventId,
		TEXT("Suspect_NobleStranger"),
		TEXT("不对，明明是穿贵族华服的蒙面客偷走了精钢长剑"),
		75.0f,
		EEGA_EpistemicSourceType::SecondHandGossip,
		EGA_Tags::Verb_Steal,
		EGA_Tags::Location_Blacksmith,
		2);
	ConflictingRumorSlot.SubjectAppearanceTags.AddTag(EGA_Tags::Appearance_NobleAttire);
	TestTrue(TEXT("Seed RumorC conflicting memory"), MemSub->RecordEpisodicMemory(RumorC, ConflictingRumorSlot));

	int32 TransferredCB = 0;
	int32 ConflictsCB = 0;
	TestTrue(TEXT("PropagateEncounterGossip C -> B succeeds"),
		MemSub->PropagateEncounterGossip(RumorC, TownsfolkB, 2, &TransferredCB, &ConflictsCB));
	TestEqual(TEXT("0 direct slot overwrites on C -> B conflict"), TransferredCB, 0);
	TestEqual(TEXT("1 conflicting rumor routed to NPC_Pending_Inbox"), ConflictsCB, 1);

	// Verify TownsfolkB's episodic slot was preserved while conflict staged in Pending_Inbox + bNeedsConsolidation = true
	TArray<FEGA_EpisodicMemorySlot> SlotsBAfterConflict;
	TestTrue(TEXT("Read TownsfolkB slots after C->B"), MemSub->GetEpisodicMemories(TownsfolkB, SlotsBAfterConflict));
	TestEqual(TEXT("TownsfolkB still has 1 episodic slot"), SlotsBAfterConflict.Num(), 1);
	if (SlotsBAfterConflict.Num() == 1)
	{
		TestEqual(TEXT("Existing slot culprit Suspect_ScarRogue preserved pending consolidation"),
			SlotsBAfterConflict[0].SubjectKey,
			FName(TEXT("Suspect_ScarRogue")));
	}

	TArray<FEGA_PendingInboxEntry> InboxB;
	TestTrue(TEXT("Read TownsfolkB NPC_Pending_Inbox"), MemSub->GetPendingInbox(TownsfolkB, InboxB));
	TestEqual(TEXT("NPC_Pending_Inbox contains 1 staged conflict entry"), InboxB.Num(), 1);
	if (InboxB.Num() != 1) return false;

	TestTrue(TEXT("Auto-increment InboxRowId > 0"), InboxB[0].InboxRowId > 0);
	TestEqual(TEXT("Inbox ReceiverNPCId == TownsfolkB"), InboxB[0].ReceiverNPCId, TownsfolkB);
	TestEqual(TEXT("Inbox SenderNPCId == RumorC"), InboxB[0].SenderNPCId, RumorC);
	TestEqual(TEXT("Inbox EventId matches SharedHeistEventId"), InboxB[0].EventId, SharedHeistEventId);
	TestEqual(TEXT("Inbox conflicting SubjectKey == Suspect_NobleStranger"),
		InboxB[0].SubjectKey,
		FName(TEXT("Suspect_NobleStranger")));
	TestTrue(TEXT("Inbox bConflictsWithExistingMemory == true"), InboxB[0].bConflictsWithExistingMemory);
	TestEqual(TEXT("Inbox PerceivedImportance attenuated to 60.0f (75.0f * 0.8f)"), InboxB[0].PerceivedImportance, 60.0f);

	FEGA_NPCCognitiveProfileRow ProfileBAfterConflict;
	TestTrue(TEXT("Read TownsfolkB cognitive profile after C->B"), MemSub->GetCognitiveProfile(TownsfolkB, ProfileBAfterConflict));
	TestTrue(TEXT("bNeedsConsolidation marked true on NPC_Cognitive_Profile"), ProfileBAfterConflict.bNeedsConsolidation);
	TestEqual(TEXT("Zero LLM requests issued during background gossip encounters"), StubLLM->RecordedRequests.Num(), 0);

	return true;
}

// ================================================================================================
// 6. EmbodiedGameAgent.Memory.ZeroFakeSwitchFeatureGates
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MemoryZeroFakeSwitchFeatureGatesTest,
	"EmbodiedGameAgent.Memory.ZeroFakeSwitchFeatureGates",
	EGA_MemoryTestFlags::Flags)

bool FEGA_MemoryZeroFakeSwitchFeatureGatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard BaselineGuard(FEGA_FeatureConfig{});
	EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness Harness;
	TestTrue(TEXT("Isolated memory harness initialized"), Harness.Initialize());
	if (!Harness.Subsystem) return false;

	UEGA_MemorySubsystem* MemSub = Harness.Subsystem;
	const FName SenderId(TEXT("NPC_GateSender"));
	const FName ReceiverId(TEXT("NPC_GateReceiver"));

	const FEGA_EpisodicMemorySlot SeedSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
		TEXT("Gate_SeedEvent_Day1"),
		TEXT("Subject_PlayerA"),
		TEXT("初始开启状态下写入的高重要度事件"),
		85.0f,
		EEGA_EpistemicSourceType::FirstHandWitnessed,
		EGA_Tags::Verb_DrawWeapon,
		EGA_Tags::Location_TownSquare,
		1);
	TestTrue(TEXT("Baseline RecordEpisodicMemory succeeds"), MemSub->RecordEpisodicMemory(SenderId, SeedSlot));

	// --- Gate 1: bEnableZeroComputeGossip = false (working memory remains active, gossip short-circuits) ---
	{
		FEGA_FeatureConfig GossipOffConfig = FEGA_FeatureConfig{};
		GossipOffConfig.MemoryAndGossip.bEnableZeroComputeGossip = false;
		FEGA_ScopedSettingsOverrideGuard GossipOffGuard(GossipOffConfig);

		TestTrue(TEXT("Working memory remains enabled when only gossip is disabled"), MemSub->IsMemorySystemEnabled());
		TestFalse(TEXT("FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled() == false"),
			FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled());

		int32 TransferredCount = 99;
		int32 ConflictCount = 99;
		TestFalse(TEXT("PropagateEncounterGossip short-circuits when bEnableZeroComputeGossip == false"),
			MemSub->PropagateEncounterGossip(SenderId, ReceiverId, 1, &TransferredCount, &ConflictCount));
		TestEqual(TEXT("Short-circuited TransferredCount reset to 0"), TransferredCount, 0);
		TestEqual(TEXT("Short-circuited ConflictCount reset to 0"), ConflictCount, 0);

		TArray<FEGA_EpisodicMemorySlot> ReceiverSlots;
		TestTrue(TEXT("Query ReceiverSlots still works while SQLite memory is on"),
			MemSub->GetEpisodicMemories(ReceiverId, ReceiverSlots));
		TestEqual(TEXT("Zero gossip slots written to Receiver while gate disabled"), ReceiverSlots.Num(), 0);
	}

	// --- Gate 2: bEnableSQLiteWorkingMemory = false (all SQLite mutations/queries & new DB sessions short-circuit) ---
	{
		FEGA_FeatureConfig MemoryOffConfig = FEGA_FeatureConfig{};
		MemoryOffConfig.MemoryAndGossip.bEnableSQLiteWorkingMemory = false;
		FEGA_ScopedSettingsOverrideGuard MemoryOffGuard(MemoryOffConfig);

		TestFalse(TEXT("IsMemorySystemEnabled() == false when bEnableSQLiteWorkingMemory == false"), MemSub->IsMemorySystemEnabled());
		TestFalse(TEXT("Solver IsWorkingMemoryEnabled() == false"), FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled());
		TestFalse(TEXT("Solver IsZeroComputeGossipEnabled() == false"), FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled());
		TestFalse(TEXT("Solver IsLazyConsolidationEnabled() == false"), FEGA_MemoryRetentionSolver::IsLazyConsolidationEnabled());

		const FEGA_EpisodicMemorySlot BlockedSlot = EGA_MemoryTestFlags::MakeEpisodicCandidate(
			TEXT("Gate_BlockedEvent_WhileOff"),
			TEXT("Subject_PlayerA"),
			TEXT("关闭SQLite记忆开关期间绝不应落盘的事件"),
			90.0f,
			EEGA_EpistemicSourceType::FirstHandWitnessed,
			EGA_Tags::Verb_Lockpick,
			EGA_Tags::Location_Tavern,
			2);
		EEGA_EpistemicVerdict BlockedVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
		TestFalse(TEXT("RecordEpisodicMemory short-circuits when bEnableSQLiteWorkingMemory == false"),
			MemSub->RecordEpisodicMemory(SenderId, BlockedSlot, &BlockedVerdict));
		TestEqual(TEXT("Blocked verdict == BypassedByFeatureToggle"), BlockedVerdict, EEGA_EpistemicVerdict::BypassedByFeatureToggle);

		FEGA_NPCSubjectRelationRow BlockedRel;
		BlockedRel.NPCId = SenderId;
		BlockedRel.SubjectKey = TEXT("Subject_PlayerA");
		BlockedRel.RespectScore = 75.0f;
		TestFalse(TEXT("UpsertSubjectRelation short-circuits when disabled"), MemSub->UpsertSubjectRelation(BlockedRel));
		TestFalse(TEXT("AdvanceDayAndDecayMemories short-circuits when disabled"), MemSub->AdvanceDayAndDecayMemories(3, 4));

		TArray<FEGA_EpisodicMemorySlot> QueriedWhileOff;
		TestFalse(TEXT("GetEpisodicMemories returns false when SQLite working memory is disabled"),
			MemSub->GetEpisodicMemories(SenderId, QueriedWhileOff));

		// Verify starting a new session while disabled does NOT create a SQLite file on disk
		EGA_MemoryTestFlags::FEGA_ScopedMemoryTestHarness DisabledHarness;
		TestTrue(TEXT("DisabledHarness GI created without opening session"), DisabledHarness.Initialize(false));
		if (DisabledHarness.Subsystem)
		{
			const FString UnopenedDbPath = Harness.TempTestDir / TEXT("ShouldNeverBeCreated.db");
			TestFalse(TEXT("StartIsolatedSession short-circuits when SQLite memory disabled"),
				DisabledHarness.Subsystem->StartIsolatedSession(UnopenedDbPath));
			TestFalse(TEXT("No SQLite DB file created on disk when disabled"), IFileManager::Get().FileExists(*UnopenedDbPath));
		}
	}

	// --- Verify RAII guard restoration re-enables both working memory and zero-compute gossip cleanly ---
	TestTrue(TEXT("RAII guard restored IsMemorySystemEnabled() == true"), MemSub->IsMemorySystemEnabled());
	TestTrue(TEXT("RAII guard restored IsZeroComputeGossipEnabled() == true"),
		FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled());

	TArray<FEGA_EpisodicMemorySlot> SenderSlotsAfterRestore;
	TestTrue(TEXT("Sender slots readable after restore"), MemSub->GetEpisodicMemories(SenderId, SenderSlotsAfterRestore));
	TestEqual(TEXT("Blocked event never leaked into SQLite (still exact 1 seed slot)"), SenderSlotsAfterRestore.Num(), 1);

	int32 RestoredTransferred = 0;
	TestTrue(TEXT("PropagateEncounterGossip succeeds again after RAII restore"),
		MemSub->PropagateEncounterGossip(SenderId, ReceiverId, 2, &RestoredTransferred, nullptr));
	TestEqual(TEXT("Receiver now receives 1 transferred gossip memory"), RestoredTransferred, 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
