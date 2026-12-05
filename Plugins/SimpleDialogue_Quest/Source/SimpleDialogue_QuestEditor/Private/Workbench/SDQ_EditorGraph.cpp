#include "Workbench/SDQ_EditorGraph.h"
#include "Data/SDQ_QuestAsset.h"
#include "GameplayTagsManager.h"
#include "Types/SDQ_Tags.h"
#include "Utils/SDQ_TagEditorUtilities.h"

#include "Workbench/SDQ_EditorGraphSchema.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "Localization/SDQ_EditorLoc.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "EdGraph/EdGraphPin.h"
#include "Modules/SDQ_QuestObjective.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectGlobals.h"
#include "Sound/SoundBase.h"
#include "Animation/AnimMontage.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SDQ_EditorGraph)

#define LOCTEXT_NAMESPACE "SDQEditorGraph"

const FName USDQ_EditorGraphNode::InputPinName(TEXT("Input"));
const FName USDQ_EditorGraphNode::NextPinName(TEXT("Next"));
const FName USDQ_EditorGraphNode::TimeoutPinName(TEXT("Timeout"));

void USDQ_EditorGraphNode::InitializeDialogueNode(FName InNodeID, const FSDQ_DialogueNode& InData, const FGuid& InStableGuid)
{
	GraphKind = ESDQ_EditorGraphKind::Dialogue;
	ModelGuid = InStableGuid.IsValid() ? InStableGuid : FGuid::NewGuid();
	DialogueNodeID = InNodeID;
	OriginalDialogueNodeID = InNodeID;
	DialogueSnapshot = InData;
	// 同步说话人资产定义
	NPCDef = InData.NPCActorDef;
	DialogueText = InData.DialogueText;
	VoiceSound = InData.VoiceSound;
	SpeakerMontage = InData.SpeakerMontage;
	EmotionTag = InData.EmotionTag;
	bAutoSkip = InData.bAutoSkip;
	DialogueOnEnterActions = InData.OnEnterActions;
	bMarkAssetAsPlayed = InData.bMarkAssetAsPlayed;
	DialogueOptions = InData.Options;
	NodePosX = InData.NodePosX;
	NodePosY = InData.NodePosY;
	bEditorCollapsed = InData.bEditorCollapsed;
	EnsureModelGuids();
}

void USDQ_EditorGraphNode::InitializeQuestNode(FGameplayTag InStageTag, const FSDQ_QuestStageDef& InData, const FGuid& InStableGuid)
{
	GraphKind = ESDQ_EditorGraphKind::Quest;
	ModelGuid = InStableGuid.IsValid() ? InStableGuid : FGuid::NewGuid();
	QuestStageTag = InStageTag;
	OriginalQuestStageTag = InStageTag;
	QuestSnapshot = InData;
	QuestSnapshot.Objectives.Reset();
	QuestStateIfReached = InData.QuestStateIfReachingThisStage;
	bAllowOutOfOrderSkipToStage = InData.bAllowOutOfOrderSkipToStage;
	ShortDirective = InData.ShortDirective;
	StageJournalAddendum = InData.StageJournalAddendum;
	StageCompletedJournalAddendum = InData.StageCompletedJournalAddendum;
	bReplaceStartTextWithCompletedText = InData.bReplaceStartTextWithCompletedText;
	QuestOnEnterActions = InData.OnEnterActions;
	QuestObjectives.Reset(InData.Objectives.Num());
	for (const USDQ_QuestObjective* Objective : InData.Objectives)
	{
		if (Objective)
		{
			if (USDQ_QuestObjective* ObjectiveCopy = DuplicateObject<USDQ_QuestObjective>(Objective, this))
			{
				ObjectiveCopy->SetFlags(RF_Transactional);
				QuestObjectives.Add(ObjectiveCopy);
			}
		}
	}
	QuestTransitions = InData.Transitions;
	QuestFailureConditions = InData.FailureConditions;
	TimeLimit = InData.TimeLimit;
	bQuestSearchArea = InData.bIsSearchArea;
	QuestPOILocations = InData.QuestPOILocations;
	StageTargetNPC = InData.StageTargetNPC;
	QuestPOINPCs = InData.QuestPOINPCs;
	NodePosX = InData.NodePosX;
	NodePosY = InData.NodePosY;
	bEditorCollapsed = InData.bEditorCollapsed;
	StageIdentifier = NAME_None;
	if (InStageTag.IsValid())
	{
		const FString TagStr = InStageTag.ToString();
		int32 LastDot = INDEX_NONE;
		if (TagStr.FindLastChar(TEXT('.'), LastDot) && LastDot != INDEX_NONE && LastDot + 1 < TagStr.Len())
		{
			const FString LastPart = TagStr.Mid(LastDot + 1);
			if (!LastPart.StartsWith(TEXT("Node")) && LastPart != TEXT("Entry") && !LastPart.StartsWith(TEXT("Complete")) && !LastPart.StartsWith(TEXT("Failed")))
			{
				StageIdentifier = FName(*LastPart);
			}
		}
	}
	LoadedStageIdentifier = StageIdentifier;
	EnsureModelGuids();
}

