// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Containers/StringConv.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Solvers/EGA_TelemetryLogger.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_Phase3TestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	/**
	 * RAII Phase 3 test rig honoring AGENTS.md Pitfall #1:
	 * - UGameInstanceSubsystem (UEGA_MemorySubsystem, UEGA_InferencePoolSubsystem) uses UGameInstance* as Outer.
	 * - UWorldSubsystem (UEGA_HarnessWorldSubsystem) uses a clean transient UWorld* (EWorldType::Game) as Outer,
	 *   linked via SetGameInstance(TestGI.Get()) so GetWorld()->GetGameInstance() resolves both GI subsystems natively.
	 * - Isolated per-test SQLite .db and .jsonl paths under Saved/EGA/Tests_<Guid>/ are purged on scope exit.
	 */
	struct FEGA_ScopedPhase3TestRig final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;

		FEGA_ScopedPhase3TestRig() = default;
		FEGA_ScopedPhase3TestRig(const FEGA_ScopedPhase3TestRig&) = delete;
		FEGA_ScopedPhase3TestRig& operator=(const FEGA_ScopedPhase3TestRig&) = delete;

		bool Initialize(bool bOpenIsolatedMemoryDb = true)
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/Trajectory_Seed.jsonl");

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

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_Phase3World_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			if (!HarnessSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("Session_%s"), *GuidToken));
			return true;
		}

		~FEGA_ScopedPhase3TestRig()
		{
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

	static UEGA_CharacterCardDataAsset* CreateBartenderCharacterCard()
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		Card->NpcId = TEXT("NPC_Bartender");
		Card->DisplayName = FText::FromString(TEXT("老汤姆"));
		Card->CorePersona = TEXT("老汤姆是橡木桶酒馆掌柜，老成持重、说话利落，最痛恨赊账闹事之徒。");

		FEGA_PersonaOverrideRule BankruptRule;
		BankruptRule.ConditionTag = EGA_Tags::State_Bankrupt;
		BankruptRule.OverridePromptSnippet = TEXT("近期酒馆周转拮据，老汤姆对银钱分外敏感。");
		BankruptRule.Priority = 10;
		Card->PersonaOverrideRules.Add(BankruptRule);

		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_Public);
		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_TavernStaff);
		return Card;
	}

	static UEGA_SkillDataAsset* CreateTestSkillWithFourTools(
		FGameplayTag InSkillTag,
		const FString& InPrefix,
		const FString& InSOP)
	{
		UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
		Skill->SkillTag = InSkillTag;
		Skill->DisplayName = FText::FromString(InPrefix);
		Skill->SOPInstruction = InSOP;

		const FGameplayTag IntentTags[4] = {
			EGA_Tags::StateTreeEvent_Intent_Trade,
			EGA_Tags::StateTreeEvent_Intent_GiftItem,
			EGA_Tags::StateTreeEvent_Intent_LeadWay,
			EGA_Tags::StateTreeEvent_Intent_Dismiss
		};

		for (int32 ToolIdx = 0; ToolIdx < 4; ++ToolIdx)
		{
			FEGA_MCPToolSignature Sig;
			Sig.ToolName = FString::Printf(TEXT("%s_Tool_%d"), *InPrefix, ToolIdx + 1);
			Sig.Description = FString::Printf(TEXT("Execute %s operation #%d"), *InPrefix, ToolIdx + 1);
			Sig.IntentEventTag = IntentTags[ToolIdx];

			FEGA_MCPToolParamDescriptor Param;
			Param.ParamName = TEXT("TargetId");
			Param.ParamType = TEXT("string");
			Param.Description = TEXT("Target identifier");
			Param.bRequired = true;
			Sig.Parameters.Add(Param);

			Skill->ToolSignatures.Add(Sig);
		}
		return Skill;
	}

	static int32 FindFirstThreeByteUtf8Offset(TConstArrayView<uint8> Bytes, int32 StartOffset = 0)
	{
		for (int32 Index = FMath::Max(0, StartOffset); Index + 2 < Bytes.Num(); ++Index)
		{
			if ((Bytes[Index] & 0xF0u) == 0xE0u
				&& (Bytes[Index + 1] & 0xC0u) == 0x80u
				&& (Bytes[Index + 2] & 0xC0u) == 0x80u)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}
}

