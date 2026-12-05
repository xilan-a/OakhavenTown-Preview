// Copyright @Xilan

#include "UI/SDQ_QuestListEntryWidget.h"
#include "UI/SDQ_QuestListObject.h"
#include "Data/SDQ_QuestAsset.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"

TSharedRef<SWidget> USDQ_QuestListEntryWidget::RebuildWidget()
{
	EnsureDefaultWidgetTree();
	return Super::RebuildWidget();
}

void USDQ_QuestListEntryWidget::EnsureDefaultWidgetTree()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (!WidgetTree) return;

	// Only construct a fallback tree when no Blueprint root widget exists (never clobber non-HorizontalBox Blueprint roots).
	if (WidgetTree->RootWidget) return;

	UHorizontalBox* RootRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("EntryRootRow"));
	if (!RootRow) return;
	WidgetTree->RootWidget = RootRow;

	UOverlay* BadgeOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("BadgeOverlay"));
	if (BadgeOverlay)
	{
		if (UHorizontalBoxSlot* BadgeSlot = RootRow->AddChildToHorizontalBox(BadgeOverlay))
		{
			BadgeSlot->SetVerticalAlignment(VAlign_Center);
			BadgeSlot->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		}
	}

	Image_TrackingBadge = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_TrackingBadge"));
	if (Image_TrackingBadge && BadgeOverlay)
	{
		if (UOverlaySlot* ImgSlot = BadgeOverlay->AddChildToOverlay(Image_TrackingBadge))
		{
			ImgSlot->SetHorizontalAlignment(HAlign_Center);
			ImgSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	Text_TrackingNumber = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_TrackingNumber"));
	if (Text_TrackingNumber && BadgeOverlay)
	{
		if (UOverlaySlot* NumSlot = BadgeOverlay->AddChildToOverlay(Text_TrackingNumber))
		{
			NumSlot->SetHorizontalAlignment(HAlign_Center);
			NumSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	Text_QuestTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_QuestTitle"));
	if (Text_QuestTitle)
	{
		if (UHorizontalBoxSlot* TitleSlot = RootRow->AddChildToHorizontalBox(Text_QuestTitle))
		{
			TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TitleSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	Text_QuestProgress = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_QuestProgress"));
	if (Text_QuestProgress)
	{
		if (UHorizontalBoxSlot* ProgSlot = RootRow->AddChildToHorizontalBox(Text_QuestProgress))
		{
			ProgSlot->SetVerticalAlignment(VAlign_Center);
			ProgSlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
		}
	}
}

void USDQ_QuestListEntryWidget::ResetEntryDisplay()
{
	if (Text_QuestTitle) Text_QuestTitle->SetText(FText::GetEmpty());
	if (Text_QuestProgress)
	{
		Text_QuestProgress->SetText(FText::GetEmpty());
		Text_QuestProgress->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Image_TrackingBadge)
	{
		Image_TrackingBadge->SetColorAndOpacity(FLinearColor::White);
		Image_TrackingBadge->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (Text_TrackingNumber)
	{
		Text_TrackingNumber->SetText(FText::GetEmpty());
		Text_TrackingNumber->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void USDQ_QuestListEntryWidget::NativeOnEntryReleased()
{
	IUserObjectListEntry::NativeOnEntryReleased();
	ResetEntryDisplay();
}

void USDQ_QuestListEntryWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);

	const USDQ_QuestListObject* QuestItem = Cast<USDQ_QuestListObject>(ListItemObject);
	if (!QuestItem)
	{
		ResetEntryDisplay();
		return;
	}

	if (Text_QuestTitle)
	{
		FText TitleText = QuestItem->FormattedQuestName;
		if (TitleText.IsEmpty() && QuestItem->QuestAsset)
		{
			TitleText = QuestItem->QuestAsset->QuestName;
		}
		Text_QuestTitle->SetText(TitleText);
	}

	if (Text_QuestProgress)
	{
		Text_QuestProgress->SetText(FText::FromString(QuestItem->ProgressString));
		Text_QuestProgress->SetVisibility(QuestItem->ProgressString.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}

	const bool bHasTracking = QuestItem->MapTrackingNumber > 0;
	if (Image_TrackingBadge)
	{
		Image_TrackingBadge->SetColorAndOpacity(QuestItem->MapTrackingColor);
		Image_TrackingBadge->SetVisibility(bHasTracking ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}

	if (Text_TrackingNumber)
	{
		Text_TrackingNumber->SetText(bHasTracking ? FText::AsNumber(QuestItem->MapTrackingNumber) : FText::GetEmpty());
		Text_TrackingNumber->SetVisibility(bHasTracking ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}
