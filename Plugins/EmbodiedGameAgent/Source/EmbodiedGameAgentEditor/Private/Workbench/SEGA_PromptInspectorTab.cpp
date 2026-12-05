// Copyright Cooker Project. All Rights Reserved.

#include "Workbench/SEGA_PromptInspectorTab.h"

#include "HAL/PlatformApplicationMisc.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

namespace EGA_PromptInspectorUIInternal
{
	static FLinearColor ColorPanelBg() { return FLinearColor(0.05f, 0.06f, 0.09f, 1.0f); }
	static FLinearColor ColorCardBg() { return FLinearColor(0.09f, 0.11f, 0.16f, 1.0f); }
	static FLinearColor ColorToolbarBg() { return FLinearColor(0.08f, 0.10f, 0.14f, 1.0f); }
	static FLinearColor ColorIsolationBannerBg() { return FLinearColor(0.06f, 0.23f, 0.17f, 1.0f); }
	static FLinearColor ColorIsolationWarnBg() { return FLinearColor(0.32f, 0.18f, 0.06f, 1.0f); }
	static FLinearColor ColorTabIdle() { return FLinearColor(0.15f, 0.19f, 0.27f, 1.0f); }
	static FLinearColor ColorTabSelected() { return FLinearColor(0.12f, 0.54f, 0.43f, 1.0f); }
	static FLinearColor ColorPrimaryBtn() { return FLinearColor(0.14f, 0.46f, 0.72f, 1.0f); }
	static FLinearColor ColorSecondaryBtn() { return FLinearColor(0.18f, 0.22f, 0.31f, 1.0f); }
	static FLinearColor ColorRowFailTint() { return FLinearColor(0.24f, 0.09f, 0.10f, 0.55f); }
	static FLinearColor ColorRowNormalTint() { return FLinearColor(0.11f, 0.14f, 0.20f, 0.45f); }
	static FLinearColor ColorEditorBg() { return FLinearColor(0.04f, 0.05f, 0.08f, 1.0f); }

	static FLinearColor ColorTextPrimary() { return FLinearColor(0.95f, 0.97f, 1.0f, 1.0f); }
	static FLinearColor ColorTextMuted() { return FLinearColor(0.67f, 0.74f, 0.85f, 1.0f); }
	static FLinearColor ColorAccentOk() { return FLinearColor(0.34f, 0.94f, 0.66f, 1.0f); }
	static FLinearColor ColorAccentInfo() { return FLinearColor(0.48f, 0.86f, 1.0f, 1.0f); }
	static FLinearColor ColorAccentWarn() { return FLinearColor(0.98f, 0.78f, 0.32f, 1.0f); }
	static FLinearColor ColorAccentErr() { return FLinearColor(0.96f, 0.42f, 0.44f, 1.0f); }

	static const FString AllFilterToken = TEXT("All");

	static FString ExtractShortTime(const FString& TimestampUtc)
	{
		if (TimestampUtc.IsEmpty()) return TEXT("--:--:--");
		int32 TIndex = INDEX_NONE;
		if (TimestampUtc.FindChar(TEXT('T'), TIndex) && TIndex + 1 < TimestampUtc.Len())
		{
			FString TimePart = TimestampUtc.Mid(TIndex + 1);
			TimePart.RemoveFromEnd(TEXT("Z"));
			int32 DotIndex = INDEX_NONE;
			if (TimePart.FindChar(TEXT('.'), DotIndex)) TimePart = TimePart.Left(DotIndex);
			return TimePart;
		}
		return TimestampUtc.Left(19);
	}

	static FString MakeSingleLinePreview(const FString& InText, int32 MaxChars)
	{
		if (InText.IsEmpty()) return TEXT("-");
		FString Clean = InText;
		Clean.ReplaceInline(TEXT("\r\n"), TEXT(" "));
		Clean.ReplaceInline(TEXT("\n"), TEXT(" "));
		Clean.ReplaceInline(TEXT("\r"), TEXT(" "));
		Clean.ReplaceInline(TEXT("\t"), TEXT(" "));
		Clean.TrimStartAndEndInline();
		if (Clean.IsEmpty()) return TEXT("-");
		if (Clean.Len() > MaxChars) return Clean.Left(MaxChars) + TEXT("...");
		return Clean;
	}

	static FString FormatSessionFileLabel(const FString& FilePath)
	{
		const FString CleanName = FPaths::GetCleanFilename(FilePath);
		const bool bIsLegacyTelemetry = FilePath.Contains(TEXT("Telemetry"), ESearchCase::IgnoreCase)
			&& !FilePath.Contains(TEXT("PromptInspector"), ESearchCase::IgnoreCase);
		return bIsLegacyTelemetry
			? FString::Printf(TEXT("[Legacy Telemetry] %s"), *CleanName)
			: FString::Printf(TEXT("[PromptInspector] %s"), *CleanName);
	}

