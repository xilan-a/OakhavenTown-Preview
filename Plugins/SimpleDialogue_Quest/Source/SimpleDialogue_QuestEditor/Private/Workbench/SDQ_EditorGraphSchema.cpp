#include "Workbench/SDQ_EditorGraphSchema.h"

#include "Workbench/SDQ_EditorGraph.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Workbench/Graph/SDQ_ConnectionDrawingPolicy.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "Framework/Commands/GenericCommands.h"
#include "GraphEditor.h"
#include "GraphEditorActions.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SDQ_EditorGraphSchema)

#define LOCTEXT_NAMESPACE "SDQEditorGraphSchema"

const FName USDQ_EditorGraphSchema::PC_Transition(TEXT("SDQTransition"));
const FName USDQ_EditorGraphSchema::PSC_Next(TEXT("SDQNext"));
const FName USDQ_EditorGraphSchema::PSC_Option(TEXT("SDQOption"));
const FName USDQ_EditorGraphSchema::PSC_Transition(TEXT("SDQTransition"));
const FName USDQ_EditorGraphSchema::PSC_Timeout(TEXT("SDQTimeout"));

void USDQ_EditorGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	const USDQ_EditorGraph* Graph = Cast<USDQ_EditorGraph>(ContextMenuBuilder.CurrentGraph);
	if (!Graph) return;

	const bool bDialogue = Graph->GraphKind == ESDQ_EditorGraphKind::Dialogue;
	const FText Label = bDialogue ? SDQ_ED_LOC("Menu_AddDialogueNode", "Add Dialogue Node") : SDQ_ED_LOC("Menu_AddQuestStage", "Add Quest Stage");
	const FText Tooltip = bDialogue
		? SDQ_ED_TIP("Menu_AddDialogueNode", "Adds a dialogue node to the authoring graph.")
		: SDQ_ED_TIP("Menu_AddQuestStage", "Adds a quest stage to the authoring graph. Stage tags are automatically generated.");

	TSharedPtr<FEdGraphSchemaAction_NewNode> Action = MakeShared<FEdGraphSchemaAction_NewNode>(SDQ_ED_LOC("Menu_NarrativeCat", "Narrative"), Label, Tooltip, 0);
	USDQ_EditorGraphNode* NodeTemplate = NewObject<USDQ_EditorGraphNode>(ContextMenuBuilder.OwnerOfTemporaries);
	NodeTemplate->InitializeNewNode(Graph->GraphKind);
	Action->NodeTemplate = NodeTemplate;
	ContextMenuBuilder.AddAction(Action);

	// 添加注释框动作至上下文菜单
	TSharedPtr<FSDQ_SchemaAction_AddComment> CommentAction = MakeShared<FSDQ_SchemaAction_AddComment>();
	ContextMenuBuilder.AddAction(CommentAction);
}

void USDQ_EditorGraphSchema::GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	if (!Context || !Context->Node) return;

	USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(const_cast<UEdGraphNode*>(Context->Node.Get()));
	if (!Node) return;

	FToolMenuSection& SDQSection = Menu->AddSection(TEXT("SDQWorkflow"), SDQ_ED_LOC("Menu_WorkflowCat", "Workflow"));

	const FText DefaultEntryLabel = Node->GraphKind == ESDQ_EditorGraphKind::Dialogue
		? SDQ_ED_LOC("Menu_SetDefaultEntry", "Set as Default Entry")
		: SDQ_ED_LOC("Menu_SetInitialStage", "Set as Initial Stage");
	const FText DefaultEntryTooltip = Node->GraphKind == ESDQ_EditorGraphKind::Dialogue
		? SDQ_ED_TIP("Menu_SetDefaultEntry", "Marks this dialogue node as the root entry point.")
		: SDQ_ED_TIP("Menu_SetInitialStage", "Marks this quest stage as the initial active stage.");

	const TWeakObjectPtr<USDQ_EditorGraphNode> WeakNode(Node);
	SDQSection.AddMenuEntry(
		TEXT("SDQ_SetDefaultEntry"),
		DefaultEntryLabel,
		DefaultEntryTooltip,
		FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Play")),
		FUIAction(
			FExecuteAction::CreateUObject(Node, &USDQ_EditorGraphNode::SetAsDefaultEntry),
			FCanExecuteAction::CreateLambda([WeakNode]() { return WeakNode.IsValid() && !WeakNode->bDefaultEntry; })
		)
	);

	if (Node->GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		SDQSection.AddMenuEntry(
			TEXT("SDQ_AddOption"),
			SDQ_ED_LOC("Menu_AddOptionAction", "Add Option Pin"),
			SDQ_ED_TIP("Menu_AddOptionAction", "Adds a new choice option and output pin to this dialogue node."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.PlusCircle")),
			FUIAction(FExecuteAction::CreateUObject(Node, &USDQ_EditorGraphNode::AddDialogueOption))
		);
	}
	else
	{
		SDQSection.AddMenuEntry(
			TEXT("SDQ_AddTransition"),
			SDQ_ED_LOC("Menu_AddTransitionAction", "Add Transition Pin"),
			SDQ_ED_TIP("Menu_AddTransitionAction", "Adds a new transition branch and output pin to this quest stage."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.PlusCircle")),
			FUIAction(FExecuteAction::CreateUObject(Node, &USDQ_EditorGraphNode::AddQuestTransition))
		);
	}

	if (Context->Pin)
	{
		const UEdGraphPin* ClickedPin = Context->Pin;
		if (ClickedPin && ClickedPin->Direction == EGPD_Output && ClickedPin->PinName != USDQ_EditorGraphNode::NextPinName && ClickedPin->PinName != USDQ_EditorGraphNode::TimeoutPinName)
		{
			const FName ClickedPinName = ClickedPin->PinName;
			const FText RemoveLabel = Node->GraphKind == ESDQ_EditorGraphKind::Dialogue
				? SDQ_ED_LOC("Menu_RemoveOptionPin", "Remove Option Pin")
				: SDQ_ED_LOC("Menu_RemoveTransitionPin", "Remove Transition Pin");

			SDQSection.AddMenuEntry(
				TEXT("SDQ_RemovePin"),
				RemoveLabel,
				SDQ_ED_TIP("Menu_RemovePin", "Removes this dynamic output pin and its associated branch/option."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("Icons.Delete")),
				FUIAction(FExecuteAction::CreateUObject(Node, &USDQ_EditorGraphNode::RemovePinByName, ClickedPinName))
			);
		}
	}

	FToolMenuSection& Section = Menu->AddSection(TEXT("SDQNodeActions"), LOCTEXT("NodeActions", "Node Actions"));
	Section.AddMenuEntry(FGraphEditorCommands::Get().BreakNodeLinks);
	Section.AddMenuEntry(FGenericCommands::Get().Cut);
	Section.AddMenuEntry(FGenericCommands::Get().Copy);
	Section.AddMenuEntry(FGenericCommands::Get().Duplicate);
	Section.AddMenuEntry(FGenericCommands::Get().Delete);

	// Alignment commands are handled by the graph editor itself (needs 2+ selected nodes).
	FToolMenuSection& AlignSection = Menu->AddSection(TEXT("SDQAlignment"), LOCTEXT("AlignmentHeader", "Alignment"));
	AlignSection.AddSubMenu(
		TEXT("SDQAlign"),
		LOCTEXT("AlignMenu", "Align"),
		LOCTEXT("AlignMenuTooltip", "Align the selected nodes."),
		FNewToolMenuDelegate::CreateLambda([](UToolMenu* AlignMenu)
		{
			FToolMenuSection& InSection = AlignMenu->AddSection(TEXT("SDQAlignSection"), LOCTEXT("AlignSectionHeader", "Align"));
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesTop);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesMiddle);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesBottom);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesLeft);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesCenter);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().AlignNodesRight);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().DistributeNodesHorizontally);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().DistributeNodesVertically);
			InSection.AddMenuEntry(FGraphEditorCommands::Get().StraightenConnections);
		}));
}

