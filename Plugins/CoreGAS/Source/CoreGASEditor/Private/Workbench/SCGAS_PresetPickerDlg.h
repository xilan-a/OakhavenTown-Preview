// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Workbench/CGAS_CharacterPresetTemplates.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class UCGAS_CharacterClassInfo;

/**
 * 角色预设模板选择向导对话框 (Character Preset Picker Dialog)
 * 提供可视化的典型预设浏览、属性预览与一键应用功能。
 */
class SCGAS_PresetPickerDlg final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCGAS_PresetPickerDlg) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UCGAS_CharacterClassInfo>, TargetClassInfo)
		SLATE_EVENT(FSimpleDelegate, OnPresetApplied)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);

	/** 弹出模态预设选择对话框 */
	static bool OpenModal(
		UCGAS_CharacterClassInfo* TargetInfo,
		TSharedPtr<SWidget> ParentWidget = nullptr,
		FSimpleDelegate OnApplied = FSimpleDelegate());

	/** 本次对话框会话是否实际应用了预设 */
	bool WasPresetApplied() const { return bPresetApplied; }

private:
	TSharedRef<ITableRow> OnGeneratePresetRow(
		TSharedPtr<FCGAS_CharacterPresetDescription> Item,
		const TSharedRef<STableViewBase>& OwnerTable);

	void OnPresetSelectionChanged(
		TSharedPtr<FCGAS_CharacterPresetDescription> SelectedItem,
		ESelectInfo::Type SelectInfo);

	void UpdateDetailsView();

	FReply HandleApplyClicked();
	FReply HandleCancelClicked();

	TWeakObjectPtr<UCGAS_CharacterClassInfo> TargetClassInfo;
	FSimpleDelegate OnPresetApplied;
	bool bPresetApplied = false;

	TArray<TSharedPtr<FCGAS_CharacterPresetDescription>> PresetList;
	TSharedPtr<SListView<TSharedPtr<FCGAS_CharacterPresetDescription>>> ListView;
	TSharedPtr<FCGAS_CharacterPresetDescription> CurrentSelectedPreset;

	TSharedPtr<STextBlock> DetailTitleText;
	TSharedPtr<STextBlock> DetailModeText;
	TSharedPtr<STextBlock> DetailDescText;
	TSharedPtr<SVerticalBox> DetailContentBox;
	TWeakPtr<SWindow> ParentWindow;
};