void USDQ_EditorGraphNode::InitializeNewNode(ESDQ_EditorGraphKind InGraphKind)
{
	GraphKind = InGraphKind;
	ModelGuid = FGuid::NewGuid();
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		DialogueOptions.Reset();
		FSDQ_DialogueOption DefaultOption;
		DefaultOption.OptionGuid = FGuid::NewGuid();
		DefaultOption.OptionText = LOCTEXT("DefaultOptionText", "Option 1");
		DialogueOptions.Add(DefaultOption);
	}
	else
	{
		QuestTransitions.Reset();
		FSDQ_QuestTransition DefaultTransition;
		DefaultTransition.TransitionGuid = FGuid::NewGuid();
		QuestTransitions.Add(DefaultTransition);
	}
	EnsureModelGuids();
}

FSDQ_DialogueNode USDQ_EditorGraphNode::BuildDialogueNode() const
{
	FSDQ_DialogueNode Result = DialogueSnapshot;
	Result.NodeGuid = ModelGuid;
	// 同步说话人资产定义
	Result.NPCActorDef = NPCDef;
	Result.DialogueText = DialogueText;
	Result.VoiceSound = VoiceSound;
	Result.SpeakerMontage = SpeakerMontage;
	Result.EmotionTag = EmotionTag;
	Result.bAutoSkip = bAutoSkip;
	Result.OnEnterActions = DialogueOnEnterActions;
	Result.bMarkAssetAsPlayed = bMarkAssetAsPlayed;
	Result.Options = DialogueOptions;
	Result.NodePosX = NodePosX;
	Result.NodePosY = NodePosY;
	Result.bEditorCollapsed = bEditorCollapsed;
	return Result;
}

FSDQ_QuestStageDef USDQ_EditorGraphNode::BuildQuestStage() const
{
	FSDQ_QuestStageDef Result = QuestSnapshot;
	Result.StageGuid = ModelGuid;
	Result.QuestStateIfReachingThisStage = QuestStateIfReached;
	Result.bAllowOutOfOrderSkipToStage = bAllowOutOfOrderSkipToStage;
	Result.ShortDirective = ShortDirective;
	Result.StageJournalAddendum = StageJournalAddendum;
	Result.StageCompletedJournalAddendum = StageCompletedJournalAddendum;
	Result.bReplaceStartTextWithCompletedText = bReplaceStartTextWithCompletedText;
	Result.OnEnterActions = QuestOnEnterActions;
	Result.Objectives = QuestObjectives;
	Result.Transitions = QuestTransitions;
	Result.FailureConditions = QuestFailureConditions;
	Result.TimeLimit = TimeLimit;
	Result.bIsSearchArea = bQuestSearchArea;
	Result.QuestPOILocations = QuestPOILocations;
	Result.StageTargetNPC = StageTargetNPC;
	Result.QuestPOINPCs = QuestPOINPCs;
	Result.NodePosX = NodePosX;
	Result.NodePosY = NodePosY;
	Result.bEditorCollapsed = bEditorCollapsed;
	return Result;
}

void USDQ_EditorGraphNode::AcceptSavedDialogueNode(FName InNodeID, const FSDQ_DialogueNode& InData)
{
	DialogueNodeID = InNodeID;
	OriginalDialogueNodeID = InNodeID;
	DialogueSnapshot = InData;
	// 同步说话人资产定义
	NPCDef = InData.NPCActorDef;
	DialogueText = InData.DialogueText;
	VoiceSound = InData.VoiceSound;
	SpeakerMontage = InData.SpeakerMontage;
	EmotionTag = InData.EmotionTag;
	bAutoSkip = InData.bAutoSkip;
	bMarkAssetAsPlayed = InData.bMarkAssetAsPlayed;
	DialogueOnEnterActions = InData.OnEnterActions;
	DialogueOptions = InData.Options;
}

