// Copyright @Xilan

#include "Workbench/Graph/SDQ_ConnectionDrawingPolicy.h"

#include "EdGraph/EdGraphPin.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SDQ_EditorGraphSchema.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

FSDQ_ConnectionDrawingPolicy::FSDQ_ConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj)
	: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
{
	(void)InGraphObj;
}

bool FSDQ_ConnectionDrawingPolicy::OwnerHasDialogueOptions(const UEdGraphPin* OutputPin)
{
	const USDQ_EditorGraphNode* Node = OutputPin ? Cast<USDQ_EditorGraphNode>(OutputPin->GetOwningNode()) : nullptr;
	return Node && Node->GraphKind == ESDQ_EditorGraphKind::Dialogue && !Node->DialogueOptions.IsEmpty() && !Node->bAutoSkip;
}

bool FSDQ_ConnectionDrawingPolicy::OwnerIsAutoSkipDialogue(const UEdGraphPin* OutputPin)
{
	const USDQ_EditorGraphNode* Node = OutputPin ? Cast<USDQ_EditorGraphNode>(OutputPin->GetOwningNode()) : nullptr;
	return Node && Node->GraphKind == ESDQ_EditorGraphKind::Dialogue && Node->bAutoSkip;
}

void FSDQ_ConnectionDrawingPolicy::DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params)
{
	// Keep the engine's hover de-emphasis / arrow defaults, then override colour + thickness.
	FConnectionDrawingPolicy::DetermineWiringStyle(OutputPin, InputPin, Params);
	if (!OutputPin) return;

	const FName SubCategory = OutputPin->PinType.PinSubCategory;
	Params.WireColor = FSDQ_EditorStyle::GetWireColor(SubCategory);
	Params.WireThickness = 2.0f;

	const bool bNextIgnored = SubCategory == USDQ_EditorGraphSchema::PSC_Next && OwnerHasDialogueOptions(OutputPin);
	const bool bOptionIgnored = SubCategory == USDQ_EditorGraphSchema::PSC_Option && OwnerIsAutoSkipDialogue(OutputPin);
	if (bNextIgnored || bOptionIgnored)
	{
		Params.WireColor.A = 0.25f;
		Params.WireThickness = 1.0f;
	}

	if (HoveredPins.Num() > 0) ApplyHoverDeemphasis(OutputPin, InputPin, Params.WireThickness, Params.WireColor);
}
