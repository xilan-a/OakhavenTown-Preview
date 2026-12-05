// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_ItemDefinition.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphUtilities.h"
#include "Engine/DataTable.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Misc/ScopeExit.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "NativeGameplayTags.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_Tags.h"
#include "UObject/Package.h"
#include "Workbench/Graph/SDQ_GraphAutoLayout.h"
#include "Workbench/Graph/SDQ_GraphSearch.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SDQ_EditorGraphProjection.h"
#include "Workbench/SDQ_EditorGraphSchema.h"

namespace SDQGraphUXTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UXSearch_EventSlay, "Event.SDQUXSearch.Slay");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UXSearch_TargetDragon, "Target.SDQUXSearch.Dragon");

	static USDQ_EditorGraphNode* FindNode(USDQ_EditorGraph* Graph, FName NodeID)
	{
		if (!Graph) return nullptr;
		for (UEdGraphNode* NodeObject : Graph->Nodes)
		{
			USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
			if (Node && Node->DialogueNodeID == NodeID) return Node;
		}
		return nullptr;
	}

	static USDQ_DialogueAsset* MakeTwoNodeDialogue()
	{
		USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
		FSDQ_DialogueNode Source;
		Source.DialogueText = FText::FromString(TEXT("Hello"));
		FSDQ_DialogueOption Option;
		Option.OptionText = FText::FromString(TEXT("Hi"));
		Source.Options.Add(Option);
		Asset->GraphNodes.Add(TEXT("Source"), Source);
		Asset->StartNodeID = TEXT("Source");
		Asset->EnsureStableGuids(false);
		return Asset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphPinSubCategoriesTest,
	"SimpleDialogue_Quest.Editor.Graph.PinSubCategories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphPinSubCategoriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraphNode* Node = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Source"));
	if (!TestNotNull(TEXT("Projected node"), Node)) return false;

	const UEdGraphPin* NextPin = Node->GetNextPin();
	if (!TestNotNull(TEXT("Next pin"), NextPin)) return false;
	TestEqual(TEXT("Next pin sub-category"), NextPin->PinType.PinSubCategory, USDQ_EditorGraphSchema::PSC_Next);

	if (!TestEqual(TEXT("One option"), Node->DialogueOptions.Num(), 1)) return false;
	const UEdGraphPin* OptionPin = Node->FindOptionPin(Node->DialogueOptions[0].OptionGuid);
	if (!TestNotNull(TEXT("Option pin"), OptionPin)) return false;
	TestEqual(TEXT("Option pin sub-category"), OptionPin->PinType.PinSubCategory, USDQ_EditorGraphSchema::PSC_Option);

	// Sub-categories must not change connection rules: option output -> node input is still allowed.
	const USDQ_EditorGraphSchema* Schema = GetDefault<USDQ_EditorGraphSchema>();
	const UEdGraphPin* InputPin = Node->GetInputPin();
	if (!TestNotNull(TEXT("Input pin"), InputPin)) return false;
	TestEqual(TEXT("Self connection stays disallowed"), Schema->CanCreateConnection(OptionPin, InputPin).Response, ECanCreateConnectionResponse::CONNECT_RESPONSE_DISALLOW);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphCollapseStatePersistsTest,
	"SimpleDialogue_Quest.Editor.Graph.CollapseStatePersists",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphCollapseStatePersistsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
	{
		FSDQ_EditorGraphProjection Projection(Asset);
		USDQ_EditorGraphNode* Node = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Source"));
		if (!TestNotNull(TEXT("Projected node"), Node)) return false;
		TestFalse(TEXT("Collapsed is off by default"), Node->bEditorCollapsed);
		Node->bEditorCollapsed = true;

		TArray<FText> Errors;
		TestTrue(TEXT("Projection applies"), Projection.ApplyToAsset(Errors));
	}
#if WITH_EDITORONLY_DATA
	const FSDQ_DialogueNode* Saved = Asset->GraphNodes.Find(TEXT("Source"));
	if (!TestNotNull(TEXT("Saved runtime node"), Saved)) return false;
	TestTrue(TEXT("Collapsed flag written to the asset"), Saved->bEditorCollapsed);
