// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/RichTextBlock.h"
#include "Components/SceneComponent.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PassiveDialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "CoreGlobals.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_ItemDefinition.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "NativeGameplayTags.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Tests/SDQ_TestMockTypes.h"
#include "TimerManager.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Types/SDQ_QuestTypes.h"
#include "Types/SDQ_Tags.h"
#include "UI/SDQ_DialogueWidget.h"

namespace SDQAuditRegressionTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Audit_EventHit, "Event.SDQAuditTest.Hit");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Audit_TargetDummy, "Target.SDQAuditTest.Dummy");

	static APawn* SpawnAuthorityPawnWithPQC(UWorld* World, USDQ_PlayerQuestComponent*& OutPQC, const FVector& Location = FVector::ZeroVector)
	{
		OutPQC = nullptr;
		if (!World) return nullptr;
		APawn* Pawn = World->SpawnActor<APawn>();
		if (!Pawn) return nullptr;

		USceneComponent* Root = NewObject<USceneComponent>(Pawn, TEXT("AuditPawnRoot"));
		Pawn->SetRootComponent(Root);
		Root->RegisterComponent();
		Pawn->SetActorLocation(Location);
		Pawn->SetRole(ROLE_Authority);

		OutPQC = NewObject<USDQ_PlayerQuestComponent>(Pawn, TEXT("AuditPQC"));
		OutPQC->RegisterComponent();
		Pawn->AddOwnedComponent(OutPQC);
		return Pawn;
	}

	static USDQ_DialogueAsset* MakeSimpleBlockingDialogue(const TCHAR* Name)
	{
		USDQ_DialogueAsset* DA = NewObject<USDQ_DialogueAsset>(GetTransientPackage(), Name);
		DA->DialogueGuid = FGuid::NewGuid();
		DA->PresentationMode = ESDQ_DialoguePresentationMode::Blocking;

		const FName StartID(TEXT("Start"));
		FSDQ_DialogueNode Node;
		Node.NodeGuid = FGuid::NewGuid();
		Node.DialogueText = FText::FromString(Name);
		FSDQ_DialogueOption Opt;
		Opt.OptionGuid = FGuid::NewGuid();
		Opt.OptionText = FText::FromString(TEXT("OK"));
		Node.Options.Add(Opt);

		DA->GraphNodes.Add(StartID, Node);
		DA->StartNodeID = StartID;
		return DA;
	}

	static void TickTimerStep(UWorld* World, float DeltaSeconds)
	{
		if (!World) return;
		++GFrameCounter;
		World->TimeSeconds += DeltaSeconds;
		World->UnpausedTimeSeconds += DeltaSeconds;
		World->RealTimeSeconds += DeltaSeconds;
		World->GetTimerManager().Tick(DeltaSeconds);
	}
}

// 1. AUD-P0-01: RPC one-time consumption (no relationship farming), cross-operation escalation rejection, and WithValidation bounds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_01_RpcSecurityTest,
	"SimpleDialogue_Quest.Audit.P0_01_RpcSecurityAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_01_RpcSecurityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQAudit_P0_01"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState exists"), PS)) return false;
	PS->SetRole(ROLE_Authority);

	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PS);
	PQC->RegisterComponent();
	PS->AddOwnedComponent(PQC);

	AActor* NPCActor = World->SpawnActor<AActor>();
	NPCActor->SetRole(ROLE_Authority);
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);

	USDQ_NPCDefinition* NPCDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("AuditP001_NPCDef"));
	NPCDef->NPCTag = SDQ_Tags::NPC::Blacksmith;

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP001_Quest"));
	QuestAsset->QuestGuid = FGuid::NewGuid();
	QuestAsset->InitialStageTag = StageA;
	QuestAsset->Stages.Add(StageA, FSDQ_QuestStageDef());
	QuestAsset->Stages.Add(StageB, FSDQ_QuestStageDef());

	// Establish a live authoritative dialogue session so only token consumption & op checks gate the RPCs.
	USDQ_DialogueAsset* DA = SDQAuditRegressionTests::MakeSimpleBlockingDialogue(TEXT("DA_AuditP001"));
	DialogueComp->AvailableDialogues.Add(DA);
	TestTrue(TEXT("Authoritative dialogue session started"), PQC->BeginAuthoritativeDialogueSession(DialogueComp, PS));

	// Part A: One-time consumption of AddRelationship token prevents repeat farming.
	FSDQ_Action_AddRelationship AddRel;
	AddRel.NPCDef = NPCDef;
	AddRel.Amount = 10;
	PQC->ApprovedDialogueActions.Reset();
	PQC->ApprovedDialogueActions.Add(FInstancedStruct::Make(AddRel));

	PQC->Server_AddRelationship(SDQ_Tags::NPC::Blacksmith, 10);
	TestEqual(TEXT("First authorized Server_AddRelationship consumes token (+10)"),
		PQC->GetRelationship(SDQ_Tags::NPC::Blacksmith), 10);

	PQC->Server_AddRelationship(SDQ_Tags::NPC::Blacksmith, 10);
	TestEqual(TEXT("Second replayed Server_AddRelationship is rejected (no farming)"),
		PQC->GetRelationship(SDQ_Tags::NPC::Blacksmith), 10);

	// Part B: StartQuest approval cannot escalate to CompletePersonalQuest or ChangePersonalStage.
	PQC->StartQuest(QuestAsset);
	TestEqual(TEXT("Quest is Active at StageA"), PQC->GetQuestStageTag(QuestAsset), StageA);

	FSDQ_Action_StartQuest StartQuestAct;
	StartQuestAct.QuestAsset = QuestAsset;
	StartQuestAct.bIsGlobalQuest = false;
	PQC->ApprovedDialogueActions.Reset();
	PQC->ApprovedDialogueActions.Add(FInstancedStruct::Make(StartQuestAct));

	PQC->Server_CompletePersonalQuest(QuestAsset, ESDQ_QuestState::Succeeded);
	TestEqual(TEXT("StartQuest approval cannot complete quest via Server_CompletePersonalQuest"),
		PQC->GetQuestState(QuestAsset), ESDQ_QuestState::Active);

	PQC->Server_ChangePersonalStage(QuestAsset, StageB);
	TestEqual(TEXT("StartQuest approval cannot change stage via Server_ChangePersonalStage"),
		PQC->GetQuestStageTag(QuestAsset), StageA);
	TestEqual(TEXT("Unconsumed StartQuest token still present after rejected escalations"),
		PQC->ApprovedDialogueActions.Num(), 1);

	// Part C: WithValidation rejects out-of-range relationship values and invalid quest state enums.
	TestFalse(TEXT("Server_AddRelationship_Validate rejects +1000001"),
		PQC->Server_AddRelationship_Validate(SDQ_Tags::NPC::Blacksmith, 1000001));
	TestFalse(TEXT("Server_AddRelationship_Validate rejects -1000001"),
		PQC->Server_AddRelationship_Validate(SDQ_Tags::NPC::Blacksmith, -1000001));
	TestTrue(TEXT("Server_AddRelationship_Validate accepts normal +25"),
		PQC->Server_AddRelationship_Validate(SDQ_Tags::NPC::Blacksmith, 25));

	TestFalse(TEXT("Server_SetRelationship_Validate rejects +5000000"),
		PQC->Server_SetRelationship_Validate(SDQ_Tags::NPC::Blacksmith, 5000000));
	TestTrue(TEXT("Server_SetRelationship_Validate accepts normal 100"),
		PQC->Server_SetRelationship_Validate(SDQ_Tags::NPC::Blacksmith, 100));

	TestFalse(TEXT("Server_CompletePersonalQuest_Validate rejects forged enum 99"),
		PQC->Server_CompletePersonalQuest_Validate(QuestAsset, static_cast<ESDQ_QuestState>(99)));
	TestTrue(TEXT("Server_CompletePersonalQuest_Validate accepts Succeeded"),
		PQC->Server_CompletePersonalQuest_Validate(QuestAsset, ESDQ_QuestState::Succeeded));

	return true;
}

