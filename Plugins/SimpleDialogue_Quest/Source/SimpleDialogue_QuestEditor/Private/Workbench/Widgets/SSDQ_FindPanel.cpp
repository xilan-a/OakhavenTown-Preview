// Copyright @Xilan

#include "Workbench/Widgets/SSDQ_FindPanel.h"

#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/SDQ_EditorLoc.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Workbench/Graph/SDQ_GraphSearch.h"
#include "Workbench/SDQ_EditorGraph.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

SSDQ_FindPanel::~SSDQ_FindPanel()
{
	if (LocChangedHandle.IsValid() && !IsEngineExitRequested())
	{
		FSDQ_EditorLoc::OnLanguageChanged.Remove(LocChangedHandle);
	}
	LocChangedHandle.Reset();
}

void SSDQ_FindPanel::Construct(const FArguments& InArgs, USDQ_EditorGraph* InGraph)
{
	Graph = InGraph;
	OnResultActivated = InArgs._OnResultActivated;

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(6.0f, 4.0f)
		[
			SAssignNew(SearchBox, SSearchBox)
			.HintText(SDQ_ED_LOC("Find_Hint", "Search IDs, speakers, texts, options, directives..."))
			.OnTextChanged(this, &SSDQ_FindPanel::OnQueryChanged)
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(ListView, SListView<FItem>)
			.ListItemsSource(&Results)
			.OnGenerateRow(this, &SSDQ_FindPanel::OnGenerateRow)
			.OnMouseButtonDoubleClick(this, &SSDQ_FindPanel::OnDoubleClick)
			.SelectionMode(ESelectionMode::Single)
		]
	];

	LocChangedHandle = FSDQ_EditorLoc::OnLanguageChanged.AddSP(this, &SSDQ_FindPanel::HandleLanguageChanged);
}

void SSDQ_FindPanel::FocusSearchBox()
{
	if (SearchBox.IsValid()) FSlateApplication::Get().SetKeyboardFocus(SearchBox, EFocusCause::SetDirectly);
}

void SSDQ_FindPanel::OnQueryChanged(const FText& NewText)
{
	Query = NewText.ToString();
	Refresh();
}

void SSDQ_FindPanel::HandleLanguageChanged()
{
	if (SearchBox.IsValid())
	{
		SearchBox->SetHintText(SDQ_ED_LOC("Find_Hint", "Search IDs, speakers, texts, options, directives..."));
	}
	Refresh();
}

void SSDQ_FindPanel::Refresh()
{
	Results.Reset();
	const FString Trimmed = Query.TrimStartAndEnd();
	CachedHighlightText = FText::FromString(Trimmed);

	if (Trimmed.IsEmpty())
	{
		if (ListView.IsValid())
		{
			ListView->ClearSelection();
			ListView->RequestListRefresh();
		}
		return;
	}

	if (const USDQ_EditorGraph* GraphPtr = Graph.Get())
	{
		TMap<FGuid, FText> NodeLabels;
		NodeLabels.Reserve(GraphPtr->Nodes.Num());
		for (const UEdGraphNode* NodeObject : GraphPtr->Nodes)
		{
			if (!IsValid(NodeObject)) continue;
			if (const USDQ_EditorGraphNode* Node = Cast<USDQ_EditorGraphNode>(NodeObject); Node && Node->ModelGuid.IsValid())
			{
				NodeLabels.Add(Node->ModelGuid, SDQ::GraphSearch::DescribeNode(Node));
			}
			else if (NodeObject->NodeGuid.IsValid())
			{
				NodeLabels.Add(NodeObject->NodeGuid, NodeObject->GetNodeTitle(ENodeTitleType::ListView));
			}
		}

		for (const SDQ::GraphSearch::FMatch& Match : SDQ::GraphSearch::FindMatches(GraphPtr, Trimmed))
		{
			const FText* FoundLabel = NodeLabels.Find(Match.NodeModelGuid);
			Results.Add(MakeShared<FResultItem>(FResultItem{
				Match.NodeModelGuid,
				FoundLabel ? *FoundLabel : FText::GetEmpty(),
				Match.Field,
				Match.Snippet
			}));
		}
	}

	if (ListView.IsValid())
	{
		ListView->ClearSelection();
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SSDQ_FindPanel::OnGenerateRow(FItem Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	if (!Item.IsValid()) return SNew(STableRow<FItem>, OwnerTable);

	const USDQ_EditorGraph* GraphPtr = Graph.Get();
	const FName AccentKey = (GraphPtr && GraphPtr->GraphKind == ESDQ_EditorGraphKind::Quest)
		? FName(TEXT("SDQ.Accent.Quest"))
		: FName(TEXT("SDQ.Accent.Dialogue"));

	return SNew(STableRow<FItem>, OwnerTable)
		.Padding(FMargin(6.0f, 3.0f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(Item->NodeLabel)
				.HighlightText(CachedHighlightText)
				.Font(FAppStyle::GetFontStyle("SmallFontBold"))
				.ColorAndOpacity(FSlateColor(FSDQ_EditorStyle::GetColor(AccentKey)))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 8.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(Item->Field)
				.Font(FAppStyle::GetFontStyle("SmallFont"))
				.ColorAndOpacity(FSlateColor(FSDQ_EditorStyle::GetColor(TEXT("SDQ.Text.Muted"))))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Item->Snippet)
				.HighlightText(CachedHighlightText)
				.AutoWrapText(true)
			]
		];
}

void SSDQ_FindPanel::OnDoubleClick(FItem Item)
{
	if (Item.IsValid()) OnResultActivated.ExecuteIfBound(Item->NodeModelGuid);
}
