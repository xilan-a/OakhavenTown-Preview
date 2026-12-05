// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SDQ_DialogueComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_ItemDefinition.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "Tests/SDQ_TestMockTypes.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueCondition_BaseTest,
	"SimpleDialogue_Quest.DialogueCondition.Base",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueCondition_BaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSDQ_DialogueConditionBase BaseCond;
	TestFalse(TEXT("Default bInverseCondition is false"), BaseCond.bInverseCondition);
	TestTrue(TEXT("Default IsSatisfied returns true"), BaseCond.IsSatisfied(FSDQ_NarrativeExecutionContext()));

	BaseCond.bInverseCondition = true;
	TestFalse(TEXT("IsSatisfied returns false when inverted"), BaseCond.IsSatisfied(FSDQ_NarrativeExecutionContext()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueCondition_RelationshipDefaultsTest,
	"SimpleDialogue_Quest.DialogueCondition.RelationshipDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueCondition_RelationshipDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSDQ_Condition_Relationship RelCond;
	TestFalse(TEXT("Default bInverseCondition is false"), RelCond.bInverseCondition);
	TestNull(TEXT("Default NPCDef is null"), RelCond.NPCDef.Get());
	TestFalse(TEXT("Default resolved NPCTag is empty"), RelCond.GetResolvedNPCTag().IsValid());
	TestEqual(TEXT("Default RequiredValue is 0"), RelCond.RequiredValue, 0);
	TestEqual(TEXT("Default CompareOp is GreaterThanOrEqualTo"), RelCond.CompareOp, ESDQ_CompareOp::GreaterThanOrEqualTo);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueCondition_HasItemDefaultsTest,
	"SimpleDialogue_Quest.DialogueCondition.HasItemDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueCondition_HasItemDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSDQ_Condition_HasItem ItemCond;
	TestFalse(TEXT("Default bInverseCondition is false"), ItemCond.bInverseCondition);
	TestEqual(TEXT("Default Target is Player"), ItemCond.Target, ESDQ_InventoryTarget::Player);
	TestNull(TEXT("Default ItemDef is null"), ItemCond.ItemDef.Get());
	TestFalse(TEXT("Default resolved ItemTag is empty"), ItemCond.GetResolvedItemTag().IsValid());
	TestEqual(TEXT("Default RequiredCount is 1"), ItemCond.RequiredCount, 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueCondition_HasMoneyDefaultsTest,
	"SimpleDialogue_Quest.DialogueCondition.HasMoneyDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueCondition_HasMoneyDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSDQ_Condition_HasMoney MoneyCond;
	TestFalse(TEXT("Default bInverseCondition is false"), MoneyCond.bInverseCondition);
	TestEqual(TEXT("Default Target is Player"), MoneyCond.Target, ESDQ_InventoryTarget::Player);
	TestEqual(TEXT("Default RequiredAmount is 0"), MoneyCond.RequiredAmount, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueCondition_EvaluationAndFailClosedTest,
	"SimpleDialogue_Quest.DialogueCondition.EvaluationAndFailClosed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueCondition_EvaluationAndFailClosedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ON_SCOPE_EXIT { USDQ_DeveloperSettings::ClearRuntimeConfigOverride(); };
	const FSDQ_FeatureConfig CleanCfg;
	USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(CleanCfg);

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocated"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQConditionEvalWorld"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>();
	GS->SetRole(ROLE_Authority);
	World->SetGameState(GS);
	USDQ_WorldQuestComponent* WQC = NewObject<USDQ_WorldQuestComponent>(GS);
	WQC->RegisterComponent();
	GS->AddOwnedComponent(WQC);

	APawn* PlayerPawn = World->SpawnActor<APawn>();
	PlayerPawn->SetRole(ROLE_Authority);
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PlayerPawn);
	PQC->RegisterComponent();
	PlayerPawn->AddOwnedComponent(PQC);
	USDQ_TestInventoryComponent* PlayerInv = NewObject<USDQ_TestInventoryComponent>(PlayerPawn);
	PlayerInv->RegisterComponent();
	PlayerPawn->AddOwnedComponent(PlayerInv);

	AActor* NPCActor = World->SpawnActor<AActor>();
	NPCActor->SetRole(ROLE_Authority);
	USDQ_DialogueComponent* DialogueComp = NewObject<USDQ_DialogueComponent>(NPCActor);
	DialogueComp->NPCTag = SDQ_Tags::NPC::Blacksmith;
	DialogueComp->RegisterComponent();
	NPCActor->AddOwnedComponent(DialogueComp);
	USDQ_TestInventoryComponent* NPCInv = NewObject<USDQ_TestInventoryComponent>(NPCActor);
	NPCInv->RegisterComponent();
	NPCActor->AddOwnedComponent(NPCInv);

	USDQ_NPCDefinition* BlacksmithDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("CondTest_NPCDef"));
	BlacksmithDef->NPCTag = SDQ_Tags::NPC::Blacksmith;

	USDQ_ItemDefinition* OreItemDef = NewObject<USDQ_ItemDefinition>(GetTransientPackage(), TEXT("CondTest_ItemDef"));
	OreItemDef->ItemTag = SDQ_Tags::Quest::Stage::Return;

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("CondTest_Quest"));
	QuestAsset->QuestGuid = FGuid::NewGuid();
	QuestAsset->InitialStageTag = StageA;
	FSDQ_QuestStageDef StageADef;
	UQuestObjective_ReachLocation* ReachObj = NewObject<UQuestObjective_ReachLocation>(QuestAsset);
	ReachObj->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);
	StageADef.Objectives.Add(ReachObj);
	QuestAsset->Stages.Add(StageA, StageADef);
	QuestAsset->Stages.Add(StageB, FSDQ_QuestStageDef());

	FSDQ_NarrativeExecutionContext Context;
	Context.Interactor = PlayerPawn;
	Context.Speaker = NPCActor;
	Context.DialogueComponent = DialogueComp;

	// 1. Relationship (evaluation + inversion + Fail-Closed on invalid config)
	PQC->SetRelationship(SDQ_Tags::NPC::Blacksmith, 25);
	FSDQ_Condition_Relationship RelCond;
	RelCond.NPCDef = BlacksmithDef;
	RelCond.RequiredValue = 20;
	RelCond.CompareOp = ESDQ_CompareOp::GreaterThanOrEqualTo;
	TestTrue(TEXT("Relationship 25 >= 20 passes"), RelCond.IsSatisfied(Context));
	RelCond.bInverseCondition = true;
	TestFalse(TEXT("Inverted Relationship 25 >= 20 returns false"), RelCond.IsSatisfied(Context));
	RelCond.NPCDef = nullptr;
	TestFalse(TEXT("Fail-Closed: invalid Relationship config returns false even when bInverseCondition=true"), RelCond.IsSatisfied(Context));

	// 2. HasItem (Player & NPC + Fail-Closed)
	PlayerInv->Items.Add(OreItemDef->ItemTag, 3);
	NPCInv->Items.Add(OreItemDef->ItemTag, 1);
	FSDQ_Condition_HasItem ItemCond;
	ItemCond.Target = ESDQ_InventoryTarget::Player;
	ItemCond.ItemDef = OreItemDef;
	ItemCond.RequiredCount = 3;
	TestTrue(TEXT("Player HasItem 3 >= 3 passes"), ItemCond.IsSatisfied(Context));
	ItemCond.RequiredCount = 4;
	TestFalse(TEXT("Player HasItem 3 >= 4 fails"), ItemCond.IsSatisfied(Context));
	ItemCond.Target = ESDQ_InventoryTarget::NPC;
	ItemCond.RequiredCount = 1;
	TestTrue(TEXT("NPC HasItem 1 >= 1 passes"), ItemCond.IsSatisfied(Context));
	ItemCond.ItemDef = nullptr;
	ItemCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: invalid HasItem config returns false even when bInverseCondition=true"), ItemCond.IsSatisfied(Context));

	// 3. HasMoney (Player & NPC + Fail-Closed on negative RequiredAmount)
	PlayerInv->Money = 500;
	NPCInv->Money = 100;
	FSDQ_Condition_HasMoney MoneyCond;
	MoneyCond.Target = ESDQ_InventoryTarget::Player;
	MoneyCond.RequiredAmount = 500;
	TestTrue(TEXT("Player HasMoney 500 >= 500 passes"), MoneyCond.IsSatisfied(Context));
	MoneyCond.Target = ESDQ_InventoryTarget::NPC;
	MoneyCond.RequiredAmount = 150;
	TestFalse(TEXT("NPC HasMoney 100 >= 150 fails"), MoneyCond.IsSatisfied(Context));
	MoneyCond.RequiredAmount = -10;
	MoneyCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: negative RequiredAmount returns false even when bInverseCondition=true"), MoneyCond.IsSatisfied(Context));

	// 4. QuestState & StageObjectivesComplete (Personal & World scope + Fail-Closed)
	FSDQ_Condition_QuestState QuestCond;
	QuestCond.QuestAsset = QuestAsset;
	QuestCond.Scope = ESDQ_QuestScope::Personal;
	QuestCond.bCheckUnstarted = true;
	TestTrue(TEXT("QuestState bCheckUnstarted passes before start"), QuestCond.IsSatisfied(Context));

	PQC->StartQuest(QuestAsset);
	TestFalse(TEXT("QuestState bCheckUnstarted fails after start"), QuestCond.IsSatisfied(Context));

	QuestCond.bCheckUnstarted = false;
	QuestCond.RequiredState = ESDQ_QuestState::Active;
	QuestCond.bCheckSpecificStage = true;
	QuestCond.RequiredStageTag = StageA;
	TestTrue(TEXT("QuestState Active at StageA passes"), QuestCond.IsSatisfied(Context));
	QuestCond.RequiredStageTag = StageB;
	TestFalse(TEXT("QuestState Active at StageB fails"), QuestCond.IsSatisfied(Context));

	// StageObjectivesComplete: false before objective complete, true once completed
	FSDQ_Condition_StageObjectivesComplete ObjCond;
	ObjCond.QuestAsset = QuestAsset;
	ObjCond.Scope = ESDQ_QuestScope::Personal;
	TestFalse(TEXT("StageObjectivesComplete is false while ReachLocation incomplete"), ObjCond.IsSatisfied(Context));
	if (FSDQ_QuestStateEntry* ActiveEntry = PQC->GetActiveQuestEntry(QuestAsset))
	{
		if (TestEqual(TEXT("StageA spawned 1 objective"), ActiveEntry->ActiveObjectives.Num(), 1))
		{
			ActiveEntry->ActiveObjectives[0]->SetCompleted(true);
		}
	}
	TestTrue(TEXT("StageObjectivesComplete is true once stage objective completes"), ObjCond.IsSatisfied(Context));

	// Fail-Closed for QuestState & StageObjectivesComplete
	QuestCond.QuestAsset = nullptr;
	QuestCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: null QuestAsset QuestState returns false even when inverted"), QuestCond.IsSatisfied(Context));
	ObjCond.QuestAsset = nullptr;
	ObjCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: null QuestAsset StageObjectivesComplete returns false even when inverted"), ObjCond.IsSatisfied(Context));

	// 5. HasNarrativeFlag & NarrativeInt (Personal & World + Fail-Closed)
	const FGameplayTag FlagTag = SDQ_Tags::Quest::Location::Forge;
	PQC->SetNarrativeFlag(FlagTag, true);
	WQC->SetNarrativeFlag(FlagTag, false);
	PQC->SetNarrativeInt(FlagTag, 10);
	WQC->SetNarrativeInt(FlagTag, 3);

	FSDQ_Condition_HasNarrativeFlag FlagCond;
	FlagCond.FlagTag = FlagTag;
	FlagCond.Scope = ESDQ_QuestScope::Personal;
	TestTrue(TEXT("Personal NarrativeFlag passes when set"), FlagCond.IsSatisfied(Context));
	FlagCond.Scope = ESDQ_QuestScope::World;
	TestFalse(TEXT("World NarrativeFlag fails when unset"), FlagCond.IsSatisfied(Context));
	FlagCond.FlagTag = FGameplayTag();
	FlagCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: empty FlagTag returns false even when inverted"), FlagCond.IsSatisfied(Context));

	FSDQ_Condition_NarrativeInt IntCond;
	IntCond.IntTag = FlagTag;
	IntCond.Scope = ESDQ_QuestScope::Personal;
	IntCond.RequiredValue = 10;
	IntCond.CompareOp = ESDQ_CompareOp::EqualTo;
	TestTrue(TEXT("Personal NarrativeInt 10 == 10 passes"), IntCond.IsSatisfied(Context));
	IntCond.Scope = ESDQ_QuestScope::World;
	IntCond.RequiredValue = 5;
	IntCond.CompareOp = ESDQ_CompareOp::LessThan;
	TestTrue(TEXT("World NarrativeInt 3 < 5 passes"), IntCond.IsSatisfied(Context));
	IntCond.IntTag = FGameplayTag();
	IntCond.bInverseCondition = true;
	TestFalse(TEXT("Fail-Closed: empty IntTag returns false even when inverted"), IntCond.IsSatisfied(Context));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