// 2. AUD-P0-02: GameplayEvent & ReachLocation single broadcast advances +1 (no double +2) and strictly blocks nullptr Instigator.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_02_ObjectiveSingleIncrementTest,
	"SimpleDialogue_Quest.Audit.P0_02_ObjectiveSingleIncrementAndNullInstigator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_02_ObjectiveSingleIncrementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQAudit_P0_02"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* Subsystem = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("NarrativeSubsystem exists"), Subsystem)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC);
	if (!TestNotNull(TEXT("PlayerPawn spawned"), PlayerPawn) || !TestNotNull(TEXT("PQC spawned"), PQC)) return false;

	// Explicitly bind PQC subsystem listeners so both PQC and live Objectives are subscribed simultaneously.
	PQC->EnsureSubsystemBindings();

	const FGameplayTag Stage1 = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag Stage2 = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP002_Quest"));
	QuestAsset->QuestGuid = FGuid::NewGuid();
	QuestAsset->InitialStageTag = Stage1;

	FSDQ_QuestStageDef Stage1Def;
	UQuestObjective_GameplayEvent* EventTemplate = NewObject<UQuestObjective_GameplayEvent>(QuestAsset);
	EventTemplate->EventTag = SDQAuditRegressionTests::TAG_Audit_EventHit;
	EventTemplate->TargetTag = SDQAuditRegressionTests::TAG_Audit_TargetDummy;
	EventTemplate->RequiredCount = 3;
	Stage1Def.Objectives.Add(EventTemplate);

	UQuestObjective_ReachLocation* ReachTemplate = NewObject<UQuestObjective_ReachLocation>(QuestAsset);
	ReachTemplate->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);
	Stage1Def.Objectives.Add(ReachTemplate);

	FSDQ_QuestTransition ToStage2;
	ToStage2.TargetStageTag = Stage2;
	Stage1Def.Transitions.Add(ToStage2);

	FSDQ_QuestStageDef Stage2Def;
	Stage2Def.bAllowOutOfOrderSkipToStage = true;
	UQuestObjective_GameplayEvent* Stage2Event = NewObject<UQuestObjective_GameplayEvent>(QuestAsset);
	Stage2Event->EventTag = SDQ_Tags::Quest::Stage::Return;
	Stage2Event->RequiredCount = 2;
	Stage2Def.Objectives.Add(Stage2Event);

	QuestAsset->Stages.Add(Stage1, Stage1Def);
	QuestAsset->Stages.Add(Stage2, Stage2Def);

	PQC->StartQuest(QuestAsset);
	FSDQ_QuestStateEntry* ActiveEntry = PQC->GetActiveQuestEntry(QuestAsset);
	if (!TestNotNull(TEXT("Quest started"), ActiveEntry)) return false;
	if (!TestEqual(TEXT("Stage1 has 2 live objectives"), ActiveEntry->ActiveObjectives.Num(), 2)) return false;

	USDQ_QuestObjective* LiveEventObj = ActiveEntry->ActiveObjectives[0];
	USDQ_QuestObjective* LiveReachObj = ActiveEntry->ActiveObjectives[1];

	// 1. nullptr Instigator must be strictly blocked (never advances objective or triggers skip).
	Subsystem->BroadcastNarrativeEvent(nullptr, SDQAuditRegressionTests::TAG_Audit_EventHit, SDQAuditRegressionTests::TAG_Audit_TargetDummy, 1);
	TestEqual(TEXT("GameplayEvent with nullptr Instigator does not increment"), LiveEventObj->GetProgress(), 0);

	Subsystem->BroadcastReachLocation(nullptr, nullptr, SDQ_Tags::Quest::Location::Forge);
	TestEqual(TEXT("ReachLocation with nullptr Instigator does not increment"), LiveReachObj->GetProgress(), 0);

	Subsystem->BroadcastNarrativeEvent(nullptr, SDQ_Tags::Quest::Stage::Return, FGameplayTag(), 1);
	TestEqual(TEXT("Out-of-order skip blocked for nullptr Instigator"), PQC->GetQuestStageTag(QuestAsset), Stage1);

	// 2. Single valid broadcast increments GameplayEvent by strictly +1 (no double +2).
	Subsystem->BroadcastNarrativeEvent(PlayerPawn, SDQAuditRegressionTests::TAG_Audit_EventHit, SDQAuditRegressionTests::TAG_Audit_TargetDummy, 1);
	TestEqual(TEXT("Single GameplayEvent broadcast increments progress by exactly +1 (no double +2)"),
		LiveEventObj->GetProgress(), 1);

	// 3. Single valid ReachLocation broadcast increments by strictly +1.
	Subsystem->BroadcastReachLocation(PlayerPawn, nullptr, SDQ_Tags::Quest::Location::Forge);
	TestEqual(TEXT("Single ReachLocation broadcast increments progress by exactly +1"), LiveReachObj->GetProgress(), 1);
	TestTrue(TEXT("ReachLocation objective completed"), LiveReachObj->IsCompleted());

	// 4. Out-of-order skip to Stage2 with valid PlayerPawn advances Stage2 objective by exactly +1.
	Subsystem->BroadcastNarrativeEvent(PlayerPawn, SDQ_Tags::Quest::Stage::Return, FGameplayTag(), 1);
	TestEqual(TEXT("Quest skipped out-of-order to Stage2 on matching event"), PQC->GetQuestStageTag(QuestAsset), Stage2);
	ActiveEntry = PQC->GetActiveQuestEntry(QuestAsset);
	if (TestNotNull(TEXT("Active entry still valid after skip"), ActiveEntry) &&
		TestEqual(TEXT("Stage2 has 1 live objective"), ActiveEntry->ActiveObjectives.Num(), 1))
	{
		TestEqual(TEXT("Stage2 objective progressed by exactly +1 after out-of-order skip"),
			ActiveEntry->ActiveObjectives[0]->GetProgress(), 1);
	}

	return true;
}

