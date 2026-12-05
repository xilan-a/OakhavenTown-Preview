// Copyright @Xilan

#include "Workbench/Graph/SDQ_GraphSearch.h"

#include "EdGraphNode_Comment.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Modules/SDQ_QuestObjectives.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "Workbench/Graph/SDQ_StructSummaryUtils.h"
#include "Workbench/SDQ_EditorGraph.h"

namespace SDQ::GraphSearch
{
	namespace
	{
		FText MakeSnippet(const FString& Source, const FString& Query)
		{
			FString Flat = Source;
			Flat.ReplaceInline(TEXT("\r"), TEXT(""));
			Flat.ReplaceInline(TEXT("\n"), TEXT(" "));
			constexpr int32 MaxChars = 90;
			if (Flat.Len() <= MaxChars) return FText::FromString(Flat);

			// Keep the matched part visible.
			const int32 Hit = Flat.Find(Query, ESearchCase::IgnoreCase);
			const int32 Start = FMath::Clamp(Hit - 20, 0, FMath::Max(0, Flat.Len() - MaxChars));
			FString Cut = Flat.Mid(Start, MaxChars);
			if (Start > 0) Cut = TEXT("...") + Cut;
			if (Start + MaxChars < Flat.Len()) Cut += TEXT("...");
			return FText::FromString(Cut);
		}

		struct FCollector
		{
			FGuid NodeGuid;
			const FString& Query;
			TArray<FMatch>& Out;

			void Check(const FText& Field, const FString& Value) const
			{
				if (Value.IsEmpty() || !Value.Contains(Query, ESearchCase::IgnoreCase)) return;
				Out.Add({ NodeGuid, Field, MakeSnippet(Value, Query) });
			}

			void CheckNPC(const FText& NameField, const FText& TagField, const USDQ_NPCDefinition* NPCDef) const
			{
				if (!NPCDef) return;
				Check(NameField, NPCDef->DisplayName.IsEmpty() ? NPCDef->GetName() : NPCDef->DisplayName.ToString());
				if (NPCDef->NPCTag.IsValid()) Check(TagField, NPCDef->NPCTag.ToString());
			}

			void CheckStructs(const FText& Field, const TArray<FInstancedStruct>& Structs) const
			{
				for (const FInstancedStruct& Item : Structs) Check(Field, SDQ::StructSummary::GetStructDisplayName(Item).ToString());
			}
		};
	}

	FText DescribeNode(const USDQ_EditorGraphNode* Node)
	{
		if (!Node) return FText::GetEmpty();
		if (Node->GraphKind == ESDQ_EditorGraphKind::Dialogue) return FText::FromName(Node->DialogueNodeID);
		if (Node->QuestStageTag.IsValid()) return FText::FromName(Node->QuestStageTag.GetTagName());
		return Node->StageIdentifier.IsNone() ? SDQ_ED_LOC("Sub_AutoStage", "(Auto-assigned Stage Tag)") : FText::FromName(Node->StageIdentifier);
	}