void USDQ_EditorGraphNode::AcceptSavedQuestNode(FGameplayTag InStageTag, const FSDQ_QuestStageDef& InData)
{
	QuestStageTag = InStageTag;
	OriginalQuestStageTag = InStageTag;
	LoadedStageIdentifier = StageIdentifier;
	QuestSnapshot = InData;
	QuestSnapshot.Objectives.Reset();
	QuestStateIfReached = InData.QuestStateIfReachingThisStage;
	bAllowOutOfOrderSkipToStage = InData.bAllowOutOfOrderSkipToStage;
	ShortDirective = InData.ShortDirective;
	StageJournalAddendum = InData.StageJournalAddendum;
	StageCompletedJournalAddendum = InData.StageCompletedJournalAddendum;
	bReplaceStartTextWithCompletedText = InData.bReplaceStartTextWithCompletedText;
	QuestOnEnterActions = InData.OnEnterActions;
	QuestTransitions = InData.Transitions;
	QuestFailureConditions = InData.FailureConditions;
	TimeLimit = InData.TimeLimit;
	bQuestSearchArea = InData.bIsSearchArea;
	QuestPOILocations = InData.QuestPOILocations;
	StageTargetNPC = InData.StageTargetNPC;
	QuestPOINPCs = InData.QuestPOINPCs;
}

FName USDQ_EditorGraphNode::GetOriginalDialogueNodeID() const
{
	return OriginalDialogueNodeID;
}

FGameplayTag USDQ_EditorGraphNode::GetOriginalQuestStageTag() const
{
	return OriginalQuestStageTag;
}

UEdGraphPin* USDQ_EditorGraphNode::FindOptionPin(const FGuid& OptionGuid) const
{
	return FindPin(MakeGuidPinName(TEXT("Option"), OptionGuid), EGPD_Output);
}

UEdGraphPin* USDQ_EditorGraphNode::FindTransitionPin(const FGuid& TransitionGuid) const
{
	return FindPin(MakeGuidPinName(TEXT("Transition"), TransitionGuid), EGPD_Output);
}

UEdGraphPin* USDQ_EditorGraphNode::GetInputPin() const
{
	return FindPin(InputPinName, EGPD_Input);
}

UEdGraphPin* USDQ_EditorGraphNode::GetNextPin() const
{
	return FindPin(NextPinName, EGPD_Output);
}

UEdGraphPin* USDQ_EditorGraphNode::GetTimeoutPin() const
{
	return FindPin(TimeoutPinName, EGPD_Output);
}

void USDQ_EditorGraphNode::RefreshLocalizedPinNames()
{
	if (UEdGraphPin* InputPin = GetInputPin())
	{
		InputPin->PinFriendlyName = SDQ_ED_LOC("Pin_Input", "In");
	}

	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		if (UEdGraphPin* NextPin = GetNextPin())
		{
			NextPin->PinFriendlyName = SDQ_ED_LOC("Pin_Next", "Next");
		}
		for (int32 OptionIndex = 0; OptionIndex < DialogueOptions.Num(); ++OptionIndex)
		{
			const FSDQ_DialogueOption& Option = DialogueOptions[OptionIndex];
			if (UEdGraphPin* OptionPin = FindOptionPin(Option.OptionGuid))
			{
				OptionPin->PinFriendlyName = Option.OptionText.IsEmpty()
					? FText::Format(SDQ_ED_LOC("Pin_OptionFmt", "Option {0}"), FText::AsNumber(OptionIndex + 1))
					: Option.OptionText;
			}
		}
	}
	else
	{
		for (int32 TransitionIndex = 0; TransitionIndex < QuestTransitions.Num(); ++TransitionIndex)
		{
			if (UEdGraphPin* TransitionPin = FindTransitionPin(QuestTransitions[TransitionIndex].TransitionGuid))
			{
				TransitionPin->PinFriendlyName = FText::Format(SDQ_ED_LOC("Pin_TransitionFmt", "Transition {0}"), FText::AsNumber(TransitionIndex + 1));
			}
		}
		if (UEdGraphPin* TimeoutPin = GetTimeoutPin())
		{
			TimeoutPin->PinFriendlyName = SDQ_ED_LOC("Pin_Timeout", "Timeout");
		}
	}
}

