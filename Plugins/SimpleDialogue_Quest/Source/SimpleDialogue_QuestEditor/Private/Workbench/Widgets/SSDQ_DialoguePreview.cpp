// Copyright @Xilan

#include "Workbench/Widgets/SSDQ_DialoguePreview.h"

#include "Algo/Reverse.h"
#include "CoreGlobals.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/SGraphNode_SDQ.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "Workbench/Widgets/SDQ_NodeStructGetters.h"
#include "Workbench/Widgets/SDQ_NodeWidgetHelpers.h"

#define LOCTEXT_NAMESPACE "SDQDialoguePreview"

SSDQ_DialoguePreview::~SSDQ_DialoguePreview()
{
	if (LocChangedHandle.IsValid() && !IsEngineExitRequested())
	{
		FSDQ_EditorLoc::OnLanguageChanged.Remove(LocChangedHandle);
	}
	LocChangedHandle.Reset();
}

void SSDQ_DialoguePreview::Construct(const FArguments& InArgs, USDQ_EditorGraph* InGraph)
{
	Graph = InGraph;
	OnNodeVisited = InArgs._OnNodeVisited;
	GetSelectedNode = InArgs._GetSelectedNode;

	LocChangedHandle = FSDQ_EditorLoc::OnLanguageChanged.AddSP(this, &SSDQ_DialoguePreview::HandleLanguageChanged);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(6.0f, 4.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(RestartButton, SButton)
				.OnClicked(this, &SSDQ_DialoguePreview::OnRestartClicked)
				[
					SAssignNew(RestartLabel, STextBlock)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(EntryPickerButton, SComboButton)
				.OnGetMenuContent(this, &SSDQ_DialoguePreview::BuildEntryMenuContent)
				.ButtonContent()
				[
					SAssignNew(EntryPickerLabel, STextBlock)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SAssignNew(FromSelectedButton, SButton)
				.OnClicked(this, &SSDQ_DialoguePreview::OnStartFromSelectedClicked)
				[
					SAssignNew(FromSelectedLabel, STextBlock)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				SAssignNew(BackButton, SButton)
				.IsEnabled(this, &SSDQ_DialoguePreview::IsBackEnabled)
				.OnClicked(this, &SSDQ_DialoguePreview::OnGoBackClicked)
				[
					SAssignNew(BackLabel, STextBlock)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 12.0f, 0.0f)
			[
				SNew(SCheckBox)
				.IsChecked(this, &SSDQ_DialoguePreview::GetFollowGraphCheckState)
				.OnCheckStateChanged(this, &SSDQ_DialoguePreview::OnFollowGraphCheckStateChanged)
				[
					SAssignNew(FollowLabel, STextBlock)
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SAssignNew(HideConditionalCheckBox, SCheckBox)
				.IsChecked(this, &SSDQ_DialoguePreview::GetHideConditionalCheckState)
				.OnCheckStateChanged(this, &SSDQ_DialoguePreview::OnHideConditionalCheckStateChanged)
				[
					SAssignNew(HideConditionalLabel, STextBlock)
				]
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			.Padding(8.0f, 4.0f)
			[
				SAssignNew(ContentBox, SVerticalBox)
			]
		]
	];

	RefreshToolbarLocalization();
	RebuildContent();
}

void SSDQ_DialoguePreview::RefreshToolbarLocalization()
{
	if (RestartLabel.IsValid()) RestartLabel->SetText(SDQ_ED_LOC("Preview_Restart", "Restart"));
	if (RestartButton.IsValid()) RestartButton->SetToolTipText(SDQ_ED_TIP("Preview_Restart", "Start again from the selected entry node"));
	if (EntryPickerButton.IsValid()) EntryPickerButton->SetToolTipText(SDQ_ED_TIP("Preview_EntryLabel", "Choose which dialogue entry point to preview"));
	if (FromSelectedLabel.IsValid()) FromSelectedLabel->SetText(SDQ_ED_LOC("Preview_FromSelected", "From Selected"));
	if (FromSelectedButton.IsValid()) FromSelectedButton->SetToolTipText(SDQ_ED_TIP("Preview_FromSelected", "Start from the node selected in the graph"));
	if (BackLabel.IsValid()) BackLabel->SetText(SDQ_ED_LOC("Preview_Back", "Back"));
	if (BackButton.IsValid()) BackButton->SetToolTipText(SDQ_ED_TIP("Preview_Back", "Go one step back"));
	if (FollowLabel.IsValid()) FollowLabel->SetText(SDQ_ED_LOC("Preview_Follow", "Follow in graph"));
	if (HideConditionalLabel.IsValid()) HideConditionalLabel->SetText(SDQ_ED_LOC("Preview_HideConditional", "Hide conditional options"));
	if (HideConditionalCheckBox.IsValid()) HideConditionalCheckBox->SetToolTipText(SDQ_ED_TIP("Preview_HideConditional", "Conditions cannot be evaluated in the editor: hide every option that has show-conditions."));
	RefreshEntryPickerLabel();
}

void SSDQ_DialoguePreview::RefreshEntryPickerLabel()
{
	if (!EntryPickerLabel.IsValid()) return;

	const TArray<FEntryChoice> Choices = CollectEntryChoices();
	if (Choices.IsEmpty())
	{
		EntryPickerLabel->SetText(FSDQ_EditorLoc::Format(TEXT("Preview_EntryLabel"), INVTEXT("Entry: {0}"), SDQ_ED_LOC("Label_Unlinked", "(not linked)")));
		return;
	}

	const FEntryChoice* ActiveChoice = nullptr;
	for (const FEntryChoice& Choice : Choices)
	{
		if (Choice.Kind == SelectedEntryKind && Choice.EntryIndex == SelectedEntryIndex && Choice.NodeModelGuid == SelectedEntryGuid)
		{
			ActiveChoice = &Choice;
			break;
		}
	}
	if (!ActiveChoice && SelectedEntryGuid.IsValid())
	{
		for (const FEntryChoice& Choice : Choices)
		{
			if (Choice.NodeModelGuid == SelectedEntryGuid)
			{
				ActiveChoice = &Choice;
				break;
			}
		}
	}
	if (!ActiveChoice) ActiveChoice = &Choices[0];

	EntryPickerLabel->SetText(FSDQ_EditorLoc::Format(TEXT("Preview_EntryLabel"), INVTEXT("Entry: {0}"), FormatEntryChoice(*ActiveChoice)));
}

void SSDQ_DialoguePreview::HandleLanguageChanged()
{
	RefreshToolbarLocalization();
	RebuildContent();
}

FReply SSDQ_DialoguePreview::OnRestartClicked()
{
	Restart();
	return FReply::Handled();
}

FReply SSDQ_DialoguePreview::OnStartFromSelectedClicked()
{
	StartFromSelected();
	return FReply::Handled();
}

FReply SSDQ_DialoguePreview::OnGoBackClicked()
{
	GoBack();
	return FReply::Handled();
}

bool SSDQ_DialoguePreview::IsBackEnabled() const
{
	return !History.IsEmpty();
}

ECheckBoxState SSDQ_DialoguePreview::GetFollowGraphCheckState() const
{
	return bFollowGraph ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SSDQ_DialoguePreview::OnFollowGraphCheckStateChanged(ECheckBoxState NewState)
{
	bFollowGraph = (NewState == ECheckBoxState::Checked);
}

ECheckBoxState SSDQ_DialoguePreview::GetHideConditionalCheckState() const
{
	return bHideConditional ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SSDQ_DialoguePreview::OnHideConditionalCheckStateChanged(ECheckBoxState NewState)
{
	bHideConditional = (NewState == ECheckBoxState::Checked);
	RebuildContent();
}

FReply SSDQ_DialoguePreview::OnChooseOptionClicked(FGuid OptionGuid)
{
	Choose(OptionGuid);
	return FReply::Handled();
}

FReply SSDQ_DialoguePreview::OnContinueClicked()
{
	Continue();
	return FReply::Handled();
}

TSharedRef<SWidget> SSDQ_DialoguePreview::BuildEntryMenuContent()
{
	FMenuBuilder MenuBuilder(true, nullptr);
	const TArray<FEntryChoice> Choices = CollectEntryChoices();
	for (const FEntryChoice& Choice : Choices)
	{
		MenuBuilder.AddMenuEntry(
			FormatEntryChoice(Choice),
			FText::GetEmpty(),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SSDQ_DialoguePreview::OnSelectEntryPoint, Choice))
		);
	}
	return MenuBuilder.MakeWidget();
}

void SSDQ_DialoguePreview::OnSelectEntryPoint(FEntryChoice Choice)
{
	SelectedEntryKind = Choice.Kind;
	SelectedEntryIndex = Choice.EntryIndex;
	SelectedEntryGuid = Choice.NodeModelGuid;
	RefreshEntryPickerLabel();

	History.Reset();
	CurrentGuid.Invalidate();
	CycleNodeGuid.Invalidate();
	bEnded = false;
	bCycleDetected = false;
	bHistoryTruncated = false;

	if (USDQ_EditorGraphNode* Target = FindNode(Choice.NodeModelGuid)) StartAt(Target);
	else RebuildContent();
}

USDQ_EditorGraphNode* SSDQ_DialoguePreview::FindNode(const FGuid& NodeModelGuid) const
{
	const USDQ_EditorGraph* GraphPtr = Graph.Get();
	if (!GraphPtr || !NodeModelGuid.IsValid()) return nullptr;
	for (UEdGraphNode* NodeObject : GraphPtr->Nodes)
	{
		if (USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject); Node && Node->ModelGuid == NodeModelGuid) return Node;
	}
	return nullptr;
}

USDQ_EditorGraphNode* SSDQ_DialoguePreview::FindDefaultEntry() const
{
	const USDQ_EditorGraph* GraphPtr = Graph.Get();
	if (!GraphPtr) return nullptr;
	USDQ_EditorGraphNode* First = nullptr;
	for (UEdGraphNode* NodeObject : GraphPtr->Nodes)
	{
		USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
		if (!Node) continue;
		if (Node->bDefaultEntry) return Node;
		if (!First) First = Node;
	}
	return First;
}

USDQ_EditorGraphNode* SSDQ_DialoguePreview::ResolveSelectedEntry() const
{
	if (SelectedEntryGuid.IsValid())
	{
		if (USDQ_EditorGraphNode* Selected = FindNode(SelectedEntryGuid)) return Selected;
	}
	return FindDefaultEntry();
}

TArray<SSDQ_DialoguePreview::FEntryChoice> SSDQ_DialoguePreview::CollectEntryChoices() const
{
	TArray<FEntryChoice> Choices;
	const USDQ_EditorGraph* GraphPtr = Graph.Get();
	if (!GraphPtr || GraphPtr->GraphKind != ESDQ_EditorGraphKind::Dialogue) return Choices;

	TMap<FName, USDQ_EditorGraphNode*> NodesByID;
	TMap<FGuid, USDQ_EditorGraphNode*> NodesByGuid;
	USDQ_EditorGraphNode* DefaultNode = nullptr;
	USDQ_EditorGraphNode* FirstNode = nullptr;

	for (UEdGraphNode* NodeObject : GraphPtr->Nodes)
	{
		USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject);
		if (!Node) continue;
		if (!FirstNode) FirstNode = Node;
		if (Node->bDefaultEntry && !DefaultNode) DefaultNode = Node;
		if (!Node->DialogueNodeID.IsNone()) NodesByID.Add(Node->DialogueNodeID, Node);
		if (Node->ModelGuid.IsValid()) NodesByGuid.Add(Node->ModelGuid, Node);
	}

	if (DefaultNode)
	{
		Choices.Add({ EEntryKind::Default, INDEX_NONE, DefaultNode->ModelGuid, DefaultNode->DialogueNodeID });
	}

	if (const USDQ_DialogueAsset* DialogueAsset = Cast<USDQ_DialogueAsset>(GraphPtr->SourceAsset.Get()))
	{
		for (int32 Idx = 0; Idx < DialogueAsset->RandomStartNodeIDs.Num(); ++Idx)
		{
			if (USDQ_EditorGraphNode* Target = NodesByID.FindRef(DialogueAsset->RandomStartNodeIDs[Idx]))
			{
				Choices.Add({ EEntryKind::Random, Idx, Target->ModelGuid, Target->DialogueNodeID });
			}
		}

		for (int32 Idx = 0; Idx < DialogueAsset->ConditionalStartNodes.Num(); ++Idx)
		{
			const FSDQ_DialogueEntryPoint& Entry = DialogueAsset->ConditionalStartNodes[Idx];
			USDQ_EditorGraphNode* Target = Entry.StartNodeGuid.IsValid() ? NodesByGuid.FindRef(Entry.StartNodeGuid) : nullptr;
			if (!Target && !Entry.StartNodeID.IsNone()) Target = NodesByID.FindRef(Entry.StartNodeID);
			if (Target)
			{
				Choices.Add({ EEntryKind::Conditional, Idx, Target->ModelGuid, Target->DialogueNodeID });
			}
		}
	}

	if (Choices.IsEmpty() && FirstNode)
	{
		Choices.Add({ EEntryKind::FallbackFirst, INDEX_NONE, FirstNode->ModelGuid, FirstNode->DialogueNodeID });
	}
	return Choices;
}

FText SSDQ_DialoguePreview::FormatEntryChoice(const FEntryChoice& Choice) const
{
	const FText NodeName = FText::FromName(Choice.NodeID);
	switch (Choice.Kind)
	{
	case EEntryKind::Default:
		return FSDQ_EditorLoc::Format(TEXT("Preview_EntryDefault"), INVTEXT("Default: {0}"), NodeName);
	case EEntryKind::Random:
		return FSDQ_EditorLoc::Format(TEXT("Preview_EntryRandom"), INVTEXT("Random #{0}: {1}"), FText::AsNumber(Choice.EntryIndex + 1), NodeName);
	case EEntryKind::Conditional:
		return FSDQ_EditorLoc::Format(TEXT("Preview_EntryConditional"), INVTEXT("Conditional #{0}: {1}"), FText::AsNumber(Choice.EntryIndex + 1), NodeName);
	default:
		return FSDQ_EditorLoc::Format(TEXT("Preview_EntryFallbackFirst"), INVTEXT("First: {0}"), NodeName);
	}
}

USDQ_EditorGraphNode* SSDQ_DialoguePreview::ResolveTarget(const UEdGraphPin* OutputPin) const
{
	if (!OutputPin || OutputPin->LinkedTo.IsEmpty() || !OutputPin->LinkedTo[0]) return nullptr;
	return Cast<USDQ_EditorGraphNode>(OutputPin->LinkedTo[0]->GetOwningNode());
}

void SSDQ_DialoguePreview::Refresh()
{
	History.RemoveAll([this](const FStep& Step) { return FindNode(Step.NodeModelGuid) == nullptr; });

	const bool bCurrentVanished = CurrentGuid.IsValid() && !FindNode(CurrentGuid);
	const bool bCycleVanished = bCycleDetected && (!CycleNodeGuid.IsValid() || !FindNode(CycleNodeGuid));
	if (bCurrentVanished || bCycleVanished)
	{
		History.Reset();
		CurrentGuid.Invalidate();
		CycleNodeGuid.Invalidate();
		bEnded = false;
		bCycleDetected = false;
		bHistoryTruncated = false;
	}
	if (SelectedEntryGuid.IsValid() && !FindNode(SelectedEntryGuid))
	{
		SelectedEntryGuid.Invalidate();
		SelectedEntryKind = EEntryKind::Default;
		SelectedEntryIndex = INDEX_NONE;
	}

	RefreshEntryPickerLabel();
	RebuildContent();
}

void SSDQ_DialoguePreview::Restart()
{
	History.Reset();
	CurrentGuid.Invalidate();
	CycleNodeGuid.Invalidate();
	bEnded = false;
	bCycleDetected = false;
	bHistoryTruncated = false;
	RefreshEntryPickerLabel();
	StartAt(ResolveSelectedEntry());
}

void SSDQ_DialoguePreview::StartFromSelected()
{
	USDQ_EditorGraphNode* Selected = GetSelectedNode.IsBound() ? FindNode(GetSelectedNode.Execute()) : nullptr;
	if (!Selected) return;
	History.Reset();
	CurrentGuid.Invalidate();
	CycleNodeGuid.Invalidate();
	bEnded = false;
	bCycleDetected = false;
	bHistoryTruncated = false;
	StartAt(Selected);
}

void SSDQ_DialoguePreview::StartAt(USDQ_EditorGraphNode* Node)
{
	Visit(Node);
}

void SSDQ_DialoguePreview::Visit(USDQ_EditorGraphNode* Node)
{
	bCycleDetected = false;
	CycleNodeGuid.Invalidate();

	// Auto-skip nodes run silently and pass straight on to Next; detect real cycles explicitly.
	TSet<FGuid> VisitedAutoSkipGuids;
	while (Node && Node->bAutoSkip)
	{
		if (VisitedAutoSkipGuids.Contains(Node->ModelGuid))
		{
			bCycleDetected = true;
			CycleNodeGuid = Node->ModelGuid;
			CurrentGuid.Invalidate();
			bEnded = false;
			if (History.Num() > MaxHistorySteps)
			{
				bHistoryTruncated = true;
				History.RemoveAt(0, History.Num() - MaxHistorySteps);
			}
			if (bFollowGraph) OnNodeVisited.ExecuteIfBound(Node->ModelGuid);
			RebuildContent();
			return;
		}
		VisitedAutoSkipGuids.Add(Node->ModelGuid);
		History.Add({ Node->ModelGuid, true });
		Node = ResolveTarget(Node->GetNextPin());
	}

	if (!Node)
	{
		CurrentGuid.Invalidate();
		bEnded = true;
	}
	else
	{
		CurrentGuid = Node->ModelGuid;
		bEnded = false;
		History.Add({ Node->ModelGuid, false });
		if (bFollowGraph) OnNodeVisited.ExecuteIfBound(Node->ModelGuid);
	}

	if (History.Num() > MaxHistorySteps)
	{
		bHistoryTruncated = true;
		History.RemoveAt(0, History.Num() - MaxHistorySteps);
	}
	RebuildContent();
}

void SSDQ_DialoguePreview::Choose(const FGuid& OptionGuid)
{
	USDQ_EditorGraphNode* Node = FindNode(CurrentGuid);
	const FSDQ_DialogueOption* Option = SDQStructGetters::FindOption(Node, OptionGuid);
	if (!Option) return;
	Visit(ResolveTarget(Node->FindOptionPin(Option->OptionGuid)));
}

void SSDQ_DialoguePreview::Continue()
{
	const USDQ_EditorGraphNode* Node = FindNode(CurrentGuid);
	if (!Node) return;
	Visit(ResolveTarget(Node->GetNextPin()));
}

void SSDQ_DialoguePreview::GoBack()
{
	if (bEnded || bCycleDetected)
	{
		// In [End] or [Cycle!] state the last real screen is still at the top of History (below any trailing auto-skips):
		// drop only the trailing auto-skipped hops so Back returns to that last real screen in one click.
		bEnded = false;
		bCycleDetected = false;
		CycleNodeGuid.Invalidate();
		while (!History.IsEmpty() && History.Last().bAutoSkipped) History.Pop();
	}
	else
	{
		// Drop the current real screen and any auto-skipped hops that led into it.
		while (!History.IsEmpty())
		{
			const FStep Last = History.Pop();
			if (!Last.bAutoSkipped) break;
		}
		while (!History.IsEmpty() && History.Last().bAutoSkipped) History.Pop();
	}

	CurrentGuid.Invalidate();
	for (int32 Index = History.Num() - 1; Index >= 0; --Index)
	{
		if (!History[Index].bAutoSkipped)
		{
			CurrentGuid = History[Index].NodeModelGuid;
			break;
		}
	}
	if (History.IsEmpty()) bHistoryTruncated = false;
	if (bFollowGraph && CurrentGuid.IsValid()) OnNodeVisited.ExecuteIfBound(CurrentGuid);
	RebuildContent();
}

void SSDQ_DialoguePreview::RebuildContent()
{
	using namespace SDQNodeUI;
	if (!ContentBox.IsValid()) return;
	ContentBox->ClearChildren();

	auto AddText = [this](const FText& Text, const TCHAR* ColorKey, const FName& FontName = TEXT("NormalFont"), float TopPadding = 2.0f)
	{
		ContentBox->AddSlot().AutoHeight().Padding(0.0f, TopPadding, 0.0f, 2.0f)
		[
			SNew(STextBlock)
			.Text(Text)
			.AutoWrapText(true)
			.Font(FAppStyle::GetFontStyle(FontName))
			.ColorAndOpacity(FSlateColor(Col(ColorKey)))
		];
	};

	const USDQ_EditorGraph* GraphPtr = Graph.Get();
	if (!GraphPtr || GraphPtr->GraphKind != ESDQ_EditorGraphKind::Dialogue)
	{
		AddText(SDQ_ED_LOC("Preview_DialogueOnly", "Preview is available for dialogue assets only."), TEXT("SDQ.Text.Muted"));
		return;
	}

	// Collect accumulated AutoSkip actions from contiguous preceding auto-skipped hops in History.
	TArray<const USDQ_EditorGraphNode*> PrecedingAutoSkipNodes;
	{
		int32 ScanIdx = History.Num() - 1;
		if (!bEnded && !bCycleDetected && ScanIdx >= 0 && !History[ScanIdx].bAutoSkipped)
		{
			--ScanIdx;
		}
		while (ScanIdx >= 0 && History[ScanIdx].bAutoSkipped)
		{
			if (const USDQ_EditorGraphNode* AutoNode = FindNode(History[ScanIdx].NodeModelGuid))
			{
				if (!AutoNode->DialogueOnEnterActions.IsEmpty()) PrecedingAutoSkipNodes.Add(AutoNode);
			}
			--ScanIdx;
		}
		Algo::Reverse(PrecedingAutoSkipNodes);
	}

	auto AddAutoSkipActionsBlock = [&]()
	{
		if (PrecedingAutoSkipNodes.IsEmpty()) return;
		AddText(SDQ_ED_LOC("Preview_AutoSkipActionsHeader", "Auto-skipped actions along the way:"), TEXT("SDQ.Accent.AutoSkip"), TEXT("SmallFontBold"), 2.0f);
		for (const USDQ_EditorGraphNode* AutoNode : PrecedingAutoSkipNodes)
		{
			const FText NodeIdText = FText::FromName(AutoNode->DialogueNodeID);
			for (const FInstancedStruct& Action : AutoNode->DialogueOnEnterActions)
			{
				const FText ActionLine = FText::Format(LOCTEXT("AutoSkipActionFmt", "[{0}] {1}"), NodeIdText, SGraphNode_SDQ::GetStructDisplayName(Action));
				AddText(FText::Format(SDQ_ED_LOC("Preview_RunsAction", "Runs: {0}"), ActionLine), TEXT("SDQ.Chip.Action.Text"), TEXT("SmallFont"), 0.0f);
			}
		}
	};

	const USDQ_EditorGraphNode* Node = FindNode(CurrentGuid);
	if (bCycleDetected)
	{
		const USDQ_EditorGraphNode* CycleNode = FindNode(CycleNodeGuid);
		const FText CycleLabel = CycleNode ? FText::FromName(CycleNode->DialogueNodeID) : FText::FromString(CycleNodeGuid.ToString());
		ContentBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
		[
			MakeStripeCard(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(16.0f)
					.HeightOverride(16.0f)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("Icons.Error"))
						.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Severity.Error"))))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FSDQ_EditorLoc::Format(TEXT("Preview_AutoSkipCycle"), INVTEXT("Auto-skip cycle detected at node '{0}'! Break the loop before running in-game."), CycleLabel))
					.AutoWrapText(true)
					.Font(FAppStyle::GetFontStyle("NormalFontBold"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Chip.Failure.Text"))))
				],
				TEXT("SDQ.Accent.Terminal.Fail"), TEXT("SDQ.Chip.Failure"))
		];
		AddAutoSkipActionsBlock();
	}
	else if (!Node)
	{
		AddAutoSkipActionsBlock();
		AddText(bEnded ? SDQ_ED_LOC("Preview_Ended", "[End of dialogue]") : SDQ_ED_LOC("Preview_Idle", "Press Restart to walk through the dialogue."), TEXT("SDQ.Text.Secondary"), TEXT("NormalFontBold"));
	}
	else
	{
		AddAutoSkipActionsBlock();

		// Speaker + node id
		const FText Speaker = IsValid(Node->NPCDef)
			? (Node->NPCDef->DisplayName.IsEmpty() ? FText::FromString(Node->NPCDef->GetName()) : Node->NPCDef->DisplayName)
			: SDQ_ED_LOC("Sub_Narrator", "Narrator / Unspecified");
		AddText(FText::Format(LOCTEXT("SpeakerLine", "{0}   ({1})"), Speaker, FText::FromName(Node->DialogueNodeID)), TEXT("SDQ.Accent.Dialogue"), TEXT("NormalFontBold"));
		AddText(Node->DialogueText.IsEmpty() ? SDQ_ED_LOC("Label_NoText", "(no text)") : Node->DialogueText, TEXT("SDQ.Text.Primary"), TEXT("NormalFont"), 4.0f);

		for (const FInstancedStruct& Action : Node->DialogueOnEnterActions)
		{
			AddText(FText::Format(SDQ_ED_LOC("Preview_RunsAction", "Runs: {0}"), SGraphNode_SDQ::GetStructDisplayName(Action)), TEXT("SDQ.Chip.Action.Text"), TEXT("SmallFont"));
		}

		// Options
		ContentBox->AddSlot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)[SNew(SBox).HeightOverride(1.0f)];
		int32 VisibleOptionCount = 0;
		for (int32 OptionIndex = 0; OptionIndex < Node->DialogueOptions.Num(); ++OptionIndex)
		{
			const FSDQ_DialogueOption& Option = Node->DialogueOptions[OptionIndex];
			if (bHideConditional && !Option.ShowConditions.IsEmpty()) continue;

			++VisibleOptionCount;
			const FGuid OptionGuid = Option.OptionGuid;
			const bool bLinked = ResolveTarget(Node->FindOptionPin(OptionGuid)) != nullptr;
			ContentBox->AddSlot().AutoHeight().Padding(0.0f, 3.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SButton)
					.HAlign(HAlign_Left)
					.OnClicked(this, &SSDQ_DialoguePreview::OnChooseOptionClicked, OptionGuid)
					[
						SNew(STextBlock)
						.Text(FText::Format(LOCTEXT("OptionLine", "{0}. {1}{2}"),
							FText::AsNumber(OptionIndex + 1),
							Option.OptionText.IsEmpty() ? SDQ_ED_LOC("Label_NoText", "(no text)") : Option.OptionText,
							bLinked ? FText::GetEmpty() : SDQ_ED_LOC("Preview_EndsHere", "   (ends the dialogue)")))
					]
				]
			];

			for (const FInstancedStruct& Condition : Option.ShowConditions)
			{
				AddText(FText::Format(SDQ_ED_LOC("Preview_ShowIf", "Shown if: {0}"), SGraphNode_SDQ::GetStructDisplayName(Condition)), TEXT("SDQ.Chip.Condition.Text"), TEXT("SmallFont"), 0.0f);
			}
			for (const FInstancedStruct& Condition : Option.EnableConditions)
			{
				AddText(FText::Format(SDQ_ED_LOC("Preview_EnabledIf", "Enabled if: {0}"), SGraphNode_SDQ::GetStructDisplayName(Condition)), TEXT("SDQ.Chip.Lock.Text"), TEXT("SmallFont"), 0.0f);
			}
			if (!Option.EnableConditions.IsEmpty() && !Option.LockedReasonText.IsEmpty())
			{
				AddText(FText::Format(SDQ_ED_LOC("Preview_LockedReason", "If locked: {0}"), Option.LockedReasonText), TEXT("SDQ.Chip.Lock.Text"), TEXT("SmallFont"), 0.0f);
			}
			for (const FInstancedStruct& Action : Option.OnSelectActions)
			{
				AddText(FText::Format(SDQ_ED_LOC("Preview_RunsAction", "Runs: {0}"), SGraphNode_SDQ::GetStructDisplayName(Action)), TEXT("SDQ.Chip.Action.Text"), TEXT("SmallFont"), 0.0f);
			}
		}

		// Runtime fallback: when no option is visible (either no options, or all conditional options are hidden), fall back to Next.
		if (VisibleOptionCount == 0)
		{
			if (!Node->DialogueOptions.IsEmpty())
			{
				AddText(SDQ_ED_LOC("Preview_AllOptionsHidden", "(All options are conditional and hidden; falling back to Next.)"), TEXT("SDQ.Text.Muted"), TEXT("SmallFont"), 2.0f);
			}

			const bool bHasNext = ResolveTarget(Node->GetNextPin()) != nullptr;
			ContentBox->AddSlot().AutoHeight().Padding(0.0f, 4.0f)
			[
				SNew(SButton)
				.HAlign(HAlign_Left)
				.Text(bHasNext ? SDQ_ED_LOC("Preview_Continue", "Continue >") : SDQ_ED_LOC("Preview_EndDialogue", "End dialogue"))
				.OnClicked(this, &SSDQ_DialoguePreview::OnContinueClicked)
			];
		}
	}

	// Trail
	if (!History.IsEmpty() || bEnded || bCycleDetected)
	{
		const FString AutoSuffix = SDQ_ED_LOC("Preview_AutoSuffix", " (auto)").ToString();
		FString Trail = bHistoryTruncated ? SDQ_ED_LOC("Preview_TrailTruncated", "...  >  ").ToString() : FString();
		bool bHasTrailItems = false;

		for (const FStep& Step : History)
		{
			const USDQ_EditorGraphNode* TrailNode = FindNode(Step.NodeModelGuid);
			if (!TrailNode) continue;
			if (bHasTrailItems) Trail += TEXT("  >  ");
			Trail += TrailNode->DialogueNodeID.ToString();
			if (Step.bAutoSkipped) Trail += AutoSuffix;
			bHasTrailItems = true;
		}
		if (bEnded)
		{
			if (bHasTrailItems) Trail += TEXT("  >  ");
			Trail += SDQ_ED_LOC("Preview_EndTrail", "[End]").ToString();
		}
		else if (bCycleDetected)
		{
			if (bHasTrailItems) Trail += TEXT("  >  ");
			Trail += SDQ_ED_LOC("Preview_CycleTrail", "[Cycle!]").ToString();
		}

		ContentBox->AddSlot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Trail))
			.AutoWrapText(true)
			.Font(FAppStyle::GetFontStyle("SmallFont"))
			.ColorAndOpacity(FSlateColor(Col(bCycleDetected ? TEXT("SDQ.Severity.Error") : TEXT("SDQ.Text.Muted"))))
		];
	}
}

#undef LOCTEXT_NAMESPACE
