// Copyright @Xilan

// Dialogue-node body of SGraphNode_SDQ: speech card, presentation chips, enter actions, option rows (each with its own
// output pin) and the "continue" (Next) row.

#include "Workbench/SGraphNode_SDQ.h"

#include "Animation/AnimMontage.h"
#include "Data/SDQ_QuestAsset.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Sound/SoundBase.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/Style/SDQ_EditorStyle.h"
#include "Workbench/Widgets/SDQ_NodeStructGetters.h"
#include "Workbench/Widgets/SDQ_NodeWidgetHelpers.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

#define LOCTEXT_NAMESPACE "SGraphNode_SDQ_Dialogue"

namespace SDQDialogueBodyInternal
{
	static FText MakeSnippet(const FText& Source, const FText& EmptyFallback, int32 MaxChars = 90)
	{
		FString Text = Source.ToString();
		Text.ReplaceInline(TEXT("\r"), TEXT(""));
		Text.ReplaceInline(TEXT("\n"), TEXT(" "));
		if (Text.IsEmpty()) return EmptyFallback;
		if (Text.Len() > MaxChars) Text = Text.Left(MaxChars) + TEXT("...");
		return FText::FromString(Text);
	}
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateDialogueBodyWidget(USDQ_EditorGraphNode* Node)
{
	using namespace SDQNodeUI;

	const TWeakObjectPtr<USDQ_EditorGraphNode> WeakNode(Node);
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

	// 1. Speech card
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
							.Image(FAppStyle::GetBrush("Icons.Comment"))
							.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Accent.Dialogue"))))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						MakeSectionLabel(SDQ_ED_LOC("Section_Speech", "Speech"), TEXT("SDQ.Accent.Dialogue"))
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
					.Text(Node->DialogueText)
					.AutoWrapText(true)
					.HintText(SDQ_ED_LOC("Hint_DialogueText", "Enter dialogue lines..."))
					.OnTextCommitted(this, &SGraphNode_SDQ::OnDialogueTextCommitted)
					.ModiferKeyForNewLine(EModifierKey::Shift)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Visibility(this, &SGraphNode_SDQ::GetCompactVisibility)
					.Text(SDQDialogueBodyInternal::MakeSnippet(Node->DialogueText, SDQ_ED_LOC("Label_NoText", "(no text)")))
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Secondary"))))
				],
				TEXT("SDQ.Accent.Dialogue"))
		];

	// 2. Presentation chips (voice / montage / emotion) - only shown when something is set
	if (Node->VoiceSound || Node->SpeakerMontage || Node->EmotionTag.IsValid())
	{
		TSharedRef<SHorizontalBox> PresBox = SNew(SHorizontalBox);
		auto AddPres = [&PresBox](const TSharedRef<SWidget>& Chip)
		{
			PresBox->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)[Chip];
		};
		if (Node->VoiceSound)
		{
			AddPres(MakeChip(FText::Format(SDQ_ED_LOC("Badge_VoiceFmt", "Voice: {0}"), FText::FromString(Node->VoiceSound->GetName())), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Chip.Neutral.Text")));
		}
		if (Node->SpeakerMontage)
		{
			AddPres(MakeChip(FText::Format(SDQ_ED_LOC("Badge_MontageFmt", "Montage: {0}"), FText::FromString(Node->SpeakerMontage->GetName())), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Chip.Neutral.Text")));
		}
		if (Node->EmotionTag.IsValid())
		{
			AddPres(MakeChip(FText::Format(SDQ_ED_LOC("Badge_EmotionFmt", "Emotion: {0}"), FText::FromName(Node->EmotionTag.GetTagName())), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Chip.Neutral.Text")));
		}
		Box->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)[PresBox];
	}

	// 3. Enter actions
	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 5.0f)
		[
			CreateInstancedStructListWidget(
				SDQ_ED_LOC("Section_EnterActions", "Enter Actions"),
				SDQStructGetters::DialogueEnterActions(WeakNode),
				ESDQ_StructListKind::Action,
				SDQ_ED_LOC("Btn_AddAction", "+ Action"),
				TEXT("EnterActions"))
		];

	// 4. Options header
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
				.Text(FText::Format(LOCTEXT("OptionsHeaderFmt", "{0} ({1})"), SDQ_ED_LOC("Section_Options", "Options"), FText::AsNumber(Node->DialogueOptions.Num())))
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Wire.Option"))))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.HAlign(HAlign_Right)
			[
				SNew(SButton)
				.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(0.0f))
				.ToolTipText(SDQ_ED_TIP("Btn_AddOption", "Add player choice option"))
				.OnClicked(this, &SGraphNode_SDQ::OnAddOptionClicked)
				[
					MakeChip(SDQ_ED_LOC("Btn_AddOption", "+ Option"), TEXT("SDQ.Chip.Lock"), TEXT("SDQ.Chip.Lock.Text"), FAppStyle::GetBrush("Icons.Plus"))
				]
			]
		];

	for (int32 OptionIdx = 0; OptionIdx < Node->DialogueOptions.Num(); ++OptionIdx)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 2.0f)[CreateDialogueOptionRow(Node, OptionIdx)];
	}

	// 5. "Continue" row (Next pin): runtime only ignores Next when not AutoSkip AND at least one unconditional option exists.
	bool bHasUnconditionalOption = false;
	for (const FSDQ_DialogueOption& Candidate : Node->DialogueOptions)
	{
		if (Candidate.ShowConditions.IsEmpty())
		{
			bHasUnconditionalOption = true;
			break;
		}
	}
	const bool bNextIgnored = !Node->bAutoSkip && bHasUnconditionalOption;
	const bool bNextFallback = !Node->bAutoSkip && !Node->DialogueOptions.IsEmpty() && !bHasUnconditionalOption;

	FText NextLabelText;
	FText NextTooltipText;
	if (Node->bAutoSkip)
	{
		NextLabelText = SDQ_ED_LOC("Label_NextActiveAutoSkip", "Next (auto-skip)");
		NextTooltipText = SDQ_ED_TIP("Label_NextActiveAutoSkip", "Auto-skip nodes always jump directly through Next.");
	}
	else if (bNextIgnored)
	{
		NextLabelText = SDQ_ED_LOC("Label_NextIgnored", "Next (ignored: unconditional option exists)");
		NextTooltipText = SDQ_ED_TIP("Label_NextIgnored", "This node has an unconditional option, so the runtime never falls back to Next.");
	}
	else if (bNextFallback)
	{
		NextLabelText = SDQ_ED_LOC("Label_NextFallback", "Next (fallback)");
		NextTooltipText = SDQ_ED_TIP("Label_NextFallback", "Used at runtime if every conditional option is hidden.");
	}
	else
	{
		NextLabelText = SDQ_ED_LOC("Label_NextFlow", "Next");
		NextTooltipText = SDQ_ED_TIP("Label_NextFlow", "Used when the node has no options.");
	}

	const UEdGraphPin* NextPin = Node->GetNextPin();
	const USDQ_EditorGraphNode* NextTarget = (NextPin && !NextPin->LinkedTo.IsEmpty() && NextPin->LinkedTo[0])
		? Cast<USDQ_EditorGraphNode>(NextPin->LinkedTo[0]->GetOwningNode())
		: nullptr;
	const FText NextTargetText = NextTarget ? FText::FromName(NextTarget->DialogueNodeID) : SDQ_ED_LOC("Label_DialogueEnd", "End of Dialogue");

	Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 4.0f, 0.0f, 0.0f)
		[
			SNew(SBorder)
			.BorderImage(CardBrush())
			.BorderBackgroundColor(Col(TEXT("SDQ.Surface.1")))
			.ColorAndOpacity(bNextIgnored ? Col(TEXT("SDQ.Tint.Dimmed")) : FLinearColor::White)
			.Padding(FMargin(6.0f, 4.0f))
			.ToolTipText(NextTooltipText)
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
						.Image(FAppStyle::GetBrush("Icons.ArrowRight"))
						.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Wire.Next"))))
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					MakeSectionLabel(NextLabelText, TEXT("SDQ.Wire.Next"))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(NextTargetText)
					.Font(NextTarget ? FAppStyle::GetFontStyle("SmallFontBold") : FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(Col(NextTarget ? TEXT("SDQ.Text.Primary") : TEXT("SDQ.Text.Muted"))))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(6.0f, 0.0f, 0.0f, 0.0f)
				[
					NextPin ? MakePinSlot(NextPin->PinName) : SNullWidget::NullWidget
				]
			]
		];

	return Box;
}