FString USDQ_EditorGraphNode::ComputeDesiredStageTagString(const FString& QuestPrefix, int32 AutoIndex, int32 TerminalOccurrenceIndex) const
{
	const int32 SafeTerminal = FMath::Max(1, TerminalOccurrenceIndex);
	if (QuestStateIfReached == ESDQ_QuestState::Succeeded)
	{
		return SafeTerminal == 1
			? SDQ_Tags::Quest::Stage::Complete.GetTag().ToString()
			: FString::Printf(TEXT("%s.Complete%d"), *QuestPrefix, SafeTerminal);
	}
	if (QuestStateIfReached == ESDQ_QuestState::Failed)
	{
		return SafeTerminal == 1
			? SDQ_Tags::Quest::Stage::Failed.GetTag().ToString()
			: FString::Printf(TEXT("%s.Failed%d"), *QuestPrefix, SafeTerminal);
	}

	const FString TrimmedIdentifier = StageIdentifier.IsNone() ? FString() : StageIdentifier.ToString().TrimStartAndEnd();
	if (!TrimmedIdentifier.IsEmpty()) return FString::Printf(TEXT("%s.%s"), *QuestPrefix, *TrimmedIdentifier);

	if (bDefaultEntry) return FString::Printf(TEXT("%s.Entry"), *QuestPrefix);

	const int32 SafeIndex = FMath::Max(1, AutoIndex);
	return FString::Printf(TEXT("%s.Node%d"), *QuestPrefix, SafeIndex);
}

FGameplayTag USDQ_EditorGraphNode::ResolveAutoStageTag(const USDQ_QuestAsset* QuestAsset, int32 AutoIndex) const
{
	if (QuestStateIfReached == ESDQ_QuestState::Succeeded) return SDQ_Tags::Quest::Stage::Complete.GetTag();
	if (QuestStateIfReached == ESDQ_QuestState::Failed) return SDQ_Tags::Quest::Stage::Failed.GetTag();

	const FString MainRootStr = SDQ_Tags::Quest::MainRoot.GetTag().ToString();
	const FString SideRootStr = SDQ_Tags::Quest::SideRoot.GetTag().ToString();
	FString QuestPrefix = FString::Printf(TEXT("%s.Custom"), *MainRootStr);
	if (QuestAsset)
	{
		const FGameplayTag ResolvedQuestTag = QuestAsset->GetResolvedQuestTag();
		if (ResolvedQuestTag.IsValid())
		{
			QuestPrefix = ResolvedQuestTag.ToString();
		}
		else
		{
			const FString& LineStr = (QuestAsset->QuestLineType == ESDQ_QuestLineType::Main) ? MainRootStr : SideRootStr;
			const FString NameStr = !QuestAsset->QuestIdentifier.IsNone() ? QuestAsset->QuestIdentifier.ToString().TrimStartAndEnd() : QuestAsset->GetName();
			QuestPrefix = FString::Printf(TEXT("%s.%s"), *LineStr, *NameStr);
		}
	}

	const FString TargetTagString = ComputeDesiredStageTagString(QuestPrefix, AutoIndex, 1);
	UGameplayTagsManager& TagManager = UGameplayTagsManager::Get();
	if (!TagManager.IsValidGameplayTagString(TargetTagString)) return FGameplayTag();

	FGameplayTag ResultTag = TagManager.RequestGameplayTag(FName(*TargetTagString), false);
	if (!ResultTag.IsValid())
	{
		FSDQ_TagEditorUtilities::RegisterTagsToProjectIni({ TargetTagString });
		ResultTag = TagManager.RequestGameplayTag(FName(*TargetTagString), false);
	}
	return ResultTag;
}

void USDQ_EditorGraphNode::AllocateDefaultPins()
{
	EnsureModelGuids();

	UEdGraphPin* InputPin = CreatePin(EGPD_Input, USDQ_EditorGraphSchema::PC_Transition, InputPinName);
	InputPin->PinFriendlyName = SDQ_ED_LOC("Pin_Input", "In");

	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		UEdGraphPin* NextPin = CreatePin(EGPD_Output, USDQ_EditorGraphSchema::PC_Transition, NextPinName);
		NextPin->PinType.PinSubCategory = USDQ_EditorGraphSchema::PSC_Next;
		NextPin->PinFriendlyName = SDQ_ED_LOC("Pin_Next", "Next");

		for (int32 OptionIndex = 0; OptionIndex < DialogueOptions.Num(); ++OptionIndex)
		{
			const FSDQ_DialogueOption& Option = DialogueOptions[OptionIndex];
			UEdGraphPin* OptionPin = CreatePin(EGPD_Output, USDQ_EditorGraphSchema::PC_Transition, MakeGuidPinName(TEXT("Option"), Option.OptionGuid));
			OptionPin->PinType.PinSubCategory = USDQ_EditorGraphSchema::PSC_Option;
			OptionPin->PinFriendlyName = Option.OptionText.IsEmpty()
				? FText::Format(SDQ_ED_LOC("Pin_OptionFmt", "Option {0}"), FText::AsNumber(OptionIndex + 1))
				: Option.OptionText;
		}
	}
	else
	{
		for (int32 TransitionIndex = 0; TransitionIndex < QuestTransitions.Num(); ++TransitionIndex)
		{
			const FSDQ_QuestTransition& Transition = QuestTransitions[TransitionIndex];
			UEdGraphPin* TransitionPin = CreatePin(EGPD_Output, USDQ_EditorGraphSchema::PC_Transition, MakeGuidPinName(TEXT("Transition"), Transition.TransitionGuid));
			TransitionPin->PinType.PinSubCategory = USDQ_EditorGraphSchema::PSC_Transition;
			TransitionPin->PinFriendlyName = FText::Format(SDQ_ED_LOC("Pin_TransitionFmt", "Transition {0}"), FText::AsNumber(TransitionIndex + 1));
		}

		UEdGraphPin* TimeoutPin = CreatePin(EGPD_Output, USDQ_EditorGraphSchema::PC_Transition, TimeoutPinName);
		TimeoutPin->PinType.PinSubCategory = USDQ_EditorGraphSchema::PSC_Timeout;
		TimeoutPin->PinFriendlyName = SDQ_ED_LOC("Pin_Timeout", "Timeout");
	}
}