// ================================================================================================
// 1. EmbodiedGameAgent.Harness.EightSlotPrefixCacheAndIsolationWall
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_HarnessEightSlotPrefixCacheAndIsolationWallTest,
	"EmbodiedGameAgent.Harness.EightSlotPrefixCacheAndIsolationWall",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_HarnessEightSlotPrefixCacheAndIsolationWallTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.MaxSlidingContextTurns = 4;
	Config.HarnessAndLorebook.MaxActiveMCPTools = 8;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	UEGA_CharacterCardDataAsset* BartenderCard = EGA_Phase3TestUtils::CreateBartenderCharacterCard();
	UEGA_LorebookDataAsset* Lorebook = NewObject<UEGA_LorebookDataAsset>(GetTransientPackage());

	// Authorized Blue-Light static regional entry (Slot 3)
	FEGA_LorebookEntry TavernStaticEntry;
	TavernStaticEntry.EntryId = TEXT("Tavern_StaticCurfewRule");
	TavernStaticEntry.bAlwaysActiveBlueLight = true;
	TavernStaticEntry.RegionTags.AddTag(EGA_Tags::Location_Tavern);
	TavernStaticEntry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
	TavernStaticEntry.ContentSnippet = TEXT("橡木桶酒馆每逢宵禁只留后门小窗迎客。");
	TavernStaticEntry.TokenPriority = 20;
	Lorebook->Entries.Add(TavernStaticEntry);

	// Unauthorized Blue-Light entry requiring EGA.Knowledge.TownGuard (MUST be blocked!)
	FEGA_LorebookEntry GuardSecretBlueEntry;
	GuardSecretBlueEntry.EntryId = TEXT("Guard_Cipher_Secret");
	GuardSecretBlueEntry.bAlwaysActiveBlueLight = true;
	GuardSecretBlueEntry.RegionTags.AddTag(EGA_Tags::Location_Tavern);
	GuardSecretBlueEntry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard);
	GuardSecretBlueEntry.ContentSnippet = TEXT("卫兵绝密巡夜暗语：寒鸦三鸣。");
	GuardSecretBlueEntry.TokenPriority = 50;
	Lorebook->Entries.Add(GuardSecretBlueEntry);

	// Authorized Green-Light keyword entry requiring EGA.Knowledge.TavernStaff (Slot 4)
	FEGA_LorebookEntry CellarStaffEntry;
	CellarStaffEntry.EntryId = TEXT("Tavern_CellarOakCask");
	CellarStaffEntry.bAlwaysActiveBlueLight = false;
	CellarStaffEntry.GreenLightKeywords = { TEXT("地窖"), TEXT("黑麦酒") };
	CellarStaffEntry.RegionTags.AddTag(EGA_Tags::Location_Tavern);
	CellarStaffEntry.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_TavernStaff);
	CellarStaffEntry.ContentSnippet = TEXT("地窖第三排橡木桶存着十年份黑麦酒。");
	CellarStaffEntry.TokenPriority = 30;
	Lorebook->Entries.Add(CellarStaffEntry);

	// Unauthorized Green-Light murder clue requiring EGA.Knowledge.MurderClue (MUST be blocked even when keyword matches!)
	FEGA_LorebookEntry UnauthorizedMurderClue;
	UnauthorizedMurderClue.EntryId = TEXT("Forbidden_WellDaggerClue");
	UnauthorizedMurderClue.bAlwaysActiveBlueLight = false;
	UnauthorizedMurderClue.GreenLightKeywords = { TEXT("地窖"), TEXT("匕首"), TEXT("真凶") };
	UnauthorizedMurderClue.RegionTags.AddTag(EGA_Tags::Location_Tavern);
	UnauthorizedMurderClue.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_MurderClue);
	UnauthorizedMurderClue.ContentSnippet = TEXT("绝密凶案真相：带毒银匕首沉在枯井暗格里。");
	UnauthorizedMurderClue.TokenPriority = 100;
	Lorebook->Entries.Add(UnauthorizedMurderClue);

	// Mount 3 skills x 4 tools each = 12 candidate tools -> MUST hard-cap at <= 8!
	UEGA_SkillDataAsset* SkillBartender = EGA_Phase3TestUtils::CreateTestSkillWithFourTools(
		EGA_Tags::Skill_Bartender,
		TEXT("Bartender"),
		TEXT("招待酒客、核对酒水存量并维持吧台秩序。"));
	UEGA_SkillDataAsset* SkillMerchant = EGA_Phase3TestUtils::CreateTestSkillWithFourTools(
		EGA_Tags::Skill_MerchantHaggle,
		TEXT("Merchant"),
		TEXT("围绕底价理性议价，严禁亏本贱卖。"));
	UEGA_SkillDataAsset* SkillInterrogate = EGA_Phase3TestUtils::CreateTestSkillWithFourTools(
		EGA_Tags::Skill_GuardInterrogation,
		TEXT("Interrogate"),
		TEXT("盘问可疑外乡人来历与随身证物。"));

	// --- Assemble Turn 1 ---
	FEGA_PromptAssemblyContext CtxTurn1;
	CtxTurn1.CharacterCard = BartenderCard;
	CtxTurn1.Lorebook = Lorebook;
	CtxTurn1.MountedSkills = { SkillBartender, SkillMerchant, SkillInterrogate };
	CtxTurn1.ActiveNPCStateTags.AddTag(EGA_Tags::State_Bankrupt);
	CtxTurn1.CurrentLocationTag = EGA_Tags::Location_Tavern;
	CtxTurn1.TimeWeatherSnapshot = TEXT("Day 1 21:30 | HeavyRain");
	CtxTurn1.SanitizedSandwichPlayerInput = TEXT("掌柜的，地窖里有黑麦酒吗？另外你见过真凶的匕首吗？");

	const FEGA_AssembledPromptBundle BundleTurn1 = FEGA_PromptAssembler::AssembleActorDialoguePrompt(CtxTurn1, Config);
	TestFalse(TEXT("Turn 1 prompt was not bypassed"), BundleTurn1.bBypassedByDisabledEngine);
	TestEqual(TEXT("Hard cap enforces <= 8 active MCP tools despite 12 mounted (3x4)"), BundleTurn1.ActiveToolSignatures.Num(), 8);
	TestTrue(TEXT("ActiveToolSignatures respects HardMaxActiveMCPTools"),
		BundleTurn1.ActiveToolSignatures.Num() <= FEGA_PromptAssembler::HardMaxActiveMCPTools);
	TestFalse(TEXT("9th tool (Interrogate_Tool_1) excluded from dynamic suffix"),
		BundleTurn1.DynamicTurnSuffix.Contains(TEXT("Interrogate_Tool_1")));

	// Verify Lorebook permission masking on Turn 1
	TestTrue(TEXT("Authorized Blue-Light lore present in StaticCachePrefix"),
		BundleTurn1.StaticCachePrefix.Contains(TEXT("橡木桶酒馆每逢宵禁只留后门小窗迎客")));
	TestFalse(TEXT("Unauthorized Guard Blue-Light lore blocked from StaticCachePrefix"),
		BundleTurn1.StaticCachePrefix.Contains(TEXT("寒鸦三鸣")));
	TestTrue(TEXT("Authorized Staff Green-Light keyword lore injected into DynamicTurnSuffix"),
		BundleTurn1.DynamicTurnSuffix.Contains(TEXT("十年份黑麦酒")));
	TestFalse(TEXT("Unauthorized MurderClue lore blocked from StaticCachePrefix"),
		BundleTurn1.StaticCachePrefix.Contains(TEXT("带毒银匕首")));
	TestFalse(TEXT("Unauthorized MurderClue lore blocked from DynamicTurnSuffix despite keyword hit"),
		BundleTurn1.DynamicTurnSuffix.Contains(TEXT("带毒银匕首")));

	// --- Assemble Turn 2 (6 historical turns with attempted <think> & [Subtext:...] pollution + updated surroundings/memory) ---
	FEGA_PromptAssemblyContext CtxTurn2 = CtxTurn1;
	CtxTurn2.TimeWeatherSnapshot = TEXT("Day 1 22:15 | ThunderStorm");
	CtxTurn2.HeldEvidenceDescription = TEXT("染血碎布片 (后巷木箱钩破)");
	CtxTurn2.PlayerAppearanceTags.AddTag(EGA_Tags::Appearance_RedCloak);
	CtxTurn2.SanitizedSandwichPlayerInput = TEXT("这片染血碎布你眼熟吗？");

	FEGA_EpisodicMemorySlot WitnessSlot;
	WitnessSlot.NPCId = TEXT("NPC_Bartender");
	WitnessSlot.SlotIndex = 0;
	WitnessSlot.EventId = TEXT("Alley_SuspiciousCloak_Day1");
	WitnessSlot.SubjectKey = TEXT("Player_Stranger");
	WitnessSlot.SummaryText = TEXT("看见红斗篷旅人从后巷匆忙折返");
	WitnessSlot.InitialImportance = 82.0f;
	WitnessSlot.CurrentRetentionScore = 82.0f;
	WitnessSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	CtxTurn2.EpisodicSlots.Add(WitnessSlot);

	for (int32 TurnIdx = 1; TurnIdx <= 6; ++TurnIdx)
	{
		FEGA_DialogueTurnRecord TurnRec;
		TurnRec.TurnIndex = TurnIdx;
		TurnRec.SpeakerId = TEXT("NPC_Bartender");
		TurnRec.VisibleSpeech = FString::Printf(
			TEXT("<think>绝密思考链_%d</think>[Subtext:隐藏潜台词_%d] 第%d轮公开可见对话内容。"),
			TurnIdx,
			TurnIdx,
			TurnIdx);
		CtxTurn2.SlidingHistory.Add(TurnRec);
	}

	const FEGA_AssembledPromptBundle BundleTurn2 = FEGA_PromptAssembler::AssembleActorDialoguePrompt(CtxTurn2, Config);

	// 1) Byte-identical StaticCachePrefix (Slots 1-3) across consecutive turns!
	const FTCHARToUTF8 PrefixUtf8Turn1(*BundleTurn1.StaticCachePrefix);
	const FTCHARToUTF8 PrefixUtf8Turn2(*BundleTurn2.StaticCachePrefix);
	TestEqual(TEXT("StaticCachePrefix UTF-8 byte length identical across Turn 1 and Turn 2"),
		PrefixUtf8Turn1.Length(),
		PrefixUtf8Turn2.Length());
	const bool bByteIdentical = (PrefixUtf8Turn1.Length() == PrefixUtf8Turn2.Length())
		&& (FMemory::Memcmp(PrefixUtf8Turn1.Get(), PrefixUtf8Turn2.Get(), PrefixUtf8Turn1.Length()) == 0);
	TestTrue(TEXT("StaticCachePrefix (Slots 1-3) is 100% byte-identical across turns"), bByteIdentical);
	TestNotEqual(TEXT("DynamicTurnSuffix (Slots 4-8) updates per turn"), BundleTurn1.DynamicTurnSuffix, BundleTurn2.DynamicTurnSuffix);

	// 2) Sliding history trims strictly to last 4 turns (Turns 3..6 kept, Turns 1..2 FIFO-evicted)
	TestEqual(TEXT("RetainedSlidingTurnCount strictly capped to 4"), BundleTurn2.RetainedSlidingTurnCount, 4);
	TestFalse(TEXT("Evicted Turn #1 absent from DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("第1轮公开可见对话内容")));
	TestFalse(TEXT("Evicted Turn #2 absent from DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("第2轮公开可见对话内容")));
	TestTrue(TEXT("Retained Turn #3 present in DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("第3轮公开可见对话内容")));
	TestTrue(TEXT("Retained Turn #6 present in DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("第6轮公开可见对话内容")));

	// 3) Context Isolation Wall: <think> and Subtext NEVER leak into assembled history!
	TestFalse(TEXT("No <think> tag leaked into DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("<think>")));
	TestFalse(TEXT("No reasoning trace content leaked into DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("绝密思考链")));
	TestFalse(TEXT("No hidden Subtext content leaked into DynamicTurnSuffix"), BundleTurn2.DynamicTurnSuffix.Contains(TEXT("隐藏潜台词")));

	// 4) End-to-end Harness 5-turn run verifying live SlidingHistory cap (4) & Subtext/<think> isolation
	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	MockBackend->DefaultThinkTrace = TEXT("内心机密算计：绝不能让客人发现账本亏空。");
	MockBackend->DefaultActorOutput.Subtext = TEXT("盘算抬高酒价");
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Joy;
	MockBackend->DefaultActorOutput.Speech = TEXT("客官好眼力，本小店热酒管够！");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	const TCHAR* DistinctPrompts[5] = {
		TEXT("掌柜你好，今天酒馆生意如何？"),
		TEXT("请问附近铁匠铺在哪个方向？"),
		TEXT("昨夜大雨有没有冲坏镇子北桥？"),
		TEXT("我想打听一下城门巡逻换岗时辰。"),
		TEXT("给我切一盘咸牛肉配黑麦面包。")
	};

	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		FEGA_DialogueTurnRequest TurnReq;
		TurnReq.NPCId = TEXT("NPC_Bartender");
		TurnReq.SubjectKey = TEXT("Player_Tester");
		TurnReq.CharacterCard = BartenderCard;
		TurnReq.Lorebook = Lorebook;
		TurnReq.CurrentLocationTag = EGA_Tags::Location_Tavern;
		TurnReq.RawPlayerInput = DistinctPrompts[Idx];
		TurnReq.ExplicitWorldTimeSeconds = 10.0 + static_cast<double>(Idx) * 5.0;

		FEGA_HarnessTurnResult TurnRes;
		TestEqual(TEXT("Distinct turn accepted"),
			Rig.HarnessSub->SubmitPlayerDialogueTurn(TurnReq, &TurnRes),
			EEGA_HarnessTurnStatus::Accepted);
	}

	const TArray<FEGA_DialogueTurnRecord> LiveHistory = Rig.HarnessSub->GetSlidingHistoryForNPC(TEXT("NPC_Bartender"));
	TestEqual(TEXT("Live Harness sliding history strictly trimmed to 4 turns after 5 completed turns"), LiveHistory.Num(), 4);
	for (const FEGA_DialogueTurnRecord& Rec : LiveHistory)
	{
		TestFalse(TEXT("Live history turn never contains <think> trace"), Rec.VisibleSpeech.Contains(TEXT("账本亏空")));
		TestFalse(TEXT("Live history turn never contains hidden Subtext"), Rec.VisibleSpeech.Contains(TEXT("盘算抬高酒价")));
	}

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.Harness.DepthZeroActionFailureAndRepeatQuarantine
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_HarnessDepthZeroActionFailureAndRepeatQuarantineTest,
	"EmbodiedGameAgent.Harness.DepthZeroActionFailureAndRepeatQuarantine",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_HarnessDepthZeroActionFailureAndRepeatQuarantineTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.SensoryAndAntiAbuse.RepeatIgnoreCount = 3;
	Config.SensoryAndAntiAbuse.IgnoreCooldownSeconds = 180.0f;
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub || !Rig.MemSub) return false;

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	MockBackend->DefaultThinkTrace = TEXT("地窖门锁死了，得向客人赔不是。");
	MockBackend->DefaultActorOutput.Subtext = TEXT("暗暗尴尬");
	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Guilt;
	MockBackend->DefaultActorOutput.Gesture = EEGA_GestureIntent::Shrug;
	MockBackend->DefaultActorOutput.Speech = TEXT("实在对不住，地窖铁锁卡死了，麦酒眼下取不出来！");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	const FName BartenderId(TEXT("Bartender"));
	const FName PlayerA(TEXT("PlayerA"));
	const FName PlayerB(TEXT("PlayerB"));

	// --- Part A: Queue ReportNPCActionFailure("Bartender", "Fetch_Ale", "Cellar_Door_Locked") -> @Depth 0 injected in Turn 1 ---
	Rig.HarnessSub->ReportNPCActionFailure(BartenderId, TEXT("Fetch_Ale"), TEXT("Cellar_Door_Locked"));
	TestEqual(TEXT("1 pending action failure queued for Bartender"),
		Rig.HarnessSub->GetPendingActionFailureCount(BartenderId),
		1);

	FEGA_DialogueTurnRequest Turn1ReqA;
	Turn1ReqA.NPCId = BartenderId;
	Turn1ReqA.SubjectKey = PlayerA;
	Turn1ReqA.RawPlayerInput = TEXT("老板，我刚才点的那扎麦酒怎么还没端上来？");
	Turn1ReqA.ExplicitWorldTimeSeconds = 100.0;

	FEGA_HarnessTurnResult Turn1ResA;
	TestEqual(TEXT("PlayerA Turn 1 accepted"),
		Rig.HarnessSub->SubmitPlayerDialogueTurn(Turn1ReqA, &Turn1ResA),
		EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("Pending action failure drained on Turn 1"),
		Rig.HarnessSub->GetPendingActionFailureCount(BartenderId),
		0);
	TestTrue(TEXT("Turn 1 DynamicTurnSuffix contains [@Depth 0 ActionFailure]"),
		Turn1ResA.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[@Depth 0 ActionFailure]")));
	TestTrue(TEXT("Turn 1 DynamicTurnSuffix contains Fetch_Ale: Cellar_Door_Locked"),
		Turn1ResA.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("Fetch_Ale: Cellar_Door_Locked")));
	TestEqual(TEXT("1 LLM request dispatched for PlayerA Turn 1"), MockBackend->RecordedRequests.Num(), 1);

	// --- Part B: PlayerB submits initial utterance + 3 identical repeats -> 3rd repeat locks 180s quarantine with 0 LLM calls! ---
	FGameplayTag LastEmittedEventTag;
	FName LastEmittedSubject = NAME_None;
	int32 IgnoreEventCount = 0;
	const FDelegateHandle IgnoreEventHandle = Rig.HarnessSub->OnNPCStateTreeEventTriggered.AddLambda(
		[&LastEmittedEventTag, &LastEmittedSubject, &IgnoreEventCount](FName Npc, FName Subject, FGameplayTag EventTag)
		{
			(void)Npc;
			LastEmittedSubject = Subject;
			LastEmittedEventTag = EventTag;
			if (EventTag == EGA_Tags::StateTreeEvent_System_IgnorePlayer)
			{
				++IgnoreEventCount;
			}
		});

	const FString RepeatedPesterInput = TEXT("快把酒馆账本交出来，听见没有？");

	// Baseline utterance + 1st repeat (RepeatWarning1) + 2nd repeat (RepeatIrritated2)
	const EEGA_InputSanitizeVerdict ExpectedEscalation[3] = {
		EEGA_InputSanitizeVerdict::Normal,
		EEGA_InputSanitizeVerdict::RepeatWarning1,
		EEGA_InputSanitizeVerdict::RepeatIrritated2
	};

	for (int32 Attempt = 0; Attempt < 3; ++Attempt)
	{
		FEGA_DialogueTurnRequest ReqB;
		ReqB.NPCId = BartenderId;
		ReqB.SubjectKey = PlayerB;
		ReqB.RawPlayerInput = RepeatedPesterInput;
		ReqB.ExplicitWorldTimeSeconds = 200.0 + static_cast<double>(Attempt) * 2.0;

		FEGA_HarnessTurnResult ResB;
		TestEqual(TEXT("Pre-quarantine utterance accepted"),
			Rig.HarnessSub->SubmitPlayerDialogueTurn(ReqB, &ResB),
			EEGA_HarnessTurnStatus::Accepted);
		TestEqual(TEXT("Escalation verdict matches progression"), ResB.SanitizeResult.Verdict, ExpectedEscalation[Attempt]);
	}

	const int32 DispatchedBeforeThirdRepeat = MockBackend->RecordedRequests.Num();
	TestEqual(TEXT("4 total LLM requests dispatched prior to PlayerB 3rd repeat"), DispatchedBeforeThirdRepeat, 4);

	// 3rd repeat from PlayerB -> short-circuits into 180s quarantine with ZERO LLM requests dispatched!
	FEGA_DialogueTurnRequest ThirdRepeatReqB;
	ThirdRepeatReqB.NPCId = BartenderId;
	ThirdRepeatReqB.SubjectKey = PlayerB;
	ThirdRepeatReqB.RawPlayerInput = RepeatedPesterInput;
	ThirdRepeatReqB.ExplicitWorldTimeSeconds = 210.0;

	FEGA_HarnessTurnResult ThirdRepeatResB;
	const EEGA_HarnessTurnStatus QuarantineStatus = Rig.HarnessSub->SubmitPlayerDialogueTurn(ThirdRepeatReqB, &ThirdRepeatResB);
	TestEqual(TEXT("3rd repeat returns QuarantinedIgnored"), QuarantineStatus, EEGA_HarnessTurnStatus::QuarantinedIgnored);
	TestEqual(TEXT("ZERO LLM requests dispatched on 3rd repeat quarantine turn"),
		MockBackend->RecordedRequests.Num(),
		DispatchedBeforeThirdRepeat);
	TestEqual(TEXT("TriggeredStateTreeEventTag == StateTreeEvent.EGA.System.IgnorePlayer"),
		ThirdRepeatResB.TriggeredStateTreeEventTag,
		EGA_Tags::StateTreeEvent_System_IgnorePlayer.GetTag());
	TestEqual(TEXT("OnNPCStateTreeEventTriggered fired for PlayerB"), LastEmittedSubject, PlayerB);
	TestEqual(TEXT("IgnorePlayer event broadcast count == 1"), IgnoreEventCount, 1);

	// Verify SQLite recorded 180s cooldown [210.0, 390.0) for PlayerB only
	TestTrue(TEXT("PlayerB is quarantined at t=300s (within 180s window)"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerB, 300.0));
	TestFalse(TEXT("PlayerB quarantine expires after 180s at t=391s"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerB, 391.0));
	TestFalse(TEXT("PlayerA is NOT ignored at t=300s"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(BartenderId, PlayerA, 300.0));

	// Even if PlayerB changes text during the 180s cooldown (t=250s), Gate 2 blocks with 0 LLM calls!
	FEGA_DialogueTurnRequest CooldownBlockedReqB;
	CooldownBlockedReqB.NPCId = BartenderId;
	CooldownBlockedReqB.SubjectKey = PlayerB;
	CooldownBlockedReqB.RawPlayerInput = TEXT("我换个问题还不行吗？给我来杯清水！");
	CooldownBlockedReqB.ExplicitWorldTimeSeconds = 250.0;

	FEGA_HarnessTurnResult CooldownBlockedResB;
	TestEqual(TEXT("PlayerB remains QuarantinedIgnored during 180s cooldown"),
		Rig.HarnessSub->SubmitPlayerDialogueTurn(CooldownBlockedReqB, &CooldownBlockedResB),
		EEGA_HarnessTurnStatus::QuarantinedIgnored);
	TestEqual(TEXT("Still ZERO new LLM requests for quarantined PlayerB"),
		MockBackend->RecordedRequests.Num(),
		DispatchedBeforeThirdRepeat);

	// Meanwhile PlayerA converses with "Bartender" at t=255s completely normally!
	FEGA_DialogueTurnRequest NormalReqA;
	NormalReqA.NPCId = BartenderId;
	NormalReqA.SubjectKey = PlayerA;
	NormalReqA.RawPlayerInput = TEXT("既然地窖锁住了，那就给我来一盘烤香肠吧。");
	NormalReqA.ExplicitWorldTimeSeconds = 255.0;

	FEGA_HarnessTurnResult NormalResA;
	TestEqual(TEXT("PlayerA converses normally while PlayerB is quarantined"),
		Rig.HarnessSub->SubmitPlayerDialogueTurn(NormalReqA, &NormalResA),
		EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("Exactly 1 new LLM request dispatched for PlayerA"),
		MockBackend->RecordedRequests.Num(),
		DispatchedBeforeThirdRepeat + 1);
	TestFalse(TEXT("Drained Fetch_Ale failure did NOT re-inject into subsequent turn"),
		NormalResA.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("Cellar_Door_Locked")));

	Rig.HarnessSub->OnNPCStateTreeEventTriggered.Remove(IgnoreEventHandle);
	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.Inference.FairKVSlotQueueAndCancellation
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_InferenceFairKVSlotQueueAndCancellationTest,
	"EmbodiedGameAgent.Inference.FairKVSlotQueueAndCancellation",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_InferenceFairKVSlotQueueAndCancellationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.CoreAndTier.MaxConcurrentKVSlots = 2;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	TArray<TPair<FGuid, int32>> QueuedNotifications;
	TMap<FGuid, FEGA_InferenceCompletionResult> CompletedMap;

	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize(false));
	if (!Rig.PoolSub) return false;

	UEGA_InferencePoolSubsystem* Pool = Rig.PoolSub;
	TestEqual(TEXT("Effective MaxConcurrentKVSlots == 2"), Pool->GetEffectiveMaxKVSlots(), 2);

	UEGA_MockSSEStreamingBackend* DeferredBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	DeferredBackend->bDeferCompletion = true;
	DeferredBackend->StreamChunkByteSize = 13;
	Pool->SetCustomLLMBackend(DeferredBackend);

	const FDelegateHandle QueueEventHandle = Pool->OnRequestQueuedWaitingForSlot.AddLambda(
		[&QueuedNotifications](FGuid ReqId, int32 QueuePos)
		{
			QueuedNotifications.Emplace(ReqId, QueuePos);
		});
	auto MakePoolReq = [](FName NpcId, FName SubjectKey) -> FEGA_InferencePoolRequest
	{
		FEGA_InferencePoolRequest Req;
		Req.NPCId = NpcId;
		Req.SubjectKey = SubjectKey;
		Req.Priority = EEGA_InferencePriority::LOD0_HeroFocus;
		Req.TaskKind = EEGA_InferenceTaskKind::ActorStream;
		Req.SystemPrompt = TEXT("System prefix");
		Req.UserPrompt = FString::Printf(TEXT("Hello from %s"), *SubjectKey.ToString());
		return Req;
	};

	auto MakeCallbacks = [&CompletedMap]() -> FEGA_InferencePoolCallbacks
	{
		FEGA_InferencePoolCallbacks Cb;
		Cb.OnCompleted.BindLambda([&CompletedMap](const FEGA_InferenceCompletionResult& Res)
		{
			CompletedMap.Add(Res.RequestId, Res);
		});
		return Cb;
	};

	// Submit 4 concurrent requests across 4 distinct players with MaxConcurrentKVSlots = 2
	const FGuid Req1 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_1"), TEXT("Player_1")), MakeCallbacks());
	const FGuid Req2 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_2"), TEXT("Player_2")), MakeCallbacks());
	const FGuid Req3 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_3"), TEXT("Player_3")), MakeCallbacks());
	const FGuid Req4 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_4"), TEXT("Player_4")), MakeCallbacks());

	TestTrue(TEXT("All 4 request GUIDs are valid"),
		Req1.IsValid() && Req2.IsValid() && Req3.IsValid() && Req4.IsValid());
	TestEqual(TEXT("2 active KV slots occupied"), Pool->GetActiveSlotCount(), 2);
	TestEqual(TEXT("2 requests waiting in fair queue"), Pool->GetQueuedRequestCount(), 2);
	TestTrue(TEXT("Req1 is active"), Pool->IsRequestActive(Req1));
	TestTrue(TEXT("Req2 is active"), Pool->IsRequestActive(Req2));
	TestTrue(TEXT("Req3 is queued"), Pool->IsRequestQueued(Req3));
	TestTrue(TEXT("Req4 is queued"), Pool->IsRequestQueued(Req4));

	TestEqual(TEXT("OnRequestQueuedWaitingForSlot fired twice (for Req3 and Req4)"), QueuedNotifications.Num(), 2);
	if (QueuedNotifications.Num() == 2)
	{
		TestEqual(TEXT("1st queued notification is Req3 at position 1"), QueuedNotifications[0].Key, Req3);
		TestEqual(TEXT("Req3 queue position == 1"), QueuedNotifications[0].Value, 1);
		TestEqual(TEXT("2nd queued notification is Req4 at position 2"), QueuedNotifications[1].Key, Req4);
		TestEqual(TEXT("Req4 queue position == 2"), QueuedNotifications[1].Value, 2);
	}

	// Cancel 1 queued request (Req3) -> clean removal without disturbing active slots
	TestTrue(TEXT("CancelInferenceRequest(Req3) succeeds"), Pool->CancelInferenceRequest(Req3));
	TestFalse(TEXT("Req3 is no longer queued"), Pool->IsRequestQueued(Req3));
	TestFalse(TEXT("Req3 did not enter active slots"), Pool->IsRequestActive(Req3));
	TestEqual(TEXT("Queued count dropped from 2 to 1"), Pool->GetQueuedRequestCount(), 1);
	TestEqual(TEXT("Active slot count remains 2"), Pool->GetActiveSlotCount(), 2);
	TestTrue(TEXT("Cancelled Req3 received completion callback"), CompletedMap.Contains(Req3));
	if (const FEGA_InferenceCompletionResult* CancelledRes = CompletedMap.Find(Req3))
	{
		TestTrue(TEXT("Req3 bWasCancelled == true"), CancelledRes->bWasCancelled);
		TestFalse(TEXT("Req3 bSuccess == false"), CancelledRes->bSuccess);
	}

	// Complete 1 active slot (Req1) -> queued Req4 immediately promotes into the freed KV slot!
	TestTrue(TEXT("PumpAndCompleteRequest(Req1) succeeds"), DeferredBackend->PumpAndCompleteRequest(Req1));
	TestTrue(TEXT("Req1 completed cleanly"), CompletedMap.Contains(Req1) && CompletedMap[Req1].bSuccess);
	TestFalse(TEXT("Req1 no longer active"), Pool->IsRequestActive(Req1));
	TestTrue(TEXT("Queued Req4 promoted to active slot"), Pool->IsRequestActive(Req4));
	TestFalse(TEXT("Req4 no longer in waiting queue"), Pool->IsRequestQueued(Req4));
	TestEqual(TEXT("Active slot count == 2 (Req2 + promoted Req4)"), Pool->GetActiveSlotCount(), 2);
	TestEqual(TEXT("Waiting queue count == 0"), Pool->GetQueuedRequestCount(), 0);

	// Verify per-SubjectKey round-robin fairness: enqueue repeat from Player_4 (already dispatched) BEFORE fresh Player_5
	const FGuid Req5RepeatPlayer4 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_4"), TEXT("Player_4")), MakeCallbacks());
	const FGuid Req6FreshPlayer5 = Pool->SubmitInferenceRequest(MakePoolReq(TEXT("NPC_5"), TEXT("Player_5")), MakeCallbacks());
	TestEqual(TEXT("2 new requests waiting in queue"), Pool->GetQueuedRequestCount(), 2);

	// Complete Req2 -> fresh Player_5 MUST promote ahead of already-served Player_4!
	TestTrue(TEXT("PumpAndCompleteRequest(Req2) succeeds"), DeferredBackend->PumpAndCompleteRequest(Req2));
	TestTrue(TEXT("Round-robin fairness promoted fresh Player_5 ahead of repeat Player_4"),
		Pool->IsRequestActive(Req6FreshPlayer5));
	TestTrue(TEXT("Repeat Player_4 waits fairly for next free slot"), Pool->IsRequestQueued(Req5RepeatPlayer4));

	// Drain remaining active & promoted requests cleanly
	TestTrue(TEXT("Complete Req4"), DeferredBackend->PumpAndCompleteRequest(Req4));
	TestTrue(TEXT("Complete Req6FreshPlayer5"), DeferredBackend->PumpAndCompleteRequest(Req6FreshPlayer5));
	TestTrue(TEXT("Complete Req5RepeatPlayer4"), DeferredBackend->PumpAndCompleteRequest(Req5RepeatPlayer4));
	TestEqual(TEXT("All active KV slots drained to 0"), Pool->GetActiveSlotCount(), 0);
	TestEqual(TEXT("All queued requests drained to 0"), Pool->GetQueuedRequestCount(), 0);

	Pool->OnRequestQueuedWaitingForSlot.Remove(QueueEventHandle);
	return true;
}

// ================================================================================================
// 4. EmbodiedGameAgent.Inference.RawSSEMultiByteUtf8SplitStream
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_InferenceRawSSEMultiByteUtf8SplitStreamTest,
	"EmbodiedGameAgent.Inference.RawSSEMultiByteUtf8SplitStream",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_InferenceRawSSEMultiByteUtf8SplitStreamTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(FEGA_FeatureConfig::MakeRealisticPreset());

	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize(false));
	if (!Rig.PoolSub) return false;

	UEGA_InferencePoolSubsystem* Pool = Rig.PoolSub;

	// Hold the KV slot open via FOnMockInferenceDispatch so we can feed raw SSE packets directly via ProcessRawSSEChunk
	Pool->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[](const FEGA_InferencePoolRequest& PoolReq, const FEGA_LLMChatRequest& ChatReq) -> bool
		{
			(void)PoolReq;
			(void)ChatReq;
			return true;
		}));

	int32 EventCounter = 0;
	int32 PreSpeechEmbodimentSeq = -1;
	int32 FirstSentenceSeq = -1;
	int32 CompletionSeq = -1;
	bool bPreSpeechFired = false;
	bool bCompletedFired = false;
	FEGA_ActorStreamOutput CapturedEmbodimentSnapshot;
	FEGA_InferenceCompletionResult CapturedCompletion;
	TArray<FName> EarlyFieldSequence;
	TArray<FString> EmittedSentences;

	FEGA_InferencePoolRequest SSEReq;
	SSEReq.NPCId = TEXT("NPC_TavernKeeper");
	SSEReq.SubjectKey = TEXT("Player_Sleuth");
	SSEReq.Priority = EEGA_InferencePriority::LOD0_HeroFocus;
	SSEReq.TaskKind = EEGA_InferenceTaskKind::ActorStream;
	SSEReq.SystemPrompt = TEXT("Slot 1-3 Prefix");
	SSEReq.UserPrompt = TEXT("Slot 4-8 Dynamic Turn");

	FEGA_InferencePoolCallbacks Callbacks;
	Callbacks.OnEarlyFieldReady.BindLambda(
		[&EarlyFieldSequence](FName FieldName, const FString& RawVal, const FEGA_ActorStreamOutput& Partial)
		{
			(void)RawVal;
			(void)Partial;
			EarlyFieldSequence.Add(FieldName);
		});
	Callbacks.OnPreSpeechEmbodimentReady.BindLambda(
		[&EventCounter, &PreSpeechEmbodimentSeq, &bPreSpeechFired, &CapturedEmbodimentSnapshot](const FEGA_ActorStreamOutput& Snapshot)
		{
			bPreSpeechFired = true;
			PreSpeechEmbodimentSeq = ++EventCounter;
			CapturedEmbodimentSnapshot = Snapshot;
		});
	Callbacks.OnSpeechSentenceChunk.BindLambda(
		[&EventCounter, &FirstSentenceSeq, &EmittedSentences](const FString& Sentence, int32 Idx, bool bFinal)
		{
			(void)Idx;
			(void)bFinal;
			++EventCounter;
			if (FirstSentenceSeq < 0)
			{
				FirstSentenceSeq = EventCounter;
			}
			EmittedSentences.Add(Sentence);
		});
	Callbacks.OnCompleted.BindLambda(
		[&EventCounter, &CompletionSeq, &bCompletedFired, &CapturedCompletion](const FEGA_InferenceCompletionResult& Result)
		{
			bCompletedFired = true;
			CompletionSeq = ++EventCounter;
			CapturedCompletion = Result;
		});

	const FGuid ActiveReqId = Pool->SubmitInferenceRequest(SSEReq, Callbacks);
	TestTrue(TEXT("SSE request slot opened"), ActiveReqId.IsValid() && Pool->IsRequestActive(ActiveReqId));

	// Stage 1: Stream <think>...</think> + pre-speech fields (Subtext -> FaceEmotion -> LeakEmotion -> Gesture -> McpToolCall -> "speech":")
	// Split a 3-byte Chinese UTF-8 character inside Subtext ("暗自警惕") 1 + 2 bytes across TWO separate OpenAI SSE data frames!
	const FString HeaderSegment = TEXT("<think>推理暗流：来者身披血甲，务必稳住他。</think>{\"subtext\":\"暗自警惕\",\"face_emotion\":\"Suspicion\",\"leak_emotion\":\"FearFlash\",\"gesture\":\"CrossArms\",\"mcp_tool_call\":{\"tool_name\":\"OpenTrade\",\"target_id\":\"Shop_Tavern\",\"quantity\":1,\"unit_price_ratio\":0.90,\"payload_json\":\"{}\"},\"speech\":\"");
	const FTCHARToUTF8 HeaderUtf8(*HeaderSegment);
	const TConstArrayView<uint8> HeaderBytes(reinterpret_cast<const uint8*>(HeaderUtf8.Get()), HeaderUtf8.Length());

	const int32 HeaderSplitCharIdx = EGA_Phase3TestUtils::FindFirstThreeByteUtf8Offset(HeaderBytes, 45);
	TestTrue(TEXT("Located 3-byte UTF-8 Chinese character inside pre-speech JSON header"), HeaderSplitCharIdx != INDEX_NONE);
	if (HeaderSplitCharIdx == INDEX_NONE) return false;

	// Split 1 byte (0xE*) into SSE Frame 1 and remaining 2 continuation bytes (0x8*, 0x8*) + rest of header into SSE Frame 2!
	const TArray<uint8> HeaderSSEFrame1 = UEGA_MockSSEStreamingBackend::BuildOpenAISSEFrameFromRawContentBytes(
		HeaderBytes.Slice(0, HeaderSplitCharIdx + 1));
	const TArray<uint8> HeaderSSEFrame2 = UEGA_MockSSEStreamingBackend::BuildOpenAISSEFrameFromRawContentBytes(
		HeaderBytes.Slice(HeaderSplitCharIdx + 1, HeaderBytes.Num() - (HeaderSplitCharIdx + 1)));

	TestTrue(TEXT("ProcessRawSSEChunk HeaderSSEFrame1"), Pool->ProcessRawSSEChunk(ActiveReqId, HeaderSSEFrame1));
	TestTrue(TEXT("ProcessRawSSEChunk HeaderSSEFrame2"), Pool->ProcessRawSSEChunk(ActiveReqId, HeaderSSEFrame2));

	// CRITICAL ASSERTION: Pre-speech embodiment MUST fire BEFORE Speech streams or finishes!
	TestTrue(TEXT("OnPreSpeechEmbodimentReady fired BEFORE Speech streamed"), bPreSpeechFired);
	TestEqual(TEXT("Zero Speech sentences emitted before Speech content arrives"), EmittedSentences.Num(), 0);
	TestFalse(TEXT("Stream has NOT completed yet"), bCompletedFired);
	TestEqual(TEXT("Captured pre-speech Subtext survived 1+2 UTF-8 split cleanly"),
		CapturedEmbodimentSnapshot.Subtext,
		FString(TEXT("暗自警惕")));
	TestEqual(TEXT("Captured pre-speech FaceEmotion == Suspicion"),
		CapturedEmbodimentSnapshot.FaceEmotion,
		EEGA_FaceEmotion::Suspicion);
	TestEqual(TEXT("Captured pre-speech LeakEmotion == FearFlash"),
		CapturedEmbodimentSnapshot.LeakEmotion,
		EEGA_MicroLeakEmotion::FearFlash);
	TestEqual(TEXT("Captured pre-speech Gesture == CrossArms"),
		CapturedEmbodimentSnapshot.Gesture,
		EEGA_GestureIntent::CrossArms);
	TestTrue(TEXT("All 5 pre-speech fields notified via OnEarlyFieldReady"), EarlyFieldSequence.Num() >= 5);

	// Stage 2: Stream Speech with BOTH a 1+2 byte split across two SSE JSON frames AND a 1+2 byte raw TCP packet split mid-SSE-line!
	const FString SpeechTailSegment = TEXT("夜深露重，阁下找谁？本店小本经营，可经不起折腾！\"}");
	const FTCHARToUTF8 SpeechUtf8(*SpeechTailSegment);
	const TConstArrayView<uint8> SpeechBytes(reinterpret_cast<const uint8*>(SpeechUtf8.Get()), SpeechUtf8.Length());

	const int32 SpeechCharSplitIdx = EGA_Phase3TestUtils::FindFirstThreeByteUtf8Offset(SpeechBytes, 3);
	TestTrue(TEXT("Located 3-byte UTF-8 Chinese character in Speech"), SpeechCharSplitIdx != INDEX_NONE);
	if (SpeechCharSplitIdx == INDEX_NONE) return false;

	// Frame A carries first Chinese char + 1st byte of 2nd Chinese char; Frame B carries remaining 2 continuation bytes + rest of Speech!
	const TArray<uint8> SpeechSSEFrameA = UEGA_MockSSEStreamingBackend::BuildOpenAISSEFrameFromRawContentBytes(
		SpeechBytes.Slice(0, SpeechCharSplitIdx + 1));
	const TArray<uint8> SpeechSSEFrameB = UEGA_MockSSEStreamingBackend::BuildOpenAISSEFrameFromRawContentBytes(
		SpeechBytes.Slice(SpeechCharSplitIdx + 1, SpeechBytes.Num() - (SpeechCharSplitIdx + 1)));

	TestTrue(TEXT("ProcessRawSSEChunk SpeechSSEFrameA"), Pool->ProcessRawSSEChunk(ActiveReqId, SpeechSSEFrameA));

	// Also split SpeechSSEFrameB itself mid-3-byte-Chinese-sequence (1 + 2 raw TCP packet bytes) across two ProcessRawSSEChunk calls!
	const int32 RawTcpSplitIdx = EGA_Phase3TestUtils::FindFirstThreeByteUtf8Offset(SpeechSSEFrameB, 40);
	TestTrue(TEXT("Located 3-byte UTF-8 character inside raw SSE packet B"), RawTcpSplitIdx != INDEX_NONE);
	if (RawTcpSplitIdx == INDEX_NONE) return false;

	const TConstArrayView<uint8> RawPacketPart1(SpeechSSEFrameB.GetData(), RawTcpSplitIdx + 1);
	const TConstArrayView<uint8> RawPacketPart2(
		SpeechSSEFrameB.GetData() + RawTcpSplitIdx + 1,
		SpeechSSEFrameB.Num() - (RawTcpSplitIdx + 1));

	TestTrue(TEXT("ProcessRawSSEChunk RawPacketPart1 (1 lead UTF-8 byte)"), Pool->ProcessRawSSEChunk(ActiveReqId, RawPacketPart1));
	TestTrue(TEXT("ProcessRawSSEChunk RawPacketPart2 (2 continuation UTF-8 bytes)"), Pool->ProcessRawSSEChunk(ActiveReqId, RawPacketPart2));

	const TArray<uint8> DoneFrame = UEGA_MockSSEStreamingBackend::BuildOpenAISSEDoneFrameBytes();
	TestTrue(TEXT("ProcessRawSSEChunk [DONE] sentinel"), Pool->ProcessRawSSEChunk(ActiveReqId, DoneFrame));
	Pool->FlushPendingGameThreadCallbacks();

	// Verify completion, stripped <think>, Chinese punctuation sentence splitting, ordering, and zero U+FFFD replacement!
	TestTrue(TEXT("OnCompleted fired on data: [DONE]"), bCompletedFired);
	TestTrue(TEXT("Final completion succeeded"), CapturedCompletion.bSuccess);
	TestTrue(TEXT("Embodiment fired strictly before 1st sentence and completion"),
		PreSpeechEmbodimentSeq > 0 && FirstSentenceSeq > PreSpeechEmbodimentSeq && CompletionSeq > FirstSentenceSeq);

	TestEqual(TEXT("ExtractedThinkTrace captured stripped <think> reasoning"),
		CapturedCompletion.ExtractedThinkTrace,
		FString(TEXT("推理暗流：来者身披血甲，务必稳住他。")));
	TestFalse(TEXT("<think> stripped from final Speech"), CapturedCompletion.ActorOutput.Speech.Contains(TEXT("<think>")));
	TestFalse(TEXT("Think content never leaked into Speech"), CapturedCompletion.ActorOutput.Speech.Contains(TEXT("推理暗流")));
	TestFalse(TEXT("Zero U+FFFD replacement corruption in Speech"),
		CapturedCompletion.ActorOutput.Speech.Contains(TEXT("\uFFFD")));
	TestFalse(TEXT("Zero U+FFFD replacement corruption in Subtext"),
		CapturedCompletion.ActorOutput.Subtext.Contains(TEXT("\uFFFD")));

	// Verify Chinese punctuation sentence slicing (， ？ ， ！ -> 4 sentences)
	TestEqual(TEXT("Speech sliced into 4 Chinese punctuation-delimited chunks"), EmittedSentences.Num(), 4);
	if (EmittedSentences.Num() == 4)
	{
		TestEqual(TEXT("Sentence chunk 0"), EmittedSentences[0], FString(TEXT("夜深露重，")));
		TestEqual(TEXT("Sentence chunk 1"), EmittedSentences[1], FString(TEXT("阁下找谁？")));
		TestEqual(TEXT("Sentence chunk 2"), EmittedSentences[2], FString(TEXT("本店小本经营，")));
		TestEqual(TEXT("Sentence chunk 3"), EmittedSentences[3], FString(TEXT("可经不起折腾！")));
	}

	// Verify final 6-field FEGA_ActorStreamOutput contract
	TestEqual(TEXT("Final Subtext"), CapturedCompletion.ActorOutput.Subtext, FString(TEXT("暗自警惕")));
	TestEqual(TEXT("Final FaceEmotion"), CapturedCompletion.ActorOutput.FaceEmotion, EEGA_FaceEmotion::Suspicion);
	TestEqual(TEXT("Final LeakEmotion"), CapturedCompletion.ActorOutput.LeakEmotion, EEGA_MicroLeakEmotion::FearFlash);
	TestEqual(TEXT("Final Gesture"), CapturedCompletion.ActorOutput.Gesture, EEGA_GestureIntent::CrossArms);
	TestEqual(TEXT("Final McpToolCall.ToolName"), CapturedCompletion.ActorOutput.McpToolCall.ToolName, FString(TEXT("OpenTrade")));
	TestEqual(TEXT("Final McpToolCall.TargetId"), CapturedCompletion.ActorOutput.McpToolCall.TargetId, FString(TEXT("Shop_Tavern")));
	TestEqual(TEXT("Final McpToolCall.Quantity"), CapturedCompletion.ActorOutput.McpToolCall.Quantity, 1);
	TestTrue(TEXT("Final McpToolCall.UnitPriceRatio == 0.90f"),
		FMath::IsNearlyEqual(CapturedCompletion.ActorOutput.McpToolCall.UnitPriceRatio, 0.90f, 0.01f));
	TestEqual(TEXT("Final Speech"),
		CapturedCompletion.ActorOutput.Speech,
		FString(TEXT("夜深露重，阁下找谁？本店小本经营，可经不起折腾！")));

	return true;
}

// ================================================================================================
// 5. EmbodiedGameAgent.Harness.EndToEndMock31BAndTelemetryJsonl
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_HarnessEndToEndMock31BAndTelemetryJsonlTest,
	"EmbodiedGameAgent.Harness.EndToEndMock31BAndTelemetryJsonl",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_HarnessEndToEndMock31BAndTelemetryJsonlTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.CoreAndTier.bEnableEmergentAgentEngine = true;
	Config.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = true;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub || !Rig.MemSub) return false;

	const FName BartenderId(TEXT("NPC_Bartender"));
	const FName HeroPlayer(TEXT("Player_HeroA"));

	// Seed SQLite working memory so Slot 5 episodic provenance badge + qualitative impression flow into telemetry prompt
	FEGA_EpisodicMemorySlot SeedMemory;
	SeedMemory.NPCId = BartenderId;
	SeedMemory.EventId = TEXT("SavedTavernFromBandits_Day1");
	SeedMemory.SubjectKey = HeroPlayer;
	SeedMemory.SummaryText = TEXT("这位侠客击退了来砸场的恶霸保住了酒馆");
	SeedMemory.InitialImportance = 92.0f;
	SeedMemory.CurrentRetentionScore = 92.0f;
	SeedMemory.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	SeedMemory.VerbTag = EGA_Tags::Verb_NonLethalAttack;
	SeedMemory.LocationTag = EGA_Tags::Location_Tavern;
	SeedMemory.CreatedDay = 1;
	SeedMemory.LastReinforcedDay = 1;
	TestTrue(TEXT("Seeded FirstHandWitnessed memory in SQLite"), Rig.MemSub->RecordEpisodicMemory(BartenderId, SeedMemory));

	FEGA_NPCSubjectRelationRow SeedRelation;
	SeedRelation.NPCId = BartenderId;
	SeedRelation.SubjectKey = HeroPlayer;
	SeedRelation.ImpressionSummary80 = TEXT("仗义出手保住小店的救命恩人");
	SeedRelation.RespectScore = 94.0f;
	TestTrue(TEXT("Seeded SubjectRelation in SQLite"), Rig.MemSub->UpsertSubjectRelation(SeedRelation));

	// Configure Mock 31B SSE streaming backend
	UEGA_MockSSEStreamingBackend* Mock31B = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	Mock31B->StreamChunkByteSize = 9;
	Mock31B->DefaultThinkTrace = TEXT("眼前正是昨夜替酒馆解围的恩人，必须赠饮陈年麦酒致谢。");
	Mock31B->DefaultActorOutput.Subtext = TEXT("由衷敬重感激");
	Mock31B->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Respect;
	Mock31B->DefaultActorOutput.LeakEmotion = EEGA_MicroLeakEmotion::None;
	Mock31B->DefaultActorOutput.Gesture = EEGA_GestureIntent::WipeCounter;
	Mock31B->DefaultActorOutput.McpToolCall.ToolName = TEXT("ServeDrink");
	Mock31B->DefaultActorOutput.McpToolCall.TargetId = TEXT("Item_AgedOakAle");
	Mock31B->DefaultActorOutput.McpToolCall.Quantity = 1;
	Mock31B->DefaultActorOutput.McpToolCall.UnitPriceRatio = 0.80f;
	Mock31B->DefaultActorOutput.McpToolCall.PayloadJson = TEXT("{\"complimentary\":false}");
	Mock31B->DefaultActorOutput.Speech = TEXT("恩公快请上座，这坛十年橡木桶麦酒刚开封！外头雨寒，快满饮此杯暖身。");
	Rig.PoolSub->SetCustomLLMBackend(Mock31B);

	Rig.HarnessSub->SetTelemetrySessionId(TEXT("GoldenSeed_Mock31B_Session"));

	UEGA_CharacterCardDataAsset* BartenderCard = EGA_Phase3TestUtils::CreateBartenderCharacterCard();
	int32 SentenceCallbackCount = 0;
	bool bEmbodimentCallbackFired = false;

	FEGA_InferencePoolCallbacks StreamCallbacks;
	StreamCallbacks.OnPreSpeechEmbodimentReady.BindLambda([&bEmbodimentCallbackFired](const FEGA_ActorStreamOutput& Snapshot)
	{
		bEmbodimentCallbackFired = (Snapshot.FaceEmotion == EEGA_FaceEmotion::Respect);
	});
	StreamCallbacks.OnSpeechSentenceChunk.BindLambda([&SentenceCallbackCount](const FString& Chunk, int32 Idx, bool bFinal)
	{
		(void)Chunk;
		(void)Idx;
		(void)bFinal;
		++SentenceCallbackCount;
	});

	FEGA_DialogueTurnRequest TurnReq;
	TurnReq.NPCId = BartenderId;
	TurnReq.SubjectKey = HeroPlayer;
	TurnReq.CharacterCard = BartenderCard;
	TurnReq.CurrentLocationTag = EGA_Tags::Location_Tavern;
	TurnReq.RawPlayerInput = TEXT("汤姆大叔，今晚还有刚开封的陈年麦酒吗？");
	TurnReq.ExplicitWorldTimeSeconds = 50.0;

	FEGA_HarnessTurnResult TurnRes;
	const EEGA_HarnessTurnStatus Status = Rig.HarnessSub->SubmitPlayerDialogueTurn(TurnReq, &TurnRes, StreamCallbacks);

	TestEqual(TEXT("End-to-end SubmitPlayerDialogueTurn succeeded"), Status, EEGA_HarnessTurnStatus::Accepted);
	TestTrue(TEXT("TurnId is valid"), TurnRes.TurnId.IsValid());
	TestTrue(TEXT("Mock 31B completed synchronously in headless turn"), TurnRes.bCompletedSynchronously);
	TestTrue(TEXT("Pre-speech embodiment callback fired"), bEmbodimentCallbackFired);
	TestTrue(TEXT("Chinese punctuation sentence chunks streamed (>= 3)"), SentenceCallbackCount >= 3);

	// Verify structured 6-field FEGA_ActorStreamOutput + stripped <think>
	TestEqual(TEXT("CompletedActorOutput.Subtext"), TurnRes.CompletedActorOutput.Subtext, FString(TEXT("由衷敬重感激")));
	TestEqual(TEXT("CompletedActorOutput.FaceEmotion"), TurnRes.CompletedActorOutput.FaceEmotion, EEGA_FaceEmotion::Respect);
	TestEqual(TEXT("CompletedActorOutput.Gesture"), TurnRes.CompletedActorOutput.Gesture, EEGA_GestureIntent::WipeCounter);
	TestEqual(TEXT("CompletedActorOutput.McpToolCall.ToolName"), TurnRes.CompletedActorOutput.McpToolCall.ToolName, FString(TEXT("ServeDrink")));
	TestEqual(TEXT("CompletedActorOutput.McpToolCall.TargetId"), TurnRes.CompletedActorOutput.McpToolCall.TargetId, FString(TEXT("Item_AgedOakAle")));
	TestEqual(TEXT("CompletedActorOutput.Speech"), TurnRes.CompletedActorOutput.Speech, Mock31B->DefaultActorOutput.Speech);
	TestEqual(TEXT("ExtractedThinkTrace matches Mock31B"), TurnRes.ExtractedThinkTrace, Mock31B->DefaultThinkTrace);

	// Verify .jsonl telemetry trajectory persisted to disk
	TestTrue(TEXT("Telemetry .jsonl file created on disk"), IFileManager::Get().FileExists(*Rig.TelemetryJsonlPath));

	FEGA_TelemetryLogger ReaderLogger;
	TArray<FEGA_TelemetryRecord> PersistedRecords;
	TestTrue(TEXT("ReadAllRecords parses persisted .jsonl file"),
		ReaderLogger.ReadAllRecords(Rig.TelemetryJsonlPath, PersistedRecords));
	TestEqual(TEXT("Exactly 1 telemetry record persisted"), PersistedRecords.Num(), 1);
	if (PersistedRecords.Num() != 1) return false;

	TestEqual(TEXT("Record TurnId matches TurnRes.TurnId"), PersistedRecords[0].TurnId, TurnRes.TurnId);
	TestEqual(TEXT("Record SessionId matches"), PersistedRecords[0].SessionId, FString(TEXT("GoldenSeed_Mock31B_Session")));
	TestEqual(TEXT("Record NPCId matches"), PersistedRecords[0].NPCId, BartenderId);
	TestEqual(TEXT("Record SubjectKey matches"), PersistedRecords[0].SubjectKey, HeroPlayer);
	TestEqual(TEXT("Record TaskType == ActorStream"), PersistedRecords[0].TaskType, EEGA_TelemetryTaskType::ActorStream);
	TestTrue(TEXT("Record StaticPrefixPrompt populated"), !PersistedRecords[0].StaticPrefixPrompt.IsEmpty());
	TestTrue(TEXT("Record DynamicSuffixPrompt contains [亲眼目击 1.0] badge"),
		PersistedRecords[0].DynamicSuffixPrompt.Contains(TEXT("[亲眼目击 1.0]")));
	TestEqual(TEXT("Record ExtractedThinkTrace persisted"), PersistedRecords[0].ExtractedThinkTrace, Mock31B->DefaultThinkTrace);
	TestEqual(TEXT("Initial QualityLabel == Unlabeled"), PersistedRecords[0].QualityLabel, EEGA_TelemetryQualityLabel::Unlabeled);

	FEGA_ActorStreamOutput DeserializedFromJsonl;
	TestTrue(TEXT("StructuredOutputJson round-trips back into FEGA_ActorStreamOutput"),
		FEGA_SchemaCompiler::DeserializeJsonToStruct(PersistedRecords[0].StructuredOutputJson, DeserializedFromJsonl));
	TestEqual(TEXT("Deserialized Speech matches"), DeserializedFromJsonl.Speech, Mock31B->DefaultActorOutput.Speech);

	// Test MarkTurnTelemetryQuality updating Unlabeled -> GoodSample in-place on disk!
	TestTrue(TEXT("MarkTurnTelemetryQuality(GoodSample) succeeds"),
		Rig.HarnessSub->MarkTurnTelemetryQuality(TurnRes.TurnId, EEGA_TelemetryQualityLabel::GoodSample));

	TArray<FEGA_TelemetryRecord> RelabeledRecords;
	TestTrue(TEXT("Re-read .jsonl after quality relabeling"),
		ReaderLogger.ReadAllRecords(Rig.TelemetryJsonlPath, RelabeledRecords));
	TestEqual(TEXT("Still 1 clean .jsonl line after relabeling"), RelabeledRecords.Num(), 1);
	if (RelabeledRecords.Num() == 1)
	{
		TestEqual(TEXT("QualityLabel updated to GoodSample"),
			RelabeledRecords[0].QualityLabel,
			EEGA_TelemetryQualityLabel::GoodSample);
		TestEqual(TEXT("TurnId preserved after relabeling"), RelabeledRecords[0].TurnId, TurnRes.TurnId);
		TestEqual(TEXT("ExtractedThinkTrace preserved after relabeling"),
			RelabeledRecords[0].ExtractedThinkTrace,
			Mock31B->DefaultThinkTrace);
	}

	return true;
}

// ================================================================================================
// 6. EmbodiedGameAgent.Harness.ZeroFakeSwitchTier0FallbackAndTelemetryOff
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_HarnessZeroFakeSwitchTier0FallbackAndTelemetryOffTest,
	"EmbodiedGameAgent.Harness.ZeroFakeSwitchTier0FallbackAndTelemetryOff",
	EGA_Phase3TestUtils::TestFlags)

bool FEGA_HarnessZeroFakeSwitchTier0FallbackAndTelemetryOffTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_ScopedSettingsOverrideGuard BaseSettingsGuard;

	EGA_Phase3TestUtils::FEGA_ScopedPhase3TestRig Rig;
	TestTrue(TEXT("Phase 3 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_StubQuestGuardObject* StubQuestGuard = NewObject<UEGA_StubQuestGuardObject>(GetTransientPackage());
	Rig.HarnessSub->SetQuestGuardPort(StubQuestGuard);

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	const FString TelemetryDisabledJsonlPath = Rig.TempTestDir / TEXT("NeverCreatedTelemetryDir/DisabledTrajectory.jsonl");
	Rig.HarnessSub->SetActiveTelemetryFilePath(TelemetryDisabledJsonlPath);

	const FName MerchantId(TEXT("NPC_Merchant"));
	FEGA_DialogueTurnRequest TurnReq;
	TurnReq.NPCId = MerchantId;
	TurnReq.SubjectKey = TEXT("Player_Tester");
	TurnReq.RawPlayerInput = TEXT("老板，今天铁剑怎么卖？");
	TurnReq.ExplicitWorldTimeSeconds = 25.0;

	// --- Case 1: bEnableEmergentAgentEngine = false -> IEGA_QuestGuardPort fallback + 0 LLM calls ---
	{
		FEGA_FeatureConfig DisabledEngineCfg = FEGA_FeatureConfig::MakeRealisticPreset();
		DisabledEngineCfg.CoreAndTier.bEnableEmergentAgentEngine = false;
		DisabledEngineCfg.HarnessAndLorebook.bEnableTelemetryJsonlLogger = true;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(DisabledEngineCfg);

		FEGA_HarnessTurnResult DisabledRes;
		const EEGA_HarnessTurnStatus Status = Rig.HarnessSub->SubmitPlayerDialogueTurn(TurnReq, &DisabledRes);
		TestEqual(TEXT("Engine off returns FallbackStaticDialogue"), Status, EEGA_HarnessTurnStatus::FallbackStaticDialogue);
		TestTrue(TEXT("bStaticFallbackTriggered == true"), DisabledRes.bStaticFallbackTriggered);
		TestEqual(TEXT("IEGA_QuestGuardPort::TriggerFallbackStaticDialogue invoked once"),
			StubQuestGuard->FallbackDialogueTriggerCount,
			1);
		TestEqual(TEXT("Fallback NpcId matches"), StubQuestGuard->LastFallbackNpcId, MerchantId);
		TestEqual(TEXT("0 LLM requests dispatched when engine disabled"), MockBackend->RecordedRequests.Num(), 0);
		TestEqual(TEXT("Pool TotalDispatchedRequestCount == 0"), Rig.PoolSub->GetTotalDispatchedRequestCount(), 0);

		FEGA_InferencePoolRequest DirectPoolReq;
		DirectPoolReq.NPCId = MerchantId;
		DirectPoolReq.UserPrompt = TEXT("Should short-circuit");
		TestFalse(TEXT("Direct SubmitInferenceRequest returns invalid FGuid when engine disabled"),
			Rig.PoolSub->SubmitInferenceRequest(DirectPoolReq).IsValid());
	}

	// --- Case 2: bEnableEmergentAgentEngine = true + Tier0_PureStateTree -> IEGA_QuestGuardPort fallback + 0 LLM calls ---
	{
		FEGA_FeatureConfig Tier0Cfg = FEGA_FeatureConfig::MakeRealisticPreset();
		Tier0Cfg.CoreAndTier.bEnableEmergentAgentEngine = true;
		Tier0Cfg.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier0_PureStateTree;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(Tier0Cfg);

		FEGA_HarnessTurnResult Tier0Res;
		const EEGA_HarnessTurnStatus Status = Rig.HarnessSub->SubmitPlayerDialogueTurn(TurnReq, &Tier0Res);
		TestEqual(TEXT("Tier0_PureStateTree returns FallbackStaticDialogue"), Status, EEGA_HarnessTurnStatus::FallbackStaticDialogue);
		TestTrue(TEXT("Tier0 bStaticFallbackTriggered == true"), Tier0Res.bStaticFallbackTriggered);
		TestEqual(TEXT("IEGA_QuestGuardPort fallback count incremented to 2"),
			StubQuestGuard->FallbackDialogueTriggerCount,
			2);
		TestEqual(TEXT("0 LLM requests dispatched in Tier0_PureStateTree"), MockBackend->RecordedRequests.Num(), 0);
		TestEqual(TEXT("Pool TotalDispatchedRequestCount still 0"), Rig.PoolSub->GetTotalDispatchedRequestCount(), 0);
	}

	// --- Case 3: Tier3_CloudEndpoint active + bEnableTelemetryJsonlLogger = false -> turn succeeds, 0 .jsonl files created! ---
	{
		FEGA_FeatureConfig NoTelemetryCfg = FEGA_FeatureConfig::MakeRealisticPreset();
		NoTelemetryCfg.CoreAndTier.bEnableEmergentAgentEngine = true;
		NoTelemetryCfg.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
		NoTelemetryCfg.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
		UEGA_DeveloperSettings::SetRuntimeConfigOverride(NoTelemetryCfg);

		FEGA_HarnessTurnResult ActiveNoTelemetryRes;
		const EEGA_HarnessTurnStatus Status = Rig.HarnessSub->SubmitPlayerDialogueTurn(TurnReq, &ActiveNoTelemetryRes);
		TestEqual(TEXT("Active Tier3 turn accepted when telemetry off"), Status, EEGA_HarnessTurnStatus::Accepted);
		TestEqual(TEXT("Exactly 1 LLM request dispatched in Tier3"), MockBackend->RecordedRequests.Num(), 1);

		// Also verify direct FEGA_TelemetryLogger::AppendRecord honors Zero-Fake-Switch with 0 disk side effects
		FEGA_TelemetryLogger DirectLogger;
		FEGA_TelemetryRecord DummyRec;
		DummyRec.TurnId = FGuid::NewGuid();
		DummyRec.NPCId = MerchantId;
		TestFalse(TEXT("AppendRecord returns false when bEnableTelemetryJsonlLogger == false"),
			DirectLogger.AppendRecord(DummyRec, TelemetryDisabledJsonlPath, NoTelemetryCfg));

		TestFalse(TEXT("Zero .jsonl file created at target path"), IFileManager::Get().FileExists(*TelemetryDisabledJsonlPath));
		TestFalse(TEXT("Zero parent telemetry directory created when logger disabled"),
			IFileManager::Get().DirectoryExists(*(Rig.TempTestDir / TEXT("NeverCreatedTelemetryDir"))));

		TArray<FString> FoundJsonlFiles;
		IFileManager::Get().FindFilesRecursive(FoundJsonlFiles, *Rig.TempTestDir, TEXT("*.jsonl"), true, false);
		TestEqual(TEXT("0 .jsonl files exist anywhere under isolated test directory"), FoundJsonlFiles.Num(), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
