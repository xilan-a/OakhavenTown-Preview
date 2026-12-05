// Copyright @Xilan

#include "UI/NI_InventorySlot.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ContentWidget.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Data/NI_InventoryItem.h"
#include "Solvers/NI_FontUtils.h"
#include "UI/NI_ItemPopUp.h"

TSharedRef<SWidget> UNI_InventorySlot::RebuildWidget()
{
	EnsureFilterOverlayWidgets();
	return Super::RebuildWidget();
}

void UNI_InventorySlot::NativeOnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseEnter(MyGeometry, MouseEvent);

	OnGridSlotHovered.Broadcast(TileIndex, MouseEvent);
}

void UNI_InventorySlot::NativeOnMouseLeave(const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseLeave(MouseEvent);

	OnGridSlotUnhovered.Broadcast(TileIndex, MouseEvent);
}

void UNI_InventorySlot::NativeDestruct()
{
	if (ItemPopUp.IsValid())
	{
		ItemPopUp->OnPopUpDestructed.RemoveDynamic(this, &UNI_InventorySlot::OnItemPopUpDestruct);
		ItemPopUp.Reset();
	}
	Super::NativeDestruct();
}

FReply UNI_InventorySlot::NativeOnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	OnGridSlotClicked.Broadcast(TileIndex, MouseEvent);
	return FReply::Handled();
}

FReply UNI_InventorySlot::NativeOnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	OnGridSlotMouseUp.Broadcast(TileIndex, MouseEvent);
	return FReply::Handled();
}

void UNI_InventorySlot::SetItemPopUp(UNI_ItemPopUp* PopUp)
{
	if (ItemPopUp.IsValid())
	{
		ItemPopUp->OnPopUpDestructed.RemoveDynamic(this, &UNI_InventorySlot::OnItemPopUpDestruct);
	}
	ItemPopUp = PopUp;
	if (ItemPopUp.IsValid())
	{
		ItemPopUp->SetGridIndex(GetTileIndex());
		ItemPopUp->OnPopUpDestructed.AddUniqueDynamic(this, &UNI_InventorySlot::OnItemPopUpDestruct);
	}
}

void UNI_InventorySlot::SetDesiredSlotSize(float InSize)
{
	const float ClampedSize = FMath::Max(1.0f, InSize);
	if (bHasAppliedBrush &&
		LastAppliedBrushState == GridSlotState &&
		FMath::IsNearlyEqual(LastAppliedBrushSize, ClampedSize, 0.01f)) return;

	DesiredSlotSize = ClampedSize;

	switch (GridSlotState)
	{
	case ENI_GridSlotState::Occupied:
		ApplyGridSlotBrush(Brush_Occupied);
		break;
	case ENI_GridSlotState::Selected:
		ApplyGridSlotBrush(Brush_Selected);
		break;
	case ENI_GridSlotState::GrayedOut:
		ApplyGridSlotBrush(Brush_GrayedOut);
		break;
	case ENI_GridSlotState::Unoccupied:
	default:
		ApplyGridSlotBrush(Brush_Unoccupied);
		break;
	}
}

void UNI_InventorySlot::SetOccupiedTexture()
{
	GridSlotState = ENI_GridSlotState::Occupied;
	ApplyGridSlotBrush(Brush_Occupied);
}

void UNI_InventorySlot::SetUnoccupiedTexture()
{
	GridSlotState = ENI_GridSlotState::Unoccupied;
	ApplyGridSlotBrush(Brush_Unoccupied);
}

void UNI_InventorySlot::SetSelectedTexture()
{
	GridSlotState = ENI_GridSlotState::Selected;
	ApplyGridSlotBrush(Brush_Selected);
}

void UNI_InventorySlot::SetGrayedOutTexture()
{
	GridSlotState = ENI_GridSlotState::GrayedOut;
	ApplyGridSlotBrush(Brush_GrayedOut);
}

void UNI_InventorySlot::OnItemPopUpDestruct(UUserWidget* Menu)
{
	ItemPopUp.Reset();
}

void UNI_InventorySlot::SetInventoryItem(UNI_InventoryItem* Item)
{
	InventoryItem = Item;
}

void UNI_InventorySlot::ApplyGridSlotBrush(const FSlateBrush& Brush)
{
	if (!IsValid(Image_GridSlot)) return;
	if (bHasAppliedBrush &&
		LastAppliedBrushState == GridSlotState &&
		FMath::IsNearlyEqual(LastAppliedBrushSize, DesiredSlotSize, 0.01f)) return;

	FSlateBrush SizedBrush = Brush;
	SizedBrush.ImageSize = FVector2D(DesiredSlotSize, DesiredSlotSize);
	Image_GridSlot->SetBrush(SizedBrush);
	bHasAppliedBrush = true;
	LastAppliedBrushState = GridSlotState;
	LastAppliedBrushSize = DesiredSlotSize;
}

