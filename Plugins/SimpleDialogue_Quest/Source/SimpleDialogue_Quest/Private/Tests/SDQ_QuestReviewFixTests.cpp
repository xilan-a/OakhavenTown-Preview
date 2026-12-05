// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/SDQ_ExampleNPC.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_Tags.h"
#include "UI/SDQ_NonBlockingDialogueOptionWidget.h"
#include "UI/SDQ_NonBlockingDialogueWidget.h"

// 1. 同数量不同阶段的目标，复制发生后能正确重建目标实例
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_StageObjectiveRebuildTest,
	"SimpleDialogue_Quest.QuestReview.StageObjectiveRebuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_StageObjectiveRebuildTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_Rebuild"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor exists"), TestActor)) return false;

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(TestActor);
	PQC->RegisterComponent();

	UPackage* TmpPackage = CreatePackage(TEXT("/Temp/SDQ_TestPackage_Rebuild"));
	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(TmpPackage, TEXT("SDQ_TestQuestAsset_Rebuild"));

	const FGameplayTag StageATag = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageBTag = SDQ_Tags::Quest::Main::Stage::TalkToSmith;
	if (!TestTrue(TEXT("Stage tags are valid"), StageATag.IsValid() && StageBTag.IsValid())) return false;

	UQuestObjective_ReachLocation* ObjA = NewObject<UQuestObjective_ReachLocation>(TmpPackage, TEXT("ObjA"));
	ObjA->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);

	FSDQ_QuestStageDef StageADef;
	StageADef.Objectives.Add(ObjA);
	QuestAsset->Stages.Add(StageATag, StageADef);

	UQuestObjective_ReachLocation* ObjB = NewObject<UQuestObjective_ReachLocation>(TmpPackage, TEXT("ObjB"));
	ObjB->SetTargetLocationTag(SDQ_Tags::Quest::Main::FindBlacksmith);

	FSDQ_QuestStageDef StageBDef;
	StageBDef.Objectives.Add(ObjB);
	QuestAsset->Stages.Add(StageBTag, StageBDef);

	FSDQ_QuestStateEntry Entry;
	Entry.QuestAsset = QuestAsset;
	Entry.CachedQuestAsset = QuestAsset;
	Entry.CurrentStageTag = StageATag;
	Entry.LastSyncedStageTag = FGameplayTag::EmptyTag;

	PQC->ActivePersonalQuests.Add(Entry);
	PQC->OnRep_ActivePersonalQuests();

	FSDQ_QuestStateEntry* ActiveEntry = PQC->GetActiveQuestEntry(QuestAsset);
	if (!TestNotNull(TEXT("Active entry exists"), ActiveEntry)) return false;

	TestEqual(TEXT("Objective list has 1 item"), ActiveEntry->ActiveObjectives.Num(), 1);
	if (ActiveEntry->ActiveObjectives.Num() > 0)
	{
		UQuestObjective_ReachLocation* InstancedA = Cast<UQuestObjective_ReachLocation>(ActiveEntry->ActiveObjectives[0]);
		if (TestNotNull(TEXT("In Stage A, objective instanced"), InstancedA))
		{
			TestEqual(TEXT("Objective location matches StageA"), InstancedA->GetTargetLocationTag(), SDQ_Tags::Quest::Location::Forge.GetTag());
		}
	}
	TestEqual(TEXT("LastSyncedStageTag updated to StageA"), ActiveEntry->LastSyncedStageTag, StageATag);

	ActiveEntry->CurrentStageTag = StageBTag;
	PQC->OnRep_ActivePersonalQuests();

	TestEqual(TEXT("Objective list still has 1 item"), ActiveEntry->ActiveObjectives.Num(), 1);
	if (ActiveEntry->ActiveObjectives.Num() > 0)
	{
		UQuestObjective_ReachLocation* InstancedB = Cast<UQuestObjective_ReachLocation>(ActiveEntry->ActiveObjectives[0]);
		if (TestNotNull(TEXT("In Stage B, objective instanced"), InstancedB))
		{
			TestEqual(TEXT("Objective location updated to StageB"), InstancedB->GetTargetLocationTag(), SDQ_Tags::Quest::Main::FindBlacksmith.GetTag());
		}
	}
	TestEqual(TEXT("LastSyncedStageTag updated to StageB"), ActiveEntry->LastSyncedStageTag, StageBTag);

	TestActor->Destroy();
	return true;
}