// 3. AUD-P0-03: WQC initializes ActiveQuests.OwningComponent in constructor so JIP PostReplicatedAdd before BeginPlay works.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_03_WorldQuestConstructorOwnerTest,
	"SimpleDialogue_Quest.Audit.P0_03_WorldQuestOwningComponentInConstructor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_03_WorldQuestConstructorOwnerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P0_03"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	if (!TestNotNull(TEXT("GameState exists"), GS)) return false;

	// Construct WQC WITHOUT calling BeginPlay() to simulate early JIP replication order.
	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	TestEqual(TEXT("WQC constructor sets ActiveQuests.OwningComponent immediately"),
		WQC->ActiveQuests.OwningComponent.Get(), WQC);
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	USDQ_QuestAsset* WorldQuest = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP003_WorldQuest"));
	WorldQuest->QuestGuid = FGuid::NewGuid();
	WorldQuest->InitialStageTag = StageA;
	FSDQ_QuestStageDef StageDef;
	UQuestObjective_ReachLocation* Obj = NewObject<UQuestObjective_ReachLocation>(WorldQuest);
	Obj->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);
	StageDef.Objectives.Add(Obj);
	WorldQuest->Stages.Add(StageA, StageDef);

	FSDQ_QuestStateEntry ReplicatedEntry;
	ReplicatedEntry.QuestAsset = WorldQuest;
	ReplicatedEntry.CachedQuestAsset = WorldQuest;
	ReplicatedEntry.QuestGuid = WorldQuest->QuestGuid;
	ReplicatedEntry.CurrentStageTag = StageA;
	WQC->ActiveQuests.Items.Add(ReplicatedEntry);

	// Fire FastArray PostReplicatedAdd BEFORE BeginPlay().
	WQC->ActiveQuests.Items[0].PostReplicatedAdd(WQC->ActiveQuests);
	TestEqual(TEXT("JIP PostReplicatedAdd before BeginPlay synced client stage objectives"),
		WQC->ActiveQuests.Items[0].ActiveObjectives.Num(), 1);
	TestEqual(TEXT("LastSyncedStageTag updated during pre-BeginPlay PostReplicatedAdd"),
		WQC->ActiveQuests.Items[0].LastSyncedStageTag, StageA);

	return true;
}

// 4. AUD-P0-04: ClearAllActiveQuests / CompleteQuest / RestoreQuestSaveData clear TrackedQuestGuid (no ghost resurrection).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_04_TrackedQuestGuidClearedTest,
	"SimpleDialogue_Quest.Audit.P0_04_TrackedQuestGuidNoGhostResurrection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_04_TrackedQuestGuidClearedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQAudit_P0_04"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* Pawn = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC);
	if (!TestNotNull(TEXT("Pawn spawned"), Pawn) || !TestNotNull(TEXT("PQC spawned"), PQC)) return false;

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	USDQ_QuestAsset* QuestA = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP004_QuestA"));
	QuestA->QuestGuid = FGuid::NewGuid();
	QuestA->InitialStageTag = StageA;
	QuestA->Stages.Add(StageA, FSDQ_QuestStageDef());

	// Case A: ClearAllActiveQuests clears both TrackedQuest and TrackedQuestGuid.
	PQC->StartQuest(QuestA);
	PQC->SetTrackedQuest(QuestA);
	TestEqual(TEXT("TrackedQuest set to QuestA"), PQC->TrackedQuest.Get(), QuestA);
	TestEqual(TEXT("TrackedQuestGuid matches QuestA"), PQC->GetTrackedQuestGuid(), QuestA->GetStableQuestGuid());

	PQC->ClearAllActiveQuests();
	TestNull(TEXT("TrackedQuest is null after ClearAllActiveQuests"), PQC->TrackedQuest.Get());
	TestFalse(TEXT("TrackedQuestGuid invalidated after ClearAllActiveQuests"), PQC->GetTrackedQuestGuid().IsValid());
	PQC->ResolveTrackedQuestFromGuid();
	TestNull(TEXT("ResolveTrackedQuestFromGuid does not resurrect cleared tracked quest"), PQC->TrackedQuest.Get());

	// Case B: CompleteQuest clears both TrackedQuest and TrackedQuestGuid.
	PQC->StartQuest(QuestA);
	PQC->SetTrackedQuest(QuestA);
	PQC->CompleteQuest(QuestA, ESDQ_QuestState::Succeeded);
	TestNull(TEXT("TrackedQuest is null after CompleteQuest"), PQC->TrackedQuest.Get());
	TestFalse(TEXT("TrackedQuestGuid invalidated after CompleteQuest"), PQC->GetTrackedQuestGuid().IsValid());
	PQC->ResolveTrackedQuestFromGuid();
	TestNull(TEXT("ResolveTrackedQuestFromGuid does not resurrect completed quest"), PQC->TrackedQuest.Get());

	// Case C: RestoreQuestSaveData clears stale TrackedQuestGuid when tracked quest is absent from restored state.
	PQC->CompletedPersonalQuests.Empty();
	PQC->StartQuest(QuestA);
	PQC->SetTrackedQuest(QuestA);
	TestTrue(TEXT("RestoreQuestSaveData succeeds with empty save"), PQC->RestoreQuestSaveData({}, {}));
	TestNull(TEXT("TrackedQuest is null after RestoreQuestSaveData"), PQC->TrackedQuest.Get());
	TestFalse(TEXT("TrackedQuestGuid invalidated after RestoreQuestSaveData"), PQC->GetTrackedQuestGuid().IsValid());
	PQC->ResolveTrackedQuestFromGuid();
	TestNull(TEXT("ResolveTrackedQuestFromGuid does not resurrect quest after RestoreQuestSaveData"), PQC->TrackedQuest.Get());

	return true;
}

