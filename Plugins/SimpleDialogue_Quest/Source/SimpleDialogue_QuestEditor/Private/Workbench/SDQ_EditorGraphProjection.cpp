#include "Workbench/SDQ_EditorGraphProjection.h"
#include "Utils/SDQ_TagEditorUtilities.h"

#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SDQ_EditorGraphSchema.h"
#include "Localization/SDQ_EditorLoc.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Data/SDQ_QuestAsset.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphNode_Comment.h"
#include "GameplayTagsManager.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/DataValidation.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Types/SDQ_Tags.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "SDQEditorProjection"

namespace SDQEditorProjection
{
	USDQ_EditorGraphNode* GetLinkedTarget(const UEdGraphPin* OutputPin)
	{
		if (!OutputPin || OutputPin->LinkedTo.IsEmpty()) return nullptr;
		return Cast<USDQ_EditorGraphNode>(OutputPin->LinkedTo[0]->GetOwningNode());
	}

	void LinkPins(UEdGraphPin* OutputPin, USDQ_EditorGraphNode* TargetNode)
	{
		if (!OutputPin || !TargetNode) return;
		if (UEdGraphPin* InputPin = TargetNode->GetInputPin())
		{
			OutputPin->MakeLinkTo(InputPin);
		}
	}

	/** All SDQ nodes directly reachable through the node's output pins. */
	void CollectLinkedTargets(const USDQ_EditorGraphNode* Node, TArray<USDQ_EditorGraphNode*>& OutTargets)
	{
		if (!Node) return;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (!Pin || Pin->Direction != EGPD_Output) continue;
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (!Linked) continue;
				if (USDQ_EditorGraphNode* Target = Cast<USDQ_EditorGraphNode>(Linked->GetOwningNode())) OutTargets.AddUnique(Target);
			}
		}
	}

	TSet<const USDQ_EditorGraphNode*> CollectReachable(const TArray<USDQ_EditorGraphNode*>& Roots)
	{
		TSet<const USDQ_EditorGraphNode*> Reachable;
		TArray<USDQ_EditorGraphNode*> Pending = Roots;
		while (!Pending.IsEmpty())
		{
			USDQ_EditorGraphNode* Node = Pending.Pop();
			if (!Node || Reachable.Contains(Node)) continue;
			Reachable.Add(Node);
			CollectLinkedTargets(Node, Pending);
		}
		return Reachable;
	}

	bool HasLinkedOutput(const UEdGraphPin* Pin)
	{
		return Pin && !Pin->LinkedTo.IsEmpty();
	}

	bool ValidateRuntimeCandidate(const UObject* Candidate, TArray<FSDQ_GraphValidationIssue>& OutIssues)
	{
		auto AddError = [&OutIssues](const FText& Msg)
		{
			FSDQ_GraphValidationIssue Issue;
			Issue.Severity = EMessageSeverity::Error;
			Issue.Message = Msg;
			OutIssues.Add(MoveTemp(Issue));
		};

		if (!Candidate)
		{
			AddError(LOCTEXT("MissingRuntimeCandidate", "Runtime validation failed: the candidate asset is missing."));
			return false;
		}

		FDataValidationContext Context;
		const EDataValidationResult Result = Candidate->IsDataValid(Context);
		if (Result != EDataValidationResult::Invalid && Context.GetNumErrors() == 0) return true;

		TArray<FText> Warnings;
		TArray<FText> Errors;
		Context.SplitIssues(Warnings, Errors);
		for (const FText& Err : Errors) AddError(Err);
		if (Errors.IsEmpty())
		{
			AddError(LOCTEXT("RuntimeCandidateInvalid", "Runtime validation failed: IsDataValid reported an invalid candidate asset."));
		}
		return false;
	}
}

FSDQ_EditorGraphProjection::FSDQ_EditorGraphProjection(UObject* InAsset)
	: Asset(InAsset)
	, Graph(NewObject<USDQ_EditorGraph>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional))
{
	check(InAsset);
	Graph->Schema = USDQ_EditorGraphSchema::StaticClass();
	Graph->SourceAsset = InAsset;

	if (InAsset->IsA<USDQ_DialogueAsset>())
	{
		Graph->GraphKind = ESDQ_EditorGraphKind::Dialogue;
		BuildDialogueProjection();
		BuildDialogueLinks();
	}
	else
	{
		check(InAsset->IsA<USDQ_QuestAsset>());
		Graph->GraphKind = ESDQ_EditorGraphKind::Quest;
		BuildQuestProjection();
		BuildQuestLinks();
	}
}

USDQ_EditorGraph* FSDQ_EditorGraphProjection::GetGraph() const
{
	return Graph.Get();
}

UObject* FSDQ_EditorGraphProjection::GetAsset() const
{
	return Asset.Get();
}

void FSDQ_EditorGraphProjection::SyncInitialStateFromAsset()
{
	InitialModelGuids.Reset();
	InitialDialogueNodeIDs.Reset();
	InitialQuestStageTags.Reset();

	if (const USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get()))
	{
		for (const TPair<FName, FSDQ_DialogueNode>& Pair : Dialogue->GraphNodes)
		{
			InitialDialogueNodeIDs.Add(Pair.Key);
			const FGuid StableGuid = Dialogue->ResolveNodeGuid(Pair.Key);
			if (StableGuid.IsValid()) InitialModelGuids.Add(StableGuid);
		}
	}
	else if (const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get()))
	{
		for (const TPair<FGameplayTag, FSDQ_QuestStageDef>& Pair : Quest->Stages)
		{
			InitialQuestStageTags.Add(Pair.Key);
			const FGuid StableGuid = Quest->ResolveStageGuid(Pair.Key);
			if (StableGuid.IsValid()) InitialModelGuids.Add(StableGuid);
		}
	}
}

bool FSDQ_EditorGraphProjection::ApplyToAsset(TArray<FText>& OutErrors)
{
	TArray<FSDQ_GraphValidationIssue> Issues;
	const bool bSuccess = ApplyToAsset(Issues);
	for (const FSDQ_GraphValidationIssue& Issue : Issues) OutErrors.Add(Issue.Message);
	return bSuccess;
}

