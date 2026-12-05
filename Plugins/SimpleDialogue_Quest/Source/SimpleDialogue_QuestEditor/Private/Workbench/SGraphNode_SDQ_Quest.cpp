// Copyright @Xilan

// Quest-stage body of SGraphNode_SDQ: target NPC banner, directive card, enter actions, failure conditions,
// transition rows (each with its own output pin) and the timeout row.

#include "Workbench/SGraphNode_SDQ.h"

#include "Localization/SDQ_EditorLoc.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "Workbench/Widgets/SDQ_NodeStructGetters.h"
#include "Workbench/Widgets/SDQ_NodeWidgetHelpers.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"

#define LOCTEXT_NAMESPACE "SGraphNode_SDQ_Quest"

namespace SDQQuestBodyInternal
{
	static FText DescribeLinkedStage(const UEdGraphPin* Pin, const FText& UnlinkedText)
	{
		if (!Pin || Pin->LinkedTo.IsEmpty() || !Pin->LinkedTo[0]) return UnlinkedText;
		const USDQ_EditorGraphNode* Target = Cast<USDQ_EditorGraphNode>(Pin->LinkedTo[0]->GetOwningNode());
		if (!Target) return UnlinkedText;
		return Target->QuestStageTag.IsValid() ? FText::FromName(Target->QuestStageTag.GetTagName()) : SDQ_ED_LOC("Label_TargetStage", "<Target Stage>");
	}
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateQuestBodyWidget(USDQ_EditorGraphNode* Node)
{
	using namespace SDQNodeUI;

	const TWeakObjectPtr<USDQ_EditorGraphNode> WeakNode(Node);
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// 0. Target NPC banner
	if (IsValid(Node->StageTargetNPC))
	{
		const FText NpcName = !Node->StageTargetNPC->DisplayName.IsEmpty() ? Node->StageTargetNPC->DisplayName : FText::FromString(Node->StageTargetNPC->GetName());
		Box->AddSlot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				MakeCard(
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
							.Image(FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.NPC")))
							.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Accent.Quest"))))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::Format(SDQ_ED_LOC("Label_TargetNPCFmt", "Target NPC: {0}"), NpcName))
						.Font(FAppStyle::GetFontStyle("SmallFontBold"))
						.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Primary"))))
					],
					TEXT("SDQ.Surface.1"), FMargin(6.0f, 3.0f))
			];
	}