void USDQ_EditorGraphNode::ReconstructNode()
{
	Modify();
	TArray<UEdGraphPin*> OldPins = Pins;
	Pins.Reset();
	AllocateDefaultPins();

	for (UEdGraphPin* NewPin : Pins)
	{
		UEdGraphPin** OldPin = OldPins.FindByPredicate([NewPin](const UEdGraphPin* Candidate)
		{
			return Candidate && Candidate->PinName == NewPin->PinName && Candidate->Direction == NewPin->Direction;
		});

		if (OldPin)
		{
			NewPin->MovePersistentDataFromOldPin(**OldPin);
			OldPins.RemoveSingleSwap(*OldPin);
		}
	}

	for (UEdGraphPin* OldPin : OldPins)
	{
		OldPin->Modify();
		UEdGraphNode::DestroyPin(OldPin);
	}
}

void USDQ_EditorGraphNode::PostPlacedNewNode()
{
	Super::PostPlacedNewNode();
	if (!ModelGuid.IsValid())
	{
		ModelGuid = FGuid::NewGuid();
	}

	UEdGraph* Graph = GetGraph();
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		if (DialogueOptions.IsEmpty())
		{
			FSDQ_DialogueOption DefaultOption;
			DefaultOption.OptionGuid = FGuid::NewGuid();
			DefaultOption.OptionText = LOCTEXT("DefaultOptionText", "Option 1");
			DialogueOptions.Add(DefaultOption);
		}

		if (DialogueNodeID.IsNone())
		{
			int32 Suffix = 1;
			FName Candidate;
			do
			{
				Candidate = FName(*FString::Printf(TEXT("Node_%d"), Suffix++));
			}
			while (Graph && Algo::AnyOf(Graph->Nodes, [Candidate](const UEdGraphNode* Node)
			{
				const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
				return SDQNode && SDQNode->DialogueNodeID == Candidate;
			}));
			DialogueNodeID = Candidate;
		}
	}
	else
	{
		if (QuestTransitions.IsEmpty())
		{
			FSDQ_QuestTransition DefaultTransition;
			DefaultTransition.TransitionGuid = FGuid::NewGuid();
			QuestTransitions.Add(DefaultTransition);
		}
	}

	if (Graph)
	{
		const bool bHasAnotherDefault = Algo::AnyOf(Graph->Nodes, [this](const UEdGraphNode* Node)
		{
			const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
			return SDQNode && SDQNode != this && SDQNode->bDefaultEntry;
		});
		bDefaultEntry = !bHasAnotherDefault && Algo::AllOf(Graph->Nodes, [this](const UEdGraphNode* Node)
		{
			const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
			return !SDQNode || SDQNode == this;
		});
	}

	EnsureModelGuids();
}

