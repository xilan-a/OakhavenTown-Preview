// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/SDQ_QuestAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "Types/SDQ_QuestState.h"
#include "Types/SDQ_QuestTypes.h"
#include "Types/SDQ_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestTypes_StructDefaultsTest,
	"SimpleDialogue_Quest.QuestTypes.StructDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestTypes_StructDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. FSDQ_RelationshipEntry
	FSDQ_RelationshipEntry RelationshipEntry;
	TestFalse(TEXT("Default RelationshipEntry NPCTag is invalid"), RelationshipEntry.NPCTag.IsValid());
	TestEqual(TEXT("Default RelationshipEntry Value is 0"), RelationshipEntry.Value, 0);

	const FGameplayTag TestNPCTag = SDQ_Tags::NPC::Blacksmith;
	FSDQ_RelationshipEntry RelParamEntry(TestNPCTag, 85);
	TestEqual(TEXT("Parameterized RelationshipEntry NPCTag matches"), RelParamEntry.NPCTag, TestNPCTag);
	TestEqual(TEXT("Parameterized RelationshipEntry Value matches"), RelParamEntry.Value, 85);

	// 2. FSDQ_CompletedQuest
	FSDQ_CompletedQuest CompletedQuest;
	TestEqual(TEXT("Default CompletedQuest State is Succeeded"), CompletedQuest.State, ESDQ_QuestState::Succeeded);
	TestEqual(TEXT("Default CompletedQuest CompletedStages empty"), CompletedQuest.CompletedStages.Num(), 0);

	// 3. FSDQ_QuestTransition
	FSDQ_QuestTransition Transition;
	TestFalse(TEXT("Default Transition TargetStageTag is invalid"), Transition.TargetStageTag.IsValid());
	TestEqual(TEXT("Default Transition Conditions empty"), Transition.Conditions.Num(), 0);
	TestTrue(TEXT("Default Transition bRequireAllStageObjectivesComplete is true"), Transition.bRequireAllStageObjectivesComplete);

	// 4. FSDQ_QuestStageDef
	FSDQ_QuestStageDef StageDef;
	TestEqual(TEXT("Default StageDef State is Active"), StageDef.QuestStateIfReachingThisStage, ESDQ_QuestState::Active);
	TestFalse(TEXT("Default StageDef bAllowOutOfOrderSkipToStage is false"), StageDef.bAllowOutOfOrderSkipToStage);
	TestEqual(TEXT("Default StageDef TimeLimit is 0.0"), StageDef.TimeLimit, 0.0f);
	TestFalse(TEXT("Default StageDef bIsSearchArea is false"), StageDef.bIsSearchArea);
	TestEqual(TEXT("Default StageDef Objectives empty"), StageDef.Objectives.Num(), 0);

	// 5. FSDQ_QuestStateEntry
	FSDQ_QuestStateEntry StateEntry;
	TestFalse(TEXT("Default StateEntry CurrentStageTag is invalid"), StateEntry.CurrentStageTag.IsValid());
	TestEqual(TEXT("Default StateEntry CompletedStages empty"), StateEntry.CompletedStages.Num(), 0);
	TestEqual(TEXT("Default StateEntry ObjectiveProgresses empty"), StateEntry.ObjectiveProgresses.Num(), 0);

	// 6. FSDQ_QuestStateArray
	FSDQ_QuestStateArray StateArray;
	TestEqual(TEXT("Default StateArray Items empty"), StateArray.Items.Num(), 0);
	TestNull(TEXT("Default StateArray OwningComponent is null"), StateArray.OwningComponent.Get());
	TestNull(TEXT("Default StateArray OwningPlayerComponent is null"), StateArray.OwningPlayerComponent.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestTypes_StateArrayAndTryGetLoadedAssetTest,
	"SimpleDialogue_Quest.QuestTypes.StateArrayAndTryGetLoadedAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestTypes_StateArrayAndTryGetLoadedAssetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance allocation"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("SDQQuestTypesTestWorld"));
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };

	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	USDQ_NarrativeSubsystem* Subsystem = GameInstance->GetSubsystem<USDQ_NarrativeSubsystem>();
	if (!TestNotNull(TEXT("NarrativeSubsystem exists"), Subsystem)) return false;

	USDQ_QuestAsset* QuestA = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_TypesTest_A"));
	QuestA->QuestGuid = FGuid::NewGuid();
	USDQ_QuestAsset* QuestB = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_TypesTest_B"));
	QuestB->QuestGuid = FGuid::NewGuid();

	// 1. FSDQ_QuestStateArray container helpers & iteration
	FSDQ_QuestStateArray StateArray;
	TestTrue(TEXT("New StateArray is empty"), StateArray.IsEmpty());

	FSDQ_QuestStateEntry EntryA;
	EntryA.QuestAsset = QuestA;
	EntryA.CachedQuestAsset = QuestA;
	EntryA.QuestGuid = QuestA->QuestGuid;
	EntryA.CurrentStageTag = SDQ_Tags::Quest::Main::Stage::GoToForge;
	StateArray.Add(EntryA);

	FSDQ_QuestStateEntry& EntryB = StateArray.AddDefaulted_GetRef();
	EntryB.QuestGuid = QuestB->QuestGuid;
	EntryB.CurrentStageTag = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	TestFalse(TEXT("Populated StateArray is not empty"), StateArray.IsEmpty());
	TestEqual(TEXT("StateArray Num is 2"), StateArray.Num(), 2);
	TestTrue(TEXT("Index 1 is valid"), StateArray.IsValidIndex(1));
	TestFalse(TEXT("Index 2 is invalid"), StateArray.IsValidIndex(2));
	TestEqual(TEXT("Index 0 stage matches"), StateArray[0].CurrentStageTag, SDQ_Tags::Quest::Main::Stage::GoToForge.GetTag());
	TestEqual(TEXT("Index 1 GUID matches"), StateArray[1].QuestGuid, QuestB->QuestGuid);

	int32 IterCount = 0;
	for (const FSDQ_QuestStateEntry& Item : StateArray)
	{
		if (Item.QuestGuid.IsValid()) ++IterCount;
	}
	TestEqual(TEXT("Range-based iteration visits all 2 entries"), IterCount, 2);

	// 2. TryGetLoadedQuestAsset: direct cache -> soft pointer -> Subsystem GUID cache (non-blocking, no global scan)
	TestEqual(TEXT("TryGetLoadedQuestAsset resolves CachedQuestAsset"), StateArray[0].TryGetLoadedQuestAsset(nullptr), QuestA);

	StateArray[0].CachedQuestAsset = nullptr;
	TestEqual(TEXT("TryGetLoadedQuestAsset resolves loaded TSoftObjectPtr without cache"), StateArray[0].TryGetLoadedQuestAsset(nullptr), QuestA);

	// EntryB has ONLY QuestGuid (no soft ref, no CachedQuestAsset): unregistered returns nullptr, registered resolves via Subsystem
	TestNull(TEXT("Unregistered GUID returns nullptr without TObjectIterator scan"), StateArray[1].TryGetLoadedQuestAsset(World));
	Subsystem->RegisterQuestAssetGuid(QuestB);
	TestNull(TEXT("Without World context, GUID-only entry returns nullptr"), StateArray[1].TryGetLoadedQuestAsset(nullptr));
	TestEqual(TEXT("With World context, GUID-only entry resolves via Subsystem cache"), StateArray[1].TryGetLoadedQuestAsset(World), QuestB);

	// 3. FSDQ_CompletedQuest::TryGetLoadedQuestAsset
	FSDQ_CompletedQuest Completed;
	Completed.QuestGuid = QuestB->QuestGuid;
	Completed.State = ESDQ_QuestState::Succeeded;
	TestEqual(TEXT("CompletedQuest resolves via Subsystem GUID cache"), Completed.TryGetLoadedQuestAsset(World), QuestB);
	TestEqual(TEXT("CompletedQuest populates CachedQuestAsset after resolve"), Completed.CachedQuestAsset.Get(), QuestB);

	StateArray.Reset();
	TestTrue(TEXT("StateArray is empty after Reset"), StateArray.IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