bool FSDQ_EditorGraphProjection::ApplyToAsset(TArray<FSDQ_GraphValidationIssue>& OutIssues)
{
	if (!Asset.IsValid() || !Graph.IsValid())
	{
		FSDQ_GraphValidationIssue Issue;
		Issue.Severity = EMessageSeverity::Error;
		Issue.Message = LOCTEXT("MissingAssetApply", "Projection error: the edited asset or graph is no longer valid.");
		OutIssues.Add(MoveTemp(Issue));
		return false;
	}

	const TArray<USDQ_EditorGraphNode*> Nodes = GetModelNodes();
	if (USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get()))
	{
		if (!ValidateProjection(OutIssues)) return false;

		const FGuid OriginalDialogueGuid = Dialogue->DialogueGuid;
		const FName OriginalStartNodeID = Dialogue->StartNodeID;
		const TArray<FName> OriginalRandomStartNodeIDs = Dialogue->RandomStartNodeIDs;
		const TArray<FSDQ_DialogueEntryPoint> OriginalConditionalStartNodes = Dialogue->ConditionalStartNodes;
		const TMap<FName, FSDQ_DialogueNode> OriginalGraphNodes = Dialogue->GraphNodes;
		auto RestoreOriginalDialogue = [&]()
		{
			Dialogue->DialogueGuid = OriginalDialogueGuid;
			Dialogue->StartNodeID = OriginalStartNodeID;
			Dialogue->RandomStartNodeIDs = OriginalRandomStartNodeIDs;
			Dialogue->ConditionalStartNodes = OriginalConditionalStartNodes;
			Dialogue->GraphNodes = OriginalGraphNodes;
		};

		TSet<FName> CurrentOriginalIDs;
		TMap<FName, USDQ_EditorGraphNode*> NodesByOriginalID;
		TMap<FName, USDQ_EditorGraphNode*> NodesByCurrentID;
		TMap<FGuid, USDQ_EditorGraphNode*> NodesByGuid;
		for (USDQ_EditorGraphNode* Node : Nodes)
		{
			if (!Node->GetOriginalDialogueNodeID().IsNone())
			{
				CurrentOriginalIDs.Add(Node->GetOriginalDialogueNodeID());
				NodesByOriginalID.Add(Node->GetOriginalDialogueNodeID(), Node);
			}
			NodesByCurrentID.Add(Node->DialogueNodeID, Node);
			NodesByGuid.Add(Node->ModelGuid, Node);
		}

		for (const FName InitialID : InitialDialogueNodeIDs)
		{
			if (!CurrentOriginalIDs.Contains(InitialID))
			{
				Dialogue->GraphNodes.Remove(InitialID);
			}
		}
		for (const USDQ_EditorGraphNode* Node : Nodes)
		{
			const FName OriginalID = Node->GetOriginalDialogueNodeID();
			if (!OriginalID.IsNone() && OriginalID != Node->DialogueNodeID)
			{
				Dialogue->GraphNodes.Remove(OriginalID);
			}
		}

		auto FindNodeForReference = [&NodesByGuid, &NodesByOriginalID, &NodesByCurrentID](const FGuid& Guid, FName LegacyID)
		{
			if (USDQ_EditorGraphNode* const* ByGuid = NodesByGuid.Find(Guid)) return *ByGuid;
			if (USDQ_EditorGraphNode* const* ByOriginal = NodesByOriginalID.Find(LegacyID)) return *ByOriginal;
			if (USDQ_EditorGraphNode* const* ByCurrent = NodesByCurrentID.Find(LegacyID)) return *ByCurrent;
			return static_cast<USDQ_EditorGraphNode*>(nullptr);
		};

		for (USDQ_EditorGraphNode* Node : Nodes)
		{
			FSDQ_DialogueNode Data = Node->BuildDialogueNode();
			if (USDQ_EditorGraphNode* Target = SDQEditorProjection::GetLinkedTarget(Node->GetNextPin()))
			{
				Data.NextNodeGuid = Target->ModelGuid;
				Data.NextNodeID = Target->DialogueNodeID;
			}
			else
			{
				Data.NextNodeGuid.Invalidate();
				Data.NextNodeID = NAME_None;
			}

			for (FSDQ_DialogueOption& Option : Data.Options)
			{
				USDQ_EditorGraphNode* Target = SDQEditorProjection::GetLinkedTarget(Node->FindOptionPin(Option.OptionGuid));
				if (Target)
				{
					Option.NextNodeGuid = Target->ModelGuid;
					Option.NextNodeID = Target->DialogueNodeID;
				}
				else
				{
					Option.NextNodeGuid.Invalidate();
					Option.NextNodeID = NAME_None;
				}
			}

			Dialogue->GraphNodes.FindOrAdd(Node->DialogueNodeID) = Data;
		}

		if (USDQ_EditorGraphNode* const* DefaultEntry = Nodes.FindByPredicate([](const USDQ_EditorGraphNode* Node)
		{
			return Node && Node->bDefaultEntry;
		}))
		{
			Dialogue->StartNodeID = (*DefaultEntry)->DialogueNodeID;
		}
		else if (Dialogue->bRandomizeStartNode)
		{
			Dialogue->StartNodeID = NAME_None;
		}

		auto RemapLegacyID = [&FindNodeForReference, this](FName& LegacyID)
		{
			if (USDQ_EditorGraphNode* Target = FindNodeForReference(FGuid(), LegacyID))
			{
				LegacyID = Target->DialogueNodeID;
			}
			else if (InitialDialogueNodeIDs.Contains(LegacyID))
			{
				LegacyID = NAME_None;
			}
		};

		RemapLegacyID(Dialogue->StartNodeID);
		for (int32 Index = Dialogue->RandomStartNodeIDs.Num() - 1; Index >= 0; --Index)
		{
			FName& StartID = Dialogue->RandomStartNodeIDs[Index];
			RemapLegacyID(StartID);
			if (StartID.IsNone())
			{
				Dialogue->RandomStartNodeIDs.RemoveAt(Index);
			}
		}

		for (FSDQ_DialogueEntryPoint& Entry : Dialogue->ConditionalStartNodes)
		{
			if (USDQ_EditorGraphNode* Target = FindNodeForReference(Entry.StartNodeGuid, Entry.StartNodeID))
			{
				Entry.StartNodeGuid = Target->ModelGuid;
				Entry.StartNodeID = Target->DialogueNodeID;
			}
			else if (InitialModelGuids.Contains(Entry.StartNodeGuid) || InitialDialogueNodeIDs.Contains(Entry.StartNodeID))
			{
				Entry.StartNodeGuid.Invalidate();
				Entry.StartNodeID = NAME_None;
			}
		}

		Dialogue->EnsureStableGuids(false);
		if (!SDQEditorProjection::ValidateRuntimeCandidate(Dialogue, OutIssues))
		{
			RestoreOriginalDialogue();
			return false;
		}

		const FGuid CandidateDialogueGuid = Dialogue->DialogueGuid;
		const FName CandidateStartNodeID = Dialogue->StartNodeID;
		const TArray<FName> CandidateRandomStartNodeIDs = Dialogue->RandomStartNodeIDs;
		const TArray<FSDQ_DialogueEntryPoint> CandidateConditionalStartNodes = Dialogue->ConditionalStartNodes;
		const TMap<FName, FSDQ_DialogueNode> CandidateGraphNodes = Dialogue->GraphNodes;
		RestoreOriginalDialogue();

		Dialogue->Modify();
		Dialogue->DialogueGuid = CandidateDialogueGuid;
		Dialogue->StartNodeID = CandidateStartNodeID;
		Dialogue->RandomStartNodeIDs = CandidateRandomStartNodeIDs;
		Dialogue->ConditionalStartNodes = CandidateConditionalStartNodes;
		Dialogue->GraphNodes = CandidateGraphNodes;
#if WITH_EDITORONLY_DATA
		TArray<FSDQ_GraphCommentData> SavedComments;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node))
			{
				FSDQ_GraphCommentData CommentData;
				CommentData.CommentText = CommentNode->NodeComment;
				CommentData.NodePosX = CommentNode->NodePosX;
				CommentData.NodePosY = CommentNode->NodePosY;
				CommentData.NodeWidth = CommentNode->NodeWidth;
				CommentData.NodeHeight = CommentNode->NodeHeight;
				CommentData.CommentColor = CommentNode->CommentColor;
				CommentData.FontSize = CommentNode->FontSize;
				SavedComments.Add(CommentData);
			}
		}
		Dialogue->EditorComments = SavedComments;
