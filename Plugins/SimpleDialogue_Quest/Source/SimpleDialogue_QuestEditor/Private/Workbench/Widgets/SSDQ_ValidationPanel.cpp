// Copyright @Xilan

#include "Workbench/Widgets/SSDQ_ValidationPanel.h"

#include "CoreGlobals.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

namespace SDQValidationPanelInternal
{
	static const FSlateBrush* IconFor(EMessageSeverity::Type Severity)
	{
		if (Severity == EMessageSeverity::Error) return FAppStyle::GetBrush("Icons.Error");
		if (Severity == EMessageSeverity::Warning || Severity == EMessageSeverity::PerformanceWarning) return FAppStyle::GetBrush("Icons.Warning");
		return FAppStyle::GetBrush("Icons.Info");
	}

	static FLinearColor ColorFor(EMessageSeverity::Type Severity)
	{
		if (Severity == EMessageSeverity::Error) return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Severity.Error"));
		if (Severity == EMessageSeverity::Warning || Severity == EMessageSeverity::PerformanceWarning) return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Severity.Warning"));
		return FSDQ_EditorStyle::GetColor(TEXT("SDQ.Severity.Info"));
	}
}

SSDQ_ValidationPanel::~SSDQ_ValidationPanel()
{
	if (LocChangedHandle.IsValid() && !IsEngineExitRequested())
	{
		FSDQ_EditorLoc::OnLanguageChanged.Remove(LocChangedHandle);
	}
	LocChangedHandle.Reset();
}

SSDQ_ValidationPanel::ECategory SSDQ_ValidationPanel::Categorize(EMessageSeverity::Type Severity)
{
	if (Severity == EMessageSeverity::Error) return ECategory::Error;
	if (Severity == EMessageSeverity::Warning || Severity == EMessageSeverity::PerformanceWarning) return ECategory::Warning;
	return ECategory::Info;
}

void SSDQ_ValidationPanel::Construct(const FArguments& InArgs)
{
	OnIssueActivated = InArgs._OnIssueActivated;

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
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				MakeFilterButton(ECategory::Error, ErrorFilterLabel, TEXT("SDQ.Accent.Terminal.Fail"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				MakeFilterButton(ECategory::Warning, WarningFilterLabel, TEXT("SDQ.Accent.Quest"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				MakeFilterButton(ECategory::Info, InfoFilterLabel, TEXT("SDQ.Accent.Dialogue"))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(ListView, SListView<FItem>)
			.ListItemsSource(&VisibleIssues)
			.OnGenerateRow(this, &SSDQ_ValidationPanel::OnGenerateRow)
			.OnMouseButtonDoubleClick(this, &SSDQ_ValidationPanel::OnDoubleClick)
			.SelectionMode(ESelectionMode::Single)
		]
	];

	RefreshFilterLabels();
	LocChangedHandle = FSDQ_EditorLoc::OnLanguageChanged.AddSP(this, &SSDQ_ValidationPanel::HandleLanguageChanged);
}

ECheckBoxState SSDQ_ValidationPanel::GetFilterCheckState(ECategory Category) const
{
	const bool bEnabled = Category == ECategory::Error ? bShowErrors : (Category == ECategory::Warning ? bShowWarnings : bShowInfo);
	return bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SSDQ_ValidationPanel::OnFilterCheckStateChanged(ECheckBoxState NewState, ECategory Category)
{
	const bool bChecked = NewState == ECheckBoxState::Checked;
	if (Category == ECategory::Error) bShowErrors = bChecked;
	else if (Category == ECategory::Warning) bShowWarnings = bChecked;
	else bShowInfo = bChecked;
	RebuildVisible();
}

TSharedRef<SWidget> SSDQ_ValidationPanel::MakeFilterButton(ECategory Category, TSharedPtr<STextBlock>& OutLabelText, const TCHAR* ColorKey)
{
	return SNew(SCheckBox)
		.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
		.IsChecked(this, &SSDQ_ValidationPanel::GetFilterCheckState, Category)
		.OnCheckStateChanged(this, &SSDQ_ValidationPanel::OnFilterCheckStateChanged, Category)
		[
			SAssignNew(OutLabelText, STextBlock)
			.Margin(FMargin(6.0f, 2.0f))
			.ColorAndOpacity(FSlateColor(FSDQ_EditorStyle::GetColor(FName(ColorKey))))
		];
}

void SSDQ_ValidationPanel::RefreshFilterLabels()
{
	if (ErrorFilterLabel.IsValid())
	{
		ErrorFilterLabel->SetText(FText::Format(SDQ_ED_LOC("Valid_Errors", "Errors {0}"), FText::AsNumber(ErrorCount)));
	}
	if (WarningFilterLabel.IsValid())
	{
		WarningFilterLabel->SetText(FText::Format(SDQ_ED_LOC("Valid_Warnings", "Warnings {0}"), FText::AsNumber(WarningCount)));
	}
	if (InfoFilterLabel.IsValid())
	{
		InfoFilterLabel->SetText(FText::Format(SDQ_ED_LOC("Valid_Info", "Info {0}"), FText::AsNumber(InfoCount)));
	}
}

void SSDQ_ValidationPanel::HandleLanguageChanged()
{
	RefreshFilterLabels();
	if (ListView.IsValid()) ListView->RebuildList();
}

void SSDQ_ValidationPanel::SetIssues(const TArray<FSDQ_GraphValidationIssue>& InIssues)
{
	AllIssues.Reset(InIssues.Num());
	ErrorCount = WarningCount = InfoCount = 0;
	for (const FSDQ_GraphValidationIssue& Issue : InIssues)
	{
		AllIssues.Add(MakeShared<FSDQ_GraphValidationIssue>(Issue));
		switch (Categorize(Issue.Severity))
		{
		case ECategory::Error: ++ErrorCount; break;
		case ECategory::Warning: ++WarningCount; break;
		default: ++InfoCount; break;
		}
	}
	RefreshFilterLabels();
	RebuildVisible();
}

void SSDQ_ValidationPanel::RebuildVisible()
{
	VisibleIssues.Reset();
	for (const FItem& Item : AllIssues)
	{
		if (!Item.IsValid()) continue;
		const ECategory Category = Categorize(Item->Severity);
		if ((Category == ECategory::Error && bShowErrors) || (Category == ECategory::Warning && bShowWarnings) || (Category == ECategory::Info && bShowInfo))
		{
			VisibleIssues.Add(Item);
		}
	}
	if (ListView.IsValid())
	{
		ListView->ClearSelection();
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SSDQ_ValidationPanel::OnGenerateRow(FItem Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (!Item.IsValid()) return SNew(STableRow<FItem>, OwnerTable);

	return SNew(STableRow<FItem>, OwnerTable)
		.Padding(FMargin(6.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Top)
			.Padding(0.0f, 1.0f, 6.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(14.0f)
				.HeightOverride(14.0f)
				[
					SNew(SImage)
					.Image(SDQValidationPanelInternal::IconFor(Item->Severity))
					.ColorAndOpacity(FSlateColor(SDQValidationPanelInternal::ColorFor(Item->Severity)))
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Item->Message)
				.AutoWrapText(true)
				.ToolTipText(Item->NodeModelGuid.IsValid() ? SDQ_ED_TIP("Valid_JumpHint", "Double-click to jump to the node") : FText::GetEmpty())
			]
		];
}

void SSDQ_ValidationPanel::OnDoubleClick(FItem Item)
{
	if (Item.IsValid() && Item->NodeModelGuid.IsValid()) OnIssueActivated.ExecuteIfBound(Item->NodeModelGuid);
}