// 5. AUD-P0-05: Quest stage self-loop and 2-node transition cycle terminate cleanly under iteration cap without crash/hang.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_05_QuestCycleGuardTest,
	"SimpleDialogue_Quest.Audit.P0_05_QuestStageCycleGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_05_QuestCycleGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQAudit_P0_05"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_PlayerQuestComponent* PQC = nullptr;
	SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC);

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	GS->SetRole(ROLE_Authority);
	World->SetGameState(GS);
	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	// Case A: Self-loop (StageA -> StageA)
	USDQ_QuestAsset* SelfLoopQuest = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP005_SelfLoop"));
	SelfLoopQuest->QuestGuid = FGuid::NewGuid();
	SelfLoopQuest->InitialStageTag = StageA;
	FSDQ_QuestStageDef SelfDef;
	FSDQ_QuestTransition SelfTrans;
	SelfTrans.TargetStageTag = StageA;
	SelfTrans.bRequireAllStageObjectivesComplete = false;
	SelfDef.Transitions.Add(SelfTrans);
	SelfLoopQuest->Stages.Add(StageA, SelfDef);

	PQC->StartQuest(SelfLoopQuest);
	PQC->EvaluateTransitions(SelfLoopQuest);
	TestEqual(TEXT("Self-loop quest remains active at StageA without hanging"), PQC->GetQuestStageTag(SelfLoopQuest), StageA);

	// Case B: 2-node unconditional cycle (StageA <-> StageB) on both Personal and World quest components
	USDQ_QuestAsset* TwoNodeCycleQuest = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("AuditP005_TwoNodeCycle"));
	TwoNodeCycleQuest->QuestGuid = FGuid::NewGuid();
	TwoNodeCycleQuest->InitialStageTag = StageA;

	FSDQ_QuestStageDef CycleDefA;
	FSDQ_QuestTransition AToB;
	AToB.TargetStageTag = StageB;
	AToB.bRequireAllStageObjectivesComplete = false;
	CycleDefA.Transitions.Add(AToB);

	FSDQ_QuestStageDef CycleDefB;
	FSDQ_QuestTransition BToA;
	BToA.TargetStageTag = StageA;
	BToA.bRequireAllStageObjectivesComplete = false;
	CycleDefB.Transitions.Add(BToA);

	TwoNodeCycleQuest->Stages.Add(StageA, CycleDefA);
	TwoNodeCycleQuest->Stages.Add(StageB, CycleDefB);

	PQC->StartQuest(TwoNodeCycleQuest);
	PQC->EvaluateTransitions(TwoNodeCycleQuest);
	TestEqual(TEXT("Personal 2-node cycle terminated safely and remains active"),
		PQC->GetQuestState(TwoNodeCycleQuest), ESDQ_QuestState::Active);

	WQC->StartQuest(TwoNodeCycleQuest);
	WQC->EvaluateTransitions(TwoNodeCycleQuest);
	TestEqual(TEXT("World 2-node cycle terminated safely and remains active"),
		WQC->GetQuestState(TwoNodeCycleQuest), ESDQ_QuestState::Active);

	return true;
}

// 6. AUD-P0-06 & AUD-P1-16: ResolveDialogueOptionPath rejects locked EnableConditions, hidden ShowConditions, and truncated NonBlocking options.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_06_P1_16_OptionValidationTest,
	"SimpleDialogue_Quest.Audit.P0_06_P1_16_OptionEnableAndHiddenRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_06_P1_16_OptionValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P0_06"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC);
	USDQ_TestInventoryComponent* InvComp = NewObject<USDQ_TestInventoryComponent>(PlayerPawn);
	InvComp->Money = 100;
	InvComp->RegisterComponent();
	PlayerPawn->AddOwnedComponent(InvComp);

	AActor* NPCActor = World->SpawnActor<AActor>();
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);

	USDQ_DialogueAsset* DA = NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("DA_AuditP006"));
	DA->PresentationMode = ESDQ_DialoguePresentationMode::NonBlocking;
	DA->NonBlockingMaxOptions = 1;

	const FName StartID(TEXT("Start"));
	FSDQ_DialogueNode StartNode;
	StartNode.NodeGuid = FGuid::NewGuid();

	FSDQ_Condition_HasMoney Need500;
	Need500.RequiredAmount = 500;

	// Opt0: Visible but locked by EnableConditions (needs 500 gold)
	FSDQ_DialogueOption LockedOpt;
	LockedOpt.OptionGuid = FGuid::NewGuid();
	LockedOpt.OptionText = FText::FromString(TEXT("Bribe 500g"));
	LockedOpt.LockedReasonText = FText::FromString(TEXT("Need 500 gold"));
	LockedOpt.EnableConditions.Add(FInstancedStruct::Make(Need500));

	// Opt1: Hidden by ShowConditions (needs 500 gold)
	FSDQ_DialogueOption HiddenOpt;
	HiddenOpt.OptionGuid = FGuid::NewGuid();
	HiddenOpt.OptionText = FText::FromString(TEXT("Hidden Secret"));
	HiddenOpt.ShowConditions.Add(FInstancedStruct::Make(Need500));

	// Opt2: Unconditional, but truncated beyond NonBlockingMaxOptions=1 when Opt0 already fills slot 0
	FSDQ_DialogueOption TruncatedOpt;
	TruncatedOpt.OptionGuid = FGuid::NewGuid();
	TruncatedOpt.OptionText = FText::FromString(TEXT("Overflow Choice"));

	StartNode.Options = { LockedOpt, HiddenOpt, TruncatedOpt };
	DA->GraphNodes.Add(StartID, StartNode);
	DA->StartNodeID = StartID;
	DialogueComp->SetDialogueSessionState(PlayerPawn, DA, StartID);

	FSDQ_ResolvedDialoguePath OutPath;
	FText FailureReason;

	// 1. Locked option rejected by EnableConditions (AUD-P0-06)
	TestFalse(TEXT("Locked option fails ResolveDialogueOptionPath when EnableConditions unsatisfied"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, LockedOpt.OptionGuid, PlayerPawn, OutPath, FailureReason, true));
	TestEqual(TEXT("Locked option returns configured LockedReasonText"),
		FailureReason.ToString(), FString(TEXT("Need 500 gold")));

	// 2. Hidden option rejected by ShowConditions
	TestFalse(TEXT("Hidden option fails ResolveDialogueOptionPath when ShowConditions unsatisfied"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, HiddenOpt.OptionGuid, PlayerPawn, OutPath, FailureReason, true));

	// 3. Option truncated past NonBlockingMaxOptions=1 rejected (AUD-P1-16)
	TestFalse(TEXT("Option beyond NonBlockingMaxOptions truncation cap is rejected"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, TruncatedOpt.OptionGuid, PlayerPawn, OutPath, FailureReason, true));

	// 4. Non-existent OptionGuid rejected
	TestFalse(TEXT("Forged unknown OptionGuid is rejected"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, FGuid::NewGuid(), PlayerPawn, OutPath, FailureReason, true));

	// 5. Grant 600 gold + raise max options: now LockedOpt and HiddenOpt resolve cleanly.
	InvComp->Money = 600;
	DA->NonBlockingMaxOptions = 3;
	TestTrue(TEXT("Locked option resolves once EnableConditions satisfied"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, LockedOpt.OptionGuid, PlayerPawn, OutPath, FailureReason, true));
	TestTrue(TEXT("Hidden option resolves once ShowConditions satisfied"),
		DialogueComp->ResolveDialogueOptionPath(DA, StartNode.NodeGuid, HiddenOpt.OptionGuid, PlayerPawn, OutPath, FailureReason, true));

	return true;
}

