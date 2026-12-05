// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EGA_PromptInspectorRecorder.h"
#include "Widgets/SCompoundWidget.h"

class ITableRow;
class SButton;
class SCheckBox;
class SEditableTextBox;
class SMultiLineEditableTextBox;
class STableViewBase;
class STextBlock;
class SWidget;

template <typename OptionType>
class SComboBox;

template <typename ItemType>
class SListView;

enum class EEGA_PromptInspectViewMode : uint8
{
	FullSlotPrompt = 0,
	ExactWirePrompt = 1,
	ResponseAndTool = 2
};

/**
 * Native UE Editor dockable Slate tab for inspecting live and archived EGA LLM turns
 * (Slots 1-8 Full Prompt, Exact Wire Prompt, and LLM Response & Tool) while keeping
 * `--app-data-dir=antigravity-ega-ephemeral` session isolation 100% intact.
 */
class EMBODIEDGAMEAGENTEDITOR_API SEGA_PromptInspectorTab : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEGA_PromptInspectorTab) {}
	SLATE_END_ARGS()

	virtual ~SEGA_PromptInspectorTab() override;

	void Construct(const FArguments& InArgs);

	/** Reloads available session sources, records, filter options, and active view. */
	void RefreshAll();

	/** Switches right-hand detail panel between Full Prompt, Exact Wire Prompt, and Response & Tool. */
	void SelectViewMode(EEGA_PromptInspectViewMode InMode);

	/** Returns the currently active right-hand detail view mode. */
	EEGA_PromptInspectViewMode GetActiveViewMode() const { return ActiveViewMode; }

private:
	struct FSessionSourceItem
	{
		bool bIsLiveSession = false;
		FString FilePath;
		FString DisplayLabel;
	};

	TSharedRef<SWidget> BuildTopHeaderBar();
	TSharedRef<SWidget> BuildFilterToolbar();
	TSharedRef<SWidget> BuildLeftTurnListPane();
	TSharedRef<SWidget> BuildRightDetailPane();

	void RebuildSessionSourceList(bool bPreserveSelection);
	void LoadSelectedSessionRecords();
	void RebuildFilterCombos();
	void ApplyFiltersAndRefreshList(bool bSelectLatest);
	void UpdateDetailPaneFromSelection();
	void UpdateIsolationBadge(const FEGA_PromptInspectRecord* OptionalRecord);
	void SetStatusMessage(const FString& InMessage, const FLinearColor& InColor);

	FString BuildDetailTextForRecord(const FEGA_PromptInspectRecord& Record, EEGA_PromptInspectViewMode ViewMode) const;
	FString BuildMetadataSummaryForRecord(const FEGA_PromptInspectRecord& Record) const;

	void HandleLiveRecordCaptured(const FEGA_PromptInspectRecord& NewRecord);

	TSharedRef<SWidget> GenerateSessionComboWidget(TSharedPtr<FSessionSourceItem> Item);
	void HandleSessionSelectionChanged(TSharedPtr<FSessionSourceItem> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetSelectedSessionLabel() const;

	TSharedRef<SWidget> GenerateStringComboWidget(TSharedPtr<FString> Item);
	void HandleNpcFilterChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetSelectedNpcFilterLabel() const;

	void HandleTaskTypeFilterChanged(TSharedPtr<FString> NewSelection, ESelectInfo::Type SelectInfo);
	FText GetSelectedTaskTypeFilterLabel() const;

	void HandleSearchTextChanged(const FText& NewText);
	void HandleAutoFollowCheckChanged(ECheckBoxState NewState);

	TSharedRef<ITableRow> HandleGenerateTurnRow(
		TSharedPtr<FEGA_PromptInspectRecord> Item,
		const TSharedRef<STableViewBase>& OwnerTable);
	void HandleTurnSelectionChanged(
		TSharedPtr<FEGA_PromptInspectRecord> NewSelection,
		ESelectInfo::Type SelectInfo);

	FReply HandleRefreshClicked();
	FReply HandleCopyCurrentPromptClicked();
	FReply HandleOpenLatestMarkdownClicked();
	FReply HandleOpenLogsFolderClicked();
	FReply HandleSelectViewModeClicked(EEGA_PromptInspectViewMode TargetMode);

private:
	FDelegateHandle RecordCapturedHandle;

	TArray<TSharedPtr<FSessionSourceItem>> SessionSources;
	TSharedPtr<FSessionSourceItem> SelectedSessionSource;

	TArray<TSharedPtr<FString>> NpcFilterOptions;
	TSharedPtr<FString> SelectedNpcFilter;

	TArray<TSharedPtr<FString>> TaskTypeFilterOptions;
	TSharedPtr<FString> SelectedTaskTypeFilter;

	FString SearchKeyword;
	bool bAutoFollowLive = true;
	EEGA_PromptInspectViewMode ActiveViewMode = EEGA_PromptInspectViewMode::FullSlotPrompt;

	TArray<TSharedPtr<FEGA_PromptInspectRecord>> LoadedRecords;
	TArray<TSharedPtr<FEGA_PromptInspectRecord>> FilteredRecords;
	TSharedPtr<FEGA_PromptInspectRecord> SelectedRecord;
	FString CurrentDisplayedDetailText;

	TSharedPtr<STextBlock> IsolationBadgeText;
	TSharedPtr<STextBlock> StatusBannerText;
	TSharedPtr<STextBlock> TurnCountSummaryText;
	TSharedPtr<STextBlock> TokenStatsText;
	TSharedPtr<STextBlock> RecordMetaSummaryText;

	TSharedPtr<SComboBox<TSharedPtr<FSessionSourceItem>>> SessionComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> NpcFilterComboBox;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> TaskTypeFilterComboBox;
	TSharedPtr<SEditableTextBox> SearchTextBox;
	TSharedPtr<SCheckBox> AutoFollowCheckBox;

	TSharedPtr<SListView<TSharedPtr<FEGA_PromptInspectRecord>>> TurnListView;
	TSharedPtr<SMultiLineEditableTextBox> DetailTextBox;
	TSharedPtr<SButton> ViewModeButtons[3];
};