const FPinConnectionResponse USDQ_EditorGraphSchema::CanCreateConnection(const UEdGraphPin* PinA, const UEdGraphPin* PinB) const
{
	if (!PinA || !PinB || PinA->GetOwningNode() == PinB->GetOwningNode()) return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("SameNode", "A node cannot connect to itself."));

	if (PinA->Direction == PinB->Direction || PinA->PinType.PinCategory != PC_Transition || PinB->PinType.PinCategory != PC_Transition) return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("WrongDirection", "Connect an output transition to a node input."));

	const UEdGraphPin* OutputPin = PinA->Direction == EGPD_Output ? PinA : PinB;
	if (!OutputPin->LinkedTo.IsEmpty())
	{
		return FPinConnectionResponse(
			OutputPin == PinA ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			LOCTEXT("ReplaceConnection", "Replace the existing transition target."));
	}

	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, FText::GetEmpty());
}

bool USDQ_EditorGraphSchema::ShouldHidePinDefaultValue(UEdGraphPin* Pin) const
{
	return true;
}

FLinearColor USDQ_EditorGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	return FSDQ_EditorStyle::GetWireColor(PinType.PinSubCategory);
}

FConnectionDrawingPolicy* USDQ_EditorGraphSchema::CreateConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj) const
{
	return new FSDQ_ConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements, InGraphObj);
}

TSharedPtr<FEdGraphSchemaAction> USDQ_EditorGraphSchema::GetCreateCommentAction() const
{
	return MakeShared<FSDQ_SchemaAction_AddComment>();
}

UEdGraphNode* FSDQ_SchemaAction_AddComment::PerformAction(class UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode)
{
	if (!ParentGraph) return nullptr;

	const FScopedTransaction Transaction(LOCTEXT("AddCommentTransaction", "Add Comment"));
	ParentGraph->Modify();

	UEdGraphNode_Comment* const CommentTemplate = NewObject<UEdGraphNode_Comment>(GetTransientPackage(), NAME_None, RF_Transactional);
	FVector2f SpawnLocation = Location;
	FSlateRect Bounds;

	TSharedPtr<SGraphEditor> GraphEditorPtr = SGraphEditor::FindGraphEditorForGraph(ParentGraph);
	if (GraphEditorPtr.IsValid())
	{
		if (GraphEditorPtr->GetBoundsForSelectedNodes(Bounds, 45.0f))
		{
			CommentTemplate->SetBounds(Bounds);
			SpawnLocation.X = CommentTemplate->NodePosX;
			SpawnLocation.Y = CommentTemplate->NodePosY;
		}
		else
		{
			SpawnLocation = GraphEditorPtr->GetPasteLocation2f();
		}
	}

	UEdGraphNode* const NewNode = FEdGraphSchemaAction_NewNode::SpawnNodeFromTemplate<UEdGraphNode_Comment>(
		ParentGraph, CommentTemplate, SpawnLocation, bSelectNewNode);
	if (NewNode)
	{
		NewNode->SetFlags(RF_Transactional);
	}

	ParentGraph->NotifyGraphChanged();
	return NewNode;
}

#undef LOCTEXT_NAMESPACE
