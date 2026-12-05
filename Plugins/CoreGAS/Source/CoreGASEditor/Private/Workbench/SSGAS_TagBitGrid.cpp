// Copyright Cooker. All Rights Reserved.

#include "Workbench/SSGAS_TagBitGrid.h"
#include "Data/SGAS_TagRegistry.h"
#include "Types/SGAS_TagTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Styling/AppStyle.h"

void SSGAS_TagBitGrid::Construct(const FArguments& InArgs)
{
	RegistryPtr = InArgs._Registry;
	const TWeakPtr<SSGAS_TagBitGrid> WeakSelf = StaticCastWeakPtr<SSGAS_TagBitGrid>(AsWeak());

	ChildSlot
	[
		SNew(SVerticalBox)

		// 顶部统计与操作栏
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f, 4.0f, 4.0f, 8.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(StatsTextBlock, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.Text(NSLOCTEXT("CoreGAS", "RefreshGridBtn", "刷新网格"))
				.ToolTipText(NSLOCTEXT("CoreGAS", "RefreshGridToolTip", "重新扫描 TagBindings 并刷新位图分布"))
				.OnClicked_Lambda([WeakSelf]()
				{
					if (TSharedPtr<SSGAS_TagBitGrid> Pinned = WeakSelf.Pin()) Pinned->RefreshGrid();
					return FReply::Handled();
				})
			]
		]

		// 64 位网格容器 (8x8)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SAssignNew(GridPanel, SGridPanel)
			.FillColumn(0, 1.0f)
			.FillColumn(1, 1.0f)
			.FillColumn(2, 1.0f)
			.FillColumn(3, 1.0f)
			.FillColumn(4, 1.0f)
			.FillColumn(5, 1.0f)
			.FillColumn(6, 1.0f)
			.FillColumn(7, 1.0f)
		]
	];

	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(
		this, &SSGAS_TagBitGrid::HandleObjectPropertyChanged);

	RefreshGrid();
}

SSGAS_TagBitGrid::~SSGAS_TagBitGrid()
{
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
	}
}

void SSGAS_TagBitGrid::HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& PropertyChangedEvent)
{
	(void)PropertyChangedEvent;
	if (Object && Object == RegistryPtr.Get()) RefreshGrid();
}

void SSGAS_TagBitGrid::RefreshGrid()
{
	if (!GridPanel.IsValid()) return;

	GridPanel->ClearChildren();

	for (uint8 Bit = 0; Bit < 64; ++Bit)
	{
		const int32 Column = Bit % 8;
		const int32 Row = Bit / 8;

		GridPanel->AddSlot(Column, Row)
		.Padding(2.0f)
		[
			BuildCell(Bit)
		];
	}

	UpdateStatsText();
}

