// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SDQ_EditorGraphProjection.h"

#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "EdGraph/EdGraphPin.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "NativeGameplayTags.h"
#include "Types/SDQ_Tags.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace SDQEditorProjectionTests
{
	// Native in-memory test tags prevent AutoAssignQuestStageTags() from ever writing to Config/DefaultGameplayTags.ini.
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignRoot, "Quest.Main.AutoAssignTest");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignEntry, "Quest.Main.AutoAssignTest.Entry");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignNode1, "Quest.Main.AutoAssignTest.Node1");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignKillBoss, "Quest.Main.AutoAssignTest.KillBoss");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignComplete, "Quest.Main.AutoAssignTest.Complete");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_AutoAssignFailed, "Quest.Main.AutoAssignTest.Failed");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FindBlacksmithEntry, "Quest.Main.FindBlacksmith.Entry");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FindBlacksmithComplete, "Quest.Main.FindBlacksmith.Complete");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_FindBlacksmithFailed, "Quest.Main.FindBlacksmith.Failed");

	static FString ReadDefaultGameplayTagsIniSnapshot()
	{
		const FString IniPath = FPaths::ProjectConfigDir() / TEXT("DefaultGameplayTags.ini");
		FString Content;
		FFileHelper::LoadFileToString(Content, *IniPath);
		return Content;
	}

	static USDQ_EditorGraphNode* FindDialogueNode(USDQ_EditorGraph* Graph, FName NodeID)
	{
		if (!Graph) return nullptr;
		for (UEdGraphNode* NodeObject : Graph->Nodes)
		{
			USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
			if (Node && Node->DialogueNodeID == NodeID) return Node;
		}
		return nullptr;
	}

	static USDQ_EditorGraphNode* FindQuestNode(USDQ_EditorGraph* Graph, FGameplayTag StageTag)
	{
		if (!Graph) return nullptr;
		for (UEdGraphNode* NodeObject : Graph->Nodes)
		{
			USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
			if (Node && Node->QuestStageTag == StageTag) return Node;
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQEditorDialogueProjectionTest,
	"SimpleDialogue_Quest.Editor.DialogueProjectionRenameDelete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQEditorDialogueProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	FSDQ_DialogueNode StartNode;
	StartNode.DialogueText = FText::FromString(TEXT("Start"));
	StartNode.NextNodeID = TEXT("Answer");
	FSDQ_DialogueNode AnswerNode;
	AnswerNode.DialogueText = FText::FromString(TEXT("Answer"));
	Asset->GraphNodes.Add(TEXT("Start"), StartNode);
	Asset->GraphNodes.Add(TEXT("Answer"), AnswerNode);
	Asset->StartNodeID = TEXT("Start");
	Asset->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* StartEditorNode =
		SDQEditorProjectionTests::FindDialogueNode(Projection.GetGraph(), TEXT("Start"));
	USDQ_EditorGraphNode* AnswerEditorNode =
		SDQEditorProjectionTests::FindDialogueNode(Projection.GetGraph(), TEXT("Answer"));
	if (!TestNotNull(TEXT("Start projection node"), StartEditorNode) ||
		!TestNotNull(TEXT("Answer projection node"), AnswerEditorNode)) return false;

	TestTrue(TEXT("Start node is graph default entry"), StartEditorNode->bDefaultEntry);
	TestEqual(TEXT("Initial next edge is projected"),
		StartEditorNode->GetNextPin()->LinkedTo.Num(),
		1);

	StartEditorNode->DialogueNodeID = TEXT("RenamedStart");
	StartEditorNode->NodePosX = 640;
	StartEditorNode->NodePosY = 320;
	TArray<FText> Errors;
	TestTrue(TEXT("Renamed default entry applies"), Projection.ApplyToAsset(Errors));
	TestFalse(TEXT("Old default entry key removed"), Asset->GraphNodes.Contains(TEXT("Start")));
	TestEqual(TEXT("Default entry ID remapped after rename"), Asset->StartNodeID, FName(TEXT("RenamedStart")));
	TestEqual(TEXT("Graph node X position projects to runtime editor data"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).NodePosX,
		640);
	TestEqual(TEXT("Graph node Y position projects to runtime editor data"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).NodePosY,
		320);

	AnswerEditorNode->DialogueNodeID = TEXT("RenamedAnswer");
	Errors.Reset();
	TestTrue(TEXT("Renamed graph applies"), Projection.ApplyToAsset(Errors));
	TestFalse(TEXT("Old dialogue node key removed"), Asset->GraphNodes.Contains(TEXT("Answer")));
	TestTrue(TEXT("Renamed dialogue node key added"), Asset->GraphNodes.Contains(TEXT("RenamedAnswer")));
	TestEqual(TEXT("Incoming legacy edge remapped after rename"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).NextNodeID,
		FName(TEXT("RenamedAnswer")));

	StartEditorNode->bAutoSkip = true;
	AnswerEditorNode->bAutoSkip = true;
	AnswerEditorNode->GetNextPin()->MakeLinkTo(StartEditorNode->GetInputPin());
	Errors.Reset();
	TestFalse(TEXT("Auto-skip cycle is rejected before commit"), Projection.ApplyToAsset(Errors));
	TestFalse(TEXT("Rejected auto-skip cycle preserves runtime start node"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).bAutoSkip);
	TestTrue(TEXT("Rejected auto-skip cycle preserves runtime answer target"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedAnswer")).NextNodeID.IsNone());
	AnswerEditorNode->GetNextPin()->BreakAllPinLinks();
	StartEditorNode->bAutoSkip = false;
	AnswerEditorNode->bAutoSkip = false;

	AnswerEditorNode->DestroyNode();
	Errors.Reset();
	TestTrue(TEXT("Deletion graph applies"), Projection.ApplyToAsset(Errors));
	TestFalse(TEXT("Deleted dialogue node removed"), Asset->GraphNodes.Contains(TEXT("RenamedAnswer")));
	TestTrue(TEXT("Edge to deleted dialogue node cleared"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).NextNodeID.IsNone());

	FSDQ_DialogueOption FirstOption;
	FirstOption.OptionGuid = FGuid::NewGuid();
	FSDQ_DialogueOption DuplicateOption = FirstOption;
	StartEditorNode->DialogueOptions = { FirstOption, DuplicateOption };
	Errors.Reset();
	TestFalse(TEXT("Duplicate option GUID is rejected before projection"), Projection.ApplyToAsset(Errors));
	TestTrue(TEXT("Rejected duplicate options do not overwrite runtime data"),
		Asset->GraphNodes.FindChecked(TEXT("RenamedStart")).Options.IsEmpty());
	StartEditorNode->ReconstructNode();
	TestNotEqual(TEXT("Reconstruction repairs a copied option GUID"),
		StartEditorNode->DialogueOptions[0].OptionGuid,
		StartEditorNode->DialogueOptions[1].OptionGuid);
	TestNotEqual(TEXT("Copied options receive independent pins"),
		StartEditorNode->FindOptionPin(StartEditorNode->DialogueOptions[0].OptionGuid),
		StartEditorNode->FindOptionPin(StartEditorNode->DialogueOptions[1].OptionGuid));
	Errors.Reset();
	TestTrue(TEXT("Repaired copied options can be projected"), Projection.ApplyToAsset(Errors));

	StartEditorNode->DialogueOptions.Reset();
	StartEditorNode->ReconstructNode();
	StartEditorNode->DestroyNode();
	Errors.Reset();
	TestFalse(TEXT("Empty dialogue graph is rejected before projection"), Projection.ApplyToAsset(Errors));
	TestTrue(TEXT("Rejected empty graph preserves last valid runtime node"),
		Asset->GraphNodes.Contains(TEXT("RenamedStart")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQEditorRandomDialogueProjectionTest,
	"SimpleDialogue_Quest.Editor.RandomDialogueProjectionAllowsNoDefaultEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQEditorRandomDialogueProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	Asset->bRandomizeStartNode = true;
	Asset->GraphNodes.Add(TEXT("RandomA"), FSDQ_DialogueNode());
	Asset->RandomStartNodeIDs.Add(TEXT("RandomA"));
	Asset->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* RandomNode =
		SDQEditorProjectionTests::FindDialogueNode(Projection.GetGraph(), TEXT("RandomA"));
	if (!TestNotNull(TEXT("Random dialogue projection node"), RandomNode)) return false;

	TestFalse(TEXT("Random dialogue does not require a default marker"), RandomNode->bDefaultEntry);

	TArray<FText> Errors;
	TestTrue(TEXT("Random dialogue projection applies without a default marker"), Projection.ApplyToAsset(Errors));
	TestEqual(TEXT("Random entry list remains intact"), Asset->RandomStartNodeIDs.Num(), 1);
	TestTrue(TEXT("StartNodeID stays empty when randomized dialogue has no default entry"), Asset->StartNodeID.IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQEditorPastedNodeIdentityTest,
	"SimpleDialogue_Quest.Editor.PastedNodeReceivesIndependentIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQEditorPastedNodeIdentityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
	Asset->GraphNodes.Add(TEXT("Source"), FSDQ_DialogueNode());
	Asset->StartNodeID = TEXT("Source");
	Asset->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* SourceNode =
		SDQEditorProjectionTests::FindDialogueNode(Projection.GetGraph(), TEXT("Source"));
	if (!TestNotNull(TEXT("Source projection node"), SourceNode)) return false;

	USDQ_EditorGraphNode* PastedNode = DuplicateObject<USDQ_EditorGraphNode>(SourceNode, Projection.GetGraph());
	if (!TestNotNull(TEXT("Duplicated graph node"), PastedNode)) return false;

	Projection.GetGraph()->AddNode(PastedNode, false, false);
	PastedNode->PostPasteNode();

	TestNotEqual(TEXT("Pasted graph node receives a new editor NodeGuid"), PastedNode->NodeGuid, SourceNode->NodeGuid);
	TestNotEqual(TEXT("Pasted graph node receives a new model GUID"), PastedNode->ModelGuid, SourceNode->ModelGuid);
	TestNotEqual(TEXT("Pasted dialogue node receives a unique Node ID"), PastedNode->DialogueNodeID, SourceNode->DialogueNodeID);
	TestTrue(TEXT("Pasted dialogue node is treated as new rather than a rename"),
		PastedNode->GetOriginalDialogueNodeID().IsNone());
	TestFalse(TEXT("Pasted node cannot duplicate the default entry marker"), PastedNode->bDefaultEntry);

	TArray<FText> Errors;
	TestTrue(TEXT("Graph with pasted node can be projected"), Projection.ApplyToAsset(Errors));
	TestEqual(TEXT("Pasted node creates a second runtime node"), Asset->GraphNodes.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQEditorQuestProjectionTest,
	"SimpleDialogue_Quest.Editor.QuestProjectionRemapAndObjectiveOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQEditorQuestProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString IniBefore = SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot();

	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;
	const FGameplayTag RenamedStageB = SDQ_Tags::Quest::Main::Stage::GetSword;
	if (!TestTrue(TEXT("Quest test tags valid"),
		StageA.IsValid() && StageB.IsValid() && RenamedStageB.IsValid())) return false;

	USDQ_QuestAsset* Asset = NewObject<USDQ_QuestAsset>(GetTransientPackage());
	Asset->QuestTag = SDQ_Tags::Quest::Main::FindBlacksmith;
	FSDQ_QuestStageDef FirstStage;
	FSDQ_QuestTransition Transition;
	Transition.TargetStageTag = StageB;
	FirstStage.Transitions.Add(Transition);
	FirstStage.TimeLimit = 30.0f;
	FirstStage.TimeoutStageTag = StageB;
	FirstStage.Objectives.Add(NewObject<UQuestObjective_CollectItem>(Asset));
	Asset->Stages.Add(StageA, FirstStage);
	Asset->Stages.Add(StageB, FSDQ_QuestStageDef());
	Asset->InitialStageTag = StageA;
	FSDQ_QuestTransition GlobalTransition;
	GlobalTransition.TargetStageTag = StageB;
	Asset->GlobalTransitions.Add(GlobalTransition);
	Asset->EnsureStableGuids(false);
	const FGuid StableInitialStageGuid = Asset->InitialStageGuid;
	Asset->InitialStageTag = StageB;
	Asset->Stages.FindChecked(StageA).Transitions[0].TargetStageTag = StageA;
	Asset->Stages.FindChecked(StageA).TimeoutStageTag = StageA;

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* FirstEditorNode =
		SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageA);
	USDQ_EditorGraphNode* SecondEditorNode =
		SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageB);
	if (!TestNotNull(TEXT("First quest projection node"), FirstEditorNode) ||
		!TestNotNull(TEXT("Second quest projection node"), SecondEditorNode)) return false;

	TestTrue(TEXT("Initial stage is graph default entry"), FirstEditorNode->bDefaultEntry);
	TestFalse(TEXT("Legacy initial tag cannot override stable initial GUID"), SecondEditorNode->bDefaultEntry);
	TestEqual(TEXT("Projection preserved stable initial GUID"), FirstEditorNode->ModelGuid, StableInitialStageGuid);
	if (TestEqual(TEXT("Objective copied into projection"), FirstEditorNode->QuestObjectives.Num(), 1))
	{
		TestNotEqual(TEXT("Projection objective is a deep copy"),
			FirstEditorNode->QuestObjectives[0].Get(),
			Asset->Stages.FindChecked(StageA).Objectives[0].Get());
		TestEqual(TEXT("Projection objective is owned by graph node"),
			FirstEditorNode->QuestObjectives[0]->GetOuter(),
			static_cast<UObject*>(FirstEditorNode));
		TestTrue(TEXT("Projection objective supports undo and redo"),
			FirstEditorNode->QuestObjectives[0]->HasAnyFlags(RF_Transactional));
	}
	USDQ_QuestObjective* const GraphObjective = FirstEditorNode->QuestObjectives.IsEmpty()
		? nullptr
		: FirstEditorNode->QuestObjectives[0].Get();

	SecondEditorNode->QuestStageTag = RenamedStageB;
	TArray<FText> Errors;
	TestTrue(TEXT("Renamed quest graph applies"), Projection.ApplyToAsset(Errors));
	TestFalse(TEXT("Old quest stage key removed"), Asset->Stages.Contains(StageB));
	TestTrue(TEXT("Renamed quest stage key added"), Asset->Stages.Contains(RenamedStageB));
	const FSDQ_QuestStageDef& SavedFirstStage = Asset->Stages.FindChecked(StageA);
	TestEqual(TEXT("Transition target remapped after stage rename"),
		SavedFirstStage.Transitions[0].TargetStageTag,
		RenamedStageB);
	TestEqual(TEXT("Transition target GUID remapped after stage rename"),
		SavedFirstStage.Transitions[0].TargetStageGuid,
		SecondEditorNode->ModelGuid);
	TestEqual(TEXT("Timeout target remapped after stage rename"),
		SavedFirstStage.TimeoutStageTag,
		RenamedStageB);
	TestEqual(TEXT("Timeout target GUID remapped after stage rename"),
		SavedFirstStage.TimeoutStageGuid,
		SecondEditorNode->ModelGuid);
	TestEqual(TEXT("Global transition tag remapped after stage rename"),
		Asset->GlobalTransitions[0].TargetStageTag,
		RenamedStageB);
	TestEqual(TEXT("Global transition GUID remapped after stage rename"),
		Asset->GlobalTransitions[0].TargetStageGuid,
		SecondEditorNode->ModelGuid);
	TestEqual(TEXT("Initial stage tag remains on default entry"), Asset->InitialStageTag, StageA);
	TestEqual(TEXT("Initial stage GUID remains on default entry"), Asset->InitialStageGuid, FirstEditorNode->ModelGuid);
	if (TestEqual(TEXT("Objective saved back to quest asset"), SavedFirstStage.Objectives.Num(), 1))
	{
		TestEqual(TEXT("Saved objective is owned by quest asset"),
			SavedFirstStage.Objectives[0]->GetOuter(),
			static_cast<UObject*>(Asset));
		TestNotEqual(TEXT("Saved objective is not transient graph object"),
			SavedFirstStage.Objectives[0].Get(),
			GraphObjective);
		TestTrue(TEXT("Saved objective supports undo and redo"),
			SavedFirstStage.Objectives[0]->HasAnyFlags(RF_Transactional));
	}
	if (TestNotNull(TEXT("Graph objective remains available after save"), GraphObjective))
	{
		TestEqual(TEXT("Graph objective remains owned by graph node after save"),
			GraphObjective->GetOuter(),
			static_cast<UObject*>(FirstEditorNode));
		TestEqual(TEXT("Graph node keeps its original objective copy after save"),
			FirstEditorNode->QuestObjectives[0].Get(),
			GraphObjective);
	}
	USDQ_QuestObjective* const FirstSavedObjective = SavedFirstStage.Objectives.IsEmpty()
		? nullptr
		: SavedFirstStage.Objectives[0].Get();
	Errors.Reset();
	TestTrue(TEXT("Quest graph can be projected a second time"), Projection.ApplyToAsset(Errors));
	const FSDQ_QuestStageDef& SecondSavedFirstStage = Asset->Stages.FindChecked(StageA);
	if (TestNotNull(TEXT("Second save still has an objective"),
		SecondSavedFirstStage.Objectives.IsEmpty() ? nullptr : SecondSavedFirstStage.Objectives[0].Get()))
	{
		TestNotEqual(TEXT("Each save creates an independent asset objective copy"),
			SecondSavedFirstStage.Objectives[0].Get(),
			FirstSavedObjective);
		TestNotEqual(TEXT("Second asset objective is still separate from graph objective"),
			SecondSavedFirstStage.Objectives[0].Get(),
			GraphObjective);
		TestEqual(TEXT("Graph objective pointer remains stable across repeated saves"),
			FirstEditorNode->QuestObjectives[0].Get(),
			GraphObjective);
	}

	FirstEditorNode->QuestStateIfReached = ESDQ_QuestState::Succeeded;
	Errors.Reset();
	TestFalse(TEXT("Terminal quest stage with a transition is rejected before commit"), Projection.ApplyToAsset(Errors));
	TestEqual(TEXT("Rejected terminal transition preserves last valid runtime state"),
		Asset->Stages.FindChecked(StageA).QuestStateIfReachingThisStage,
		ESDQ_QuestState::Active);
	TestEqual(TEXT("Rejected terminal transition rolls back editor node stage tag"),
		FirstEditorNode->QuestStageTag,
		StageA);
	FirstEditorNode->QuestStateIfReached = ESDQ_QuestState::Active;

	const FSDQ_QuestTransition CopiedTransition = FirstEditorNode->QuestTransitions[0];
	FirstEditorNode->QuestTransitions.Add(CopiedTransition);
	Errors.Reset();
	TestFalse(TEXT("Duplicate transition GUID is rejected before projection"), Projection.ApplyToAsset(Errors));
	TestEqual(TEXT("Rejected duplicate transition does not overwrite runtime data"),
		Asset->Stages.FindChecked(StageA).Transitions.Num(),
		1);
	FirstEditorNode->ReconstructNode();
	TestNotEqual(TEXT("Reconstruction repairs a copied transition GUID"),
		FirstEditorNode->QuestTransitions[0].TransitionGuid,
		FirstEditorNode->QuestTransitions[1].TransitionGuid);
	TestNotEqual(TEXT("Copied transitions receive independent pins"),
		FirstEditorNode->FindTransitionPin(FirstEditorNode->QuestTransitions[0].TransitionGuid),
		FirstEditorNode->FindTransitionPin(FirstEditorNode->QuestTransitions[1].TransitionGuid));

	TestEqual(TEXT("Quest projection test does not pollute DefaultGameplayTags.ini"),
		SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot(),
		IniBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_AutoAssignQuestStageTagsIdentifierUpdateTest,
	"SimpleDialogue_Quest.Editor.AutoAssignQuestStageTagsIdentifierUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_AutoAssignQuestStageTagsIdentifierUpdateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString IniBefore = SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot();

	const FGameplayTag StageEntry = SDQEditorProjectionTests::TAG_AutoAssignEntry;
	const FGameplayTag StageNode1 = SDQEditorProjectionTests::TAG_AutoAssignNode1;
	const FGameplayTag ExpectedTag = SDQEditorProjectionTests::TAG_AutoAssignKillBoss;
	if (!TestTrue(TEXT("Native test stage tags are valid"),
		StageEntry.IsValid() && StageNode1.IsValid() && ExpectedTag.IsValid())) return false;

	USDQ_QuestAsset* Asset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_AutoAssignTest"));
	Asset->QuestIdentifier = FName(TEXT("AutoAssignTest"));
	Asset->QuestLineType = ESDQ_QuestLineType::Main;

	Asset->Stages.Add(StageEntry, FSDQ_QuestStageDef());
	Asset->Stages.Add(StageNode1, FSDQ_QuestStageDef());
	Asset->InitialStageTag = StageEntry;
	Asset->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* Node1 = SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageNode1);
	if (!TestNotNull(TEXT("Node1 exists in projection"), Node1)) return false;

	Node1->StageIdentifier = FName(TEXT("KillBoss"));
	Projection.AutoAssignQuestStageTags();

	TestEqual(TEXT("Node1 QuestStageTag was updated to match StageIdentifier"), Node1->QuestStageTag, ExpectedTag);
	TestEqual(TEXT("AutoAssign test leaves DefaultGameplayTags.ini completely untouched"),
		SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot(),
		IniBefore);

	return true;
}

// AUD-P0-13: Read-only BuildValidationIssues() never mutates assets or INI; empty/invalid QuestStageTag is blocked.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P0_13_ReadOnlyValidationAndInvalidTagTest,
	"SimpleDialogue_Quest.Editor.Audit.ReadOnlyValidationAndInvalidStageTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P0_13_ReadOnlyValidationAndInvalidTagTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString IniBefore = SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot();

	const FGameplayTag StageEntry = SDQEditorProjectionTests::TAG_AutoAssignEntry;
	const FGameplayTag StageNode1 = SDQEditorProjectionTests::TAG_AutoAssignNode1;

	USDQ_QuestAsset* Asset = NewObject<USDQ_QuestAsset>(GetTransientPackage(), TEXT("QA_AuditP013"));
	Asset->QuestIdentifier = FName(TEXT("AutoAssignTest"));
	Asset->QuestLineType = ESDQ_QuestLineType::Main;
	Asset->QuestTag = SDQEditorProjectionTests::TAG_AutoAssignRoot;
	Asset->Stages.Add(StageEntry, FSDQ_QuestStageDef());
	Asset->Stages.Add(StageNode1, FSDQ_QuestStageDef());
	Asset->InitialStageTag = StageEntry;
	Asset->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* Node1 = SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageNode1);
	if (!TestNotNull(TEXT("Node1 exists"), Node1)) return false;

	// Clear Node1 tag to simulate an uninitialized stage, then run read-only validation.
	Node1->QuestStageTag = FGameplayTag();
	const FGameplayTag AssetQuestTagBefore = Asset->QuestTag;
	const FGameplayTag AssetInitTagBefore = Asset->InitialStageTag;

	const TArray<FSDQ_GraphValidationIssue> Issues = Projection.BuildValidationIssues();
	const bool bReportedInvalidTagError = Issues.ContainsByPredicate([Node1](const FSDQ_GraphValidationIssue& Issue)
	{
		return Issue.Severity == EMessageSeverity::Error && Issue.NodeModelGuid == Node1->ModelGuid;
	});
	TestTrue(TEXT("BuildValidationIssues reports an error for empty QuestStageTag"), bReportedInvalidTagError);
	TestFalse(TEXT("Read-only BuildValidationIssues does not auto-assign QuestStageTag"), Node1->QuestStageTag.IsValid());
	TestEqual(TEXT("Read-only BuildValidationIssues preserves Asset QuestTag"), Asset->QuestTag, AssetQuestTagBefore);
	TestEqual(TEXT("Read-only BuildValidationIssues preserves Asset InitialStageTag"), Asset->InitialStageTag, AssetInitTagBefore);

	const TArray<FText> Messages = Projection.BuildValidationMessages();
	TestTrue(TEXT("BuildValidationMessages returns diagnostics"), !Messages.IsEmpty());
	TestFalse(TEXT("Read-only BuildValidationMessages does not auto-assign QuestStageTag"), Node1->QuestStageTag.IsValid());
	TestEqual(TEXT("Read-only validation writes zero bytes to DefaultGameplayTags.ini"),
		SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot(),
		IniBefore);

	// Invalid StageIdentifier that cannot form a valid GameplayTag must be rejected cleanly with rollback and no infinite loop.
	Node1->StageIdentifier = FName(TEXT("Invalid..Stage!!"));
	TArray<FText> ApplyErrors;
	TestFalse(TEXT("ApplyToAsset rejects invalid QuestStageTag after bounded auto-assign"), Projection.ApplyToAsset(ApplyErrors));
	TestTrue(TEXT("ApplyToAsset emits at least one error message"), !ApplyErrors.IsEmpty());
	TestTrue(TEXT("Rollback preserves original StageNode1 in asset"), Asset->Stages.Contains(StageNode1));
	TestFalse(TEXT("Rollback restores Node1 invalid tag cleanly"), Node1->QuestStageTag.IsValid());
	TestEqual(TEXT("Rejected invalid StageIdentifier leaves DefaultGameplayTags.ini untouched"),
		SDQEditorProjectionTests::ReadDefaultGameplayTagsIniSnapshot(),
		IniBefore);

	return true;
}

// AUD-P1-31: Cross-GraphKind nodes injected into the wrong graph type are rejected by ValidateProjection & ApplyToAsset.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_31_CrossGraphKindRejectionTest,
	"SimpleDialogue_Quest.Editor.Audit.CrossGraphKindRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_31_CrossGraphKindRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Dialogue graph rejects an injected Quest node.
	{
		USDQ_DialogueAsset* Dialogue = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("Hello"));
		Dialogue->GraphNodes.Add(TEXT("Start"), StartNode);
		Dialogue->StartNodeID = TEXT("Start");
		Dialogue->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Dialogue);
		USDQ_EditorGraph* Graph = Projection.GetGraph();
		USDQ_EditorGraphNode* ForeignQuestNode = NewObject<USDQ_EditorGraphNode>(Graph, NAME_None, RF_Transactional);
		ForeignQuestNode->CreateNewGuid();
		ForeignQuestNode->InitializeQuestNode(SDQ_Tags::Quest::Main::Stage::GoToForge, FSDQ_QuestStageDef(), FGuid::NewGuid());
		Graph->AddNode(ForeignQuestNode, false, false);

		const TArray<FSDQ_GraphValidationIssue> Issues = Projection.BuildValidationIssues();
		TestTrue(TEXT("Validation issue attributes error to foreign Quest node"),
			Issues.ContainsByPredicate([ForeignQuestNode](const FSDQ_GraphValidationIssue& Issue)
			{
				return Issue.Severity == EMessageSeverity::Error && Issue.NodeModelGuid == ForeignQuestNode->ModelGuid;
			}));

		TArray<FText> Errors;
		TestFalse(TEXT("ApplyToAsset rejects Dialogue graph contaminated with Quest node"), Projection.ApplyToAsset(Errors));
		TestEqual(TEXT("Original Dialogue asset remains intact"), Dialogue->GraphNodes.Num(), 1);
	}

	// 2. Quest graph rejects an injected Dialogue node.
	{
		USDQ_QuestAsset* Quest = NewObject<USDQ_QuestAsset>(GetTransientPackage());
		Quest->QuestTag = SDQEditorProjectionTests::TAG_AutoAssignRoot;
		Quest->Stages.Add(SDQEditorProjectionTests::TAG_AutoAssignEntry, FSDQ_QuestStageDef());
		Quest->InitialStageTag = SDQEditorProjectionTests::TAG_AutoAssignEntry;
		Quest->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Quest);
		USDQ_EditorGraph* Graph = Projection.GetGraph();
		USDQ_EditorGraphNode* ForeignDialogueNode = NewObject<USDQ_EditorGraphNode>(Graph, NAME_None, RF_Transactional);
		ForeignDialogueNode->CreateNewGuid();
		ForeignDialogueNode->InitializeDialogueNode(TEXT("ForeignLine"), FSDQ_DialogueNode(), FGuid::NewGuid());
		Graph->AddNode(ForeignDialogueNode, false, false);

		const TArray<FSDQ_GraphValidationIssue> Issues = Projection.BuildValidationIssues();
		TestTrue(TEXT("Validation issue attributes error to foreign Dialogue node"),
			Issues.ContainsByPredicate([ForeignDialogueNode](const FSDQ_GraphValidationIssue& Issue)
			{
				return Issue.Severity == EMessageSeverity::Error && Issue.NodeModelGuid == ForeignDialogueNode->ModelGuid;
			}));

		TArray<FText> Errors;
		TestFalse(TEXT("ApplyToAsset rejects Quest graph contaminated with Dialogue node"), Projection.ApplyToAsset(Errors));
		TestEqual(TEXT("Original Quest asset remains intact"), Quest->Stages.Num(), 1);
	}

	return true;
}

