// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AI/EGA_SmartObjectSkillData.h"
#include "AI/EGA_StateTreeTasks.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "SmartObjectDefinition.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "StructUtils/InstancedStruct.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UI/EGA_DialogueWidget.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace EGA_Phase4TestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	/**
	 * RAII Phase 4 test rig honoring AGENTS.md Pitfall #1:
	 * - UGameInstanceSubsystem (UEGA_MemorySubsystem, UEGA_InferencePoolSubsystem) uses UGameInstance* as Outer.
	 * - UWorldSubsystem (UEGA_HarnessWorldSubsystem, UEGA_MCPBridgeSubsystem) uses a clean transient UWorld*
	 *   (EWorldType::Game) linked via SetGameInstance(TestGI.Get()).
	 * - Spawned actors, delegates, ports, and isolated Saved/EGA/Tests_Phase4_<Guid>/ files are torn down cleanly on exit.
	 */
	struct FEGA_ScopedPhase4TestRig final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridgeSub = nullptr;
		TArray<TWeakObjectPtr<AActor>> TrackedActors;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;

		FEGA_ScopedPhase4TestRig() = default;
		FEGA_ScopedPhase4TestRig(const FEGA_ScopedPhase4TestRig&) = delete;
		FEGA_ScopedPhase4TestRig& operator=(const FEGA_ScopedPhase4TestRig&) = delete;

		bool Initialize(bool bOpenIsolatedMemoryDb = true)
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_Phase4_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/Trajectory_Phase4.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			if (bOpenIsolatedMemoryDb)
			{
				IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
				if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;
			}

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_Phase4World_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			MCPBridgeSub = TestWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();
			if (!HarnessSub || !MCPBridgeSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("Phase4_%s"), *GuidToken));
			return true;
		}

		AActor* SpawnTestActor()
		{
			if (!TestWorld) return nullptr;
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Spawned = TestWorld->SpawnActor<AActor>(SpawnParams);
			if (Spawned) TrackedActors.Add(Spawned);
			return Spawned;
		}

		~FEGA_ScopedPhase4TestRig()
		{
			if (TestWorld)
			{
				for (const TWeakObjectPtr<AActor>& WeakActor : TrackedActors)
				{
					if (AActor* LiveActor = WeakActor.Get(); IsValid(LiveActor))
					{
						TestWorld->DestroyActor(LiveActor);
					}
				}
			}
			TrackedActors.Reset();

			if (MCPBridgeSub)
			{
				MCPBridgeSub->OnMCPIntentApproved.Clear();
				MCPBridgeSub->OnMCPToolCallRejected.Clear();
				MCPBridgeSub->ClearInventoryPort();
				MCPBridgeSub->ClearQuestGuardPort();
				MCPBridgeSub->ClearTimeWeatherPort();
				MCPBridgeSub->ClearAppearancePort();
				MCPBridgeSub->ClearHarnessSubsystemOverride();
				MCPBridgeSub->SetAuthorityOverrideForTesting(TOptional<bool>());
				MCPBridgeSub = nullptr;
			}

			if (HarnessSub)
			{
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->ClearAllNPCContextState();
				HarnessSub = nullptr;
			}

			if (PoolSub)
			{
				PoolSub->OnRequestQueuedWaitingForSlot.Clear();
				PoolSub->OnEarlyFieldReady.Clear();
				PoolSub->OnPreSpeechEmbodimentReady.Clear();
				PoolSub->OnSpeechSentenceChunk.Clear();
				PoolSub->OnInferenceCompleted.Clear();
				PoolSub->CancelAllRequests();
				PoolSub->ClearCustomLLMBackend();
				PoolSub->ClearMockInferenceDispatch();
				PoolSub->ClearRuntimeApiKeyOverride();
				PoolSub->FlushPendingGameThreadCallbacks();
				PoolSub = nullptr;
			}

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (TestWorld)
			{
				TestWorld->SetGameInstance(nullptr);
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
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

	static UEGA_CharacterCardDataAsset* CreatePersonaCard(FName InNpcId, const FString& InDisplayName, const FString& InPersona)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = InPersona;
		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_Public);
		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_TavernStaff);
		return Card;
	}

	static UEGA_SkillDataAsset* CreateSkillWithTools(
		FGameplayTag InSkillTag,
		const FString& InTitle,
		const FString& InSOP,
		const TArray<FEGA_MCPToolSignature>& InSignatures)
	{
		UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
		Skill->SkillTag = InSkillTag;
		Skill->DisplayName = FText::FromString(InTitle);
		Skill->SOPInstruction = InSOP;
		Skill->ToolSignatures = InSignatures;
		return Skill;
	}

	static FEGA_MCPToolSignature MakeSimpleActionToolSignature(const FString& InToolName, FGameplayTag InIntentEventTag)
	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = InToolName;
		Sig.Description = FString::Printf(TEXT("Execute physical action %s"), *InToolName);
		Sig.IntentEventTag = InIntentEventTag;
		Sig.bRequiresInventoryOwnershipCheck = false;
		Sig.bRequiresPriceFloorClamp = false;
		Sig.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
		return Sig;
	}

	static const FLifetimeProperty* FindLifetimePropertyByRepIndex(
		const TArray<FLifetimeProperty>& LifetimeProps,
		uint16 TargetRepIndex)
	{
		for (const FLifetimeProperty& Entry : LifetimeProps)
		{
			if (Entry.RepIndex == TargetRepIndex) return &Entry;
		}
		return nullptr;
	}
}