void USDQ_EditorGraphNode::PostPasteNode()
{
	Super::PostPasteNode();
	Modify();
	CreateNewGuid();
	ModelGuid = FGuid::NewGuid();
	bDefaultEntry = false;

	// Option / transition GUIDs identify pins and runtime read-state: copies must not share them with the source node.
	// Pins are renamed in place (links are resolved by pin id, so links between pasted nodes survive).
	for (FSDQ_DialogueOption& Option : DialogueOptions)
	{
		const FName OldPinName = MakeGuidPinName(TEXT("Option"), Option.OptionGuid);
		Option.OptionGuid = FGuid::NewGuid();
		if (UEdGraphPin* Pin = FindPin(OldPinName, EGPD_Output)) Pin->PinName = MakeGuidPinName(TEXT("Option"), Option.OptionGuid);
	}
	for (FSDQ_QuestTransition& Transition : QuestTransitions)
	{
		const FName OldPinName = MakeGuidPinName(TEXT("Transition"), Transition.TransitionGuid);
		Transition.TransitionGuid = FGuid::NewGuid();
		if (UEdGraphPin* Pin = FindPin(OldPinName, EGPD_Output)) Pin->PinName = MakeGuidPinName(TEXT("Transition"), Transition.TransitionGuid);
	}

	UEdGraph* Graph = GetGraph();
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		OriginalDialogueNodeID = NAME_None;
		const FString BaseID = DialogueNodeID.IsNone() ? TEXT("Node") : DialogueNodeID.ToString();
		int32 Suffix = 1;
		FName Candidate;
		do
		{
			Candidate = FName(*FString::Printf(TEXT("%s_Copy_%d"), *BaseID, Suffix++));
		}
		while (Graph && Algo::AnyOf(Graph->Nodes, [this, Candidate](const UEdGraphNode* Node)
		{
			const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
			return SDQNode && SDQNode != this && SDQNode->DialogueNodeID == Candidate;
		}));
		DialogueNodeID = Candidate;
	}
	else
	{
		OriginalQuestStageTag = FGameplayTag();
		QuestStageTag = FGameplayTag();
		LoadedStageIdentifier = NAME_None;
		if (!StageIdentifier.IsNone() && Graph)
		{
			const bool bIdentifierDuplicate = Algo::AnyOf(Graph->Nodes, [this](const UEdGraphNode* Node)
			{
				const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
				return SDQNode && SDQNode != this && SDQNode->StageIdentifier == StageIdentifier;
			});
			if (bIdentifierDuplicate)
			{
				const FString BaseID = StageIdentifier.ToString();
				int32 Suffix = 1;
				FName Candidate;
				do
				{
					Candidate = FName(*FString::Printf(TEXT("%s_Copy_%d"), *BaseID, Suffix++));
				}
				while (Algo::AnyOf(Graph->Nodes, [this, Candidate](const UEdGraphNode* Node)
				{
					const USDQ_EditorGraphNode* SDQNode = Cast<USDQ_EditorGraphNode>(Node);
					return SDQNode && SDQNode != this && SDQNode->StageIdentifier == Candidate;
				}));
				StageIdentifier = Candidate;
			}
		}
	}

	for (USDQ_QuestObjective* Objective : QuestObjectives)
	{
		if (Objective)
		{
			Objective->SetFlags(RF_Transactional);
		}
	}
}

void USDQ_EditorGraphNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.ChangeType == EPropertyChangeType::Interactive) return;

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(USDQ_EditorGraphNode, bDefaultEntry) && bDefaultEntry)
	{
		if (UEdGraph* Graph = GetGraph())
		{
			for (UEdGraphNode* OtherNodeObject : Graph->Nodes)
			{
				USDQ_EditorGraphNode* OtherNode = Cast<USDQ_EditorGraphNode>(OtherNodeObject);
				if (OtherNode && OtherNode != this && OtherNode->bDefaultEntry)
				{
					OtherNode->Modify();
					OtherNode->bDefaultEntry = false;
					Graph->NotifyNodeChanged(OtherNode);
				}
			}
		}
	}

	const FName MemberPropertyName = PropertyChangedEvent.GetMemberPropertyName();
	const bool bAffectsPinStructure =
		MemberPropertyName.IsNone() ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(USDQ_EditorGraphNode, DialogueOptions) ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(USDQ_EditorGraphNode, QuestTransitions) ||
		MemberPropertyName == GET_MEMBER_NAME_CHECKED(USDQ_EditorGraphNode, GraphKind);
	if (bAffectsPinStructure)
	{
		EnsureModelGuids();
		ReconstructNode();
	}

	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::AutowireNewNode(UEdGraphPin* FromPin)
{
	Super::AutowireNewNode(FromPin);
	if (!FromPin) return;

	const UEdGraphSchema* Schema = GetGraph() ? GetGraph()->GetSchema() : nullptr;
	if (!Schema) return;

	if (FromPin->Direction == EGPD_Output)
	{
		if (UEdGraphPin* InputPin = GetInputPin())
		{
			Schema->TryCreateConnection(FromPin, InputPin);
		}
	}
	else if (FromPin->Direction == EGPD_Input)
	{
		if (UEdGraphPin* OutputPin = GetNextPin())
		{
			Schema->TryCreateConnection(OutputPin, FromPin);
		}
		else if (GraphKind == ESDQ_EditorGraphKind::Quest && !QuestTransitions.IsEmpty())
		{
			if (UEdGraphPin* TransitionPin = FindTransitionPin(QuestTransitions[0].TransitionGuid))
			{
				Schema->TryCreateConnection(TransitionPin, FromPin);
			}
		}
	}
}