	static bool RecordMatchesKeyword(const FEGA_PromptInspectRecord& Record, const FString& Keyword)
	{
		if (Keyword.IsEmpty()) return true;
		if (Record.NPCId.ToString().Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.SubjectKey.ToString().Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.TaskType.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.ModelName.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.BackendName.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.AccountLabel.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.ParsedToolName.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.ParsedSpeech.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.SystemPrompt.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.UserPrompt.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.ExactWirePrompt.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.RawResponse.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		if (Record.ErrorMessage.Contains(Keyword, ESearchCase::IgnoreCase)) return true;
		return false;
	}

	static int32 ViewModeToIndex(EEGA_PromptInspectViewMode Mode)
	{
		switch (Mode)
		{
		case EEGA_PromptInspectViewMode::ExactWirePrompt: return 1;
		case EEGA_PromptInspectViewMode::ResponseAndTool: return 2;
		case EEGA_PromptInspectViewMode::FullSlotPrompt:
		default: return 0;
		}
	}
}

SEGA_PromptInspectorTab::~SEGA_PromptInspectorTab()
{
	if (RecordCapturedHandle.IsValid())
	{
		FEGA_PromptInspectorRecorder::Get().OnPromptRecordCaptured().Remove(RecordCapturedHandle);
		RecordCapturedHandle.Reset();
	}
}

void SEGA_PromptInspectorTab::Construct(const FArguments& InArgs)
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	SelectedNpcFilter = MakeShared<FString>(EGA_PromptInspectorUIInternal::AllFilterToken);
	SelectedTaskTypeFilter = MakeShared<FString>(EGA_PromptInspectorUIInternal::AllFilterToken);

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorPanelBg())
		.Padding(FMargin(10.0f))
		[
			SNew(SVerticalBox)

			// 1. Top Header Bar (Isolation Badge + Quick Actions)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				BuildTopHeaderBar()
			]

			// 2. Filter Toolbar (Session / NPC / TaskType / Search / Auto-Follow)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				BuildFilterToolbar()
			]

			// 3. Split Body (Turn List | Prompt & Response Viewer)
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SSplitter)
				.Orientation(Orient_Horizontal)
				+ SSplitter::Slot()
				.Value(0.36f)
				[
					BuildLeftTurnListPane()
				]
				+ SSplitter::Slot()
				.Value(0.64f)
				[
					BuildRightDetailPane()
				]
			]
		]
	];

	RecordCapturedHandle = FEGA_PromptInspectorRecorder::Get().OnPromptRecordCaptured().AddSP(
		this,
		&SEGA_PromptInspectorTab::HandleLiveRecordCaptured);

	RefreshAll();
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::BuildTopHeaderBar()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorCardBg())
		.Padding(FMargin(10.0f, 8.0f))
		[
			SNew(SHorizontalBox)

			// Green Isolation Badge
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 10.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorIsolationBannerBg())
				.Padding(FMargin(10.0f, 5.0f))
				[
					SAssignNew(IsolationBadgeText, STextBlock)
					.Text(FText::FromString(TEXT("会话隔离: ON (antigravity-ega-ephemeral) — 仅本地镜像，不污染主会话列表")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorAccentOk())
					.AutoWrapText(true)
				]
			]

			// Refresh Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(EGA_PromptInspectorUIInternal::ColorSecondaryBtn())
				.OnClicked(this, &SEGA_PromptInspectorTab::HandleRefreshClicked)
				.ContentPadding(FMargin(10.0f, 5.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("刷新")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				]
			]

			// Copy Current Prompt Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(EGA_PromptInspectorUIInternal::ColorPrimaryBtn())
				.OnClicked(this, &SEGA_PromptInspectorTab::HandleCopyCurrentPromptClicked)
				.ContentPadding(FMargin(10.0f, 5.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("复制当前 Prompt")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				]
			]

			// Open Latest Markdown Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(EGA_PromptInspectorUIInternal::ColorSecondaryBtn())
				.OnClicked(this, &SEGA_PromptInspectorTab::HandleOpenLatestMarkdownClicked)
				.ContentPadding(FMargin(10.0f, 5.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("打开最新 Markdown")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				]
			]

			// Open Logs Folder Button
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(EGA_PromptInspectorUIInternal::ColorSecondaryBtn())
				.OnClicked(this, &SEGA_PromptInspectorTab::HandleOpenLogsFolderClicked)
				.ContentPadding(FMargin(10.0f, 5.0f))
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("打开日志目录")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				]
			]
		];
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::BuildFilterToolbar()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorToolbarBg())
		.Padding(FMargin(10.0f, 7.0f))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)

				// Session Selector
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Session:")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
				]
				+ SHorizontalBox::Slot()
				.FillWidth(0.34f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					SAssignNew(SessionComboBox, SComboBox<TSharedPtr<FSessionSourceItem>>)
					.OptionsSource(&SessionSources)
					.OnGenerateWidget(this, &SEGA_PromptInspectorTab::GenerateSessionComboWidget)
					.OnSelectionChanged(this, &SEGA_PromptInspectorTab::HandleSessionSelectionChanged)
					[
						SNew(STextBlock)
						.Text(this, &SEGA_PromptInspectorTab::GetSelectedSessionLabel)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
				]

				// NPC Filter
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("NPC:")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
				]
				+ SHorizontalBox::Slot()
				.FillWidth(0.18f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					SAssignNew(NpcFilterComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&NpcFilterOptions)
					.OnGenerateWidget(this, &SEGA_PromptInspectorTab::GenerateStringComboWidget)
					.OnSelectionChanged(this, &SEGA_PromptInspectorTab::HandleNpcFilterChanged)
					[
						SNew(STextBlock)
						.Text(this, &SEGA_PromptInspectorTab::GetSelectedNpcFilterLabel)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
				]

				// TaskType Filter
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(TEXT("Task:")))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
				]
				+ SHorizontalBox::Slot()
				.FillWidth(0.18f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					SAssignNew(TaskTypeFilterComboBox, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&TaskTypeFilterOptions)
					.OnGenerateWidget(this, &SEGA_PromptInspectorTab::GenerateStringComboWidget)
					.OnSelectionChanged(this, &SEGA_PromptInspectorTab::HandleTaskTypeFilterChanged)
					[
						SNew(STextBlock)
						.Text(this, &SEGA_PromptInspectorTab::GetSelectedTaskTypeFilterLabel)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
				]

				// Keyword Search
				+ SHorizontalBox::Slot()
				.FillWidth(0.30f)
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 12.0f, 0.0f)
				[
					SAssignNew(SearchTextBox, SEditableTextBox)
					.HintText(FText::FromString(TEXT("搜索关键词 (Prompt / Speech / Tool / NPC)...")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.OnTextChanged(this, &SEGA_PromptInspectorTab::HandleSearchTextChanged)
				]

				// Auto-Follow Live CheckBox
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(AutoFollowCheckBox, SCheckBox)
					.IsChecked(ECheckBoxState::Checked)
					.OnCheckStateChanged(this, &SEGA_PromptInspectorTab::HandleAutoFollowCheckChanged)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("Auto-Follow Live")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
						.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorAccentInfo())
					]
				]
			]

			// Status Strip
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 5.0f, 0.0f, 0.0f)
			[
				SAssignNew(StatusBannerText, STextBlock)
				.Text(FText::FromString(TEXT("就绪：启动 PIE 后将自动实时接收 EGA LLM 轮次，或从上方 Session 下拉框加载历史 JSONL。")))
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
				.AutoWrapText(true)
			]
		];
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::BuildLeftTurnListPane()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorCardBg())
		.Padding(FMargin(8.0f))
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SAssignNew(TurnCountSummaryText, STextBlock)
				.Text(FText::FromString(TEXT("Turns: 0 / 0")))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
				.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(TurnListView, SListView<TSharedPtr<FEGA_PromptInspectRecord>>)
				.ListItemsSource(&FilteredRecords)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow(this, &SEGA_PromptInspectorTab::HandleGenerateTurnRow)
				.OnSelectionChanged(this, &SEGA_PromptInspectorTab::HandleTurnSelectionChanged)
			]
		];
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::BuildRightDetailPane()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	struct FViewTabDef
	{
		EEGA_PromptInspectViewMode Mode;
		const TCHAR* Label;
	};
	static const FViewTabDef ViewTabs[3] = {
		{ EEGA_PromptInspectViewMode::FullSlotPrompt,	TEXT("Full Prompt (Slot 1-8)") },
		{ EEGA_PromptInspectViewMode::ExactWirePrompt,	TEXT("Exact Wire Prompt") },
		{ EEGA_PromptInspectViewMode::ResponseAndTool,	TEXT("LLM Response & Tool") }
	};

	TSharedRef<SHorizontalBox> ModeBar = SNew(SHorizontalBox);
	for (int32 Idx = 0; Idx < 3; ++Idx)
	{
		const EEGA_PromptInspectViewMode TargetMode = ViewTabs[Idx].Mode;
		ModeBar->AddSlot()
		.AutoWidth()
		.Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SAssignNew(ViewModeButtons[Idx], SButton)
			.ButtonColorAndOpacity_Lambda([this, TargetMode]()
			{
				return ActiveViewMode == TargetMode
					? EGA_PromptInspectorUIInternal::ColorTabSelected()
					: EGA_PromptInspectorUIInternal::ColorTabIdle();
			})
			.OnClicked(this, &SEGA_PromptInspectorTab::HandleSelectViewModeClicked, TargetMode)
			.ContentPadding(FMargin(12.0f, 5.0f))
			[
				SNew(STextBlock)
				.Text(FText::FromString(ViewTabs[Idx].Label))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
				.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextPrimary())
			]
		];
	}

	ModeBar->AddSlot()
	.FillWidth(1.0f)
	.HAlign(HAlign_Right)
	.VAlign(VAlign_Center)
	[
		SAssignNew(TokenStatsText, STextBlock)
		.Text(FText::FromString(TEXT("Prompt: 0 chars (~0 est. tokens)")))
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
		.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorAccentInfo())
	];

	return SNew(SBorder)
		.BorderImage(WhiteBrush)
		.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorCardBg())
		.Padding(FMargin(8.0f))
		[
			SNew(SVerticalBox)

			// View Mode Switcher + Char/Token Counter
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				ModeBar
			]

			// Selected Record Metadata Strip
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(EGA_PromptInspectorUIInternal::ColorToolbarBg())
				.Padding(FMargin(8.0f, 5.0f))
				[
					SAssignNew(RecordMetaSummaryText, STextBlock)
					.Text(FText::FromString(TEXT("请从左侧列表选择任意一轮对话/规划记录以查看完整未转义 Prompt 与回复。")))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
					.AutoWrapText(true)
				]
			]

			// Full Read-Only Selectable & Copyable Multi-Line Prompt Viewer
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SAssignNew(DetailTextBox, SMultiLineEditableTextBox)
				.IsReadOnly(true)
				.AutoWrapText(true)
				.AlwaysShowScrollbars(true)
				.AllowContextMenu(true)
				.SelectAllTextWhenFocused(false)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
				.BackgroundColor(EGA_PromptInspectorUIInternal::ColorEditorBg())
				.ReadOnlyForegroundColor(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				.ForegroundColor(EGA_PromptInspectorUIInternal::ColorTextPrimary())
				.SearchText_Lambda([this]() { return FText::FromString(SearchKeyword); })
				.HintText(FText::FromString(TEXT("暂无选中轮次。启动 PIE 或选择历史 JSONL 后，此处将展示完整可复制的 Prompt / Wire Prompt / 响应内容。")))
			]
		];
}