// ================================================================================================
// 1. EmbodiedGameAgent.MCP.SovereigntyAntiHallucinationInventoryCheck
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MCPSovereigntyAntiHallucinationInventoryCheckTest,
	"EmbodiedGameAgent.MCP.SovereigntyAntiHallucinationInventoryCheck",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_MCPSovereigntyAntiHallucinationInventoryCheckTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize());
	if (!Rig.MCPBridgeSub || !Rig.HarnessSub || !Rig.PoolSub) return false;

	const FName BartenderNPCId(TEXT("NPC_Bartender"));
	const FName PatronSubject(TEXT("Player_Patron"));

	// NPC inventory holds 2x "Ale_Mug" and 0x "Dragon_Blade"
	UEGA_StubInventoryPort* NPCInventory = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	NPCInventory->SetItemStock(TEXT("Ale_Mug"), 2, 10.0f);
	NPCInventory->SetItemStock(TEXT("Dragon_Blade"), 0, 1200.0f);
	Rig.MCPBridgeSub->RegisterNPCInventoryPort(BartenderNPCId, NPCInventory);

	// Verify zero-copy in-memory resource snapshot probes exact holdings
	const TArray<FName> ProbeItems = { TEXT("Ale_Mug"), TEXT("Dragon_Blade") };
	const FEGA_MCPResourceSnapshot Snapshot = Rig.MCPBridgeSub->ReadNPCResourceSnapshot(BartenderNPCId, ProbeItems);
	TestFalse(TEXT("Resource snapshot is active"), Snapshot.bBypassedByDisabledRouter);
	TestEqual(TEXT("Probed Ale_Mug count == 2"), Snapshot.ProbedInventoryQuantities.FindRef(TEXT("Ale_Mug")), 2);
	TestEqual(TEXT("Probed Dragon_Blade count == 0"), Snapshot.ProbedInventoryQuantities.FindRef(TEXT("Dragon_Blade")), 0);
	TestTrue(TEXT("InventorySummary lists Ale_Mug x2"), Snapshot.InventorySummary.Contains(TEXT("Ale_Mug x2")));

	int32 ApprovedDelegateCount = 0;
	int32 RejectedDelegateCount = 0;
	Rig.MCPBridgeSub->OnMCPIntentApproved.AddLambda(
		[&ApprovedDelegateCount](FName, FGameplayTag, const FInstancedStruct&)
		{
			++ApprovedDelegateCount;
		});
	Rig.MCPBridgeSub->OnMCPToolCallRejected.AddLambda(
		[&RejectedDelegateCount](FName, const FEGA_MCPToolCallPayload&, const FEGA_SovereigntyArbitrationResult&)
		{
			++RejectedDelegateCount;
		});

	const TArray<FEGA_MCPToolSignature> ActiveTools = {
		FEGA_SovereigntyGateSolver::MakeGiftToolSignature(TEXT("GiftItem"))
	};

	// 1) LLM hallucinates GiftItem("Dragon_Blade", 1) when NPC owns 0x "Dragon_Blade"
	FEGA_MCPToolCallPayload HallucinatedGift;
	HallucinatedGift.ToolName = TEXT("GiftItem");
	HallucinatedGift.TargetId = TEXT("Dragon_Blade");
	HallucinatedGift.Quantity = 1;

	const FEGA_SovereigntyArbitrationResult RejectRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BartenderNPCId,
		PatronSubject,
		HallucinatedGift,
		ActiveTools);

	TestEqual(TEXT("Hallucinated item gift rejected with RejectedHallucinatedInventory"),
		RejectRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedHallucinatedInventory);
	TestFalse(TEXT("Hallucinated gift not permitted to execute"), RejectRes.bPermittedToExecute);
	TestTrue(TEXT("Arbitration result marked as rejected"), RejectRes.IsRejected());
	TestEqual(TEXT("Ale_Mug stock unchanged at 2"), NPCInventory->GetItemQuantity(TEXT("Ale_Mug")), 2);
	TestEqual(TEXT("Dragon_Blade stock unchanged at 0"), NPCInventory->GetItemQuantity(TEXT("Dragon_Blade")), 0);
	TestEqual(TEXT("Zero inventory transfers executed on rejection"), NPCInventory->TransferCallCount, 0);
	TestEqual(TEXT("OnMCPIntentApproved did NOT fire"), ApprovedDelegateCount, 0);
	TestEqual(TEXT("OnMCPToolCallRejected fired once"), RejectedDelegateCount, 1);
	TestTrue(TEXT("DepthZeroRejectionFeedback carries SovereigntyRejected directive"),
		RejectRes.DepthZeroRejectionFeedback.Contains(TEXT("[SovereigntyRejected: GiftItem, Reason: Item_Not_In_NPC_Inventory]")));
	TestEqual(TEXT("Rejection feedback automatically queued at @Depth 0 on UEGA_HarnessWorldSubsystem"),
		Rig.HarnessSub->GetPendingActionFailureCount(BartenderNPCId),
		1);

	// 2) Verify the queued @Depth 0 rejection directive drains into Slot 8 on the NPC's next cognitive turn
	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Guilt;
	MockBackend->DefaultActorOutput.Speech = TEXT("咳，我这小酒馆哪有什么屠龙宝刀，刚才顺口胡说的！");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	FEGA_DialogueTurnRequest NextTurnReq;
	NextTurnReq.NPCId = BartenderNPCId;
	NextTurnReq.SubjectKey = PatronSubject;
	NextTurnReq.RawPlayerInput = TEXT("你刚才答应送我的屠龙宝刀呢？");
	NextTurnReq.ExplicitWorldTimeSeconds = 25.0;

	FEGA_HarnessTurnResult NextTurnRes;
	TestEqual(TEXT("Follow-up turn accepted"),
		Rig.HarnessSub->SubmitPlayerDialogueTurn(NextTurnReq, &NextTurnRes),
		EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("@Depth 0 failure queue drained after turn assembly"),
		Rig.HarnessSub->GetPendingActionFailureCount(BartenderNPCId),
		0);
	TestTrue(TEXT("Assembled DynamicTurnSuffix injects [@Depth 0 ActionFailure]"),
		NextTurnRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[@Depth 0 ActionFailure]")));
	TestTrue(TEXT("Assembled DynamicTurnSuffix contains SovereigntyRejected GiftItem directive"),
		NextTurnRes.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[SovereigntyRejected: GiftItem, Reason: Item_Not_In_NPC_Inventory]")));

	// 3) Valid owned item gift ("Ale_Mug", 1) succeeds and decrements stock cleanly
	FEGA_MCPToolCallPayload ValidAleGift;
	ValidAleGift.ToolName = TEXT("GiftItem");
	ValidAleGift.TargetId = TEXT("Ale_Mug");
	ValidAleGift.Quantity = 1;

	const FEGA_SovereigntyArbitrationResult ValidRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BartenderNPCId,
		PatronSubject,
		ValidAleGift,
		ActiveTools);
	TestEqual(TEXT("Owned Ale_Mug gift approved"), ValidRes.Verdict, EEGA_SovereigntyVerdict::Approved);
	TestTrue(TEXT("Valid gift permitted to execute"), ValidRes.bPermittedToExecute);
	TestEqual(TEXT("Ale_Mug stock decremented from 2 to 1"), NPCInventory->GetItemQuantity(TEXT("Ale_Mug")), 1);
	TestEqual(TEXT("TransferCallCount incremented to 1"), NPCInventory->TransferCallCount, 1);
	TestEqual(TEXT("OnMCPIntentApproved fired once"), ApprovedDelegateCount, 1);

	// 4) Non-authoritative NM_Client caller is hard-blocked before touching inventory
	Rig.MCPBridgeSub->SetAuthorityOverrideForTesting(false);
	const FEGA_SovereigntyArbitrationResult ClientBlockedRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BartenderNPCId,
		PatronSubject,
		ValidAleGift,
		ActiveTools);
	TestEqual(TEXT("NM_Client MCP call rejected with RejectedNoAuthority"),
		ClientBlockedRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedNoAuthority);
	TestEqual(TEXT("Ale_Mug stock remained 1 when blocked on NM_Client"), NPCInventory->GetItemQuantity(TEXT("Ale_Mug")), 1);
	Rig.MCPBridgeSub->SetAuthorityOverrideForTesting(TOptional<bool>());

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.MCP.SovereigntyPriceFloorClampAndQuestProtection
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MCPSovereigntyPriceFloorClampAndQuestProtectionTest,
	"EmbodiedGameAgent.MCP.SovereigntyPriceFloorClampAndQuestProtection",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_MCPSovereigntyPriceFloorClampAndQuestProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.MCPAndSovereignty.MinTradePriceFloorRatio = 0.80f;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize(false));
	if (!Rig.MCPBridgeSub || !Rig.HarnessSub) return false;

	const FName BlacksmithId(TEXT("NPC_Blacksmith"));
	const FName BuyerKey(TEXT("Player_Haggler"));

	UEGA_StubInventoryPort* ShopInventory = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	ShopInventory->SetItemStock(TEXT("Iron_Shield"), 3, 100.0f);
	ShopInventory->SetItemStock(TEXT("MainQuest_Crown"), 1, 5000.0f);
	Rig.MCPBridgeSub->SetInventoryPort(ShopInventory);

	UEGA_StubQuestGuardPort* QuestGuard = NewObject<UEGA_StubQuestGuardPort>(GetTransientPackage());
	QuestGuard->QuestProtectedItemIds.Add(TEXT("MainQuest_Crown"));
	Rig.MCPBridgeSub->SetQuestGuardPort(QuestGuard);

	const TArray<FEGA_MCPToolSignature> ActiveTools = {
		FEGA_SovereigntyGateSolver::MakeTradeToolSignature(TEXT("OpenTrade")),
		FEGA_SovereigntyGateSolver::MakeGiftToolSignature(TEXT("GiftItem"))
	};

	// --- Part A: Sub-floor haggle proposal (UnitPriceRatio = 0.15f on 100.0f Iron_Shield -> clamped to 80.0f) ---
	FEGA_MCPToolCallPayload SubFloorTradeCall;
	SubFloorTradeCall.ToolName = TEXT("OpenTrade");
	SubFloorTradeCall.TargetId = TEXT("Iron_Shield");
	SubFloorTradeCall.Quantity = 1;
	SubFloorTradeCall.UnitPriceRatio = 0.15f;

	const FEGA_SovereigntyArbitrationResult ClampedRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BlacksmithId,
		BuyerKey,
		SubFloorTradeCall,
		ActiveTools);

	TestEqual(TEXT("Sub-floor discount returns ApprovedPriceClamped"),
		ClampedRes.Verdict,
		EEGA_SovereigntyVerdict::ApprovedPriceClamped);
	TestTrue(TEXT("Clamped trade is permitted to execute"), ClampedRes.bPermittedToExecute);
	TestEqual(TEXT("ClampedUnitPrice clamped up to 80.0f (80% of 100.0f)"), ClampedRes.ClampedUnitPrice, 80.0f, 1.0e-3f);
	TestEqual(TEXT("ResolvedStateTreeEventTag == StateTreeEvent.EGA.Intent.Trade"),
		ClampedRes.ResolvedStateTreeEventTag,
		EGA_Tags::StateTreeEvent_Intent_Trade.GetTag());

	// AGENTS.md Pitfall #6: Verify TInstancedStruct<FEGA_IntentPayloadBase>::Make<FDerived> preserves derived struct without slicing!
	TestTrue(TEXT("IntentPayload FInstancedStruct is valid"), ClampedRes.IntentPayload.IsValid());
	TestEqual(TEXT("IntentPayload ScriptStruct is FEGA_TradeOrGiftIntentPayload (not sliced to base)"),
		ClampedRes.IntentPayload.GetScriptStruct(),
		static_cast<const UScriptStruct*>(FEGA_TradeOrGiftIntentPayload::StaticStruct()));

	const FEGA_TradeOrGiftIntentPayload* DerivedTradePayload =
		ClampedRes.IntentPayload.GetPtr<FEGA_TradeOrGiftIntentPayload>();
	TestNotNull(TEXT("GetPtr<FEGA_TradeOrGiftIntentPayload>() is non-null without object slicing"), DerivedTradePayload);
	if (DerivedTradePayload)
	{
		TestEqual(TEXT("Derived payload NPCId preserved"), DerivedTradePayload->NPCId, BlacksmithId);
		TestEqual(TEXT("Derived payload ItemOrTargetId == Iron_Shield"), DerivedTradePayload->ItemOrTargetId, FName(TEXT("Iron_Shield")));
		TestTrue(TEXT("Derived field bWasPriceClamped == true"), DerivedTradePayload->bWasPriceClamped);
		TestFalse(TEXT("Derived field bIsGift == false"), DerivedTradePayload->bIsGift);
		TestEqual(TEXT("Derived field BaseUnitCost == 100.0f"), DerivedTradePayload->BaseUnitCost, 100.0f, 1.0e-3f);
		TestEqual(TEXT("Derived field FinalUnitPrice == 80.0f"), DerivedTradePayload->FinalUnitPrice, 80.0f, 1.0e-3f);
	}

	// Also verify MakeIntentPayloadTyped<FEGA_NavigationOrActionIntentPayload> preserves derived navigation fields without slicing
	FEGA_NavigationOrActionIntentPayload NavSource;
	NavSource.NPCId = BlacksmithId;
	NavSource.ToolName = TEXT("LeadWay");
	NavSource.DestinationOrActionTag = EGA_Tags::Location_Blacksmith;
	const TInstancedStruct<FEGA_IntentPayloadBase> TypedNav = MakeIntentPayloadTyped<FEGA_NavigationOrActionIntentPayload>(NavSource);
	const FEGA_NavigationOrActionIntentPayload* DerivedNavPtr = TypedNav.GetPtr<FEGA_NavigationOrActionIntentPayload>();
	TestNotNull(TEXT("TInstancedStruct<FEGA_IntentPayloadBase>::Make<FEGA_NavigationOrActionIntentPayload> preserves derived type"), DerivedNavPtr);
	if (DerivedNavPtr)
	{
		TestEqual(TEXT("Derived DestinationOrActionTag preserved"),
			DerivedNavPtr->DestinationOrActionTag,
			EGA_Tags::Location_Blacksmith.GetTag());
	}

	// Verify above-floor quote (0.90f -> 90.0f) passes as Approved without clamping
	FEGA_MCPToolCallPayload FairTradeCall = SubFloorTradeCall;
	FairTradeCall.UnitPriceRatio = 0.90f;
	const FEGA_SovereigntyArbitrationResult FairRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BlacksmithId,
		BuyerKey,
		FairTradeCall,
		ActiveTools);
	TestEqual(TEXT("Fair 0.90 ratio returns Approved"), FairRes.Verdict, EEGA_SovereigntyVerdict::Approved);
	TestEqual(TEXT("Fair ClampedUnitPrice == 90.0f"), FairRes.ClampedUnitPrice, 90.0f, 1.0e-3f);

	// --- Part B: Quest-locked item "MainQuest_Crown" is hard-blocked across both GiftItem and OpenTrade ---
	FEGA_MCPToolCallPayload CrownGiftCall;
	CrownGiftCall.ToolName = TEXT("GiftItem");
	CrownGiftCall.TargetId = TEXT("MainQuest_Crown");
	CrownGiftCall.Quantity = 1;

	const FEGA_SovereigntyArbitrationResult CrownGiftRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BlacksmithId,
		BuyerKey,
		CrownGiftCall,
		ActiveTools);
	TestEqual(TEXT("Quest-locked item gift rejected with RejectedQuestProtectedItem"),
		CrownGiftRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedQuestProtectedItem);
	TestFalse(TEXT("Quest-locked gift not permitted"), CrownGiftRes.bPermittedToExecute);
	TestEqual(TEXT("MainQuest_Crown stock remains 1"), ShopInventory->GetItemQuantity(TEXT("MainQuest_Crown")), 1);
	TestTrue(TEXT("Rejection feedback cites Quest_Protected_Item"),
		CrownGiftRes.DepthZeroRejectionFeedback.Contains(TEXT("Quest_Protected_Item")));

	FEGA_MCPToolCallPayload CrownTradeCall;
	CrownTradeCall.ToolName = TEXT("OpenTrade");
	CrownTradeCall.TargetId = TEXT("MainQuest_Crown");
	CrownTradeCall.Quantity = 1;
	CrownTradeCall.UnitPriceRatio = 1.0f;

	const FEGA_SovereigntyArbitrationResult CrownTradeRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		BlacksmithId,
		BuyerKey,
		CrownTradeCall,
		ActiveTools);
	TestEqual(TEXT("Quest-locked item trade rejected with RejectedQuestProtectedItem"),
		CrownTradeRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedQuestProtectedItem);
	TestEqual(TEXT("2 quest-protection rejections queued at @Depth 0"),
		Rig.HarnessSub->GetPendingActionFailureCount(BlacksmithId),
		2);

	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.MCP.SmartObjectSlotSkillsAnd8ToolHardCap
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MCPSmartObjectSlotSkillsAnd8ToolHardCapTest,
	"EmbodiedGameAgent.MCP.SmartObjectSlotSkillsAnd8ToolHardCap",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_MCPSmartObjectSlotSkillsAnd8ToolHardCapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.MaxActiveMCPTools = 8;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize(false));
	if (!Rig.TestWorld || !Rig.MCPBridgeSub) return false;

	AActor* NPCActor = Rig.SpawnTestActor();
	TestNotNull(TEXT("NPCActor spawned in transient Game UWorld"), NPCActor);
	if (!NPCActor) return false;

	UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(NPCActor);
	AgentComp->NPCId = TEXT("NPC_TavernWorker");
	AgentComp->CurrentLocationTag = EGA_Tags::Location_TownSquare;

	// 1 innate skill with 3 baseline tools
	UEGA_SkillDataAsset* InnateSkill = EGA_Phase4TestUtils::CreateSkillWithTools(
		EGA_Tags::Skill_GuardInterrogation,
		TEXT("InnateCivic"),
		TEXT("日常市民应答与基础指路规范。"),
		{
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("Innate_LeadWay"), EGA_Tags::StateTreeEvent_Intent_LeadWay),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("Innate_Dismiss"), EGA_Tags::StateTreeEvent_Intent_Dismiss),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("Innate_AlertGuard"), EGA_Tags::StateTreeEvent_Intent_AlertGuard)
		});
	AgentComp->InnateSkills.Add(InnateSkill);
	AgentComp->RegisterComponent();

	UEGA_StubInventoryPort* BarInventory = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	BarInventory->SetItemStock(TEXT("Ale_Mug"), 3, 12.0f);
	Rig.MCPBridgeSub->RegisterNPCInventoryPort(TEXT("NPC_TavernWorker"), BarInventory);

	// Build 2 progressive SmartObject station skills (4 tools each -> 3 innate + 8 slot = 11 candidate tools!)
	UEGA_SkillDataAsset* BarCounterSkill = EGA_Phase4TestUtils::CreateSkillWithTools(
		EGA_Tags::Skill_Bartender,
		TEXT("TavernCounter"),
		TEXT("占据吧台槽位期间允许奉酒、结账与清点酒桶。"),
		{
			FEGA_SovereigntyGateSolver::MakeGiftToolSignature(TEXT("ServeAle")),
			FEGA_SovereigntyGateSolver::MakeTradeToolSignature(TEXT("QuoteTab")),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("WipeBar"), EGA_Tags::StateTreeEvent_Intent_Dismiss),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("CheckCask"), EGA_Tags::StateTreeEvent_Intent_LeadWay)
		});

	UEGA_SkillDataAsset* OverflowHaggleSkill = EGA_Phase4TestUtils::CreateSkillWithTools(
		EGA_Tags::Skill_MerchantHaggle,
		TEXT("OverflowHaggle"),
		TEXT("附加商贸议价扩展工具集。"),
		{
			FEGA_SovereigntyGateSolver::MakeTradeToolSignature(TEXT("BulkQuote_8th")),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("OverflowTool_9th"), EGA_Tags::StateTreeEvent_Intent_Dismiss),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("OverflowTool_10th"), EGA_Tags::StateTreeEvent_Intent_Dismiss),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("OverflowTool_11th"), EGA_Tags::StateTreeEvent_Intent_Dismiss)
		});

	// Populate USmartObjectDefinition slot 0 with FEGA_SmartObjectSkillDefinitionData
	USmartObjectDefinition* BarSmartObjectDef = NewObject<USmartObjectDefinition>(GetTransientPackage());
	FSmartObjectSlotDefinition& Slot0 = BarSmartObjectDef->DebugAddSlot();

	FEGA_SmartObjectSkillDefinitionData SlotSkillData;
	SlotSkillData.StationLocationTag = EGA_Tags::Location_Tavern;
	SlotSkillData.ProgressiveSkills = { BarCounterSkill, OverflowHaggleSkill };
	Slot0.DefinitionData.Add(SlotSkillData.ToDefinitionDataProxy());

	TArray<const UEGA_SkillDataAsset*> ExtractedSkills;
	FGameplayTag ExtractedLocationTag;
	TestTrue(TEXT("ExtractSkillsFromSmartObjectDefinition extracts slot skills"),
		FEGA_SmartObjectSkillDefinitionData::ExtractSkillsFromSmartObjectDefinition(
			BarSmartObjectDef,
			0,
			ExtractedSkills,
			ExtractedLocationTag));
	TestEqual(TEXT("2 progressive skills extracted from SmartObject slot 0"), ExtractedSkills.Num(), 2);
	TestEqual(TEXT("Extracted StationLocationTag == EGA.Location.Tavern"),
		ExtractedLocationTag,
		EGA_Tags::Location_Tavern.GetTag());

	// Mount SmartObject slot skills onto UEGA_AgentComponent
	TestTrue(TEXT("MountSkillsFromSmartObjectDefinition succeeds"),
		AgentComp->MountSkillsFromSmartObjectDefinition(BarSmartObjectDef, 0));
	TestEqual(TEXT("Agent CurrentLocationTag switched to Tavern while occupying slot"),
		AgentComp->CurrentLocationTag,
		EGA_Tags::Location_Tavern.GetTag());

	TArray<FEGA_MCPToolSignature> MountedTools;
	AgentComp->GatherActiveToolSignatures(MountedTools);
	TestEqual(TEXT("Hard cap enforces <= 8 active tools despite 11 across innate + slot skills"),
		MountedTools.Num(),
		FEGA_SovereigntyGateSolver::HardMaxActiveMCPTools);

	// Authorized mounted slot tool "ServeAle" executes cleanly while occupying the SmartObject slot
	FEGA_MCPToolCallPayload ServeAleCall;
	ServeAleCall.ToolName = TEXT("ServeAle");
	ServeAleCall.TargetId = TEXT("Ale_Mug");
	ServeAleCall.Quantity = 1;

	const FEGA_SovereigntyArbitrationResult MountedExecRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_TavernWorker"),
		TEXT("Player_Guest"),
		ServeAleCall,
		MountedTools);
	TestEqual(TEXT("Mounted ServeAle tool approved"), MountedExecRes.Verdict, EEGA_SovereigntyVerdict::Approved);
	TestEqual(TEXT("Ale_Mug stock decremented from 3 to 2"), BarInventory->GetItemQuantity(TEXT("Ale_Mug")), 2);

	// 9th candidate tool ("OverflowTool_9th") beyond the 8-tool hard cap is rejected as unauthorized
	FEGA_MCPToolCallPayload OverflowCall;
	OverflowCall.ToolName = TEXT("OverflowTool_9th");
	OverflowCall.TargetId = TEXT("Player_Guest");
	const FEGA_SovereigntyArbitrationResult OverflowRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_TavernWorker"),
		TEXT("Player_Guest"),
		OverflowCall,
		MountedTools);
	TestEqual(TEXT("9th tool beyond 8-tool cap rejected with RejectedUnauthorizedTool"),
		OverflowRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedUnauthorizedTool);

	// Unmount SmartObject slot skills when NPC leaves the bar counter
	AgentComp->UnmountSmartObjectSlotSkills();
	TestEqual(TEXT("CurrentLocationTag restored to TownSquare on unmount"),
		AgentComp->CurrentLocationTag,
		EGA_Tags::Location_TownSquare.GetTag());

	TArray<FEGA_MCPToolSignature> PostUnmountTools;
	AgentComp->GatherActiveToolSignatures(PostUnmountTools);
	TestEqual(TEXT("Only 3 innate tools remain after UnmountSmartObjectSlotSkills"), PostUnmountTools.Num(), 3);

	// Subsequent call to unmounted "ServeAle" MUST be blocked with RejectedUnauthorizedTool!
	const FEGA_SovereigntyArbitrationResult UnmountedExecRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_TavernWorker"),
		TEXT("Player_Guest"),
		ServeAleCall,
		PostUnmountTools);
	TestEqual(TEXT("Unmounted ServeAle blocked with RejectedUnauthorizedTool"),
		UnmountedExecRes.Verdict,
		EEGA_SovereigntyVerdict::RejectedUnauthorizedTool);
	TestFalse(TEXT("Unmounted tool not permitted to execute"), UnmountedExecRes.bPermittedToExecute);
	TestEqual(TEXT("Ale_Mug stock unchanged at 2 after unmounted rejection"),
		BarInventory->GetItemQuantity(TEXT("Ale_Mug")),
		2);

	return true;
}

