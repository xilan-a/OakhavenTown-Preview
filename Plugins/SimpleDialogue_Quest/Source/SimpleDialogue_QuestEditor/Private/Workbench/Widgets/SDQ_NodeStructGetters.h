// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SGraphNode_SDQ.h"

/**
 * Array accessors for the instanced-struct lists on a node. Each returns a getter that re-resolves the array
 * (via a weak node + stable GUID) on every call, so widgets never hold a raw pointer into reallocatable arrays.
 */
namespace SDQStructGetters
{
	using FWeakNode = TWeakObjectPtr<USDQ_EditorGraphNode>;

	inline FSDQ_DialogueOption* FindOption(USDQ_EditorGraphNode* Node, const FGuid& OptionGuid)
	{
		if (!IsValid(Node) || !OptionGuid.IsValid()) return nullptr;
		return Node->DialogueOptions.FindByPredicate([&OptionGuid](const FSDQ_DialogueOption& Candidate) { return Candidate.OptionGuid == OptionGuid; });
	}

	inline int32 FindOptionIndex(const USDQ_EditorGraphNode* Node, const FGuid& OptionGuid)
	{
		if (!IsValid(Node) || !OptionGuid.IsValid()) return INDEX_NONE;
		return Node->DialogueOptions.IndexOfByPredicate([&OptionGuid](const FSDQ_DialogueOption& Candidate) { return Candidate.OptionGuid == OptionGuid; });
	}

	inline int32 FindTransitionIndex(const USDQ_EditorGraphNode* Node, const FGuid& TransitionGuid)
	{
		if (!IsValid(Node) || !TransitionGuid.IsValid()) return INDEX_NONE;
		return Node->QuestTransitions.IndexOfByPredicate([&TransitionGuid](const FSDQ_QuestTransition& Candidate) { return Candidate.TransitionGuid == TransitionGuid; });
	}

	inline FSDQ_StructArrayGetter DialogueEnterActions(FWeakNode Node)
	{
		return [Node]() -> TArray<FInstancedStruct>*
		{
			USDQ_EditorGraphNode* N = Node.Get();
			return N ? &N->DialogueOnEnterActions : nullptr;
		};
	}

	inline FSDQ_StructArrayGetter OptionShowConditions(FWeakNode Node, FGuid OptionGuid)
	{
		return [Node, OptionGuid]() -> TArray<FInstancedStruct>*
		{
			FSDQ_DialogueOption* Option = FindOption(Node.Get(), OptionGuid);
			return Option ? &Option->ShowConditions : nullptr;
		};
	}

	inline FSDQ_StructArrayGetter OptionEnableConditions(FWeakNode Node, FGuid OptionGuid)
	{
		return [Node, OptionGuid]() -> TArray<FInstancedStruct>*
		{
			FSDQ_DialogueOption* Option = FindOption(Node.Get(), OptionGuid);
			return Option ? &Option->EnableConditions : nullptr;
		};
	}

	inline FSDQ_StructArrayGetter OptionSelectActions(FWeakNode Node, FGuid OptionGuid)
	{
		return [Node, OptionGuid]() -> TArray<FInstancedStruct>*
		{
			FSDQ_DialogueOption* Option = FindOption(Node.Get(), OptionGuid);
			return Option ? &Option->OnSelectActions : nullptr;
		};
	}

	inline FSDQ_StructArrayGetter QuestEnterActions(FWeakNode Node)
	{
		return [Node]() -> TArray<FInstancedStruct>*
		{
			USDQ_EditorGraphNode* N = Node.Get();
			return N ? &N->QuestOnEnterActions : nullptr;
		};
	}

	inline FSDQ_StructArrayGetter QuestFailureConditions(FWeakNode Node)
	{
		return [Node]() -> TArray<FInstancedStruct>*
		{
			USDQ_EditorGraphNode* N = Node.Get();
			return N ? &N->QuestFailureConditions : nullptr;
		};
	}
}
