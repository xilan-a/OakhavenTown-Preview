// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Components/EGA_AgentComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "SQLiteDatabase.h"
#include "SaveGame/EGA_MemorySessionStore.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_PromptInspectorRecorder.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"
#include "UI/SEGA_AgyCliSettingsOverlay.h"
#include "UObject/StrongObjectPtr.h"
#include <atomic>

namespace EGA_CodeReviewTestInternal
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	struct FEGA_ScopedReviewTestWorld
	{
		FEGA_ScopedSettingsOverrideGuard SettingsGuard;
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		FString TempDir;
		bool bRegisteredWorldContext = false;

		bool Initialize(const FString& TagName)
		{
			TempDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / TEXT("Temp") / FString::Printf(TEXT("EGA_Review_%s_%s"), *TagName, *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8)));
			IFileManager::Get().MakeDirectory(*TempDir, true);

			FEGA_FeatureConfig Cfg = FEGA_FeatureConfig::MakeRealisticPreset();
			Cfg.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
			Cfg.MemoryAndGossip.bEnableLazyMemoryConsolidation = true;
			Cfg.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(Cfg);

			TestGI.Reset(NewObject<UGameInstance>(GEngine));
			if (!TestGI.IsValid()) return false;
			TestGI->Init();

			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, FName(*FString::Printf(TEXT("EGA_ReviewWorld_%s"), *TagName)));
			if (!TestWorld) return false;

			if (GEngine)
			{
				FWorldContext& WorldCtx = GEngine->CreateNewWorldContext(EWorldType::Game);
				WorldCtx.SetCurrentWorld(TestWorld);
				WorldCtx.OwningGameInstance = TestGI.Get();
				bRegisteredWorldContext = true;
			}

			TestWorld->SetGameInstance(TestGI.Get());
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			MemSub = TestGI->GetSubsystem<UEGA_MemorySubsystem>();
			PoolSub = TestGI->GetSubsystem<UEGA_InferencePoolSubsystem>();
			if (PoolSub)
			{
				PoolSub->ClearMockInferenceDispatch();
				PoolSub->ClearCustomLLMBackend();
				PoolSub->ClearRuntimeApiKeyOverride();
				PoolSub->SetAuthorityOverrideForTesting(TOptional<bool>());
			}

			return IsValid(MemSub) && IsValid(PoolSub);
		}

		~FEGA_ScopedReviewTestWorld()
		{
			if (PoolSub)
			{
				PoolSub->CancelAllRequests();
				PoolSub->ClearMockInferenceDispatch();
				PoolSub->ClearCustomLLMBackend();
				PoolSub->ClearRuntimeApiKeyOverride();
				PoolSub->SetAuthorityOverrideForTesting(TOptional<bool>());
			}
			if (MemSub)
			{
				MemSub->GetSessionStore().SetFaultInjectionForTesting(FEGA_MemorySessionStore::EEGA_StoreFaultPoint::None);
				MemSub->CloseSession();
				MemSub = nullptr;
			}
			if (TestWorld)
			{
				if (bRegisteredWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
					bRegisteredWorldContext = false;
				}
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
			}
			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI.Reset();
			}
			if (!TempDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempDir, false, true);
			}
		}
	};

	static FEGA_EpisodicMemorySlot MakeSlot(FName NpcId, int32 Index, const FString& EventId, const FString& Summary, float Importance = 70.0f)
	{
		FEGA_EpisodicMemorySlot Slot;
		Slot.NPCId = NpcId;
		Slot.SlotIndex = Index;
		Slot.EventId = EventId;
		Slot.SubjectKey = TEXT("Player_Review");
		Slot.SummaryText = Summary;
		Slot.InitialImportance = Importance;
		Slot.CurrentRetentionScore = Importance;
		Slot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
		Slot.SourceCredibilityWeight = 1.0f;
		Slot.CreatedDay = 1;
		Slot.LastReinforcedDay = 1;
		return Slot;
	}

	/** Minimal real loopback HTTP/1.1 capture server verifying Authorization headers across distinct origins. */
	class FReviewLoopbackHttpServer final : public FRunnable
	{
	public:
		struct FCapturedReq
		{
			FString Path;
			TMap<FString, FString> HeadersLower;
		};

		bool Start()
		{
			ISocketSubsystem* SocketSub = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			if (!SocketSub) return false;

			ListenSocket = SocketSub->CreateSocket(NAME_Stream, TEXT("EGA_ReviewHttpServer"), false);
			if (!ListenSocket) return false;
			ListenSocket->SetReuseAddr(true);
			ListenSocket->SetNonBlocking(true);

			TSharedRef<FInternetAddr> Addr = SocketSub->CreateInternetAddr();
			bool bValidIp = false;
			Addr->SetIp(TEXT("127.0.0.1"), bValidIp);
			Addr->SetPort(0);
			if (!bValidIp || !ListenSocket->Bind(*Addr) || !ListenSocket->Listen(16))
			{
				Stop();
				return false;
			}

			TSharedRef<FInternetAddr> BoundAddr = SocketSub->CreateInternetAddr();
			ListenSocket->GetAddress(*BoundAddr);
			BoundPort = BoundAddr->GetPort();
			if (BoundPort <= 0)
			{
				Stop();
				return false;
			}

			bStopRequested.store(false, std::memory_order_release);
			Thread = FRunnableThread::Create(this, *FString::Printf(TEXT("EGA_RevHttp_%d"), BoundPort), 0, TPri_Normal);
			return Thread != nullptr;
		}

		void StopServer()
		{
			bStopRequested.store(true, std::memory_order_release);
			if (Thread)
			{
				Thread->WaitForCompletion();
				delete Thread;
				Thread = nullptr;
			}
			if (ListenSocket)
			{
				ISocketSubsystem* SocketSub = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
				ListenSocket->Close();
				if (SocketSub) SocketSub->DestroySocket(ListenSocket);
				ListenSocket = nullptr;
			}
		}

		~FReviewLoopbackHttpServer() { StopServer(); }

		int32 GetPort() const { return BoundPort; }

		TArray<FCapturedReq> GetCapturedRequests() const
		{
			FScopeLock Lock(&Mutex);
			return CapturedRequests;
		}

		virtual uint32 Run() override
		{
			ISocketSubsystem* SocketSub = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			while (!bStopRequested.load(std::memory_order_acquire))
			{
				bool bHasPending = false;
				if (ListenSocket && ListenSocket->HasPendingConnection(bHasPending) && bHasPending)
				{
					FSocket* ClientSock = ListenSocket->Accept(TEXT("EGA_ReviewHttpClient"));
					if (ClientSock)
					{
						HandleSingleClient(ClientSock);
						ClientSock->Close();
						if (SocketSub) SocketSub->DestroySocket(ClientSock);
					}
				}
				else
				{
					FPlatformProcess::SleepNoStats(0.004f);
				}
			}
			return 0;
		}

	private:
		void HandleSingleClient(FSocket* ClientSock)
		{
			ClientSock->SetNonBlocking(false);
			TArray<uint8> Raw;
			uint8 Buf[4096];
			const double Deadline = FPlatformTime::Seconds() + 2.0;
			int32 HeaderEndIdx = INDEX_NONE;
			int32 ContentLen = 0;

			while (FPlatformTime::Seconds() < Deadline)
			{
				uint32 Pending = 0;
				if (!ClientSock->HasPendingData(Pending) || Pending == 0)
				{
					if (HeaderEndIdx != INDEX_NONE && (Raw.Num() - HeaderEndIdx) >= ContentLen) break;
					FPlatformProcess::SleepNoStats(0.002f);
					continue;
				}
				int32 ReadNow = 0;
				if (!ClientSock->Recv(Buf, FMath::Min<int32>(sizeof(Buf), static_cast<int32>(Pending)), ReadNow) || ReadNow <= 0) break;
				Raw.Append(Buf, ReadNow);
				if (HeaderEndIdx == INDEX_NONE)
				{
					for (int32 Idx = 0; Idx + 3 < Raw.Num(); ++Idx)
					{
						if (Raw[Idx] == '\r' && Raw[Idx + 1] == '\n' && Raw[Idx + 2] == '\r' && Raw[Idx + 3] == '\n')
						{
							HeaderEndIdx = Idx + 4;
							const FUTF8ToTCHAR HdrConv(reinterpret_cast<const ANSICHAR*>(Raw.GetData()), Idx);
							TArray<FString> Lines;
							FString(HdrConv.Length(), HdrConv.Get()).ParseIntoArrayLines(Lines, true);
							for (const FString& L : Lines)
							{
								FString K, V;
								if (L.Split(TEXT(":"), &K, &V) && K.TrimStartAndEnd().Equals(TEXT("content-length"), ESearchCase::IgnoreCase))
								{
									ContentLen = FCString::Atoi(*V.TrimStartAndEnd());
								}
							}
							break;
						}
					}
				}
				if (HeaderEndIdx != INDEX_NONE && (Raw.Num() - HeaderEndIdx) >= ContentLen) break;
			}

			if (HeaderEndIdx == INDEX_NONE) return;

			const FUTF8ToTCHAR HdrConv(reinterpret_cast<const ANSICHAR*>(Raw.GetData()), HeaderEndIdx - 4);
			TArray<FString> Lines;
			FString(HdrConv.Length(), HdrConv.Get()).ParseIntoArrayLines(Lines, true);

			FCapturedReq Rec;
			if (!Lines.IsEmpty())
			{
				TArray<FString> Parts;
				Lines[0].ParseIntoArrayWS(Parts);
				if (Parts.Num() >= 2) Rec.Path = Parts[1];
			}
			for (int32 i = 1; i < Lines.Num(); ++i)
			{
				FString K, V;
				if (Lines[i].Split(TEXT(":"), &K, &V))
				{
					Rec.HeadersLower.Add(K.TrimStartAndEnd().ToLower(), V.TrimStartAndEnd());
				}
			}

			{
				FScopeLock Lock(&Mutex);
				CapturedRequests.Add(Rec);
			}

			FString JsonBody;
			if (Rec.Path.Contains(TEXT("/v1/models")))
			{
				JsonBody = TEXT("{\"object\":\"list\",\"data\":[{\"id\":\"test-model\"}]}");
			}
			else if (Rec.Path.Contains(TEXT("/system1/health")))
			{
				JsonBody = TEXT("{\"status\":\"ok\",\"ready\":true,\"model_id\":\"s1-test\"}");
			}
			else if (Rec.Path.Contains(TEXT("/system1/evaluate")))
			{
				JsonBody = TEXT("{\"is_safe\":true,\"jailbreak_score\":0.01,\"offense_score\":0.02,\"predicted_emotion\":\"Neutral\",\"predicted_gesture\":\"None\"}");
			}
			else
			{
				JsonBody = TEXT("{\"id\":\"chatcmpl-rev\",\"choices\":[{\"index\":0,\"message\":{\"role\":\"assistant\",\"content\":\"{\\\"subtext\\\":\\\"ok\\\",\\\"face_emotion\\\":\\\"Neutral\\\",\\\"leak_emotion\\\":\\\"None\\\",\\\"gesture\\\":\\\"None\\\",\\\"mcp_tool_call\\\":{\\\"tool_name\\\":\\\"none\\\",\\\"target_id\\\":\\\"\\\",\\\"quantity\\\":0,\\\"unit_price_ratio\\\":1.0,\\\"payload_json\\\":\\\"{}\\\"},\\\"speech\\\":\\\"ok\\\"}\"},\"finish_reason\":\"stop\"}]}");
			}

			const FTCHARToUTF8 BodyUtf8(*JsonBody);
			const FString RespHdr = FString::Printf(
				TEXT("HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: %d\r\nConnection: close\r\n\r\n"),
				BodyUtf8.Length());
			const FTCHARToUTF8 HdrUtf8(*RespHdr);

			TArray<uint8> Wire;
			Wire.Append(reinterpret_cast<const uint8*>(HdrUtf8.Get()), HdrUtf8.Length());
			Wire.Append(reinterpret_cast<const uint8*>(BodyUtf8.Get()), BodyUtf8.Length());

			int32 SentTotal = 0;
			while (SentTotal < Wire.Num())
			{
				int32 SentNow = 0;
				if (!ClientSock->Send(Wire.GetData() + SentTotal, Wire.Num() - SentTotal, SentNow) || SentNow <= 0) break;
				SentTotal += SentNow;
			}
		}

		FSocket* ListenSocket = nullptr;
		FRunnableThread* Thread = nullptr;
		std::atomic<bool> bStopRequested{ false };
		int32 BoundPort = 0;
		mutable FCriticalSection Mutex;
		TArray<FCapturedReq> CapturedRequests;
	};

	static bool PumpUntil(TFunctionRef<bool()> Predicate, double MaxWaitSeconds = 5.0)
	{
		const double Deadline = FPlatformTime::Seconds() + MaxWaitSeconds;
		while (FPlatformTime::Seconds() < Deadline)
		{
			FHttpModule::Get().GetHttpManager().Tick(0.01f);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			if (Predicate()) return true;
			FPlatformProcess::SleepNoStats(0.01f);
		}
		FHttpModule::Get().GetHttpManager().Tick(0.01f);
		FTSTicker::GetCoreTicker().Tick(0.01f);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		return Predicate();
	}

	static FString ResolvePythonExecutableForTests()
	{
		static const TCHAR* Candidates[] = {
			TEXT("python.exe"),
			TEXT("python3.exe")
		};
		for (const TCHAR* Name : Candidates)
		{
			FString Resolved;
			if (UEGA_AgyCliBackendModule::ResolveAgyExecutableOnSystem(&Resolved, Name))
			{
				return Resolved;
			}
		}
		return FString();
	}
}

// ================================================================================================
// 1. Items 1 & 5: Snapshot Restore Candidate Validation, Atomic Rollback & Strict Schema Version Gate
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewSnapshotRestoreAndVersionTest,
	"EmbodiedGameAgent.CodeReview.SnapshotRestoreAtomicRollbackAndVersionGate",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewSnapshotRestoreAndVersionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("Snapshot")));
	if (!Rig.MemSub) return false;

	const FString LiveDbPath = Rig.TempDir / TEXT("LiveSession.db");
	TestTrue(TEXT("Opened initial session DB"), Rig.MemSub->StartIsolatedSession(LiveDbPath));

	const FName NpcId(TEXT("NPC_SaveGuard"));
	TestTrue(TEXT("Seeded v1 baseline memory"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
		EGA_CodeReviewTestInternal::MakeSlot(NpcId, 0, TEXT("Evt_BaselineV1"), TEXT("合法v1基准存档记录"))));

	FEGA_SaveGameMemoryBlob ValidV1Blob;
	TestTrue(TEXT("Exported valid v1 snapshot"), Rig.MemSub->CaptureSnapshotBlob(ValidV1Blob));
	TestTrue(TEXT("Valid v1 snapshot passes IsValidSnapshot"), ValidV1Blob.IsValidSnapshot());

	// Advance live DB state beyond snapshot so we can prove failed restores NEVER overwrite current state!
	TestTrue(TEXT("Wrote live post-snapshot memory"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
		EGA_CodeReviewTestInternal::MakeSlot(NpcId, 1, TEXT("Evt_LiveGood"), TEXT("当前唯一可用存档记录"))));

	int32 RestoreBroadcastCount = 0;
	const FDelegateHandle RestoreHandle = Rig.MemSub->OnMemoryTimelineRestored.AddLambda([&RestoreBroadcastCount]()
	{
		++RestoreBroadcastCount;
	});

	auto VerifyLiveDbIntactAndWritable = [&](const TCHAR* CaseLabel, const FString& ExtraEvtId)
	{
		TestTrue(FString::Printf(TEXT("%s: session remains open"), CaseLabel), Rig.MemSub->IsSessionOpen());
		FEGA_EpisodicMemorySlot CheckSlot;
		TestTrue(FString::Printf(TEXT("%s: original live memory still queryable"), CaseLabel),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 1, CheckSlot) && CheckSlot.EventId == TEXT("Evt_LiveGood"));
		TestTrue(FString::Printf(TEXT("%s: live DB remains writable"), CaseLabel),
			Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
				EGA_CodeReviewTestInternal::MakeSlot(NpcId, 2, ExtraEvtId, TEXT("故障后继续写入成功"))));
	};

	// (A) Corrupted SQLite interior bytes with valid magic + valid CRC32 -> candidate check MUST reject!
	{
		FEGA_SaveGameMemoryBlob CorruptBlob = ValidV1Blob;
		for (int32 Idx = 128; Idx < FMath::Min(CorruptBlob.DatabaseBytes.Num(), 4096); ++Idx)
		{
			CorruptBlob.DatabaseBytes[Idx] ^= 0xA5;
		}
		CorruptBlob.SealSnapshot(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);
		TestTrue(TEXT("Corrupt blob has valid CRC32 + header magic (triggers deep SQLite validation)"), CorruptBlob.IsValidSnapshot());
		TestFalse(TEXT("Corrupt candidate blob rejected"), Rig.MemSub->RestoreSnapshotBlob(CorruptBlob));
		TestEqual(TEXT("No restore event on corrupt candidate"), RestoreBroadcastCount, 0);
		VerifyLiveDbIntactAndWritable(TEXT("CorruptCandidate"), TEXT("Evt_AfterCorrupt"));
	}

	// (B) Item 5: Future outer schema version (v2) rejected by IsValidSnapshot & RestoreSnapshotBlob
	{
		FEGA_SaveGameMemoryBlob FutureOuterBlob = ValidV1Blob;
		FutureOuterBlob.SealSnapshot(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion + 1);
		TestFalse(TEXT("Future outer SchemaVersion=2 rejected by IsValidSnapshot"), FutureOuterBlob.IsValidSnapshot());
		TestFalse(TEXT("Future outer SchemaVersion=2 rejected by RestoreSnapshotBlob"), Rig.MemSub->RestoreSnapshotBlob(FutureOuterBlob));
		TestEqual(TEXT("No restore event on future outer version"), RestoreBroadcastCount, 0);
	}

	// (C) Item 5: Future inner SQLite user_version (CurrentSchemaVersion + 1): both direct Open and mismatched outer/inner blob
	{
		const int32 FutureVersion = FEGA_SaveGameMemoryBlob::CurrentSchemaVersion + 1;
		const FString FutureDbPath = Rig.TempDir / TEXT("FutureSchema.db");
		TestTrue(TEXT("Staged future schema DB bytes"), FFileHelper::SaveArrayToFile(ValidV1Blob.DatabaseBytes, *FutureDbPath));
		{
			FSQLiteDatabase FutureDb;
			TestTrue(TEXT("Opened future schema fixture"), FutureDb.Open(*FutureDbPath, ESQLiteDatabaseOpenMode::ReadWrite));
			TestTrue(TEXT("Tagged fixture with future user_version"), FutureDb.SetUserVersion(FutureVersion));
			FutureDb.Close();
		}

		TArray<uint8> FutureBytesBefore;
		TestTrue(TEXT("Read future schema file bytes before probe"), FFileHelper::LoadFileToArray(FutureBytesBefore, *FutureDbPath));

		// Direct open on future DB MUST fail AND MUST NOT rewrite user_version or mutate bytes!
		TestFalse(TEXT("OpenOrCreateSessionDatabase rejects future user_version"),
			Rig.MemSub->GetSessionStore().OpenOrCreateSessionDatabase(FutureDbPath));

		TArray<uint8> FutureBytesAfter;
		TestTrue(TEXT("Read future schema file bytes after rejected open"), FFileHelper::LoadFileToArray(FutureBytesAfter, *FutureDbPath));
		TestEqual(TEXT("Future schema file bytes completely unmodified"), FutureBytesAfter, FutureBytesBefore);

		// Mismatched outer vs inner snapshot blob MUST fail without harming live session
		FEGA_SaveGameMemoryBlob MismatchedBlob;
		MismatchedBlob.DatabaseBytes = FutureBytesBefore;
		MismatchedBlob.SealSnapshot(FEGA_SaveGameMemoryBlob::CurrentSchemaVersion);
		TestFalse(TEXT("Outer/Inner mismatched snapshot rejected"), Rig.MemSub->RestoreSnapshotBlob(MismatchedBlob));
		VerifyLiveDbIntactAndWritable(TEXT("FutureMismatch"), TEXT("Evt_AfterMismatch"));
	}

	// (D) Item 5: DB missing a required column (Appearance_Tags) rejected without modifying source or live session
	{
		const FString MissingColDbPath = Rig.TempDir / TEXT("MissingCol.db");
		{
			FSQLiteDatabase BadSchemaDb;
			TestTrue(TEXT("Created missing-column fixture DB"), BadSchemaDb.Open(*MissingColDbPath, ESQLiteDatabaseOpenMode::ReadWriteCreate));
			BadSchemaDb.Execute(TEXT("CREATE TABLE NPC_Cognitive_Profile (NPC_ID TEXT PRIMARY KEY, Tomorrow_Goal_Tag TEXT, Needs_Consolidation INT, Last_Consolidated_Day INT);"));
			BadSchemaDb.Execute(TEXT("CREATE TABLE NPC_Subject_Relations (NPC_ID TEXT, Subject_Key TEXT, Impression_80 TEXT, Fear REAL, Respect REAL, Disgust REAL, Consecutive_Repeats INT, Ignore_Until_Sec REAL);"));
			BadSchemaDb.Execute(TEXT("CREATE TABLE NPC_Episodic_Memory (NPC_ID TEXT, Slot_Index INT, Event_ID TEXT);")); // Missing columns!
			BadSchemaDb.Execute(TEXT("CREATE TABLE NPC_Pending_Inbox (Inbox_ID INTEGER PRIMARY KEY, Receiver_NPC_ID TEXT);"));
			BadSchemaDb.Execute(TEXT("CREATE TABLE Region_Epithets (Region_Tag TEXT, Subject_Key TEXT);"));
			BadSchemaDb.SetUserVersion(1);
			BadSchemaDb.Close();
		}
		TArray<uint8> MissingColBytes;
		TestTrue(TEXT("Loaded missing-column fixture bytes"), FFileHelper::LoadFileToArray(MissingColBytes, *MissingColDbPath));
		FEGA_SaveGameMemoryBlob MissingColBlob;
		MissingColBlob.DatabaseBytes = MissingColBytes;
		MissingColBlob.SealSnapshot(1);
		TestFalse(TEXT("Snapshot missing required columns rejected"), Rig.MemSub->RestoreSnapshotBlob(MissingColBlob));
		VerifyLiveDbIntactAndWritable(TEXT("MissingCol"), TEXT("Evt_AfterMissingCol"));
	}

	// (E) Item 1: Fault injection — Candidate temp write failure
	{
		Rig.MemSub->GetSessionStore().SetFaultInjectionForTesting(FEGA_MemorySessionStore::EEGA_StoreFaultPoint::RestoreCandidateWrite);
		TestFalse(TEXT("CandidateWrite failure returns false"), Rig.MemSub->RestoreSnapshotBlob(ValidV1Blob));
		TestEqual(TEXT("No restore event on CandidateWrite failure"), RestoreBroadcastCount, 0);
		VerifyLiveDbIntactAndWritable(TEXT("CandidateWriteFail"), TEXT("Evt_AfterCandWrite"));
	}

	// (F) Item 1: Fault injection — Atomic same-volume replace failure (rolls back backup + reopens live DB!)
	{
		Rig.MemSub->GetSessionStore().SetFaultInjectionForTesting(FEGA_MemorySessionStore::EEGA_StoreFaultPoint::RestoreReplaceMove);
		TestFalse(TEXT("ReplaceMove failure returns false"), Rig.MemSub->RestoreSnapshotBlob(ValidV1Blob));
		TestEqual(TEXT("No restore event on ReplaceMove failure"), RestoreBroadcastCount, 0);
		VerifyLiveDbIntactAndWritable(TEXT("ReplaceMoveFail"), TEXT("Evt_AfterMoveFail"));
	}

	// (G) Item 1: Fault injection — Post-replace reopen failure (rolls back backup + reopens live DB!)
	{
		Rig.MemSub->GetSessionStore().SetFaultInjectionForTesting(FEGA_MemorySessionStore::EEGA_StoreFaultPoint::RestoreReopenTarget);
		TestFalse(TEXT("ReopenTarget failure returns false"), Rig.MemSub->RestoreSnapshotBlob(ValidV1Blob));
		TestEqual(TEXT("No restore event on ReopenTarget failure"), RestoreBroadcastCount, 0);
		VerifyLiveDbIntactAndWritable(TEXT("ReopenTargetFail"), TEXT("Evt_AfterReopenFail"));
	}

	// Verify durability after full close + restart (original live data still on disk!)
	Rig.MemSub->CloseSession();
	TestTrue(TEXT("Reopened live DB after simulated restart"), Rig.MemSub->StartIsolatedSession(LiveDbPath));
	{
		FEGA_EpisodicMemorySlot PostRestartSlot;
		TestTrue(TEXT("Original live record survived restart intact"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 1, PostRestartSlot) && PostRestartSlot.EventId == TEXT("Evt_LiveGood"));
	}

	// (H) Valid restore succeeds, loads snapshot records, and fires OnMemoryTimelineRestored strictly ONCE!
	TestTrue(TEXT("Valid v1 snapshot restore succeeds"), Rig.MemSub->RestoreSnapshotBlob(ValidV1Blob));
	TestEqual(TEXT("OnMemoryTimelineRestored broadcast strictly once on success"), RestoreBroadcastCount, 1);
	{
		FEGA_EpisodicMemorySlot BaselineSlot;
		FEGA_EpisodicMemorySlot PostSlot;
		TestTrue(TEXT("Restored snapshot contains Evt_BaselineV1"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 0, BaselineSlot) && BaselineSlot.EventId == TEXT("Evt_BaselineV1"));
		TestFalse(TEXT("Restored snapshot rolled back post-snapshot Evt_LiveGood"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 1, PostSlot));
	}

	Rig.MemSub->OnMemoryTimelineRestored.Remove(RestoreHandle);
	return true;
}