// 2. 加载空关系存档后，关系 map 能够正确恢复为空
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_EmptyRelationshipSaveTest,
	"SimpleDialogue_Quest.QuestReview.EmptyRelationshipSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_EmptyRelationshipSaveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_Rel"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor exists"), TestActor)) return false;

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(TestActor);
	PQC->RegisterComponent();

	const FGameplayTag NPCTag1 = SDQ_Tags::NPC::Blacksmith;
	if (!TestTrue(TEXT("NPC tag is valid"), NPCTag1.IsValid())) return false;

	TMap<FGameplayTag, int32> InitialRelationships;
	InitialRelationships.Add(NPCTag1, 50);
	PQC->SetAllRelationships(InitialRelationships);

	TestEqual(TEXT("Relationship for NPCTag1 is 50"), PQC->GetRelationship(NPCTag1), 50);

	TMap<FGameplayTag, int32> EmptyRelationships;
	PQC->SetAllRelationships(EmptyRelationships);

	TestEqual(TEXT("Relationship map is cleared to 0 after loading empty save"), PQC->GetRelationship(NPCTag1), 0);
	TestEqual(TEXT("GetAllRelationships is empty"), PQC->GetAllRelationships().Num(), 0);

	TestActor->Destroy();
	return true;
}

// 4. 对话上下文验证、RPC 一次性消费、防跨操作越权与主客隔离同步测试（适配 Wave 1 AUD-P0-01）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueContextValidationTest,
	"SimpleDialogue_Quest.QuestReview.DialogueContextValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueContextValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;

	GameInstance->InitializeStandalone(TEXT("CtxWorld_Validation"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	APlayerState* PS_A = World->SpawnActor<APlayerState>();
	APlayerState* PS_B = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PS A exists"), PS_A) || !TestNotNull(TEXT("PS B exists"), PS_B)) return false;

	USDQ_PlayerQuestComponent* PQC_A = NewObject<USDQ_PlayerQuestComponent>(PS_A);
	PQC_A->RegisterComponent();
	PS_A->AddOwnedComponent(PQC_A);

	USDQ_PlayerQuestComponent* PQC_B = NewObject<USDQ_PlayerQuestComponent>(PS_B);
	PQC_B->RegisterComponent();
	PS_B->AddOwnedComponent(PQC_B);

	PS_A->SetRole(ROLE_Authority);
	PS_B->SetRole(ROLE_Authority);

	AActor* NPCActor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;

	UPackage* TmpPackage = CreatePackage(TEXT("/Temp/SDQ_TestPackage_Context"));
	USDQ_NPCDefinition* BlacksmithNPCDef = NewObject<USDQ_NPCDefinition>(TmpPackage, TEXT("SDQ_TestNPCDef_Blacksmith"));
	BlacksmithNPCDef->NPCTag = DialogueComp->NPCTag;

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;
	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(TmpPackage, TEXT("SDQ_TestQuestAsset_Context"));
	QuestAsset->InitialStageTag = StageA;
	QuestAsset->Stages.Add(StageA, FSDQ_QuestStageDef());
	QuestAsset->Stages.Add(StageB, FSDQ_QuestStageDef());

	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(TmpPackage, TEXT("SDQ_TestDialogueAsset_Context"));

	const FName NodeID_Start(TEXT("StartNode"));
	FSDQ_DialogueNode StartNode;
	StartNode.bAutoSkip = false;

	const FName NodeID_End(TEXT("EndNode"));
	FSDQ_DialogueNode EndNode;
	EndNode.bAutoSkip = false;

	FSDQ_DialogueOption Option0;
	Option0.NextNodeID = NodeID_End;
	FSDQ_Action_StartQuest StartQuestAction;
	StartQuestAction.QuestAsset = QuestAsset;
	StartQuestAction.bIsGlobalQuest = false;
	FSDQ_Action_AddRelationship AddRelAction;
	AddRelAction.NPCDef = BlacksmithNPCDef;
	AddRelAction.Amount = 5;
	FSDQ_Action_SetRelationship SetRelAction;
	SetRelAction.NPCDef = BlacksmithNPCDef;
	SetRelAction.NewValue = 20;

	Option0.OnSelectActions.Add(FInstancedStruct::Make(StartQuestAction));
	Option0.OnSelectActions.Add(FInstancedStruct::Make(AddRelAction));
	Option0.OnSelectActions.Add(FInstancedStruct::Make(SetRelAction));

	FSDQ_DialogueOption InvalidNextOption;
	InvalidNextOption.NextNodeID = FName(TEXT("ForgedMissingNode"));
	InvalidNextOption.OnSelectActions.Add(FInstancedStruct::Make(StartQuestAction));

	StartNode.Options.Add(Option0);
	StartNode.Options.Add(InvalidNextOption);
	DialogueAsset->GraphNodes.Add(NodeID_Start, StartNode);
	DialogueAsset->GraphNodes.Add(NodeID_End, EndNode);
	DialogueAsset->StartNodeID = NodeID_Start;
#if WITH_EDITOR
	DialogueAsset->EnsureStableGuids();
#endif

	DialogueComp->AvailableDialogues.Add(DialogueAsset);
	if (!TestTrue(TEXT("Required gameplay tags are valid"),
		DialogueComp->NPCTag.IsValid() && QuestAsset->InitialStageTag.IsValid())) return false;

	// 阶段一：无对话会话时验证必须失败
	TestFalse(TEXT("Verify fails without dialogue session"),
		PQC_A->VerifyDialogueContextForQuestAction(QuestAsset, FGameplayTag()));

	USDQ_DialogueComponent* DialogueCompFake = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueCompFake->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueCompFake);

	PQC_A->Server_NotifyStartDialogueByGuid(DialogueCompFake, FGuid());
	TestFalse(TEXT("Authoritative begin fails without available dialogues"),
		PQC_A->BeginAuthoritativeDialogueSession(DialogueCompFake, PS_A));
	TestFalse(TEXT("Verify fails with fake start"),
		PQC_A->VerifyDialogueContextForQuestAction(QuestAsset, FGameplayTag()));

	// 阶段二：真实权威对话会话与选项执行（服务端直接执行 Authority 动作并清空 ApprovedDialogueActions，防重放）
	TestTrue(TEXT("Authoritative dialogue session starts from server interaction"),
		PQC_A->BeginAuthoritativeDialogueSession(DialogueComp, PS_A));
	const FGuid ActiveSessionGuid = PQC_A->ActiveDialogueSession.SessionGuid;
	const FGuid StartNodeGuid = DialogueAsset->ResolveNodeGuid(NodeID_Start);
	PQC_A->Server_NotifyStartDialogueByGuid(DialogueComp, ActiveSessionGuid);

	TestFalse(TEXT("Verify fails before option is selected"),
		PQC_A->VerifyDialogueContextForQuestAction(QuestAsset, FGameplayTag()));

	// 伪造不存在选项 GUID 与非法 next node 均被拒绝
	PQC_A->Server_NotifySelectOptionByGuid(DialogueComp, ActiveSessionGuid, StartNodeGuid, FGuid::NewGuid());
	TestNull(TEXT("Fake option GUID does not start quest"), PQC_A->GetActiveQuestEntry(QuestAsset));

	PQC_A->Server_NotifySelectOptionByGuid(DialogueComp, ActiveSessionGuid, StartNodeGuid, DialogueAsset->ResolveOptionGuid(NodeID_Start, 1));
	TestNull(TEXT("Invalid server next node option does not start quest"), PQC_A->GetActiveQuestEntry(QuestAsset));

	// 选择真实选项 0：服务端一次性权威执行 StartQuest + AddRelationship(+5) + SetRelationship(20)
	PQC_A->Server_NotifySelectOptionByGuid(DialogueComp, ActiveSessionGuid, StartNodeGuid, DialogueAsset->ResolveOptionGuid(NodeID_Start, 0));
	TestNotNull(TEXT("Option 0 authoritatively started quest on server"), PQC_A->GetActiveQuestEntry(QuestAsset));
	TestEqual(TEXT("Option 0 authoritatively applied Add(5) then Set(20) relationship"), PQC_A->GetRelationship(DialogueComp->NPCTag), 20);

	// 权威执行后 ApprovedDialogueActions 必须为空，严禁客户端二次重放刷好感
	TestFalse(TEXT("Approved quest token cleared after authoritative execution (no replay)"),
		PQC_A->VerifyDialogueContextForQuestAction(QuestAsset, FGameplayTag()));
	TestFalse(TEXT("Approved relationship token cleared after authoritative execution (no replay)"),
		PQC_A->VerifyDialogueContextForRelationshipAction(DialogueComp->NPCTag, 5, false));
	PQC_A->Server_AddRelationship(DialogueComp->NPCTag, 5);
	TestEqual(TEXT("Replayed Server_AddRelationship cannot farm relationship"), PQC_A->GetRelationship(DialogueComp->NPCTag), 20);

	// 阶段二-B：验证 ApprovedDialogueActions 一次性消费语义与防跨操作越权
	PQC_A->ApprovedDialogueActions.Add(FInstancedStruct::Make(AddRelAction));
	PQC_A->ApprovedDialogueActions.Add(FInstancedStruct::Make(StartQuestAction));

	TestFalse(TEXT("Mismatched relationship amount rejected"),
		PQC_A->VerifyDialogueContextForRelationshipAction(DialogueComp->NPCTag, 10, false));
	TestFalse(TEXT("Set/Add relationship semantic mismatch rejected"),
		PQC_A->VerifyDialogueContextForRelationshipAction(DialogueComp->NPCTag, 5, true));
	TestTrue(TEXT("Matching AddRelationship token verified before consumption"),
		PQC_A->VerifyDialogueContextForRelationshipAction(DialogueComp->NPCTag, 5, false));

	PQC_A->Server_AddRelationship(DialogueComp->NPCTag, 10);
	TestEqual(TEXT("Fake AddRelationship amount does not mutate relationship"), PQC_A->GetRelationship(DialogueComp->NPCTag), 20);
	PQC_A->Server_SetRelationship(DialogueComp->NPCTag, 5);
	TestEqual(TEXT("Fake SetRelationship does not mutate relationship"), PQC_A->GetRelationship(DialogueComp->NPCTag), 20);

	PQC_A->Server_AddRelationship(DialogueComp->NPCTag, 5);
	TestEqual(TEXT("Approved AddRelationship token consumed once (+5 -> 25)"), PQC_A->GetRelationship(DialogueComp->NPCTag), 25);
	PQC_A->Server_AddRelationship(DialogueComp->NPCTag, 5);
	TestEqual(TEXT("Second replay of consumed AddRelationship token is rejected (stays 25)"), PQC_A->GetRelationship(DialogueComp->NPCTag), 25);

	// 仅有 StartQuest 令牌时，严禁越权调用 CompletePersonalQuest 或 ChangePersonalStage
	PQC_A->Server_CompletePersonalQuest(QuestAsset, ESDQ_QuestState::Succeeded);
	TestEqual(TEXT("StartQuest token cannot escalate to CompletePersonalQuest"),
		PQC_A->GetQuestState(QuestAsset), ESDQ_QuestState::Active);
	PQC_A->Server_ChangePersonalStage(QuestAsset, StageB);
	TestEqual(TEXT("StartQuest token cannot escalate to ChangePersonalStage"),
		PQC_A->GetQuestStageTag(QuestAsset), StageA);
	PQC_A->ApprovedDialogueActions.Reset();

	// 阶段三：主客隔离验证
	TestFalse(TEXT("Verify fails for Player B without active dialogue"),
		PQC_B->VerifyDialogueContextForQuestAction(QuestAsset, FGameplayTag()));
	PQC_B->Server_StartPersonalQuest(QuestAsset);
	TestNull(TEXT("Quest remains unstarted on Player B"), PQC_B->GetActiveQuestEntry(QuestAsset));

	// 阶段四：无有效服务端 session 的 NPC interaction 必须失败
	PQC_A->Server_NotifyEndDialogueByGuid(DialogueComp, ActiveSessionGuid);
	TestTrue(TEXT("Dialogue session cleared after EndDialogue"), PQC_A->ActiveDialogueSession.DialogueComponent == nullptr);

	APawn* ObjectivePawn = World->SpawnActor<APawn>();
	USDQ_PlayerQuestComponent* PQC_Objective = NewObject<USDQ_PlayerQuestComponent>(ObjectivePawn);
	PQC_Objective->RegisterComponent();
	ObjectivePawn->AddOwnedComponent(PQC_Objective);

	UQuestObjective_TalkToNPC* TalkObjective = NewObject<UQuestObjective_TalkToNPC>(PQC_Objective);
	TalkObjective->SetTargetNPCDef(BlacksmithNPCDef);
	TalkObjective->ActivateObjective(PQC_Objective);

	PQC_Objective->Server_ReportNPCInteractionByGuid(DialogueComp->NPCTag, FGuid::NewGuid());
	TestFalse(TEXT("NPC interaction cannot complete objective without active server session"),
		TalkObjective->IsCompleted());

	TestTrue(TEXT("Objective PQC starts real authoritative dialogue session"),
		PQC_Objective->BeginAuthoritativeDialogueSession(DialogueComp, ObjectivePawn));
	PQC_Objective->Server_ReportNPCInteractionByGuid(DialogueComp->NPCTag, PQC_Objective->ActiveDialogueSession.SessionGuid);
	TestTrue(TEXT("NPC interaction completes objective with active verified server session"),
		TalkObjective->IsCompleted());
	PQC_Objective->Server_NotifyEndDialogueByGuid(DialogueComp, PQC_Objective->ActiveDialogueSession.SessionGuid);
	TalkObjective->DeactivateObjective(PQC_Objective);

	DialogueCompFake->DestroyComponent();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_ExampleNPCAuthoritativeStartTest,
	"SimpleDialogue_Quest.QuestReview.ExampleNPCAuthoritativeStart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_ExampleNPCAuthoritativeStartTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_ExampleNPCAuth"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	APawn* InteractorPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn exists"), InteractorPawn)) return false;
	InteractorPawn->SetRole(ROLE_Authority);

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(InteractorPawn);
	if (!TestNotNull(TEXT("PlayerQuestComponent exists"), PQC)) return false;
	PQC->RegisterComponent();
	InteractorPawn->AddOwnedComponent(PQC);

	ASDQ_ExampleNPC* NPC = World->SpawnActor<ASDQ_ExampleNPC>();
	if (!TestNotNull(TEXT("ExampleNPC exists"), NPC)) return false;
	NPC->SetRole(ROLE_Authority);

	USDQ_DialogueComponent* DialogueComp = NPC->FindComponentByClass<USDQ_DialogueComponent>();
	if (!TestNotNull(TEXT("Dialogue component exists"), DialogueComp)) return false;

	UPackage* TmpPackage = CreatePackage(TEXT("/Temp/SDQ_TestPackage_ExampleNPCAuth"));
	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(TmpPackage, TEXT("SDQ_TestDialogueAsset_ExampleNPCAuth"));
	const FName StartNodeId(TEXT("StartNode"));
	FSDQ_DialogueNode StartNode;
	StartNode.bAutoSkip = false;
	DialogueAsset->GraphNodes.Add(StartNodeId, StartNode);
	DialogueAsset->StartNodeID = StartNodeId;
	DialogueComp->AvailableDialogues.Add(DialogueAsset);

	NPC->StartDialogue(InteractorPawn);

	TestTrue(TEXT("Example NPC starts an authoritative session"),
		PQC->ActiveDialogueSession.DialogueComponent == DialogueComp);
	TestTrue(TEXT("Authoritative session uses server-selected dialogue"),
		PQC->ActiveDialogueSession.DialogueAsset == DialogueAsset);
	TestEqual(TEXT("Authoritative session uses server-selected start node"),
		PQC->ActiveDialogueSession.CurrentNodeID, StartNodeId);
	TestEqual(TEXT("Dialogue component state mirrors authoritative session"),
		DialogueComp->GetCurrentDialogue(), DialogueAsset);

	return true;
}