void UNI_InventorySlot::EnsureFilterOverlayWidgets()
{
	if (IsValid(FilterTintBorder) && IsValid(FilterBadgeBorder) && IsValid(FilterBadgeText)) return;
	if (!WidgetTree) return;

	UImage* SlotImage = IsValid(Image_GridSlot)
		? Image_GridSlot.Get()
		: Cast<UImage>(GetWidgetFromName(TEXT("Image_GridSlot")));
	if (!IsValid(SlotImage)) return;

	auto CreateOverlayWidgets = [this]()
	{
		if (!IsValid(FilterTintBorder))
		{
			FilterTintBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FilterTintBorder"));
			FilterTintBorder->SetVisibility(ESlateVisibility::Collapsed);
			FilterTintBorder->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
			FilterTintBorder->SetPadding(FMargin(0.0f));
		}
		if (!IsValid(FilterBadgeBorder))
		{
			FilterBadgeBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FilterBadgeBorder"));
			FilterBadgeBorder->SetVisibility(ESlateVisibility::Collapsed);
			FilterBadgeBorder->SetPadding(FMargin(4.0f, 1.5f, 4.0f, 1.5f));
		}
		if (!IsValid(FilterBadgeText))
		{
			FilterBadgeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FilterBadgeText"));
			FilterBadgeText->SetVisibility(ESlateVisibility::HitTestInvisible);
			FilterBadgeText->SetFont(FNI_FontUtils::MakeFontInfo(9, TEXT("Bold")));
			FilterBadgeText->SetShadowOffset(FVector2D(1.0f, 1.0f));
			FilterBadgeText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.9f));
			FilterBadgeBorder->SetContent(FilterBadgeText);
		}
	};

	UPanelWidget* Parent = SlotImage->GetParent();
	if (UOverlay* ExistingOverlay = Cast<UOverlay>(Parent))
	{
		CreateOverlayWidgets();
		if (UOverlaySlot* TintSlot = ExistingOverlay->AddChildToOverlay(FilterTintBorder))
		{
			TintSlot->SetHorizontalAlignment(HAlign_Fill);
			TintSlot->SetVerticalAlignment(VAlign_Fill);
		}
		if (UOverlaySlot* BadgeSlot = ExistingOverlay->AddChildToOverlay(FilterBadgeBorder))
		{
			BadgeSlot->SetHorizontalAlignment(HAlign_Left);
			BadgeSlot->SetVerticalAlignment(VAlign_Top);
			BadgeSlot->SetPadding(FMargin(3.0f, 3.0f, 3.0f, 0.0f));
		}
		return;
	}

	if (UCanvasPanel* CanvasParent = Cast<UCanvasPanel>(Parent))
	{
		CreateOverlayWidgets();
		if (UCanvasPanelSlot* TintSlot = CanvasParent->AddChildToCanvas(FilterTintBorder))
		{
			TintSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			TintSlot->SetOffsets(FMargin(0.0f));
			TintSlot->SetZOrder(2);
		}
		if (UCanvasPanelSlot* BadgeSlot = CanvasParent->AddChildToCanvas(FilterBadgeBorder))
		{
			BadgeSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
			BadgeSlot->SetOffsets(FMargin(3.0f, 3.0f, 0.0f, 0.0f));
			BadgeSlot->SetAutoSize(true);
			BadgeSlot->SetZOrder(3);
		}
		return;
	}

	// Avoid mutating WidgetTree->RootWidget after Slate TakeWidget() has already built the tree.
	if (WidgetTree->RootWidget == SlotImage && GetCachedWidget().IsValid()) return;

	UOverlay* WrapperOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_SlotFilterHost"));
	if (!IsValid(WrapperOverlay)) return;

	if (UContentWidget* ContentParent = Cast<UContentWidget>(Parent))
	{
		ContentParent->SetContent(WrapperOverlay);
	}
	else if (WidgetTree->RootWidget == SlotImage)
	{
		WidgetTree->RootWidget = WrapperOverlay;
	}
	else
	{
		return;
	}

	CreateOverlayWidgets();
	if (UOverlaySlot* ImgSlot = WrapperOverlay->AddChildToOverlay(SlotImage))
	{
		ImgSlot->SetHorizontalAlignment(HAlign_Fill);
		ImgSlot->SetVerticalAlignment(VAlign_Fill);
	}
	if (UOverlaySlot* TintSlot = WrapperOverlay->AddChildToOverlay(FilterTintBorder))
	{
		TintSlot->SetHorizontalAlignment(HAlign_Fill);
		TintSlot->SetVerticalAlignment(VAlign_Fill);
	}
	if (UOverlaySlot* BadgeSlot = WrapperOverlay->AddChildToOverlay(FilterBadgeBorder))
	{
		BadgeSlot->SetHorizontalAlignment(HAlign_Left);
		BadgeSlot->SetVerticalAlignment(VAlign_Top);
		BadgeSlot->SetPadding(FMargin(3.0f, 3.0f, 3.0f, 0.0f));
	}
}