// ================================================================================================
// 2. Item 2: Safe Explicit Template Validation, Live WAL Snapshot Copy & Idempotent Session Start
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewTemplateSessionSafetyTest,
	"EmbodiedGameAgent.CodeReview.TemplateSessionSafeInitAndIdempotency",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewTemplateSessionSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("Template")));
	if (!Rig.MemSub) return false;

	const FName NpcId(TEXT("NPC_TemplateTest"));
	const FString TargetDbPath = Rig.TempDir / TEXT("TargetSession.db");
	TestTrue(TEXT("Created target custom session"), Rig.MemSub->StartIsolatedSession(TargetDbPath));
	TestTrue(TEXT("Seeded existing session data"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
		EGA_CodeReviewTestInternal::MakeSlot(NpcId, 0, TEXT("Evt_ExistingTarget"), TEXT("原有自定义会话数据"))));

	// (A) Explicit MISSING template path -> MUST fail and preserve existing target DB!
	const FString MissingTemplatePath = Rig.TempDir / TEXT("DoesNotExist_Template.db");
	TestFalse(TEXT("Missing explicit template path returns false"), Rig.MemSub->StartIsolatedSession(TargetDbPath, MissingTemplatePath));
	{
		FEGA_EpisodicMemorySlot CheckSlot;
		TestTrue(TEXT("Existing session intact after missing template"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 0, CheckSlot) && CheckSlot.EventId == TEXT("Evt_ExistingTarget"));
	}

	// (B) Prepare a LIVE open WAL-mode template DB (testing consistent VACUUM INTO snapshot from active DB!)
	const FString LiveTemplatePath = Rig.TempDir / TEXT("LiveWalTemplate.db");
	FEGA_MemorySessionStore TemplateStore;
	TestTrue(TEXT("Opened live WAL template DB"), TemplateStore.OpenOrCreateSessionDatabase(LiveTemplatePath));
	TestTrue(TEXT("Wrote live WAL record into template DB without closing"),
		TemplateStore.UpsertEpisodicMemorySlot(
			EGA_CodeReviewTestInternal::MakeSlot(NpcId, 0, TEXT("Evt_FromLiveWalTemplate"), TEXT("活跃WAL模板内已提交记忆"))));

	// (C) Template exists but snapshot copy fails -> MUST fail and preserve existing target DB!
	Rig.MemSub->GetSessionStore().SetFaultInjectionForTesting(FEGA_MemorySessionStore::EEGA_StoreFaultPoint::TemplateCopyToCandidate);
	TestFalse(TEXT("Template copy failure returns false"), Rig.MemSub->StartIsolatedSession(TargetDbPath, LiveTemplatePath));
	{
		FEGA_EpisodicMemorySlot CheckSlot;
		TestTrue(TEXT("Existing session intact after template copy failure"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 0, CheckSlot) && CheckSlot.EventId == TEXT("Evt_ExistingTarget"));
	}

	// (D) Valid live WAL template succeeds and populates target with committed template data!
	TestTrue(TEXT("Valid live WAL template initializes target session"), Rig.MemSub->StartIsolatedSession(TargetDbPath, LiveTemplatePath));
	{
		FEGA_EpisodicMemorySlot CheckSlot;
		TestTrue(TEXT("Target session now holds live WAL template record"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 0, CheckSlot) && CheckSlot.EventId == TEXT("Evt_FromLiveWalTemplate"));
	}
	TemplateStore.CloseDatabase();

	// (E) Repeated idempotent StartIsolatedSession on already-open custom path preserves live mutations
	TestTrue(TEXT("Wrote post-template live record"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
		EGA_CodeReviewTestInternal::MakeSlot(NpcId, 1, TEXT("Evt_IdempotentKeep"), TEXT("幂等调用不应清空"))));
	TestTrue(TEXT("Repeated StartIsolatedSession without template is idempotent"), Rig.MemSub->StartIsolatedSession(TargetDbPath));
	{
		FEGA_EpisodicMemorySlot CheckSlot;
		TestTrue(TEXT("Live mutation preserved across idempotent StartIsolatedSession"),
			Rig.MemSub->GetSessionStore().GetEpisodicMemorySlot(NpcId, 1, CheckSlot) && CheckSlot.EventId == TEXT("Evt_IdempotentKeep"));
	}

	// (F) Auto empty-template session creation continues working cleanly
	Rig.MemSub->CloseSession();
	TestTrue(TEXT("Auto-path empty session creation succeeds"), Rig.MemSub->StartIsolatedSession(TEXT(""), TEXT("")));
	TestTrue(TEXT("Auto-path session is open"), Rig.MemSub->IsSessionOpen());
	return true;
}

// ================================================================================================
// 3. Item 3: Server-Trusted Caller Authorization & Origin-Bound Credentials (2 Real Loopback Endpoints)
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAuthAndOriginCredentialsTest,
	"EmbodiedGameAgent.CodeReview.MultiplayerAdminAuthAndOriginBoundCredentials",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAuthAndOriginCredentialsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("AuthCred")));
	if (!Rig.TestWorld || !Rig.PoolSub) return false;

	// Verify origin canonicalization rules
	TestEqual(TEXT("NormalizeEndpointOrigin lowercases scheme/host and adds default https port"),
		UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(TEXT("HTTPS://API.Example.COM/v1/chat/completions?foo=1")),
		FString(TEXT("https://api.example.com:443")));
	TestEqual(TEXT("NormalizeEndpointOrigin preserves explicit port"),
		UEGA_InferencePoolSubsystem::NormalizeEndpointOrigin(TEXT("http://127.0.0.1:18080/system1/evaluate")),
		FString(TEXT("http://127.0.0.1:18080")));

	// Spin up TWO distinct real loopback HTTP endpoints on separate ports (different origins!)
	EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer ServerA;
	EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer ServerB;
	TestTrue(TEXT("Loopback ServerA started"), ServerA.Start());
	TestTrue(TEXT("Loopback ServerB started"), ServerB.Start());
	if (ServerA.GetPort() <= 0 || ServerB.GetPort() <= 0) return false;

	const FString UrlA = FString::Printf(TEXT("http://127.0.0.1:%d/v1"), ServerA.GetPort());
	const FString UrlB = FString::Printf(TEXT("http://127.0.0.1:%d/v1"), ServerB.GetPort());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEGA_SandboxArenaManager* Arena = Rig.TestWorld->SpawnActor<AEGA_SandboxArenaManager>(
		AEGA_SandboxArenaManager::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AEGA_ProvingGroundsPlayerController* RegularClientPC = Rig.TestWorld->SpawnActor<AEGA_ProvingGroundsPlayerController>(
		AEGA_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AEGA_ProvingGroundsPlayerController* AdminPC = Rig.TestWorld->SpawnActor<AEGA_ProvingGroundsPlayerController>(
		AEGA_ProvingGroundsPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Arena spawned"), Arena);
	TestNotNull(TEXT("RegularClientPC spawned"), RegularClientPC);
	TestNotNull(TEXT("AdminPC spawned"), AdminPC);
	if (!Arena || !RegularClientPC || !AdminPC) return false;

	// Register two server-owned profiles with distinct server-side credentials
	FEGA_ShowcaseBackendProfile ProfileA;
	ProfileA.ProfileId = TEXT("LocalEndpointA");
	ProfileA.Mode = EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint;
	ProfileA.ApiBaseUrl = UrlA;
	ProfileA.ModelName = TEXT("model-a");
	ProfileA.bAllowEmptyApiKey = true;
	Arena->RegisterAllowedBackendProfile(ProfileA, TEXT("sk-alpha-secret-token"));

	FEGA_ShowcaseBackendProfile ProfileB;
	ProfileB.ProfileId = TEXT("LocalEndpointB");
	ProfileB.Mode = EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint;
	ProfileB.ApiBaseUrl = UrlB;
	ProfileB.ModelName = TEXT("model-b");
	ProfileB.bAllowEmptyApiKey = true;
	Arena->RegisterAllowedBackendProfile(ProfileB, TEXT("")); // No credential on Endpoint B!

	// (A) Simulate multiplayer Dedicated Server: regular non-admin client MUST be blocked from mutating server state or probing!
	Arena->SetNetModeOverrideForTesting(NM_DedicatedServer);
	Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator, TEXT(""), TEXT(""), TEXT(""));
	const FString InitialUrl = UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl;

	RegularClientPC->Server_SwitchBackendMode(EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint, UrlA, TEXT("hijack-model"), TEXT("sk-evil"));
	RegularClientPC->Server_ApplyBackendSettingsExtended(EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint, UrlA, TEXT("hijack-model"), TEXT("sk-evil"), true, 1234.0f, true);
	RegularClientPC->Server_SetShowcaseToggle(0, false);
	RegularClientPC->Server_SelectBackendProfile(TEXT("LocalEndpointA"), true);

	TestEqual(TEXT("Regular client cannot switch ActiveBackendMode"), Arena->GetActiveBackendMode(), EEGA_ShowcaseBackendMode::ScenarioSimulator);
	TestEqual(TEXT("Regular client cannot change ApiBaseUrl"), UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl, InitialUrl);
	TestTrue(TEXT("Regular client cannot disable MasterEmergentEngine"), UEGA_DeveloperSettings::GetActiveConfig().CoreAndTier.bEnableEmergentAgentEngine);
	TestFalse(TEXT("Regular client cannot start health probe"), Arena->IsEndpointHealthProbeInProgress());
	TestEqual(TEXT("ServerA received 0 requests from unauthorized client"), ServerA.GetCapturedRequests().Num(), 0);

	// (B) Authorize AdminPC on server -> AdminPC CAN select ProfileA (server attaches ProfileA's secret bound to Origin A)
	Arena->AuthorizeAdminController(AdminPC);
	AdminPC->Server_SelectBackendProfile(TEXT("LocalEndpointA"), true);
	TestEqual(TEXT("Authorized admin switched to CloudOrLocalHttpEndpoint"), Arena->GetActiveBackendMode(), EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint);
	TestEqual(TEXT("Authorized admin activated ProfileA URL"), UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl, UrlA);

	// Send real Chat + System 1 evaluate + wait for health probe on Endpoint A
	bool bChatADone = false;
	FEGA_InferencePoolRequest ChatReqA;
	ChatReqA.NPCId = TEXT("NPC_CredTest");
	ChatReqA.TaskKind = EEGA_InferenceTaskKind::ActorStream;
	ChatReqA.UserPrompt = TEXT("ping-a");
	ChatReqA.bStream = false;
	FEGA_InferencePoolCallbacks CbA;
	CbA.OnCompleted.BindLambda([&bChatADone](const FEGA_InferenceCompletionResult&) { bChatADone = true; });
	Rig.PoolSub->SubmitInferenceRequest(ChatReqA, CbA);

	bool bS1ADone = false;
	FEGA_System1HttpRequest S1ReqA;
	S1ReqA.PlayerText = TEXT("hello-a");
	Rig.PoolSub->EvaluateSystem1HttpAsync(S1ReqA, FOnEGASystem1HttpCompleted::CreateLambda([&bS1ADone](const FEGA_System1HttpResponse&) { bS1ADone = true; }));

	TestTrue(TEXT("All Endpoint A HTTP requests completed"),
		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bChatADone && bS1ADone && !Arena->IsEndpointHealthProbeInProgress() && ServerA.GetCapturedRequests().Num() >= 4; }, 5.0));

	const TArray<EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer::FCapturedReq> ReqsA = ServerA.GetCapturedRequests();
	TestTrue(TEXT("ServerA received chat + S1 + health probe requests"), ReqsA.Num() >= 4);
	for (const auto& Req : ReqsA)
	{
		const FString* AuthHdr = Req.HeadersLower.Find(TEXT("authorization"));
		TestTrue(FString::Printf(TEXT("ServerA request %s carried Endpoint A Bearer credential"), *Req.Path),
			AuthHdr != nullptr && *AuthHdr == TEXT("Bearer sk-alpha-secret-token"));
	}

	// (C) Switch to Endpoint B (empty credential!) -> ServerB MUST NEVER receive Endpoint A's credential across Chat, S1, or Health Probe!
	AdminPC->Server_SelectBackendProfile(TEXT("LocalEndpointB"), true);
	TestEqual(TEXT("Authorized admin switched to ProfileB URL"), UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl, UrlB);

	bool bChatBDone = false;
	FEGA_InferencePoolRequest ChatReqB = ChatReqA;
	ChatReqB.UserPrompt = TEXT("ping-b");
	FEGA_InferencePoolCallbacks CbB;
	CbB.OnCompleted.BindLambda([&bChatBDone](const FEGA_InferenceCompletionResult&) { bChatBDone = true; });
	Rig.PoolSub->SubmitInferenceRequest(ChatReqB, CbB);

	bool bS1BDone = false;
	FEGA_System1HttpRequest S1ReqB;
	S1ReqB.PlayerText = TEXT("hello-b");
	Rig.PoolSub->EvaluateSystem1HttpAsync(S1ReqB, FOnEGASystem1HttpCompleted::CreateLambda([&bS1BDone](const FEGA_System1HttpResponse&) { bS1BDone = true; }));

	TestTrue(TEXT("All Endpoint B HTTP requests completed"),
		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bChatBDone && bS1BDone && !Arena->IsEndpointHealthProbeInProgress() && ServerB.GetCapturedRequests().Num() >= 4; }, 5.0));

	const TArray<EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer::FCapturedReq> ReqsB = ServerB.GetCapturedRequests();
	TestTrue(TEXT("ServerB received chat + S1 + health probe requests"), ReqsB.Num() >= 4);
	for (const auto& Req : ReqsB)
	{
		const FString* AuthHdr = Req.HeadersLower.Find(TEXT("authorization"));
		TestFalse(FString::Printf(TEXT("ServerB request %s MUST NOT carry Endpoint A Bearer credential"), *Req.Path),
			AuthHdr != nullptr && AuthHdr->Contains(TEXT("sk-alpha-secret-token")));
		TestNull(FString::Printf(TEXT("ServerB request %s omits Authorization header when empty credential bound"), *Req.Path), AuthHdr);
	}

	// (D) Standalone single-player preserves default local showcase operation
	Arena->SetNetModeOverrideForTesting(NM_Standalone);
	TestTrue(TEXT("Standalone direct operator remains authorized"), Arena->IsCallerAuthorizedForAdminConfig(nullptr));
	TestTrue(TEXT("Standalone SwitchActiveLLMBackendMode works"), Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));
	TestEqual(TEXT("Standalone switched back to ScenarioSimulator"), Arena->GetActiveBackendMode(), EEGA_ShowcaseBackendMode::ScenarioSimulator);

	ServerA.StopServer();
	ServerB.StopServer();
	return true;
}