// 7. AUD-P0-07: SDQ_ExecuteActionBatch cumulative item/money overdraft interception, zero partial commit, and INT32_MIN overflow safety.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_07_ActionBatchCumulativePreflightTest,
	"SimpleDialogue_Quest.Audit.P0_07_ActionBatchCumulativePreflightAndInt32Min",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_07_ActionBatchCumulativePreflightTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P0_07"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC);
	USDQ_TestInventoryComponent* InvComp = NewObject<USDQ_TestInventoryComponent>(PlayerPawn);
	InvComp->RegisterComponent();
	PlayerPawn->AddOwnedComponent(InvComp);

	USDQ_ItemDefinition* OreDef = NewObject<USDQ_ItemDefinition>(GetTransientPackage(), TEXT("AuditP007_Ore"));
	OreDef->ItemTag = SDQ_Tags::Quest::Stage::Return;
	USDQ_NPCDefinition* NPCDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("AuditP007_NPC"));
	NPCDef->NPCTag = SDQ_Tags::NPC::Blacksmith;

	InvComp->Items.Add(OreDef->ItemTag, 5);
	InvComp->Money = 100;

	FSDQ_NarrativeExecutionContext Context;
	Context.Interactor = PlayerPawn;

	// Case A: Two RemoveItem(4) actions (each <= 5, combined 8 > 5) must fail preflight with zero partial deduction.
	{
		FSDQ_Action_AddRelationship BonusRel;
		BonusRel.NPCDef = NPCDef;
		BonusRel.Amount = 15;

		FSDQ_Action_RemoveItem Remove4;
		Remove4.ItemDef = OreDef;
		Remove4.Count = 4;

		const TArray<FInstancedStruct> Batch = {
			FInstancedStruct::Make(BonusRel),
			FInstancedStruct::Make(Remove4),
			FInstancedStruct::Make(Remove4)
		};

		const FSDQ_ActionBatchResult Res = SDQ_ExecuteActionBatch(Batch, Context, ESDQ_ActionExecutionDomain::Authority);
		TestFalse(TEXT("Cumulative item removal overdraft (4+4 > 5) is rejected"), Res.bSucceeded);
		TestEqual(TEXT("Zero actions executed on cumulative item overdraft"), Res.ExecutedCount, 0);
		TestEqual(TEXT("Item count untouched (no partial commit)"), InvComp->Items.FindRef(OreDef->ItemTag), 5);
		TestEqual(TEXT("Preceding AddRelationship untouched (no partial commit)"), PQC->GetRelationship(SDQ_Tags::NPC::Blacksmith), 0);
	}

	// Case B: Two MoneyModifier(-70) actions (each <= 100, combined -140 > 100) must fail preflight with zero partial deduction.
	{
		FSDQ_Action_MoneyModifier Spend70;
		Spend70.Amount = -70;

		const TArray<FInstancedStruct> Batch = {
			FInstancedStruct::Make(Spend70),
			FInstancedStruct::Make(Spend70)
		};

		const FSDQ_ActionBatchResult Res = SDQ_ExecuteActionBatch(Batch, Context, ESDQ_ActionExecutionDomain::Authority);
		TestFalse(TEXT("Cumulative money overdraft (-70 + -70 > 100) is rejected"), Res.bSucceeded);
		TestEqual(TEXT("Zero actions executed on cumulative money overdraft"), Res.ExecutedCount, 0);
		TestEqual(TEXT("Player money untouched (stays 100)"), InvComp->Money, static_cast<int64>(100));
	}

	// Case C: INT32_MIN money modifier must not signed-overflow and must cleanly fail.
	{
		FSDQ_Action_MoneyModifier MinIntSpend;
		MinIntSpend.Amount = MIN_int32;

		const TArray<FInstancedStruct> Batch = { FInstancedStruct::Make(MinIntSpend) };
		const FSDQ_ActionBatchResult Res = SDQ_ExecuteActionBatch(Batch, Context, ESDQ_ActionExecutionDomain::Authority);
		TestFalse(TEXT("INT32_MIN MoneyModifier rejected cleanly without signed overflow"), Res.bSucceeded);
		TestEqual(TEXT("Player money remains 100 after INT32_MIN rejection"), InvComp->Money, static_cast<int64>(100));
	}

	// Case D: Valid cumulative batch (2+3 items and -40+-60 gold) executes atomically.
	{
		FSDQ_Action_RemoveItem Remove2;
		Remove2.ItemDef = OreDef;
		Remove2.Count = 2;
		FSDQ_Action_RemoveItem Remove3;
		Remove3.ItemDef = OreDef;
		Remove3.Count = 3;
		FSDQ_Action_MoneyModifier Spend40;
		Spend40.Amount = -40;
		FSDQ_Action_MoneyModifier Spend60;
		Spend60.Amount = -60;

		const TArray<FInstancedStruct> Batch = {
			FInstancedStruct::Make(Remove2),
			FInstancedStruct::Make(Remove3),
			FInstancedStruct::Make(Spend40),
			FInstancedStruct::Make(Spend60)
		};

		const FSDQ_ActionBatchResult Res = SDQ_ExecuteActionBatch(Batch, Context, ESDQ_ActionExecutionDomain::Authority);
		TestTrue(TEXT("Exact cumulative affordable batch succeeds"), Res.bSucceeded);
		TestEqual(TEXT("All 4 actions executed"), Res.ExecutedCount, 4);
		TestEqual(TEXT("Items reduced to 0"), InvComp->Items.FindRef(OreDef->ItemTag), 0);
		TestEqual(TEXT("Money reduced to 0"), InvComp->Money, static_cast<int64>(0));
	}

	return true;
}

