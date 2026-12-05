// Copyright Cooker. All Rights Reserved.

#include "Workbench/SCGAS_ClassInfoDiffViewer.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Localization/CGAS_EditorLoc.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"

namespace UE::CoreGAS::DiffUI
{
	static const FName Col_Category(TEXT("Category"));
	static const FName Col_ItemName(TEXT("ItemName"));
	static const FName Col_Type(TEXT("Type"));
	static const FName Col_OldValue(TEXT("OldValue"));
	static const FName Col_NewValue(TEXT("NewValue"));

	static const FSlateBrush* GetSafeBrush(const FName& BrushName)
	{
		if (const FSlateBrush* Brush = FAppStyle::GetOptionalBrush(BrushName)) return Brush;
		if (const FSlateBrush* Fallback = FAppStyle::GetOptionalBrush(TEXT("Icons.Details"))) return Fallback;
		return FAppStyle::GetNoBrush();
	}
}

void SCGAS_ClassInfoDiffViewer::Construct(const FArguments& Arguments)
{
	CurrentInfo = Arguments._CurrentInfo;
	BaselineInfo = Arguments._BaselineInfo;
	OnAcceptBaselineRequested = Arguments._OnAcceptBaselineRequested;
	OnGetBaselineInfo = Arguments._OnGetBaselineInfo;

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(12.0f, 10.0f))
		[
			SNew(SVerticalBox)
			// 1. 顶部操作栏与统计信息
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
				[
					SNew(SImage)
					.Image(UE::CoreGAS::DiffUI::GetSafeBrush(TEXT("Icons.Diff")))
					.ColorAndOpacity(FLinearColor(0.35f, 0.75f, 1.0f, 1.0f))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(SummaryTextBlock, STextBlock)
					.Font(FAppStyle::GetFontStyle(TEXT("HeadingSmall")))
					.ColorAndOpacity(FLinearColor::White)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("SimpleButton"))
					.ToolTipText(CGAS_ED_TIP("Diff_Refresh_Tip", "Re-compare current editing asset with baseline snapshot"))
					.OnClicked(this, &SCGAS_ClassInfoDiffViewer::HandleRefreshClicked)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
						[
							SNew(SImage)
							.Image(UE::CoreGAS::DiffUI::GetSafeBrush(TEXT("Icons.Refresh")))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Diff_Btn_Refresh", "Refresh"))
						]
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
				[
					SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), TEXT("PrimaryButton"))
					.ToolTipText(CGAS_ED_TIP("Diff_Accept_Tip", "Set current values as the new baseline snapshot"))
					.OnClicked(this, &SCGAS_ClassInfoDiffViewer::HandleAcceptBaselineClicked)
					.Visibility(OnAcceptBaselineRequested.IsBound() ? EVisibility::Visible : EVisibility::Collapsed)
					[
						SNew(STextBlock)
						.Text(CGAS_ED_LOC("Diff_Btn_Accept", "Accept Baseline"))
					]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SSeparator)
			]
			// 2. 差异列表视图
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(ListView, SListView<TSharedPtr<FCGAS_DiffEntry>>)
					.ListItemsSource(&DiffItems)
					.OnGenerateRow(this, &SCGAS_ClassInfoDiffViewer::OnGenerateRow)
					.HeaderRow(
						SNew(SHeaderRow)
						+ SHeaderRow::Column(UE::CoreGAS::DiffUI::Col_Category)
						.DefaultLabel(CGAS_ED_LOC("Diff_Col_Cat", "Category"))
						.FillWidth(0.20f)
						+ SHeaderRow::Column(UE::CoreGAS::DiffUI::Col_ItemName)
						.DefaultLabel(CGAS_ED_LOC("Diff_Col_Item", "Item Name"))
						.FillWidth(0.25f)
						+ SHeaderRow::Column(UE::CoreGAS::DiffUI::Col_Type)
						.DefaultLabel(CGAS_ED_LOC("Diff_Col_Type", "Status"))
						.FillWidth(0.15f)
						+ SHeaderRow::Column(UE::CoreGAS::DiffUI::Col_OldValue)
						.DefaultLabel(CGAS_ED_LOC("Diff_Col_Baseline", "Baseline Value"))
						.FillWidth(0.20f)
						+ SHeaderRow::Column(UE::CoreGAS::DiffUI::Col_NewValue)
						.DefaultLabel(CGAS_ED_LOC("Diff_Col_Current", "Current Value"))
						.FillWidth(0.20f)
					)
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SAssignNew(EmptyStateBox, SBox)
					.Visibility(EVisibility::Collapsed)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
						[
							SNew(SImage)
							.Image(UE::CoreGAS::DiffUI::GetSafeBrush(TEXT("Icons.Checkmark")))
							.ColorAndOpacity(FLinearColor(0.25f, 0.85f, 0.45f, 1.0f))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Center)
						[
							SNew(STextBlock)
							.Text(CGAS_ED_LOC("Diff_Empty_Notice", "No differences detected. Current asset matches baseline."))
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
						]
					]
				]
			]
		]
	];

	RefreshDiff();
}