#endif
		Dialogue->PostEditChange();
		Dialogue->MarkPackageDirty();

		InitialDialogueNodeIDs.Reset();
		InitialModelGuids.Reset();
		for (USDQ_EditorGraphNode* Node : Nodes)
		{
			if (const FSDQ_DialogueNode* SavedData = Dialogue->GraphNodes.Find(Node->DialogueNodeID))
			{
				Node->AcceptSavedDialogueNode(Node->DialogueNodeID, *SavedData);
			}
			InitialDialogueNodeIDs.Add(Node->DialogueNodeID);
			InitialModelGuids.Add(Node->ModelGuid);
		}
		return true;
	}

	USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get());
	if (!Quest)
	{
		FSDQ_GraphValidationIssue Issue;
		Issue.Severity = EMessageSeverity::Error;
		Issue.Message = LOCTEXT("UnsupportedAssetType", "Projection error: the edited asset is neither a Dialogue nor a Quest asset.");
		OutIssues.Add(MoveTemp(Issue));
		return false;
	}

	// Capture full rollback snapshot BEFORE AutoAssignQuestStageTags mutates QuestIdentifier / QuestTag / InitialStage* / node tags.
	const FGuid OriginalQuestGuid = Quest->QuestGuid;
	const FName OriginalQuestIdentifier = Quest->QuestIdentifier;
	const FGameplayTag OriginalQuestTag = Quest->QuestTag;
	const FGameplayTag OriginalInitialStageTag = Quest->InitialStageTag;
	const FGuid OriginalInitialStageGuid = Quest->InitialStageGuid;
	const TArray<FSDQ_QuestTransition> OriginalGlobalTransitions = Quest->GlobalTransitions;
	const TMap<FGameplayTag, FSDQ_QuestStageDef> OriginalStages = Quest->Stages;
	TMap<USDQ_EditorGraphNode*, TPair<FGameplayTag, bool>> OriginalNodeStates;
	OriginalNodeStates.Reserve(Nodes.Num());
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (Node) OriginalNodeStates.Add(Node, TPair<FGameplayTag, bool>(Node->QuestStageTag, Node->bDefaultEntry));
	}

	auto RestoreOriginalQuest = [&](bool bRestoreNodes)
	{
		Quest->QuestGuid = OriginalQuestGuid;
		Quest->QuestIdentifier = OriginalQuestIdentifier;
		Quest->QuestTag = OriginalQuestTag;
		Quest->InitialStageTag = OriginalInitialStageTag;
		Quest->InitialStageGuid = OriginalInitialStageGuid;
		Quest->GlobalTransitions = OriginalGlobalTransitions;
		Quest->Stages = OriginalStages;
		if (bRestoreNodes)
		{
			for (const TPair<USDQ_EditorGraphNode*, TPair<FGameplayTag, bool>>& Pair : OriginalNodeStates)
			{
				if (Pair.Key)
				{
					Pair.Key->QuestStageTag = Pair.Value.Key;
					Pair.Key->bDefaultEntry = Pair.Value.Value;
				}
			}
		}
	};

	AutoAssignQuestStageTags();

	if (!ValidateProjection(OutIssues))
	{
		RestoreOriginalQuest(true);
		return false;
	}

	TSet<FGameplayTag> CurrentOriginalTags;
	TMap<FGameplayTag, USDQ_EditorGraphNode*> NodesByOriginalTag;
	TMap<FGameplayTag, USDQ_EditorGraphNode*> NodesByCurrentTag;
	TMap<FGuid, USDQ_EditorGraphNode*> NodesByGuid;
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (Node->GetOriginalQuestStageTag().IsValid())
		{
			CurrentOriginalTags.Add(Node->GetOriginalQuestStageTag());
			NodesByOriginalTag.Add(Node->GetOriginalQuestStageTag(), Node);
		}
		NodesByCurrentTag.Add(Node->QuestStageTag, Node);
		NodesByGuid.Add(Node->ModelGuid, Node);
	}

	for (const FGameplayTag& InitialTag : InitialQuestStageTags)
	{
		if (!CurrentOriginalTags.Contains(InitialTag))
		{
			Quest->Stages.Remove(InitialTag);
		}
	}
	for (const USDQ_EditorGraphNode* Node : Nodes)
	{
		const FGameplayTag OriginalTag = Node->GetOriginalQuestStageTag();
		if (OriginalTag.IsValid() && OriginalTag != Node->QuestStageTag)
		{
			Quest->Stages.Remove(OriginalTag);
		}
	}

	auto FindStageForReference = [&NodesByGuid, &NodesByOriginalTag, &NodesByCurrentTag](const FGuid& Guid, const FGameplayTag& LegacyTag)
	{
		if (USDQ_EditorGraphNode* const* ByGuid = NodesByGuid.Find(Guid)) return *ByGuid;
		if (USDQ_EditorGraphNode* const* ByOriginal = NodesByOriginalTag.Find(LegacyTag)) return *ByOriginal;
		if (USDQ_EditorGraphNode* const* ByCurrent = NodesByCurrentTag.Find(LegacyTag)) return *ByCurrent;
		return static_cast<USDQ_EditorGraphNode*>(nullptr);
	};

	// Duplicate objectives into GetTransientPackage() during validation so failed validations never leave orphan UObjects inside Quest.
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		FSDQ_QuestStageDef Data = Node->BuildQuestStage();
		Data.Objectives.Reset(Node->QuestObjectives.Num());
		for (const USDQ_QuestObjective* Objective : Node->QuestObjectives)
		{
			if (!Objective) continue;
			if (USDQ_QuestObjective* ObjectiveCopy = DuplicateObject<USDQ_QuestObjective>(Objective, GetTransientPackage()))
			{
				ObjectiveCopy->SetFlags(RF_Transactional | RF_Transient);
				Data.Objectives.Add(ObjectiveCopy);
			}
		}
		for (FSDQ_QuestTransition& Transition : Data.Transitions)
		{
			USDQ_EditorGraphNode* Target = SDQEditorProjection::GetLinkedTarget(Node->FindTransitionPin(Transition.TransitionGuid));
			if (Target)
			{
				Transition.TargetStageGuid = Target->ModelGuid;
				Transition.TargetStageTag = Target->QuestStageTag;
			}
			else
			{
				Transition.TargetStageGuid.Invalidate();
				Transition.TargetStageTag = FGameplayTag();
			}
		}

		if (USDQ_EditorGraphNode* Target = SDQEditorProjection::GetLinkedTarget(Node->GetTimeoutPin()))
		{
			Data.TimeoutStageGuid = Target->ModelGuid;
			Data.TimeoutStageTag = Target->QuestStageTag;
		}
		else
		{
			Data.TimeoutStageGuid.Invalidate();
			Data.TimeoutStageTag = FGameplayTag();
		}

		Quest->Stages.FindOrAdd(Node->QuestStageTag) = Data;
	}

	if (USDQ_EditorGraphNode* const* InitialStage = Nodes.FindByPredicate([](const USDQ_EditorGraphNode* Node)
	{
		return Node && Node->bDefaultEntry;
	}))
	{
		Quest->InitialStageGuid = (*InitialStage)->ModelGuid;
		Quest->InitialStageTag = (*InitialStage)->QuestStageTag;
	}

	if (USDQ_EditorGraphNode* InitialStage = FindStageForReference(Quest->InitialStageGuid, Quest->InitialStageTag))
	{
		Quest->InitialStageGuid = InitialStage->ModelGuid;
		Quest->InitialStageTag = InitialStage->QuestStageTag;
	}
	else if (InitialModelGuids.Contains(Quest->InitialStageGuid) || InitialQuestStageTags.Contains(Quest->InitialStageTag))
	{
		Quest->InitialStageGuid.Invalidate();
		Quest->InitialStageTag = FGameplayTag();
	}

	for (FSDQ_QuestTransition& Transition : Quest->GlobalTransitions)
	{
		if (USDQ_EditorGraphNode* Target = FindStageForReference(Transition.TargetStageGuid, Transition.TargetStageTag))
		{
			Transition.TargetStageGuid = Target->ModelGuid;
			Transition.TargetStageTag = Target->QuestStageTag;
		}
		else if (InitialModelGuids.Contains(Transition.TargetStageGuid) || InitialQuestStageTags.Contains(Transition.TargetStageTag))
		{
			Transition.TargetStageGuid.Invalidate();
			Transition.TargetStageTag = FGameplayTag();
		}
	}

	Quest->EnsureStableGuids(false);
	if (!SDQEditorProjection::ValidateRuntimeCandidate(Quest, OutIssues))
	{
		RestoreOriginalQuest(true);
		return false;
	}

	const FGuid CandidateQuestGuid = Quest->QuestGuid;
	const FName CandidateQuestIdentifier = Quest->QuestIdentifier;
	const FGameplayTag CandidateQuestTag = Quest->QuestTag;
	const FGameplayTag CandidateInitialStageTag = Quest->InitialStageTag;
	const FGuid CandidateInitialStageGuid = Quest->InitialStageGuid;
	const TArray<FSDQ_QuestTransition> CandidateGlobalTransitions = Quest->GlobalTransitions;
	TMap<FGameplayTag, FSDQ_QuestStageDef> CandidateStages = Quest->Stages;
	TMap<USDQ_EditorGraphNode*, TPair<FGameplayTag, bool>> CandidateNodeStates;
	CandidateNodeStates.Reserve(Nodes.Num());
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (Node) CandidateNodeStates.Add(Node, TPair<FGameplayTag, bool>(Node->QuestStageTag, Node->bDefaultEntry));
	}
	RestoreOriginalQuest(true);

	Quest->Modify();
	for (const TPair<USDQ_EditorGraphNode*, TPair<FGameplayTag, bool>>& Pair : CandidateNodeStates)
	{
		USDQ_EditorGraphNode* Node = Pair.Key;
		if (!Node) continue;
		if (Node->QuestStageTag != Pair.Value.Key || Node->bDefaultEntry != Pair.Value.Value)
		{
			Node->Modify();
			Node->QuestStageTag = Pair.Value.Key;
			Node->bDefaultEntry = Pair.Value.Value;
		}
	}

	// Validation succeeded: migrate validated transient objectives into Quest Outer atomically with collision-free unique names.
	for (TPair<FGameplayTag, FSDQ_QuestStageDef>& StagePair : CandidateStages)
	{
		for (TObjectPtr<USDQ_QuestObjective>& ObjPtr : StagePair.Value.Objectives)
		{
			USDQ_QuestObjective* Obj = ObjPtr.Get();
			if (!Obj) continue;
			Obj->ClearFlags(RF_Transient);
			Obj->SetFlags(RF_Transactional);
			if (Obj->GetOuter() != Quest)
			{
				const FName UniqueObjName = MakeUniqueObjectName(Quest, Obj->GetClass());
				if (!Obj->Rename(*UniqueObjName.ToString(), Quest, REN_DontCreateRedirectors | REN_NonTransactional))
				{
					if (USDQ_QuestObjective* FallbackCopy = DuplicateObject<USDQ_QuestObjective>(Obj, Quest))
					{
						FallbackCopy->ClearFlags(RF_Transient);
						FallbackCopy->SetFlags(RF_Transactional);
						ObjPtr = FallbackCopy;
					}
				}
			}
		}
	}

	Quest->QuestGuid = CandidateQuestGuid;
	Quest->QuestIdentifier = CandidateQuestIdentifier;
	Quest->QuestTag = CandidateQuestTag;
	Quest->InitialStageTag = CandidateInitialStageTag;
	Quest->InitialStageGuid = CandidateInitialStageGuid;
	Quest->GlobalTransitions = CandidateGlobalTransitions;
	Quest->Stages = MoveTemp(CandidateStages);