// 8. AUD-P0-08: Clearing ActiveExclusiveInteractor unblocks subsequent passive dialogues (no permanent RejectedNPCLocked).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_08_ExclusiveLockPassiveUnblockTest,
	"SimpleDialogue_Quest.Audit.P0_08_ExclusiveLockClearedUnblocksPassive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_08_ExclusiveLockPassiveUnblockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P0_08"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_PlayerQuestComponent* PQC_A = nullptr;
	APawn* PlayerA = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC_A, FVector(100.f, 0.f, 0.f));
	USDQ_PlayerQuestComponent* PQC_B = nullptr;
	APawn* PlayerB = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC_B, FVector(120.f, 0.f, 0.f));

	AActor* NPC = World->SpawnActor<AActor>();
	USceneComponent* NPCRoot = NewObject<USceneComponent>(NPC, TEXT("AuditNPCRoot"));
	NPC->SetRootComponent(NPCRoot);
	NPCRoot->RegisterComponent();
	NPC->SetRole(ROLE_Authority);

	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPC);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
	DialogueComp->bExclusiveSingleInteractor = true;
	DialogueComp->RegisterComponent();
	NPC->AddOwnedComponent(DialogueComp);

	USDQ_PassiveDialogueComponent* PassiveComp = NewObject<USDQ_PassiveDialogueComponent>(NPC);
	PassiveComp->BusyPolicy = ESDQ_PassiveBusyPolicy::Skip;
	PassiveComp->RegisterComponent();
	NPC->AddOwnedComponent(PassiveComp);

	USDQ_DialogueAsset* ActiveDA = SDQAuditRegressionTests::MakeSimpleBlockingDialogue(TEXT("DA_AuditP008_Active"));
	USDQ_DialogueAsset* PassiveDA = SDQAuditRegressionTests::MakeSimpleBlockingDialogue(TEXT("DA_AuditP008_Passive"));
	DialogueComp->AvailableDialogues = { ActiveDA };
	PassiveComp->PassiveDialogues = { PassiveDA };

	// Player A acquires authoritative exclusive lock on NPC.
	TestTrue(TEXT("Player A begins exclusive authoritative dialogue"),
		PQC_A->BeginAuthoritativeDialogueSession(DialogueComp, PlayerA));
	TestEqual(TEXT("Exclusive interactor is Player A"), DialogueComp->GetExclusiveInteractor(), static_cast<AActor*>(PlayerA));

	// While locked by Player A, passive trigger for Player B is rejected with RejectedNPCLocked.
	TestEqual(TEXT("Player B passive dialogue rejected while Player A holds exclusive lock"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerB),
		ESDQ_PassiveTriggerResult::RejectedNPCLocked);

	// Player A ends session -> exclusive lock must be cleared automatically.
	PQC_A->EndActiveDialogueSession(false);
	TestNull(TEXT("Exclusive interactor cleared when Player A ends session"), DialogueComp->GetExclusiveInteractor());

	// Player B passive dialogue now triggers cleanly (not permanently stuck in RejectedNPCLocked).
	TestEqual(TEXT("Player B passive dialogue triggers after exclusive lock cleared"),
		PassiveComp->TryTriggerPassiveDialogue(PlayerB),
		ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("Player B owns active dialogue session"), PQC_B->GetActiveDialogueComponent(), DialogueComp);

	PQC_B->EndActiveDialogueSession(false);
	return true;
}