void SCGAS_ClassInfoDiffViewer::SetBaselineInfo(const UCGAS_CharacterClassInfo* InNewBaseline)
{
	BaselineInfo = InNewBaseline;
	RefreshDiff();
}

void SCGAS_ClassInfoDiffViewer::RefreshDiff()
{
	DiffItems.Empty();

	const UCGAS_CharacterClassInfo* Cur = CurrentInfo.Get();
	const UCGAS_CharacterClassInfo* Base = OnGetBaselineInfo.IsBound()
		? OnGetBaselineInfo.Execute()
		: BaselineInfo.Get();
	if (Base) BaselineInfo = Base;

	if (Cur && Base)
	{
		const TArray<FCGAS_DiffEntry> Diffs = FCGAS_ClassInfoDiffChecker::Compare(Cur, Base);
		for (const FCGAS_DiffEntry& Entry : Diffs)
		{
			DiffItems.Add(MakeShared<FCGAS_DiffEntry>(Entry));
		}
	}

	if (SummaryTextBlock.IsValid())
	{
		if (DiffItems.Num() == 0)
		{
			SummaryTextBlock->SetText(CGAS_ED_LOC("Diff_Summary_Identical", "Asset Snapshot: Identical (0 Changes)"));
			SummaryTextBlock->SetColorAndOpacity(FLinearColor(0.45f, 0.95f, 0.65f, 1.0f));
		}
		else
		{
			SummaryTextBlock->SetText(FText::Format(
				CGAS_ED_LOC("Diff_Summary_Changed", "Asset Snapshot: {0} Difference(s) Found"),
				FText::AsNumber(DiffItems.Num())));
			SummaryTextBlock->SetColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.35f, 1.0f));
		}
	}

	if (EmptyStateBox.IsValid())
	{
		EmptyStateBox->SetVisibility(DiffItems.Num() == 0 ? EVisibility::Visible : EVisibility::Collapsed);
	}

	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

