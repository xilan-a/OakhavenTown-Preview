#pragma once

#include "CoreMinimal.h"
#include "EdGraphUtilities.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SGraphNode_SDQ.h"

class FSDQ_GraphNodeFactory : public FGraphPanelNodeFactory
{
public:
	virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* InNode) const override
	{
		USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(InNode);
		if (!SDQNode) return nullptr;
		return SNew(SGraphNode_SDQ, SDQNode);
	}
};