	// 1. Directive card
	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 5.0f)
		[
			MakeStripeCard(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SBox)
						.WidthOverride(12.0f)
						.HeightOverride(12.0f)
						[
							SNew(SImage)
							.Image(FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.Quest")))
							.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Accent.Quest"))))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						MakeSectionLabel(SDQ_ED_LOC("Section_Directive", "Stage Directive"), TEXT("SDQ.Accent.Quest"))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.HAlign(HAlign_Right)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
						.Text(SDQ_ED_LOC("Title_ShiftEnter", "(Shift+Enter newline)"))
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Muted"))))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SMultiLineEditableTextBox)
					.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
					.Text(Node->ShortDirective)
					.AutoWrapText(true)
					.HintText(SDQ_ED_LOC("Hint_Directive", "Enter quest directive for this stage..."))
					.OnTextCommitted(this, &SGraphNode_SDQ::OnDirectiveTextCommitted)
					.ModiferKeyForNewLine(EModifierKey::Shift)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Visibility(this, &SGraphNode_SDQ::GetCompactVisibility)
					.Text(Node->ShortDirective.IsEmpty() ? SDQ_ED_LOC("Label_NoText", "(no text)") : Node->ShortDirective)
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Secondary"))))
				],
				TEXT("SDQ.Accent.Quest"))
		];

	// 2. Stage enter actions, 3. failure conditions
	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 4.0f)
		[
			CreateInstancedStructListWidget(
				SDQ_ED_LOC("Section_StageActions", "Stage Enter Actions"),
				SDQStructGetters::QuestEnterActions(WeakNode),
				ESDQ_StructListKind::Action,
				SDQ_ED_LOC("Btn_AddAction", "+ Action"),
				TEXT("QuestEnter"))
		];
	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 4.0f)
		[
			CreateInstancedStructListWidget(
				SDQ_ED_LOC("Section_StageFailure", "Failure Conditions"),
				SDQStructGetters::QuestFailureConditions(WeakNode),
				ESDQ_StructListKind::FailureCondition,
				SDQ_ED_LOC("Btn_AddFailureCond", "+ Failure Cond"),
				TEXT("QuestFail"))
		];

	// 4. Transitions header
	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("TransitionsHeaderFmt", "{0} ({1})"), SDQ_ED_LOC("Section_Transitions", "Transitions"), FText::AsNumber(Node->QuestTransitions.Num())))
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Wire.Transition"))))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			[
				SNew(SButton)
				.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(0.0f))
				.ToolTipText(SDQ_ED_TIP("Menu_AddTransitionAction", "Adds a new transition branch and output pin to this quest stage."))
				.OnClicked(this, &SGraphNode_SDQ::OnAddTransitionClicked)
				[
					MakeChip(SDQ_ED_LOC("Btn_AddTransition", "+ Transition"), TEXT("SDQ.Chip.Lock"), TEXT("SDQ.Chip.Lock.Text"), FAppStyle::GetBrush("Icons.Plus"))
				]
			]
		];

	for (int32 TransitionIdx = 0; TransitionIdx < Node->QuestTransitions.Num(); ++TransitionIdx)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[CreateQuestTransitionRow(Node, TransitionIdx)];
	}

	// 5. Timeout row (limit + Timeout pin)
	const UEdGraphPin* TimeoutPin = Node->GetTimeoutPin();
	const FText TimeoutTargetText = SDQQuestBodyInternal::DescribeLinkedStage(TimeoutPin, SDQ_ED_LOC("Label_UnlinkedFail", "Fail (Unlinked)"));
	const bool bTimeoutLinked = TimeoutPin && !TimeoutPin->LinkedTo.IsEmpty();

	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			MakeCard(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(12.0f)
					.HeightOverride(12.0f)
					[
						SNew(SImage)
						.Image(FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.Timer")))
						.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Wire.Timeout"))))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					MakeSectionLabel(SDQ_ED_LOC("Label_TimeoutFlow", "Timeout"), TEXT("SDQ.Wire.Timeout"))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(TimeoutTargetText)
					.Font(bTimeoutLinked ? FAppStyle::GetFontStyle("SmallFontBold") : FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(Col(bTimeoutLinked ? TEXT("SDQ.Text.Primary") : TEXT("SDQ.Text.Muted"))))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f, 2.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(SDQ_ED_LOC("Header_TimeLimit", "Time:"))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Secondary"))))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
					.WidthOverride(58.0f)
					[
						SNew(SNumericEntryBox<float>)
						.Value(Node->TimeLimit)
						.MinValue(0.0f)
						.MinSliderValue(0.0f)
						.AllowSpin(false)
						.Font(FAppStyle::GetFontStyle("SmallFont"))
						.ToolTipText(SDQ_ED_TIP("Header_TimeLimit", "Stage time limit in seconds (0 = infinite)"))
						.OnValueCommitted(this, &SGraphNode_SDQ::OnTimeLimitValueCommitted)
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Visibility(this, &SGraphNode_SDQ::GetCompactVisibility)
					.Text(FText::AsNumber(Node->TimeLimit, &FNumberFormattingOptions::DefaultNoGrouping()))
					.Font(FAppStyle::GetFontStyle("SmallFontBold"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Primary"))))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(2.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(SDQ_ED_LOC("Label_Sec", "s"))
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Secondary"))))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f, 0.0f, 0.0f)
				[
					TimeoutPin ? MakePinSlot(TimeoutPin->PinName) : SNullWidget::NullWidget
				],
				TEXT("SDQ.Surface.1"), FMargin(6.0f, 4.0f))
		];

	return Box;
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateQuestTransitionRow(USDQ_EditorGraphNode* Node, int32 TransitionIndex)
{
	using namespace SDQNodeUI;

	const FSDQ_QuestTransition& Transition = Node->QuestTransitions[TransitionIndex];
	const FGuid TransitionGuid = Transition.TransitionGuid;
	const UEdGraphPin* TransitionPin = Node->FindTransitionPin(TransitionGuid);
	const FText TargetText = SDQQuestBodyInternal::DescribeLinkedStage(TransitionPin, SDQ_ED_LOC("Label_Unlinked", "(not linked)"));
	const bool bLinked = TransitionPin && !TransitionPin->LinkedTo.IsEmpty();

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 5.0f, 0.0f)
		[
			MakeChip(FText::Format(LOCTEXT("TransitionIdxFmt", "#{0}"), FText::AsNumber(TransitionIndex + 1)), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Wire.Transition"))
		];
	Row->AddSlot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(TargetText)
			.Font(bLinked ? FAppStyle::GetFontStyle("SmallFontBold") : FAppStyle::GetFontStyle("SmallFont"))
			.ColorAndOpacity(FSlateColor(Col(bLinked ? TEXT("SDQ.Text.Primary") : TEXT("SDQ.Text.Muted"))))
		];
	if (!Transition.Conditions.IsEmpty())
	{
		Row->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				MakeChip(FText::Format(SDQ_ED_LOC("Chip_Cond", "Cond x{0}"), FText::AsNumber(Transition.Conditions.Num())), TEXT("SDQ.Chip.Condition"), TEXT("SDQ.Chip.Condition.Text"), FAppStyle::GetBrush("Icons.Filter"), SDQ_ED_TIP("Chip_TransitionCond", "All conditions must pass for this transition (edit them in Details)"))
			];
	}
	Row->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(SButton)
			.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin(1.0f))
			.ToolTipText(SDQ_ED_TIP("Btn_DeleteTransition", "Delete this transition"))
			.OnClicked(this, &SGraphNode_SDQ::OnRemoveTransitionClicked, TransitionGuid)
			[
				SNew(SBox)
				.WidthOverride(12.0f)
				.HeightOverride(12.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Delete"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Icon.Delete"))))
				]
			]
		];
	Row->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(6.0f, 0.0f, 0.0f, 0.0f)
		[
			TransitionPin ? MakePinSlot(TransitionPin->PinName) : SNullWidget::NullWidget
		];

	return MakeCard(Row, TEXT("SDQ.Surface.1"), FMargin(5.0f, 4.0f));
}

#undef LOCTEXT_NAMESPACE