// 6. 非阻塞对话选项 UI 布局策略与尺寸自适应测试（使用 UTextLayoutWidget 公开安全 API 替代裸反射强转）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NonBlockingDialogueAdaptiveWidgetTest,
	"SimpleDialogue_Quest.QuestReview.NonBlockingDialogueAdaptiveWidget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NonBlockingDialogueAdaptiveWidgetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_NonBlockingLayout"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_NonBlockingDialogueWidget* Widget = NewObject<USDQ_NonBlockingDialogueWidget>(World);
	if (!TestNotNull(TEXT("NonBlockingDialogueWidget exists"), Widget)) return false;
	Widget->WidgetTree = NewObject<UWidgetTree>(Widget, TEXT("TestWidgetTree"));
	Widget->ApplyDialogueLayoutPolicy();

	UVerticalBox* Container = Widget->GetOptionsContainer();
	TestNotNull(TEXT("OptionsContainer created"), Container);
	if (Container)
	{
		UCanvasPanelSlot* OptionsSlot = Cast<UCanvasPanelSlot>(Container->Slot);
		TestNotNull(TEXT("OptionsSlot exists"), OptionsSlot);
		if (OptionsSlot)
		{
			TestEqual(TEXT("OptionsSlot Anchor Min X is 0"), static_cast<double>(OptionsSlot->GetAnchors().Minimum.X), 0.0);
			TestEqual(TEXT("OptionsSlot Anchor Min Y is 0.5"), static_cast<double>(OptionsSlot->GetAnchors().Minimum.Y), 0.5);
			TestEqual(TEXT("OptionsSlot Anchor Max X is 0"), static_cast<double>(OptionsSlot->GetAnchors().Maximum.X), 0.0);
			TestEqual(TEXT("OptionsSlot Anchor Max Y is 0.5"), static_cast<double>(OptionsSlot->GetAnchors().Maximum.Y), 0.5);
			TestEqual(TEXT("OptionsSlot Alignment X is 0"), static_cast<double>(OptionsSlot->GetAlignment().X), 0.0);
			TestEqual(TEXT("OptionsSlot Alignment Y is 0.5"), static_cast<double>(OptionsSlot->GetAlignment().Y), 0.5);
			TestEqual(TEXT("OptionsSlot Position X is 72"), static_cast<double>(OptionsSlot->GetPosition().X), 72.0);
			TestEqual(TEXT("OptionsSlot Position Y is 0"), static_cast<double>(OptionsSlot->GetPosition().Y), 0.0);
			TestEqual(TEXT("OptionsSlot Size X is 380"), static_cast<double>(OptionsSlot->GetSize().X), 380.0);
			TestEqual(TEXT("OptionsSlot Size Y is 260"), static_cast<double>(OptionsSlot->GetSize().Y), 260.0);
		}
	}

	USDQ_NonBlockingDialogueOptionWidget* OptWidget = NewObject<USDQ_NonBlockingDialogueOptionWidget>(World);
	TestNotNull(TEXT("OptionWidget exists"), OptWidget);
	if (OptWidget)
	{
		OptWidget->WidgetTree = NewObject<UWidgetTree>(OptWidget, TEXT("TestOptWidgetTree"));
		OptWidget->SetupOption(FText::FromString(TEXT("TestOptionText")), 0);
		USizeBox* RootSizeBox = Cast<USizeBox>(OptWidget->GetRootWidget());
		TestNotNull(TEXT("Option root widget is SizeBox"), RootSizeBox);
		if (RootSizeBox)
		{
			TestTrue(TEXT("Option width override is 380"), FMath::IsNearlyEqual(RootSizeBox->GetWidthOverride(), 380.0f));
			TestTrue(TEXT("Option min desired height is 46"), FMath::IsNearlyEqual(RootSizeBox->GetMinDesiredHeight(), 46.0f));
		}
		if (URichTextBlock* RichText = OptWidget->GetOptionText())
		{
			TestTrue(TEXT("Option text WrapTextAt is 340"), FMath::IsNearlyEqual(RichText->GetWrapTextAt(), 340.0f));
			TestTrue(TEXT("Option text AutoWrapText is enabled"), RichText->GetAutoWrapText());
		}
	}

	return true;
}