#if WITH_EDITORONLY_DATA
	TArray<FSDQ_GraphCommentData> SavedComments;
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(Node))
		{
			FSDQ_GraphCommentData CommentData;
			CommentData.CommentText = CommentNode->NodeComment;
			CommentData.NodePosX = CommentNode->NodePosX;
			CommentData.NodePosY = CommentNode->NodePosY;
			CommentData.NodeWidth = CommentNode->NodeWidth;
			CommentData.NodeHeight = CommentNode->NodeHeight;
			CommentData.CommentColor = CommentNode->CommentColor;
			CommentData.FontSize = CommentNode->FontSize;
			SavedComments.Add(CommentData);
		}
	}
	Quest->EditorComments = SavedComments;
#endif
	Quest->PostEditChange();
	Quest->MarkPackageDirty();

	InitialQuestStageTags.Reset();
	InitialModelGuids.Reset();
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (const FSDQ_QuestStageDef* SavedData = Quest->Stages.Find(Node->QuestStageTag))
		{
			Node->AcceptSavedQuestNode(Node->QuestStageTag, *SavedData);
		}
		InitialQuestStageTags.Add(Node->QuestStageTag);
		InitialModelGuids.Add(Node->ModelGuid);
	}

	FSDQ_TagEditorUtilities::SyncQuestAssetTags(Quest, false);
	return true;
}

TArray<FText> FSDQ_EditorGraphProjection::BuildValidationMessages() const
{
	TArray<FText> Messages;
	if (!Asset.IsValid())
	{
		Messages.Add(LOCTEXT("MissingAsset", "Error: the edited asset is no longer valid."));
		return Messages;
	}

	// Pure read-only validation: never call AutoAssignQuestStageTags or mutate asset/INI here.
	TArray<FText> ProjectionErrors;
	ValidateProjection(ProjectionErrors);
	Messages.Append(ProjectionErrors);

	FDataValidationContext Context;
	const EDataValidationResult Result = Asset->IsDataValid(Context);
	Messages.Add(FText::Format(
		LOCTEXT("ValidationResult", "Runtime IsDataValid result: {0} ({1} errors, {2} warnings)"),
		StaticEnum<EDataValidationResult>()->GetDisplayNameTextByValue(static_cast<int64>(Result)),
		FText::AsNumber(Context.GetNumErrors()),
		FText::AsNumber(Context.GetNumWarnings())));

	for (const FDataValidationContext::FIssue& Issue : Context.GetIssues())
	{
		const FText IssueText = !Issue.Message.IsEmpty()
			? Issue.Message
			: (Issue.TokenizedMessage.IsValid() ? Issue.TokenizedMessage->ToText() : LOCTEXT("UnknownIssue", "Unknown validation issue"));
		const FText Severity = Issue.Severity == EMessageSeverity::Error
			? LOCTEXT("ErrorSeverity", "Error")
			: (Issue.Severity == EMessageSeverity::Warning ? LOCTEXT("WarningSeverity", "Warning") : LOCTEXT("InfoSeverity", "Info"));
		Messages.Add(FText::Format(LOCTEXT("IssueLine", "[{0}] {1}"), Severity, IssueText));
	}

	if (Messages.Num() == 1)
	{
		Messages.Add(LOCTEXT("NoIssues", "No validation issues reported."));
	}
	return Messages;
}