class SCGAS_DiffTableRow final : public SMultiColumnTableRow<TSharedPtr<FCGAS_DiffEntry>>
{
public:
	SLATE_BEGIN_ARGS(SCGAS_DiffTableRow) {}
	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TSharedRef<STableViewBase>& InOwnerTableView,
		TSharedPtr<FCGAS_DiffEntry> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FCGAS_DiffEntry>>::Construct(
			FSuperRowType::FArguments(), InOwnerTableView);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
	{
		if (!Item.IsValid()) return SNullWidget::NullWidget;

		if (ColumnName == UE::CoreGAS::DiffUI::Col_Category)
		{
			return SNew(SBox)
				.Padding(FMargin(6.0f, 4.0f))
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Item->Category)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
					.ColorAndOpacity(FLinearColor(0.7f, 0.85f, 1.0f, 1.0f))
				];
		}
		if (ColumnName == UE::CoreGAS::DiffUI::Col_ItemName)
		{
			return SNew(SBox)
				.Padding(FMargin(6.0f, 4.0f))
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Item->ItemName)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FLinearColor::White)
				];
		}
		if (ColumnName == UE::CoreGAS::DiffUI::Col_Type)
		{
			FLinearColor BadgeBg;
			FLinearColor TextColor;
			FText TypeText;

			switch (Item->Type)
			{
			case ECGAS_DiffType::Added:
				BadgeBg = FLinearColor(0.08f, 0.40f, 0.15f, 0.85f);
				TextColor = FLinearColor(0.5f, 1.0f, 0.6f, 1.0f);
				TypeText = CGAS_ED_LOC("Diff_Type_Added", "+ Added");
				break;
			case ECGAS_DiffType::Removed:
				BadgeBg = FLinearColor(0.45f, 0.10f, 0.10f, 0.85f);
				TextColor = FLinearColor(1.0f, 0.5f, 0.5f, 1.0f);
				TypeText = CGAS_ED_LOC("Diff_Type_Removed", "- Removed");
				break;
			case ECGAS_DiffType::Modified:
			default:
				BadgeBg = FLinearColor(0.40f, 0.28f, 0.05f, 0.85f);
				TextColor = FLinearColor(1.0f, 0.85f, 0.4f, 1.0f);
				TypeText = CGAS_ED_LOC("Diff_Type_Modified", "~ Modified");
				break;
			}

			return SNew(SBox)
				.Padding(FMargin(4.0f, 2.0f))
				.VAlign(VAlign_Center)
				[
					SNew(SBorder)
					.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
					.BorderBackgroundColor(BadgeBg)
					.Padding(FMargin(6.0f, 2.0f))
					[
						SNew(STextBlock)
						.Text(TypeText)
						.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.BoldFont")))
						.ColorAndOpacity(TextColor)
					]
				];
		}
		if (ColumnName == UE::CoreGAS::DiffUI::Col_OldValue)
		{
			return SNew(SBox)
				.Padding(FMargin(6.0f, 4.0f))
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Item->OldValue)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				];
		}
		if (ColumnName == UE::CoreGAS::DiffUI::Col_NewValue)
		{
			return SNew(SBox)
				.Padding(FMargin(6.0f, 4.0f))
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Item->NewValue)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.ColorAndOpacity(FLinearColor(0.95f, 0.95f, 0.95f, 1.0f))
				];
		}

		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FCGAS_DiffEntry> Item;
};

TSharedRef<ITableRow> SCGAS_ClassInfoDiffViewer::OnGenerateRow(
	TSharedPtr<FCGAS_DiffEntry> Item,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(SCGAS_DiffTableRow, OwnerTable, Item);
}

FReply SCGAS_ClassInfoDiffViewer::HandleRefreshClicked()
{
	RefreshDiff();
	return FReply::Handled();
}

FReply SCGAS_ClassInfoDiffViewer::HandleAcceptBaselineClicked()
{
	if (OnAcceptBaselineRequested.IsBound())
	{
		OnAcceptBaselineRequested.Execute();
		RefreshDiff();
	}
	return FReply::Handled();
}

void SCGAS_ClassInfoDiffViewer::OpenDiffWindow(
	const UCGAS_CharacterClassInfo* InCurrent,
	const UCGAS_CharacterClassInfo* InBaseline,
	TSharedPtr<SWidget> ParentWidget,
	FSimpleDelegate InOnAcceptBaseline,
	FOnGetBaselineClassInfo InOnGetBaseline)
{
	if (!InCurrent || IsRunningCommandlet() || !FSlateApplication::IsInitialized()) return;

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(FText::Format(
			CGAS_ED_LOC("Diff_Win_Title", "Asset Diff Viewer - {0}"),
			FText::FromString(InCurrent->GetName())))
		.ClientSize(FVector2D(880.0f, 520.0f))
		.SupportsMaximize(true)
		.SupportsMinimize(false)
		[
			SNew(SCGAS_ClassInfoDiffViewer)
			.CurrentInfo(InCurrent)
			.BaselineInfo(InBaseline)
			.OnAcceptBaselineRequested(InOnAcceptBaseline)
			.OnGetBaselineInfo(InOnGetBaseline)
		];

	if (ParentWidget.IsValid())
	{
		TSharedPtr<SWindow> ParentWindow = FSlateApplication::Get().FindWidgetWindow(ParentWidget.ToSharedRef());
		if (ParentWindow.IsValid())
		{
			FSlateApplication::Get().AddWindowAsNativeChild(Window, ParentWindow.ToSharedRef());
			return;
		}
	}

	FSlateApplication::Get().AddWindow(Window);
}