void SEGA_PromptInspectorTab::RefreshAll()
{
	RebuildSessionSourceList(/*bPreserveSelection=*/true);
	LoadSelectedSessionRecords();
	RebuildFilterCombos();
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/bAutoFollowLive || !SelectedRecord.IsValid());
}

void SEGA_PromptInspectorTab::SelectViewMode(EEGA_PromptInspectViewMode InMode)
{
	ActiveViewMode = InMode;
	UpdateDetailPaneFromSelection();
}

void SEGA_PromptInspectorTab::RebuildSessionSourceList(bool bPreserveSelection)
{
	const bool bHadLiveSelected = !bPreserveSelection
		|| !SelectedSessionSource.IsValid()
		|| SelectedSessionSource->bIsLiveSession;
	const FString PreviouslySelectedPath = SelectedSessionSource.IsValid() ? SelectedSessionSource->FilePath : FString();

	SessionSources.Reset();

	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	const int32 LiveCount = Recorder.GetInMemoryRecordCount();
	const FString LiveSessionId = Recorder.GetActiveSessionId();

	TSharedPtr<FSessionSourceItem> LiveItem = MakeShared<FSessionSourceItem>();
	LiveItem->bIsLiveSession = true;
	LiveItem->DisplayLabel = LiveSessionId.IsEmpty()
		? FString::Printf(TEXT("Live In-Memory Session (%d turns)"), LiveCount)
		: FString::Printf(TEXT("Live In-Memory Session [%s] (%d turns)"), *LiveSessionId, LiveCount);
	SessionSources.Add(LiveItem);

	TArray<FString> DiscoveredFiles;
	Recorder.ListAvailableSessionJsonlFiles(DiscoveredFiles);
	for (const FString& FilePath : DiscoveredFiles)
	{
		TSharedPtr<FSessionSourceItem> FileItem = MakeShared<FSessionSourceItem>();
		FileItem->bIsLiveSession = false;
		FileItem->FilePath = FilePath;
		FileItem->DisplayLabel = EGA_PromptInspectorUIInternal::FormatSessionFileLabel(FilePath);
		SessionSources.Add(FileItem);
	}

	TSharedPtr<FSessionSourceItem> ResolvedSelection = LiveItem;
	if (!bHadLiveSelected && !PreviouslySelectedPath.IsEmpty())
	{
		for (const TSharedPtr<FSessionSourceItem>& Candidate : SessionSources)
		{
			if (!Candidate->bIsLiveSession && Candidate->FilePath == PreviouslySelectedPath)
			{
				ResolvedSelection = Candidate;
				break;
			}
		}
	}

	SelectedSessionSource = ResolvedSelection;
	if (SessionComboBox.IsValid())
	{
		SessionComboBox->RefreshOptions();
		SessionComboBox->SetSelectedItem(SelectedSessionSource);
	}
}

