// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Workbench/SDQ_EditorGraphProjection.h"

class ITableRow;
class STableViewBase;
class STextBlock;
enum class ECheckBoxState : uint8;

/** Validation results list: severity icon + message, severity filters, double-click jumps to the owning node. */
class SSDQ_ValidationPanel : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnIssueActivated, const FGuid& /*NodeModelGuid*/);

	SLATE_BEGIN_ARGS(SSDQ_ValidationPanel) {}
		SLATE_EVENT(FOnIssueActivated, OnIssueActivated)
	SLATE_END_ARGS()

	virtual ~SSDQ_ValidationPanel() override;

	void Construct(const FArguments& InArgs);

	void SetIssues(const TArray<FSDQ_GraphValidationIssue>& InIssues);

	int32 GetErrorCount() const { return ErrorCount; }
	int32 GetWarningCount() const { return WarningCount; }
	int32 GetInfoCount() const { return InfoCount; }

private:
	enum class ECategory : uint8
	{
		Error,
		Warning,
		Info
	};

	using FItem = TSharedPtr<FSDQ_GraphValidationIssue>;

	static ECategory Categorize(EMessageSeverity::Type Severity);

	void RebuildVisible();
	void RefreshFilterLabels();
	void HandleLanguageChanged();
	ECheckBoxState GetFilterCheckState(ECategory Category) const;
	void OnFilterCheckStateChanged(ECheckBoxState NewState, ECategory Category);
	TSharedRef<ITableRow> OnGenerateRow(FItem Item, const TSharedRef<STableViewBase>& OwnerTable);
	void OnDoubleClick(FItem Item);
	TSharedRef<class SWidget> MakeFilterButton(ECategory Category, TSharedPtr<STextBlock>& OutLabelText, const TCHAR* ColorKey);

	TArray<FItem> AllIssues;
	TArray<FItem> VisibleIssues;
	TSharedPtr<SListView<FItem>> ListView;
	TSharedPtr<STextBlock> ErrorFilterLabel;
	TSharedPtr<STextBlock> WarningFilterLabel;
	TSharedPtr<STextBlock> InfoFilterLabel;

	bool bShowErrors = true;
	bool bShowWarnings = true;
	bool bShowInfo = true;
	int32 ErrorCount = 0;
	int32 WarningCount = 0;
	int32 InfoCount = 0;

	FOnIssueActivated OnIssueActivated;
	FDelegateHandle LocChangedHandle;
};
