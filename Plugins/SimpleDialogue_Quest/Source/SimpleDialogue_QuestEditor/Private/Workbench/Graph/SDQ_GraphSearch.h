// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"

class USDQ_EditorGraph;
class USDQ_EditorGraphNode;

namespace SDQ::GraphSearch
{
	struct FMatch
	{
		FGuid NodeModelGuid;
		/** Which field matched ("Dialogue Text", "Option #2", ...). */
		FText Field;
		FText Snippet;
	};

	/** Short label of a node for result lists: dialogue Node ID or quest stage tag / identifier. */
	FText DescribeNode(const USDQ_EditorGraphNode* Node);

	/** Case-insensitive search over node IDs, speakers, texts, options, directives, stage tags and action / condition summaries. */
	TArray<FMatch> FindMatches(const USDQ_EditorGraph* Graph, const FString& Query);
}