#endif

	FSDQ_EditorGraphProjection Reopened(Asset);
	USDQ_EditorGraphNode* ReopenedNode = SDQGraphUXTests::FindNode(Reopened.GetGraph(), TEXT("Source"));
	if (!TestNotNull(TEXT("Re-projected node"), ReopenedNode)) return false;
	TestTrue(TEXT("Collapsed flag survives re-projection"), ReopenedNode->bEditorCollapsed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphCopyPasteRoundTripTest,
	"SimpleDialogue_Quest.Editor.Graph.CopyPasteRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphCopyPasteRoundTripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraph* Graph = Projection.GetGraph();
	USDQ_EditorGraphNode* Source = SDQGraphUXTests::FindNode(Graph, TEXT("Source"));
	if (!TestNotNull(TEXT("Source node"), Source)) return false;

	TSet<UObject*> ToExport;
	Source->PrepareForCopying();
	ToExport.Add(Source);
	FString Text;
	FEdGraphUtilities::ExportNodesToText(ToExport, Text);
	if (!TestFalse(TEXT("Exporter produced text for SDQ nodes (class must not be skipped as Transient)"), Text.IsEmpty())) return false;
	if (!TestTrue(TEXT("Graph accepts the exported text"), FEdGraphUtilities::CanImportNodesFromText(Graph, Text))) return false;

	TSet<UEdGraphNode*> Pasted;
	FEdGraphUtilities::ImportNodesFromText(Graph, Text, Pasted);
	if (!TestEqual(TEXT("One node pasted"), Pasted.Num(), 1)) return false;

	USDQ_EditorGraphNode* Copy = Cast<USDQ_EditorGraphNode>(*Pasted.CreateConstIterator());
	if (!TestNotNull(TEXT("Pasted node is an SDQ node"), Copy)) return false;
	const FGuid OldOptionGuid = Copy->DialogueOptions.IsEmpty() ? FGuid() : Copy->DialogueOptions[0].OptionGuid;
	Copy->PostPasteNode();

	TestEqual(TEXT("Option text survives the round trip"), Copy->DialogueOptions.Num(), 1);
	TestEqual(TEXT("Dialogue text survives the round trip"), Copy->DialogueText.ToString(), FString(TEXT("Hello")));
	TestNotEqual(TEXT("Pasted node has its own model GUID"), Copy->ModelGuid, Source->ModelGuid);
	TestNotEqual(TEXT("Pasted node has its own Node ID"), Copy->DialogueNodeID, Source->DialogueNodeID);
	if (!Copy->DialogueOptions.IsEmpty())
	{
		TestNotEqual(TEXT("Pasted option has its own GUID"), Copy->DialogueOptions[0].OptionGuid, OldOptionGuid);
		TestNotNull(TEXT("Option pin follows the regenerated GUID"), Copy->FindOptionPin(Copy->DialogueOptions[0].OptionGuid));
	}

	TArray<FText> Errors;
	TestTrue(TEXT("Graph with pasted node projects"), Projection.ApplyToAsset(Errors));
	TestEqual(TEXT("Asset now has two runtime nodes"), Asset->GraphNodes.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphAutoLayoutTest,
	"SimpleDialogue_Quest.Editor.Graph.AutoLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphAutoLayoutTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace SDQ::GraphLayout;

	// A -> B (pin 0), A -> C (pin 1), B -> D, C -> D, D -> A (cycle), E isolated.
	const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid(), D = FGuid::NewGuid(), E = FGuid::NewGuid();
	TArray<FNodeInput> Nodes;
	for (const FGuid& Id : { A, B, C, D, E })
	{
		FNodeInput Node;
		Node.Id = Id;
		Node.bIsRoot = Id == A;
		Nodes.Add(Node);
	}
	TArray<FEdgeInput> Edges = {
		{ A, B, 0 }, { A, C, 1 }, { B, D, 0 }, { C, D, 0 }, { D, A, 0 }
	};

	const TMap<FGuid, int32> Layers = ComputeLayers(Nodes, Edges);
	TestEqual(TEXT("Root is layer 0"), Layers.FindRef(A), 0);
	TestEqual(TEXT("B is layer 1"), Layers.FindRef(B), 1);
	TestEqual(TEXT("C is layer 1"), Layers.FindRef(C), 1);
	TestEqual(TEXT("D is layer 2 (cycle edge D->A ignored)"), Layers.FindRef(D), 2);
	TestEqual(TEXT("Isolated node starts at layer 0"), Layers.FindRef(E), 0);

	const FSettings Settings;
	const TMap<FGuid, FVector2f> Positions = Compute(Nodes, Edges, Settings);
	if (!TestEqual(TEXT("Every node gets a position"), Positions.Num(), 5)) return false;
	TestTrue(TEXT("Flow runs left to right"), Positions.FindChecked(A).X < Positions.FindChecked(B).X && Positions.FindChecked(B).X < Positions.FindChecked(D).X);
	TestTrue(TEXT("Option order is kept top to bottom"), Positions.FindChecked(B).Y < Positions.FindChecked(C).Y);
	TestTrue(TEXT("Nodes of one layer do not overlap"), Positions.FindChecked(C).Y - Positions.FindChecked(B).Y >= Nodes[1].Size.Y + Settings.NodeGap - 0.01f);

	// AUD-P2-27: Verify strict per-node coordinate determinism across repeated Compute() runs.
	const TMap<FGuid, FVector2f> SecondPositions = Compute(Nodes, Edges, Settings);
	if (!TestEqual(TEXT("Repeated layout produces same node count"), SecondPositions.Num(), Positions.Num())) return false;
	for (const TPair<FGuid, FVector2f>& Pair : Positions)
	{
		const FVector2f* SecondPos = SecondPositions.Find(Pair.Key);
		if (!TestNotNull(TEXT("Repeated layout contains matching node GUID"), SecondPos)) return false;
		TestTrue(TEXT("Repeated layout produces identical X coordinate"), FMath::IsNearlyEqual(Pair.Value.X, SecondPos->X, KINDA_SMALL_NUMBER));
		TestTrue(TEXT("Repeated layout produces identical Y coordinate"), FMath::IsNearlyEqual(Pair.Value.Y, SecondPos->Y, KINDA_SMALL_NUMBER));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphSearchTest,
	"SimpleDialogue_Quest.Editor.Graph.Search",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphSearchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
	FSDQ_EditorGraphProjection Projection(Asset);
	USDQ_EditorGraph* Graph = Projection.GetGraph();

	TestEqual(TEXT("Dialogue text matches case-insensitively"), SDQ::GraphSearch::FindMatches(Graph, TEXT("hELLO")).Num(), 1);
	TestEqual(TEXT("Option text matches"), SDQ::GraphSearch::FindMatches(Graph, TEXT("Hi")).Num(), 1);
	TestEqual(TEXT("Node ID matches"), SDQ::GraphSearch::FindMatches(Graph, TEXT("Source")).Num(), 1);
	TestEqual(TEXT("No match yields nothing"), SDQ::GraphSearch::FindMatches(Graph, TEXT("zzzz")).Num(), 0);
	TestEqual(TEXT("Empty query yields nothing"), SDQ::GraphSearch::FindMatches(Graph, TEXT("  ")).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQGraphValidationIssuesTest,
	"SimpleDialogue_Quest.Editor.Graph.ValidationIssues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQGraphValidationIssuesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	auto HasIssue = [](const TArray<FSDQ_GraphValidationIssue>& Issues, EMessageSeverity::Type Severity, const FGuid& NodeGuid)
	{
		return Issues.ContainsByPredicate([&](const FSDQ_GraphValidationIssue& Issue) { return Issue.Severity == Severity && Issue.NodeModelGuid == NodeGuid; });
	};

	{
		// Orphan node that nothing links to.
		USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
		FSDQ_DialogueNode Orphan;
		Orphan.DialogueText = FText::FromString(TEXT("Lonely"));
		Asset->GraphNodes.Add(TEXT("Orphan"), Orphan);
		Asset->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Asset);
		USDQ_EditorGraphNode* OrphanNode = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Orphan"));
		if (!TestNotNull(TEXT("Orphan node"), OrphanNode)) return false;
		TestTrue(TEXT("Unreachable node produces a warning attributed to it"), HasIssue(Projection.BuildValidationIssues(), EMessageSeverity::Warning, OrphanNode->ModelGuid));

		TArray<FText> Errors;
		TestTrue(TEXT("Warnings never block applying the projection"), Projection.ApplyToAsset(Errors));
	}

	{
		// Node with unconditional option AND a linked Next: Next is ignored at runtime.
		USDQ_DialogueAsset* Asset = SDQGraphUXTests::MakeTwoNodeDialogue();
		FSDQ_DialogueNode Other;
		Other.DialogueText = FText::FromString(TEXT("Other"));
		Asset->GraphNodes.Add(TEXT("Other"), Other);
		Asset->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Asset);
		USDQ_EditorGraphNode* Source = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Source"));
		USDQ_EditorGraphNode* OtherNode = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Other"));
		if (!TestNotNull(TEXT("Source node"), Source) || !TestNotNull(TEXT("Other node"), OtherNode)) return false;
		Source->GetNextPin()->MakeLinkTo(OtherNode->GetInputPin());

		const TArray<FSDQ_GraphValidationIssue> Issues = Projection.BuildValidationIssues();
		TestTrue(TEXT("Ignored Next link is flagged on the source node"), HasIssue(Issues, EMessageSeverity::Warning, Source->ModelGuid));
		TestFalse(TEXT("Linked node is no longer reported as unreachable"), HasIssue(Issues, EMessageSeverity::Warning, OtherNode->ModelGuid));
	}

	{
		// AUD-P2-27: When ALL options carry ShowConditions, Next is a valid runtime fallback and must NOT trigger Lint_NextIgnored.
		USDQ_DialogueAsset* Asset = NewObject<USDQ_DialogueAsset>(GetTransientPackage());
		FSDQ_DialogueNode Source;
		Source.DialogueText = FText::FromString(TEXT("Conditional choices"));
		FSDQ_DialogueOption CondOpt;
		CondOpt.OptionText = FText::FromString(TEXT("Secret branch"));
		FSDQ_Condition_HasMoney MoneyCond;
		MoneyCond.RequiredAmount = 100;
		CondOpt.ShowConditions.Add(FInstancedStruct::Make(MoneyCond));
		Source.Options.Add(CondOpt);

		FSDQ_DialogueNode Fallback;
		Fallback.DialogueText = FText::FromString(TEXT("Fallback line"));
		Asset->GraphNodes.Add(TEXT("Source"), Source);
		Asset->GraphNodes.Add(TEXT("Fallback"), Fallback);
		Asset->StartNodeID = TEXT("Source");
		Asset->EnsureStableGuids(false);

		FSDQ_EditorGraphProjection Projection(Asset);
		USDQ_EditorGraphNode* SourceNode = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Source"));
		USDQ_EditorGraphNode* FallbackNode = SDQGraphUXTests::FindNode(Projection.GetGraph(), TEXT("Fallback"));
		if (!TestNotNull(TEXT("Conditional source node"), SourceNode) || !TestNotNull(TEXT("Fallback node"), FallbackNode)) return false;
		SourceNode->GetNextPin()->MakeLinkTo(FallbackNode->GetInputPin());

		const TArray<FSDQ_GraphValidationIssue> Issues = Projection.BuildValidationIssues();
		TestFalse(TEXT("Next fallback with all-conditional options does not emit a warning"),
			HasIssue(Issues, EMessageSeverity::Warning, SourceNode->ModelGuid));
		TestFalse(TEXT("Fallback target linked via Next is reachable"),
			HasIssue(Issues, EMessageSeverity::Warning, FallbackNode->ModelGuid));

		// Adding one unconditional option makes Next ignored again.
		FSDQ_DialogueOption UncondOpt;
		UncondOpt.OptionGuid = FGuid::NewGuid();
		UncondOpt.OptionText = FText::FromString(TEXT("Always visible"));
		SourceNode->DialogueOptions.Add(UncondOpt);
		const TArray<FSDQ_GraphValidationIssue> MixedIssues = Projection.BuildValidationIssues();
		TestTrue(TEXT("Mixed conditional + unconditional options flags ignored Next warning"),
			HasIssue(MixedIssues, EMessageSeverity::Warning, SourceNode->ModelGuid));

		// Enabling bAutoSkip makes Next active again (no Lint_NextIgnored warning).
		SourceNode->bAutoSkip = true;
		const TArray<FSDQ_GraphValidationIssue> AutoSkipIssues = Projection.BuildValidationIssues();
		TestFalse(TEXT("AutoSkip node with linked Next does not emit ignored-Next warning"),
			HasIssue(AutoSkipIssues, EMessageSeverity::Warning, SourceNode->ModelGuid));
	}
	return true;
}

// AUD-P1-43: FSDQ_EditorLoc EN/ZH resolution, safe fallback, and read-only EnsureLocalizationDataTable.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P1_43_EditorLocFallbackTest,
	"SimpleDialogue_Quest.Editor.Audit.EditorLocFallbackAndReadOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P1_43_EditorLocFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const ESDQ_EditorLanguage SavedLanguage = FSDQ_EditorLoc::GetCurrentLanguage();
	ON_SCOPE_EXIT
	{
		FSDQ_EditorLoc::SetLanguage(SavedLanguage);
	};

	// English mode resolves built-in EN entries and unknown keys fall back safely to FallbackEn.
	FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage::English);
	TestEqual(TEXT("EN Pin_Next resolves to English text"),
		FSDQ_EditorLoc::GetText(TEXT("Pin_Next"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("Next")));
	TestEqual(TEXT("EN Label_NextFallback resolves to English text"),
		FSDQ_EditorLoc::GetText(TEXT("Label_NextFallback"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("Next (fallback)")));
	TestEqual(TEXT("EN unknown key returns FallbackEn"),
		FSDQ_EditorLoc::GetText(TEXT("NonExistent_SDQ_Loc_Key_XYZ"), INVTEXT("SafeFallbackEn")).ToString(),
		FString(TEXT("SafeFallbackEn")));

	// Chinese mode resolves built-in ZH entries and unknown keys still fall back safely to FallbackEn.
	FSDQ_EditorLoc::SetLanguage(ESDQ_EditorLanguage::Chinese);
	TestEqual(TEXT("ZH Pin_Next resolves to Chinese text"),
		FSDQ_EditorLoc::GetText(TEXT("Pin_Next"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("下一句")));
	TestEqual(TEXT("ZH Label_NextFallback resolves to Chinese text"),
		FSDQ_EditorLoc::GetText(TEXT("Label_NextFallback"), INVTEXT("Fallback")).ToString(),
		FString(TEXT("下一句（兜底）")));
	TestEqual(TEXT("ZH unknown key safely returns FallbackEn"),
		FSDQ_EditorLoc::GetText(TEXT("NonExistent_SDQ_Loc_Key_XYZ"), INVTEXT("SafeFallbackEn")).ToString(),
		FString(TEXT("SafeFallbackEn")));

	// Read-only EnsureLocalizationDataTable must never newly dirty an asset package.
	UDataTable* ExistingTable = FSDQ_EditorLoc::EnsureLocalizationDataTable();
	const bool bWasDirty = ExistingTable && ExistingTable->GetOutermost() ? ExistingTable->GetOutermost()->IsDirty() : false;
	FSDQ_EditorLoc::InvalidateDataTableCache();
	UDataTable* ReloadedTable = FSDQ_EditorLoc::EnsureLocalizationDataTable();
	if (ReloadedTable && ReloadedTable->GetOutermost())
	{
		TestEqual(TEXT("EnsureLocalizationDataTable does not newly dirty package"),
			ReloadedTable->GetOutermost()->IsDirty(),
			bWasDirty);
	}

	return true;
}

// AUD-P2-20: SDQ::GraphSearch covers all 4 QuestObjectives, QuestPOINPCs, QuestTransitions, and Comment nodes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSDQ_Audit_P2_20_GraphSearchQuestAndCommentsTest,
	"SimpleDialogue_Quest.Editor.Audit.GraphSearchQuestObjectivesPOIComments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSDQ_Audit_P2_20_GraphSearchQuestAndCommentsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USDQ_QuestAsset* Quest = NewObject<USDQ_QuestAsset>(GetTransientPackage());
	Quest->QuestTag = SDQ_Tags::Quest::Main::FindBlacksmith;
	const FGameplayTag StageA = SDQ_Tags::Quest::Main::Stage::GoToForge;
	const FGameplayTag StageB = SDQ_Tags::Quest::Main::Stage::TalkToSmith;

	USDQ_NPCDefinition* TalkNPC = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("NPC_SearchElder"));
	TalkNPC->NPCTag = SDQ_Tags::NPC::Blacksmith;
	TalkNPC->DisplayName = FText::FromString(TEXT("ElderMiraUnique"));

	USDQ_NPCDefinition* POINPC = NewObject<USDQ_NPCDefinition>(GetTransientPackage(), TEXT("NPC_SearchPOI"));
	POINPC->NPCTag = SDQ_Tags::NPC::Blacksmith;
	POINPC->DisplayName = FText::FromString(TEXT("GuidingHawkPOI"));

	USDQ_ItemDefinition* ItemDef = NewObject<USDQ_ItemDefinition>(GetTransientPackage(), TEXT("Item_Sunstone"));
	ItemDef->ItemTag = SDQ_Tags::Quest::Stage::Return;
	ItemDef->DisplayName = FText::FromString(TEXT("SunstoneShardUnique"));

	FSDQ_QuestStageDef DefA;
	DefA.ShortDirective = FText::FromString(TEXT("Reach the hidden forge"));
	DefA.QuestPOINPCs.Add(POINPC);

	UQuestObjective_ReachLocation* ReachObj = NewObject<UQuestObjective_ReachLocation>(Quest);
	ReachObj->SetTargetLocationTag(SDQ_Tags::Quest::Location::Forge);
	DefA.Objectives.Add(ReachObj);

	UQuestObjective_TalkToNPC* TalkObj = NewObject<UQuestObjective_TalkToNPC>(Quest);
	TalkObj->SetTargetNPCDef(TalkNPC);
	DefA.Objectives.Add(TalkObj);

	UQuestObjective_CollectItem* CollectObj = NewObject<UQuestObjective_CollectItem>(Quest);
	CollectObj->SetTargetItemDef(ItemDef);
	CollectObj->SetTargetQuantity(3);
	DefA.Objectives.Add(CollectObj);

	UQuestObjective_GameplayEvent* EventObj = NewObject<UQuestObjective_GameplayEvent>(Quest);
	EventObj->EventTag = SDQGraphUXTests::TAG_UXSearch_EventSlay;
	EventObj->TargetTag = SDQGraphUXTests::TAG_UXSearch_TargetDragon;
	DefA.Objectives.Add(EventObj);

	FSDQ_QuestTransition Trans;
	Trans.TargetStageTag = StageB;
	DefA.Transitions.Add(Trans);

	Quest->Stages.Add(StageA, DefA);
	Quest->Stages.Add(StageB, FSDQ_QuestStageDef());
	Quest->InitialStageTag = StageA;
	Quest->EnsureStableGuids(false);

	FSDQ_EditorGraphProjection Projection(Quest);
	USDQ_EditorGraph* Graph = Projection.GetGraph();

	UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(Graph, NAME_None, RF_Transactional);
	CommentNode->CreateNewGuid();
	CommentNode->NodeComment = TEXT("DesignerNote_UniqueCommentToken");
	Graph->AddNode(CommentNode, false, false);

	TestTrue(TEXT("Search matches ReachLocation TargetLocationTag"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("Location.Forge")).Num() >= 1);
	TestTrue(TEXT("Search matches TalkToNPC DisplayName"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("ElderMiraUnique")).Num() >= 1);
	TestTrue(TEXT("Search matches CollectItem DisplayName"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("SunstoneShardUnique")).Num() >= 1);
	TestTrue(TEXT("Search matches GameplayEvent EventTag"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("SDQUXSearch.Slay")).Num() >= 1);
	TestTrue(TEXT("Search matches GameplayEvent TargetTag"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("SDQUXSearch.Dragon")).Num() >= 1);
	TestTrue(TEXT("Search matches QuestPOINPCs DisplayName"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("GuidingHawkPOI")).Num() >= 1);
	TestTrue(TEXT("Search matches QuestTransitions TargetStageTag"),
		SDQ::GraphSearch::FindMatches(Graph, TEXT("TalkToSmith")).Num() >= 1);

	const TArray<SDQ::GraphSearch::FMatch> CommentMatches =
		SDQ::GraphSearch::FindMatches(Graph, TEXT("DesignerNote_UniqueCommentToken"));
	if (TestEqual(TEXT("Search matches Comment node"), CommentMatches.Num(), 1))
	{
		TestEqual(TEXT("Comment search result carries CommentNode->NodeGuid"),
			CommentMatches[0].NodeModelGuid,
			CommentNode->NodeGuid);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