// 7. DialogueAsset 级别已读功能全局开关测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueAssetEnableReadStateTest,
	"SimpleDialogue_Quest.QuestReview.DialogueAssetEnableReadState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueAssetEnableReadStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_ReadStateDA"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	AActor* OwnerActor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(OwnerActor);
	DialogueComp->RegisterComponent();

	USDQ_DialogueAsset* DA = NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("DA_ReadStateTest"));
	const FName NodeId(TEXT("TestNode"));
	FSDQ_DialogueNode Node;
	Node.NodeGuid = FGuid::NewGuid();

	FSDQ_DialogueOption Opt;
	Opt.OptionGuid = FGuid::NewGuid();
	Opt.OptionText = FText::FromString(TEXT("Option 1"));
	Opt.bTrackReadState = true;
	Opt.NextNodeID = NAME_None;
	Node.Options.Add(Opt);

	DA->GraphNodes.Add(NodeId, Node);
	DA->StartNodeID = NodeId;
#if WITH_EDITOR
	DA->EnsureStableGuids();
#endif

	DA->bEnableOptionReadState = false;
	FSDQ_ResolvedDialoguePath PathDisabled;
	FText FailureReason;
	bool bSuccess = DialogueComp->ResolveDialogueOptionPath(DA, Node.NodeGuid, Opt.OptionGuid, nullptr, PathDisabled, FailureReason, false);
	TestTrue(TEXT("Resolved path successfully when read state disabled"), bSuccess);
	TestFalse(TEXT("Path bTrackOptionReadState is false when DA disables option read state"), PathDisabled.bTrackOptionReadState);

	DA->bEnableOptionReadState = true;
	FSDQ_ResolvedDialoguePath PathEnabled;
	bSuccess = DialogueComp->ResolveDialogueOptionPath(DA, Node.NodeGuid, Opt.OptionGuid, nullptr, PathEnabled, FailureReason, false);
	TestTrue(TEXT("Resolved path successfully when read state enabled"), bSuccess);
	TestTrue(TEXT("Path bTrackOptionReadState is true when DA enables option read state"), PathEnabled.bTrackOptionReadState);

	return true;
}