TArray<FSDQ_GraphValidationIssue> FSDQ_EditorGraphProjection::BuildValidationIssues() const
{
	TArray<FSDQ_GraphValidationIssue> Issues;
	auto AddIssue = [&Issues](EMessageSeverity::Type Severity, const FText& Message, const USDQ_EditorGraphNode* Node = nullptr)
	{
		FSDQ_GraphValidationIssue Issue;
		Issue.Severity = Severity;
		Issue.Message = Message;
		Issue.NodeModelGuid = Node ? Node->ModelGuid : FGuid();
		Issues.Add(MoveTemp(Issue));
	};

	if (!Asset.IsValid())
	{
		AddIssue(EMessageSeverity::Error, LOCTEXT("MissingAsset", "Error: the edited asset is no longer valid."));
		return Issues;
	}

	// 1. Hard projection errors (pure read-only, bound to NodeModelGuid so nodes show error bubbles and panel jumps work).
	TArray<FSDQ_GraphValidationIssue> ProjectionIssues;
	ValidateProjection(ProjectionIssues);
	Issues.Append(MoveTemp(ProjectionIssues));

	// 2. Authoring lint (never blocks saving).
	const TArray<USDQ_EditorGraphNode*> Nodes = GetModelNodes();
	TArray<USDQ_EditorGraphNode*> Roots;
	for (USDQ_EditorGraphNode* Node : Nodes) if (Node->bDefaultEntry) Roots.Add(Node);

	if (const USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get()))
	{
		for (const FName StartID : Dialogue->RandomStartNodeIDs)
		{
			for (USDQ_EditorGraphNode* Node : Nodes) if (Node->DialogueNodeID == StartID) Roots.AddUnique(Node);
		}
		for (const FSDQ_DialogueEntryPoint& Entry : Dialogue->ConditionalStartNodes)
		{
			for (USDQ_EditorGraphNode* Node : Nodes)
			{
				if ((Entry.StartNodeGuid.IsValid() && Node->ModelGuid == Entry.StartNodeGuid) || (!Entry.StartNodeID.IsNone() && Node->DialogueNodeID == Entry.StartNodeID)) Roots.AddUnique(Node);
			}
		}

		const TSet<const USDQ_EditorGraphNode*> Reachable = SDQEditorProjection::CollectReachable(Roots);
		for (const USDQ_EditorGraphNode* Node : Nodes)
		{
			if (!Roots.IsEmpty() && !Reachable.Contains(Node))
			{
				AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_Unreachable", "Node '{0}' cannot be reached from any entry point."), FText::FromName(Node->DialogueNodeID)), Node);
			}
			if (!Node->bAutoSkip && Node->DialogueText.IsEmpty())
			{
				AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_EmptyText", "Node '{0}' has no dialogue text."), FText::FromName(Node->DialogueNodeID)), Node);
			}
			for (int32 OptionIndex = 0; OptionIndex < Node->DialogueOptions.Num(); ++OptionIndex)
			{
				const FSDQ_DialogueOption& Option = Node->DialogueOptions[OptionIndex];
				if (Option.OptionText.IsEmpty())
				{
					AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_EmptyOption", "Option #{1} of node '{0}' has no text."), FText::FromName(Node->DialogueNodeID), FText::AsNumber(OptionIndex + 1)), Node);
				}
				if (!SDQEditorProjection::HasLinkedOutput(Node->FindOptionPin(Option.OptionGuid)))
				{
					AddIssue(EMessageSeverity::Info, FText::Format(SDQ_ED_LOC("Lint_OptionUnlinked", "Option #{1} of node '{0}' is not linked: choosing it ends the dialogue."), FText::FromName(Node->DialogueNodeID), FText::AsNumber(OptionIndex + 1)), Node);
				}
			}
			const bool bHasUnconditionalOption = Algo::AnyOf(Node->DialogueOptions, [](const FSDQ_DialogueOption& Option)
			{
				return Option.ShowConditions.IsEmpty();
			});
			if (!Node->bAutoSkip && bHasUnconditionalOption && SDQEditorProjection::HasLinkedOutput(Node->GetNextPin()))
			{
				AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_NextIgnored", "Node '{0}' has an unconditional option, so its Next link is ignored at runtime."), FText::FromName(Node->DialogueNodeID)), Node);
			}
		}
	}
	else if (const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get()))
	{
		for (const FSDQ_QuestTransition& Global : Quest->GlobalTransitions)
		{
			for (USDQ_EditorGraphNode* Node : Nodes)
			{
				if ((Global.TargetStageGuid.IsValid() && Node->ModelGuid == Global.TargetStageGuid) || (Global.TargetStageTag.IsValid() && Node->QuestStageTag == Global.TargetStageTag)) Roots.AddUnique(Node);
			}
		}

		const TSet<const USDQ_EditorGraphNode*> Reachable = SDQEditorProjection::CollectReachable(Roots);
		for (const USDQ_EditorGraphNode* Node : Nodes)
		{
			const FText StageName = Node->QuestStageTag.IsValid() ? FText::FromName(Node->QuestStageTag.GetTagName()) : SDQ_ED_LOC("Sub_AutoStage", "(Auto-assigned Stage Tag)");
			if (!Roots.IsEmpty() && !Reachable.Contains(Node))
			{
				AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_StageUnreachable", "Stage '{0}' cannot be reached from the initial stage."), StageName), Node);
			}

			bool bAnyOutputLinked = SDQEditorProjection::HasLinkedOutput(Node->GetTimeoutPin());
			for (const FSDQ_QuestTransition& Transition : Node->QuestTransitions) bAnyOutputLinked |= SDQEditorProjection::HasLinkedOutput(Node->FindTransitionPin(Transition.TransitionGuid));
			const bool bTerminal = Node->QuestStateIfReached == ESDQ_QuestState::Succeeded || Node->QuestStateIfReached == ESDQ_QuestState::Failed;
			if (!bTerminal && !bAnyOutputLinked)
			{
				AddIssue(EMessageSeverity::Warning, FText::Format(SDQ_ED_LOC("Lint_DeadEnd", "Stage '{0}' is not a final stage but has no linked transition or timeout: the quest cannot progress."), StageName), Node);
			}
			if (Node->TimeLimit > 0.0f && !SDQEditorProjection::HasLinkedOutput(Node->GetTimeoutPin()))
			{
				AddIssue(EMessageSeverity::Info, FText::Format(SDQ_ED_LOC("Lint_TimeoutUnlinked", "Stage '{0}' has a time limit but no timeout link: running out of time fails the quest."), StageName), Node);
			}
		}
	}

	// 3. Runtime IsDataValid findings.
	FDataValidationContext Context;
	Asset->IsDataValid(Context);
	for (const FDataValidationContext::FIssue& Issue : Context.GetIssues())
	{
		const FText IssueText = !Issue.Message.IsEmpty()
			? Issue.Message
			: (Issue.TokenizedMessage.IsValid() ? Issue.TokenizedMessage->ToText() : LOCTEXT("UnknownIssue", "Unknown validation issue"));
		AddIssue(Issue.Severity, IssueText);
	}
	return Issues;
}
FText FSDQ_EditorGraphProjection::BuildValidationText() const
{
	FString Result;
	for (const FText& Message : BuildValidationMessages())
	{
		if (!Result.IsEmpty())
		{
			Result += LINE_TERMINATOR;
		}
		Result += Message.ToString();
	}
	return FText::FromString(MoveTemp(Result));
}

void FSDQ_EditorGraphProjection::BuildDialogueProjection()
{
	const USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get());
	if (!Dialogue || !Graph.IsValid()) return;

	TArray<FName> NodeIDs;
	Dialogue->GraphNodes.GenerateKeyArray(NodeIDs);
	NodeIDs.Sort([](FName Left, FName Right) { return Left.LexicalLess(Right); });

	const bool bAutoLayout = NodeIDs.Num() > 1 && Algo::AllOf(NodeIDs, [Dialogue](FName NodeID)
	{
		const FSDQ_DialogueNode& Node = Dialogue->GraphNodes.FindChecked(NodeID);
		return Node.NodePosX == 0 && Node.NodePosY == 0;
	});

	for (int32 Index = 0; Index < NodeIDs.Num(); ++Index)
	{
		const FName NodeID = NodeIDs[Index];
		const FSDQ_DialogueNode& Data = Dialogue->GraphNodes.FindChecked(NodeID);
		USDQ_EditorGraphNode* Node = NewObject<USDQ_EditorGraphNode>(Graph.Get(), NAME_None, RF_Transactional);
		Node->CreateNewGuid();
		Node->InitializeDialogueNode(NodeID, Data, Dialogue->ResolveNodeGuid(NodeID));
		Node->bDefaultEntry = Dialogue->StartNodeID == NodeID;
		if (bAutoLayout)
		{
			Node->NodePosX = (Index % 4) * 360;
			Node->NodePosY = (Index / 4) * 240;
		}
		Graph->AddNode(Node, false, false);
		Node->AllocateDefaultPins();
		InitialDialogueNodeIDs.Add(NodeID);
		InitialModelGuids.Add(Node->ModelGuid);
	}

#if WITH_EDITORONLY_DATA
	for (const FSDQ_GraphCommentData& CommentData : Dialogue->EditorComments)
	{
		UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(Graph.Get(), NAME_None, RF_Transactional);
		CommentNode->CreateNewGuid();
		CommentNode->NodeComment = CommentData.CommentText;
		CommentNode->NodePosX = CommentData.NodePosX;
		CommentNode->NodePosY = CommentData.NodePosY;
		CommentNode->NodeWidth = CommentData.NodeWidth;
		CommentNode->NodeHeight = CommentData.NodeHeight;
		CommentNode->CommentColor = CommentData.CommentColor;
		CommentNode->FontSize = CommentData.FontSize;
		Graph->AddNode(CommentNode, false, false);
	}
#endif
}