	TArray<FMatch> FindMatches(const USDQ_EditorGraph* Graph, const FString& Query)
	{
		TArray<FMatch> Matches;
		const FString Trimmed = Query.TrimStartAndEnd();
		if (!Graph || Trimmed.IsEmpty()) return Matches;

		for (const UEdGraphNode* NodeObject : Graph->Nodes)
		{
			if (const UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(NodeObject))
			{
				const FCollector CommentCollect{ CommentNode->NodeGuid, Trimmed, Matches };
				CommentCollect.Check(SDQ_ED_LOC("Find_Comment", "Comment"), CommentNode->NodeComment);
				continue;
			}

			const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
			if (!Node) continue;
			const FCollector Collect{ Node->ModelGuid, Trimmed, Matches };

			if (Node->GraphKind == ESDQ_EditorGraphKind::Dialogue)
			{
				Collect.Check(SDQ_ED_LOC("Find_NodeID", "Node ID"), Node->DialogueNodeID.ToString());
				Collect.CheckNPC(SDQ_ED_LOC("Find_Speaker", "Speaker"), SDQ_ED_LOC("Find_SpeakerTag", "Speaker Tag"), Node->NPCDef);
				Collect.Check(SDQ_ED_LOC("Section_Speech", "Speech"), Node->DialogueText.ToString());
				Collect.CheckStructs(SDQ_ED_LOC("Section_EnterActions", "Enter Actions"), Node->DialogueOnEnterActions);
				for (int32 Index = 0; Index < Node->DialogueOptions.Num(); ++Index)
				{
					const FSDQ_DialogueOption& Option = Node->DialogueOptions[Index];
					const FText OptionField = FText::Format(SDQ_ED_LOC("Find_OptionFmt", "Option #{0}"), FText::AsNumber(Index + 1));
					Collect.Check(OptionField, Option.OptionText.ToString());
					Collect.Check(SDQ_ED_LOC("Label_LockedReason", "Locked reason"), Option.LockedReasonText.ToString());
					Collect.CheckStructs(SDQ_ED_LOC("Section_Conditions", "Show Conditions"), Option.ShowConditions);
					Collect.CheckStructs(SDQ_ED_LOC("Section_EnableConditions", "Enable Conditions"), Option.EnableConditions);
					Collect.CheckStructs(SDQ_ED_LOC("Section_SelectActions", "On Select"), Option.OnSelectActions);
				}
			}
			else
			{
				Collect.Check(SDQ_ED_LOC("Find_StageTag", "Stage Tag"), Node->QuestStageTag.IsValid() ? Node->QuestStageTag.ToString() : FString());
				Collect.Check(SDQ_ED_LOC("Find_StageIdentifier", "Stage Identifier"), Node->StageIdentifier.IsNone() ? FString() : Node->StageIdentifier.ToString());
				Collect.Check(SDQ_ED_LOC("Section_Directive", "Stage Directive"), Node->ShortDirective.ToString());
				Collect.Check(SDQ_ED_LOC("Find_Journal", "Journal Text"), Node->StageJournalAddendum.ToString());
				Collect.Check(SDQ_ED_LOC("Find_Journal", "Journal Text"), Node->StageCompletedJournalAddendum.ToString());
				Collect.CheckNPC(SDQ_ED_LOC("Find_Speaker", "Speaker"), SDQ_ED_LOC("Find_SpeakerTag", "Speaker Tag"), Node->StageTargetNPC);
				Collect.CheckStructs(SDQ_ED_LOC("Section_StageActions", "Stage Enter Actions"), Node->QuestOnEnterActions);
				Collect.CheckStructs(SDQ_ED_LOC("Section_StageFailure", "Failure Conditions"), Node->QuestFailureConditions);

				for (int32 ObjIndex = 0; ObjIndex < Node->QuestObjectives.Num(); ++ObjIndex)
				{
					const USDQ_QuestObjective* Objective = Node->QuestObjectives[ObjIndex];
					if (!Objective) continue;

					const FText ObjField = FText::Format(SDQ_ED_LOC("Find_ObjectiveFmt", "Objective #{0}"), FText::AsNumber(ObjIndex + 1));
					Collect.Check(ObjField, Objective->GetObjectiveDescription().ToString());
					Collect.Check(ObjField, Objective->GetClass()->GetDisplayNameText().ToString());

					if (const UQuestObjective_ReachLocation* ReachObj = Cast<UQuestObjective_ReachLocation>(Objective))
					{
						if (ReachObj->GetTargetLocationTag().IsValid()) Collect.Check(ObjField, ReachObj->GetTargetLocationTag().ToString());
					}
					else if (const UQuestObjective_TalkToNPC* TalkObj = Cast<UQuestObjective_TalkToNPC>(Objective))
					{
						Collect.CheckNPC(ObjField, ObjField, TalkObj->GetTargetNPCDef());
					}
					else if (const UQuestObjective_CollectItem* CollectObj = Cast<UQuestObjective_CollectItem>(Objective))
					{
						if (const UPrimaryDataAsset* ItemDef = CollectObj->GetTargetItemDef())
						{
							const FText ItemDisplay = SDQ::ItemAssetHelpers::ResolveItemDisplayName(ItemDef);
							Collect.Check(ObjField, !ItemDisplay.IsEmpty() ? ItemDisplay.ToString() : ItemDef->GetName());
						}
						if (CollectObj->GetResolvedTargetItemTag().IsValid()) Collect.Check(ObjField, CollectObj->GetResolvedTargetItemTag().ToString());
					}
					else if (const UQuestObjective_GameplayEvent* EventObj = Cast<UQuestObjective_GameplayEvent>(Objective))
					{
						if (EventObj->EventTag.IsValid()) Collect.Check(ObjField, EventObj->EventTag.ToString());
						if (EventObj->TargetTag.IsValid()) Collect.Check(ObjField, EventObj->TargetTag.ToString());
					}
				}

				for (int32 TransIndex = 0; TransIndex < Node->QuestTransitions.Num(); ++TransIndex)
				{
					const FSDQ_QuestTransition& Transition = Node->QuestTransitions[TransIndex];
					const FText TransField = FText::Format(SDQ_ED_LOC("Find_TransitionFmt", "Transition #{0}"), FText::AsNumber(TransIndex + 1));
					if (Transition.TargetStageTag.IsValid()) Collect.Check(TransField, Transition.TargetStageTag.ToString());
					Collect.CheckStructs(TransField, Transition.Conditions);
				}

				for (const USDQ_NPCDefinition* POINPC : Node->QuestPOINPCs)
				{
					Collect.CheckNPC(SDQ_ED_LOC("Find_POINPC", "POI NPC"), SDQ_ED_LOC("Find_POINPCTag", "POI NPC Tag"), POINPC);
				}
			}
		}
		return Matches;
	}
}