// 8. 阻塞对话选项容器通过 ScrollBox 支持滚轮滚动及正确定位
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueWidgetScrollBoxTest,
	"SimpleDialogue_Quest.QuestReview.DialogueWidgetScrollBox",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueWidgetScrollBoxTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_ScrollBoxWidget"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_DialogueWidget* Widget = CreateWidget<USDQ_DialogueWidget>(World, USDQ_DialogueWidget::StaticClass());
	if (!TestNotNull(TEXT("DialogueWidget created"), Widget)) return false;

	Widget->ApplyDialogueLayoutPolicy();

	UScrollBox* ScrollBox = Widget->GetOptionsScrollBox();
	TestNotNull(TEXT("OptionsScrollBox exists"), ScrollBox);
	if (ScrollBox)
	{
		TestEqual(TEXT("ScrollBox orientation is vertical"), ScrollBox->GetOrientation(), EOrientation::Orient_Vertical);
		TestEqual(TEXT("ScrollBox consumes mouse wheel when scrolling possible"), ScrollBox->GetConsumeMouseWheel(), EConsumeMouseWheel::WhenScrollingPossible);

		if (UVerticalBoxSlot* Slot = Cast<UVerticalBoxSlot>(ScrollBox->Slot))
		{
			TestEqual(TEXT("ScrollBox slot has Fill size rule"), Slot->GetSize().SizeRule, ESlateSizeRule::Fill);
		}

		UVerticalBox* Container = Widget->GetOptionsContainer();
		TestNotNull(TEXT("OptionsContainer exists"), Container);
		if (Container)
		{
			TestTrue(TEXT("OptionsContainer is inside ScrollBox"), Container->GetParent() == ScrollBox);
		}
	}

	USDQ_DialogueWidget* BpWidget = CreateWidget<USDQ_DialogueWidget>(World, USDQ_DialogueWidget::StaticClass());
	if (TestNotNull(TEXT("BpWidget created"), BpWidget))
	{
		if (!BpWidget->WidgetTree) BpWidget->WidgetTree = NewObject<UWidgetTree>(BpWidget, TEXT("WidgetTree"));
		UVerticalBox* FakeVBox = BpWidget->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("VerticalBox_216"));
		UVerticalBox* FakeOptions = BpWidget->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("OptionsContainer"));
		FakeVBox->AddChild(FakeOptions);
		BpWidget->OptionsContainer = FakeOptions;
		BpWidget->DialogueText = BpWidget->WidgetTree->ConstructWidget<URichTextBlock>(URichTextBlock::StaticClass(), TEXT("DialogueText"));
		BpWidget->DownArrowIndicator = BpWidget->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DownArrowIndicator"));

		BpWidget->ApplyDialogueLayoutPolicy();

		UScrollBox* ReparentedScrollBox = BpWidget->GetOptionsScrollBox();
		TestNotNull(TEXT("ReparentedScrollBox created"), ReparentedScrollBox);
		if (ReparentedScrollBox)
		{
			TestEqual(TEXT("ReparentedScrollBox orientation is vertical"), ReparentedScrollBox->GetOrientation(), EOrientation::Orient_Vertical);
			TestTrue(TEXT("FakeOptions reparented into ReparentedScrollBox"), FakeOptions->GetParent() == ReparentedScrollBox);
			TestTrue(TEXT("ReparentedScrollBox is inside FakeVBox"), ReparentedScrollBox->GetParent() == FakeVBox);
		}
	}

	return true;
}