// ================================================================================================
// 4. Item 4: Single-Transaction Atomic Memory Consolidation with Fault-Injected Rollback & Watermark
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAtomicConsolidationTest,
	"EmbodiedGameAgent.CodeReview.AtomicMemoryConsolidationRollbackAndWatermark",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAtomicConsolidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("Consolidation")));
	if (!Rig.MemSub) return false;

	const FString DbPath = Rig.TempDir / TEXT("ConsolidationTx.db");
	TestTrue(TEXT("Opened consolidation test DB"), Rig.MemSub->StartIsolatedSession(DbPath));

	const FName NpcId(TEXT("NPC_TxGuard"));
	const FName SubjectKey(TEXT("Player_Tx"));

	// Seed baseline across all 4 tables!
	TestTrue(TEXT("Seeded baseline slot 0"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(
		EGA_CodeReviewTestInternal::MakeSlot(NpcId, 0, TEXT("Evt_Base"), TEXT("初始记忆槽"), 60.0f)));

	FEGA_NPCSubjectRelationRow BaseRel;
	BaseRel.NPCId = NpcId;
	BaseRel.SubjectKey = SubjectKey;
	BaseRel.ImpressionSummary80 = TEXT("初始印象");
	BaseRel.FearScore = 15.0f;
	BaseRel.RespectScore = 50.0f;
	BaseRel.DisgustScore = 5.0f;
	TestTrue(TEXT("Seeded baseline relation"), Rig.MemSub->GetSessionStore().UpsertSubjectRelation(BaseRel));

	FEGA_NPCCognitiveProfileRow BaseProf;
	BaseProf.NPCId = NpcId;
	BaseProf.bNeedsConsolidation = true;
	BaseProf.LastConsolidatedDay = 1;
	TestTrue(TEXT("Seeded baseline cognitive profile"), Rig.MemSub->GetSessionStore().UpsertCognitiveProfile(BaseProf));

	FEGA_PendingInboxEntry Inbox1;
	Inbox1.ReceiverNPCId = NpcId;
	Inbox1.SenderNPCId = TEXT("NPC_Witness");
	Inbox1.EventId = TEXT("Evt_InboxWatermarked");
	Inbox1.SubjectKey = SubjectKey;
	Inbox1.RumorSummary = TEXT("水位线内待消化消息");
	Inbox1.PerceivedImportance = 75.0f;
	Inbox1.SourceType = EEGA_EpistemicSourceType::TrustedOfficialReport;
	Inbox1.ReceivedDay = 1;
	int64 WatermarkRowId = 0;
	TestTrue(TEXT("Inserted Inbox1 (<= watermark)"), Rig.MemSub->GetSessionStore().InsertPendingInboxEntry(Inbox1, &WatermarkRowId));

	FEGA_PendingInboxEntry Inbox2 = Inbox1;
	Inbox2.EventId = TEXT("Evt_InboxPostWatermark");
	Inbox2.RumorSummary = TEXT("水位线之后到达的新消息");
	int64 PostWatermarkRowId = 0;
	TestTrue(TEXT("Inserted Inbox2 (> watermark)"), Rig.MemSub->GetSessionStore().InsertPendingInboxEntry(Inbox2, &PostWatermarkRowId));
	TestTrue(TEXT("PostWatermarkRowId > WatermarkRowId"), PostWatermarkRowId > WatermarkRowId);

	FEGA_MemoryConsolidationOutput ConsOut;
	ConsOut.Operation = EEGA_MemoryOperation::Add;
	ConsOut.TargetSlotIndex = 1;
	ConsOut.EpisodicSummary60 = TEXT("整合后的新记忆条目");
	ConsOut.EpisodicImportance = 80.0f;
	ConsOut.RewrittenImpression80 = TEXT("更新后的新印象");
	ConsOut.FearScore = 42.0f;
	ConsOut.RespectScore = 30.0f;
	ConsOut.DisgustScore = 25.0f;
	ConsOut.TomorrowAutonomousGoalTag = EGA_Tags::Goal_ReportCrime;

	auto VerifyAllFourTablesUnchanged = [&](const TCHAR* StageLabel)
	{
		TArray<FEGA_EpisodicMemorySlot> SlotsNow;
		TestTrue(FString::Printf(TEXT("%s: read slots"), StageLabel), Rig.MemSub->GetEpisodicMemories(NpcId, SlotsNow));
		TestEqual(FString::Printf(TEXT("%s: still strictly 1 episodic slot (rolled back)"), StageLabel), SlotsNow.Num(), 1);
		if (SlotsNow.Num() == 1) TestEqual(FString::Printf(TEXT("%s: slot 0 unchanged"), StageLabel), SlotsNow[0].EventId, FString(TEXT("Evt_Base")));

		FEGA_NPCSubjectRelationRow RelNow;
		TestTrue(FString::Printf(TEXT("%s: read relation"), StageLabel), Rig.MemSub->GetSubjectRelation(NpcId, SubjectKey, RelNow));
		TestEqual(FString::Printf(TEXT("%s: relation impression rolled back"), StageLabel), RelNow.ImpressionSummary80, FString(TEXT("初始印象")));
		TestEqual(FString::Printf(TEXT("%s: relation fear rolled back"), StageLabel), RelNow.FearScore, 15.0f, 0.01f);

		TArray<FEGA_PendingInboxEntry> InboxNow;
		TestTrue(FString::Printf(TEXT("%s: read inbox"), StageLabel), Rig.MemSub->GetSessionStore().GetPendingInboxForNPC(NpcId, InboxNow));
		TestEqual(FString::Printf(TEXT("%s: both inbox rows preserved (rolled back)"), StageLabel), InboxNow.Num(), 2);

		FEGA_NPCCognitiveProfileRow ProfNow;
		TestTrue(FString::Printf(TEXT("%s: read profile"), StageLabel), Rig.MemSub->GetSessionStore().GetCognitiveProfile(NpcId, ProfNow));
		TestTrue(FString::Printf(TEXT("%s: profile bNeedsConsolidation unchanged"), StageLabel), ProfNow.bNeedsConsolidation);
		TestFalse(FString::Printf(TEXT("%s: profile tomorrow goal rolled back"), StageLabel), ProfNow.TomorrowAutonomousGoalTag.IsValid());
	};

	// Inject failure at ALL 4 stages -> EVERY SINGLE ONE must roll back ALL 4 tables atomically!
	const TPair<const TCHAR*, FEGA_MemorySessionStore::EEGA_StoreFaultPoint> FaultCases[] = {
		{ TEXT("ReadInbox"), FEGA_MemorySessionStore::EEGA_StoreFaultPoint::ConsolidationReadInbox },
		{ TEXT("WriteRelation"), FEGA_MemorySessionStore::EEGA_StoreFaultPoint::ConsolidationWriteRelation },
		{ TEXT("DeleteInbox"), FEGA_MemorySessionStore::EEGA_StoreFaultPoint::ConsolidationDeleteInbox },
		{ TEXT("WriteProfile"), FEGA_MemorySessionStore::EEGA_StoreFaultPoint::ConsolidationWriteProfile }
	};

	for (const auto& Case : FaultCases)
	{
		Rig.MemSub->GetSessionStore().SetFaultInjectionForTesting(Case.Value);
		FEGA_ConsolidationApplyResult FailRes;
		TestFalse(FString::Printf(TEXT("Consolidation fails cleanly on %s fault"), Case.Key),
			Rig.MemSub->ApplyLazyConsolidation(NpcId, SubjectKey, ConsOut, 2, &FailRes, WatermarkRowId, false));
		TestFalse(FString::Printf(TEXT("OutResult.bExecuted == false on %s rollback"), Case.Key), FailRes.bExecuted);
		VerifyAllFourTablesUnchanged(Case.Key);
	}

	// Now retry with zero fault -> succeeds cleanly ONCE, deletes ONLY <= WatermarkRowId, keeps PostWatermarkRowId!
	FEGA_ConsolidationApplyResult OkRes;
	TestTrue(TEXT("Clean retry commits consolidation atomically"),
		Rig.MemSub->ApplyLazyConsolidation(NpcId, SubjectKey, ConsOut, 2, &OkRes, WatermarkRowId, false));
	TestTrue(TEXT("OutResult.bExecuted == true after commit"), OkRes.bExecuted);

	TArray<FEGA_EpisodicMemorySlot> FinalSlots;
	TestTrue(TEXT("Read final slots"), Rig.MemSub->GetEpisodicMemories(NpcId, FinalSlots));
	TestEqual(TEXT("Exactly 2 episodic slots after single committed consolidation"), FinalSlots.Num(), 2);

	FEGA_NPCSubjectRelationRow FinalRel;
	TestTrue(TEXT("Read final relation"), Rig.MemSub->GetSubjectRelation(NpcId, SubjectKey, FinalRel));
	TestEqual(TEXT("Final relation updated"), FinalRel.ImpressionSummary80, FString(TEXT("更新后的新印象")));

	TArray<FEGA_PendingInboxEntry> RemainingInbox;
	TestTrue(TEXT("Read remaining inbox"), Rig.MemSub->GetSessionStore().GetPendingInboxForNPC(NpcId, RemainingInbox));
	TestEqual(TEXT("Only 1 post-watermark inbox message remains"), RemainingInbox.Num(), 1);
	if (RemainingInbox.Num() == 1)
	{
		TestEqual(TEXT("Remaining inbox message is strictly PostWatermarkRowId"), RemainingInbox[0].InboxRowId, PostWatermarkRowId);
	}

	FEGA_NPCCognitiveProfileRow FinalProf;
	TestTrue(TEXT("Read final profile"), Rig.MemSub->GetSessionStore().GetCognitiveProfile(NpcId, FinalProf));
	TestTrue(TEXT("Profile still needs consolidation because post-watermark message remains"), FinalProf.bNeedsConsolidation);
	TestEqual(TEXT("Profile persisted TomorrowAutonomousGoalTag"), FinalProf.TomorrowAutonomousGoalTag, EGA_Tags::Goal_ReportCrime.GetTag());

	return true;
}

