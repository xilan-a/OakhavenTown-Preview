// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Styling/AppStyle.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Workbench/Style/SDQ_EditorStyle.h"

/** Small stateless widget builders shared by the SDQ graph node widgets. All colours come from FSDQ_EditorStyle. */
namespace SDQNodeUI
{
	inline FLinearColor Col(const TCHAR* Key) { return FSDQ_EditorStyle::GetColor(FName(Key)); }

	inline const FSlateBrush* CardBrush() { return FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Brush.Card")); }
	inline const FSlateBrush* ChipBrush() { return FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Brush.Chip")); }
	inline const FSlateBrush* StripeBrush() { return FSDQ_EditorStyle::GetBrush(TEXT("SDQ.Brush.Stripe")); }

	/** Rounded surface card. */
	inline TSharedRef<SWidget> MakeCard(const TSharedRef<SWidget>& Content, const TCHAR* SurfaceKey = TEXT("SDQ.Surface.1"), const FMargin& Padding = FMargin(6.0f, 5.0f))
	{
		return SNew(SBorder)
			.BorderImage(CardBrush())
			.BorderBackgroundColor(Col(SurfaceKey))
			.Padding(Padding)
			[
				Content
			];
	}

	/** Card with a coloured vertical accent stripe on the left. */
	inline TSharedRef<SWidget> MakeStripeCard(const TSharedRef<SWidget>& Content, const TCHAR* AccentKey, const TCHAR* SurfaceKey = TEXT("SDQ.Surface.0"))
	{
		return SNew(SBorder)
			.BorderImage(CardBrush())
			.BorderBackgroundColor(Col(SurfaceKey))
			.Padding(0.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(3.0f)
					[
						SNew(SBorder)
						.BorderImage(StripeBrush())
						.BorderBackgroundColor(Col(AccentKey))
					]
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(6.0f, 5.0f)
				[
					Content
				]
			];
	}

	/** Pill-shaped label, optionally with a leading icon. */
	inline TSharedRef<SWidget> MakeChip(const FText& Text, const TCHAR* BgKey, const TCHAR* TextKey, const FSlateBrush* Icon = nullptr, const FText& Tooltip = FText::GetEmpty())
	{
		const FLinearColor TextColor = Col(TextKey);
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		if (Icon)
		{
			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, Text.IsEmpty() ? 0.0f : 3.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(12.0f)
					.HeightOverride(12.0f)
					[
						SNew(SImage)
						.Image(Icon)
						.ColorAndOpacity(FSlateColor(TextColor))
					]
				];
		}
		if (!Text.IsEmpty())
		{
			Row->AddSlot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(Text)
					.Font(FAppStyle::GetFontStyle("SmallFont"))
					.ColorAndOpacity(FSlateColor(TextColor))
				];
		}

		return SNew(SBorder)
			.BorderImage(ChipBrush())
			.BorderBackgroundColor(Col(BgKey))
			.Padding(FMargin(6.0f, 1.5f))
			.ToolTipText(Tooltip)
			[
				Row
			];
	}

	/** Bold coloured section caption. */
	inline TSharedRef<SWidget> MakeSectionLabel(const FText& Text, const TCHAR* ColorKey)
	{
		return SNew(STextBlock)
			.Text(Text)
			.Font(FAppStyle::GetFontStyle("SmallFontBold"))
			.ColorAndOpacity(FSlateColor(Col(ColorKey)));
	}

	// ---- Session-only expand/collapse state of node sections (scoped per graph instance, bounded & cleared on shutdown) ----

	using FSectionKey = TPair<FGuid, FName>;

	struct FSectionStateStore
	{
		static constexpr int32 MaxTrackedGraphs = 32;
		static constexpr int32 MaxSectionsPerGraph = 512;

		TMap<TWeakObjectPtr<const UObject>, TMap<FSectionKey, bool>> PerGraphStates;

		void PruneStale()
		{
			for (auto It = PerGraphStates.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid()) It.RemoveCurrent();
			}
			while (PerGraphStates.Num() > MaxTrackedGraphs)
			{
				auto It = PerGraphStates.CreateIterator();
				if (!It) break;
				It.RemoveCurrent();
			}
		}
	};

	inline FSectionStateStore& GetSectionStateStore()
	{
		static FSectionStateStore Store;
		return Store;
	}

	inline FSectionKey MakeSectionKey(const FGuid& NodeGuid, FName SectionId)
	{
		return FSectionKey(NodeGuid, SectionId);
	}

	inline bool IsSectionExpanded(const UObject* GraphContext, const FSectionKey& Key)
	{
		if (!IsValid(GraphContext) || !Key.Key.IsValid()) return false;
		FSectionStateStore& Store = GetSectionStateStore();
		const TMap<FSectionKey, bool>* GraphMap = Store.PerGraphStates.Find(TWeakObjectPtr<const UObject>(GraphContext));
		if (!GraphMap) return false;
		const bool* Found = GraphMap->Find(Key);
		return Found && *Found;
	}

	inline void SetSectionExpanded(const UObject* GraphContext, const FSectionKey& Key, bool bExpanded)
	{
		if (!IsValid(GraphContext) || !Key.Key.IsValid()) return;
		FSectionStateStore& Store = GetSectionStateStore();
		Store.PruneStale();

		TMap<FSectionKey, bool>& GraphMap = Store.PerGraphStates.FindOrAdd(TWeakObjectPtr<const UObject>(GraphContext));
		if (!bExpanded)
		{
			GraphMap.Remove(Key);
			return;
		}
		if (GraphMap.Num() >= FSectionStateStore::MaxSectionsPerGraph && !GraphMap.Contains(Key))
		{
			if (auto It = GraphMap.CreateIterator(); It) It.RemoveCurrent();
		}
		GraphMap.FindOrAdd(Key) = true;
	}

	inline void ClearSectionStates()
	{
		GetSectionStateStore().PerGraphStates.Reset();
	}
}