// 9. AUD-P0-10 & AUD-P0-12: Registered DialogueComponent Save/Load capture & write-back + split-screen LocalPlayer_1 isolation.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_10_P0_12_NpcPersistenceAndSplitScreenTest,
	"SimpleDialogue_Quest.Audit.P0_10_P0_12_NpcPersistenceAndSplitScreenIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_10_P0_12_NpcPersistenceAndSplitScreenTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance exists"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQAudit_P0_10_12"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* Subsystem = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("NarrativeSubsystem exists"), Subsystem)) return false;

	APlayerController* PC0 = World->SpawnActor<APlayerController>();
	APlayerController* PC1 = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PC0 exists"), PC0) || !TestNotNull(TEXT("PC1 exists"), PC1)) return false;
	PC0->SetRole(ROLE_Authority);
	PC1->SetRole(ROLE_Authority);

	USDQ_PlayerQuestComponent* PQC0 = NewObject<USDQ_PlayerQuestComponent>(PC0);
	PQC0->RegisterComponent();
	PC0->AddOwnedComponent(PQC0);

	USDQ_PlayerQuestComponent* PQC1 = NewObject<USDQ_PlayerQuestComponent>(PC1);
	PQC1->RegisterComponent();
	PC1->AddOwnedComponent(PQC1);

	// Attach headless-safe split-screen LocalPlayer 0 and LocalPlayer 1 (Outer MUST be GEngine).
	USDQ_TestLocalPlayer* LP0 = NewObject<USDQ_TestLocalPlayer>(GEngine);
	LP0->OverrideLocalPlayerIndex = 0;
	USDQ_TestLocalPlayer* LP1 = NewObject<USDQ_TestLocalPlayer>(GEngine);
	LP1->OverrideLocalPlayerIndex = 1;
	GameInstance->AddLocalPlayer(LP0, FPlatformUserId::CreateFromInternalId(0));
	GameInstance->AddLocalPlayer(LP1, FPlatformUserId::CreateFromInternalId(1));
	PC0->SetPlayer(LP0);
	PC1->SetPlayer(LP1);

	ON_SCOPE_EXIT
	{
		if (PC0) PC0->Player = nullptr;
		if (PC1) PC1->Player = nullptr;
		if (LP0) LP0->PlayerController = nullptr;
		if (LP1) LP1->PlayerController = nullptr;
		GameInstance->RemoveLocalPlayer(LP1);
		GameInstance->RemoveLocalPlayer(LP0);
	};

	TestEqual(TEXT("Split-screen GameInstance has 2 local players"), GameInstance->GetNumLocalPlayers(), 2);
	TestEqual(TEXT("PC0 local player index is 0"), PC0->GetLocalPlayer()->GetLocalPlayerIndex(), 0);
	TestEqual(TEXT("PC1 local player index is 1"), PC1->GetLocalPlayer()->GetLocalPlayerIndex(), 1);

	// Part 1 (AUD-P0-10): Registered DialogueComponent is captured by SaveNarrativeState and restored by LoadNarrativeState.
	AActor* NPCActor = World->SpawnActor<AActor>();
	NPCActor->SetRole(ROLE_Authority);
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);
	Subsystem->RegisterDialogueComponent(DialogueComp);

	const FGuid PlayedGuid = FGuid::NewGuid();
	DialogueComp->SetPlayedDialogueGuids({ PlayedGuid });
	PQC0->SetRelationship(SDQ_Tags::NPC::Blacksmith, 77);
	PQC1->SetRelationship(SDQ_Tags::NPC::Blacksmith, 33);

	USDQ_SaveGame* FullSave = NewObject<USDQ_SaveGame>(GameInstance);
	Subsystem->SaveNarrativeState(FullSave, PC0);

	if (TestTrue(TEXT("Save captured DialogueStateByNPC for registered Blacksmith"),
		FullSave->DialogueStateByNPC.Contains(SDQ_Tags::NPC::Blacksmith)))
	{
		TestTrue(TEXT("Save captured NPC played dialogue GUID"),
			FullSave->DialogueStateByNPC[SDQ_Tags::NPC::Blacksmith].PlayedDialogueGuids.Contains(PlayedGuid));
	}
	TestTrue(TEXT("Save isolated LocalPlayer_0 key"), FullSave->PlayerQuestData.Contains(TEXT("LocalPlayer_0")));
	TestTrue(TEXT("Save isolated LocalPlayer_1 key"), FullSave->PlayerQuestData.Contains(TEXT("LocalPlayer_1")));
	if (const FSDQ_PlayerSaveData* Data0 = FullSave->PlayerQuestData.Find(TEXT("LocalPlayer_0")))
	{
		TestEqual(TEXT("LocalPlayer_0 relationship saved as 77"), Data0->NPCRelationships.FindRef(SDQ_Tags::NPC::Blacksmith), 77);
	}
	if (const FSDQ_PlayerSaveData* Data1 = FullSave->PlayerQuestData.Find(TEXT("LocalPlayer_1")))
	{
		TestEqual(TEXT("LocalPlayer_1 relationship saved as 33"), Data1->NPCRelationships.FindRef(SDQ_Tags::NPC::Blacksmith), 33);
	}

	// Clear NPC memory & load back: registered DialogueComponent must be updated.
	DialogueComp->SetPlayedDialogueGuids({});
	Subsystem->ClearCachedNarrativeState();
	TestTrue(TEXT("LoadNarrativeState succeeds"), Subsystem->LoadNarrativeState(FullSave, PC0));
	TestTrue(TEXT("Registered DialogueComponent restored played GUID from save"),
		DialogueComp->GetPlayedDialogueGuids().Contains(PlayedGuid));

	// Part 2 (AUD-P0-12): Save containing ONLY LocalPlayer_0 must NEVER match split-screen LocalPlayer_1.
	USDQ_SaveGame* OnlyP0Save = NewObject<USDQ_SaveGame>(GameInstance);
	FSDQ_PlayerSaveData P0OnlyData;
	P0OnlyData.NPCRelationships.Add(SDQ_Tags::NPC::Blacksmith, 91);
	OnlyP0Save->PlayerQuestData.Add(TEXT("LocalPlayer_0"), P0OnlyData);

	PQC0->SetAllRelationships({});
	PQC1->SetAllRelationships({});
	Subsystem->ClearCachedNarrativeState();

	TestTrue(TEXT("LoadNarrativeState with OnlyP0Save succeeds"), Subsystem->LoadNarrativeState(OnlyP0Save, PC1));
	TestEqual(TEXT("LocalPlayer_0 restored its own save (91)"), PQC0->GetRelationship(SDQ_Tags::NPC::Blacksmith), 91);
	TestEqual(TEXT("Split-screen LocalPlayer_1 NEVER inherits LocalPlayer_0 save (stays 0)"),
		PQC1->GetRelationship(SDQ_Tags::NPC::Blacksmith), 0);

	// Also verify RestorePlayerStateFromSavedData on PC1 does not inherit LocalPlayer_0.
	TestFalse(TEXT("RestorePlayerStateFromSavedData returns false for missing LocalPlayer_1"),
		Subsystem->RestorePlayerStateFromSavedData(PC1));
	TestEqual(TEXT("PC1 relationship still 0 after RestorePlayerStateFromSavedData"),
		PQC1->GetRelationship(SDQ_Tags::NPC::Blacksmith), 0);

	return true;
}

// 10. AUD-P1-11: BusyPolicy::ForceInterrupt never bypasses OnCanTriggerTargetFilter.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_11_ForceInterruptRespectsFilterTest,
	"SimpleDialogue_Quest.Audit.P1_11_ForceInterruptRespectsTargetFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_11_ForceInterruptRespectsFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P1_11"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	USDQ_PlayerQuestComponent* PQC = nullptr;
	APawn* PlayerPawn = SDQAuditRegressionTests::SpawnAuthorityPawnWithPQC(World, PQC, FVector::ZeroVector);

	auto SpawnNpc = [&](const FVector& Pos, USDQ_DialogueComponent*& OutDC, USDQ_PassiveDialogueComponent*& OutPC) -> AActor*
	{
		AActor* Actor = World->SpawnActor<AActor>();
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(Pos);
		Actor->SetRole(ROLE_Authority);

		OutDC = NewObject<USDQ_DialogueComponent>(Actor);
		OutDC->NPCTag = SDQ_Tags::NPC::Blacksmith;
		OutDC->RegisterComponent();
		Actor->AddOwnedComponent(OutDC);

		OutPC = NewObject<USDQ_PassiveDialogueComponent>(Actor);
		OutPC->RegisterComponent();
		Actor->AddOwnedComponent(OutPC);
		return Actor;
	};

	USDQ_DialogueComponent* DCA = nullptr;
	USDQ_PassiveDialogueComponent* PCA = nullptr;
	SpawnNpc(FVector(100.f, -80.f, 0.f), DCA, PCA);

	USDQ_DialogueComponent* DCB = nullptr;
	USDQ_PassiveDialogueComponent* PCB = nullptr;
	SpawnNpc(FVector(100.f, 80.f, 0.f), DCB, PCB);

	USDQ_DialogueAsset* ActiveA = SDQAuditRegressionTests::MakeSimpleBlockingDialogue(TEXT("DA_AuditP111_A"));
	USDQ_DialogueAsset* PassiveB = SDQAuditRegressionTests::MakeSimpleBlockingDialogue(TEXT("DA_AuditP111_B"));
	DCA->AvailableDialogues = { ActiveA };
	PCB->PassiveDialogues = { PassiveB };
	PCB->BusyPolicy = ESDQ_PassiveBusyPolicy::ForceInterrupt;

	TestTrue(TEXT("Player starts active dialogue with NPC A"), PQC->BeginAuthoritativeDialogueSession(DCA, PlayerPawn));

	bool bFilterAllows = false;
	PCB->OnCanTriggerTargetFilter.BindLambda([&bFilterAllows](AActor*) -> bool { return bFilterAllows; });

	// Filter rejects -> ForceInterrupt MUST NOT bypass it or interrupt NPC A.
	TestEqual(TEXT("ForceInterrupt rejected when OnCanTriggerTargetFilter returns false"),
		PCB->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::RejectedBusySkipped);
	TestEqual(TEXT("NPC A remains active dialogue component"), PQC->GetActiveDialogueComponent(), DCA);
	TestEqual(TEXT("NPC A dialogue remains uninterrupted"), DCA->GetCurrentDialogue(), ActiveA);
	TestNull(TEXT("NPC B did not start dialogue"), DCB->GetCurrentDialogue());

	// Filter allows -> ForceInterrupt now succeeds and takes over session.
	bFilterAllows = true;
	TestEqual(TEXT("ForceInterrupt triggers once OnCanTriggerTargetFilter returns true"),
		PCB->TryTriggerPassiveDialogue(PlayerPawn),
		ESDQ_PassiveTriggerResult::Triggered);
	TestEqual(TEXT("NPC B now owns active dialogue session"), PQC->GetActiveDialogueComponent(), DCB);

	PCB->OnCanTriggerTargetFilter.Unbind();
	DCB->EndDialogue();
	return true;
}