// AUD-P1-33: bAllowOutOfOrderSkipToStage synchronizes bidirectionally between USDQ_QuestAsset and USDQ_EditorGraphNode.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_33_OutOfOrderSkipBidirectionalSyncTest,
	"SimpleDialogue_Quest.Editor.Audit.OutOfOrderSkipBidirectionalSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_33_OutOfOrderSkipBidirectionalSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FGameplayTag StageA = SDQEditorProjectionTests::TAG_AutoAssignEntry;
	const FGameplayTag StageB = SDQEditorProjectionTests::TAG_AutoAssignNode1;

	USDQ_QuestAsset* Quest = NewObject<USDQ_QuestAsset>(GetTransientPackage());
	Quest->QuestTag = SDQEditorProjectionTests::TAG_AutoAssignRoot;

	FSDQ_QuestStageDef DefA;
	DefA.bAllowOutOfOrderSkipToStage = false;
	FSDQ_QuestStageDef DefB;
	DefB.bAllowOutOfOrderSkipToStage = true;
	Quest->Stages.Add(StageA, DefA);
	Quest->Stages.Add(StageB, DefB);
	Quest->InitialStageTag = StageA;
	Quest->EnsureStableGuids(false);

	{
		FSDQ_EditorGraphProjection Projection(Quest);
		USDQ_EditorGraphNode* NodeA = SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageA);
		USDQ_EditorGraphNode* NodeB = SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageB);
		if (!TestNotNull(TEXT("NodeA exists"), NodeA) || !TestNotNull(TEXT("NodeB exists"), NodeB)) return false;

		TestFalse(TEXT("StageA projected bAllowOutOfOrderSkipToStage == false"), NodeA->bAllowOutOfOrderSkipToStage);
		TestTrue(TEXT("StageB projected bAllowOutOfOrderSkipToStage == true"), NodeB->bAllowOutOfOrderSkipToStage);

		// Flip both values and save back.
		NodeA->bAllowOutOfOrderSkipToStage = true;
		NodeB->bAllowOutOfOrderSkipToStage = false;
		TArray<FText> Errors;
		TestTrue(TEXT("Flipped out-of-order flags apply cleanly"), Projection.ApplyToAsset(Errors));
	}

	TestTrue(TEXT("Asset StageA updated to bAllowOutOfOrderSkipToStage == true"),
		Quest->Stages.FindChecked(StageA).bAllowOutOfOrderSkipToStage);
	TestFalse(TEXT("Asset StageB updated to bAllowOutOfOrderSkipToStage == false"),
		Quest->Stages.FindChecked(StageB).bAllowOutOfOrderSkipToStage);

	// Re-project to verify round-trip stability.
	FSDQ_EditorGraphProjection Reopened(Quest);
	USDQ_EditorGraphNode* ReopenedA = SDQEditorProjectionTests::FindQuestNode(Reopened.GetGraph(), StageA);
	USDQ_EditorGraphNode* ReopenedB = SDQEditorProjectionTests::FindQuestNode(Reopened.GetGraph(), StageB);
	if (!TestNotNull(TEXT("Reopened NodeA exists"), ReopenedA) || !TestNotNull(TEXT("Reopened NodeB exists"), ReopenedB)) return false;
	TestTrue(TEXT("StageA flag survives re-projection"), ReopenedA->bAllowOutOfOrderSkipToStage);
	TestFalse(TEXT("StageB flag survives re-projection"), ReopenedB->bAllowOutOfOrderSkipToStage);

	return true;
}