void UNI_InventorySlot::UpdateFilterTintVisual()
{
	if (!bFilterHasRule && FilterDragMatchState == 0 && !bPredictionPending)
	{
		if (IsValid(FilterTintBorder)) FilterTintBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	EnsureFilterOverlayWidgets();
	if (!IsValid(FilterTintBorder)) return;

	FLinearColor TintColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.0f);
	if (FilterDragMatchState < 0)
	{
		TintColor = FLinearColor(0.88f, 0.14f, 0.12f, 0.34f);
	}
	else if (FilterDragMatchState > 0)
	{
		TintColor = FLinearColor(0.14f, 0.82f, 0.38f, 0.26f);
	}
	else if (bPredictionPending)
	{
		TintColor = FLinearColor(0.20f, 0.72f, 0.96f, 0.24f);
	}
	else if (bFilterHasRule)
	{
		TintColor = bFilterIsWhitelist
			? FLinearColor(0.08f, 0.56f, 0.90f, 0.20f)
			: FLinearColor(0.88f, 0.24f, 0.12f, 0.20f);
	}

	FilterTintBorder->SetBrushColor(TintColor);
	FilterTintBorder->SetVisibility(TintColor.A > 0.01f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UNI_InventorySlot::SetPredictionPendingVisual(bool bPending)
{
	if (bPredictionPending == bPending) return;
	bPredictionPending = bPending;
	UpdateFilterTintVisual();
}

void UNI_InventorySlot::SetSlotFilterVisual(
	bool bHasRule,
	bool bIsWhitelist,
	const FText& ShortBadgeText,
	const FText& RuleTooltipText,
	int32 DragMatchState)
{
	const FString BadgeStr = ShortBadgeText.ToString();
	const FString TooltipStr = RuleTooltipText.ToString();
	const bool bHasItem = IsValid(InventoryItem.Get());

	if (bHasAppliedFilterVisual &&
		bFilterHasRule == bHasRule &&
		bFilterIsWhitelist == bIsWhitelist &&
		FilterDragMatchState == DragMatchState &&
		bLastFilterHadItem == bHasItem &&
		LastFilterBadgeStr == BadgeStr &&
		LastFilterTooltipStr == TooltipStr) return;

	bFilterHasRule = bHasRule;
	bFilterIsWhitelist = bIsWhitelist;
	FilterDragMatchState = DragMatchState;
	bLastFilterHadItem = bHasItem;
	LastFilterBadgeStr = BadgeStr;
	LastFilterTooltipStr = TooltipStr;
	bHasAppliedFilterVisual = true;

	if (!bHasRule && DragMatchState == 0)
	{
		UpdateFilterTintVisual();
		if (IsValid(FilterBadgeBorder)) FilterBadgeBorder->SetVisibility(ESlateVisibility::Collapsed);
		SetToolTipText(FText::GetEmpty());
		return;
	}

	EnsureFilterOverlayWidgets();
	UpdateFilterTintVisual();

	if (IsValid(FilterBadgeBorder) && IsValid(FilterBadgeText))
	{
		const bool bShowBadge = bHasRule && !ShortBadgeText.IsEmpty();
		if (bShowBadge)
		{
			const FLinearColor BadgeBg = bIsWhitelist
				? FLinearColor(0.04f, 0.28f, 0.46f, 0.90f)
				: FLinearColor(0.46f, 0.12f, 0.08f, 0.90f);
			const FLinearColor BadgeFg = bIsWhitelist
				? FLinearColor(0.76f, 0.95f, 1.0f, 1.0f)
				: FLinearColor(1.0f, 0.82f, 0.72f, 1.0f);
			FilterBadgeBorder->SetBrushColor(BadgeBg);
			FilterBadgeText->SetText(ShortBadgeText);
			FilterBadgeText->SetColorAndOpacity(FSlateColor(BadgeFg));
			FilterBadgeBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			FilterBadgeBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	SetToolTipText((bHasRule && !bHasItem) ? RuleTooltipText : FText::GetEmpty());
}
