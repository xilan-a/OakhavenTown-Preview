// Copyright @Xilan

#include "UI/NI_HoverItem.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Fonts/SlateFontInfo.h"
#include "Data/NI_InventoryItem.h"
#include "GameFramework/PlayerController.h"
#include "Solvers/NI_WidgetUtils.h"
#include "Styling/CoreStyle.h"

void UNI_HoverItem::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	ApplyGhostVisualStyle();

	if (IsValid(Text_StackCount))
	{
		const FSlateFontInfo FontInfo = Text_StackCount->GetFont();
		BaseStackFontSize = FMath::Max(1, FontInfo.Size);
		BaseStackOutlineSize = FontInfo.OutlineSettings.OutlineSize;
		AppliedStackFontSize = FontInfo.Size;
	}
}

void UNI_HoverItem::NativeConstruct()
{
	Super::NativeConstruct();
	ApplyGhostVisualStyle();
	UpdateStackTextScale();
	UpdateCursorPosition();
}

void UNI_HoverItem::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdateCursorPosition();
}

void UNI_HoverItem::ApplyGhostVisualStyle()
{
	// 拖拽幽灵图标必须全程 HitTestInvisible，防止挡住鼠标点击/释放落点检测
	SetVisibility(ESlateVisibility::HitTestInvisible);
	SetRenderOpacity(0.82f);

	if (WidgetTree && IsValid(WidgetTree->RootWidget))
	{
		WidgetTree->RootWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (IsValid(Image_Icon))
	{
		Image_Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (IsValid(Text_StackCount))
	{
		Text_StackCount->SetVisibility(StackCount > 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UNI_HoverItem::UpdateCursorPosition()
{
	if (!IsInViewport()) return;

	APlayerController* PC = GetOwningPlayer();
	UObject* WorldContext = IsValid(PC) ? static_cast<UObject*>(PC) : static_cast<UObject*>(this);
	const FVector2D MouseViewportPos = UWidgetLayoutLibrary::GetMousePositionOnViewport(WorldContext);
	SetPositionInViewport(MouseViewportPos, false);
}

void UNI_HoverItem::SetImageBrush(const FSlateBrush& Brush) const
{
	if (!IsValid(Image_Icon)) return;

	const FVector2D IconSize(DesiredIconSize, DesiredIconSize);
	FSlateBrush SizedBrush = Brush;
	SizedBrush.ImageSize = IconSize;
	if (SizedBrush.GetResourceObject() != nullptr && SizedBrush.DrawAs == ESlateBrushDrawType::NoDrawType)
	{
		SizedBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	Image_Icon->SetVisibility(SizedBrush.DrawAs == ESlateBrushDrawType::NoDrawType
		? ESlateVisibility::Collapsed
		: ESlateVisibility::HitTestInvisible);
	Image_Icon->SetDesiredSizeOverride(IconSize);
	Image_Icon->SetBrush(SizedBrush);
	Image_Icon->InvalidateLayoutAndVolatility();
}

void UNI_HoverItem::UpdateStackCount(int32 Count)
{
	StackCount = Count;

	if (!Text_StackCount) return;

	if (Count > 0)
	{
		Text_StackCount->SetText(FText::AsNumber(Count));
		Text_StackCount->SetVisibility(ESlateVisibility::HitTestInvisible);
		UpdateStackTextScale();
	}
	else
	{
		Text_StackCount->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UNI_HoverItem::SetDesiredIconSize(float InSize)
{
	DesiredIconSize = FMath::Max(1.0f, InSize);
	const FVector2D IconSize(DesiredIconSize, DesiredIconSize);
	if (IsValid(Image_Icon))
	{
		FSlateBrush SizedBrush = Image_Icon->GetBrush();
		SizedBrush.ImageSize = IconSize;
		Image_Icon->SetDesiredSizeOverride(IconSize);
		Image_Icon->SetBrush(SizedBrush);
		Image_Icon->InvalidateLayoutAndVolatility();
	}
	if (IsInViewport())
	{
		SetDesiredSizeInViewport(IconSize);
	}
	UpdateStackTextScale();
}

void UNI_HoverItem::UpdateStackTextScale()
{
	if (!Text_StackCount) return;

	FVector2D AnchorSize = GetCachedGeometry().GetLocalSize();
	if (Image_Icon)
	{
		const FVector2D IconSize = Image_Icon->GetCachedGeometry().GetLocalSize();
		if (!IconSize.IsNearlyZero())
		{
			AnchorSize = IconSize;
		}
	}

	// 第一帧 cursor widget 还未完成布局，GetCachedGeometry 会返回 0；
	// 此时回退到由 BeginLocalDrag 传入的 TileSize，保证 UpdateStackCount
	// 第一次调用就能把字号设到目标值，避免下一帧才修正导致的「堆叠数抖动」。
	float ReferenceSize = FMath::Min(AnchorSize.X, AnchorSize.Y);
	if (ReferenceSize <= KINDA_SMALL_NUMBER)
	{
		ReferenceSize = DesiredIconSize;
		if (ReferenceSize <= KINDA_SMALL_NUMBER) return;
	}

	const int32 DesiredFontSize = UNI_WidgetUtils::ComputeStackTextFontSize(
		StackCount, ReferenceSize, BaseStackFontSize);

	if (DesiredFontSize == AppliedStackFontSize && FMath::IsNearlyEqual(ReferenceSize, LastFontAnchorSize, 0.5f)) return;

	FSlateFontInfo FontInfo = Text_StackCount->GetFont();
	if (!FontInfo.HasValidFont()) FontInfo = FCoreStyle::GetDefaultFontStyle("Bold", DesiredFontSize);
	FontInfo.Size = DesiredFontSize;
	FontInfo.OutlineSettings.OutlineSize = FMath::Max(BaseStackOutlineSize, FMath::Max(1, DesiredFontSize / 12));
	Text_StackCount->SetFont(FontInfo);

	AppliedStackFontSize = DesiredFontSize;
	LastFontAnchorSize = ReferenceSize;
}

FGameplayTag UNI_HoverItem::GetItemType() const
{
	if (InventoryItem.IsValid()) return InventoryItem->GetItemManifest().GetItemTypeTag();

	return FGameplayTag();
}

void UNI_HoverItem::SetIsStackable(bool bStacks)
{
	bIsStackable = bStacks;
	if (!bStacks && Text_StackCount)
	{
		Text_StackCount->SetVisibility(ESlateVisibility::Collapsed);
	}
}
