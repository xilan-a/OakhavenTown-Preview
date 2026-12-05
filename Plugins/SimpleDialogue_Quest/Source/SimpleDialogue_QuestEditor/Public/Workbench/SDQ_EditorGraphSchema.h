#pragma once

#include "EdGraph/EdGraphSchema.h"

#include "SDQ_EditorGraphSchema.generated.h"

UCLASS()
class SIMPLEDIALOGUE_QUESTEDITOR_API USDQ_EditorGraphSchema final : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	static const FName PC_Transition;

	/** Pin sub-categories: drive wire colours / styles. Values must match FSDQ_EditorStyle::GetWireColor. */
	static const FName PSC_Next;
	static const FName PSC_Option;
	static const FName PSC_Transition;
	static const FName PSC_Timeout;

	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
	virtual void GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* PinA, const UEdGraphPin* PinB) const override;
	virtual bool ShouldHidePinDefaultValue(UEdGraphPin* Pin) const override;
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual class FConnectionDrawingPolicy* CreateConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const FSlateRect& InClippingRect, class FSlateWindowElementList& InDrawElements, class UEdGraph* InGraphObj) const override;
	virtual TSharedPtr<FEdGraphSchemaAction> GetCreateCommentAction() const override;
};

/** 在 SDQ 图表中创建注释框的上下文动作 */
struct SIMPLEDIALOGUE_QUESTEDITOR_API FSDQ_SchemaAction_AddComment : public FEdGraphSchemaAction
{
	FSDQ_SchemaAction_AddComment()
		: FEdGraphSchemaAction(FText(), NSLOCTEXT("SDQ_SchemaAction", "AddComment", "Add Comment..."), NSLOCTEXT("SDQ_SchemaAction", "AddComment_Tooltip", "Create a resizable comment box."), 0)
	{
	}

	FSDQ_SchemaAction_AddComment(FText InDescription, FText InToolTip)
		: FEdGraphSchemaAction(FText(), MoveTemp(InDescription), MoveTemp(InToolTip), 0)
	{
	}

	using FEdGraphSchemaAction::PerformAction;
	virtual UEdGraphNode* PerformAction(class UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode = true) override;
};