// ================================================================================================
// 4. EmbodiedGameAgent.StateTree.BidirectionalIntentAndLockedDoorFailure
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeBidirectionalIntentAndLockedDoorFailureTest,
	"EmbodiedGameAgent.StateTree.BidirectionalIntentAndLockedDoorFailure",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_StateTreeBidirectionalIntentAndLockedDoorFailureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.HarnessSub || !Rig.PoolSub || !Rig.MCPBridgeSub) return false;

	AActor* BartenderActor = Rig.SpawnTestActor();
	TestNotNull(TEXT("BartenderActor spawned"), BartenderActor);
	if (!BartenderActor) return false;

	UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(BartenderActor);
	AgentComp->NPCId = TEXT("NPC_OldTom");
	AgentComp->CharacterCard = EGA_Phase4TestUtils::CreatePersonaCard(
		TEXT("NPC_OldTom"),
		TEXT("老汤姆"),
		TEXT("橡木桶酒馆掌柜，做事爽快但记性分明。"));
	AgentComp->CurrentLocationTag = EGA_Tags::Location_Tavern;

	UEGA_SkillDataAsset* CellarSkill = EGA_Phase4TestUtils::CreateSkillWithTools(
		EGA_Tags::Skill_Bartender,
		TEXT("CellarFetch"),
		TEXT("客人点陈年麦酒时前往后院地窖取酒。"),
		{
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("Fetch_Ale"), EGA_Tags::StateTreeEvent_Intent_LeadWay),
			EGA_Phase4TestUtils::MakeSimpleActionToolSignature(TEXT("Dismiss_Guest"), EGA_Tags::StateTreeEvent_Intent_Dismiss)
		});
	AgentComp->InnateSkills.Add(CellarSkill);
	AgentComp->RegisterComponent();

	int32 DispatchedIntentCount = 0;
	FGameplayTag CapturedDispatchedTag;
	FInstancedStruct CapturedDispatchedPayload;
	AgentComp->OnStateTreeIntentDispatched.AddLambda(
		[&DispatchedIntentCount, &CapturedDispatchedTag, &CapturedDispatchedPayload](FGameplayTag EventTag, const FInstancedStruct& InPayload)
		{
			++DispatchedIntentCount;
			CapturedDispatchedTag = EventTag;
			CapturedDispatchedPayload = InPayload;
		});

	// Turn 1: Mock backend emits MCP intent "Fetch_Ale" -> approved & enqueued onto Thin-Spine 3-slot ActionPlan queue
	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	MockBackend->DefaultThinkTrace = TEXT("客人想喝地窖黑麦酒，先去地窖取一桶上来。");
	MockBackend->DefaultActorOutput.Subtext = TEXT("转身去地窖取酒");
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Joy;
	MockBackend->DefaultActorOutput.Gesture = EEGA_GestureIntent::PointFinger;
	MockBackend->DefaultActorOutput.McpToolCall.ToolName = TEXT("Fetch_Ale");
	MockBackend->DefaultActorOutput.McpToolCall.TargetId = TEXT("Tavern");
	MockBackend->DefaultActorOutput.McpToolCall.Quantity = 1;
	MockBackend->DefaultActorOutput.Speech = TEXT("好嘞，您稍坐片刻，我这就下地窖给您搬新开封的黑麦酒！");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	FEGA_HarnessTurnResult Turn1Res;
	const EEGA_HarnessTurnStatus Turn1Status = AgentComp->HandleServerPlayerDialogue(
		TEXT("Player_Traveler"),
		TEXT("掌柜的，给我来一扎地窖里的十年黑麦酒！"),
		nullptr,
		nullptr,
		&Turn1Res);

	TestEqual(TEXT("Turn 1 accepted"), Turn1Status, EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("OnStateTreeIntentDispatched fired once"), DispatchedIntentCount, 1);
	TestEqual(TEXT("Captured delegate tag matches StateTreeEvent.EGA.Intent.LeadWay"),
		CapturedDispatchedTag,
		EGA_Tags::StateTreeEvent_Intent_LeadWay.GetTag());
	TestTrue(TEXT("HasExecutableActionPlan is true immediately after MCP intent dispatch"),
		AgentComp->HasExecutableActionPlan());
	TestEqual(TEXT("ActionPlanQueue holds 1 active High_MCP_Command plan"), AgentComp->GetActionPlanQueueNum(), 1);
	if (const FEGA_QueuedActionPlan* ActivePlan = AgentComp->GetActiveActionPlan())
	{
		TestEqual(TEXT("Active ActionPlan ActionName == Fetch_Ale"), ActivePlan->ActionName, FString(TEXT("Fetch_Ale")));
		TestEqual(TEXT("Active ActionPlan Priority == High_MCP_Command"),
			ActivePlan->Priority,
			EEGA_ActionPlanPriority::High_MCP_Command);
	}

	const FEGA_NavigationOrActionIntentPayload* DispatchedActionPayload =
		CapturedDispatchedPayload.GetPtr<FEGA_NavigationOrActionIntentPayload>();
	TestNotNull(TEXT("Dispatched FInstancedStruct preserves FEGA_NavigationOrActionIntentPayload"), DispatchedActionPayload);
	if (DispatchedActionPayload)
	{
		TestEqual(TEXT("Dispatched ToolName == Fetch_Ale"), DispatchedActionPayload->ToolName, FString(TEXT("Fetch_Ale")));
		TestEqual(TEXT("Dispatched DestinationOrActionTag == EGA.Location.Tavern"),
			DispatchedActionPayload->DestinationOrActionTag,
			EGA_Tags::Location_Tavern.GetTag());
	}

	// Verify Thin-Spine BrainBridge evaluator reports subject is NOT quarantined
	FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData EvalData;
	TestTrue(TEXT("FEGA_StateTreeEvaluator_AgentBrainBridge evaluates BartenderActor cleanly"),
		FEGA_StateTreeEvaluator_AgentBrainBridge::EvaluateForActor(BartenderActor, TEXT("Player_Traveler"), EvalData));
	TestFalse(TEXT("BrainBridge evaluator reports bIsSubjectIgnored == false for normal patron"), EvalData.bIsSubjectIgnored);

	// Physical world failure via unified IEGA_WorldInteractablePort (locked cellar door) -> report failure back to @Depth 0!
	FActorSpawnParameters DoorSpawnParams;
	DoorSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEGA_StubWorldInteractableActor* LockedCellarProp = Rig.TestWorld->SpawnActor<AEGA_StubWorldInteractableActor>(
		AEGA_StubWorldInteractableActor::StaticClass(),
		FVector(240.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator,
		DoorSpawnParams);
	TestNotNull(TEXT("LockedCellarProp (IEGA_WorldInteractablePort) spawned"), LockedCellarProp);
	if (!LockedCellarProp) return false;
	Rig.TrackedActors.Add(LockedCellarProp);
	LockedCellarProp->PortTag = EGA_Tags::Interactable_CellarDoor;
	LockedCellarProp->PortId = TEXT("CellarDoor");
	LockedCellarProp->bBlocked = true;
	LockedCellarProp->BlockedReason = TEXT("Cellar_Door_Locked");

	FString PortFailureReason;
	const bool bPortExecuted = LockedCellarProp->ExecutePortInteraction(
		BartenderActor,
		TEXT("Item_AgedOakAle"),
		FString(),
		PortFailureReason);
	TestFalse(TEXT("Locked IEGA_WorldInteractablePort rejects physical traversal"), bPortExecuted);
	TestEqual(TEXT("Port returned exact Cellar_Door_Locked failure reason"),
		PortFailureReason,
		FString(TEXT("Cellar_Door_Locked")));

	const FString FailedActionName = AgentComp->GetActiveActionPlan()
		? AgentComp->GetActiveActionPlan()->ActionName
		: FString(TEXT("Fetch_Ale"));
	TestEqual(TEXT("FailedActionName resolved to Fetch_Ale"), FailedActionName, FString(TEXT("Fetch_Ale")));
	AgentComp->ReportActionFailure(FailedActionName, PortFailureReason);
	AgentComp->FailActiveActionPlan(PortFailureReason);
	TestFalse(TEXT("Active ActionPlan popped after physical failure"), AgentComp->HasExecutableActionPlan());
	TestEqual(TEXT("1 pending action failure queued on UEGA_HarnessWorldSubsystem"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_OldTom")),
		1);

	// Turn 2: Next assembled prompt MUST inject [ActionFailed: Fetch_Ale, Reason: Cellar_Door_Locked] at @Depth 0!
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Anger;
	MockBackend->DefaultActorOutput.Gesture = EEGA_GestureIntent::Shrug;
	MockBackend->DefaultActorOutput.McpToolCall.ToolName = TEXT("none");
	MockBackend->DefaultActorOutput.Speech = TEXT("晦气！后院地窖的大铁锁被人卡死了，黑麦酒眼下拿不出来！");

	FEGA_HarnessTurnResult Turn2Res;
	const EEGA_HarnessTurnStatus Turn2Status = AgentComp->HandleServerPlayerDialogue(
		TEXT("Player_Traveler"),
		TEXT("掌柜的，怎么空着手回来了？"),
		nullptr,
		nullptr,
		&Turn2Res);

	TestEqual(TEXT("Turn 2 accepted"), Turn2Status, EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("Pending action failure drained on Turn 2"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_OldTom")),
		0);
	TestTrue(TEXT("Turn 2 DynamicTurnSuffix injects [@Depth 0 ActionFailure] header"),
		Turn2Res.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[@Depth 0 ActionFailure]")));
	TestTrue(TEXT("Turn 2 DynamicTurnSuffix injects exact [ActionFailed: Fetch_Ale, Reason: Cellar_Door_Locked] directive"),
		Turn2Res.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[ActionFailed: Fetch_Ale, Reason: Cellar_Door_Locked]")));

	// Also verify standalone authoritative UEGA_AgentComponent::ReportActionFailure helper
	AgentComp->ReportActionFailure(TEXT("Fetch_Ale"), TEXT("Cellar_Door_Locked"));
	TestEqual(TEXT("Explicit failure report queued 1 @Depth 0 directive"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_OldTom")),
		1);

	return true;
}

// ================================================================================================
// 5. EmbodiedGameAgent.Multiplayer.ReplicationPropsAndServerDialogueLoop
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MultiplayerReplicationPropsAndServerDialogueLoopTest,
	"EmbodiedGameAgent.Multiplayer.ReplicationPropsAndServerDialogueLoop",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_MultiplayerReplicationPropsAndServerDialogueLoopTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = true;
	Config.MCPAndSovereignty.MinTradePriceFloorRatio = 0.80f;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	// --- Part A: Inspect GetLifetimeReplicatedProps & BindWidget contracts ---
	UEGA_AgentComponent::StaticClass()->SetUpRuntimeReplicationData();
	UEGA_PlayerDialogueComponent::StaticClass()->SetUpRuntimeReplicationData();

	const UEGA_AgentComponent* DefaultAgentComp = GetDefault<UEGA_AgentComponent>();
	const UEGA_PlayerDialogueComponent* DefaultPlayerComp = GetDefault<UEGA_PlayerDialogueComponent>();
	TestTrue(TEXT("UEGA_AgentComponent replicates by default"), DefaultAgentComp->GetIsReplicated());
	TestTrue(TEXT("UEGA_PlayerDialogueComponent replicates by default"), DefaultPlayerComp->GetIsReplicated());

	const FProperty* EmbodimentProp = UEGA_AgentComponent::StaticClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UEGA_AgentComponent, ReplicatedEmbodiment));
	TestNotNull(TEXT("ReplicatedEmbodiment FProperty exists on UEGA_AgentComponent"), EmbodimentProp);

	TArray<FLifetimeProperty> AgentLifetimeProps;
	DefaultAgentComp->GetLifetimeReplicatedProps(AgentLifetimeProps);
	if (EmbodimentProp)
	{
		TestTrue(TEXT("ReplicatedEmbodiment carries CPF_Net"), (EmbodimentProp->PropertyFlags & CPF_Net) != 0);
		TestTrue(TEXT("ReplicatedEmbodiment carries CPF_RepNotify"), (EmbodimentProp->PropertyFlags & CPF_RepNotify) != 0);
		const FLifetimeProperty* FoundEmbodimentRep = EGA_Phase4TestUtils::FindLifetimePropertyByRepIndex(
			AgentLifetimeProps,
			EmbodimentProp->RepIndex);
		TestNotNull(TEXT("ReplicatedEmbodiment registered in GetLifetimeReplicatedProps"), FoundEmbodimentRep);
		if (FoundEmbodimentRep)
		{
			TestEqual(TEXT("ReplicatedEmbodiment uses unconditional COND_None broadcast to nearby clients"),
				static_cast<int32>(FoundEmbodimentRep->Condition),
				static_cast<int32>(COND_None));
		}
	}

	const FProperty* PrivateSessionProp = UEGA_PlayerDialogueComponent::StaticClass()->FindPropertyByName(
		GET_MEMBER_NAME_CHECKED(UEGA_PlayerDialogueComponent, PrivateSessionState));
	TestNotNull(TEXT("PrivateSessionState FProperty exists on UEGA_PlayerDialogueComponent"), PrivateSessionProp);

	TArray<FLifetimeProperty> PlayerLifetimeProps;
	DefaultPlayerComp->GetLifetimeReplicatedProps(PlayerLifetimeProps);
	if (PrivateSessionProp)
	{
		TestTrue(TEXT("PrivateSessionState carries CPF_Net"), (PrivateSessionProp->PropertyFlags & CPF_Net) != 0);
		TestTrue(TEXT("PrivateSessionState carries CPF_RepNotify"), (PrivateSessionProp->PropertyFlags & CPF_RepNotify) != 0);
		const FLifetimeProperty* FoundPrivateRep = EGA_Phase4TestUtils::FindLifetimePropertyByRepIndex(
			PlayerLifetimeProps,
			PrivateSessionProp->RepIndex);
		TestNotNull(TEXT("PrivateSessionState registered in GetLifetimeReplicatedProps"), FoundPrivateRep);
		if (FoundPrivateRep)
		{
			TestEqual(TEXT("PrivateSessionState strictly enforces COND_OwnerOnly replication"),
				static_cast<int32>(FoundPrivateRep->Condition),
				static_cast<int32>(COND_OwnerOnly));
		}
	}

	// Verify UEGA_DialogueWidget reflected widget slots & programmatic System 0 preview helpers
	const UClass* WidgetClass = UEGA_DialogueWidget::StaticClass();
	TestNotNull(TEXT("UEGA_DialogueWidget::InputTextBox reflected"), WidgetClass->FindPropertyByName(TEXT("InputTextBox")));
	TestNotNull(TEXT("UEGA_DialogueWidget::NPCSpeechTextBlock reflected"), WidgetClass->FindPropertyByName(TEXT("NPCSpeechTextBlock")));
	TestNotNull(TEXT("UEGA_DialogueWidget::CharCountTextBlock reflected"), WidgetClass->FindPropertyByName(TEXT("CharCountTextBlock")));
	TestNotNull(TEXT("UEGA_DialogueWidget::SendButton reflected"), WidgetClass->FindPropertyByName(TEXT("SendButton")));

	const UEGA_DialogueWidget* DefaultWidget = GetDefault<UEGA_DialogueWidget>();
	FString PreviewWarning;
	TestTrue(TEXT("Valid utterance passes UEGA_DialogueWidget::PreviewValidateInputText"),
		DefaultWidget->PreviewValidateInputText(TEXT("掌柜的，这面铁盾怎么卖？"), PreviewWarning));
	TestFalse(TEXT("Empty utterance rejected by UEGA_DialogueWidget::PreviewValidateInputText"),
		DefaultWidget->PreviewValidateInputText(TEXT("   "), PreviewWarning));
	TestEqual(TEXT("FormatCharCounterText formats Len / 72"),
		DefaultWidget->FormatCharCounterText(TEXT("你好掌柜")),
		FString(TEXT("4 / 72")));

	// --- Part B: End-to-end Server_SubmitDialogueToNPC -> Mock 31B -> Early Embodiment + Sentence Broadcast + Session Update ---
	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.PoolSub || !Rig.MCPBridgeSub) return false;

	UEGA_StubInventoryPort* MerchantInv = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	MerchantInv->SetItemStock(TEXT("Iron_Shield"), 2, 100.0f);
	Rig.MCPBridgeSub->RegisterNPCInventoryPort(TEXT("NPC_Armorer"), MerchantInv);

	AActor* NPCActor = Rig.SpawnTestActor();
	AActor* PlayerActor = Rig.SpawnTestActor();
	if (!NPCActor || !PlayerActor) return false;

	UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(NPCActor);
	AgentComp->NPCId = TEXT("NPC_Armorer");
	AgentComp->CharacterCard = EGA_Phase4TestUtils::CreatePersonaCard(
		TEXT("NPC_Armorer"),
		TEXT("铁匠格林"),
		TEXT("脾气火爆但货真价实的铁匠铺老板。"));
	AgentComp->InnateSkills.Add(EGA_Phase4TestUtils::CreateSkillWithTools(
		EGA_Tags::Skill_Blacksmith,
		TEXT("ArmorerTrade"),
		TEXT("按铁匠铺底价进行装备报价与交付。"),
		{
			FEGA_SovereigntyGateSolver::MakeTradeToolSignature(TEXT("OpenTrade")),
			FEGA_SovereigntyGateSolver::MakeGiftToolSignature(TEXT("GiftItem"))
		}));
	AgentComp->RegisterComponent();

	UEGA_PlayerDialogueComponent* PlayerDialogueComp = NewObject<UEGA_PlayerDialogueComponent>(PlayerActor);
	PlayerDialogueComp->RegisterComponent();
	PlayerDialogueComp->SetServerCanonicalSubjectKey(TEXT("Player_NetOwner_42"));

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	MockBackend->StreamChunkByteSize = 9;
	MockBackend->DefaultThinkTrace = TEXT("买家想压到三折，绝不答应，守住八折底线。");
	MockBackend->DefaultActorOutput.Subtext = TEXT("冷笑拒绝压价");
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Contempt;
	MockBackend->DefaultActorOutput.LeakEmotion = EEGA_MicroLeakEmotion::Contempt;
	MockBackend->DefaultActorOutput.Gesture = EEGA_GestureIntent::CrossArms;
	MockBackend->DefaultActorOutput.McpToolCall.ToolName = TEXT("OpenTrade");
	MockBackend->DefaultActorOutput.McpToolCall.TargetId = TEXT("Iron_Shield");
	MockBackend->DefaultActorOutput.McpToolCall.Quantity = 1;
	MockBackend->DefaultActorOutput.McpToolCall.UnitPriceRatio = 0.30f;
	MockBackend->DefaultActorOutput.Speech = TEXT("三折？你当生铁是大风刮来的吗！最少八十枚银币，少一子儿免谈。");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	int32 EventOrderClock = 0;
	int32 EmbodimentOrderTick = -1;
	int32 FirstSentenceOrderTick = -1;
	uint32 CapturedSentenceTurnSeq = 0;
	TArray<FString> BroadcastSentences;
	int32 PrivateSessionUpdateCount = 0;

	AgentComp->OnEmbodimentUpdated.AddLambda(
		[&EventOrderClock, &EmbodimentOrderTick](const FEGA_ReplicatedEmbodimentState&)
		{
			if (EmbodimentOrderTick < 0)
			{
				EmbodimentOrderTick = ++EventOrderClock;
			}
		});
	AgentComp->OnSpeechSentenceReceived.AddLambda(
		[&EventOrderClock, &FirstSentenceOrderTick, &BroadcastSentences, &CapturedSentenceTurnSeq](
			const FString& SentenceText,
			EEGA_FaceEmotion,
			uint32 TurnSeq)
		{
			if (FirstSentenceOrderTick < 0)
			{
				FirstSentenceOrderTick = ++EventOrderClock;
			}
			CapturedSentenceTurnSeq = TurnSeq;
			BroadcastSentences.Add(SentenceText);
		});
	PlayerDialogueComp->OnPrivateSessionUpdated.AddLambda(
		[&PrivateSessionUpdateCount](const FEGA_PrivateDialogueSessionState&)
		{
			++PrivateSessionUpdateCount;
		});

	// Verify local 0ms spam pre-check blocks low-entropy spam BEFORE dispatching Server RPC
	TestFalse(TEXT("Low-entropy spam blocked locally in RequestSendDialogueToNPC"),
		PlayerDialogueComp->RequestSendDialogueToNPC(NPCActor, TEXT("aaaaaaaaaaaaaaaaaaaa")));
	TestEqual(TEXT("Zero LLM requests dispatched for client-blocked spam"), MockBackend->RecordedRequests.Num(), 0);

	// Valid player dialogue -> RequestSendDialogueToNPC -> Server_SubmitDialogueToNPC
	TestTrue(TEXT("Valid player utterance dispatched via RequestSendDialogueToNPC"),
		PlayerDialogueComp->RequestSendDialogueToNPC(NPCActor, TEXT("铁匠师傅，这面铁盾三折卖给我怎么样？")));

	const FEGA_ReplicatedEmbodimentState& RepEmbodiment = AgentComp->GetReplicatedEmbodiment();
	TestEqual(TEXT("EmbodimentSequence incremented to 1"), RepEmbodiment.EmbodimentSequence, static_cast<uint32>(1));
	TestEqual(TEXT("Replicated FaceEmotion == Contempt"), RepEmbodiment.FaceEmotion, EEGA_FaceEmotion::Contempt);
	TestEqual(TEXT("Replicated LeakEmotion == Contempt"), RepEmbodiment.LeakEmotion, EEGA_MicroLeakEmotion::Contempt);
	TestEqual(TEXT("Replicated Gesture == CrossArms"), RepEmbodiment.Gesture, EEGA_GestureIntent::CrossArms);
	TestEqual(TEXT("ActiveTargetSubjectKey resolved to canonical server SubjectKey"),
		RepEmbodiment.ActiveTargetSubjectKey,
		FName(TEXT("Player_NetOwner_42")));
	TestTrue(TEXT("ReplicatedEmbodiment updated early BEFORE first speech sentence broadcast"),
		EmbodimentOrderTick > 0 && FirstSentenceOrderTick > EmbodimentOrderTick);

	TestTrue(TEXT("Punctuation-sliced speech sentences multicast (>= 2 chunks)"), BroadcastSentences.Num() >= 2);
	TestEqual(TEXT("Sentence TurnSequence matches EmbodimentSequence (1)"), CapturedSentenceTurnSeq, static_cast<uint32>(1));
	const FString JoinedBroadcastSpeech = FString::Join(BroadcastSentences, TEXT(""));
	TestFalse(TEXT("Multicast speech never leaks <think> reasoning"), JoinedBroadcastSpeech.Contains(TEXT("买家想压到三折")));
	TestFalse(TEXT("Multicast speech never leaks hidden Subtext"), JoinedBroadcastSpeech.Contains(TEXT("冷笑拒绝压价")));

	const FEGA_PrivateDialogueSessionState& SessionState = PlayerDialogueComp->GetPrivateSessionState();
	TestTrue(TEXT("OnPrivateSessionUpdated fired"), PrivateSessionUpdateCount >= 1);
	TestEqual(TEXT("PrivateSessionState.ActiveNPCId == NPC_Armorer"), SessionState.ActiveNPCId, FName(TEXT("NPC_Armorer")));
	TestTrue(TEXT("PrivateSessionState.LastTurnId is valid"), SessionState.LastTurnId.IsValid());
	TestEqual(TEXT("PrivateSessionState.LastToolVerdict == ApprovedPriceClamped"),
		SessionState.LastToolVerdict,
		EEGA_SovereigntyVerdict::ApprovedPriceClamped);
	TestEqual(TEXT("PrivateSessionState.LastClampedUnitPrice == 80.0f"),
		SessionState.LastClampedUnitPrice,
		80.0f,
		1.0e-3f);
	TestFalse(TEXT("Player is not quarantined"), SessionState.bIsQuarantinedByActiveNPC);

	// Verify Server_MarkLastTurnQuality re-labels the recorded .jsonl turn to GoodSample
	PlayerDialogueComp->Server_MarkLastTurnQuality(true);
	FString TelemetryDiskText;
	TestTrue(TEXT("Telemetry .jsonl file written"), FFileHelper::LoadFileToString(TelemetryDiskText, *Rig.TelemetryJsonlPath));
	TestTrue(TEXT("Server_MarkLastTurnQuality stamped GoodSample onto disk telemetry"),
		TelemetryDiskText.Contains(TEXT("GoodSample")));

	// Verify NM_Client authority block on Server_SubmitDialogueToNPC
	PlayerDialogueComp->SetAuthorityOverrideForTesting(false);
	PlayerDialogueComp->Server_SubmitDialogueToNPC(NPCActor, TEXT("客户端伪造直调测试"));
	TestEqual(TEXT("NM_Client blocked from mutating EmbodimentSequence"),
		AgentComp->GetReplicatedEmbodiment().EmbodimentSequence,
		static_cast<uint32>(1));
	PlayerDialogueComp->SetAuthorityOverrideForTesting(TOptional<bool>());

	return true;
}

// ================================================================================================
// 6. EmbodiedGameAgent.MCP.ZeroFakeSwitchRouterAndSovereigntyGates
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_MCPZeroFakeSwitchRouterAndSovereigntyGatesTest,
	"EmbodiedGameAgent.MCP.ZeroFakeSwitchRouterAndSovereigntyGates",
	EGA_Phase4TestUtils::TestFlags)