TSharedRef<SWidget> SGraphNode_SDQ::CreateDialogueOptionRow(USDQ_EditorGraphNode* Node, int32 OptionIndex)
{
	using namespace SDQNodeUI;

	const FSDQ_DialogueOption& Option = Node->DialogueOptions[OptionIndex];
	const FGuid OptionGuid = Option.OptionGuid;
	const TWeakObjectPtr<USDQ_EditorGraphNode> WeakNode(Node);
	const UEdGraphPin* OptionPin = Node->FindOptionPin(OptionGuid);
	const FSectionKey ExpandKey = MakeSectionKey(Node->ModelGuid, FName(*FString::Printf(TEXT("Opt_%s"), *OptionGuid.ToString(EGuidFormats::Digits))));

	// Status chips: always visible (also when compact) so designers can scan option behaviour at a glance.
	TSharedRef<SHorizontalBox> Chips = SNew(SHorizontalBox);
	auto AddChip = [&Chips](const TSharedRef<SWidget>& Chip)
	{
		Chips->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 3.0f, 0.0f)[Chip];
	};
	if (!Option.ShowConditions.IsEmpty())
	{
		AddChip(MakeChip(FText::Format(SDQ_ED_LOC("Chip_Cond", "Cond x{0}"), FText::AsNumber(Option.ShowConditions.Num())), TEXT("SDQ.Chip.Condition"), TEXT("SDQ.Chip.Condition.Text"), FAppStyle::GetBrush("Icons.Filter"), SDQ_ED_TIP("Chip_Cond", "Shown only when all show-conditions pass")));
	}
	if (!Option.EnableConditions.IsEmpty())
	{
		AddChip(MakeChip(SDQ_ED_LOC("Chip_Locked", "Locked"), TEXT("SDQ.Chip.Lock"), TEXT("SDQ.Chip.Lock.Text"), FAppStyle::GetBrush("Icons.Lock"),
			Option.LockedReasonText.IsEmpty() ? SDQ_ED_TIP("Chip_Locked", "Locked until all enable-conditions pass") : Option.LockedReasonText));
	}
	if (!Option.OnSelectActions.IsEmpty())
	{
		AddChip(MakeChip(FText::Format(SDQ_ED_LOC("Chip_Act", "Act x{0}"), FText::AsNumber(Option.OnSelectActions.Num())), TEXT("SDQ.Chip.Action"), TEXT("SDQ.Chip.Action.Text"), FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.Action")), SDQ_ED_TIP("Chip_Act", "Actions executed when this option is chosen")));
	}
	if (Option.bTrackReadState)
	{
		AddChip(MakeChip(FText::GetEmpty(), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Chip.Neutral.Text"), FAppStyle::GetBrush("Icons.Check"), SDQ_ED_TIP("Chip_Read", "Read state is tracked for this option")));
	}
	if (Option.RelatedQuestAsset)
	{
		AddChip(MakeChip(FText::GetEmpty(), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Chip.Neutral.Text"), FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Icon.Quest")), FText::Format(SDQ_ED_TIP("Chip_Quest", "Related quest: {0}"), FText::FromString(Option.RelatedQuestAsset->GetName()))));
	}

	// Expanded details (visibility toggled directly by MakeSectionToggle; outer SBox hides in compact mode)
	TSharedRef<SVerticalBox> Details = SNew(SVerticalBox);
	Details->AddSlot().AutoHeight().Padding(2.0f, 3.0f, 0.0f, 2.0f)
		[
			CreateInstancedStructListWidget(SDQ_ED_LOC("Section_Conditions", "Show Conditions"), SDQStructGetters::OptionShowConditions(WeakNode, OptionGuid), ESDQ_StructListKind::Condition, SDQ_ED_LOC("Btn_AddCondition", "+ Condition"), FName(*FString::Printf(TEXT("OptCond_%s"), *OptionGuid.ToString(EGuidFormats::Digits))))
		];
	Details->AddSlot().AutoHeight().Padding(2.0f, 2.0f)
		[
			CreateInstancedStructListWidget(SDQ_ED_LOC("Section_EnableConditions", "Enable Conditions"), SDQStructGetters::OptionEnableConditions(WeakNode, OptionGuid), ESDQ_StructListKind::Condition, SDQ_ED_LOC("Btn_AddCondition", "+ Condition"), FName(*FString::Printf(TEXT("OptEnable_%s"), *OptionGuid.ToString(EGuidFormats::Digits))))
		];
	Details->AddSlot().AutoHeight().Padding(2.0f, 2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(SDQ_ED_LOC("Label_LockedReason", "Locked reason"))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Chip.Lock.Text"))))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SEditableTextBox)
				.Text(Option.LockedReasonText)
				.HintText(SDQ_ED_LOC("Hint_LockedReason", "Shown when the option is locked..."))
				.OnTextCommitted(this, &SGraphNode_SDQ::OnOptionLockedReasonCommitted, OptionGuid)
			]
		];
	Details->AddSlot().AutoHeight().Padding(2.0f, 2.0f)
		[
			SNew(SCheckBox)
			.IsChecked(Option.bTrackReadState ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged(this, &SGraphNode_SDQ::OnOptionTrackReadToggled, OptionGuid)
			.ToolTipText(SDQ_ED_TIP("Label_TrackRead", "Record whether the player has chosen this option and show the read marker in the UI."))
			[
				SNew(STextBlock)
				.Text(SDQ_ED_LOC("Label_TrackRead", "Track read state"))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Secondary"))))
			]
		];
	Details->AddSlot().AutoHeight().Padding(2.0f, 2.0f)
		[
			CreateInstancedStructListWidget(SDQ_ED_LOC("Section_SelectActions", "On Select"), SDQStructGetters::OptionSelectActions(WeakNode, OptionGuid), ESDQ_StructListKind::Action, SDQ_ED_LOC("Btn_AddAction", "+ Action"), FName(*FString::Printf(TEXT("OptAct_%s"), *OptionGuid.ToString(EGuidFormats::Digits))))
		];

	return MakeCard(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 3.0f, 0.0f)
			[
				MakeSectionToggle(ExpandKey, Details)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 5.0f, 0.0f)
			[
				MakeChip(FText::Format(LOCTEXT("OptionIdxFmt", "#{0}"), FText::AsNumber(OptionIndex + 1)), TEXT("SDQ.Chip.Neutral"), TEXT("SDQ.Wire.Option"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SEditableTextBox)
					.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
					.Text(Option.OptionText)
					.HintText(SDQ_ED_LOC("Hint_OptionText", "Enter player option text..."))
					.OnTextCommitted(this, &SGraphNode_SDQ::OnOptionTextCommitted, OptionGuid)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Visibility(this, &SGraphNode_SDQ::GetCompactVisibility)
					.Text(SDQDialogueBodyInternal::MakeSnippet(Option.OptionText, SDQ_ED_LOC("Label_NoText", "(no text)"), 60))
					.Font(FAppStyle::GetFontStyle("NormalFont"))
					.ColorAndOpacity(FSlateColor(Col(TEXT("SDQ.Text.Primary"))))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(5.0f, 0.0f, 0.0f, 0.0f)
			[
				Chips
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SButton)
				.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(1.0f))
				.ToolTipText(SDQ_ED_TIP("Btn_DeleteOption", "Delete this dialogue option"))
				.OnClicked(this, &SGraphNode_SDQ::OnRemoveOptionClicked, OptionGuid)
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
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				OptionPin ? MakePinSlot(OptionPin->PinName) : SNullWidget::NullWidget
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.Visibility(this, &SGraphNode_SDQ::GetFullVisibility)
			[
				Details
			]
		],
		TEXT("SDQ.Surface.1"), FMargin(5.0f, 4.0f));
}

#undef LOCTEXT_NAMESPACE