// 9. 非阻塞字幕自适应多行背景及左侧选项面板独立定位（真实校验文本换行与内容保留）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_NonBlockingAdaptiveSubtitleLayoutTest,
	"SimpleDialogue_Quest.QuestReview.NonBlockingAdaptiveSubtitleLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_NonBlockingAdaptiveSubtitleLayoutTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };

	FSDQ_FeatureConfig InstantTextCfg;
	InstantTextCfg.bEnableTypewriterEffect = false;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(InstantTextCfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TestWorld_AdaptiveSubtitle"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_NonBlockingDialogueWidget* Widget = CreateWidget<USDQ_NonBlockingDialogueWidget>(World, USDQ_NonBlockingDialogueWidget::StaticClass());
	if (!TestNotNull(TEXT("NonBlockingDialogueWidget created"), Widget)) return false;

	Widget->ApplyDialogueLayoutPolicy();

	UBorder* TextPanel = Cast<UBorder>(Widget->GetWidgetFromName(TEXT("DialogueTextPanel")));
	TestNotNull(TEXT("DialogueTextPanel exists"), TextPanel);
	if (TextPanel)
	{
		UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(TextPanel->Slot);
		TestNotNull(TEXT("DialogueTextPanel has CanvasPanelSlot"), PanelSlot);
		if (PanelSlot)
		{
			TestEqual(TEXT("DialogueTextPanel AnchorMin is (0.5, 1.0)"), PanelSlot->GetAnchors().Minimum, FVector2D(0.5f, 1.0f));
			TestEqual(TEXT("DialogueTextPanel AnchorMax is (0.5, 1.0)"), PanelSlot->GetAnchors().Maximum, FVector2D(0.5f, 1.0f));
			TestEqual(TEXT("DialogueTextPanel Alignment is (0.5, 1.0)"), PanelSlot->GetAlignment(), FVector2D(0.5f, 1.0f));
			TestTrue(TEXT("DialogueTextPanel AutoSize is true for adaptive height"), PanelSlot->GetAutoSize());
		}
	}

	UVerticalBox* OptionsContainer = Widget->GetOptionsContainer();
	TestNotNull(TEXT("OptionsContainer exists"), OptionsContainer);
	if (OptionsContainer)
	{
		UCanvasPanelSlot* OptionsSlot = Cast<UCanvasPanelSlot>(OptionsContainer->Slot);
		TestNotNull(TEXT("OptionsContainer has CanvasPanelSlot"), OptionsSlot);
		if (OptionsSlot)
		{
			TestEqual(TEXT("OptionsContainer Anchor is (0.0, 0.5)"), OptionsSlot->GetAnchors().Minimum, FVector2D(0.0f, 0.5f));
			TestEqual(TEXT("OptionsContainer Alignment is (0.0, 0.5)"), OptionsSlot->GetAlignment(), FVector2D(0.0f, 0.5f));
			TestEqual(TEXT("OptionsContainer Position is (72, 0)"), OptionsSlot->GetPosition(), FVector2D(72.0f, 0.0f));
			TestEqual(TEXT("OptionsContainer Size is (380, 260)"), OptionsSlot->GetSize(), FVector2D(380.0f, 260.0f));
			TestFalse(TEXT("OptionsContainer AutoSize is false"), OptionsSlot->GetAutoSize());
		}
	}

	// 验证 PlayNode 真实渲染多行文本且保留换行符与自动换行配置
	const FString ExpectedMultiLine = TEXT("First Line\nSecond Line\nThird Line");
	FSDQ_DialogueNode MultiLineNode;
	MultiLineNode.DialogueText = FText::FromString(ExpectedMultiLine);
	Widget->PlayNode(MultiLineNode);

	URichTextBlock* RichText = Cast<URichTextBlock>(Widget->GetWidgetFromName(TEXT("DialogueText")));
	if (TestNotNull(TEXT("DialogueText exists"), RichText))
	{
		TestEqual(TEXT("DialogueText preserves all newline breaks verbatim"), RichText->GetText().ToString(), ExpectedMultiLine);
		TestTrue(TEXT("DialogueText AutoWrapText is enabled"), RichText->GetAutoWrapText());
		TestTrue(TEXT("DialogueText WrapTextAt is positive for subtitle wrapping"), RichText->GetWrapTextAt() > 0.0f);
	}

	return true;
}