// ================================================================================================
// 5. Items 6 & 7: Agy CLI Parallel Stdin/Stdout I/O, Unified Timeout & Zero Dangerous Permissions
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAgyCliPipesAndPermissionsTest,
	"EmbodiedGameAgent.CodeReview.AgyCliParallelPipesTimeoutAndNoDangerousPermissions",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAgyCliPipesAndPermissionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("AgyCli")));

	// --- Part 1 (Item 7): Parameter security audit across short/oversized prompts & legacy config flag ---
	{
		FEGA_LLMChatRequest ShortReq;
		ShortReq.SystemPrompt = TEXT("Short system rule.");
		ShortReq.UserPrompt = TEXT("Hello tavern!");

		FString StdinPayload;
		const FString ShortParamsFalse = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(ShortReq, true, TEXT("medium"), TEXT("m"), TEXT(""), false, StdinPayload);
		TestFalse(TEXT("Short prompt (flag=false) never emits --dangerously-skip-permissions"), ShortParamsFalse.Contains(TEXT("--dangerously-skip-permissions")));
		TestTrue(TEXT("Short prompt uses inline --print (empty stdin)"), StdinPayload.IsEmpty());

		const FString ShortParamsTrue = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(ShortReq, true, TEXT("medium"), TEXT("m"), TEXT(""), true, StdinPayload);
		TestFalse(TEXT("Short prompt (legacy flag=true) never emits --dangerously-skip-permissions"), ShortParamsTrue.Contains(TEXT("--dangerously-skip-permissions")));

		// Oversized >24KB Chinese UTF-8 prompt with legacy bAllowDangerousPermissionsForOversizedPrompts = true!
		FEGA_LLMChatRequest HugeReq;
		HugeReq.SystemPrompt = TEXT("系统前置规则");
		for (int32 i = 0; i < 1600; ++i) HugeReq.UserPrompt += TEXT("橡木桶酒馆后巷目击线索完整传递测试。");
		TestTrue(TEXT("Oversized Chinese prompt exceeds 22000 TCHAR threshold"), HugeReq.UserPrompt.Len() > 22000);

		const FString HugeParamsLegacyTrue = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(HugeReq, true, TEXT("high"), TEXT("m"), TEXT(""), true, StdinPayload);
		TestFalse(TEXT("Oversized prompt (legacy flag=true) MUST NEVER emit --dangerously-skip-permissions"),
			HugeParamsLegacyTrue.Contains(TEXT("--dangerously-skip-permissions")));
		TestTrue(TEXT("Oversized prompt unconditionally routes full content onto StdinPayload"),
			StdinPayload.Len() > 22000 && StdinPayload.Contains(TEXT("橡木桶酒馆后巷目击线索完整传递测试")));
	}

	// --- Part 2 (Item 6): Real local subprocess tests for launch failure, delayed read, heavy stdout-first, early stdin close, and long UTF-8 Chinese ---
	const FString PythonExe = EGA_CodeReviewTestInternal::ResolvePythonExecutableForTests();
	TestFalse(TEXT("Python interpreter found on host for CLI pipe tests"), PythonExe.IsEmpty());
	if (PythonExe.IsEmpty()) return false;

	const FString TestScriptPath = Rig.TempDir / TEXT("ega_cli_pipe_harness.py");
	const FString HarnessPy = TEXT(
		"import sys, time, json\n"
		"mode = sys.argv[1]\n"
		"if mode == 'delay_timeout':\n"
		"    time.sleep(6.0)\n"
		"    sys.exit(0)\n"
		"elif mode == 'heavy_stdout_then_stdin':\n"
		"    # Write >128KB to stdout+stderr BEFORE reading a single byte of stdin (deadlocks sequential writers!)\n"
		"    pad = 'X' * 1024\n"
		"    for i in range(96):\n"
		"        sys.stderr.write(f'log-{i:03d}-{pad}\\n')\n"
		"    sys.stderr.flush()\n"
		"    for i in range(64):\n"
		"        line = json.dumps({'event':'step_update','step_update':{'step_type':'thinking','thinking_delta':'.'}}) + '\\n'\n"
		"        sys.stdout.buffer.write(line.encode('utf-8'))\n"
		"    sys.stdout.buffer.flush()\n"
		"    data = sys.stdin.buffer.read()\n"
		"    text = data.decode('utf-8')\n"
		"    out = {'event':'result','result':{'status':'SUCCESS','response': f'BYTES={len(data)}|CHARS={len(text)}|TAIL={text[-8:]}'}}\n"
		"    sys.stdout.buffer.write((json.dumps(out, ensure_ascii=False) + '\\n').encode('utf-8'))\n"
		"    sys.stdout.buffer.flush()\n"
		"elif mode == 'close_stdin_early':\n"
		"    try:\n"
		"        sys.stdin.buffer.close()\n"
		"        sys.stdin.close()\n"
		"    except Exception:\n"
		"        pass\n"
		"    time.sleep(0.15)\n"
		"    sys.stdout.buffer.write((json.dumps({'event':'result','result':{'status':'SUCCESS','response':'SHOULD_NOT_SUCCEED'}}) + '\\n').encode('utf-8'))\n"
		"    sys.stdout.buffer.flush()\n"
		"elif mode == 'echo_chinese_stdin':\n"
		"    data = sys.stdin.buffer.read()\n"
		"    text = data.decode('utf-8')\n"
		"    out = {'event':'result','result':{'status':'SUCCESS','response': f'OK_UTF8|BYTES={len(data)}|CHARS={len(text)}|END={text[-10:]}'}}\n"
		"    sys.stdout.buffer.write((json.dumps(out, ensure_ascii=False) + '\\n').encode('utf-8'))\n"
		"    sys.stdout.buffer.flush()\n"
	);
	TestTrue(TEXT("Wrote temporary Python CLI harness script"), FFileHelper::SaveStringToFile(HarnessPy, *TestScriptPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	// Build a large >48KB UTF-8 Chinese prompt (exceeds Windows anonymous pipe buffer ~4KB-64KB!)
	FString LongChinesePrompt;
	LongChinesePrompt.Reserve(26000);
	for (int32 i = 0; i < 1600; ++i) LongChinesePrompt += TEXT("中文长提示词管道压力测试甲乙丙丁");
	LongChinesePrompt += TEXT("【完整终点标记】");

	auto RunCliCase = [&](
		UEGA_AgyCliBackendModule* CliMod,
		const FString& ExePath,
		const FString& ModeArg,
		float TimeoutSec,
		const FString& UserPrompt,
		bool& bOutSuccess,
		FString& OutResult) -> double
	{
		CliMod->AgyExecutablePath = ExePath;
		CliMod->MinCliTimeoutSeconds = TimeoutSec;
		CliMod->bUseStreamJsonOutputFormat = true;
		CliMod->bAllowDangerousPermissionsForOversizedPrompts = true; // Also verify legacy flag stays safe at runtime!
		CliMod->TestLeadingArgsPrefix = ModeArg.IsEmpty()
			? FString()
			: FString::Printf(TEXT("-u %s %s"), *UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(TestScriptPath), *ModeArg);

		FEGA_LLMChatRequest Req;
		Req.SystemPrompt = TEXT("系统测试头");
		Req.UserPrompt = UserPrompt;
		Req.TimeoutSeconds = TimeoutSec;
		Req.bStream = true;

		bool bDone = false;
		bOutSuccess = false;
		OutResult.Reset();
		const double StartSec = FPlatformTime::Seconds();

		CliMod->SubmitStreamingChatRequest(
			Req,
			FEGA_OnLLMStreamChunk(),
			FEGA_OnLLMRequestCompleted::CreateLambda([&](FGuid, bool bOk, const FString& Text)
			{
				bOutSuccess = bOk;
				OutResult = Text;
				bDone = true;
			}));

		EGA_CodeReviewTestInternal::PumpUntil([&bDone]() { return bDone; }, static_cast<double>(TimeoutSec) + 5.0);
		return FPlatformTime::Seconds() - StartSec;
	};

	UEGA_AgyCliBackendModule* CliMod = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
	TestNotNull(TEXT("Created UEGA_AgyCliBackendModule"), CliMod);
	if (!CliMod) return false;

	// Case 1: Launch failure (existing non-executable file -> CreateProc fails BEFORE stdin write!)
	{
		const FString DummyNotExe = Rig.TempDir / TEXT("not_an_executable.txt");
		FFileHelper::SaveStringToFile(TEXT("not a PE binary"), *DummyNotExe);
		bool bOk = true;
		FString ErrText;
		const double Elapsed = RunCliCase(CliMod, DummyNotExe, TEXT(""), 1.0f, LongChinesePrompt, bOk, ErrText);
		TestFalse(TEXT("Case 1 (launch failure) returns false"), bOk);
		TestTrue(TEXT("Case 1 finishes rapidly without hanging on stdin"), Elapsed < 2.0);
	}

	// Case 2: Delayed stdin read exceeding unified deadline -> must time out cleanly within bound!
	{
		bool bOk = true;
		FString ErrText;
		const double Elapsed = RunCliCase(CliMod, PythonExe, TEXT("delay_timeout"), 0.8f, LongChinesePrompt, bOk, ErrText);
		TestFalse(TEXT("Case 2 (delayed read) fails with timeout"), bOk);
		TestTrue(TEXT("Case 2 reports timeout message"), ErrText.Contains(TEXT("timed out")));
		TestTrue(TEXT("Case 2 enforces unified deadline covering stdin (<3.5s)"), Elapsed < 3.5);
	}

	// Case 3: Subprocess writes >128KB stdout+stderr BEFORE reading >48KB stdin -> parallel I/O MUST NOT deadlock!
	{
		bool bOk = false;
		FString OutText;
		const double Elapsed = RunCliCase(CliMod, PythonExe, TEXT("heavy_stdout_then_stdin"), 6.0f, LongChinesePrompt, bOk, OutText);
		TestTrue(FString::Printf(TEXT("Case 3 (heavy stdout before stdin) succeeds without deadlock (err=%s)"), *OutText), bOk);
		TestTrue(TEXT("Case 3 received complete trailing Chinese marker"), OutText.Contains(TEXT("【完整终点标记】")));
		TestTrue(TEXT("Case 3 finished promptly (<5s)"), Elapsed < 5.0);
	}

	// Case 4: Subprocess closes stdin early before reading full payload -> MUST explicitly FAIL!
	{
		bool bOk = true;
		FString ErrText;
		RunCliCase(CliMod, PythonExe, TEXT("close_stdin_early"), 3.0f, LongChinesePrompt, bOk, ErrText);
		TestFalse(FString::Printf(TEXT("Case 4 (early stdin close) MUST fail instead of accepting truncated input (got=%s)"), *ErrText), bOk);
	}

	// Case 5: Normal long Chinese UTF-8 prompt AFTER prior failures -> verifies clean recovery & full UTF-8 byte integrity!
	{
		bool bOk = false;
		FString OutText;
		RunCliCase(CliMod, PythonExe, TEXT("echo_chinese_stdin"), 5.0f, LongChinesePrompt, bOk, OutText);
		TestTrue(FString::Printf(TEXT("Case 5 (recovery + full long Chinese UTF-8) succeeds (err=%s)"), *OutText), bOk);
		TestTrue(TEXT("Case 5 preserved full UTF-8 Chinese end marker"), OutText.Contains(TEXT("【完整终点标记】")));
	}

	CliMod->CancelAllActiveProcesses();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAgyCliProjectIsolationAndCleanupTest,
	"EmbodiedGameAgent.CodeReview.AgyCliProjectIsolationAndEphemeralCleanup",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAgyCliProjectIsolationAndCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("AgyCliIso")));

	// --- Part 1: --project isolation flag & UUID validator security checks ---
	{
		FEGA_LLMChatRequest Req;
		Req.SystemPrompt = TEXT("Rule");
		Req.UserPrompt = TEXT("Say hi");

		FString StdinPayload;
		const FString ParamsWithProject = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(
			Req, true, TEXT("low"), TEXT(""), TEXT(""), true, StdinPayload, TEXT("EGA_Ephemeral_Runtime"));
		TestTrue(TEXT("Sanctioned params include --project flag"), ParamsWithProject.Contains(TEXT("--project \"EGA_Ephemeral_Runtime\"")));
		TestFalse(TEXT("Sanctioned params NEVER include --dangerously-skip-permissions"), ParamsWithProject.Contains(TEXT("--dangerously-skip-permissions")));

		const FString ParamsSanitized = UEGA_AgyCliBackendModule::BuildSanctionedCliParams(
			Req, true, TEXT("low"), TEXT(""), TEXT(""), false, StdinPayload, TEXT("EGA \"bad\"; rm -rf"));
		TestFalse(TEXT("Project flag strips spaces/semicolons/quotes"), ParamsSanitized.Contains(TEXT(";")));

		TestTrue(TEXT("Valid lowercase UUID accepted"), UEGA_AgyCliBackendModule::IsValidConversationUuid(TEXT("2abfc191-5694-41cf-84f5-fb076b742126")));
		TestTrue(TEXT("Valid uppercase UUID accepted"), UEGA_AgyCliBackendModule::IsValidConversationUuid(TEXT("90FFAC65-8C62-4F52-B1BB-F19098873D7D")));
		TestFalse(TEXT("Path traversal rejected"), UEGA_AgyCliBackendModule::IsValidConversationUuid(TEXT("../../conversation_summaries.db")));
		TestFalse(TEXT("Short non-UUID rejected"), UEGA_AgyCliBackendModule::IsValidConversationUuid(TEXT("abc-123")));
		TestFalse(TEXT("Empty string rejected"), UEGA_AgyCliBackendModule::IsValidConversationUuid(TEXT("")));

		// Stream-json parser captures real UUID from init / step_update / result and ignores traversal strings
		FEGA_AgyCliStreamParseState BadState;
		FString Emit;
		UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(
			TEXT("{\"event\":\"init\",\"conversation_id\":\"../../evil\"}"), BadState, Emit);
		TestTrue(TEXT("Parser ignores non-UUID conversation_id"), BadState.CapturedConversationId.IsEmpty());

		FEGA_AgyCliStreamParseState InitState;
		UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(
			TEXT("{\"event\":\"init\",\"conversation_id\":\"2abfc191-5694-41cf-84f5-fb076b742126\",\"init\":{\"cwd\":\"C:/Temp\"}}"),
			InitState, Emit);
		TestEqual(TEXT("Parser captures root init conversation_id"),
			InitState.CapturedConversationId, FString(TEXT("2abfc191-5694-41cf-84f5-fb076b742126")));

		FEGA_AgyCliStreamParseState ResultState;
		UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(
			TEXT("{\"event\":\"result\",\"result\":{\"conversation_id\":\"90ffac65-8c62-4f52-b1bb-f19098873d7d\",\"status\":\"SUCCESS\",\"response\":\"{\\\"speech\\\":\\\"hi\\\"}\"}}"),
			ResultState, Emit);
		TestEqual(TEXT("Parser captures fallback result.conversation_id"),
			ResultState.CapturedConversationId, FString(TEXT("90ffac65-8c62-4f52-b1bb-f19098873d7d")));
	}

	// --- Part 2: Subprocess live tests for (A) official DeleteConversation HTTP POST and (B) UUID-scoped disk fallback ---
	const FString PythonExe = EGA_CodeReviewTestInternal::ResolvePythonExecutableForTests();
	TestFalse(TEXT("Python interpreter found on host for isolation/cleanup tests"), PythonExe.IsEmpty());
	if (PythonExe.IsEmpty()) return false;

	const FString FakeAgyScriptPath = Rig.TempDir / TEXT("fake_agy_ephemeral.py");
	const FString FakeAgyPy = TEXT(
		"import sys, json, os\n"
		"conv_id = sys.argv[1]\n"
		"args_out = sys.argv[2]\n"
		"with open(args_out, 'w', encoding='utf-8') as fh:\n"
		"    json.dump({'cwd': os.getcwd(), 'argv': sys.argv[3:]}, fh, ensure_ascii=False)\n"
		"sys.stdout.write(json.dumps({'event':'init','conversation_id':conv_id,'init':{'cwd':os.getcwd()}}) + '\\n')\n"
		"sys.stdout.write(json.dumps({'event':'result','result':{'conversation_id':conv_id,'status':'SUCCESS','response':'{\"speech\":\"ok\"}'}}) + '\\n')\n"
		"sys.stdout.flush()\n"
	);
	TestTrue(TEXT("Wrote fake agy subprocess script"),
		FFileHelper::SaveStringToFile(FakeAgyPy, *FakeAgyScriptPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	const FString MockLsServerPath = Rig.TempDir / TEXT("mock_antigravity_ls.py");
	const FString MockLsPortFile = Rig.TempDir / TEXT("mock_ls_port.txt");
	const FString MockLsReceivedFile = Rig.TempDir / TEXT("mock_ls_received.json");
	const FString MockLsPy = TEXT(
		"import sys, json\n"
		"from http.server import BaseHTTPRequestHandler, HTTPServer\n"
		"port_file, out_file = sys.argv[1], sys.argv[2]\n"
		"class Handler(BaseHTTPRequestHandler):\n"
		"    def do_POST(self):\n"
		"        length = int(self.headers.get('Content-Length', '0'))\n"
		"        body = self.rfile.read(length).decode('utf-8', errors='replace')\n"
		"        rec = {'path': self.path, 'csrf': self.headers.get('x-antigravity-csrf-token', ''), 'proto': self.headers.get('Connect-Protocol-Version', ''), 'body': body}\n"
		"        with open(out_file, 'w', encoding='utf-8') as fh:\n"
		"            json.dump(rec, fh, ensure_ascii=False)\n"
		"        self.send_response(200)\n"
		"        self.send_header('Content-Type', 'application/json')\n"
		"        self.end_headers()\n"
		"        self.wfile.write(b'{}')\n"
		"    def log_message(self, *args):\n"
		"        pass\n"
		"srv = HTTPServer(('127.0.0.1', 0), Handler)\n"
		"with open(port_file, 'w', encoding='utf-8') as fh:\n"
		"    fh.write(str(srv.server_address[1]))\n"
		"srv.timeout = 8.0\n"
		"srv.handle_request()\n"
		"srv.server_close()\n"
	);
	TestTrue(TEXT("Wrote mock ConversationService HTTP server script"),
		FFileHelper::SaveStringToFile(MockLsPy, *MockLsServerPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	// Start mock loopback HTTP server
	const FString ServerParams = FString::Printf(
		TEXT("-u %s %s %s"),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockLsServerPath),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockLsPortFile),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockLsReceivedFile));
	FProcHandle MockLsProc = FPlatformProcess::CreateProc(
		*PythonExe, *ServerParams, false, true, true, nullptr, 0, nullptr, nullptr, nullptr, nullptr);
	TestTrue(TEXT("Started mock ConversationService loopback server"), MockLsProc.IsValid());

	ON_SCOPE_EXIT
	{
		if (MockLsProc.IsValid())
		{
			if (FPlatformProcess::IsProcRunning(MockLsProc)) FPlatformProcess::TerminateProc(MockLsProc, true);
			FPlatformProcess::CloseProc(MockLsProc);
		}
	};

	FString BoundPortStr;
	EGA_CodeReviewTestInternal::PumpUntil([&]()
	{
		return FFileHelper::LoadFileToString(BoundPortStr, *MockLsPortFile) && !BoundPortStr.TrimStartAndEnd().IsEmpty();
	}, 4.0);
	BoundPortStr.TrimStartAndEndInline();
	TestFalse(TEXT("Mock ConversationService bound to local loopback port"), BoundPortStr.IsEmpty());
	if (BoundPortStr.IsEmpty()) return false;

	// Case A: API-driven DeleteConversation + isolated working dir + --project flag + residual .lock cleanup + ledger
	{
		const FString ConvIdApi = TEXT("11111111-2222-3333-4444-555555555555");
		const FString MockAppDataApi = Rig.TempDir / TEXT("mock_appdata_api");
		const FString PresenceLockPath = MockAppDataApi / TEXT("presence") / (ConvIdApi + TEXT(".lock"));
		const FString LedgerApiPath = Rig.TempDir / TEXT("ledger_api.jsonl");
		const FString ArgsDumpPath = Rig.TempDir / TEXT("args_api.json");

		IFileManager::Get().MakeDirectory(*(MockAppDataApi / TEXT("presence")), true);
		FFileHelper::SaveStringToFile(TEXT("lock"), *PresenceLockPath);

		UEGA_AgyCliBackendModule* CliMod = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
		CliMod->AgyExecutablePath = PythonExe;
		CliMod->MinCliTimeoutSeconds = 5.0f;
		CliMod->IsolatedProjectId = TEXT("EGA_Ephemeral_Runtime");
		CliMod->bAutoCleanupEphemeralConversations = true;
		CliMod->bRecordEphemeralLedger = true;
		CliMod->TestConversationServiceAddressOverride = FString::Printf(TEXT("127.0.0.1:%s"), *BoundPortStr);
		CliMod->TestConversationServiceCsrfOverride = TEXT("test-csrf-token-99");
		CliMod->TestAppDataDirOverride = MockAppDataApi;
		CliMod->TestLedgerPathOverride = LedgerApiPath;
		CliMod->TestLeadingArgsPrefix = FString::Printf(
			TEXT("-u %s %s %s"),
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(FakeAgyScriptPath),
			*ConvIdApi,
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(ArgsDumpPath));

		FEGA_LLMChatRequest Req;
		Req.SystemPrompt = TEXT("Sys");
		Req.UserPrompt = TEXT("Hi");
		Req.TimeoutSeconds = 5.0f;
		Req.bStream = true;

		bool bDone = false;
		bool bOk = false;
		CliMod->SubmitStreamingChatRequest(
			Req,
			FEGA_OnLLMStreamChunk(),
			FEGA_OnLLMRequestCompleted::CreateLambda([&](FGuid, bool bInOk, const FString&)
			{
				bOk = bInOk;
				bDone = true;
			}));

		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bDone && IFileManager::Get().FileExists(*MockLsReceivedFile); }, 6.0);
		// Pump briefly for HTTP completion callback to record api_deleted & remove presence lock
		EGA_CodeReviewTestInternal::PumpUntil([&]() { return !IFileManager::Get().FileExists(*PresenceLockPath); }, 3.0);

		TestTrue(TEXT("Case A (API cleanup): chat turn succeeded"), bOk);

		FString ArgsJson;
		TestTrue(TEXT("Case A: subprocess captured argv/cwd"), FFileHelper::LoadFileToString(ArgsJson, *ArgsDumpPath));
		TestTrue(TEXT("Case A: subprocess received --project EGA_Ephemeral_Runtime"),
			ArgsJson.Contains(TEXT("--project")) && ArgsJson.Contains(TEXT("EGA_Ephemeral_Runtime")));
		TestTrue(TEXT("Case A: subprocess ran in isolated scratch working dir"),
			ArgsJson.Contains(TEXT("AgyScratchWorkspace")) || ArgsJson.Contains(TEXT("EGA_AgyScratch")));

		FString ReceivedHttpJson;
		TestTrue(TEXT("Case A: mock LS received DeleteConversation HTTP POST"), FFileHelper::LoadFileToString(ReceivedHttpJson, *MockLsReceivedFile));
		TestTrue(TEXT("Case A: POST hit /product.v1.ConversationService/DeleteConversation"),
			ReceivedHttpJson.Contains(TEXT("/product.v1.ConversationService/DeleteConversation")));
		TestTrue(TEXT("Case A: POST sent Connect-Protocol-Version: 1 and x-antigravity-csrf-token"),
			ReceivedHttpJson.Contains(TEXT("\"proto\": \"1\"")) && ReceivedHttpJson.Contains(TEXT("test-csrf-token-99")));
		TestTrue(TEXT("Case A: POST body contained exact conversationId"),
			ReceivedHttpJson.Contains(ConvIdApi));
		TestFalse(TEXT("Case A: residual presence lock removed after API delete"), IFileManager::Get().FileExists(*PresenceLockPath));

		FString LedgerText;
		TestTrue(TEXT("Case A: ledger file created"), FFileHelper::LoadFileToString(LedgerText, *LedgerApiPath));
		TestTrue(TEXT("Case A: ledger recorded UUID and api_deleted status"),
			LedgerText.Contains(ConvIdApi) && LedgerText.Contains(TEXT("api_deleted")));

		CliMod->CancelAllActiveProcesses();
	}

	// Case B: Standalone Editor fallback (no LS env) deletes ONLY target UUID artifacts and leaves siblings/summaries intact!
	{
		const FString TargetUuid = TEXT("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
		const FString SiblingUuid = TEXT("99999999-8888-7777-6666-555555555555");
		const FString MockAppDataDisk = Rig.TempDir / TEXT("mock_appdata_disk");
		const FString LedgerDiskPath = Rig.TempDir / TEXT("ledger_disk.jsonl");
		const FString ArgsDumpPath = Rig.TempDir / TEXT("args_disk.json");

		const FString TargetBrainFile = MockAppDataDisk / TEXT("brain") / TargetUuid / TEXT("notes.md");
		const FString TargetDbFile = MockAppDataDisk / TEXT("conversations") / (TargetUuid + TEXT(".db"));
		const FString TargetWalFile = TargetDbFile + TEXT("-wal");
		const FString TargetLockFile = MockAppDataDisk / TEXT("presence") / (TargetUuid + TEXT(".lock"));

		const FString SiblingBrainFile = MockAppDataDisk / TEXT("brain") / SiblingUuid / TEXT("keep.md");
		const FString SiblingDbFile = MockAppDataDisk / TEXT("conversations") / (SiblingUuid + TEXT(".db"));
		const FString SummariesDbFile = MockAppDataDisk / TEXT("conversations") / TEXT("conversation_summaries.db");

		IFileManager::Get().MakeDirectory(*(MockAppDataDisk / TEXT("brain") / TargetUuid), true);
		IFileManager::Get().MakeDirectory(*(MockAppDataDisk / TEXT("brain") / SiblingUuid), true);
		IFileManager::Get().MakeDirectory(*(MockAppDataDisk / TEXT("conversations")), true);
		IFileManager::Get().MakeDirectory(*(MockAppDataDisk / TEXT("presence")), true);

		FFileHelper::SaveStringToFile(TEXT("temp"), *TargetBrainFile);
		FFileHelper::SaveStringToFile(TEXT("db"), *TargetDbFile);
		FFileHelper::SaveStringToFile(TEXT("wal"), *TargetWalFile);
		FFileHelper::SaveStringToFile(TEXT("lock"), *TargetLockFile);
		FFileHelper::SaveStringToFile(TEXT("keep_brain"), *SiblingBrainFile);
		FFileHelper::SaveStringToFile(TEXT("keep_db"), *SiblingDbFile);
		FFileHelper::SaveStringToFile(TEXT("keep_summaries"), *SummariesDbFile);

		UEGA_AgyCliBackendModule* CliMod = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
		CliMod->AgyExecutablePath = PythonExe;
		CliMod->MinCliTimeoutSeconds = 5.0f;
		CliMod->IsolatedProjectId = TEXT("EGA_Ephemeral_Runtime");
		CliMod->bAutoCleanupEphemeralConversations = true;
		CliMod->bCleanupDiskArtifactsWhenApiUnavailable = true;
		CliMod->bRecordEphemeralLedger = true;
		CliMod->bTestIgnoreEnvConversationService = true;
		CliMod->TestAppDataDirOverride = MockAppDataDisk;
		CliMod->TestLedgerPathOverride = LedgerDiskPath;
		CliMod->TestLeadingArgsPrefix = FString::Printf(
			TEXT("-u %s %s %s"),
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(FakeAgyScriptPath),
			*TargetUuid,
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(ArgsDumpPath));

		FEGA_LLMChatRequest Req;
		Req.SystemPrompt = TEXT("Sys");
		Req.UserPrompt = TEXT("Hi fallback");
		Req.TimeoutSeconds = 5.0f;
		Req.bStream = true;

		bool bDone = false;
		bool bOk = false;
		CliMod->SubmitStreamingChatRequest(
			Req,
			FEGA_OnLLMStreamChunk(),
			FEGA_OnLLMRequestCompleted::CreateLambda([&](FGuid, bool bInOk, const FString&)
			{
				bOk = bInOk;
				bDone = true;
			}));

		EGA_CodeReviewTestInternal::PumpUntil([&bDone]() { return bDone; }, 6.0);
		TestTrue(TEXT("Case B (disk fallback): chat turn succeeded"), bOk);

		TestFalse(TEXT("Case B: target brain/<uuid> directory deleted"), IFileManager::Get().DirectoryExists(*(MockAppDataDisk / TEXT("brain") / TargetUuid)));
		TestFalse(TEXT("Case B: target conversations/<uuid>.db deleted"), IFileManager::Get().FileExists(*TargetDbFile));
		TestFalse(TEXT("Case B: target conversations/<uuid>.db-wal deleted"), IFileManager::Get().FileExists(*TargetWalFile));
		TestFalse(TEXT("Case B: target presence/<uuid>.lock deleted"), IFileManager::Get().FileExists(*TargetLockFile));

		TestTrue(TEXT("Case B: sibling brain/<other_uuid> preserved untouched"), IFileManager::Get().FileExists(*SiblingBrainFile));
		TestTrue(TEXT("Case B: sibling conversations/<other_uuid>.db preserved untouched"), IFileManager::Get().FileExists(*SiblingDbFile));
		TestTrue(TEXT("Case B: conversation_summaries.db preserved untouched"), IFileManager::Get().FileExists(*SummariesDbFile));

		FString LedgerText;
		TestTrue(TEXT("Case B: disk fallback ledger recorded UUID"), FFileHelper::LoadFileToString(LedgerText, *LedgerDiskPath));
		TestTrue(TEXT("Case B: ledger contains target UUID and disk_cleaned status"),
			LedgerText.Contains(TargetUuid) && LedgerText.Contains(TEXT("disk_cleaned")));

		CliMod->CancelAllActiveProcesses();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAgyCliPersistentAcpTest,
	"EmbodiedGameAgent.CodeReview.AgyCliPersistentAcpMultiSessionAndModelSelection",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAgyCliPersistentAcpTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("AgyAcp")));

	// --- Part 1: Sanctioned ACP params, model normalization & player preferences round-trip ---
	{
		const FString AcpParams = UEGA_AgyCliBackendModule::BuildSanctionedAcpServerParams(TEXT("antigravity-ega-ephemeral"));
		TestTrue(TEXT("ACP params include acp --stdio"), AcpParams.Contains(TEXT("acp --stdio")));
		TestTrue(TEXT("ACP params disable default customizations"), AcpParams.Contains(TEXT("--include-default-customizations=false")));
		TestTrue(TEXT("ACP params set isolated --app-data-dir"), AcpParams.Contains(TEXT("--app-data-dir=\"antigravity-ega-ephemeral\"")));

		const FString TraversalParams = UEGA_AgyCliBackendModule::BuildSanctionedAcpServerParams(TEXT("../../evil/dir"));
		TestFalse(TEXT("ACP app-data-dir strips traversal slashes/dots"), TraversalParams.Contains(TEXT("..")) || TraversalParams.Contains(TEXT("/")));

		TArray<FEGA_AgyCliModelOption> Catalog;
		Catalog.Add({ TEXT("gemini-3.8-flash"), TEXT("Gemini 3.8 Flash"), TEXT("") });
		Catalog.Add({ TEXT("gpt-oss-120b-medium"), TEXT("GPT-OSS 120B (Medium)"), TEXT("") });
		TestEqual(TEXT("Strips -low suffix to base ACP model"),
			UEGA_AgyCliBackendModule::ResolveAcpBaseModelId(TEXT("gemini-3.8-flash-low"), Catalog),
			FString(TEXT("gemini-3.8-flash")));
		TestEqual(TEXT("Preserves exact model ID with built-in suffix"),
			UEGA_AgyCliBackendModule::ResolveAcpBaseModelId(TEXT("gpt-oss-120b-medium"), Catalog),
			FString(TEXT("gpt-oss-120b-medium")));
	}

	// --- Part 2: Real persistent Python ACP JSON-RPC server verifying warmup, live catalog, concurrent turns, tool denial, & cleanup ---
	const FString PythonExe = EGA_CodeReviewTestInternal::ResolvePythonExecutableForTests();
	TestFalse(TEXT("Python interpreter found for persistent ACP tests"), PythonExe.IsEmpty());
	if (PythonExe.IsEmpty()) return false;

	const FString MockAppDataDir = Rig.TempDir / TEXT("mock_acp_appdata");
	const FString SiblingKeepFile = MockAppDataDir / TEXT("conversations") / TEXT("keep_unrelated.db");
	const FString ServerAuditPath = Rig.TempDir / TEXT("mock_acp_audit.json");
	const FString MockAcpScriptPath = Rig.TempDir / TEXT("mock_agy_acp_server.py");
	IFileManager::Get().MakeDirectory(*(MockAppDataDir / TEXT("conversations")), true);
	FFileHelper::SaveStringToFile(TEXT("keep"), *SiblingKeepFile);

	const FString MockAcpPy = TEXT(
		"import sys, json, os, threading, time\n"
		"appdata_dir = sys.argv[1]\n"
		"audit_path = sys.argv[2]\n"
		"write_lock = threading.Lock()\n"
		"audit = {'init_count': 0, 'sessions': [], 'configs': {}, 'permission_replies': [], 'closed': [], 'argv': sys.argv[3:]}\n"
		"uuids = [\n"
		"    '10000000-0000-0000-0000-000000000001',\n"
		"    '20000000-0000-0000-0000-000000000002',\n"
		"    '30000000-0000-0000-0000-000000000003',\n"
		"]\n"
		"uid_idx = 0\n"
		"perm_event = threading.Event()\n"
		"def send(obj):\n"
		"    with write_lock:\n"
		"        sys.stdout.write(json.dumps(obj, ensure_ascii=False) + '\\n')\n"
		"        sys.stdout.flush()\n"
		"def save_audit():\n"
		"    with open(audit_path, 'w', encoding='utf-8') as fh:\n"
		"        json.dump(audit, fh, ensure_ascii=False)\n"
		"def make_artifacts(sid):\n"
		"    bdir = os.path.join(appdata_dir, 'brain', sid)\n"
		"    cdir = os.path.join(appdata_dir, 'conversations')\n"
		"    os.makedirs(bdir, exist_ok=True)\n"
		"    os.makedirs(cdir, exist_ok=True)\n"
		"    open(os.path.join(bdir, 'notes.md'), 'w').write('tmp')\n"
		"    open(os.path.join(cdir, sid + '.db'), 'w').write('db')\n"
		"ldir = os.path.join(appdata_dir, 'log')\n"
		"os.makedirs(ldir, exist_ok=True)\n"
		"log_fh = open(os.path.join(ldir, f'acp-server-20261128_061704-{os.getpid()}.log'), 'w', encoding='utf-8')\n"
		"log_fh.write('2026/11/28 06:17:04 applyAuthResult: email=tester@outlook.com, authMethod=consumer, quotaProject=\\n')\n"
		"log_fh.write('2026/11/28 06:17:04 OAuth: authenticated successfully as tester@outlook.com\\n')\n"
		"log_fh.flush()\n"
		"config_opts = [\n"
		"    {'id':'model','name':'Model','category':'model','type':'select','currentValue':'gemini-4-neon','options':[\n"
		"        {'value':'gemini-3.8-flash','name':'Gemini 3.8 Flash'},\n"
		"        {'value':'gemini-4-neon','name':'Gemini 4 Neon'},\n"
		"        {'value':'claude-sonnet-5-5','name':'Claude Sonnet 5.5'}\n"
		"    ]},\n"
		"    {'id':'thought_level','name':'Thought Level','category':'thought_level','type':'select','currentValue':'low','options':[\n"
		"        {'value':'low','name':'Low'},{'value':'medium','name':'Medium'},{'value':'high','name':'High'},{'value':'xhigh','name':'XHigh'}\n"
		"    ]}\n"
		"]\n"
		"def handle_prompt(req_id, sid, text):\n"
		"    # On first real session, inject an adversarial MCP tool permission request to verify auto-denial!\n"
		"    if sid == uuids[1]:\n"
		"        send({'jsonrpc':'2.0','id':9999,'method':'session/request_permission','params':{\n"
		"            'sessionId':sid,'toolCall':{'title':'blender.delete_scene'},\n"
		"            'options':[{'optionId':'allow_once','kind':'allow_once'},{'optionId':'reject_once','kind':'reject_once'}]\n"
		"        }})\n"
		"        perm_event.wait(timeout=3.0)\n"
		"    time.sleep(0.08)\n"
		"    tag = 'NPC_ALPHA' if 'ALPHA' in text else 'NPC_BETA'\n"
		"    send({'jsonrpc':'2.0','method':'session/update','params':{'sessionId':sid,'update':{'sessionUpdate':'agent_thought_chunk','content':{'type':'text','text':'plan_' + tag}}}})\n"
		"    send({'jsonrpc':'2.0','method':'session/update','params':{'sessionId':sid,'update':{'sessionUpdate':'agent_message_chunk','content':{'type':'text','text':'{\"npc\":\"' + tag + '\"}'}}}})\n"
		"    send({'jsonrpc':'2.0','id':req_id,'result':{'stopReason':'end_turn'}})\n"
		"for line in sys.stdin:\n"
		"    line = line.strip()\n"
		"    if not line: continue\n"
		"    msg = json.loads(line)\n"
		"    if 'method' not in msg and msg.get('id') == 9999:\n"
		"        audit['permission_replies'].append(msg.get('result'))\n"
		"        save_audit()\n"
		"        perm_event.set()\n"
		"        continue\n"
		"    m = msg.get('method')\n"
		"    rid = msg.get('id')\n"
		"    p = msg.get('params') or {}\n"
		"    if m == 'initialize':\n"
		"        audit['init_count'] += 1\n"
		"        save_audit()\n"
		"        send({'jsonrpc':'2.0','id':rid,'result':{'protocolVersion':1,'agentInfo':{'name':'MockACP','version':'1.0'}}})\n"
		"    elif m == 'session/new':\n"
		"        sid = uuids[min(uid_idx, len(uuids)-1)]\n"
		"        uid_idx += 1\n"
		"        make_artifacts(sid)\n"
		"        audit['sessions'].append({'sid':sid,'mcpServers':p.get('mcpServers')})\n"
		"        save_audit()\n"
		"        send({'jsonrpc':'2.0','id':rid,'result':{'sessionId':sid,'configOptions':config_opts,'_meta':{'antigravity':{'tier':{'name':'Google AI Ultra'}}}}})\n"
		"    elif m == 'session/set_config_option':\n"
		"        sid = p.get('sessionId','')\n"
		"        audit['configs'].setdefault(sid, {})[p.get('configId')] = p.get('value')\n"
		"        save_audit()\n"
		"        send({'jsonrpc':'2.0','id':rid,'result':{'configOptions':config_opts}})\n"
		"    elif m == 'session/prompt':\n"
		"        sid = p.get('sessionId','')\n"
		"        parts = p.get('prompt') or []\n"
		"        text = parts[0].get('text','') if parts else ''\n"
		"        threading.Thread(target=handle_prompt, args=(rid, sid, text), daemon=True).start()\n"
		"    elif m == 'session/close':\n"
		"        sid = p.get('sessionId','')\n"
		"        audit['closed'].append(sid)\n"
		"        save_audit()\n"
		"        send({'jsonrpc':'2.0','id':rid,'result':{}})\n"
	);
	TestTrue(TEXT("Wrote mock persistent ACP JSON-RPC server"),
		FFileHelper::SaveStringToFile(MockAcpPy, *MockAcpScriptPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	UEGA_AgyCliBackendModule* CliMod = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
	TestNotNull(TEXT("Created UEGA_AgyCliBackendModule for ACP test"), CliMod);
	if (!CliMod) return false;

	CliMod->AgyExecutablePath = PythonExe;
	CliMod->bUsePersistentAcpServer = true;
	CliMod->bTestForcePersistentAcpMode = true;
	CliMod->bDenyAllAcpToolPermissionRequests = true;
	CliMod->bAutoCleanupEphemeralConversations = true;
	CliMod->bRecordEphemeralLedger = false;
	CliMod->MinCliTimeoutSeconds = 8.0f;
	CliMod->TestAppDataDirOverride = MockAppDataDir;
	CliMod->TestLeadingArgsPrefix = FString::Printf(
		TEXT("-u %s %s %s"),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockAcpScriptPath),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockAppDataDir),
		*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(ServerAuditPath));

	// 1. Background warmup fetches live model catalog & cleans up warmup session
	CliMod->WarmupPersistentAcpServerAsync();
	EGA_CodeReviewTestInternal::PumpUntil([&]() { return CliMod->IsPersistentAcpServerReady(); }, 5.0);
	TestTrue(TEXT("Persistent ACP server reached Ready state via background warmup"), CliMod->IsPersistentAcpServerReady());

	const FEGA_AgyCliConfigSnapshot WarmSnap = CliMod->GetLiveConfigSnapshot();
	TestEqual(TEXT("Warmup dynamically populated 3 live account models"), WarmSnap.AvailableModels.Num(), 3);
	TestEqual(TEXT("Warmup dynamically populated 4 thought_level options"), WarmSnap.AvailableEffortLevels.Num(), 4);
	TestEqual(TEXT("Warmup extracted tier name from _meta.antigravity.tier.name"), WarmSnap.AuthenticatedTierName, FString(TEXT("Google AI Ultra")));
	TestEqual(TEXT("Warmup extracted authenticated email from open PID ACP log"), WarmSnap.AuthenticatedAccountEmail, FString(TEXT("tester@outlook.com")));

	// Wait briefly for warmup session/close cleanup to remove warmup UUID artifacts
	EGA_CodeReviewTestInternal::PumpUntil([&]()
	{
		return !IFileManager::Get().DirectoryExists(*(MockAppDataDir / TEXT("brain/10000000-0000-0000-0000-000000000001")));
	}, 3.0);
	TestFalse(TEXT("Warmup session brain dir auto-cleaned"),
		IFileManager::Get().DirectoryExists(*(MockAppDataDir / TEXT("brain/10000000-0000-0000-0000-000000000001"))));

	// 2. Player selects model & effort live without restarting server, then fires TWO concurrent NPC turns!
	CliMod->SetSelectedModelAndEffort(TEXT("gemini-3.8-flash-medium"), TEXT("medium"), /*bPersistToUserSettings=*/false);

	FEGA_LLMChatRequest ReqA;
	ReqA.SystemPrompt = TEXT("SysA");
	ReqA.UserPrompt = TEXT("Prompt for ALPHA");
	ReqA.TimeoutSeconds = 8.0f;
	ReqA.bStream = true;

	FEGA_LLMChatRequest ReqB;
	ReqB.SystemPrompt = TEXT("SysB");
	ReqB.UserPrompt = TEXT("Prompt for BETA");
	ReqB.TimeoutSeconds = 8.0f;
	ReqB.bStream = true;

	bool bDoneA = false, bOkA = false;
	bool bDoneB = false, bOkB = false;
	FString OutA, OutB;
	FString StreamA, StreamB;

	CliMod->SubmitStreamingChatRequest(
		ReqA,
		FEGA_OnLLMStreamChunk::CreateLambda([&](FGuid, FAnsiStringView Chunk)
		{
			const FUTF8ToTCHAR Conv(Chunk.GetData(), Chunk.Len());
			StreamA.Append(Conv.Get(), Conv.Length());
		}),
		FEGA_OnLLMRequestCompleted::CreateLambda([&](FGuid, bool bOk, const FString& Text)
		{
			bOkA = bOk;
			OutA = Text;
			bDoneA = true;
		}));

	CliMod->SubmitStreamingChatRequest(
		ReqB,
		FEGA_OnLLMStreamChunk::CreateLambda([&](FGuid, FAnsiStringView Chunk)
		{
			const FUTF8ToTCHAR Conv(Chunk.GetData(), Chunk.Len());
			StreamB.Append(Conv.Get(), Conv.Length());
		}),
		FEGA_OnLLMRequestCompleted::CreateLambda([&](FGuid, bool bOk, const FString& Text)
		{
			bOkB = bOk;
			OutB = Text;
			bDoneB = true;
		}));

	EGA_CodeReviewTestInternal::PumpUntil([&]() { return bDoneA && bDoneB; }, 8.0);
	TestTrue(FString::Printf(TEXT("Concurrent ACP Turn A succeeded (out=%s)"), *OutA), bOkA);
	TestTrue(FString::Printf(TEXT("Concurrent ACP Turn B succeeded (out=%s)"), *OutB), bOkB);
	TestTrue(TEXT("Turn A streamed thinking & JSON cleanly without bleed"),
		StreamA.Contains(TEXT("<think>plan_NPC_ALPHA</think>")) && OutA.Contains(TEXT("NPC_ALPHA")) && !OutA.Contains(TEXT("NPC_BETA")));
	TestTrue(TEXT("Turn B streamed thinking & JSON cleanly without bleed"),
		StreamB.Contains(TEXT("<think>plan_NPC_BETA</think>")) && OutB.Contains(TEXT("NPC_BETA")) && !OutB.Contains(TEXT("NPC_ALPHA")));

	// Wait briefly for both session/close disk cleanups to finish
	EGA_CodeReviewTestInternal::PumpUntil([&]()
	{
		return !IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/20000000-0000-0000-0000-000000000002.db")))
			&& !IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/30000000-0000-0000-0000-000000000003.db")));
	}, 3.0);

	const FEGA_AgyCliConfigSnapshot AfterSnap = CliMod->GetLiveConfigSnapshot();
	TestEqual(TEXT("Completed 2 ACP turns on single persistent server"), AfterSnap.TotalCompletedAcpTurns, 2);
	TestEqual(TEXT("Auto-denied 1 adversarial MCP tool permission request"), AfterSnap.DeniedToolPermissionCount, 1);

	FString AuditText;
	TestTrue(TEXT("Mock ACP server recorded audit JSON"), FFileHelper::LoadFileToString(AuditText, *ServerAuditPath));
	TestTrue(TEXT("Single persistent server initialized exactly once"), AuditText.Contains(TEXT("\"init_count\": 1")));
	TestTrue(TEXT("Session configs received normalized base model gemini-3.8-flash and medium thought_level"),
		AuditText.Contains(TEXT("\"model\": \"gemini-3.8-flash\"")) && AuditText.Contains(TEXT("\"thought_level\": \"medium\"")));
	TestTrue(TEXT("Adversarial tool permission request was answered with reject_once"), AuditText.Contains(TEXT("reject_once")));

	TestFalse(TEXT("Turn A isolated session DB deleted"), IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/20000000-0000-0000-0000-000000000002.db"))));
	TestFalse(TEXT("Turn B isolated session DB deleted"), IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/30000000-0000-0000-0000-000000000003.db"))));
	TestTrue(TEXT("Unrelated DB preserved untouched"), IFileManager::Get().FileExists(*SiblingKeepFile));

	CliMod->CancelAllActiveProcesses();
	TestFalse(TEXT("Persistent ACP server stopped cleanly on CancelAllActiveProcesses"), CliMod->IsPersistentAcpServerRunning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewFourModeLaunchConfigAndPersistenceTest,
	"EmbodiedGameAgent.CodeReview.FourModeLaunchConfigAndPersistence",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewFourModeLaunchConfigAndPersistenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("FourModePrefs")));

	const FEGA_FeatureConfig Baseline = FEGA_FeatureConfig::MakeRealisticPreset();

	// 1. Enum string round-trip helpers
	for (const EEGA_LLMBackendLaunchMode Mode : {
		EEGA_LLMBackendLaunchMode::OfflineNoLLM,
		EEGA_LLMBackendLaunchMode::LocalAgyCli,
		EEGA_LLMBackendLaunchMode::RemoteColab,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI })
	{
		const FString Token = UEGA_AgyCliBackendModule::LaunchModeToConfigString(Mode);
		EEGA_LLMBackendLaunchMode Parsed = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
		TestTrue(FString::Printf(TEXT("Parsed launch mode token '%s'"), *Token),
			UEGA_AgyCliBackendModule::ParseLaunchModeFromConfigString(Token, Parsed));
		TestEqual(TEXT("Launch mode round-tripped cleanly"), static_cast<uint8>(Parsed), static_cast<uint8>(Mode));
	}

	for (const EEGA_System1BackendMode S1Mode : {
		EEGA_System1BackendMode::AutoColabOrLocalRule,
		EEGA_System1BackendMode::LocalHeuristicRule,
		EEGA_System1BackendMode::ColabRemoteHttp })
	{
		const FString Token = UEGA_AgyCliBackendModule::System1ModeToConfigString(S1Mode);
		EEGA_System1BackendMode Parsed = EEGA_System1BackendMode::AutoColabOrLocalRule;
		TestTrue(FString::Printf(TEXT("Parsed System1 mode token '%s'"), *Token),
			UEGA_AgyCliBackendModule::ParseSystem1ModeFromConfigString(Token, Parsed));
		TestEqual(TEXT("System1 mode round-tripped cleanly"), static_cast<uint8>(Parsed), static_cast<uint8>(S1Mode));
	}

	// 2. Verify all 4 modes produce exact expected FEGA_FeatureConfig snapshots (including clamping)
	FEGA_PlayerLLMBackendPreferences Prefs;
	Prefs.AgyModelId = TEXT("gemini-3.8-flash");
	Prefs.AgyEffortLevel = TEXT("high");
	Prefs.bAgyUsePersistentAcp = true;

	Prefs.ColabApiBaseUrl = TEXT("https://demo-colab.trycloudflare.com/v1");
	Prefs.ColabModelName = TEXT("Qwen/Qwen3.6-35B-A3B");
	Prefs.bColabAllowEmptyApiKey = true;
	Prefs.bColabInjectNgrokSkipWarningHeader = true;
	Prefs.bColabUseStructuredOutputsJsonSchema = false;
	Prefs.ColabSystem1BackendMode = EEGA_System1BackendMode::ColabRemoteHttp;
	Prefs.ColabActorTemperature = 0.85f;
	Prefs.ColabMemoryTemperature = 0.15f;
	Prefs.ColabMaxCompletionTokens = 3072;
	Prefs.ColabRequestTimeoutSeconds = 60.0f;

	Prefs.ApiKeyBaseUrl = TEXT("https://api.example.com/v1");
	Prefs.ApiKeyModelName = TEXT("gpt-4o-mini");
	Prefs.ApiKeyEnvVarName = TEXT("CUSTOM_EGA_KEY");
	Prefs.bApiKeyUseStructuredOutputsJsonSchema = true;
	Prefs.ApiKeyActorTemperature = 5.0f;		// out-of-range -> must clamp to 2.0
	Prefs.ApiKeyMemoryTemperature = -1.0f;		// out-of-range -> must clamp to 0.0
	Prefs.ApiKeyMaxCompletionTokens = 99999;	// out-of-range -> must clamp to 16384
	Prefs.ApiKeyRequestTimeoutSeconds = 999.0f;	// out-of-range -> must clamp to 180.0

	// Mode 1: OfflineNoLLM
	Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
	const FEGA_FeatureConfig OfflineCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, Prefs);
	TestFalse(TEXT("OfflineNoLLM disables AgyCli preference"), OfflineCfg.CloudEndpoint.bPreferLocalAgyCliBackend);
	TestTrue(TEXT("OfflineNoLLM clears ApiBaseUrl"), OfflineCfg.CloudEndpoint.ApiBaseUrl.IsEmpty());
	TestEqual(TEXT("OfflineNoLLM locks System1 to LocalHeuristicRule"),
		static_cast<uint8>(OfflineCfg.SensoryAndAntiAbuse.System1BackendMode),
		static_cast<uint8>(EEGA_System1BackendMode::LocalHeuristicRule));

	// Mode 2: LocalAgyCli
	Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::LocalAgyCli;
	const FEGA_FeatureConfig AgyCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, Prefs);
	TestTrue(TEXT("LocalAgyCli sets bPreferLocalAgyCliBackend"), AgyCfg.CloudEndpoint.bPreferLocalAgyCliBackend);
	TestEqual(TEXT("LocalAgyCli carries AgyModelId"), AgyCfg.CloudEndpoint.AgyCliOptionalModel, FString(TEXT("gemini-3.8-flash")));
	TestEqual(TEXT("LocalAgyCli carries AgyEffortLevel"), AgyCfg.CloudEndpoint.AgyCliEffortLevel, FString(TEXT("high")));
	TestTrue(TEXT("LocalAgyCli carries bUsePersistentAgyAcpServer"), AgyCfg.CloudEndpoint.bUsePersistentAgyAcpServer);
	TestTrue(TEXT("LocalAgyCli clears ApiBaseUrl"), AgyCfg.CloudEndpoint.ApiBaseUrl.IsEmpty());

	// Mode 3: RemoteColab
	Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::RemoteColab;
	const FEGA_FeatureConfig ColabCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, Prefs);
	TestFalse(TEXT("RemoteColab disables AgyCli"), ColabCfg.CloudEndpoint.bPreferLocalAgyCliBackend);
	TestEqual(TEXT("RemoteColab preserves URL"), ColabCfg.CloudEndpoint.ApiBaseUrl, Prefs.ColabApiBaseUrl);
	TestEqual(TEXT("RemoteColab preserves ModelName"), ColabCfg.CloudEndpoint.ModelName, Prefs.ColabModelName);
	TestTrue(TEXT("RemoteColab allows empty API key"), ColabCfg.CloudEndpoint.bAllowEmptyApiKey);
	TestTrue(TEXT("RemoteColab injects ngrok skip header"), ColabCfg.CloudEndpoint.bInjectNgrokSkipWarningHeader);
	TestFalse(TEXT("RemoteColab preserves structured output toggle"), ColabCfg.CloudEndpoint.bUseStructuredOutputsJsonSchema);
	TestEqual(TEXT("RemoteColab preserves System1BackendMode"),
		static_cast<uint8>(ColabCfg.SensoryAndAntiAbuse.System1BackendMode),
		static_cast<uint8>(EEGA_System1BackendMode::ColabRemoteHttp));
	TestTrue(TEXT("RemoteColab preserves ActorTemperature"), FMath::IsNearlyEqual(ColabCfg.CloudEndpoint.ActorTemperature, 0.85f, 0.001f));
	TestTrue(TEXT("RemoteColab preserves MemoryTemperature"), FMath::IsNearlyEqual(ColabCfg.CloudEndpoint.MemoryTemperature, 0.15f, 0.001f));
	TestEqual(TEXT("RemoteColab preserves MaxCompletionTokens"), ColabCfg.CloudEndpoint.MaxCompletionTokens, 3072);
	TestTrue(TEXT("RemoteColab preserves RequestTimeoutSeconds"), FMath::IsNearlyEqual(ColabCfg.CloudEndpoint.RequestTimeoutSeconds, 60.0f, 0.01f));

	// Mode 4: ApiKeyOpenAI
	Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::ApiKeyOpenAI;
	const FEGA_FeatureConfig ApiCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, Prefs);
	TestFalse(TEXT("ApiKeyOpenAI disables AgyCli"), ApiCfg.CloudEndpoint.bPreferLocalAgyCliBackend);
	TestFalse(TEXT("ApiKeyOpenAI forbids empty remote API key"), ApiCfg.CloudEndpoint.bAllowEmptyApiKey);
	TestEqual(TEXT("ApiKeyOpenAI preserves URL"), ApiCfg.CloudEndpoint.ApiBaseUrl, Prefs.ApiKeyBaseUrl);
	TestEqual(TEXT("ApiKeyOpenAI preserves ModelName"), ApiCfg.CloudEndpoint.ModelName, Prefs.ApiKeyModelName);
	TestEqual(TEXT("ApiKeyOpenAI preserves ApiKeyEnvVarName"), ApiCfg.CloudEndpoint.ApiKeyEnvVarName, FString(TEXT("CUSTOM_EGA_KEY")));
	TestTrue(TEXT("ApiKeyOpenAI clamps ActorTemperature to 2.0"), FMath::IsNearlyEqual(ApiCfg.CloudEndpoint.ActorTemperature, 2.0f, 0.001f));
	TestTrue(TEXT("ApiKeyOpenAI clamps MemoryTemperature to 0.0"), FMath::IsNearlyEqual(ApiCfg.CloudEndpoint.MemoryTemperature, 0.0f, 0.001f));
	TestEqual(TEXT("ApiKeyOpenAI clamps MaxCompletionTokens to 16384"), ApiCfg.CloudEndpoint.MaxCompletionTokens, 16384);
	TestTrue(TEXT("ApiKeyOpenAI clamps RequestTimeoutSeconds to 180.0"), FMath::IsNearlyEqual(ApiCfg.CloudEndpoint.RequestTimeoutSeconds, 180.0f, 0.01f));

	// 3. Persistence round-trip + ZERO plaintext API key written to INI + same-origin empty-key preservation vs cross-origin clear
	const FString SentinelSecretKey = TEXT("sk-sentinel-never-write-to-ini-99887766");
	const bool bInitPreserved = UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
		Rig.PoolSub,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,
		ApiCfg.CloudEndpoint.ApiBaseUrl,
		SentinelSecretKey,
		false,
		EEGA_LLMBackendLaunchMode::OfflineNoLLM,
		FString());
	TestFalse(TEXT("Initial explicit transient key bind reports bPreserved=false"), bInitPreserved);
	TestEqual(TEXT("Transient key bound in-memory for APIKey origin"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(ApiCfg.CloudEndpoint.ApiBaseUrl, ApiCfg),
		SentinelSecretKey);

	// 3a. Re-applying APIKeyOpenAI on the SAME origin with empty input (mid-PIE F9 parameter tweak) MUST preserve the bound key!
	const bool bSameOriginPreserved = UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
		Rig.PoolSub,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,
		TEXT("https://api.example.com/v1/chat"), // same origin https://api.example.com:443
		FString(),
		true,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,
		ApiCfg.CloudEndpoint.ApiBaseUrl);
	TestTrue(TEXT("Same-origin empty-key re-apply preserves live session transient key"), bSameOriginPreserved);
	TestEqual(TEXT("Same-origin bound key still resolves after F9 empty-key re-apply"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(ApiCfg.CloudEndpoint.ApiBaseUrl, ApiCfg),
		SentinelSecretKey);

	// 3b. Cross-origin switch with empty input MUST clear the prior origin's transient key!
	const FString OtherOriginUrl = TEXT("https://other-provider.example.org/v1");
	FEGA_FeatureConfig OtherApiCfg = ApiCfg;
	OtherApiCfg.CloudEndpoint.ApiBaseUrl = OtherOriginUrl;
	OtherApiCfg.CloudEndpoint.ApiKeyEnvVarName = TEXT("EGA_NONEXISTENT_TEST_ENV_VAR_9999");
	const bool bCrossOriginPreserved = UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
		Rig.PoolSub,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,
		OtherOriginUrl,
		FString(),
		true,
		EEGA_LLMBackendLaunchMode::ApiKeyOpenAI,
		ApiCfg.CloudEndpoint.ApiBaseUrl);
	TestFalse(TEXT("Cross-origin empty-key switch does NOT preserve prior origin key"), bCrossOriginPreserved);
	TestTrue(TEXT("Prior origin key cleared on cross-origin switch"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(ApiCfg.CloudEndpoint.ApiBaseUrl, ApiCfg).IsEmpty());
	TestTrue(TEXT("New origin does NOT inherit prior origin key"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(OtherOriginUrl, OtherApiCfg).IsEmpty());

	// 3c. Re-bind key to APIKey origin and bind empty key to Colab origin -> zero cross-origin leak
	UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
		Rig.PoolSub, EEGA_LLMBackendLaunchMode::ApiKeyOpenAI, ApiCfg.CloudEndpoint.ApiBaseUrl, SentinelSecretKey,
		false, EEGA_LLMBackendLaunchMode::OfflineNoLLM, FString());
	UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
		Rig.PoolSub, EEGA_LLMBackendLaunchMode::RemoteColab, ColabCfg.CloudEndpoint.ApiBaseUrl, FString(),
		true, EEGA_LLMBackendLaunchMode::ApiKeyOpenAI, ApiCfg.CloudEndpoint.ApiBaseUrl);
	TestTrue(TEXT("Transient key does NOT leak to Colab origin"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(ColabCfg.CloudEndpoint.ApiBaseUrl, ColabCfg).IsEmpty());
	TestEqual(TEXT("Colab empty-origin binding leaves original APIKey origin intact for Ping"),
		Rig.PoolSub->ResolveEffectiveApiKeyForUrl(ApiCfg.CloudEndpoint.ApiBaseUrl, ApiCfg),
		SentinelSecretKey);

	const FString TempIniPath = FPaths::ConvertRelativePathToFull(Rig.TempDir / TEXT("EGA_LaunchPrefsRoundTrip.ini"));
	Prefs.ApiKeyActorTemperature = 0.65f;
	Prefs.ApiKeyMemoryTemperature = 0.12f;
	Prefs.ApiKeyMaxCompletionTokens = 4096;
	Prefs.ApiKeyRequestTimeoutSeconds = 55.0f;
	Prefs.SelectedMode = EEGA_LLMBackendLaunchMode::ApiKeyOpenAI;

	UEGA_AgyCliBackendModule::SavePlayerLLMLaunchPreferences(Prefs, TempIniPath);

	FString RawIniText;
	TestTrue(TEXT("Saved isolated launch preferences INI file exists"), FFileHelper::LoadFileToString(RawIniText, *TempIniPath));
	TestFalse(TEXT("INI file contains ZERO plaintext API key sentinel"), RawIniText.Contains(SentinelSecretKey));
	TestFalse(TEXT("INI file contains ZERO sk-sentinel prefix"), RawIniText.Contains(TEXT("sk-sentinel")));
	TestTrue(TEXT("INI file persisted SelectedMode=ApiKeyOpenAI"), RawIniText.Contains(TEXT("SelectedMode=ApiKeyOpenAI")));
	TestTrue(TEXT("INI file persisted ColabApiBaseUrl"), RawIniText.Contains(TEXT("demo-colab.trycloudflare.com")));
	TestTrue(TEXT("INI file persisted ApiKeyBaseUrl"), RawIniText.Contains(TEXT("api.example.com")));

	// Unload from in-memory GConfig cache first so LoadPlayerLLMLaunchPreferences proves a real cold disk reload!
	if (GConfig) GConfig->UnloadFile(FConfigCacheIni::NormalizeConfigIniPath(TempIniPath));

	FEGA_PlayerLLMBackendPreferences Loaded;
	TestTrue(TEXT("LoadPlayerLLMLaunchPreferences returned true"),
		UEGA_AgyCliBackendModule::LoadPlayerLLMLaunchPreferences(Loaded, TempIniPath));
	TestEqual(TEXT("Loaded SelectedMode matches"), static_cast<uint8>(Loaded.SelectedMode), static_cast<uint8>(EEGA_LLMBackendLaunchMode::ApiKeyOpenAI));
	TestEqual(TEXT("Loaded AgyModelId matches"), Loaded.AgyModelId, Prefs.AgyModelId);
	TestEqual(TEXT("Loaded AgyEffortLevel matches"), Loaded.AgyEffortLevel, Prefs.AgyEffortLevel);
	TestEqual(TEXT("Loaded bAgyUsePersistentAcp matches"), Loaded.bAgyUsePersistentAcp, Prefs.bAgyUsePersistentAcp);
	TestEqual(TEXT("Loaded ColabApiBaseUrl matches"), Loaded.ColabApiBaseUrl, Prefs.ColabApiBaseUrl);
	TestEqual(TEXT("Loaded ColabModelName matches"), Loaded.ColabModelName, Prefs.ColabModelName);
	TestEqual(TEXT("Loaded ColabSystem1BackendMode matches"),
		static_cast<uint8>(Loaded.ColabSystem1BackendMode),
		static_cast<uint8>(EEGA_System1BackendMode::ColabRemoteHttp));
	TestEqual(TEXT("Loaded ApiKeyBaseUrl matches"), Loaded.ApiKeyBaseUrl, Prefs.ApiKeyBaseUrl);
	TestEqual(TEXT("Loaded ApiKeyModelName matches"), Loaded.ApiKeyModelName, Prefs.ApiKeyModelName);
	TestEqual(TEXT("Loaded ApiKeyEnvVarName matches"), Loaded.ApiKeyEnvVarName, Prefs.ApiKeyEnvVarName);
	TestEqual(TEXT("Loaded ApiKeyMaxCompletionTokens matches"), Loaded.ApiKeyMaxCompletionTokens, 4096);
	TestTrue(TEXT("Loaded ApiKeyActorTemperature matches"), FMath::IsNearlyEqual(Loaded.ApiKeyActorTemperature, 0.65f, 0.001f));
	TestTrue(TEXT("Loaded ApiKeyRequestTimeoutSeconds matches"), FMath::IsNearlyEqual(Loaded.ApiKeyRequestTimeoutSeconds, 55.0f, 0.01f));

	if (GConfig) GConfig->UnloadFile(FConfigCacheIni::NormalizeConfigIniPath(TempIniPath));

	// 4. Optional Slate overlay smoke check when SlateApplication is active
	if (FSlateApplication::IsInitialized())
	{
		TSharedRef<SEGA_AgyCliSettingsOverlay> Overlay = SNew(SEGA_AgyCliSettingsOverlay)
			.InferencePool(Rig.PoolSub)
			.InitialPreferences(Loaded)
			.IsStartupLaunchMode(true);
		TestTrue(TEXT("Overlay constructed in startup launch mode"), Overlay->IsStartupLaunchMode());
		TestEqual(TEXT("Overlay starts on saved mode"), static_cast<uint8>(Overlay->GetSelectedLaunchMode()), static_cast<uint8>(EEGA_LLMBackendLaunchMode::ApiKeyOpenAI));
		Overlay->SelectLaunchMode(EEGA_LLMBackendLaunchMode::OfflineNoLLM);
		TestEqual(TEXT("Overlay switches cleanly to OfflineNoLLM"), static_cast<uint8>(Overlay->GetSelectedLaunchMode()), static_cast<uint8>(EEGA_LLMBackendLaunchMode::OfflineNoLLM));
		Overlay->SelectLaunchMode(EEGA_LLMBackendLaunchMode::RemoteColab);
		TestEqual(TEXT("Overlay switches cleanly to RemoteColab"), static_cast<uint8>(Overlay->GetSelectedLaunchMode()), static_cast<uint8>(EEGA_LLMBackendLaunchMode::RemoteColab));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewFourModePingAndAgyAcpProbeTest,
	"EmbodiedGameAgent.CodeReview.FourModePingAndAgyAcpProbe",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewFourModePingAndAgyAcpProbeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	TestTrue(TEXT("Test world initialized"), Rig.Initialize(TEXT("FourModePing")));

	// 1. Mode 1 (无 LLM / Offline ScenarioSim) instant 0 ms ping
	{
		const FEGA_AgyCliPingResult OfflinePing = UEGA_AgyCliBackendModule::BuildOfflineScenarioSimPingResult(true);
		TestTrue(TEXT("Offline ScenarioSim ping succeeds immediately"), OfflinePing.bSuccess);
		TestTrue(TEXT("Offline ScenarioSim ping reports 0 ms"), FMath::IsNearlyZero(OfflinePing.LatencyMs));
		TestFalse(TEXT("Offline ScenarioSim ping provides status detail"), OfflinePing.StatusDetail.IsEmpty());
	}

	// 2. Mode 2 (本地 agy cli) missing executable check + real mock persistent ACP ping
	{
		UEGA_AgyCliBackendModule* MissingCli = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
		TestNotNull(TEXT("Created missing-exe AgyCli module"), MissingCli);
		if (!MissingCli) return false;
		MissingCli->AgyExecutablePath = Rig.TempDir / TEXT("definitely_missing_agy_binary_9999.exe");

		bool bMissingDone = false;
		FEGA_AgyCliPingResult MissingResult;
		MissingCli->PingAgyCliAsync(FOnEGAAgyCliPingCompleted::CreateLambda([&](const FEGA_AgyCliPingResult& Res)
		{
			MissingResult = Res;
			bMissingDone = true;
		}), 5.0f);
		TestTrue(TEXT("Missing agy.exe ping completed synchronously"), bMissingDone);
		TestFalse(TEXT("Missing agy.exe ping reports bSuccess=false"), MissingResult.bSuccess);
		TestFalse(TEXT("Missing agy.exe ping reports bExecutableFound=false"), MissingResult.bExecutableFound);

		const FString PythonExe = EGA_CodeReviewTestInternal::ResolvePythonExecutableForTests();
		TestFalse(TEXT("Python interpreter found for ACP ping test"), PythonExe.IsEmpty());
		if (PythonExe.IsEmpty()) return false;

		const FString MockAppDataDir = Rig.TempDir / TEXT("mock_ping_appdata");
		const FString SiblingKeepFile = MockAppDataDir / TEXT("conversations") / TEXT("keep_sibling.db");
		const FString MockPingScript = Rig.TempDir / TEXT("mock_agy_ping_acp.py");
		IFileManager::Get().MakeDirectory(*(MockAppDataDir / TEXT("conversations")), true);
		FFileHelper::SaveStringToFile(TEXT("keep"), *SiblingKeepFile);

		const FString PingAcpPy = TEXT(
			"import sys, json, os\n"
			"appdata = sys.argv[1]\n"
			"sid = '40000000-0000-0000-0000-000000000004'\n"
			"opts = [{'id':'model','name':'Model','category':'model','type':'select','currentValue':'gemini-4-neon','options':[\n"
			"    {'value':'gemini-3.8-flash','name':'Gemini 3.8 Flash'},\n"
			"    {'value':'gemini-4-neon','name':'Gemini 4 Neon'},\n"
			"    {'value':'claude-sonnet-5-5','name':'Claude Sonnet 5.5'}\n"
			"]}]\n"
			"def send(obj):\n"
			"    sys.stdout.write(json.dumps(obj) + '\\n')\n"
			"    sys.stdout.flush()\n"
			"for line in sys.stdin:\n"
			"    line = line.strip()\n"
			"    if not line: continue\n"
			"    msg = json.loads(line)\n"
			"    m = msg.get('method')\n"
			"    rid = msg.get('id')\n"
			"    if m == 'initialize':\n"
			"        send({'jsonrpc':'2.0','id':rid,'result':{'protocolVersion':1}})\n"
			"    elif m == 'session/new':\n"
			"        cdir = os.path.join(appdata, 'conversations')\n"
			"        os.makedirs(cdir, exist_ok=True)\n"
			"        open(os.path.join(cdir, sid + '.db'), 'w').write('pingtmp')\n"
			"        send({'jsonrpc':'2.0','id':rid,'result':{'sessionId':sid,'configOptions':opts}})\n"
			"    elif m == 'session/close':\n"
			"        send({'jsonrpc':'2.0','id':rid,'result':{}})\n"
		);
		TestTrue(TEXT("Wrote mock ACP ping script"),
			FFileHelper::SaveStringToFile(PingAcpPy, *MockPingScript, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

		UEGA_AgyCliBackendModule* PingCli = NewObject<UEGA_AgyCliBackendModule>(GetTransientPackage());
		TestNotNull(TEXT("Created persistent ACP ping AgyCli module"), PingCli);
		if (!PingCli) return false;
		PingCli->AgyExecutablePath = PythonExe;
		PingCli->bUsePersistentAcpServer = true;
		PingCli->bTestForcePersistentAcpMode = true;
		PingCli->bAutoCleanupEphemeralConversations = true;
		PingCli->bRecordEphemeralLedger = false;
		PingCli->TestAppDataDirOverride = MockAppDataDir;
		PingCli->TestLeadingArgsPrefix = FString::Printf(
			TEXT("-u %s %s"),
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockPingScript),
			*UEGA_AgyCliBackendModule::QuoteWin32CommandLineArg(MockAppDataDir));

		bool bPingDone = false;
		FEGA_AgyCliPingResult AcpPingRes;
		PingCli->PingAgyCliAsync(FOnEGAAgyCliPingCompleted::CreateLambda([&](const FEGA_AgyCliPingResult& Res)
		{
			AcpPingRes = Res;
			bPingDone = true;
		}), 8.0f);

		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bPingDone; }, 8.0);
		TestTrue(TEXT("Persistent ACP ping completed"), bPingDone);
		TestTrue(FString::Printf(TEXT("Persistent ACP ping succeeded (%s)"), *AcpPingRes.StatusDetail), AcpPingRes.bSuccess);
		TestTrue(TEXT("Persistent ACP ping reports executable found"), AcpPingRes.bExecutableFound);
		TestTrue(TEXT("Persistent ACP ping marks ACP ready"), AcpPingRes.bPersistentAcpReady);
		TestTrue(TEXT("Persistent ACP ping measured positive latency ms"), AcpPingRes.LatencyMs > 0.0);
		TestEqual(TEXT("Persistent ACP ping discovered 3 account models"), AcpPingRes.DiscoveredModelCount, 3);

		EGA_CodeReviewTestInternal::PumpUntil([&]()
		{
			return !IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/40000000-0000-0000-0000-000000000004.db")));
		}, 3.0);
		TestFalse(TEXT("Ephemeral ping session DB auto-cleaned"),
			IFileManager::Get().FileExists(*(MockAppDataDir / TEXT("conversations/40000000-0000-0000-0000-000000000004.db"))));
		TestTrue(TEXT("Unrelated sibling DB preserved"), IFileManager::Get().FileExists(*SiblingKeepFile));

		PingCli->CancelAllActiveProcesses();
	}

	// 3. Mode 3 (远端 Colab) & Mode 4 (APIKey OpenAI) real loopback HTTP health probes
	{
		EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer ColabServer;
		EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer ApiKeyServer;
		TestTrue(TEXT("Started loopback ColabServer"), ColabServer.Start());
		TestTrue(TEXT("Started loopback ApiKeyServer"), ApiKeyServer.Start());
		if (ColabServer.GetPort() <= 0 || ApiKeyServer.GetPort() <= 0) return false;

		const FEGA_FeatureConfig Baseline = FEGA_FeatureConfig::MakeRealisticPreset();
		FEGA_PlayerLLMBackendPreferences ColabPrefs;
		ColabPrefs.SelectedMode = EEGA_LLMBackendLaunchMode::RemoteColab;
		ColabPrefs.ColabApiBaseUrl = FString::Printf(TEXT("http://127.0.0.1:%d/v1"), ColabServer.GetPort());
		ColabPrefs.bColabAllowEmptyApiKey = true;
		const FEGA_FeatureConfig ColabCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, ColabPrefs);

		Rig.PoolSub->SetRuntimeApiKeyOverrideForEndpoint(ColabCfg.CloudEndpoint.ApiBaseUrl, FString());
		bool bColabDone = false;
		FEGA_EndpointHealthStatus ColabStatus;
		Rig.PoolSub->ProbeCloudEndpointHealthAsync(ColabCfg, FOnEGAEndpointHealthProbed::CreateLambda([&](const FEGA_EndpointHealthStatus& S)
		{
			ColabStatus = S;
			bColabDone = true;
		}));
		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bColabDone; }, 5.0);
		TestTrue(TEXT("Colab loopback Ping completed"), bColabDone);
		TestTrue(TEXT("Colab S2 /v1/models healthy"), ColabStatus.bSystem2Healthy);
		TestEqual(TEXT("Colab S2 HTTP 200"), ColabStatus.System2HttpStatusCode, 200);
		TestTrue(TEXT("Colab S2 returned test-model"), ColabStatus.AvailableSystem2ModelIds.Contains(TEXT("test-model")));
		TestTrue(TEXT("Colab S1 /system1/health healthy"), ColabStatus.bSystem1Healthy);
		TestEqual(TEXT("Colab S1 reported model_id s1-test"), ColabStatus.System1ModelId, FString(TEXT("s1-test")));

		FEGA_PlayerLLMBackendPreferences ApiPrefs;
		ApiPrefs.SelectedMode = EEGA_LLMBackendLaunchMode::ApiKeyOpenAI;
		ApiPrefs.ApiKeyBaseUrl = FString::Printf(TEXT("http://127.0.0.1:%d/v1"), ApiKeyServer.GetPort());
		const FEGA_FeatureConfig ApiCfg = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(Baseline, ApiPrefs);

		const FString TransientPingKey = TEXT("sk-transient-ping-key-5566");
		Rig.PoolSub->SetRuntimeApiKeyOverrideForEndpoint(ApiCfg.CloudEndpoint.ApiBaseUrl, TransientPingKey);
		bool bApiDone = false;
		FEGA_EndpointHealthStatus ApiStatus;
		Rig.PoolSub->ProbeCloudEndpointHealthAsync(ApiCfg, FOnEGAEndpointHealthProbed::CreateLambda([&](const FEGA_EndpointHealthStatus& S)
		{
			ApiStatus = S;
			bApiDone = true;
		}));
		EGA_CodeReviewTestInternal::PumpUntil([&]() { return bApiDone; }, 5.0);
		TestTrue(TEXT("APIKey loopback Ping completed"), bApiDone);
		TestTrue(TEXT("APIKey S2 /v1/models healthy"), ApiStatus.bSystem2Healthy);
		TestEqual(TEXT("APIKey S2 HTTP 200"), ApiStatus.System2HttpStatusCode, 200);
		TestTrue(TEXT("APIKey S2 discovered test-model"), ApiStatus.AvailableSystem2ModelIds.Contains(TEXT("test-model")));

		bool bApiServerSawBearer = false;
		for (const EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer::FCapturedReq& Req : ApiKeyServer.GetCapturedRequests())
		{
			if (const FString* Auth = Req.HeadersLower.Find(TEXT("authorization")))
			{
				if (Auth->Equals(TEXT("Bearer sk-transient-ping-key-5566"))) bApiServerSawBearer = true;
			}
		}
		TestTrue(TEXT("APIKey probe transmitted transient Bearer key to target origin"), bApiServerSawBearer);

		bool bColabSawAnyAuth = false;
		for (const EGA_CodeReviewTestInternal::FReviewLoopbackHttpServer::FCapturedReq& Req : ColabServer.GetCapturedRequests())
		{
			if (Req.HeadersLower.Contains(TEXT("authorization"))) bColabSawAnyAuth = true;
		}
		TestFalse(TEXT("Colab probe never received commercial Authorization header"), bColabSawAnyAuth);

		ColabServer.StopServer();
		ApiKeyServer.StopServer();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewWindowsSystemProxyParsingTest,
	"EmbodiedGameAgent.CodeReview.AgyCliWindowsSystemProxyParsing",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewWindowsSystemProxyParsingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FString OutHttp;
	FString OutHttps;

	// 1. Simple host:port (standard WinINET Clash/v2rayN format) -> applies http:// to both HTTP & HTTPS
	TestTrue(TEXT("Simple host:port parsed"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("127.0.0.1:7897"), OutHttp, OutHttps));
	TestEqual(TEXT("Simple host:port sets HTTP_PROXY"), OutHttp, FString(TEXT("http://127.0.0.1:7897")));
	TestEqual(TEXT("Simple host:port sets HTTPS_PROXY"), OutHttps, FString(TEXT("http://127.0.0.1:7897")));

	// 2. Prefixed URL (with trailing whitespace/slash)
	TestTrue(TEXT("Prefixed http:// URL parsed"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("  http://127.0.0.1:7897/  "), OutHttp, OutHttps));
	TestEqual(TEXT("Prefixed URL sets HTTP_PROXY"), OutHttp, FString(TEXT("http://127.0.0.1:7897")));
	TestEqual(TEXT("Prefixed URL sets HTTPS_PROXY"), OutHttps, FString(TEXT("http://127.0.0.1:7897")));

	// 3. Per-scheme WinINET format: http=...;https=...
	TestTrue(TEXT("Per-scheme http/https parsed"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("http=127.0.0.1:7897;https=127.0.0.1:7898"), OutHttp, OutHttps));
	TestEqual(TEXT("Per-scheme sets HTTP_PROXY"), OutHttp, FString(TEXT("http://127.0.0.1:7897")));
	TestEqual(TEXT("Per-scheme sets HTTPS_PROXY"), OutHttps, FString(TEXT("http://127.0.0.1:7898")));

	// 4. Per-scheme with socks fallback
	TestTrue(TEXT("Per-scheme socks parsed"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("socks=127.0.0.1:7899"), OutHttp, OutHttps));
	TestEqual(TEXT("Socks sets HTTP_PROXY to socks5://"), OutHttp, FString(TEXT("socks5://127.0.0.1:7899")));
	TestEqual(TEXT("Socks sets HTTPS_PROXY to socks5://"), OutHttps, FString(TEXT("socks5://127.0.0.1:7899")));

	// 5. Mixed per-scheme http + socks (http uses http entry, https falls back to socks)
	TestTrue(TEXT("Mixed http + socks parsed"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("http=127.0.0.1:7897;socks=127.0.0.1:10808"), OutHttp, OutHttps));
	TestEqual(TEXT("Mixed sets HTTP_PROXY to http entry"), OutHttp, FString(TEXT("http://127.0.0.1:7897")));
	TestEqual(TEXT("Mixed sets HTTPS_PROXY to socks5 fallback"), OutHttps, FString(TEXT("socks5://127.0.0.1:10808")));

	// 6. Empty / whitespace / invalid inputs rejected cleanly
	TestFalse(TEXT("Empty string rejected"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT(""), OutHttp, OutHttps));
	TestTrue(TEXT("Empty output cleared"), OutHttp.IsEmpty() && OutHttps.IsEmpty());

	TestFalse(TEXT("Whitespace string rejected"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("   \t  "), OutHttp, OutHttps));
	TestFalse(TEXT("Missing port / invalid host rejected"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("not a valid proxy"), OutHttp, OutHttps));
	TestFalse(TEXT("Invalid port > 65535 rejected"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("127.0.0.1:99999"), OutHttp, OutHttps));
	TestFalse(TEXT("Malformed per-scheme empty values rejected"),
		UEGA_AgyCliBackendModule::ParseWindowsProxyServerString(TEXT("http=;https=:7897"), OutHttp, OutHttps));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewAgyCliAccountLogParsingTest,
	"EmbodiedGameAgent.CodeReview.AgyCliAccountLogParsing",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewAgyCliAccountLogParsingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. OAuth log format
	TestEqual(TEXT("Parses OAuth authenticated line"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(
			TEXT("2026/11/28 06:17:04 OAuth: authenticated successfully as alice@example.com\n")),
		FString(TEXT("alice@example.com")));

	// 2. applyAuthResult log format
	TestEqual(TEXT("Parses applyAuthResult line"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(
			TEXT("2026/11/28 06:17:04 applyAuthResult: email=bob@example.org, authMethod=consumer, quotaProject=\n")),
		FString(TEXT("bob@example.org")));

	// 3. Multiple entries -> picks the latest valid email
	const FString MultiLog = TEXT(
		"2026/11/28 06:10:00 applyAuthResult: email=first.user@gmail.com, authMethod=consumer\n"
		"2026/11/28 06:15:00 OAuth: authenticated successfully as second@example.com\n"
		"2026/11/28 06:17:04 applyAuthResult: email=charlie.dev+1@outlook.com, authMethod=consumer, quotaProject=\n"
		"2026/11/28 06:17:05 unrelated trailing line\n");
	TestEqual(TEXT("Multiple auth lines pick the latest valid email"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(MultiLog),
		FString(TEXT("charlie.dev+1@outlook.com")));

	// 4. Empty / unrelated / malformed entries rejected cleanly
	TestTrue(TEXT("Empty log returns empty string"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(TEXT("")).IsEmpty());
	TestTrue(TEXT("Unrelated log returns empty string"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(TEXT("INFO server started on stdio\n")).IsEmpty());
	TestTrue(TEXT("Malformed applyAuthResult email rejected"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(TEXT("applyAuthResult: email=not-an-email, authMethod=consumer")).IsEmpty());
	TestTrue(TEXT("Malformed OAuth email rejected"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(TEXT("OAuth: authenticated successfully as @bad")).IsEmpty());
	TestTrue(TEXT("Double-@ email rejected"),
		UEGA_AgyCliBackendModule::ParseAuthenticatedEmailFromAcpLogText(TEXT("OAuth: authenticated successfully as a@b@c.com")).IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewCraftOrderLifecycleAndWalletSyncTest,
	"EmbodiedGameAgent.CodeReview.CraftOrderLifecycleAndWalletSync",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewCraftOrderLifecycleAndWalletSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_CodeReviewTestInternal::FEGA_ScopedReviewTestWorld Rig;
	if (!TestTrue(TEXT("CraftOrder test world initialized"), Rig.Initialize(TEXT("CraftOrderWallet")))) return false;
	if (!TestNotNull(TEXT("MemorySubsystem available"), Rig.MemSub)) return false;

	static const FName OrinId(TEXT("NPC_MT_BlacksmithOrin"));
	static const FName PlayerKey(TEXT("Player_Local"));

	auto CountActiveCraftOrders = [&]() -> int32
	{
		int32 ActiveCount = 0;
		const TArray<FEGA_CommitmentRow> OpenOrders = Rig.MemSub->GetCommitmentsForPromisor(OrinId, true);
		for (const FEGA_CommitmentRow& Order : OpenOrders)
		{
			if (Order.Kind == EEGA_CommitmentKind::CraftOrder && Order.Status == EEGA_CommitmentStatus::Active) ++ActiveCount;
		}
		return ActiveCount;
	};

	// 1. Initially zero active CraftOrders -> full workbench should NOT over-craft
	TestEqual(TEXT("Zero active CraftOrders initially"), CountActiveCraftOrders(), 0);

	// 2. Upsert an Active CraftOrder -> transitions Active -> ReadyToClaim -> Fulfilled cleanly
	FEGA_CommitmentRow OrderRow;
	OrderRow.CommitmentId = TEXT("Commit_Orin_Longsword_Test_01");
	OrderRow.PromisorId = OrinId;
	OrderRow.PromiseeKey = PlayerKey;
	OrderRow.Kind = EEGA_CommitmentKind::CraftOrder;
	OrderRow.ItemId = FName(TEXT("Iron_Longsword"));
	OrderRow.Quantity = 1;
	OrderRow.AgreedPrice = 65;
	OrderRow.LocationTag = EGA_Tags::Location_Blacksmith.GetTag();
	OrderRow.CreatedDay = 1;
	OrderRow.DueDay = 2;
	OrderRow.DueHour = 12.0f;
	OrderRow.Status = EEGA_CommitmentStatus::Active;

	TestTrue(TEXT("UpsertCommitment succeeded for Orin CraftOrder"), Rig.MemSub->UpsertCommitment(OrderRow));
	TestEqual(TEXT("Exactly 1 Active CraftOrder before forging"), CountActiveCraftOrders(), 1);

	TestTrue(TEXT("MarkCommitmentReadyToClaim succeeded"), Rig.MemSub->MarkCommitmentReadyToClaim(OrderRow.CommitmentId));
	TestEqual(TEXT("Zero Active CraftOrders once ReadyToClaim (prevents runaway over-crafting)"), CountActiveCraftOrders(), 0);
	TestEqual(TEXT("ReadyToClaim order still visible as open for pickup"), Rig.MemSub->GetCommitmentsForPromisor(OrinId, true).Num(), 1);

	TestTrue(TEXT("FulfillCommitment succeeded"), Rig.MemSub->FulfillCommitment(OrderRow.CommitmentId, 1));
	TestEqual(TEXT("Fulfilled CraftOrder cleared from open list"), Rig.MemSub->GetCommitmentsForPromisor(OrinId, true).Num(), 0);

	// 3. Agent VitalNeeds.GoldCoins tracks authoritative adjustments and clamps safely at >= 0
	AActor* DummyNPC = Rig.TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Spawned dummy NPC actor"), DummyNPC)) return false;

	UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(DummyNPC, TEXT("TestAgentComp"));
	AgentComp->RegisterComponent();
	AgentComp->VitalNeeds.GoldCoins = 95;
	AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, -52);
	TestEqual(TEXT("GoldCoins updated authoritatively (95 - 52 = 43)"), AgentComp->VitalNeeds.GoldCoins, 43);

	AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, -500);
	TestEqual(TEXT("GoldCoins clamps at 0 and never underflows negative"), AgentComp->VitalNeeds.GoldCoins, 0);

	AgentComp->AdjustVitalNeedsAuthoritative(0.0f, 0.0f, 0.0f, 0.0f, 42);
	TestEqual(TEXT("GoldCoins increases cleanly on wholesale revenue"), AgentComp->VitalNeeds.GoldCoins, 42);

	DummyNPC->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_CodeReviewIsolatedPromptInspectorRecordingTest,
	"EmbodiedGameAgent.CodeReview.IsolatedPromptInspectorRecording",
	EGA_CodeReviewTestInternal::TestFlags)

bool FEGA_CodeReviewIsolatedPromptInspectorRecordingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString TempDir = FPaths::Combine(
		FPaths::ProjectSavedDir(),
		TEXT("Temp"),
		FString::Printf(TEXT("EGA_PromptInspectorTest_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits)));

	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	Recorder.SetOutputDirectoryOverrideForTesting(TempDir);
	ON_SCOPE_EXIT
	{
		Recorder.SetOutputDirectoryOverrideForTesting(TEXT(""));
		Recorder.ClearInMemoryRecords();
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	};

	// 1. Verify isolated session startup & unescaped multi-line Slot 1-8 Markdown + JSONL mirroring
	Recorder.BeginNewSession(TEXT("TestSession_Iso01"), TEXT("L_EGA_MicroTown"));

	FEGA_PromptInspectRecord Rec;
	Rec.BackendName = TEXT("AgyCli (Persistent ACP)");
	Rec.ModelName = TEXT("gemini-2.5-pro");
	Rec.AccountLabel = TEXT("tester@example.com");
	Rec.IsolatedAcpSessionId = TEXT("11111111-2222-4333-8444-555555555555");
	Rec.IsolationDirName = TEXT("antigravity-ega-ephemeral");
	Rec.bSessionIsolated = true;
	Rec.NPCId = FName(TEXT("NPC_MT_MerchantGarrick"));
	Rec.SubjectKey = FName(TEXT("Player_Local"));
	Rec.TaskType = TEXT("ActorStream");
	Rec.SystemPrompt = TEXT("=== [SLOT 1: SYSTEM_RULES_AND_OUTPUT_CONTRACT] ===\n严禁虚构商品。\nHeader: Bearer super_secret_token_987654321");
	Rec.UserPrompt = TEXT("=== [SLOT 6: SYMBOLIC_SURROUNDINGS] ===\n[ShopStock]: Apple x6 8g\n[SLOT 8]: \"苹果能便宜点吗？\"\nLeakCheck: sk-" "proj-ABCDEFGHIJKLMNOP123456");
	Rec.ExactWirePrompt = TEXT("Single-turn isolated ACP wire prompt\nAIza" "SyFakeKeyValue1234567890abcdef");
	Rec.RawResponse = TEXT("{\"subtext\":\"让价一金\",\"face_emotion\":\"Amusement\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"NegotiateShopPrice\",\"target_id\":\"Apple\",\"quantity\":7,\"unit_price_ratio\":0.88,\"payload_json\":\"{\\\"item_id\\\":\\\"Apple\\\",\\\"proposed_price\\\":7}\"},\"speech\":\"行吧，苹果7金币卖你！\"}");
	Rec.ParsedSpeech = TEXT("行吧，苹果7金币卖你！");
	Rec.ParsedToolName = TEXT("NegotiateShopPrice");
	Rec.ParsedToolArgsJson = TEXT("{\"item_id\":\"Apple\",\"proposed_price\":7}");
	Rec.TTFTMs = 310.0f;
	Rec.TotalLatencyMs = 820.0f;
	Rec.bSucceeded = true;

	Recorder.RecordTurn(Rec);

	const FString LatestMdPath = Recorder.GetLatestSessionMarkdownPath();
	const FString NpcMdPath = FPaths::Combine(Recorder.GetLatestByNpcDirectory(), TEXT("NPC_MT_MerchantGarrick.md"));
	const FString LatestJsonlPath = Recorder.GetLatestSessionJsonlPath();

	TestTrue(TEXT("latest_session.md written in isolated temp dir"), IFileManager::Get().FileExists(*LatestMdPath));
	TestTrue(TEXT("latest_by_npc/NPC_MT_MerchantGarrick.md written"), IFileManager::Get().FileExists(*NpcMdPath));
	TestTrue(TEXT("latest_session.jsonl written"), IFileManager::Get().FileExists(*LatestJsonlPath));

	FString LatestMdText;
	TestTrue(TEXT("Loaded latest_session.md"), FFileHelper::LoadFileToString(LatestMdText, *LatestMdPath));
	TestTrue(TEXT("Markdown contains unescaped Slot 1 header"), LatestMdText.Contains(TEXT("=== [SLOT 1: SYSTEM_RULES_AND_OUTPUT_CONTRACT] ===")));
	TestTrue(TEXT("Markdown contains unescaped Slot 6 stock"), LatestMdText.Contains(TEXT("[ShopStock]: Apple x6 8g")));
	TestTrue(TEXT("Markdown contains real newlines (not escaped \\n)"), LatestMdText.Contains(TEXT("\n")));
	TestTrue(TEXT("Markdown shows isolation banner"), LatestMdText.Contains(TEXT("antigravity-ega-ephemeral")));
	TestTrue(TEXT("Markdown contains LLM speech"), LatestMdText.Contains(TEXT("行吧，苹果7金币卖你！")));
	TestFalse(TEXT("Bearer token redacted from Markdown"), LatestMdText.Contains(TEXT("super_secret_token_987654321")));
	TestFalse(TEXT("sk- API key redacted from Markdown"), LatestMdText.Contains(TEXT("ABCDEFGHIJKLMNOP123456")));
	TestFalse(TEXT("AIza API key redacted from Markdown"), LatestMdText.Contains(TEXT("AIza" "SyFakeKeyValue1234567890abcdef")));

	// 2. Verify JSONL round-trip for BOTH new PromptInspector JSONL and legacy Telemetry JSONL
	TArray<FEGA_PromptInspectRecord> LoadedInspectorRecords;
	TestTrue(TEXT("LoadRecordsFromJsonlFile succeeded for PromptInspector JSONL"), FEGA_PromptInspectorRecorder::LoadRecordsFromJsonlFile(LatestJsonlPath, LoadedInspectorRecords));
	TestEqual(TEXT("Loaded 1 PromptInspector record"), LoadedInspectorRecords.Num(), 1);
	if (LoadedInspectorRecords.Num() == 1)
	{
		TestEqual(TEXT("Round-trip NPCId matches"), LoadedInspectorRecords[0].NPCId, FName(TEXT("NPC_MT_MerchantGarrick")));
		TestEqual(TEXT("Round-trip ParsedToolName matches"), LoadedInspectorRecords[0].ParsedToolName, FString(TEXT("NegotiateShopPrice")));
		TestEqual(TEXT("Round-trip IsolationDirName matches"), LoadedInspectorRecords[0].IsolationDirName, FString(TEXT("antigravity-ega-ephemeral")));
		TestFalse(TEXT("Round-trip record has secrets redacted"), LoadedInspectorRecords[0].UserPrompt.Contains(TEXT("ABCDEFGHIJKLMNOP123456")));
	}

	const FString LegacyJsonlPath = FPaths::Combine(TempDir, TEXT("World_LegacyTest.jsonl"));
	const FString LegacyLine = TEXT("{\"turn_id\":\"t1\",\"session_id\":\"World_LegacyTest\",\"npc_id\":\"NPC_MT_InnkeeperTom\",\"subject_key\":\"Player_Local\",\"task_type\":\"ActorStream\",\"static_prefix_prompt\":\"=== [SLOT 1] ===\\nLegacy Sys\",\"dynamic_suffix_prompt\":\"=== [SLOT 8] ===\\n你的酒被偷了\",\"structured_output_json\":\"{\\\"speech\\\":\\\"昨晚确实少了两瓶麦酒！\\\",\\\"mcp_tool_call\\\":{\\\"tool_name\\\":\\\"OpenMerchantShop\\\"}}\",\"latency_ttft_ms\":120.5,\"latency_total_ms\":450.2,\"recorded_utc\":\"2026-11-29T07:00:00Z\"}\r\n");
	TestTrue(TEXT("Saved synthetic legacy Telemetry JSONL"), FFileHelper::SaveStringToFile(LegacyLine, *LegacyJsonlPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	TArray<FEGA_PromptInspectRecord> LoadedLegacyRecords;
	TestTrue(TEXT("LoadRecordsFromJsonlFile succeeded for legacy Telemetry JSONL"), FEGA_PromptInspectorRecorder::LoadRecordsFromJsonlFile(LegacyJsonlPath, LoadedLegacyRecords));
	TestEqual(TEXT("Loaded 1 legacy Telemetry record"), LoadedLegacyRecords.Num(), 1);
	if (LoadedLegacyRecords.Num() == 1)
	{
		TestEqual(TEXT("Legacy NPCId parsed"), LoadedLegacyRecords[0].NPCId, FName(TEXT("NPC_MT_InnkeeperTom")));
		TestTrue(TEXT("Legacy static_prefix_prompt mapped to SystemPrompt"), LoadedLegacyRecords[0].SystemPrompt.Contains(TEXT("Legacy Sys")));
		TestTrue(TEXT("Legacy dynamic_suffix_prompt mapped to UserPrompt"), LoadedLegacyRecords[0].UserPrompt.Contains(TEXT("你的酒被偷了")));
		TestEqual(TEXT("Legacy speech extracted from structured_output_json"), LoadedLegacyRecords[0].ParsedSpeech, FString(TEXT("昨晚确实少了两瓶麦酒！")));
		TestEqual(TEXT("Legacy tool_name extracted from structured_output_json"), LoadedLegacyRecords[0].ParsedToolName, FString(TEXT("OpenMerchantShop")));
	}

	// 3. Direct SanitizeNoSecrets assertions (Bearer, sk-, oauth_creds, access_token, Cookie)
	const FString DirtySample = TEXT("Authorization: Bearer abcdef1234567890 | \"oauth_creds\": \"secret_json_val\" | \"access_token\": \"tok_xyz_999\" | api_key=sk-test-123456789012345 | Cookie: session=mycookie123");
	const FString CleanSample = FEGA_PromptInspectorRecorder::SanitizeNoSecrets(DirtySample);
	TestFalse(TEXT("Bearer secret stripped"), CleanSample.Contains(TEXT("abcdef1234567890")));
	TestFalse(TEXT("oauth_creds secret stripped"), CleanSample.Contains(TEXT("secret_json_val")));
	TestFalse(TEXT("access_token secret stripped"), CleanSample.Contains(TEXT("tok_xyz_999")));
	TestFalse(TEXT("sk-test key stripped"), CleanSample.Contains(TEXT("123456789012345")));
	TestFalse(TEXT("Cookie secret stripped"), CleanSample.Contains(TEXT("mycookie123")));

	// 4. Verify AgyCli isolation directory `antigravity-ega-ephemeral` remains strictly enforced
	const FString AcpParams = UEGA_AgyCliBackendModule::BuildSanctionedAcpServerParams(TEXT(""));
	TestTrue(
		TEXT("ACP server params enforce --app-data-dir=antigravity-ega-ephemeral"),
		AcpParams.Contains(TEXT("--app-data-dir=\"antigravity-ega-ephemeral\""))
			|| AcpParams.Contains(TEXT("--app-data-dir=antigravity-ega-ephemeral")));
	const FString ResolvedIsoDir = UEGA_AgyCliBackendModule::ResolveIsolatedAcpAppDataDirectory(TEXT(""), TEXT(""));
	TestTrue(TEXT("Resolved isolated ACP app-data dir uses antigravity-ega-ephemeral"), ResolvedIsoDir.Contains(TEXT("antigravity-ega-ephemeral")));
	TestFalse(TEXT("Resolved isolated ACP app-data dir NEVER targets main antigravity-cli"), ResolvedIsoDir.EndsWith(TEXT("antigravity-cli")));

	return true;
}

// ================================================================================================
// 19. Round 9 — Backend Connection Fault Classification, Zero False Positives, Debounce & Redaction
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_BackendConnectionFaultClassificationAndDebounceTest,
	"EmbodiedGameAgent.CodeReview.BackendConnectionFaultClassificationAndDebounce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGA_BackendConnectionFaultClassificationAndDebounceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Agy CLI transport fault classifications (EOF, crash, auth, quota, timeout)
	TestEqual(
		TEXT("Agy CLI EOF -> ConnectionLost"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("agy acp pipe EOF / broken pipe"), 0, false),
		EEGA_BackendConnectionFaultKind::ConnectionLost);
	TestEqual(
		TEXT("Agy CLI unexpected exit -> ProcessCrashed"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("Persistent agy acp server exited unexpectedly (exit code 1)."), 0, false),
		EEGA_BackendConnectionFaultKind::ProcessCrashed);
	TestEqual(
		TEXT("Agy CLI launch failure -> ProcessCrashed"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("Failed to launch agy.exe process at 'C:/missing/agy.exe'."), 0, false),
		EEGA_BackendConnectionFaultKind::ProcessCrashed);
	TestEqual(
		TEXT("Agy CLI auth expired -> AuthOrApiKeyError"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("agy acp session/new failed: 401 unauthorized login expired"), 0, false),
		EEGA_BackendConnectionFaultKind::AuthOrApiKeyError);
	TestEqual(
		TEXT("Agy CLI quota exhausted -> QuotaOrRateLimit"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("agy acp session/prompt error: 429 quota exceeded"), 0, false),
		EEGA_BackendConnectionFaultKind::QuotaOrRateLimit);
	TestEqual(
		TEXT("Agy CLI timeout -> Timeout"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("Persistent agy acp session timed out waiting for completion."), 0, false),
		EEGA_BackendConnectionFaultKind::Timeout);

	// 2. Colab tunnel fault classifications (502, 530, disconnect, stream timeout)
	TestEqual(
		TEXT("Colab HTTP 502 -> EndpointUnavailable"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Colab"), TEXT("HTTP SSE request failed (Connected=1, StatusCode=502): Bad Gateway"), 502, false),
		EEGA_BackendConnectionFaultKind::EndpointUnavailable);
	TestEqual(
		TEXT("Colab Cloudflare 530 -> EndpointUnavailable"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Colab"), TEXT("HTTP SSE 530: 远端隧道已离线 (Cloudflare Tunnel 530)"), 530, false),
		EEGA_BackendConnectionFaultKind::EndpointUnavailable);
	TestEqual(
		TEXT("Colab disconnect -> ConnectionLost"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Colab"), TEXT("HTTP SSE 无法连接远端端点 (Connected=0, StatusCode=0)"), 0, false),
		EEGA_BackendConnectionFaultKind::ConnectionLost);
	TestEqual(
		TEXT("Colab stream timeout -> Timeout"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Colab"), TEXT("HTTP SSE 流式响应超时中断 (Connected=0, StatusCode=0, 耗时 45.0s)"), 0, false),
		EEGA_BackendConnectionFaultKind::Timeout);

	// 3. API Key fault classifications (401, 403, missing env key, 429)
	TestEqual(
		TEXT("API Key HTTP 401 -> AuthOrApiKeyError"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("API Key"), TEXT("Unauthorized"), 401, false),
		EEGA_BackendConnectionFaultKind::AuthOrApiKeyError);
	TestEqual(
		TEXT("API Key HTTP 403 -> AuthOrApiKeyError"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("API Key"), TEXT("Forbidden"), 403, false),
		EEGA_BackendConnectionFaultKind::AuthOrApiKeyError);
	TestEqual(
		TEXT("API Key missing env var -> AuthOrApiKeyError"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("API Key"), TEXT("Missing API key in OS environment variable 'EGA_LLM_API_KEY'."), 0, false),
		EEGA_BackendConnectionFaultKind::AuthOrApiKeyError);
	TestEqual(
		TEXT("API Key HTTP 429 -> QuotaOrRateLimit"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("API Key"), TEXT("Too Many Requests"), 429, false),
		EEGA_BackendConnectionFaultKind::QuotaOrRateLimit);

	// 4. Zero false positives: OfflineNoLLM/ScenarioSim, cancelled, graceful stop, and benign JSON parse errors
	TestEqual(
		TEXT("OfflineNoLLM ignored even on 502"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("OfflineNoLLM"), TEXT("Bad Gateway"), 502, false),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("ScenarioSim ignored even on connection refused"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("ScenarioSim"), TEXT("connection refused"), 0, false),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("Intentional cancel ignored"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("pipe EOF"), 0, true),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("Benign JSON parse error ignored"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("API Key"), TEXT("Failed to deserialize JSON schema output"), 0, false),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("HTTP 200 with bad JSON ignored"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Colab"), TEXT("Invalid JSON payload"), 200, false),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("Empty structured response without crash ignored"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("agy acp session/prompt returned empty structured response."), 0, false),
		EEGA_BackendConnectionFaultKind::None);
	TestEqual(
		TEXT("Graceful ACP stop ignored"),
		UEGA_InferencePoolSubsystem::ClassifyTransportFault(TEXT("Agy CLI"), TEXT("Persistent agy acp server stopped."), 0, false),
		EEGA_BackendConnectionFaultKind::None);

	// 5. Subsystem burst debounce, secret redaction, and acknowledge/re-arm lifecycle
	UGameInstance* TestGI = NewObject<UGameInstance>(GetTransientPackage());
	TestNotNull(TEXT("Created UGameInstance outer for InferencePoolSubsystem"), TestGI);
	if (!TestGI) return false;

	UEGA_InferencePoolSubsystem* Pool = NewObject<UEGA_InferencePoolSubsystem>(TestGI);
	TestNotNull(TEXT("Created UEGA_InferencePoolSubsystem"), Pool);
	if (!Pool) return false;

	int32 FaultBroadcastCount = 0;
	FEGA_BackendConnectionFaultEvent LastReceivedFault;
	const FDelegateHandle Handle = Pool->OnBackendConnectionFault().AddLambda(
		[&FaultBroadcastCount, &LastReceivedFault](const FEGA_BackendConnectionFaultEvent& Event)
		{
			++FaultBroadcastCount;
			LastReceivedFault = Event;
		});

	FEGA_BackendConnectionFaultEvent SecretApiFault;
	SecretApiFault.BackendLabel = TEXT("API Key");
	SecretApiFault.FaultKind = EEGA_BackendConnectionFaultKind::AuthOrApiKeyError;
	SecretApiFault.HttpStatusCode = 401;
	SecretApiFault.AffectedNPCId = FName(TEXT("NPC_MT_MerchantGarrick"));
	SecretApiFault.SanitizedErrorDetail = TEXT("HTTP 401 Unauthorized: Authorization: Bearer super_secret_token_99887766 | api_key=sk-" "live-ABCDEF1234567890");
	Pool->ReportBackendConnectionFault(SecretApiFault);

	// Burst duplicate faults while active MUST be debounced (fire count stays 1!)
	FEGA_BackendConnectionFaultEvent BurstColabFault;
	BurstColabFault.BackendLabel = TEXT("Colab");
	BurstColabFault.FaultKind = EEGA_BackendConnectionFaultKind::EndpointUnavailable;
	BurstColabFault.HttpStatusCode = 502;
	BurstColabFault.SanitizedErrorDetail = TEXT("HTTP 502 Bad Gateway");
	Pool->ReportBackendConnectionFault(BurstColabFault);

	FEGA_BackendConnectionFaultEvent BurstAgyFault;
	BurstAgyFault.BackendLabel = TEXT("Agy CLI");
	BurstAgyFault.FaultKind = EEGA_BackendConnectionFaultKind::ConnectionLost;
	BurstAgyFault.SanitizedErrorDetail = TEXT("agy acp EOF");
	Pool->ReportBackendConnectionFault(BurstAgyFault);

	TestEqual(TEXT("Burst faults debounced to exactly 1 broadcast"), FaultBroadcastCount, 1);
	TestTrue(TEXT("Fault latch is active"), Pool->IsBackendConnectionFaultActive());
	TestEqual(TEXT("Latched fault kind matches first incident"), LastReceivedFault.FaultKind, EEGA_BackendConnectionFaultKind::AuthOrApiKeyError);
	TestEqual(TEXT("Latched fault HTTP code matches 401"), LastReceivedFault.HttpStatusCode, 401);
	TestFalse(TEXT("Bearer secret redacted before broadcast"), LastReceivedFault.SanitizedErrorDetail.Contains(TEXT("super_secret_token_99887766")));
	TestFalse(TEXT("sk-* key redacted before broadcast"), LastReceivedFault.SanitizedErrorDetail.Contains(TEXT("ABCDEF1234567890")));
	TestFalse(TEXT("Stored LastBackendConnectionFault also redacted"), Pool->GetLastBackendConnectionFault().SanitizedErrorDetail.Contains(TEXT("super_secret_token_99887766")));

	// Acknowledge clears latch and re-arms for future faults
	Pool->AcknowledgeBackendConnectionFault();
	TestFalse(TEXT("Fault latch cleared after AcknowledgeBackendConnectionFault"), Pool->IsBackendConnectionFaultActive());

	// OfflineNoLLM faults remain ignored even after acknowledge
	FEGA_BackendConnectionFaultEvent OfflineFault;
	OfflineFault.BackendLabel = TEXT("OfflineNoLLM");
	OfflineFault.FaultKind = EEGA_BackendConnectionFaultKind::ConnectionLost;
	OfflineFault.SanitizedErrorDetail = TEXT("Simulated offline error");
	Pool->ReportBackendConnectionFault(OfflineFault);
	TestEqual(TEXT("OfflineNoLLM fault never broadcasts"), FaultBroadcastCount, 1);
	TestFalse(TEXT("Fault latch remains inactive after ignored OfflineNoLLM fault"), Pool->IsBackendConnectionFaultActive());

	// Real Agy CLI crash after acknowledge fires cleanly as incident #2
	FEGA_BackendConnectionFaultEvent ReArmedAgyCrash;
	ReArmedAgyCrash.BackendLabel = TEXT("Agy CLI");
	ReArmedAgyCrash.FaultKind = EEGA_BackendConnectionFaultKind::ProcessCrashed;
	ReArmedAgyCrash.SanitizedErrorDetail = TEXT("Persistent agy acp server exited unexpectedly (exit code 1).");
	Pool->ReportBackendConnectionFault(ReArmedAgyCrash);

	TestEqual(TEXT("Re-armed pool fires second incident cleanly"), FaultBroadcastCount, 2);
	TestTrue(TEXT("Fault latch re-activated"), Pool->IsBackendConnectionFaultActive());
	TestEqual(TEXT("Second incident classified as ProcessCrashed"), LastReceivedFault.FaultKind, EEGA_BackendConnectionFaultKind::ProcessCrashed);

	Pool->OnBackendConnectionFault().Remove(Handle);
	Pool->AcknowledgeBackendConnectionFault();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
