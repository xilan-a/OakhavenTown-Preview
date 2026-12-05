// Copyright @Xilan

#include "Workbench/Graph/SDQ_GraphAutoLayout.h"

namespace SDQ::GraphLayout
{
	namespace
	{
		struct FAnalysis
		{
			TArray<int32> Layer;
			TArray<int32> Preorder;
			TArray<TArray<int32>> ForwardOut;
			TArray<TArray<int32>> ForwardIn;
			int32 MaxLayer = 0;
		};

		FAnalysis Analyze(const TArray<FNodeInput>& Nodes, const TArray<FEdgeInput>& Edges)
		{
			const int32 Count = Nodes.Num();
			FAnalysis Result;
			Result.Layer.Init(0, Count);
			Result.Preorder.Init(INDEX_NONE, Count);
			Result.ForwardOut.SetNum(Count);
			Result.ForwardIn.SetNum(Count);
			if (Count == 0) return Result;

			TMap<FGuid, int32> IndexById;
			IndexById.Reserve(Count);
			for (int32 Index = 0; Index < Count; ++Index) IndexById.Add(Nodes[Index].Id, Index);

			// Adjacency in pin order (stable for equal pin order).
			TArray<FEdgeInput> SortedEdges = Edges;
			SortedEdges.StableSort([](const FEdgeInput& A, const FEdgeInput& B) { return A.FromPinOrder < B.FromPinOrder; });
			TArray<TArray<int32>> Out;
			Out.SetNum(Count);
			TArray<int32> InDegree;
			InDegree.Init(0, Count);
			for (const FEdgeInput& Edge : SortedEdges)
			{
				const int32* From = IndexById.Find(Edge.From);
				const int32* To = IndexById.Find(Edge.To);
				if (!From || !To || *From == *To) continue;
				if (!Out[*From].Contains(*To))
				{
					Out[*From].Add(*To);
					++InDegree[*To];
				}
			}

			// DFS root priority: explicit roots -> source nodes (InDegree == 0) -> remaining nodes (isolated cycles).
			TArray<int32> RootOrder;
			RootOrder.Reserve(Count);
			for (int32 Index = 0; Index < Count; ++Index) if (Nodes[Index].bIsRoot) RootOrder.Add(Index);
			for (int32 Index = 0; Index < Count; ++Index) if (!Nodes[Index].bIsRoot && InDegree[Index] == 0) RootOrder.Add(Index);
			for (int32 Index = 0; Index < Count; ++Index) if (!Nodes[Index].bIsRoot && InDegree[Index] > 0) RootOrder.Add(Index);

			TArray<uint8> State; // 0 = unvisited, 1 = on stack, 2 = done
			State.Init(0, Count);
			TArray<int32> PostOrder;
			PostOrder.Reserve(Count);
			int32 PreCounter = 0;

			// Explicit iterative stack DFS to avoid call-stack overflow on very deep dialogue/quest chains.
			struct FStackFrame
			{
				int32 Node = INDEX_NONE;
				int32 NextEdgeIndex = 0;
			};
			TArray<FStackFrame> Stack;
			Stack.Reserve(Count);

			for (const int32 Root : RootOrder)
			{
				if (State[Root] != 0) continue;
				State[Root] = 1;
				Result.Preorder[Root] = PreCounter++;
				Stack.Add({ Root, 0 });

				while (!Stack.IsEmpty())
				{
					FStackFrame& Frame = Stack.Last();
					const int32 Node = Frame.Node;
					if (Frame.NextEdgeIndex < Out[Node].Num())
					{
						const int32 Next = Out[Node][Frame.NextEdgeIndex++];
						if (State[Next] == 1) continue; // back edge: ignored for layering
						Result.ForwardOut[Node].Add(Next);
						Result.ForwardIn[Next].Add(Node);
						if (State[Next] == 0)
						{
							State[Next] = 1;
							Result.Preorder[Next] = PreCounter++;
							Stack.Add({ Next, 0 });
						}
					}
					else
					{
						State[Node] = 2;
						PostOrder.Add(Node);
						Stack.Pop(EAllowShrinking::No);
					}
				}
			}

			// Reverse post-order is a topological order of the forward-edge DAG.
			for (int32 Index = PostOrder.Num() - 1; Index >= 0; --Index)
			{
				const int32 Node = PostOrder[Index];
				for (const int32 Next : Result.ForwardOut[Node])
				{
					Result.Layer[Next] = FMath::Max(Result.Layer[Next], Result.Layer[Node] + 1);
				}
			}
			for (const int32 Layer : Result.Layer) Result.MaxLayer = FMath::Max(Result.MaxLayer, Layer);
			return Result;
		}
	}

