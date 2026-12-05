// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Workbench/CGAS_CharacterClassInfoDiff.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class UCGAS_CharacterClassInfo;

/**
 * 角色类资产差异比较查看器 (ClassInfo Diff Viewer Widget)
 * 纯 Slate 控件，可视化呈现资产当前状态与基准快照之间的所有属性、能力与规则差异。
 */
class SCGAS_ClassInfoDiffViewer final : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_RetVal(const UCGAS_CharacterClassInfo*, FOnGetBaselineClassInfo);

	SLATE_BEGIN_ARGS(SCGAS_ClassInfoDiffViewer) {}
		SLATE_ARGUMENT(TWeakObjectPtr<const UCGAS_CharacterClassInfo>, CurrentInfo)
		SLATE_ARGUMENT(TWeakObjectPtr<const UCGAS_CharacterClassInfo>, BaselineInfo)
		SLATE_EVENT(FSimpleDelegate, OnAcceptBaselineRequested)
		SLATE_EVENT(FOnGetBaselineClassInfo, OnGetBaselineInfo)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);

	/** 弹出独立的差异比较窗口 */
	static void OpenDiffWindow(
		const UCGAS_CharacterClassInfo* InCurrent,
		const UCGAS_CharacterClassInfo* InBaseline,
		TSharedPtr<SWidget> ParentWidget = nullptr,
		FSimpleDelegate InOnAcceptBaseline = FSimpleDelegate(),
		FOnGetBaselineClassInfo InOnGetBaseline = FOnGetBaselineClassInfo());

	/** 更新基线快照指针并刷新 */
	void SetBaselineInfo(const UCGAS_CharacterClassInfo* InNewBaseline);

	/** 刷新差异列表 */
	void RefreshDiff();

	/** 获取当前检测到的差异条目数量 */
	int32 GetDiffCount() const { return DiffItems.Num(); }

private:
	TSharedRef<ITableRow> OnGenerateRow(
		TSharedPtr<FCGAS_DiffEntry> Item,
		const TSharedRef<STableViewBase>& OwnerTable);

	FReply HandleRefreshClicked();
	FReply HandleAcceptBaselineClicked();

	TWeakObjectPtr<const UCGAS_CharacterClassInfo> CurrentInfo;
	TWeakObjectPtr<const UCGAS_CharacterClassInfo> BaselineInfo;
	FSimpleDelegate OnAcceptBaselineRequested;
	FOnGetBaselineClassInfo OnGetBaselineInfo;

	TArray<TSharedPtr<FCGAS_DiffEntry>> DiffItems;
	TSharedPtr<SListView<TSharedPtr<FCGAS_DiffEntry>>> ListView;
	TSharedPtr<STextBlock> SummaryTextBlock;
	TSharedPtr<SBox> EmptyStateBox;
};