void SEGA_PromptInspectorTab::LoadSelectedSessionRecords()
{
	LoadedRecords.Reset();
	TArray<FEGA_PromptInspectRecord> RawRecords;

	if (!SelectedSessionSource.IsValid() || SelectedSessionSource->bIsLiveSession)
	{
		FEGA_PromptInspectorRecorder::Get().GetInMemoryRecords(RawRecords);
		SetStatusMessage(
			FString::Printf(
				TEXT("正在查看实时内存会话（共 %d 轮）；本地 Markdown 实时镜像：%s"),
				RawRecords.Num(),
				*FEGA_PromptInspectorRecorder::Get().GetLatestSessionMarkdownPath()),
			EGA_PromptInspectorUIInternal::ColorTextMuted());
	}
	else
	{
		const bool bLoaded = FEGA_PromptInspectorRecorder::LoadRecordsFromJsonlFile(
			SelectedSessionSource->FilePath,
			RawRecords);
		if (bLoaded)
		{
			SetStatusMessage(
				FString::Printf(TEXT("已加载历史会话：%s（共 %d 轮）"), *SelectedSessionSource->FilePath, RawRecords.Num()),
				EGA_PromptInspectorUIInternal::ColorAccentInfo());
		}
		else
		{
			SetStatusMessage(
				FString::Printf(TEXT("读取历史会话失败或文件为空：%s"), *SelectedSessionSource->FilePath),
				EGA_PromptInspectorUIInternal::ColorAccentWarn());
		}
	}

	LoadedRecords.Reserve(RawRecords.Num());
	for (FEGA_PromptInspectRecord& Rec : RawRecords)
	{
		LoadedRecords.Add(MakeShared<FEGA_PromptInspectRecord>(MoveTemp(Rec)));
	}
}

