// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Types/SDQ_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueAsset_GetPrimaryAssetIdTest,
	"SimpleDialogue_Quest.DialogueAsset.GetPrimaryAssetId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueAsset_GetPrimaryAssetIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(GetTransientPackage(), TEXT("DA_TestDialogue"));
	if (!TestNotNull(TEXT("DialogueAsset allocation"), DialogueAsset)) return false;

	FPrimaryAssetId AssetId = DialogueAsset->GetPrimaryAssetId();
	TestTrue(TEXT("PrimaryAssetId is valid"), AssetId.IsValid());
	TestEqual(TEXT("PrimaryAssetType matches expected"), AssetId.PrimaryAssetType.ToString(), TEXT("Dialogue"));
	TestEqual(TEXT("PrimaryAssetName matches object name"), AssetId.PrimaryAssetName.ToString(), TEXT("DA_TestDialogue"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueAsset_GraphNodesManipulationTest,
	"SimpleDialogue_Quest.DialogueAsset.GraphNodesManipulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueAsset_GraphNodesManipulationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DialogueAsset allocation"), DialogueAsset)) return false;

	const FGameplayTag NPCTag = SDQ_Tags::NPC::Blacksmith;
	USDQ_NPCDefinition* NPCDef = NewObject<USDQ_NPCDefinition>(GetTransientPackage());
	NPCDef->NPCTag = NPCTag;

	// 注入一个测试节点
	FSDQ_DialogueNode Node;
	Node.NPCActorDef = NPCDef;
	Node.DialogueText = FText::FromString(TEXT("Hello Traveler"));
	Node.NextNodeID = FName(TEXT("Node_End"));
	Node.bAutoSkip = false;

	DialogueAsset->GraphNodes.Add(FName(TEXT("Node_Start")), Node);

	TestEqual(TEXT("GraphNodes map contains 1 element"), DialogueAsset->GraphNodes.Num(), 1);

	FSDQ_DialogueNode* FoundNode = DialogueAsset->GraphNodes.Find(FName(TEXT("Node_Start")));
	if (!TestNotNull(TEXT("Found the injected node"), FoundNode)) return false;

	TestEqual(TEXT("Found node dialogue text matches"), FoundNode->DialogueText.ToString(), TEXT("Hello Traveler"));
	TestEqual(TEXT("Found node next node ID matches"), FoundNode->NextNodeID.ToString(), TEXT("Node_End"));

	// 查询不存在的节点
	TestNull(TEXT("Unknown node ID returns nullptr"), DialogueAsset->GraphNodes.Find(FName(TEXT("Node_NonExistent"))));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_DialogueAsset_DefaultValuesTest,
	"SimpleDialogue_Quest.DialogueAsset.DefaultValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_DialogueAsset_DefaultValuesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_DialogueAsset* DialogueAsset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DialogueAsset allocation"), DialogueAsset)) return false;

	TestEqual(TEXT("Default DialogueType is Quest"), DialogueAsset->DialogueType, ESDQ_DialogueType::Quest);
	TestEqual(TEXT("Default PresentationMode is Blocking"), DialogueAsset->PresentationMode, ESDQ_DialoguePresentationMode::Blocking);
	TestEqual(TEXT("Default Priority is 0"), DialogueAsset->Priority, 0);
	TestFalse(TEXT("Default bPlayOnce is false"), DialogueAsset->bPlayOnce);
	TestFalse(TEXT("Default bRandomizeStartNode is false"), DialogueAsset->bRandomizeStartNode);
	TestEqual(TEXT("Default NonBlockingMaxOptions is 3"), DialogueAsset->NonBlockingMaxOptions, 3);
	TestEqual(TEXT("Default GraphNodes empty"), DialogueAsset->GraphNodes.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