TSharedRef<SWidget> SSGAS_TagBitGrid::BuildCell(uint8 BitIndex)
{
	USGAS_TagRegistry* Registry = RegistryPtr.Get();

	TArray<const FSGAS_TagBinding*> Matches;
	if (Registry)
	{
		for (const FSGAS_TagBinding& Binding : Registry->TagBindings)
		{
			if (Binding.Bit == BitIndex) Matches.Add(&Binding);
		}
	}

	FLinearColor BgColor(0.06f, 0.06f, 0.08f, 0.85f); // 默认空闲暗色
	FLinearColor BorderColor(0.15f, 0.15f, 0.18f, 1.0f);
	FString CenterText = TEXT("Empty");
	FString GroupText;
	FString ToolTipText = FString::Printf(TEXT("Bit %d (0x%016llX)\n状态: 空闲 (Unallocated)"), BitIndex, 1ULL << BitIndex);

	if (Matches.Num() == 1)
	{
		const FSGAS_TagBinding* Single = Matches[0];
		const bool bHasValidTag = Single->Tag.IsValid();

		if (!bHasValidTag)
		{
			BgColor = FLinearColor(0.42f, 0.24f, 0.04f, 0.96f); // 空 Tag 警告橙色
			BorderColor = FLinearColor(0.95f, 0.65f, 0.15f, 1.0f);
			CenterText = TEXT("⚠ 空 Tag");
		}
		else if (Single->bDeprecated)
		{
			BgColor = FLinearColor(0.32f, 0.22f, 0.06f, 0.95f); // 废弃暗橙色
			BorderColor = FLinearColor(0.6f, 0.4f, 0.1f, 1.0f);
		}
		else
		{
			BgColor = FLinearColor(0.10f, 0.25f, 0.32f, 0.95f); // 正常青蓝色
			BorderColor = FLinearColor(0.2f, 0.45f, 0.6f, 1.0f);
		}

		const FString FullTag = bHasValidTag ? Single->Tag.ToString() : TEXT("<None>");
		if (bHasValidTag)
		{
			CenterText = FullTag.RightChop(FullTag.Find(TEXT("."), ESearchCase::IgnoreCase, ESearchDir::FromEnd) + 1);
			if (CenterText.IsEmpty()) CenterText = FullTag;
		}

		if (!Single->ExclusiveGroup.IsNone())
		{
			GroupText = FString::Printf(TEXT("[%s]"), *Single->ExclusiveGroup.ToString());
		}

		const TCHAR* StateDesc = !bHasValidTag
			? TEXT("⚠ 警告：未指定有效 GameplayTag")
			: (Single->bDeprecated ? TEXT("已废弃 (Deprecated)") : TEXT("有效 (Active)"));

		ToolTipText = FString::Printf(
			TEXT("Bit %d (0x%016llX)\n标签: %s\n互斥组: %s\n状态: %s"),
			BitIndex,
			1ULL << BitIndex,
			*FullTag,
			Single->ExclusiveGroup.IsNone() ? TEXT("无") : *Single->ExclusiveGroup.ToString(),
			StateDesc
		);
	}
	else if (Matches.Num() > 1)
	{
		// 冲突错误高亮红
		BgColor = FLinearColor(0.55f, 0.10f, 0.10f, 0.98f);
		BorderColor = FLinearColor(0.9f, 0.2f, 0.2f, 1.0f);
		CenterText = FString::Printf(TEXT("冲突 (%d)"), Matches.Num());

		ToolTipText = FString::Printf(TEXT("【警告：位冲突】Bit %d 被以下 %d 个标签重复占用：\n"), BitIndex, Matches.Num());
		for (const FSGAS_TagBinding* B : Matches)
		{
			const FString TagLabel = B->Tag.IsValid() ? B->Tag.ToString() : TEXT("<None>");
			ToolTipText += FString::Printf(TEXT(" - %s (组: %s)\n"), *TagLabel, *B->ExclusiveGroup.ToString());
		}
	}

	return SNew(SBorder)
		.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(BorderColor)
		.Padding(1.0f)
		.ToolTipText(FText::FromString(ToolTipText))
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(BgColor)
			.Padding(FMargin(2.0f, 2.0f))
			[
				SNew(SBox)
				.MinDesiredWidth(68.0f)
				.MinDesiredHeight(44.0f)
				[
					SNew(SVerticalBox)

					// 顶部：位索引序号
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(STextBlock)
							.Text(FText::AsNumber(BitIndex))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
							.ColorAndOpacity(FSlateColor(FLinearColor(0.7f, 0.7f, 0.7f, 0.8f)))
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.HAlign(HAlign_Right)
						[
							SNew(STextBlock)
							.Text(FText::FromString(GroupText))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 7))
							.ColorAndOpacity(FSlateColor(FLinearColor(0.9f, 0.7f, 0.3f, 0.9f)))
						]
					]

					// 中部：主要内容 (短 Tag 名或 Empty 或 冲突)
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(CenterText))
						.Font(FCoreStyle::GetDefaultFontStyle(Matches.Num() > 0 ? "Bold" : "Regular", 9))
						.ColorAndOpacity(FSlateColor(Matches.Num() > 1 ? FLinearColor::White : (Matches.Num() == 1 ? FLinearColor(0.95f, 0.95f, 0.95f) : FLinearColor(0.4f, 0.4f, 0.4f))))
					]
				]
			]
		];
}

void SSGAS_TagBitGrid::UpdateStatsText()
{
	if (!StatsTextBlock.IsValid()) return;

	USGAS_TagRegistry* Registry = RegistryPtr.Get();
	if (!Registry)
	{
		StatsTextBlock->SetText(NSLOCTEXT("CoreGAS", "NoRegistry", "未绑定有效的 TagRegistry"));
		return;
	}

	TSet<uint8> AllocatedBits;
	TSet<uint8> ConflictBits;
	int32 DeprecatedCount = 0;
	int32 OutOfRangeCount = 0;
	int32 EmptyTagCount = 0;

	for (const FSGAS_TagBinding& Binding : Registry->TagBindings)
	{
		if (Binding.Bit >= 64)
		{
			++OutOfRangeCount;
			continue;
		}

		if (AllocatedBits.Contains(Binding.Bit))
		{
			ConflictBits.Add(Binding.Bit);
		}
		else
		{
			AllocatedBits.Add(Binding.Bit);
		}

		if (!Binding.Tag.IsValid()) ++EmptyTagCount;
		if (Binding.bDeprecated) ++DeprecatedCount;
	}

	const int32 AllocatedCount = AllocatedBits.Num();
	const int32 FreeCount = FMath::Max(0, 64 - AllocatedCount);
	const int32 ConflictCount = ConflictBits.Num();

	FString StatsStr = FString::Printf(
		TEXT("位图分配统计：已占用 %d/64 位 | 剩余可用 %d 位 | 位冲突: %d 处 | 废弃标记: %d 个"),
		AllocatedCount,
		FreeCount,
		ConflictCount,
		DeprecatedCount
	);
	if (OutOfRangeCount > 0) StatsStr += FString::Printf(TEXT(" | 越界位(>=64): %d"), OutOfRangeCount);
	if (EmptyTagCount > 0) StatsStr += FString::Printf(TEXT(" | 空 Tag: %d"), EmptyTagCount);

	StatsTextBlock->SetText(FText::FromString(StatsStr));
	FLinearColor TextColor = FLinearColor(0.3f, 0.85f, 0.6f);
	if (ConflictCount > 0 || OutOfRangeCount > 0) TextColor = FLinearColor(1.0f, 0.4f, 0.4f);
	else if (EmptyTagCount > 0) TextColor = FLinearColor(1.0f, 0.78f, 0.3f);
	StatsTextBlock->SetColorAndOpacity(FSlateColor(TextColor));
}