void SEGA_PromptInspectorTab::RebuildFilterCombos()
{
	const FString CurrentNpc = SelectedNpcFilter.IsValid() ? *SelectedNpcFilter : EGA_PromptInspectorUIInternal::AllFilterToken;
	const FString CurrentTask = SelectedTaskTypeFilter.IsValid() ? *SelectedTaskTypeFilter : EGA_PromptInspectorUIInternal::AllFilterToken;

	TSet<FString> ObservedNpcs;
	TSet<FString> ObservedTasks;
	ObservedTasks.Add(TEXT("ActorStream"));
	ObservedTasks.Add(TEXT("AutonomousPlan"));
	ObservedTasks.Add(TEXT("MemoryConsolidation"));
	ObservedTasks.Add(TEXT("DirectorBatch"));
	ObservedTasks.Add(TEXT("PeerDialogue"));

	for (const TSharedPtr<FEGA_PromptInspectRecord>& Rec : LoadedRecords)
	{
		if (!Rec.IsValid()) continue;
		if (!Rec->NPCId.IsNone()) ObservedNpcs.Add(Rec->NPCId.ToString());
		if (!Rec->TaskType.IsEmpty()) ObservedTasks.Add(Rec->TaskType);
	}

	TArray<FString> SortedNpcs = ObservedNpcs.Array();
	SortedNpcs.Sort();
	NpcFilterOptions.Reset();
	NpcFilterOptions.Add(MakeShared<FString>(EGA_PromptInspectorUIInternal::AllFilterToken));
	for (const FString& Npc : SortedNpcs)
	{
		NpcFilterOptions.Add(MakeShared<FString>(Npc));
	}

	TArray<FString> SortedTasks = ObservedTasks.Array();
	SortedTasks.Sort();
	TaskTypeFilterOptions.Reset();
	TaskTypeFilterOptions.Add(MakeShared<FString>(EGA_PromptInspectorUIInternal::AllFilterToken));
	for (const FString& Task : SortedTasks)
	{
		TaskTypeFilterOptions.Add(MakeShared<FString>(Task));
	}

	SelectedNpcFilter = NpcFilterOptions[0];
	for (const TSharedPtr<FString>& Opt : NpcFilterOptions)
	{
		if (*Opt == CurrentNpc)
		{
			SelectedNpcFilter = Opt;
			break;
		}
	}

	SelectedTaskTypeFilter = TaskTypeFilterOptions[0];
	for (const TSharedPtr<FString>& Opt : TaskTypeFilterOptions)
	{
		if (*Opt == CurrentTask)
		{
			SelectedTaskTypeFilter = Opt;
			break;
		}
	}

	if (NpcFilterComboBox.IsValid())
	{
		NpcFilterComboBox->RefreshOptions();
		NpcFilterComboBox->SetSelectedItem(SelectedNpcFilter);
	}
	if (TaskTypeFilterComboBox.IsValid())
	{
		TaskTypeFilterComboBox->RefreshOptions();
		TaskTypeFilterComboBox->SetSelectedItem(SelectedTaskTypeFilter);
	}
}

void SEGA_PromptInspectorTab::ApplyFiltersAndRefreshList(bool bSelectLatest)
{
	const FString NpcFilter = SelectedNpcFilter.IsValid() ? *SelectedNpcFilter : EGA_PromptInspectorUIInternal::AllFilterToken;
	const FString TaskFilter = SelectedTaskTypeFilter.IsValid() ? *SelectedTaskTypeFilter : EGA_PromptInspectorUIInternal::AllFilterToken;
	const bool bFilterByNpc = !NpcFilter.IsEmpty() && NpcFilter != EGA_PromptInspectorUIInternal::AllFilterToken;
	const bool bFilterByTask = !TaskFilter.IsEmpty() && TaskFilter != EGA_PromptInspectorUIInternal::AllFilterToken;

	const int32 PreviousSelectedTurn = SelectedRecord.IsValid() ? SelectedRecord->TurnNumber : INDEX_NONE;
	const FString PreviousSelectedTimestamp = SelectedRecord.IsValid() ? SelectedRecord->TimestampUtc : FString();

	FilteredRecords.Reset();
	for (const TSharedPtr<FEGA_PromptInspectRecord>& Rec : LoadedRecords)
	{
		if (!Rec.IsValid()) continue;
		if (bFilterByNpc && Rec->NPCId.ToString() != NpcFilter) continue;
		if (bFilterByTask && Rec->TaskType != TaskFilter) continue;
		if (!EGA_PromptInspectorUIInternal::RecordMatchesKeyword(*Rec, SearchKeyword)) continue;
		FilteredRecords.Add(Rec);
	}

	if (TurnCountSummaryText.IsValid())
	{
		TurnCountSummaryText->SetText(FText::FromString(
			FString::Printf(TEXT("Turns: %d / %d"), FilteredRecords.Num(), LoadedRecords.Num())));
	}

	TSharedPtr<FEGA_PromptInspectRecord> NextSelection;
	if (!FilteredRecords.IsEmpty())
	{
		if (bSelectLatest)
		{
			NextSelection = FilteredRecords.Last();
		}
		else if (PreviousSelectedTurn != INDEX_NONE)
		{
			for (const TSharedPtr<FEGA_PromptInspectRecord>& Candidate : FilteredRecords)
			{
				if (Candidate->TurnNumber == PreviousSelectedTurn && Candidate->TimestampUtc == PreviousSelectedTimestamp)
				{
					NextSelection = Candidate;
					break;
				}
			}
			if (!NextSelection.IsValid()) NextSelection = FilteredRecords.Last();
		}
		else
		{
			NextSelection = FilteredRecords.Last();
		}
	}

	SelectedRecord = NextSelection;

	if (TurnListView.IsValid())
	{
		TurnListView->RequestListRefresh();
		if (SelectedRecord.IsValid())
		{
			TurnListView->SetSelection(SelectedRecord, ESelectInfo::Direct);
			if (bSelectLatest) TurnListView->RequestScrollIntoView(SelectedRecord);
		}
		else
		{
			TurnListView->ClearSelection();
		}
	}

	UpdateDetailPaneFromSelection();
}