FText USDQ_EditorGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue) return FText::FromName(DialogueNodeID);

	if (QuestStateIfReached == ESDQ_QuestState::Succeeded) return SDQ_ED_LOC("Title_Succeeded", "✓ Succeeded");
	if (QuestStateIfReached == ESDQ_QuestState::Failed) return SDQ_ED_LOC("Title_Failed", "✕ Failed");

	if (!StageIdentifier.IsNone()) return FText::FromName(StageIdentifier);

	if (QuestStageTag.IsValid())
	{
		const FString TagStr = QuestStageTag.ToString();
		int32 LastDot = INDEX_NONE;
		if (TagStr.FindLastChar(TEXT('.'), LastDot) && LastDot != INDEX_NONE && LastDot + 1 < TagStr.Len()) return FText::FromString(TagStr.Mid(LastDot + 1));
		return FText::FromName(QuestStageTag.GetTagName());
	}

	return SDQ_ED_LOC("Title_QuestStage", "Quest Stage");
}

FLinearColor USDQ_EditorGraphNode::GetNodeTitleColor() const
{
	// The default entry is marked by a badge in the title bar (see SGraphNode_SDQ), not by recolouring the node.
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue) return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Accent.Dialogue"));

	if (QuestStateIfReached == ESDQ_QuestState::Succeeded) return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Accent.Terminal.Success"));
	if (QuestStateIfReached == ESDQ_QuestState::Failed) return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Accent.Terminal.Fail"));

	return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Accent.Quest"));
}

FText USDQ_EditorGraphNode::GetTooltipText() const
{
	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		return FText::Format(
			LOCTEXT("DialogueNodeTooltipFmt", "Dialogue Node: {0}\nSpeaker: {1}\nAutoSkip: {2}\nOptions: {3}\nActions: {4}"),
			FText::FromName(DialogueNodeID),
			(NPCDef && NPCDef->NPCTag.IsValid()) ? FText::FromName(NPCDef->NPCTag.GetTagName()) : LOCTEXT("None", "None"),
			bAutoSkip ? LOCTEXT("True", "True") : LOCTEXT("False", "False"),
			FText::AsNumber(DialogueOptions.Num()),
			FText::AsNumber(DialogueOnEnterActions.Num())
		);
	}

	return FText::Format(
		LOCTEXT("QuestNodeTooltipFmt", "Quest Stage: {0}\nState If Reached: {1}\nObjectives: {2}\nTransitions: {3}\nTimeLimit: {4}s"),
		QuestStageTag.IsValid() ? FText::FromName(QuestStageTag.GetTagName()) : LOCTEXT("None", "None"),
		StaticEnum<ESDQ_QuestState>()->GetDisplayNameTextByValue(static_cast<int64>(QuestStateIfReached)),
		FText::AsNumber(QuestObjectives.Num()),
		FText::AsNumber(QuestTransitions.Num()),
		FText::AsNumber(TimeLimit)
	);
}