void FSDQ_EditorGraphProjection::AutoAssignQuestStageTags()
{
	USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get());
	if (!Quest || !Graph.IsValid() || Graph->GraphKind != ESDQ_EditorGraphKind::Quest) return;

	UGameplayTagsManager& TagManager = UGameplayTagsManager::Get();
	const FString MainRootStr = SDQ_Tags::Quest::MainRoot.GetTag().ToString();
	const FString SideRootStr = SDQ_Tags::Quest::SideRoot.GetTag().ToString();
	const FString LineStr = (Quest->QuestLineType == ESDQ_QuestLineType::Main) ? MainRootStr : SideRootStr;
	const FGameplayTag DefaultCompleteTag = SDQ_Tags::Quest::Stage::Complete.GetTag();
	const FGameplayTag DefaultFailedTag = SDQ_Tags::Quest::Stage::Failed.GetTag();
	const FString DefaultCompleteStr = DefaultCompleteTag.ToString();
	const FString DefaultFailedStr = DefaultFailedTag.ToString();

	FString QuestTagStr;
	if (!Quest->QuestIdentifier.IsNone())
	{
		const FString TrimmedId = Quest->QuestIdentifier.ToString().TrimStartAndEnd();
		if (!TrimmedId.IsEmpty()) QuestTagStr = FString::Printf(TEXT("%s.%s"), *LineStr, *TrimmedId);
	}
	else if (Quest->QuestTag.IsValid())
	{
		QuestTagStr = Quest->QuestTag.ToString();
	}
	else
	{
		FString AutoName = Quest->GetName();
		if (AutoName.StartsWith(TEXT("QA_"))) AutoName = AutoName.Mid(3);
		else if (AutoName.StartsWith(TEXT("Quest_"))) AutoName = AutoName.Mid(6);
		AutoName.TrimStartAndEndInline();
		if (!AutoName.IsEmpty())
		{
			Quest->QuestIdentifier = FName(*AutoName);
			QuestTagStr = FString::Printf(TEXT("%s.%s"), *LineStr, *AutoName);
		}
	}

	if (QuestTagStr.IsEmpty() || !TagManager.IsValidGameplayTagString(QuestTagStr)) return;

	if (!Quest->QuestTag.IsValid() || Quest->QuestTag.ToString() != QuestTagStr)
	{
		FGameplayTag ResolvedQuestTag = TagManager.RequestGameplayTag(FName(*QuestTagStr), false);
		if (!ResolvedQuestTag.IsValid())
		{
			FSDQ_TagEditorUtilities::RegisterTagsToProjectIni({ QuestTagStr });
			ResolvedQuestTag = TagManager.RequestGameplayTag(FName(*QuestTagStr), false);
		}
		if (ResolvedQuestTag.IsValid())
		{
			Quest->QuestTag = ResolvedQuestTag;
		}
	}

	const TArray<USDQ_EditorGraphNode*> Nodes = GetModelNodes();
	if (Nodes.IsEmpty()) return;

	const bool bHasDefaultEntry = Algo::AnyOf(Nodes, [](const USDQ_EditorGraphNode* N) { return N && N->bDefaultEntry; });
	if (!bHasDefaultEntry && Nodes.IsValidIndex(0))
	{
		Nodes[0]->bDefaultEntry = true;
	}

	const FString QuestPrefixDot = QuestTagStr + TEXT(".");
	const FString AutoNodePrefix = QuestTagStr + TEXT(".Node");
	const FString AutoEntryStr = QuestTagStr + TEXT(".Entry");
	const FString CompletePrefix = QuestTagStr + TEXT(".Complete");
	const FString FailedPrefix = QuestTagStr + TEXT(".Failed");

	// 1. Identify which nodes keep their existing valid tag vs need assignment/reassignment using a single canonical rule.
	TSet<FGameplayTag> UsedTags;
	TArray<USDQ_EditorGraphNode*> NodesNeedingTags;
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (!Node) continue;

		bool bNeedsReassignment = !Node->QuestStageTag.IsValid();
		if (!bNeedsReassignment)
		{
			const FString CurrentTagStr = Node->QuestStageTag.ToString();
			const bool bIsCompleteTag = Node->QuestStageTag == DefaultCompleteTag || CurrentTagStr.StartsWith(CompletePrefix);
			const bool bIsFailedTag = Node->QuestStageTag == DefaultFailedTag || CurrentTagStr.StartsWith(FailedPrefix);

			if (Node->QuestStateIfReached == ESDQ_QuestState::Succeeded)
			{
				bNeedsReassignment = !bIsCompleteTag;
			}
			else if (Node->QuestStateIfReached == ESDQ_QuestState::Failed)
			{
				bNeedsReassignment = !bIsFailedTag;
			}
			else
			{
				if (bIsCompleteTag || bIsFailedTag)
				{
					bNeedsReassignment = true;
				}
				else if (Node->StageIdentifier != Node->GetLoadedStageIdentifier())
				{
					bNeedsReassignment = true;
				}
				else if (CurrentTagStr.StartsWith(AutoNodePrefix))
				{
					if (!Node->StageIdentifier.IsNone() || Node->bDefaultEntry) bNeedsReassignment = true;
				}
				else if (CurrentTagStr == AutoEntryStr)
				{
					if (!Node->bDefaultEntry || !Node->StageIdentifier.IsNone()) bNeedsReassignment = true;
				}
				else if (CurrentTagStr.StartsWith(QuestPrefixDot))
				{
					// Direct child <QuestPrefix>.<Leaf>: keep in sync with the canonical desired tag string.
					const FString Remainder = CurrentTagStr.Mid(QuestPrefixDot.Len());
					if (!Remainder.Contains(TEXT(".")))
					{
						const FString DesiredStr = Node->ComputeDesiredStageTagString(QuestTagStr, 1, 1);
						if (!Node->StageIdentifier.IsNone() && CurrentTagStr != DesiredStr)
						{
							bNeedsReassignment = true;
						}
					}
				}
				else if (CurrentTagStr.StartsWith(MainRootStr + TEXT(".")) || CurrentTagStr.StartsWith(SideRootStr + TEXT(".")))
				{
					// QuestIdentifier or QuestLineType changed: stage tag still belongs to a previous quest prefix.
					bNeedsReassignment = true;
				}
			}
		}

		if (!bNeedsReassignment && !UsedTags.Contains(Node->QuestStageTag))
		{
			UsedTags.Add(Node->QuestStageTag);
		}
		else
		{
			NodesNeedingTags.Add(Node);
		}
	}

	if (NodesNeedingTags.IsEmpty())
	{
		for (USDQ_EditorGraphNode* Node : Nodes)
		{
			if (Node && Node->bDefaultEntry)
			{
				Quest->InitialStageTag = Node->QuestStageTag;
				Quest->InitialStageGuid = Node->ModelGuid;
			}
		}
		return;
	}

	// 2. Batch pre-register valid candidate tags in a single INI/tree refresh pass.
	TArray<FString> TagsToPreRegister;
	auto AddCandidateForRegistration = [&TagsToPreRegister, &TagManager](const FString& CandidateStr)
	{
		if (!CandidateStr.IsEmpty() && TagManager.IsValidGameplayTagString(CandidateStr))
		{
			TagsToPreRegister.AddUnique(CandidateStr);
		}
	};
	AddCandidateForRegistration(DefaultCompleteStr);
	AddCandidateForRegistration(DefaultFailedStr);
	AddCandidateForRegistration(AutoEntryStr);

	int32 IntermediateIndex = 1;
	int32 SucceededCount = 0;
	int32 FailedCount = 0;
	for (const USDQ_EditorGraphNode* Node : Nodes)
	{
		if (!Node) continue;
		if (Node->QuestStateIfReached == ESDQ_QuestState::Succeeded)
		{
			++SucceededCount;
			AddCandidateForRegistration(Node->ComputeDesiredStageTagString(QuestTagStr, 1, SucceededCount));
		}
		else if (Node->QuestStateIfReached == ESDQ_QuestState::Failed)
		{
			++FailedCount;
			AddCandidateForRegistration(Node->ComputeDesiredStageTagString(QuestTagStr, 1, FailedCount));
		}
		else if (!Node->StageIdentifier.IsNone() || Node->bDefaultEntry)
		{
			AddCandidateForRegistration(Node->ComputeDesiredStageTagString(QuestTagStr, 1, 1));
		}
		else
		{
			AddCandidateForRegistration(Node->ComputeDesiredStageTagString(QuestTagStr, IntermediateIndex++, 1));
		}
	}
	FSDQ_TagEditorUtilities::RegisterTagsToProjectIni(TagsToPreRegister);

	// 3. Assign unique valid tags with strict validity guards and bounded retry limits (no infinite loops).
	auto TryResolveOrRegisterTag = [&TagManager](const FString& TagStr) -> FGameplayTag
	{
		if (TagStr.IsEmpty() || !TagManager.IsValidGameplayTagString(TagStr)) return FGameplayTag();
		FGameplayTag Tag = TagManager.RequestGameplayTag(FName(*TagStr), false);
		if (!Tag.IsValid())
		{
			FSDQ_TagEditorUtilities::RegisterTagsToProjectIni({ TagStr });
			Tag = TagManager.RequestGameplayTag(FName(*TagStr), false);
		}
		return Tag;
	};

	constexpr int32 MaxAutoTagAttempts = 1024;
	IntermediateIndex = 1;
	SucceededCount = 0;
	FailedCount = 0;
	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (!Node) continue;

		if (!NodesNeedingTags.Contains(Node))
		{
			if (Node->QuestStateIfReached == ESDQ_QuestState::Succeeded) ++SucceededCount;
			else if (Node->QuestStateIfReached == ESDQ_QuestState::Failed) ++FailedCount;
			continue;
		}

		FGameplayTag AssignedTag;
		if (Node->QuestStateIfReached == ESDQ_QuestState::Succeeded)
		{
			++SucceededCount;
			int32 Suffix = SucceededCount;
			for (int32 Attempt = 0; Attempt < MaxAutoTagAttempts; ++Attempt)
			{
				const FString CandidateStr = Node->ComputeDesiredStageTagString(QuestTagStr, 1, Suffix++);
				const FGameplayTag Candidate = TryResolveOrRegisterTag(CandidateStr);
				if (!Candidate.IsValid()) break;
				if (!UsedTags.Contains(Candidate))
				{
					AssignedTag = Candidate;
					break;
				}
			}
		}
		else if (Node->QuestStateIfReached == ESDQ_QuestState::Failed)
		{
			++FailedCount;
			int32 Suffix = FailedCount;
			for (int32 Attempt = 0; Attempt < MaxAutoTagAttempts; ++Attempt)
			{
				const FString CandidateStr = Node->ComputeDesiredStageTagString(QuestTagStr, 1, Suffix++);
				const FGameplayTag Candidate = TryResolveOrRegisterTag(CandidateStr);
				if (!Candidate.IsValid()) break;
				if (!UsedTags.Contains(Candidate))
				{
					AssignedTag = Candidate;
					break;
				}
			}
		}
		else if (!Node->StageIdentifier.IsNone() || Node->bDefaultEntry)
		{
			const FString DesiredStr = Node->ComputeDesiredStageTagString(QuestTagStr, 1, 1);
			const FGameplayTag Candidate = TryResolveOrRegisterTag(DesiredStr);
			if (Candidate.IsValid() && !UsedTags.Contains(Candidate))
			{
				AssignedTag = Candidate;
			}
			else if (Candidate.IsValid())
			{
				// Explicit alias / entry collided with another node: keep Candidate so ValidateProjection reports the duplicate clearly.
				AssignedTag = Candidate;
			}
		}
		else
		{
			for (int32 Attempt = 0; Attempt < MaxAutoTagAttempts; ++Attempt)
			{
				const FString CandidateStr = Node->ComputeDesiredStageTagString(QuestTagStr, IntermediateIndex++, 1);
				const FGameplayTag Candidate = TryResolveOrRegisterTag(CandidateStr);
				if (!Candidate.IsValid()) break;
				if (!UsedTags.Contains(Candidate))
				{
					AssignedTag = Candidate;
					break;
				}
			}
		}

		Node->QuestStageTag = AssignedTag;
		if (Node->QuestStageTag.IsValid())
		{
			UsedTags.Add(Node->QuestStageTag);
		}
	}

	for (USDQ_EditorGraphNode* Node : Nodes)
	{
		if (Node && Node->bDefaultEntry)
		{
			Quest->InitialStageTag = Node->QuestStageTag;
			Quest->InitialStageGuid = Node->ModelGuid;
		}
	}
}