void SEGA_PromptInspectorTab::UpdateDetailPaneFromSelection()
{
	if (!SelectedRecord.IsValid())
	{
		CurrentDisplayedDetailText.Reset();
		UpdateIsolationBadge(nullptr);
		if (TokenStatsText.IsValid())
		{
			TokenStatsText->SetText(FText::FromString(TEXT("Prompt: 0 chars (~0 est. tokens)")));
		}
		if (RecordMetaSummaryText.IsValid())
		{
			RecordMetaSummaryText->SetText(FText::FromString(
				TEXT("当前无匹配记录。启动 PIE 触发任意 NPC LLM 调用，或从上方 Session 列表选择历史 JSONL。")));
		}
		if (DetailTextBox.IsValid()) DetailTextBox->SetText(FText::GetEmpty());
		return;
	}

	const FEGA_PromptInspectRecord& Rec = *SelectedRecord;
	UpdateIsolationBadge(&Rec);

	CurrentDisplayedDetailText = BuildDetailTextForRecord(Rec, ActiveViewMode);

	if (TokenStatsText.IsValid())
	{
		TokenStatsText->SetText(FText::FromString(FString::Printf(
			TEXT("Prompt: %d chars (~%d est. tokens) | Current View: %d chars"),
			Rec.EstimatePromptChars(),
			Rec.EstimatePromptTokens(),
			CurrentDisplayedDetailText.Len())));
	}

	if (RecordMetaSummaryText.IsValid())
	{
		RecordMetaSummaryText->SetText(FText::FromString(BuildMetadataSummaryForRecord(Rec)));
	}

	if (DetailTextBox.IsValid())
	{
		DetailTextBox->SetText(FText::FromString(CurrentDisplayedDetailText));
	}
}

void SEGA_PromptInspectorTab::UpdateIsolationBadge(const FEGA_PromptInspectRecord* OptionalRecord)
{
	if (!IsolationBadgeText.IsValid()) return;

	const bool bIsolated = OptionalRecord ? OptionalRecord->bSessionIsolated : true;
	const FString DirName = (OptionalRecord && !OptionalRecord->IsolationDirName.IsEmpty())
		? OptionalRecord->IsolationDirName
		: TEXT("antigravity-ega-ephemeral");

	if (bIsolated)
	{
		IsolationBadgeText->SetText(FText::FromString(FString::Printf(
			TEXT("会话隔离: ON (%s) — 仅本地镜像，不污染主会话列表"),
			*DirName)));
		IsolationBadgeText->SetColorAndOpacity(EGA_PromptInspectorUIInternal::ColorAccentOk());
	}
	else
	{
		IsolationBadgeText->SetText(FText::FromString(FString::Printf(
			TEXT("会话隔离: OFF (%s) — 当前轮次未启用临时隔离目录"),
			*DirName)));
		IsolationBadgeText->SetColorAndOpacity(EGA_PromptInspectorUIInternal::ColorAccentWarn());
	}
}

void SEGA_PromptInspectorTab::SetStatusMessage(const FString& InMessage, const FLinearColor& InColor)
{
	if (!StatusBannerText.IsValid()) return;
	StatusBannerText->SetText(FText::FromString(InMessage));
	StatusBannerText->SetColorAndOpacity(InColor);
}

FString SEGA_PromptInspectorTab::BuildDetailTextForRecord(
	const FEGA_PromptInspectRecord& Record,
	EEGA_PromptInspectViewMode ViewMode) const
{
	switch (ViewMode)
	{
	case EEGA_PromptInspectViewMode::FullSlotPrompt:
	{
		const FString FullSlot = Record.FormatFullSlotPrompt();
		return FullSlot.IsEmpty()
			? TEXT("[该轮次未包含 SystemPrompt / UserPrompt（例如旧版 Telemetry 日志仅含摘要）]")
			: FullSlot;
	}

	case EEGA_PromptInspectViewMode::ExactWirePrompt:
	{
		if (!Record.ExactWirePrompt.IsEmpty()) return Record.ExactWirePrompt;
		const FString Fallback = Record.FormatFullSlotPrompt();
		if (Fallback.IsEmpty())
		{
			return TEXT("[该轮次未记录 ExactWirePrompt（仅本地 AGY CLI / OpenAI 兼容实时请求会捕获完整线路封装载荷）]");
		}
		return FString::Printf(
			TEXT("[当前后端未生成独立 Wire 封装，以下为等效 Full Slot Prompt]\n\n%s"),
			*Fallback);
	}

	case EEGA_PromptInspectViewMode::ResponseAndTool:
	default:
	{
		FString Out;
		Out.Reserve(Record.RawResponse.Len() + Record.ParsedSpeech.Len() + Record.ParsedToolArgsJson.Len() + 512);
		Out += FString::Printf(
			TEXT("=== Status ===\n%s%s\n\n"),
			Record.bSucceeded ? TEXT("SUCCEEDED") : TEXT("FAILED"),
			Record.ErrorMessage.IsEmpty()
				? TEXT("")
				: *FString::Printf(TEXT(" | Error: %s"), *Record.ErrorMessage));
		Out += FString::Printf(
			TEXT("=== Parsed Tool ===\nTool: %s\nArgs JSON:\n%s\n\n"),
			Record.ParsedToolName.IsEmpty() ? TEXT("(none)") : *Record.ParsedToolName,
			Record.ParsedToolArgsJson.IsEmpty() ? TEXT("{}") : *Record.ParsedToolArgsJson);
		Out += FString::Printf(
			TEXT("=== Parsed Speech ===\n%s\n\n"),
			Record.ParsedSpeech.IsEmpty() ? TEXT("(none)") : *Record.ParsedSpeech);
		Out += FString::Printf(
			TEXT("=== Raw LLM Response ===\n%s"),
			Record.RawResponse.IsEmpty() ? TEXT("(empty)") : *Record.RawResponse);
		return Out;
	}
	}
}

