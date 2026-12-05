// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SDQ_PlayerQuestComponent.h"
#include "Data/SDQ_ItemDefinition.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "NativeGameplayTags.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Tests/SDQ_TestMockTypes.h"
#include "Types/SDQ_Tags.h"

namespace SDQObjectiveTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ObjTest_EventKill, "Event.SDQObjTest.Kill");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ObjTest_TargetGoblin, "Target.SDQObjTest.Goblin");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ObjTest_TargetOrc, "Target.SDQObjTest.Orc");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestObjective_BasicLogicTest,
	"SimpleDialogue_Quest.QuestObjective.BasicLogic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestObjective_BasicLogicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UQuestObjective_ReachLocation* Obj = NewObject<UQuestObjective_ReachLocation>(GetTransientPackage());
	if (!TestNotNull(TEXT("Objective allocation"), Obj)) return false;

	TestEqual(TEXT("Initial progress is 0"), Obj->GetProgress(), 0);
	TestFalse(TEXT("Initially not completed"), Obj->IsCompleted());
	TestEqual(TEXT("Default max progress is 1"), Obj->GetMaxProgress(), 1);

	Obj->SetProgress(1);
	TestEqual(TEXT("Progress is 1 after SetProgress"), Obj->GetProgress(), 1);
	TestTrue(TEXT("Completed after reaching max progress"), Obj->IsCompleted());

	Obj->SetCompleted(false);
	TestFalse(TEXT("Not completed after explicit SetCompleted(false)"), Obj->IsCompleted());

	Obj->SetCompleted(true);
	TestTrue(TEXT("Completed after explicit SetCompleted(true)"), Obj->IsCompleted());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestObjective_AllFourConcreteEventTriggersTest,
	"SimpleDialogue_Quest.QuestObjective.AllFourConcreteEventTriggers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestObjective_AllFourConcreteEventTriggersTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocated"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQQuestObjectivesEventWorld"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* Subsystem = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("NarrativeSubsystem exists"), Subsystem)) return false;

	APawn* PlayerPawn = World->SpawnActor<APawn>();
	PlayerPawn->SetRole(ROLE_Authority);
	USDQ_PlayerQuestComponent* PQC = NewObject<USDQ_PlayerQuestComponent>(PlayerPawn);
	PQC->RegisterComponent();
	PlayerPawn->AddOwnedComponent(PQC);

	USDQ_TestInventoryComponent* InvComp = NewObject<USDQ_TestInventoryComponent>(PlayerPawn);
	InvComp->RegisterComponent();
	PlayerPawn->AddOwnedComponent(InvComp);

	APawn* OtherPawn = World->SpawnActor<APawn>();
	OtherPawn->SetRole(ROLE_Authority);

	// 1. UQuestObjective_ReachLocation
	{
		UQuestObjective_ReachLocation* ReachObj = NewObject<UQuestObjective_ReachLocation>(PQC);
		ReachObj->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);
		ReachObj->ActivateObjective(PQC);

		Subsystem->BroadcastReachLocation(OtherPawn, nullptr, SDQ_Tags::Quest::Location::Forge);
		TestFalse(TEXT("ReachLocation ignores other player's instigator"), ReachObj->IsCompleted());

		Subsystem->BroadcastReachLocation(PlayerPawn, nullptr, SDQ_Tags::Quest::Main::FindBlacksmith);
		TestFalse(TEXT("ReachLocation ignores mismatched location tag"), ReachObj->IsCompleted());

		Subsystem->BroadcastReachLocation(PlayerPawn, nullptr, SDQ_Tags::Quest::Location::Forge);
		TestTrue(TEXT("ReachLocation completes on matching player & tag"), ReachObj->IsCompleted());
		TestEqual(TEXT("ReachLocation progress is 1"), ReachObj->GetProgress(), 1);
		ReachObj->DeactivateObjective(PQC);
	}

	// 2. UQuestObjective_TalkToNPC
	{
		USDQ_NPCDefinition* NPCDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("ObjTest_NPCDef"));
		NPCDef->NPCTag = SDQ_Tags::NPC::Blacksmith;

		UQuestObjective_TalkToNPC* TalkObj = NewObject<UQuestObjective_TalkToNPC>(PQC);
		TalkObj->SetTargetNPCDef(NPCDef);
		TalkObj->ActivateObjective(PQC);

		Subsystem->BroadcastInteractNPC(OtherPawn, SDQ_Tags::NPC::Blacksmith);
		TestFalse(TEXT("TalkToNPC ignores other player"), TalkObj->IsCompleted());

		Subsystem->BroadcastInteractNPC(PlayerPawn, SDQ_Tags::Quest::Location::Forge);
		TestFalse(TEXT("TalkToNPC ignores mismatched NPC tag"), TalkObj->IsCompleted());

		Subsystem->BroadcastInteractNPC(PlayerPawn, SDQ_Tags::NPC::Blacksmith);
		TestTrue(TEXT("TalkToNPC completes on matching NPC interaction"), TalkObj->IsCompleted());
		TalkObj->DeactivateObjective(PQC);
	}

	// 3. UQuestObjective_CollectItem (including inventory pre-scan on ActivateObjective)
	{
		USDQ_ItemDefinition* ItemDef = NewObject<USDQ_ItemDefinition>(GetTransientPackage(), TEXT("ObjTest_ItemDef"));
		ItemDef->ItemTag = SDQ_Tags::Quest::Stage::Return;
		InvComp->Items.Add(ItemDef->ItemTag, 2);

		UQuestObjective_CollectItem* CollectObj = NewObject<UQuestObjective_CollectItem>(PQC);
		CollectObj->SetTargetItemDef(ItemDef);
		CollectObj->SetTargetQuantity(5);
		CollectObj->ActivateObjective(PQC);

		TestEqual(TEXT("CollectItem pre-scans existing inventory count (2/5)"), CollectObj->GetProgress(), 2);
		TestFalse(TEXT("CollectItem not completed at 2/5"), CollectObj->IsCompleted());

		InvComp->Items[ItemDef->ItemTag] = 5;
		Subsystem->BroadcastCollectItem(PlayerPawn, ItemDef->ItemTag, 3);
		TestEqual(TEXT("CollectItem updates to 5/5 on matching BroadcastCollectItem"), CollectObj->GetProgress(), 5);
		TestTrue(TEXT("CollectItem completes at 5/5"), CollectObj->IsCompleted());
		CollectObj->DeactivateObjective(PQC);
	}

	// 4. UQuestObjective_GameplayEvent
	{
		UQuestObjective_GameplayEvent* EventObj = NewObject<UQuestObjective_GameplayEvent>(PQC);
		EventObj->EventTag = SDQObjectiveTests::TAG_ObjTest_EventKill;
		EventObj->TargetTag = SDQObjectiveTests::TAG_ObjTest_TargetGoblin;
		EventObj->RequiredCount = 3;
		EventObj->ActivateObjective(PQC);

		Subsystem->BroadcastNarrativeEvent(PlayerPawn, SDQObjectiveTests::TAG_ObjTest_EventKill, SDQObjectiveTests::TAG_ObjTest_TargetOrc, 2);
		TestEqual(TEXT("GameplayEvent ignores mismatched TargetTag"), EventObj->GetProgress(), 0);

		Subsystem->BroadcastNarrativeEvent(OtherPawn, SDQObjectiveTests::TAG_ObjTest_EventKill, SDQObjectiveTests::TAG_ObjTest_TargetGoblin, 2);
		TestEqual(TEXT("GameplayEvent ignores other player"), EventObj->GetProgress(), 0);

		Subsystem->BroadcastNarrativeEvent(PlayerPawn, SDQObjectiveTests::TAG_ObjTest_EventKill, SDQObjectiveTests::TAG_ObjTest_TargetGoblin, 2);
		TestEqual(TEXT("GameplayEvent advances progress to 2/3"), EventObj->GetProgress(), 2);
		TestFalse(TEXT("GameplayEvent not yet completed at 2/3"), EventObj->IsCompleted());

		Subsystem->BroadcastNarrativeEvent(PlayerPawn, SDQObjectiveTests::TAG_ObjTest_EventKill, SDQObjectiveTests::TAG_ObjTest_TargetGoblin, 1);
		TestEqual(TEXT("GameplayEvent reaches 3/3"), EventObj->GetProgress(), 3);
		TestTrue(TEXT("GameplayEvent completes at 3/3"), EventObj->IsCompleted());
		EventObj->DeactivateObjective(PQC);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