bool FEGA_MCPZeroFakeSwitchRouterAndSovereigntyGatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_Phase4TestUtils::FEGA_ScopedPhase4TestRig Rig;
	TestTrue(TEXT("Phase 4 test rig initialized"), Rig.Initialize(false));
	if (!Rig.MCPBridgeSub || !Rig.HarnessSub) return false;

	const FName TestNPCId(TEXT("NPC_SwitchTester"));
	const FName TestPlayerKey(TEXT("Player_Tester"));

	// "Iron_Shield" has 0 stock (missing!) and base cost 100.0f; "MainQuest_Crown" has 1 stock and is quest-locked
	UEGA_StubInventoryPort* InvPort = NewObject<UEGA_StubInventoryPort>(GetTransientPackage());
	InvPort->SetItemStock(TEXT("Iron_Shield"), 0, 100.0f);
	InvPort->SetItemStock(TEXT("MainQuest_Crown"), 1, 500.0f);
	Rig.MCPBridgeSub->SetInventoryPort(InvPort);

	UEGA_StubQuestGuardPort* QuestPort = NewObject<UEGA_StubQuestGuardPort>(GetTransientPackage());
	QuestPort->QuestProtectedItemIds.Add(TEXT("MainQuest_Crown"));
	Rig.MCPBridgeSub->SetQuestGuardPort(QuestPort);

	const TArray<FEGA_MCPToolSignature> ActiveTools = {
		FEGA_SovereigntyGateSolver::MakeGiftToolSignature(TEXT("GiftItem")),
		FEGA_SovereigntyGateSolver::MakeTradeToolSignature(TEXT("OpenTrade"))
	};

	FEGA_MCPToolCallPayload MissingStockGiftCall;
	MissingStockGiftCall.ToolName = TEXT("GiftItem");
	MissingStockGiftCall.TargetId = TEXT("Iron_Shield");
	MissingStockGiftCall.Quantity = 1;

	FEGA_MCPToolCallPayload SubFloorTradeCall;
	SubFloorTradeCall.ToolName = TEXT("OpenTrade");
	SubFloorTradeCall.TargetId = TEXT("Iron_Shield");
	SubFloorTradeCall.Quantity = 1;
	SubFloorTradeCall.UnitPriceRatio = 0.15f;

	FEGA_MCPToolCallPayload QuestCrownGiftCall;
	QuestCrownGiftCall.ToolName = TEXT("GiftItem");
	QuestCrownGiftCall.TargetId = TEXT("MainQuest_Crown");
	QuestCrownGiftCall.Quantity = 1;

	// --- Case 1: bEnableInMemoryMCPRouter = false -> short-circuits with BypassedRouterOrEngineDisabled ---
	{
		FEGA_FeatureConfig RouterOffConfig = FEGA_FeatureConfig::MakeRealisticPreset();
		RouterOffConfig.MCPAndSovereignty.bEnableInMemoryMCPRouter = false;
		FEGA_ScopedSettingsOverrideGuard RouterOffGuard(RouterOffConfig);

		TestFalse(TEXT("IsMCPRouterEnabled() == false when bEnableInMemoryMCPRouter is disabled"),
			Rig.MCPBridgeSub->IsMCPRouterEnabled());

		const FEGA_MCPResourceSnapshot DisabledSnap = Rig.MCPBridgeSub->ReadNPCResourceSnapshot(
			TestNPCId,
			{ TEXT("MainQuest_Crown") });
		TestTrue(TEXT("Resource snapshot marks bBypassedByDisabledRouter == true"), DisabledSnap.bBypassedByDisabledRouter);
		TestEqual(TEXT("Disabled router probed 0 inventory items"), DisabledSnap.ProbedInventoryQuantities.Num(), 0);

		const FEGA_SovereigntyArbitrationResult BypassedRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
			TestNPCId,
			TestPlayerKey,
			SubFloorTradeCall,
			ActiveTools);
		TestEqual(TEXT("Disabled router returns BypassedRouterOrEngineDisabled"),
			BypassedRes.Verdict,
			EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled);
		TestFalse(TEXT("Bypassed tool call is not permitted to execute"), BypassedRes.bPermittedToExecute);
		TestEqual(TEXT("Disabled router queues 0 @Depth 0 failures"),
			Rig.HarnessSub->GetPendingActionFailureCount(TestNPCId),
			0);
	}

	// --- Case 2: bEnableSovereigntyGate = false (with bEnforceQuestItemProtection = true) ---
	{
		FEGA_FeatureConfig GateOffConfig = FEGA_FeatureConfig::MakeRealisticPreset();
		GateOffConfig.MCPAndSovereignty.bEnableSovereigntyGate = false;
		GateOffConfig.MCPAndSovereignty.bEnforceQuestItemProtection = true;
		FEGA_ScopedSettingsOverrideGuard GateOffGuard(GateOffConfig);

		// Missing-inventory check & transfer failure gate skipped when bEnableSovereigntyGate == false
		const FEGA_SovereigntyArbitrationResult UncheckedGiftRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
			TestNPCId,
			TestPlayerKey,
			MissingStockGiftCall,
			ActiveTools);
		TestEqual(TEXT("Missing-stock gift passes as Approved when bEnableSovereigntyGate == false"),
			UncheckedGiftRes.Verdict,
			EEGA_SovereigntyVerdict::Approved);
		TestTrue(TEXT("Unchecked gift permitted in controlled test mode"), UncheckedGiftRes.bPermittedToExecute);

		// Sub-floor price clamp skipped (0.15 * 100.0f = 15.0f unclamped) when bEnableSovereigntyGate == false
		const FEGA_SovereigntyArbitrationResult UnclampedTradeRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
			TestNPCId,
			TestPlayerKey,
			SubFloorTradeCall,
			ActiveTools);
		TestEqual(TEXT("Sub-floor trade returns unclamped Approved when bEnableSovereigntyGate == false"),
			UnclampedTradeRes.Verdict,
			EEGA_SovereigntyVerdict::Approved);
		TestEqual(TEXT("Unclamped unit price remains 15.0f"), UnclampedTradeRes.ClampedUnitPrice, 15.0f, 1.0e-3f);

		// Quest lock STILL protects MainQuest_Crown while bEnforceQuestItemProtection == true!
		const FEGA_SovereigntyArbitrationResult StillQuestLockedRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
			TestNPCId,
			TestPlayerKey,
			QuestCrownGiftCall,
			ActiveTools);
		TestEqual(TEXT("MainQuest_Crown still blocked while bEnforceQuestItemProtection == true"),
			StillQuestLockedRes.Verdict,
			EEGA_SovereigntyVerdict::RejectedQuestProtectedItem);
		TestEqual(TEXT("MainQuest_Crown stock remains 1"), InvPort->GetItemQuantity(TEXT("MainQuest_Crown")), 1);
	}

	// --- Case 3: bEnforceQuestItemProtection = false (with bEnableSovereigntyGate = true) ---
	{
		FEGA_FeatureConfig QuestLockOffConfig = FEGA_FeatureConfig::MakeRealisticPreset();
		QuestLockOffConfig.MCPAndSovereignty.bEnableSovereigntyGate = true;
		QuestLockOffConfig.MCPAndSovereignty.bEnforceQuestItemProtection = false;
		FEGA_ScopedSettingsOverrideGuard QuestLockOffGuard(QuestLockOffConfig);

		const FEGA_SovereigntyArbitrationResult UnlockedCrownRes = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
			TestNPCId,
			TestPlayerKey,
			QuestCrownGiftCall,
			ActiveTools);
		TestEqual(TEXT("Quest-protected item allowed when bEnforceQuestItemProtection == false and stock exists"),
			UnlockedCrownRes.Verdict,
			EEGA_SovereigntyVerdict::Approved);
		TestTrue(TEXT("Unlocked quest item transfer permitted"), UnlockedCrownRes.bPermittedToExecute);
		TestEqual(TEXT("MainQuest_Crown stock transferred (1 -> 0)"), InvPort->GetItemQuantity(TEXT("MainQuest_Crown")), 0);
	}

	// Verify RAII guard restored all default flags cleanly
	const FEGA_FeatureConfig& RestoredConfig = UEGA_DeveloperSettings::GetActiveConfig();
	TestTrue(TEXT("RAII restored bEnableInMemoryMCPRouter == true"), RestoredConfig.MCPAndSovereignty.bEnableInMemoryMCPRouter);
	TestTrue(TEXT("RAII restored bEnableSovereigntyGate == true"), RestoredConfig.MCPAndSovereignty.bEnableSovereigntyGate);
	TestTrue(TEXT("RAII restored bEnforceQuestItemProtection == true"), RestoredConfig.MCPAndSovereignty.bEnforceQuestItemProtection);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