void FSDQ_EditorGraphProjection::BuildQuestProjection()
{
	const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get());
	if (!Quest || !Graph.IsValid()) return;

	TArray<FGameplayTag> StageTags;
	Quest->Stages.GenerateKeyArray(StageTags);
	StageTags.Sort([](const FGameplayTag& Left, const FGameplayTag& Right) { return Left.ToString() < Right.ToString(); });

	const bool bAutoLayout = StageTags.Num() > 1 && Algo::AllOf(StageTags, [Quest](const FGameplayTag& StageTag)
	{
		const FSDQ_QuestStageDef& Stage = Quest->Stages.FindChecked(StageTag);
		return Stage.NodePosX == 0 && Stage.NodePosY == 0;
	});

	for (int32 Index = 0; Index < StageTags.Num(); ++Index)
	{
		const FGameplayTag StageTag = StageTags[Index];
		const FSDQ_QuestStageDef& Data = Quest->Stages.FindChecked(StageTag);
		USDQ_EditorGraphNode* Node = NewObject<USDQ_EditorGraphNode>(Graph.Get(), NAME_None, RF_Transactional);
		Node->CreateNewGuid();
		Node->InitializeQuestNode(StageTag, Data, Quest->ResolveStageGuid(StageTag));
		Node->bDefaultEntry = Quest->InitialStageGuid.IsValid()
			? Quest->InitialStageGuid == Node->ModelGuid
			: Quest->InitialStageTag == StageTag;
		if (bAutoLayout)
		{
			Node->NodePosX = (Index % 4) * 360;
			Node->NodePosY = (Index / 4) * 240;
		}
		Graph->AddNode(Node, false, false);
		Node->AllocateDefaultPins();
		InitialQuestStageTags.Add(StageTag);
		InitialModelGuids.Add(Node->ModelGuid);
	}

#if WITH_EDITORONLY_DATA
	for (const FSDQ_GraphCommentData& CommentData : Quest->EditorComments)
	{
		UEdGraphNode_Comment* CommentNode = NewObject<UEdGraphNode_Comment>(Graph.Get(), NAME_None, RF_Transactional);
		CommentNode->CreateNewGuid();
		CommentNode->NodeComment = CommentData.CommentText;
		CommentNode->NodePosX = CommentData.NodePosX;
		CommentNode->NodePosY = CommentData.NodePosY;
		CommentNode->NodeWidth = CommentData.NodeWidth;
		CommentNode->NodeHeight = CommentData.NodeHeight;
		CommentNode->CommentColor = CommentData.CommentColor;
		CommentNode->FontSize = CommentData.FontSize;
		Graph->AddNode(CommentNode, false, false);
	}
#endif
}

void FSDQ_EditorGraphProjection::BuildDialogueLinks()
{
	const USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get());
	if (!Dialogue || !Graph.IsValid()) return;

	TMap<FGuid, USDQ_EditorGraphNode*> NodesByGuid;
	TMap<FName, USDQ_EditorGraphNode*> NodesByID;
	for (USDQ_EditorGraphNode* Node : GetModelNodes())
	{
		NodesByGuid.Add(Node->ModelGuid, Node);
		NodesByID.Add(Node->DialogueNodeID, Node);
	}

	auto FindTarget = [&NodesByGuid, &NodesByID](const FGuid& Guid, FName LegacyID)
	{
		if (USDQ_EditorGraphNode* const* ByGuid = NodesByGuid.Find(Guid)) return *ByGuid;
		if (USDQ_EditorGraphNode* const* ByID = NodesByID.Find(LegacyID)) return *ByID;
		return static_cast<USDQ_EditorGraphNode*>(nullptr);
	};

	for (USDQ_EditorGraphNode* Node : GetModelNodes())
	{
		const FSDQ_DialogueNode* DataPtr = Dialogue->GraphNodes.Find(Node->DialogueNodeID);
		if (!DataPtr) continue;
		const FSDQ_DialogueNode& Data = *DataPtr;
		SDQEditorProjection::LinkPins(Node->GetNextPin(), FindTarget(Data.NextNodeGuid, Data.NextNodeID));
		for (int32 OptionIndex = 0; OptionIndex < Data.Options.Num() && OptionIndex < Node->DialogueOptions.Num(); ++OptionIndex)
		{
			const FSDQ_DialogueOption& RuntimeOption = Data.Options[OptionIndex];
			const FSDQ_DialogueOption& EditorOption = Node->DialogueOptions[OptionIndex];
			SDQEditorProjection::LinkPins(Node->FindOptionPin(EditorOption.OptionGuid), FindTarget(RuntimeOption.NextNodeGuid, RuntimeOption.NextNodeID));
		}
	}
}

