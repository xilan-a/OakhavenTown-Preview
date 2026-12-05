// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "ConnectionDrawingPolicy.h"

class UEdGraph;
class UEdGraphPin;

/**
 * Colours SDQ wires by pin sub-category (Next / Option / Transition / Timeout).
 * A "Next" wire leaving a non-auto-skip node with dialogue options is drawn faint (runtime ignores Next when options exist).
 * Conversely, "Option" wires leaving an auto-skip node are drawn faint (runtime ignores options when bAutoSkip is true).
 */
class FSDQ_ConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
	FSDQ_ConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, FSlateWindowElementList& InDrawElements, UEdGraph* InGraphObj);

	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params) override;

private:
	static bool OwnerHasDialogueOptions(const UEdGraphPin* OutputPin);
	static bool OwnerIsAutoSkipDialogue(const UEdGraphPin* OutputPin);
};