// AUD-P1-36: Breaking Next / Option / Transition / Timeout links clears stale runtime targets; randomized dialogue clears StartNodeID.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_36_DisconnectedLinksClearTargetsTest,
	"SimpleDialogue_Quest.Editor.Audit.DisconnectedLinksClearTargets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_36_DisconnectedLinksClearTargetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Dialogue Next & Option disconnection + randomized StartNodeID clearing.
	{
		USDQ_DialogueAsset* Dialogue = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
		FSDQ_DialogueNode StartNode;
		StartNode.DialogueText = FText::FromString(TEXT("Start"));
		StartNode.NextNodeID = TEXT("Followup");
		FSDQ_DialogueOption Opt;
		Opt.OptionText = FText::FromString(TEXT("Choice"));
		Opt.NextNodeID = TEXT("Followup");
		StartNode.Options.Add(Opt);

		FSDQ_DialogueNode FollowupNode;
		FollowupNode.DialogueText = FText::FromString(TEXT("Followup"));

		Dialogue->GraphNodes.Add(TEXT("Start"), StartNode);
		Dialogue->GraphNodes.Add(TEXT("Followup"), FollowupNode);
		Dialogue->StartNodeID = TEXT("Start");
		Dialogue->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Dialogue);
		USDQ_EditorGraphNode* StartEditor = SDQEditorProjectionTests::FindDialogueNode(Projection.GetGraph(), TEXT("Start"));
		if (!TestNotNull(TEXT("Start editor node exists"), StartEditor)) return false;

		StartEditor->GetNextPin()->BreakAllPinLinks();
		if (UEdGraphPin* OptPin = StartEditor->FindOptionPin(StartEditor->DialogueOptions[0].OptionGuid))
		{
			OptPin->BreakAllPinLinks();
		}

		TArray<FText> Errors;
		TestTrue(TEXT("Disconnected dialogue links apply"), Projection.ApplyToAsset(Errors));
		const FSDQ_DialogueNode& SavedStart = Dialogue->GraphNodes.FindChecked(TEXT("Start"));
		TestTrue(TEXT("Disconnected Next clears NextNodeID"), SavedStart.NextNodeID.IsNone());
		TestFalse(TEXT("Disconnected Next invalidates NextNodeGuid"), SavedStart.NextNodeGuid.IsValid());
		TestTrue(TEXT("Disconnected Option clears NextNodeID"), SavedStart.Options[0].NextNodeID.IsNone());
		TestFalse(TEXT("Disconnected Option invalidates NextNodeGuid"), SavedStart.Options[0].NextNodeGuid.IsValid());

		// Switch to randomized start with no default entry -> StartNodeID must clear to NAME_None.
		Dialogue->bRandomizeStartNode = true;
		Dialogue->RandomStartNodeIDs = { TEXT("Start") };
		StartEditor->bDefaultEntry = false;
		Errors.Reset();
		TestTrue(TEXT("Randomized dialogue without default entry applies"), Projection.ApplyToAsset(Errors));
		TestTrue(TEXT("Randomized dialogue clears stale StartNodeID"), Dialogue->StartNodeID.IsNone());
	}

	// 2. Quest Transition & Timeout disconnection.
	{
		const FGameplayTag StageA = SDQEditorProjectionTests::TAG_AutoAssignEntry;
		const FGameplayTag StageB = SDQEditorProjectionTests::TAG_AutoAssignNode1;

		USDQ_QuestAsset* Quest = NewObject<USDQ_QuestAsset>(GetTransientPackage());
		Quest->QuestTag = SDQEditorProjectionTests::TAG_AutoAssignRoot;

		FSDQ_QuestStageDef DefA;
		FSDQ_QuestTransition Trans;
		Trans.TargetStageTag = StageB;
		DefA.Transitions.Add(Trans);
		DefA.TimeLimit = 15.0f;
		DefA.TimeoutStageTag = StageB;

		Quest->Stages.Add(StageA, DefA);
		Quest->Stages.Add(StageB, FSDQ_QuestStageDef());
		Quest->InitialStageTag = StageA;
		Quest->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Quest);
		USDQ_EditorGraphNode* NodeA = SDQEditorProjectionTests::FindQuestNode(Projection.GetGraph(), StageA);
		if (!TestNotNull(TEXT("StageA editor node exists"), NodeA)) return false;

		if (UEdGraphPin* TransPin = NodeA->FindTransitionPin(NodeA->QuestTransitions[0].TransitionGuid))
		{
			TransPin->BreakAllPinLinks();
		}
		NodeA->GetTimeoutPin()->BreakAllPinLinks();

		TArray<FText> Errors;
		TestTrue(TEXT("Disconnected quest links apply"), Projection.ApplyToAsset(Errors));
		const FSDQ_QuestStageDef& SavedA = Quest->Stages.FindChecked(StageA);
		TestFalse(TEXT("Disconnected Transition clears TargetStageTag"), SavedA.Transitions[0].TargetStageTag.IsValid());
		TestFalse(TEXT("Disconnected Transition invalidates TargetStageGuid"), SavedA.Transitions[0].TargetStageGuid.IsValid());
		TestFalse(TEXT("Disconnected Timeout clears TimeoutStageTag"), SavedA.TimeoutStageTag.IsValid());
		TestFalse(TEXT("Disconnected Timeout invalidates TimeoutStageGuid"), SavedA.TimeoutStageGuid.IsValid());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