void FSDQ_EditorGraphProjection::BuildQuestLinks()
{
	const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Asset.Get());
	if (!Quest || !Graph.IsValid()) return;

	TMap<FGuid, USDQ_EditorGraphNode*> NodesByGuid;
	TMap<FGameplayTag, USDQ_EditorGraphNode*> NodesByTag;
	for (USDQ_EditorGraphNode* Node : GetModelNodes())
	{
		NodesByGuid.Add(Node->ModelGuid, Node);
		NodesByTag.Add(Node->QuestStageTag, Node);
	}

	auto FindTarget = [&NodesByGuid, &NodesByTag](const FGuid& Guid, const FGameplayTag& LegacyTag)
	{
		if (USDQ_EditorGraphNode* const* ByGuid = NodesByGuid.Find(Guid)) return *ByGuid;
		if (USDQ_EditorGraphNode* const* ByTag = NodesByTag.Find(LegacyTag)) return *ByTag;
		return static_cast<USDQ_EditorGraphNode*>(nullptr);
	};

	for (USDQ_EditorGraphNode* Node : GetModelNodes())
	{
		const FSDQ_QuestStageDef* DataPtr = Quest->Stages.Find(Node->QuestStageTag);
		if (!DataPtr) continue;
		const FSDQ_QuestStageDef& Data = *DataPtr;
		for (int32 TransitionIndex = 0; TransitionIndex < Data.Transitions.Num() && TransitionIndex < Node->QuestTransitions.Num(); ++TransitionIndex)
		{
			const FSDQ_QuestTransition& RuntimeTransition = Data.Transitions[TransitionIndex];
			const FSDQ_QuestTransition& EditorTransition = Node->QuestTransitions[TransitionIndex];
			SDQEditorProjection::LinkPins(Node->FindTransitionPin(EditorTransition.TransitionGuid), FindTarget(RuntimeTransition.TargetStageGuid, RuntimeTransition.TargetStageTag));
		}
		SDQEditorProjection::LinkPins(Node->GetTimeoutPin(), FindTarget(Data.TimeoutStageGuid, Data.TimeoutStageTag));
	}
}

bool FSDQ_EditorGraphProjection::ValidateProjection(TArray<FText>& OutErrors) const
{
	TArray<FSDQ_GraphValidationIssue> Issues;
	const bool bValid = ValidateProjection(Issues);
	for (const FSDQ_GraphValidationIssue& Issue : Issues) OutErrors.Add(Issue.Message);
	return bValid;
}

bool FSDQ_EditorGraphProjection::ValidateProjection(TArray<FSDQ_GraphValidationIssue>& OutIssues) const
{
	auto AddError = [&OutIssues](const FText& Message, const USDQ_EditorGraphNode* Node = nullptr)
	{
		FSDQ_GraphValidationIssue Issue;
		Issue.Severity = EMessageSeverity::Error;
		Issue.Message = Message;
		Issue.NodeModelGuid = Node ? Node->ModelGuid : FGuid();
		OutIssues.Add(MoveTemp(Issue));
	};

	if (!Asset.IsValid() || !Graph.IsValid())
	{
		AddError(LOCTEXT("MissingAssetProjection", "Projection error: the edited asset or graph is no longer valid."));
		return false;
	}

	const int32 InitialIssueCount = OutIssues.Num();
	TSet<FGuid> Guids;
	TSet<FName> DialogueIDs;
	TSet<FGameplayTag> QuestTags;
	TArray<const USDQ_EditorGraphNode*> DefaultEntryNodes;
	const TArray<USDQ_EditorGraphNode*> Nodes = GetModelNodes();
	if (Nodes.IsEmpty())
	{
		AddError(LOCTEXT("EmptyProjection", "Projection error: the graph must contain at least one node."));
	}

	for (const USDQ_EditorGraphNode* Node : Nodes)
	{
		if (!Node) continue;
		if (Node->GraphKind != Graph->GraphKind)
		{
			AddError(LOCTEXT("CrossGraphKindNode", "Projection error: node belongs to a different graph kind (Dialogue vs Quest) and cannot be projected."), Node);
			continue;
		}
		if (Node->bDefaultEntry) DefaultEntryNodes.Add(Node);
		if (!Node->ModelGuid.IsValid() || Guids.Contains(Node->ModelGuid))
		{
			AddError(LOCTEXT("DuplicateGuid", "Projection error: every node must have a unique valid GUID."), Node);
		}
		Guids.Add(Node->ModelGuid);

		if (Graph->GraphKind == ESDQ_EditorGraphKind::Dialogue)
		{
			if (Node->DialogueNodeID.IsNone() || DialogueIDs.Contains(Node->DialogueNodeID))
			{
				AddError(LOCTEXT("DuplicateDialogueID", "Projection error: every dialogue node must have a unique non-empty Node ID."), Node);
			}
			DialogueIDs.Add(Node->DialogueNodeID);

			TSet<FGuid> OptionGuids;
			for (const FSDQ_DialogueOption& Option : Node->DialogueOptions)
			{
				if (!Option.OptionGuid.IsValid() || OptionGuids.Contains(Option.OptionGuid))
				{
					AddError(FText::Format(
						LOCTEXT("DuplicateOptionGuid", "Projection error: dialogue node {0} has a missing or duplicate Option GUID."),
						FText::FromName(Node->DialogueNodeID)), Node);
				}
				OptionGuids.Add(Option.OptionGuid);
			}
		}
		else
		{
			if (!Node->QuestStageTag.IsValid())
			{
				AddError(LOCTEXT("InvalidQuestStageTag", "Projection error: quest stage has no valid GameplayTag (check Stage Identifier / Quest Identifier or INI write permissions)."), Node);
			}
			else if (QuestTags.Contains(Node->QuestStageTag))
			{
				AddError(FText::Format(
					LOCTEXT("DuplicateQuestTagFmt", "投影错误：阶段标签 [{0}] 重复。每个任务阶段必须具有唯一的 GameplayTag。"),
					FText::FromString(Node->QuestStageTag.ToString())), Node);
			}
			else
			{
				QuestTags.Add(Node->QuestStageTag);
			}

			TSet<FGuid> TransitionGuids;
			for (const FSDQ_QuestTransition& Transition : Node->QuestTransitions)
			{
				if (!Transition.TransitionGuid.IsValid() || TransitionGuids.Contains(Transition.TransitionGuid))
				{
					AddError(FText::Format(
						LOCTEXT("DuplicateTransitionGuid", "Projection error: quest stage {0} has a missing or duplicate Transition GUID."),
						FText::FromString(Node->QuestStageTag.ToString())), Node);
				}
				TransitionGuids.Add(Transition.TransitionGuid);
			}
		}
	}

	const USDQ_DialogueAsset* Dialogue = Cast<USDQ_DialogueAsset>(Asset.Get());
	const bool bRequiresDefaultEntry = Graph->GraphKind == ESDQ_EditorGraphKind::Quest ||
		(Dialogue && !Dialogue->bRandomizeStartNode);
	const int32 DefaultEntryCount = DefaultEntryNodes.Num();
	if (!Nodes.IsEmpty() && bRequiresDefaultEntry && DefaultEntryCount != 1)
	{
		if (DefaultEntryCount > 1)
		{
			for (const USDQ_EditorGraphNode* EntryNode : DefaultEntryNodes)
			{
				AddError(LOCTEXT("DefaultEntryCount", "Projection error: exactly one node must be marked as the default entry / initial stage."), EntryNode);
			}
		}
		else
		{
			AddError(LOCTEXT("DefaultEntryCount", "Projection error: exactly one node must be marked as the default entry / initial stage."));
		}
	}
	else if (!Nodes.IsEmpty() && !bRequiresDefaultEntry && DefaultEntryCount > 1)
	{
		for (const USDQ_EditorGraphNode* EntryNode : DefaultEntryNodes)
		{
			AddError(LOCTEXT("RandomDefaultEntryCount", "Projection error: a randomized dialogue may mark at most one fallback default entry."), EntryNode);
		}
	}
	return OutIssues.Num() == InitialIssueCount;
}

TArray<USDQ_EditorGraphNode*> FSDQ_EditorGraphProjection::GetModelNodes() const
{
	TArray<USDQ_EditorGraphNode*> Result;
	if (!Graph.IsValid()) return Result;

	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node))
		{
			Result.Add(SDQNode);
		}
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