FString SEGA_PromptInspectorTab::BuildMetadataSummaryForRecord(const FEGA_PromptInspectRecord& Record) const
{
	return FString::Printf(
		TEXT("Turn #%d | Time: %s | NPC: %s | Task: %s | Status: %s\nBackend: %s | Model: %s | Account: %s | ACP Session: %s | TTFT: %.0f ms | Total: %.0f ms"),
		Record.TurnNumber,
		*EGA_PromptInspectorUIInternal::ExtractShortTime(Record.TimestampUtc),
		Record.NPCId.IsNone() ? TEXT("-") : *Record.NPCId.ToString(),
		Record.TaskType.IsEmpty() ? TEXT("-") : *Record.TaskType,
		Record.bSucceeded ? TEXT("OK") : TEXT("ERROR"),
		Record.BackendName.IsEmpty() ? TEXT("-") : *Record.BackendName,
		Record.ModelName.IsEmpty() ? TEXT("-") : *Record.ModelName,
		Record.AccountLabel.IsEmpty() ? TEXT("-") : *Record.AccountLabel,
		Record.IsolatedAcpSessionId.IsEmpty() ? TEXT("-") : *Record.IsolatedAcpSessionId,
		Record.TTFTMs,
		Record.TotalLatencyMs);
}

void SEGA_PromptInspectorTab::HandleLiveRecordCaptured(const FEGA_PromptInspectRecord& NewRecord)
{
	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	if (!SessionSources.IsEmpty() && SessionSources[0].IsValid() && SessionSources[0]->bIsLiveSession)
	{
		const FString LiveSessionId = Recorder.GetActiveSessionId();
		const int32 LiveCount = Recorder.GetInMemoryRecordCount();
		SessionSources[0]->DisplayLabel = LiveSessionId.IsEmpty()
			? FString::Printf(TEXT("Live In-Memory Session (%d turns)"), LiveCount)
			: FString::Printf(TEXT("Live In-Memory Session [%s] (%d turns)"), *LiveSessionId, LiveCount);
	}

	if (!SelectedSessionSource.IsValid() || !SelectedSessionSource->bIsLiveSession) return;

	if (LoadedRecords.Num() >= FEGA_PromptInspectorRecorder::DefaultMaxInMemoryRecords)
	{
		LoadedRecords.RemoveAt(0);
	}
	LoadedRecords.Add(MakeShared<FEGA_PromptInspectRecord>(NewRecord));

	RebuildFilterCombos();
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/bAutoFollowLive);
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::GenerateSessionComboWidget(TSharedPtr<FSessionSourceItem> Item)
{
	const FString Label = Item.IsValid() ? Item->DisplayLabel : TEXT("-");
	return SNew(STextBlock)
		.Text(FText::FromString(Label))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9));
}

void SEGA_PromptInspectorTab::HandleSessionSelectionChanged(
	TSharedPtr<FSessionSourceItem> NewSelection,
	ESelectInfo::Type SelectInfo)
{
	if (!NewSelection.IsValid() || SelectInfo == ESelectInfo::Direct) return;
	SelectedSessionSource = NewSelection;
	LoadSelectedSessionRecords();
	RebuildFilterCombos();
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/true);
}

FText SEGA_PromptInspectorTab::GetSelectedSessionLabel() const
{
	return SelectedSessionSource.IsValid()
		? FText::FromString(SelectedSessionSource->DisplayLabel)
		: FText::FromString(TEXT("Live In-Memory Session"));
}

TSharedRef<SWidget> SEGA_PromptInspectorTab::GenerateStringComboWidget(TSharedPtr<FString> Item)
{
	const FString Label = Item.IsValid() ? *Item : EGA_PromptInspectorUIInternal::AllFilterToken;
	return SNew(STextBlock)
		.Text(FText::FromString(Label))
		.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9));
}

void SEGA_PromptInspectorTab::HandleNpcFilterChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	if (!NewSelection.IsValid() || SelectInfo == ESelectInfo::Direct) return;
	SelectedNpcFilter = NewSelection;
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/false);
}

FText SEGA_PromptInspectorTab::GetSelectedNpcFilterLabel() const
{
	return SelectedNpcFilter.IsValid()
		? FText::FromString(*SelectedNpcFilter)
		: FText::FromString(EGA_PromptInspectorUIInternal::AllFilterToken);
}

void SEGA_PromptInspectorTab::HandleTaskTypeFilterChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo)
{
	if (!NewSelection.IsValid() || SelectInfo == ESelectInfo::Direct) return;
	SelectedTaskTypeFilter = NewSelection;
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/false);
}