	TMap<FGuid, int32> ComputeLayers(const TArray<FNodeInput>& Nodes, const TArray<FEdgeInput>& Edges)
	{
		const FAnalysis Analysis = Analyze(Nodes, Edges);
		TMap<FGuid, int32> Result;
		for (int32 Index = 0; Index < Nodes.Num(); ++Index) Result.Add(Nodes[Index].Id, Analysis.Layer[Index]);
		return Result;
	}

	TMap<FGuid, FVector2f> Compute(const TArray<FNodeInput>& Nodes, const TArray<FEdgeInput>& Edges, const FSettings& Settings)
	{
		TMap<FGuid, FVector2f> Result;
		const int32 Count = Nodes.Num();
		if (Count == 0) return Result;

		const FAnalysis Analysis = Analyze(Nodes, Edges);

		// Initial order inside every layer = DFS discovery order.
		TArray<TArray<int32>> Layers;
		Layers.SetNum(Analysis.MaxLayer + 1);
		for (int32 Index = 0; Index < Count; ++Index) Layers[Analysis.Layer[Index]].Add(Index);
		for (TArray<int32>& LayerNodes : Layers)
		{
			LayerNodes.Sort([&Analysis](int32 A, int32 B) { return Analysis.Preorder[A] < Analysis.Preorder[B]; });
		}

		// Normalized vertical positions (Slot + 0.5) / LayerSize prevent bias when adjacent layers have different counts.
		TArray<float> Position;
		Position.Init(0.0f, Count);
		auto RefreshLayerPositions = [&Position](const TArray<int32>& LayerNodes)
		{
			const float LayerSize = static_cast<float>(FMath::Max(1, LayerNodes.Num()));
			for (int32 Slot = 0; Slot < LayerNodes.Num(); ++Slot)
			{
				Position[LayerNodes[Slot]] = (static_cast<float>(Slot) + 0.5f) / LayerSize;
			}
		};
		for (const TArray<int32>& LayerNodes : Layers) RefreshLayerPositions(LayerNodes);

		// Barycenter sweeps (down using predecessors, up using successors) with O(LayerSize) local position refresh.
		auto SortLayer = [&](TArray<int32>& LayerNodes, const TArray<TArray<int32>>& Neighbours)
		{
			TArray<TPair<float, int32>> Keyed;
			Keyed.Reserve(LayerNodes.Num());
			for (const int32 Node : LayerNodes)
			{
				float Key = Position[Node];
				if (!Neighbours[Node].IsEmpty())
				{
					float Sum = 0.0f;
					for (const int32 Other : Neighbours[Node]) Sum += Position[Other];
					Key = Sum / static_cast<float>(Neighbours[Node].Num());
				}
				Keyed.Emplace(Key, Node);
			}
			Keyed.StableSort([&Position](const TPair<float, int32>& A, const TPair<float, int32>& B)
			{
				return A.Key != B.Key ? A.Key < B.Key : Position[A.Value] < Position[B.Value];
			});
			for (int32 Slot = 0; Slot < Keyed.Num(); ++Slot) LayerNodes[Slot] = Keyed[Slot].Value;
		};
		for (int32 Sweep = 0; Sweep < 2; ++Sweep)
		{
			for (int32 Layer = 1; Layer <= Analysis.MaxLayer; ++Layer)
			{
				SortLayer(Layers[Layer], Analysis.ForwardIn);
				RefreshLayerPositions(Layers[Layer]);
			}
			for (int32 Layer = Analysis.MaxLayer - 1; Layer >= 0; --Layer)
			{
				SortLayer(Layers[Layer], Analysis.ForwardOut);
				RefreshLayerPositions(Layers[Layer]);
			}
		}

		// Coordinates.
		TArray<float> LayerWidth, LayerHeight;
		LayerWidth.Init(0.0f, Layers.Num());
		LayerHeight.Init(0.0f, Layers.Num());
		float MaxHeight = 0.0f;
		for (int32 Layer = 0; Layer < Layers.Num(); ++Layer)
		{
			for (int32 Slot = 0; Slot < Layers[Layer].Num(); ++Slot)
			{
				const FVector2f& Size = Nodes[Layers[Layer][Slot]].Size;
				LayerWidth[Layer] = FMath::Max(LayerWidth[Layer], Size.X);
				LayerHeight[Layer] += Size.Y + (Slot > 0 ? Settings.NodeGap : 0.0f);
			}
			MaxHeight = FMath::Max(MaxHeight, LayerHeight[Layer]);
		}

		float X = 0.0f;
		for (int32 Layer = 0; Layer < Layers.Num(); ++Layer)
		{
			float Y = (MaxHeight - LayerHeight[Layer]) * 0.5f;
			for (const int32 Node : Layers[Layer])
			{
				Result.Add(Nodes[Node].Id, FVector2f(X, Y));
				Y += Nodes[Node].Size.Y + Settings.NodeGap;
			}
			X += LayerWidth[Layer] + Settings.LayerGap;
		}
		return Result;
	}
}
