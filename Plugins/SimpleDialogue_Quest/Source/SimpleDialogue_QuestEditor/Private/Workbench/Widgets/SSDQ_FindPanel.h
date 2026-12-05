// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SSearchBox;
class ITableRow;
class STableViewBase;
class USDQ_EditorGraph;

/** Search box + result list over the authoring graph. Double-click a result to jump to its node. */
class SSDQ_FindPanel : public SCompoundWidget
{
public:
	DECLARE_DELEGATE_OneParam(FOnResultActivated, const FGuid& /*NodeModelGuid*/);

	SLATE_BEGIN_ARGS(SSDQ_FindPanel) {}
		SLATE_EVENT(FOnResultActivated, OnResultActivated)
	SLATE_END_ARGS()

	virtual ~SSDQ_FindPanel() override;

	void Construct(const FArguments& InArgs, USDQ_EditorGraph* InGraph);

	/** Re-run the current query (call after the graph changed). */
	void Refresh();
	void FocusSearchBox();

private:
	struct FResultItem
	{
		FGuid NodeModelGuid;
		FText NodeLabel;
		FText Field;
		FText Snippet;
	};
	using FItem = TSharedPtr<FResultItem>;

	void OnQueryChanged(const FText& NewText);
	void HandleLanguageChanged();
	TSharedRef<ITableRow> OnGenerateRow(FItem Item, const TSharedRef<STableViewBase>& OwnerTable);
	void OnDoubleClick(FItem Item);

	TWeakObjectPtr<USDQ_EditorGraph> Graph;
	TSharedPtr<SSearchBox> SearchBox;
	TSharedPtr<SListView<FItem>> ListView;
	TArray<FItem> Results;
	FString Query;
	FText CachedHighlightText;
	FOnResultActivated OnResultActivated;
	FDelegateHandle LocChangedHandle;
};
