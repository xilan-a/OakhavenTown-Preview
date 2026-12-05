// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Data/SDQ_QuestAsset.h"
#include "Types/SDQ_QuestTypes.h"
#include "Types/SDQ_Tags.h"

namespace
{
	FGameplayTag GetTestQuestTag()
	{
		return SDQ_Tags::Quest::Main::FindBlacksmith;
	}

	FGameplayTag GetTestStageTag()
	{
		return SDQ_Tags::Quest::Main::Stage::GoToForge;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestAsset_GetPrimaryAssetIdTest,
	"SimpleDialogue_Quest.QuestAsset.GetPrimaryAssetId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestAsset_GetPrimaryAssetIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("DA_TestQuest"));
	if (!TestNotNull(TEXT("QuestAsset allocation"), QuestAsset)) return false;

	FPrimaryAssetId AssetId = QuestAsset->GetPrimaryAssetId();
	TestTrue(TEXT("PrimaryAssetId is valid"), AssetId.IsValid());
	TestEqual(TEXT("PrimaryAssetType matches expected"), AssetId.PrimaryAssetType.ToString(), TEXT("Quest"));
	TestEqual(TEXT("PrimaryAssetName matches object name"), AssetId.PrimaryAssetName.ToString(), TEXT("DA_TestQuest"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestAsset_StagesManipulationTest,
	"SimpleDialogue_Quest.QuestAsset.StagesManipulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestAsset_StagesManipulationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_QuestAsset* QuestAsset = NewObject<USDQ_QuestAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("QuestAsset allocation"), QuestAsset)) return false;

	const FGameplayTag StageTag = GetTestStageTag();
	if (!TestTrue(TEXT("Stage tag is valid"), StageTag.IsValid())) return false;

	// 注入一个测试 Stage
	FSDQ_QuestStageDef StageDef;
	StageDef.QuestStateIfReachingThisStage = ESDQ_QuestState::Active;
	StageDef.StageJournalAddendum = FText::FromString(TEXT("Go to forge"));
	StageDef.ShortDirective = FText::FromString(TEXT("Find forge"));

	QuestAsset->Stages.Add(StageTag, StageDef);

	TestEqual(TEXT("Stages map contains 1 element"), QuestAsset->Stages.Num(), 1);

	FSDQ_QuestStageDef* FoundStage = QuestAsset->Stages.Find(StageTag);
	if (!TestNotNull(TEXT("Found the injected stage"), FoundStage)) return false;

	TestEqual(TEXT("Found stage state matches"), FoundStage->QuestStateIfReachingThisStage, ESDQ_QuestState::Active);
	TestEqual(TEXT("Found stage directive matches"), FoundStage->ShortDirective.ToString(), TEXT("Find forge"));

	// 查询不存在的 stage
	const FGameplayTag UnknownTag = SDQ_Tags::Quest::Stage::Return;
	TestNull(TEXT("Unknown tag returns nullptr"), QuestAsset->Stages.Find(UnknownTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_QuestAsset_DefaultStageDefTest,
	"SimpleDialogue_Quest.QuestAsset.DefaultStageDef",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_QuestAsset_DefaultStageDefTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSDQ_QuestStageDef DefaultStage;
	TestEqual(TEXT("Default stage state is Active"), DefaultStage.QuestStateIfReachingThisStage, ESDQ_QuestState::Active);
	TestEqual(TEXT("Default time limit is 0.0"), DefaultStage.TimeLimit, 0.0f);
	TestFalse(TEXT("Default is not search area"), DefaultStage.bIsSearchArea);
	TestTrue(TEXT("Default replace start text is true"), DefaultStage.bReplaceStartTextWithCompletedText);
	TestEqual(TEXT("Default POI locations empty"), DefaultStage.QuestPOILocations.Num(), 0);
	TestEqual(TEXT("Default POI NPCs empty"), DefaultStage.QuestPOINPCs.Num(), 0);
	TestEqual(TEXT("Default resolved POI NPC tags empty"), DefaultStage.GetResolvedPOINPCTags().Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
