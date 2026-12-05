// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"

/**
 * Pure (Slate-free) layered auto-layout for SDQ graphs.
 *
 * Layers follow the longest forward path from the root(s); back edges (cycles, e.g. "return to the previous question")
 * are ignored for layering. Inside a layer nodes are ordered by DFS discovery (which follows pin order) and refined with
 * barycenter sweeps to reduce wire crossings. Output positions are node top-left corners, flow runs left -> right.
 */
namespace SDQ::GraphLayout
{
	struct FNodeInput
	{
		FGuid Id;
		FVector2f Size = FVector2f(420.0f, 260.0f);
		/** Entry / initial node: DFS starts here so it ends up in the first layer. */
		bool bIsRoot = false;
	};

	struct FEdgeInput
	{
		FGuid From;
		FGuid To;
		/** Order of the source pin on its node; keeps option order stable top-to-bottom. */
		int32 FromPinOrder = 0;
	};

	struct FSettings
	{
		float LayerGap = 140.0f;
		float NodeGap = 48.0f;
	};

	/** Layer index (0 = first column) for every input node. */
	TMap<FGuid, int32> ComputeLayers(const TArray<FNodeInput>& Nodes, const TArray<FEdgeInput>& Edges);

	/** Top-left position for every input node, anchored so the first layer starts at X = 0 and the tallest layer starts at Y = 0. */
	TMap<FGuid, FVector2f> Compute(const TArray<FNodeInput>& Nodes, const TArray<FEdgeInput>& Edges, const FSettings& Settings = FSettings());
}