void USDQ_EditorGraphNode::SetAsDefaultEntry()
{
	if (bDefaultEntry) return;
	const FScopedTransaction Transaction(LOCTEXT("SetDefaultEntry", "Set as Default Entry"));
	Modify();
	bDefaultEntry = true;
	if (UEdGraph* Graph = GetGraph())
	{
		for (UEdGraphNode* OtherNodeObject : Graph->Nodes)
		{
			USDQ_EditorGraphNode* OtherNode = Cast<USDQ_EditorGraphNode>(OtherNodeObject);
			if (OtherNode && OtherNode != this && OtherNode->bDefaultEntry)
			{
				OtherNode->Modify();
				OtherNode->bDefaultEntry = false;
				Graph->NotifyNodeChanged(OtherNode);
			}
		}
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::AddDialogueOption()
{
	if (GraphKind != ESDQ_EditorGraphKind::Dialogue) return;
	const FScopedTransaction Transaction(LOCTEXT("AddDialogueOption", "Add Dialogue Option"));
	Modify();
	FSDQ_DialogueOption NewOption;
	NewOption.OptionGuid = FGuid::NewGuid();
	NewOption.OptionText = FText::Format(LOCTEXT("NewOptionText", "Option {0}"), FText::AsNumber(DialogueOptions.Num() + 1));
	DialogueOptions.Add(NewOption);
	ReconstructNode();
	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::RemoveDialogueOption(int32 OptionIndex)
{
	if (GraphKind != ESDQ_EditorGraphKind::Dialogue || !DialogueOptions.IsValidIndex(OptionIndex)) return;
	const FScopedTransaction Transaction(LOCTEXT("RemoveDialogueOption", "Remove Dialogue Option"));
	Modify();
	DialogueOptions.RemoveAt(OptionIndex);
	ReconstructNode();
	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::AddQuestTransition()
{
	if (GraphKind != ESDQ_EditorGraphKind::Quest) return;
	const FScopedTransaction Transaction(LOCTEXT("AddQuestTransition", "Add Quest Transition"));
	Modify();
	FSDQ_QuestTransition NewTransition;
	NewTransition.TransitionGuid = FGuid::NewGuid();
	QuestTransitions.Add(NewTransition);
	ReconstructNode();
	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::RemoveQuestTransition(int32 TransitionIndex)
{
	if (GraphKind != ESDQ_EditorGraphKind::Quest || !QuestTransitions.IsValidIndex(TransitionIndex)) return;
	const FScopedTransaction Transaction(LOCTEXT("RemoveQuestTransition", "Remove Quest Transition"));
	Modify();
	QuestTransitions.RemoveAt(TransitionIndex);
	ReconstructNode();
	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::RemovePinByObject(UEdGraphPin* Pin)
{
	if (!Pin) return;
	RemovePinByName(Pin->PinName);
}

void USDQ_EditorGraphNode::RemovePinByName(FName PinName)
{
	if (PinName.IsNone()) return;

	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		for (int32 Index = 0; Index < DialogueOptions.Num(); ++Index)
		{
			if (PinName == MakeGuidPinName(TEXT("Option"), DialogueOptions[Index].OptionGuid))
			{
				RemoveDialogueOption(Index);
				return;
			}
		}
	}
	else
	{
		for (int32 Index = 0; Index < QuestTransitions.Num(); ++Index)
		{
			if (PinName == MakeGuidPinName(TEXT("Transition"), QuestTransitions[Index].TransitionGuid))
			{
				RemoveQuestTransition(Index);
				return;
			}
		}
	}
}

TArray<FName> USDQ_EditorGraphNode::GetValidDialogueNodeIDs() const
{
	TArray<FName> NodeIDs;
	if (const UEdGraph* Graph = GetGraph())
	{
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (const USDQ_EditorGraphNode* OtherNode = Cast<USDQ_EditorGraphNode>(Node))
			{
				if (OtherNode->GraphKind == ESDQ_EditorGraphKind::Dialogue && !OtherNode->DialogueNodeID.IsNone())
				{
					NodeIDs.AddUnique(OtherNode->DialogueNodeID);
				}
			}
		}
		NodeIDs.Sort([](const FName& A, const FName& B) { return A.ToString() < B.ToString(); });
	}
	return NodeIDs;
}

bool USDQ_EditorGraphNode::CanUserDeleteNode() const
{
	return true;
}

void USDQ_EditorGraphNode::PinConnectionListChanged(UEdGraphPin* Pin)
{
	Super::PinConnectionListChanged(Pin);
	if (UEdGraph* Graph = GetGraph())
	{
		Graph->NotifyNodeChanged(this);
	}
}

void USDQ_EditorGraphNode::OnRenameNode(const FString& NewName)
{
	const FString Trimmed = NewName.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return;

	if (GraphKind == ESDQ_EditorGraphKind::Dialogue)
	{
		DialogueNodeID = FName(*Trimmed);
	}
	else
	{
		StageIdentifier = FName(*Trimmed);
	}
}

FName USDQ_EditorGraphNode::MakeGuidPinName(FName Prefix, const FGuid& Guid)
{
	return FName(*(Prefix.ToString() + TEXT("_") + Guid.ToString(EGuidFormats::Digits)));
}

void USDQ_EditorGraphNode::EnsureModelGuids()
{
	if (!ModelGuid.IsValid())
	{
		ModelGuid = FGuid::NewGuid();
	}

	TSet<FGuid> SeenOptionGuids;
	for (FSDQ_DialogueOption& Option : DialogueOptions)
	{
		if (!Option.OptionGuid.IsValid() || SeenOptionGuids.Contains(Option.OptionGuid))
		{
			Option.OptionGuid = FGuid::NewGuid();
		}
		SeenOptionGuids.Add(Option.OptionGuid);
	}

	TSet<FGuid> SeenTransitionGuids;
	for (FSDQ_QuestTransition& Transition : QuestTransitions)
	{
		if (!Transition.TransitionGuid.IsValid() || SeenTransitionGuids.Contains(Transition.TransitionGuid))
		{
			Transition.TransitionGuid = FGuid::NewGuid();
		}
		SeenTransitionGuids.Add(Transition.TransitionGuid);
	}
}

#undef LOCTEXT_NAMESPACE