// 10. 验证 bAllowOutOfOrderSkipToStage 默认关闭及弹性读档（跳过坏条目、保留有效条目）
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_OutOfOrderDefaultAndResilientRestoreTest,
	"SimpleDialogue_Quest.QuestReview.OutOfOrderDefaultAndResilientSaveRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_OutOfOrderDefaultAndResilientRestoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FSDQ_QuestStageDef DefaultStageDef;
	TestFalse(TEXT("bAllowOutOfOrderSkipToStage defaults to false"), DefaultStageDef.bAllowOutOfOrderSkipToStage);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("TestWorld_ResilientRestore"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState exists"), PS)) return false;
	PS->SetRole(ROLE_Authority);

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PS);
	PQC->RegisterComponent();
	PS->AddOwnedComponent(PQC);

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	USDQ_QuestAsset* ValidActiveQuest = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_ResilientActive"));
	ValidActiveQuest->QuestGuid = FGuid::NewGuid();
	ValidActiveQuest->InitialStageTag = StageA;
	ValidActiveQuest->Stages.Add(StageA, FSDQ_QuestStageDef());

	USDQ_QuestAsset* ValidCompletedQuest = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_ResilientCompleted"));
	ValidCompletedQuest->QuestGuid = FGuid::NewGuid();
	ValidCompletedQuest->InitialStageTag = StageB;
	ValidCompletedQuest->Stages.Add(StageB, FSDQ_QuestStageDef());

	FSDQ_QuestStateEntry GoodActive;
	GoodActive.QuestAsset = ValidActiveQuest;
	GoodActive.CachedQuestAsset = ValidActiveQuest;
	GoodActive.QuestGuid = ValidActiveQuest->QuestGuid;
	GoodActive.CurrentStageTag = StageA;

	FSDQ_QuestStateEntry CorruptedActive;
	CorruptedActive.QuestGuid = FGuid::NewGuid();
	CorruptedActive.CurrentStageTag = FGameplayTag();

	FSDQ_CompletedQuest GoodCompleted(ValidCompletedQuest, ESDQ_QuestState::Succeeded, { StageB });
	GoodCompleted.CachedQuestAsset = ValidCompletedQuest;
	GoodCompleted.QuestGuid = ValidCompletedQuest->QuestGuid;

	FSDQ_CompletedQuest CorruptedCompleted;
	CorruptedCompleted.QuestGuid = FGuid::NewGuid();

	const TArray<FSDQ_QuestStateEntry> MixedActive = { CorruptedActive, GoodActive };
	const TArray<FSDQ_CompletedQuest> MixedCompleted = { CorruptedCompleted, GoodCompleted };

	TestTrue(TEXT("Resilient RestoreQuestSaveData succeeds despite corrupted entries"),
		PQC->RestoreQuestSaveData(MixedActive, MixedCompleted));
	TestEqual(TEXT("Corrupted active entry skipped; valid active quest retained"),
		PQC->ActivePersonalQuests.Num(), 1);
	TestNotNull(TEXT("Valid active quest is accessible after resilient restore"),
		PQC->GetActiveQuestEntry(ValidActiveQuest));
	TestEqual(TEXT("Corrupted completed entry skipped; valid completed quest retained"),
		PQC->CompletedPersonalQuests.Num(), 1);
	TestTrue(TEXT("Valid completed quest is preserved after resilient restore"),
		PQC->HasCompletedQuest(ValidCompletedQuest));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
