// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_Core6PrimitivesAndToolCapTest,
	"EmbodiedGameAgent.AutonomousWorld.Core6PrimitivesAndToolCap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGA_Core6PrimitivesAndToolCapTest::RunTest(const FString& Parameters)
{
	// 1) Verify MoveTo Sneak gait, SetPosture Leaning, ManipulateItem, ObserveOrWait, Commerce & CrisisAction plan builders
	const TArray<FEGA_ActionStep> SneakMove = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(
		TEXT("Well_Square_01"), EGA_Tags::Location_TownSquare, EEGA_MovementGait::Sneak);
	TestTrue(TEXT("Sneak MoveTo generates steps"), SneakMove.Num() >= 4);
	TestEqual(TEXT("Sneak MoveTo sets Sneak gait"), SneakMove.Last().MovementGait, EEGA_MovementGait::Sneak);
	TestEqual(TEXT("Sneak MoveTo crouches"), SneakMove[1].TargetPosture, EEGA_NPCPosture::Crouching);

	const TArray<FEGA_ActionStep> ItemSteps = FEGA_ActionPlanBuilder::BuildManipulateItemSteps(
		TEXT("consume"), TEXT("Bread_Loaf"), NAME_None, EEGA_MovementGait::Walk);
	TestTrue(TEXT("ManipulateItem produces ManipulateItem step"), ItemSteps.Num() >= 1 && ItemSteps.Last().StepType == EEGA_ActionStepType::ManipulateItem);
	TestTrue(TEXT("ManipulateItem counts as physical embodied step"), FEGA_ActionPlanBuilder::DoesPlanContainPhysicalEmbodiedSteps(ItemSteps));

	const TArray<FEGA_ActionStep> ObserveSteps = FEGA_ActionPlanBuilder::BuildObserveOrWaitSteps(
		TEXT("eavesdrop"), TEXT("NPC_Peer"), 3.0f, EEGA_MovementGait::Walk);
	TestTrue(TEXT("ObserveOrWait produces ObserveOrWait step"), ObserveSteps.Num() >= 2 && ObserveSteps.Last().StepType == EEGA_ActionStepType::ObserveOrWait);
	TestEqual(TEXT("Eavesdrop approaches in Sneak gait"), ObserveSteps[1].MovementGait, EEGA_MovementGait::Sneak);

	// 2) Verify FEGA_AutonomousPlanOutput compilation into 3-slot queueable plan
	FEGA_AutonomousPlanOutput AutoOut;
	AutoOut.CurrentMotivation = TEXT("Hungry -> eat bread then chat");
	AutoOut.EmotionalShift = EEGA_FaceEmotion::Joy;
	FEGA_AutonomousPlanStepOutput S1;
	S1.PrimitiveTool = TEXT("ManipulateItem");
	S1.TargetId = TEXT("Bread_Loaf");
	S1.ActionArg = TEXT("consume");
	FEGA_AutonomousPlanStepOutput S2;
	S2.PrimitiveTool = TEXT("ObserveOrWait");
	S2.TargetId = TEXT("Well_Square_01");
	S2.ActionArg = TEXT("patrol");
	S2.ExpectedDuration = 2.5f;
	AutoOut.PlanSteps = { S1, S2 };
	AutoOut.SanitizeInPlace();

	const FEGA_QueuedActionPlan Compiled = UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(AutoOut);
	TestTrue(TEXT("Compiled autonomous plan has executable physical steps"), Compiled.Steps.Num() >= 2);
	TestEqual(TEXT("Compiled autonomous plan priority is pauseable Normal_TomorrowGoal"), Compiled.Priority, EEGA_ActionPlanPriority::Normal_TomorrowGoal);

	// 3) Verify Core 6 + Context 2 never exceeds hard 8 active MCP tool cap
	UEGA_SkillDataAsset* Core6 = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
	Core6->SkillTag = EGA_Tags::Skill_UniversalEmbodied;
	for (const TCHAR* ToolName : { TEXT("MoveTo"), TEXT("UseSmartObject"), TEXT("SetPostureOrEmote"), TEXT("TalkToNPC"), TEXT("ManipulateItem"), TEXT("ObserveOrWait") })
	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = ToolName;
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_ActionPlan_Execute;
		Core6->ToolSignatures.Add(Sig);
	}
	UEGA_SkillDataAsset* Extra3 = NewObject<UEGA_SkillDataAsset>(GetTransientPackage());
	Extra3->SkillTag = EGA_Tags::Skill_Commerce;
	for (const TCHAR* ToolName : { TEXT("TradeOrTransact"), TEXT("CrisisAction"), TEXT("OverflowTool9") })
	{
		FEGA_MCPToolSignature Sig;
		Sig.ToolName = ToolName;
		Sig.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Commerce;
		Extra3->ToolSignatures.Add(Sig);
	}

	UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(GetTransientPackage());
	AgentComp->InnateSkills = { Core6, Extra3 };
	TArray<FEGA_MCPToolSignature> GatheredTools;
	AgentComp->GatherActiveToolSignatures(GatheredTools);
	TestTrue(TEXT("Active MCP tools strictly <= 8"), GatheredTools.Num() <= 8);
	TestEqual(TEXT("6 + 3 tools capped cleanly at 8"), GatheredTools.Num(), 8);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_AttentionQuotaAndMultiTurnDialogueTest,
	"EmbodiedGameAgent.AutonomousWorld.AttentionQuotaAndMultiTurnDialogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGA_AttentionQuotaAndMultiTurnDialogueTest::RunTest(const FString& Parameters)
{
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.CoreAndTier.MaxConcurrentKVSlots = 1;
	Config.bEnableAttentionDrivenQuotaScheduling = true;
	Config.bEnableMultiTurnNPCDialogue = true;
	Config.bEnableAutonomousReflectionLoop = true;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	UGameInstance* TestGI = NewObject<UGameInstance>(GetTransientPackage());
	UEGA_InferencePoolSubsystem* Pool = NewObject<UEGA_InferencePoolSubsystem>(TestGI);
	Pool->SetAuthorityOverrideForTesting(true);

	// Hold slot #1 open with a mock dispatch so subsequent requests queue cleanly
	TArray<FGuid> DispatchedIds;
	Pool->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[&DispatchedIds](const FEGA_InferencePoolRequest& Req, const FEGA_LLMChatRequest&)
		{
			DispatchedIds.Add(Req.RequestId);
			return true;
		}));

	// Switch to PlayerDialogueFocus: background AutonomousPlan MUST remain parked while LOD0 HeroFocus dispatches!
	Pool->SetAttentionFocusMode(EEGA_AttentionFocusMode::PlayerDialogueFocus);
	TestEqual(TEXT("Pool reports PlayerDialogueFocus"), Pool->GetAttentionFocusMode(), EEGA_AttentionFocusMode::PlayerDialogueFocus);

	FEGA_InferencePoolRequest BgPlanReq;
	BgPlanReq.NPCId = TEXT("NPC_VillagerA");
	BgPlanReq.Priority = EEGA_InferencePriority::BackgroundConsolidation;
	BgPlanReq.TaskKind = EEGA_InferenceTaskKind::AutonomousPlan;
	BgPlanReq.bStream = false;
	const FGuid BgId = Pool->SubmitInferenceRequest(BgPlanReq);
	TestTrue(TEXT("Background plan accepted into queue"), BgId.IsValid());
	TestEqual(TEXT("Background plan parked while PlayerDialogueFocus active"), Pool->GetPausedBackgroundQueueCount(), 1);
	TestEqual(TEXT("0 slots consumed by parked background reflection"), Pool->GetActiveSlotCount(), 0);

	FEGA_InferencePoolRequest HeroReq;
	HeroReq.NPCId = TEXT("NPC_InnkeeperTom");
	HeroReq.SubjectKey = TEXT("Player_1");
	HeroReq.Priority = EEGA_InferencePriority::LOD0_HeroFocus;
	HeroReq.TaskKind = EEGA_InferenceTaskKind::ActorStream;
	const FGuid HeroId = Pool->SubmitInferenceRequest(HeroReq);
	TestTrue(TEXT("Hero LOD0 request dispatched immediately despite parked bg"), Pool->IsRequestActive(HeroId));
	Pool->FinishManualInferenceRequest(HeroId, true, TEXT("{\"subtext\":\"ok\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"欢迎！\"}"));

	// Release back to AmbientWorldFocus -> parked AutonomousPlan immediately dequeues & dispatches!
	Pool->SetAttentionFocusMode(EEGA_AttentionFocusMode::AmbientWorldFocus);
	TestEqual(TEXT("Paused background count drops to 0 on AmbientWorldFocus"), Pool->GetPausedBackgroundQueueCount(), 0);
	TestTrue(TEXT("Background AutonomousPlan promoted into active KV slot"), Pool->IsRequestActive(BgId));
	Pool->CancelAllRequests();

	// Verify anti-loop guardrail catches repetitive greetings while letting real turns continue
	TestTrue(TEXT("Anti-loop catches identical greeting"), UEGA_HarnessWorldSubsystem::IsRepetitiveDialogueLoop(TEXT("早安，老伙计！"), TEXT("早安，老伙计！")));
	TestTrue(TEXT("Anti-loop catches repetitive prefix greeting"), UEGA_HarnessWorldSubsystem::IsRepetitiveDialogueLoop(TEXT("早安，今天天气不错"), TEXT("早安，今天天气不错啊")));
	TestFalse(TEXT("Anti-loop allows distinct progression"), UEGA_HarnessWorldSubsystem::IsRepetitiveDialogueLoop(TEXT("早安，酒馆烤出新面包了！"), TEXT("真的吗？我正好饿了，一起去尝尝！")));

	// Verify ScenarioSim synthesizes valid AutonomousPlan & PeerDialogueTurn JSON payloads
	UEGA_ScenarioSimBackendModule* Sim = NewObject<UEGA_ScenarioSimBackendModule>(GetTransientPackage());
	FEGA_LLMChatRequest PlanChatReq;
	PlanChatReq.SchemaName = TEXT("EGA_AutonomousPlanOutput");
	PlanChatReq.UserPrompt = TEXT("UrgentNeed=Hunger\nNearbyFood=Bread_Loaf");
	EEGA_SimulatedScenarioBranch SelectedBranch = EEGA_SimulatedScenarioBranch::None;
	const FString PlanJson = Sim->BuildSimulatedResponsePayload(PlanChatReq, &SelectedBranch);
	TestEqual(TEXT("ScenarioSim selects AutonomousLifePlan"), SelectedBranch, EEGA_SimulatedScenarioBranch::AutonomousLifePlan);
	TestTrue(TEXT("Hungry plan uses ManipulateItem"), PlanJson.Contains(TEXT("ManipulateItem")));

	FEGA_LLMChatRequest PeerChatReq;
	PeerChatReq.SchemaName = TEXT("EGA_PeerDialogueTurnOutput");
	PeerChatReq.UserPrompt = TEXT("TurnIndex=3/4\nTopic=集市新货");
	const FString PeerJson = Sim->BuildSimulatedResponsePayload(PeerChatReq, &SelectedBranch);
	TestEqual(TEXT("ScenarioSim selects PeerMultiTurnDialogue"), SelectedBranch, EEGA_SimulatedScenarioBranch::PeerMultiTurnDialogue);
	TestTrue(TEXT("Turn 3 sets b_end_conversation=true for convergence"), PeerJson.Contains(TEXT("\"b_end_conversation\":true")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_DualAxisStyleAndLiveTelemetryTest,
	"EmbodiedGameAgent.AutonomousWorld.DualAxisMotionStyleAndLivePIETelemetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEGA_DualAxisStyleAndLiveTelemetryTest::RunTest(const FString& Parameters)
{
	// 1) All 12 emotions map cleanly to EGA.AnimStyle.Mood.* tags
	const TArray<EEGA_FaceEmotion> All12Emotions = {
		EEGA_FaceEmotion::Neutral, EEGA_FaceEmotion::Joy, EEGA_FaceEmotion::Anger, EEGA_FaceEmotion::Sadness,
		EEGA_FaceEmotion::Fear, EEGA_FaceEmotion::Disgust, EEGA_FaceEmotion::Surprise, EEGA_FaceEmotion::Contempt,
		EEGA_FaceEmotion::Suspicion, EEGA_FaceEmotion::Guilt, EEGA_FaceEmotion::Respect, EEGA_FaceEmotion::Amusement
	};
	TSet<FGameplayTag> UniqueMoodTags;
	for (EEGA_FaceEmotion Emo : All12Emotions)
	{
		const FGameplayTag MoodTag = FEGA_MotionStyleHelpers::FaceEmotionToMoodTag(Emo);
		TestTrue(TEXT("Emotion maps to valid Mood tag"), MoodTag.IsValid());
		UniqueMoodTags.Add(MoodTag);
	}
	TestEqual(TEXT("All 12 emotions map to 12 distinct Mood tags"), UniqueMoodTags.Num(), 12);

	// 2) System 1 vocal filler resolver maps key reflex emotions cleanly
	TestEqual(TEXT("Surprise triggers GaspSurprise"), FEGA_MotionStyleHelpers::ResolveSystem1VocalFiller(EEGA_FaceEmotion::Surprise, 0.0f), EEGA_VocalFillerKind::GaspSurprise);
	TestEqual(TEXT("High offense triggers ScoffAnger"), FEGA_MotionStyleHelpers::ResolveSystem1VocalFiller(EEGA_FaceEmotion::Neutral, 0.8f), EEGA_VocalFillerKind::ScoffAnger);
	TestEqual(TEXT("Guilt triggers CoughGuilt"), FEGA_MotionStyleHelpers::ResolveSystem1VocalFiller(EEGA_FaceEmotion::Guilt, 0.0f), EEGA_VocalFillerKind::CoughGuilt);

	// 3) Live PIE Telemetry WorldSubsystem writes real JSONL + full snapshot cleanly into isolated test folder
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld created"), TestWorld);
	if (!TestWorld) return false;

	UEGA_LiveTelemetryWorldSubsystem* LiveSub = TestWorld->GetSubsystem<UEGA_LiveTelemetryWorldSubsystem>();
	TestNotNull(TEXT("LiveTelemetryWorldSubsystem created on game world"), LiveSub);
	if (!LiveSub)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	const FString IsolatedDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("EGA_LiveTelemetryUnitTest"));
	IFileManager::Get().DeleteDirectory(*IsolatedDir, false, true);
	LiveSub->SetOutputDirectoryOverrideForTesting(IsolatedDir);
	LiveSub->SetLiveTelemetryEnabled(true);

	LiveSub->EmitAutonomousReflectionEvent(TEXT("NPC_MT_DrunkardBram"), TEXT("Hungry -> eat bread"), TEXT("Hunger=80%"), 1, TEXT("ManipulateItem(Bread_Loaf:consume)"));
	LiveSub->EmitAttentionModeSwitch(EEGA_AttentionFocusMode::AmbientWorldFocus, EEGA_AttentionFocusMode::PlayerDialogueFocus, 2, 1);
	const FString SnapJson = LiveSub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);

	TestTrue(TEXT("Live snapshot JSON non-empty"), !SnapJson.IsEmpty());
	TestTrue(TEXT("pie_live_latest.jsonl exists on disk"), IFileManager::Get().FileExists(*LiveSub->GetLiveJsonlFilePath()));
	TestTrue(TEXT("pie_live_snapshot.json exists on disk"), IFileManager::Get().FileExists(*LiveSub->GetLiveSnapshotFilePath()));

	FString JsonlContent;
	FFileHelper::LoadFileToString(JsonlContent, *LiveSub->GetLiveJsonlFilePath());
	TestTrue(TEXT("JSONL contains autonomous_reflection event"), JsonlContent.Contains(TEXT("autonomous_reflection")));
	TestTrue(TEXT("JSONL contains attention_mode event"), JsonlContent.Contains(TEXT("attention_mode")));

	IFileManager::Get().DeleteDirectory(*IsolatedDir, false, true);
	TestWorld->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