// 11. AUD-P1-24 & AUD-P1-25: FormatNarrativeTokens single-pass anti-injection + RichText typewriter auto-close & isolated '<' safety.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_24_P1_25_TokensAndRichTextTypewriterTest,
	"SimpleDialogue_Quest.Audit.P1_24_P1_25_TokenSinglePassAndRichTextTypewriter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_24_P1_25_TokensAndRichTextTypewriterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };

	FSDQ_FeatureConfig Cfg;
	Cfg.bEnableNarrativeTokenFormatting = true;
	Cfg.bEnableTypewriterEffect = true;
	Cfg.GlobalTypewriterSpeedScale = 1.0f;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(Cfg);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("SDQAudit_P1_24_25"), GetTransientPackage());
	if (!TestNotNull(TEXT("World exists"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(true); };

	// Part 1 (AUD-P1-24): Single-pass token replacement prevents chained token injection.
	APlayerController* PC = World->SpawnActor<APlayerController>();
	APlayerState* PS = World->SpawnActor<APlayerState>();
	PC->PlayerState = PS;
	PS->SetPlayerName(TEXT("{Gold}"));

	USDQ_TestInventoryComponent* InvComp = NewObject<USDQ_TestInventoryComponent>(PS);
	InvComp->Money = 9999;
	InvComp->RegisterComponent();
	PS->AddOwnedComponent(InvComp);

	const FText Formatted = SDQ::FormatNarrativeTokens(
		FText::FromString(TEXT("Hello {PlayerName}, from {SpeakerName}, gold={Gold}")),
		PC,
		nullptr,
		FText::FromString(TEXT("{PlayerName}")));
	TestEqual(TEXT("Single-pass formatting blocks chained {PlayerName}->{Gold} and {SpeakerName}->{PlayerName} injection"),
		Formatted.ToString(),
		FString(TEXT("Hello {Gold}, from {PlayerName}, gold=9999")));

	// Part 2 (AUD-P1-25): RichText typewriter auto-closes open tags on intermediate frames and does not swallow isolated '<'.
	USDQ_DialogueWidget* Widget = CreateWidget<USDQ_DialogueWidget>(World, USDQ_DialogueWidget::StaticClass());
	if (!TestNotNull(TEXT("DialogueWidget created"), Widget)) return false;
	Widget->ApplyDialogueLayoutPolicy();

	URichTextBlock* RichText = Cast<URichTextBlock>(Widget->GetWidgetFromName(TEXT("DialogueText")));
	if (!TestNotNull(TEXT("DialogueText widget exists"), RichText)) return false;

	// Case 2a: "<Emphasis>Hi</>" -> step 1 must auto-close to "<Emphasis>H</>", step 2 -> "<Emphasis>Hi</>".
	FSDQ_DialogueNode RichNode;
	RichNode.DialogueText = FText::FromString(TEXT("<Emphasis>Hi</>"));
	Widget->PlayNode(RichNode);
	TestEqual(TEXT("Widget enters Typing state"), Widget->GetCurrentState(), ESDQ_DialogueUIState::Typing);

	// Prime pending timer at t=0, then advance by 0.05s per character step.
	SDQAuditRegressionTests::TickTimerStep(World, 0.0f);
	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Intermediate rich text frame auto-closes open tag (<Emphasis>H</>)"),
		RichText->GetText().ToString(),
		FString(TEXT("<Emphasis>H</>")));

	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Second rich text frame shows <Emphasis>Hi</>"),
		RichText->GetText().ToString(),
		FString(TEXT("<Emphasis>Hi</>")));

	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Completed rich text matches full string"),
		RichText->GetText().ToString(),
		FString(TEXT("<Emphasis>Hi</>")));
	TestNotEqual(TEXT("Widget exits Typing state after final character"),
		Widget->GetCurrentState(), ESDQ_DialogueUIState::Typing);

	// Case 2b: Isolated '<' in "3 < 5" must be revealed verbatim without swallowing subsequent text.
	FSDQ_DialogueNode MathNode;
	MathNode.DialogueText = FText::FromString(TEXT("3 < 5"));
	Widget->PlayNode(MathNode);
	SDQAuditRegressionTests::TickTimerStep(World, 0.0f);

	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Isolated '<' step 1: '3'"), RichText->GetText().ToString(), FString(TEXT("3")));
	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Isolated '<' step 2: '3 '"), RichText->GetText().ToString(), FString(TEXT("3 ")));
	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Isolated '<' step 3 preserves '<' without swallowing: '3 <'"), RichText->GetText().ToString(), FString(TEXT("3 <")));
	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Isolated '<' step 4: '3 < '"), RichText->GetText().ToString(), FString(TEXT("3 < ")));
	SDQAuditRegressionTests::TickTimerStep(World, 0.055f);
	TestEqual(TEXT("Isolated '<' step 5: '3 < 5'"), RichText->GetText().ToString(), FString(TEXT("3 < 5")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