FText SEGA_PromptInspectorTab::GetSelectedTaskTypeFilterLabel() const
{
	return SelectedTaskTypeFilter.IsValid()
		? FText::FromString(*SelectedTaskTypeFilter)
		: FText::FromString(EGA_PromptInspectorUIInternal::AllFilterToken);
}

void SEGA_PromptInspectorTab::HandleSearchTextChanged(const FText& NewText)
{
	SearchKeyword = NewText.ToString().TrimStartAndEnd();
	ApplyFiltersAndRefreshList(/*bSelectLatest=*/false);
}

void SEGA_PromptInspectorTab::HandleAutoFollowCheckChanged(ECheckBoxState NewState)
{
	bAutoFollowLive = (NewState == ECheckBoxState::Checked);
	if (bAutoFollowLive && SelectedSessionSource.IsValid() && SelectedSessionSource->bIsLiveSession)
	{
		ApplyFiltersAndRefreshList(/*bSelectLatest=*/true);
	}
}

TSharedRef<ITableRow> SEGA_PromptInspectorTab::HandleGenerateTurnRow(
	TSharedPtr<FEGA_PromptInspectRecord> Item,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"));

	FString Line1 = TEXT("#0 | --:--:-- | - | - | 0 ms");
	FString Line2 = TEXT("Tool: - | Speech: -");
	bool bSucceeded = true;

	if (Item.IsValid())
	{
		bSucceeded = Item->bSucceeded;
		Line1 = FString::Printf(
			TEXT("#%d | %s | %s | %s | %.0f ms%s"),
			Item->TurnNumber,
			*EGA_PromptInspectorUIInternal::ExtractShortTime(Item->TimestampUtc),
			Item->NPCId.IsNone() ? TEXT("-") : *Item->NPCId.ToString(),
			Item->TaskType.IsEmpty() ? TEXT("-") : *Item->TaskType,
			Item->TotalLatencyMs,
			bSucceeded ? TEXT("") : TEXT(" [ERR]"));

		Line2 = FString::Printf(
			TEXT("Tool: %s | Speech: %s"),
			Item->ParsedToolName.IsEmpty() ? TEXT("-") : *Item->ParsedToolName,
			*EGA_PromptInspectorUIInternal::MakeSingleLinePreview(Item->ParsedSpeech, 68));
	}

	return SNew(STableRow<TSharedPtr<FEGA_PromptInspectRecord>>, OwnerTable)
		.Padding(FMargin(2.0f, 2.0f))
		[
			SNew(SBorder)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(bSucceeded
				? EGA_PromptInspectorUIInternal::ColorRowNormalTint()
				: EGA_PromptInspectorUIInternal::ColorRowFailTint())
			.Padding(FMargin(8.0f, 5.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(Line1))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(bSucceeded
						? EGA_PromptInspectorUIInternal::ColorTextPrimary()
						: EGA_PromptInspectorUIInternal::ColorAccentErr())
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Line2))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
					.ColorAndOpacity(EGA_PromptInspectorUIInternal::ColorTextMuted())
				]
			]
		];
}

void SEGA_PromptInspectorTab::HandleTurnSelectionChanged(
	TSharedPtr<FEGA_PromptInspectRecord> NewSelection,
	ESelectInfo::Type SelectInfo)
{
	if (SelectInfo == ESelectInfo::Direct) return;
	SelectedRecord = NewSelection;
	UpdateDetailPaneFromSelection();
}

FReply SEGA_PromptInspectorTab::HandleRefreshClicked()
{
	RefreshAll();
	return FReply::Handled();
}

FReply SEGA_PromptInspectorTab::HandleCopyCurrentPromptClicked()
{
	if (CurrentDisplayedDetailText.IsEmpty())
	{
		SetStatusMessage(
			TEXT("当前无内容可复制：请先选择一轮 Prompt 记录。"),
			EGA_PromptInspectorUIInternal::ColorAccentWarn());
		return FReply::Handled();
	}

	FPlatformApplicationMisc::ClipboardCopy(*CurrentDisplayedDetailText);
	SetStatusMessage(
		FString::Printf(TEXT("已复制当前视图内容到剪贴板（%d 字符）。"), CurrentDisplayedDetailText.Len()),
		EGA_PromptInspectorUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_PromptInspectorTab::HandleOpenLatestMarkdownClicked()
{
	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	Recorder.OpenLatestMarkdownInOS();
	SetStatusMessage(
		FString::Printf(TEXT("已打开最新会话 Markdown：%s"), *Recorder.GetLatestSessionMarkdownPath()),
		EGA_PromptInspectorUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_PromptInspectorTab::HandleOpenLogsFolderClicked()
{
	FEGA_PromptInspectorRecorder& Recorder = FEGA_PromptInspectorRecorder::Get();
	Recorder.OpenPromptInspectorFolderInOS();
	SetStatusMessage(
		FString::Printf(TEXT("已打开本地 Prompt 镜像目录：%s"), *Recorder.GetPromptInspectorDirectory()),
		EGA_PromptInspectorUIInternal::ColorAccentOk());
	return FReply::Handled();
}

FReply SEGA_PromptInspectorTab::HandleSelectViewModeClicked(EEGA_PromptInspectViewMode TargetMode)
{
	SelectViewMode(TargetMode);
	return FReply::Handled();
}
