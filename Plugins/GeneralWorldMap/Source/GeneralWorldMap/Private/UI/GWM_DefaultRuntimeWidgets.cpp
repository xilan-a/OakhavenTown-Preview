// Copyright @Xilan. Production Pure-C++ Default Runtime Widgets for GeneralWorldMap.

#include "UI/GWM_DefaultRuntimeWidgets.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/RetainerBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "TextureResource.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "GWM_DefaultRuntimeWidgets"

namespace GWM_DefaultUI_Private
{
	// Unified Cooker Obsidian + Antique Gold theme tokens
	const FLinearColor BackdropObsidian(0.022f, 0.026f, 0.034f, 0.96f);
	const FLinearColor PanelObsidian(0.038f, 0.043f, 0.052f, 0.94f);
	const FLinearColor CardObsidian(0.055f, 0.062f, 0.075f, 0.94f);
	const FLinearColor GoldOutline(0.76f, 0.59f, 0.28f, 0.88f);
	const FLinearColor GoldAccent(0.94f, 0.80f, 0.46f, 1.0f);
	const FLinearColor WarmIvory(0.94f, 0.92f, 0.88f, 1.0f);
	const FLinearColor MutedText(0.70f, 0.72f, 0.76f, 0.95f);
	const FLinearColor SuccessEmerald(0.32f, 0.88f, 0.56f, 1.0f);
	const FLinearColor DangerCoral(0.96f, 0.42f, 0.36f, 1.0f);

	static UTexture2D* CreateTransientRGBA(int32 Width, int32 Height, TFunctionRef<FColor(float NormX, float NormY)> PixelFn)
	{
		if (IsRunningDedicatedServer() || Width <= 0 || Height <= 0) return nullptr;

		UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
		if (!Texture) return nullptr;

		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->Filter = TF_Bilinear;

		if (FTexturePlatformData* PlatformData = Texture->GetPlatformData())
		{
			if (PlatformData->Mips.Num() > 0)
			{
				FTexture2DMipMap& Mip = PlatformData->Mips[0];
				if (void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE))
				{
					FColor* Pixels = static_cast<FColor*>(Data);
					const float HalfW = (Width - 1) * 0.5f;
					const float HalfH = (Height - 1) * 0.5f;
					for (int32 Y = 0; Y < Height; ++Y)
					{
						for (int32 X = 0; X < Width; ++X)
						{
							const float NX = (X - HalfW) / FMath::Max(1.0f, HalfW);
							const float NY = (Y - HalfH) / FMath::Max(1.0f, HalfH);
							Pixels[Y * Width + X] = PixelFn(NX, NY);
						}
					}
					Mip.BulkData.Unlock();
				}
			}
		}

		Texture->UpdateResource();
		return Texture;
	}

	/** 64x64 圆形带暗描边与高光内环 POI 图标（可由 IconColor 自由着色）。 */
	static UTexture2D* CreateCirclePinTexture()
	{
		return CreateTransientRGBA(64, 64, [](float NX, float NY) -> FColor
		{
			const float R = FMath::Sqrt(NX * NX + NY * NY);
			if (R > 0.90f) return FColor(0, 0, 0, 0);

			const float OuterAlpha = FMath::Clamp((0.90f - R) * 14.0f, 0.0f, 1.0f);
			if (R > 0.72f)
			{
				// Dark crisp rim so light or colored pins pop on any terrain tile
				return FColor(28, 30, 36, static_cast<uint8>(OuterAlpha * 235.0f));
			}
			if (R > 0.58f)
			{
				return FColor(255, 255, 255, static_cast<uint8>(OuterAlpha * 255.0f));
			}
			const uint8 Shade = static_cast<uint8>(FMath::Clamp(240.0f + (0.58f - R) * 25.0f, 220.0f, 255.0f));
			return FColor(Shade, Shade, Shade, static_cast<uint8>(OuterAlpha * 255.0f));
		});
	}

	/** 64x64 双环聚合徽章图标。 */
	static UTexture2D* CreateClusterBadgeTexture()
	{
		return CreateTransientRGBA(64, 64, [](float NX, float NY) -> FColor
		{
			const float R = FMath::Sqrt(NX * NX + NY * NY);
			if (R > 0.94f) return FColor(0, 0, 0, 0);

			const float EdgeAlpha = FMath::Clamp((0.94f - R) * 16.0f, 0.0f, 1.0f);
			if (R > 0.78f)
			{
				return FColor(238, 198, 108, static_cast<uint8>(EdgeAlpha * 245.0f));
			}
			return FColor(26, 30, 38, static_cast<uint8>(EdgeAlpha * 240.0f));
		});
	}

	/** 64x64 菱形任务标记图标。 */
	static UTexture2D* CreateQuestDiamondTexture()
	{
		return CreateTransientRGBA(64, 64, [](float NX, float NY) -> FColor
		{
			const float D = FMath::Abs(NX) + FMath::Abs(NY);
			if (D > 0.92f) return FColor(0, 0, 0, 0);

			const float EdgeAlpha = FMath::Clamp((0.92f - D) * 14.0f, 0.0f, 1.0f);
			if (D > 0.74f)
			{
				return FColor(24, 26, 32, static_cast<uint8>(EdgeAlpha * 235.0f));
			}
			return FColor(255, 255, 255, static_cast<uint8>(EdgeAlpha * 255.0f));
		});
	}

	/** 64x64 朝上 (-Y, 0°) 玩家方向箭头，与 MiniMap / WorldMap 的旋转约定一致。 */
	static UTexture2D* CreateUpwardPlayerArrowTexture()
	{
		return CreateTransientRGBA(64, 64, [](float NX, float NY) -> FColor
		{
			// Tip at NY = -0.88, base wings at NY = +0.76, inner notch at NY = +0.30
			const float AbsX = FMath::Abs(NX);
			constexpr float TipY = -0.88f;
			constexpr float BaseY = 0.76f;
			constexpr float NotchY = 0.28f;

			if (NY < TipY || NY > BaseY) return FColor(0, 0, 0, 0);

			const float OuterHalfW = (NY - TipY) / (BaseY - TipY) * 0.78f;
			const float InnerCutHalfW = (NY - NotchY) / (BaseY - NotchY) * 0.78f;

			if (AbsX <= OuterHalfW && (NY < NotchY || AbsX >= InnerCutHalfW))
			{
				const float EdgeDist = (NY >= NotchY)
					? FMath::Min(OuterHalfW - AbsX, AbsX - InnerCutHalfW)
					: (OuterHalfW - AbsX);
				const float Alpha = FMath::Clamp(EdgeDist * 18.0f, 0.15f, 1.0f);
				if (EdgeDist < 0.09f)
				{
					return FColor(24, 28, 36, static_cast<uint8>(Alpha * 245.0f));
				}
				return FColor(250, 224, 148, static_cast<uint8>(Alpha * 255.0f));
			}
			return FColor(0, 0, 0, 0);
		});
	}

	/** 64x64 朝右 (+X, 0°) 方向性箭头，与 UGWM_TrackingMath 旋转角约定严格一致。 */
	static UTexture2D* CreateRightwardTrackingArrowTexture()
	{
		return CreateTransientRGBA(64, 64, [](float NX, float NY) -> FColor
		{
			const float AbsY = FMath::Abs(NY);
			constexpr float TipX = 0.88f;
			constexpr float BaseX = -0.76f;
			constexpr float NotchX = -0.28f;

			if (NX > TipX || NX < BaseX) return FColor(0, 0, 0, 0);

			const float OuterHalfH = (TipX - NX) / (TipX - BaseX) * 0.78f;
			const float InnerCutHalfH = (NotchX - NX) / (NotchX - BaseX) * 0.78f;

			if (AbsY <= OuterHalfH && (NX > NotchX || AbsY >= InnerCutHalfH))
			{
				const float EdgeDist = (NX <= NotchX)
					? FMath::Min(OuterHalfH - AbsY, AbsY - InnerCutHalfH)
					: (OuterHalfH - AbsY);
				const float Alpha = FMath::Clamp(EdgeDist * 18.0f, 0.15f, 1.0f);
				if (EdgeDist < 0.09f)
				{
					return FColor(24, 28, 36, static_cast<uint8>(Alpha * 245.0f));
				}
				return FColor(255, 255, 255, static_cast<uint8>(Alpha * 255.0f));
			}
			return FColor(0, 0, 0, 0);
		});
	}

	static FSlateBrush MakeTextureBrush(UTexture2D* Texture, const FVector2D& Size)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::Image;
		Brush.SetResourceObject(Texture);
		Brush.ImageSize = Size;
		return Brush;
	}
}

// ============================================================================
// UGWM_DefaultMapTileWidget
// ============================================================================

UGWM_DefaultMapTileWidget::UGWM_DefaultMapTileWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LockedFogAmount = 0.88f;
}

TSharedRef<SWidget> UGWM_DefaultMapTileWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	if (!WidgetTree->RootWidget)
	{
		if (!TileImage) TileImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("TileImage"));
		WidgetTree->RootWidget = TileImage;
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_DefaultMiniMapWidget
// ============================================================================

UGWM_DefaultMiniMapWidget::UGWM_DefaultMiniMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	bCameraUpMode = false;
	bDrawCameraFOVCone = true;
	FOVConeAngle = 72.0f;
	FOVConeLength = 96.0f;
	FOVConeColor = FLinearColor(0.94f, 0.84f, 0.56f, 0.18f);
	bEnableEdgeClamping = true;
	EdgeClampingPadding = 16.0f;
	PrimaryTrackingRingColor = GWM_DefaultUI_Private::GoldAccent;
	POIIconSize = FVector2D(20.0f, 20.0f);
	CustomMarkerIconSize = FVector2D(18.0f, 18.0f);
	QuestPOIIconSize = FVector2D(24.0f, 24.0f);
}

void UGWM_DefaultMiniMapWidget::EnsureFallbackBrushes()
{
	if (DefaultPOIBrush.GetResourceObject() == nullptr)
	{
		if (!FallbackPinTexture) FallbackPinTexture = GWM_DefaultUI_Private::CreateCirclePinTexture();
		if (FallbackPinTexture) DefaultPOIBrush = GWM_DefaultUI_Private::MakeTextureBrush(FallbackPinTexture, POIIconSize);
	}
	if (QuestPOIBrush.GetResourceObject() == nullptr)
	{
		if (!FallbackQuestDiamondTexture) FallbackQuestDiamondTexture = GWM_DefaultUI_Private::CreateQuestDiamondTexture();
		if (FallbackQuestDiamondTexture) QuestPOIBrush = GWM_DefaultUI_Private::MakeTextureBrush(FallbackQuestDiamondTexture, QuestPOIIconSize);
	}
	if (UImage* ArrowImg = Cast<UImage>(PlayerArrowWidget))
	{
		if (ArrowImg->GetBrush().GetResourceObject() == nullptr)
		{
			if (!FallbackPlayerArrowTexture) FallbackPlayerArrowTexture = GWM_DefaultUI_Private::CreateUpwardPlayerArrowTexture();
			if (FallbackPlayerArrowTexture)
			{
				ArrowImg->SetBrush(GWM_DefaultUI_Private::MakeTextureBrush(FallbackPlayerArrowTexture, FVector2D(22.0f, 22.0f)));
			}
		}
	}
}

void UGWM_DefaultMiniMapWidget::NativeConstruct()
{
	if (!MapTileClass) MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	Super::NativeConstruct();
	EnsureFallbackBrushes();
}

TSharedRef<SWidget> UGWM_DefaultMiniMapWidget::RebuildWidget()
{
	if (!MapTileClass) MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MiniMapRootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		// Outer antique-gold hairline frame around clipped obsidian radar
		UBorder* OuterFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MiniMapOuterFrame"));
		OuterFrame->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 8.0f, GWM_DefaultUI_Private::GoldOutline, 1.75f));
		OuterFrame->SetPadding(FMargin(3.0f));
		if (UCanvasPanelSlot* OuterSlot = RootCanvas->AddChildToCanvas(OuterFrame))
		{
			OuterSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			OuterSlot->SetOffsets(FMargin(0.0f));
		}

		UBorder* ClipBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ClipBorder"));
		ClipBorder->SetClipping(EWidgetClipping::ClipToBoundsAlways);
		ClipBorder->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::BackdropObsidian, 5.0f));
		ClipBorder->SetPadding(FMargin(0.0f));
		OuterFrame->SetContent(ClipBorder);

		UCanvasPanel* BgCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MapBackgroundWidget"));
		ClipBorder->SetContent(BgCanvas);
		MapBackgroundWidget = BgCanvas;

		UImage* ArrowImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlayerArrowWidget"));
		ArrowImg->SetDesiredSizeOverride(FVector2D(22.0f, 22.0f));
		ArrowImg->SetColorAndOpacity(FLinearColor::White);
		if (UCanvasPanelSlot* ArrowSlot = RootCanvas->AddChildToCanvas(ArrowImg))
		{
			ArrowSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			ArrowSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			ArrowSlot->SetSize(FVector2D(22.0f, 22.0f));
		}
		PlayerArrowWidget = ArrowImg;

		// Subtle North indicator badge at top edge
		UBorder* NorthBadge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("NorthBadge"));
		NorthBadge->SetBrush(FSlateRoundedBoxBrush(FLinearColor(0.03f, 0.035f, 0.045f, 0.88f), 4.0f, GWM_DefaultUI_Private::GoldOutline, 1.0f));
		NorthBadge->SetPadding(FMargin(6.0f, 1.0f));
		NorthBadge->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* NorthSlot = RootCanvas->AddChildToCanvas(NorthBadge))
		{
			NorthSlot->SetAnchors(FAnchors(0.5f, 0.0f, 0.5f, 0.0f));
			NorthSlot->SetAlignment(FVector2D(0.5f, 0.0f));
			NorthSlot->SetPosition(FVector2D(0.0f, 4.0f));
			NorthSlot->SetAutoSize(true);
			NorthSlot->SetZOrder(6);
		}
		UTextBlock* NorthText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NorthText"));
		NorthText->SetText(FText::FromString(TEXT("N")));
		NorthText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 10));
		NorthText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::GoldAccent));
		NorthBadge->SetContent(NorthText);
	}

	EnsureFallbackBrushes();
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_DefaultLegendWidget
// ============================================================================

void UGWM_DefaultLegendWidget::EnsureFallbackIconBrush()
{
	if (!IconImage) return;
	if (IconImage->GetBrush().GetResourceObject() != nullptr) return;

	if (!FallbackPinTexture) FallbackPinTexture = GWM_DefaultUI_Private::CreateCirclePinTexture();
	if (FallbackPinTexture)
	{
		IconImage->SetBrush(GWM_DefaultUI_Private::MakeTextureBrush(FallbackPinTexture, FVector2D(18.0f, 18.0f)));
	}
}

void UGWM_DefaultLegendWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureFallbackIconBrush();
}

TSharedRef<SWidget> UGWM_DefaultLegendWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	if (!WidgetTree->RootWidget)
	{
		UBorder* RowFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LegendRowFrame"));
		RowFrame->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::CardObsidian, 5.0f, FLinearColor(0.24f, 0.26f, 0.30f, 0.55f), 1.0f));
		RowFrame->SetPadding(FMargin(8.0f, 5.0f));
		WidgetTree->RootWidget = RowFrame;

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("LegendRow"));
		RowFrame->SetContent(Row);

		IconImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("IconImage"));
		IconImage->SetDesiredSizeOverride(FVector2D(18.0f, 18.0f));
		if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(IconImage))
		{
			IconSlot->SetPadding(FMargin(2.0f, 0.0f, 10.0f, 0.0f));
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}

		NameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NameText"));
		NameText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13));
		NameText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::WarmIvory));
		if (UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(NameText))
		{
			TextSlot->SetPadding(FMargin(0.0f, 0.0f, 4.0f, 0.0f));
			TextSlot->SetVerticalAlignment(VAlign_Center);
		}

		if (bHasCachedConfig) ApplyLegendVisuals();
	}
	EnsureFallbackIconBrush();
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_DefaultMarkerMenuItemWidget
// ============================================================================

void UGWM_DefaultMarkerMenuItemWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (MarkerImage && MarkerImage->GetBrush().GetResourceObject() == nullptr)
	{
		if (!FallbackPinTexture) FallbackPinTexture = GWM_DefaultUI_Private::CreateCirclePinTexture();
		if (FallbackPinTexture)
		{
			MarkerImage->SetBrush(GWM_DefaultUI_Private::MakeTextureBrush(FallbackPinTexture, FVector2D(26.0f, 26.0f)));
		}
	}
}

TSharedRef<SWidget> UGWM_DefaultMarkerMenuItemWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	if (!WidgetTree->RootWidget)
	{
		MarkerButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("MarkerButton"));
		FButtonStyle BtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("Button"));
		BtnStyle.SetNormal(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::CardObsidian, 6.0f, FLinearColor(0.32f, 0.34f, 0.40f, 0.75f), 1.0f));
		BtnStyle.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.12f, 0.14f, 0.18f, 0.98f), 6.0f, GWM_DefaultUI_Private::GoldAccent, 1.5f));
		BtnStyle.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.08f, 0.09f, 0.12f, 0.98f), 6.0f, GWM_DefaultUI_Private::GoldOutline, 1.25f));
		BtnStyle.SetNormalPadding(FMargin(6.0f));
		BtnStyle.SetPressedPadding(FMargin(6.0f));
		MarkerButton->SetStyle(BtnStyle);
		WidgetTree->RootWidget = MarkerButton;

		MarkerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MarkerImage"));
		MarkerImage->SetDesiredSizeOverride(FVector2D(26.0f, 26.0f));
		MarkerButton->SetContent(MarkerImage);
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_DefaultMarkerMenuWidget
// ============================================================================

TSharedRef<SWidget> UGWM_DefaultMarkerMenuWidget::RebuildWidget()
{
	if (!MenuItemClass) MenuItemClass = UGWM_DefaultMarkerMenuItemWidget::StaticClass();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);

	if (!WidgetTree->RootWidget)
	{
		UBorder* MenuBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MenuBorder"));
		MenuBorder->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 8.0f, GWM_DefaultUI_Private::GoldOutline, 1.5f));
		MenuBorder->SetPadding(FMargin(8.0f));
		WidgetTree->RootWidget = MenuBorder;

		UHorizontalBox* Container = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("MenuContainer"));
		MenuBorder->SetContent(Container);
		MenuContainer = Container;
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_DefaultWorldMapWidget
// ============================================================================

UGWM_DefaultWorldMapWidget::UGWM_DefaultWorldMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
	MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	LegendItemClass = UGWM_DefaultLegendWidget::StaticClass();
	MarkerMenuClass = UGWM_DefaultMarkerMenuWidget::StaticClass();
	PrimaryTrackingRingColor = GWM_DefaultUI_Private::GoldAccent;
	FastTravelHoverColor = GWM_DefaultUI_Private::GoldAccent;
	LocationNameColor = GWM_DefaultUI_Private::WarmIvory;
	LocationNameBackgroundColor = FLinearColor(0.03f, 0.035f, 0.045f, 0.84f);
	POIIconSize = FVector2D(28.0f, 28.0f);
	CustomMarkerIconSize = FVector2D(24.0f, 24.0f);
	ClusterIconSize = FVector2D(40.0f, 40.0f);
	QuestPOIIconSize = FVector2D(32.0f, 32.0f);
}

void UGWM_DefaultWorldMapWidget::EnsureFallbackBrushes()
{
	if (DefaultPOIBrush.GetResourceObject() == nullptr)
	{
		if (!FallbackPinTexture) FallbackPinTexture = GWM_DefaultUI_Private::CreateCirclePinTexture();
		if (FallbackPinTexture) DefaultPOIBrush = GWM_DefaultUI_Private::MakeTextureBrush(FallbackPinTexture, POIIconSize);
	}
	if (ClusterPOIBrush.GetResourceObject() == nullptr)
	{
		if (!FallbackClusterTexture) FallbackClusterTexture = GWM_DefaultUI_Private::CreateClusterBadgeTexture();
		if (FallbackClusterTexture) ClusterPOIBrush = GWM_DefaultUI_Private::MakeTextureBrush(FallbackClusterTexture, ClusterIconSize);
	}
	if (QuestPOIBrush.GetResourceObject() == nullptr)
	{
		if (!FallbackQuestDiamondTexture) FallbackQuestDiamondTexture = GWM_DefaultUI_Private::CreateQuestDiamondTexture();
		if (FallbackQuestDiamondTexture) QuestPOIBrush = GWM_DefaultUI_Private::MakeTextureBrush(FallbackQuestDiamondTexture, QuestPOIIconSize);
	}
	if (UImage* ArrowImg = Cast<UImage>(PlayerArrowWidget))
	{
		if (ArrowImg->GetBrush().GetResourceObject() == nullptr)
		{
			if (!FallbackPlayerArrowTexture) FallbackPlayerArrowTexture = GWM_DefaultUI_Private::CreateUpwardPlayerArrowTexture();
			if (FallbackPlayerArrowTexture)
			{
				ArrowImg->SetBrush(GWM_DefaultUI_Private::MakeTextureBrush(FallbackPlayerArrowTexture, FVector2D(24.0f, 24.0f)));
			}
		}
	}
}

void UGWM_DefaultWorldMapWidget::NativeConstruct()
{
	if (!MapTileClass) MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	if (!LegendItemClass) LegendItemClass = UGWM_DefaultLegendWidget::StaticClass();
	if (!MarkerMenuClass) MarkerMenuClass = UGWM_DefaultMarkerMenuWidget::StaticClass();
	Super::NativeConstruct();
	EnsureFallbackBrushes();
}

void UGWM_DefaultWorldMapWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(MapToastTimerHandle);
	Super::NativeDestruct();
}

FReply UGWM_DefaultWorldMapWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::M)
	{
		DismissMarkerMenu();
		if (OnRequestClose.IsBound())
		{
			OnRequestClose.Broadcast();
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

TSharedRef<SWidget> UGWM_DefaultWorldMapWidget::RebuildWidget()
{
	if (!MapTileClass) MapTileClass = UGWM_DefaultMapTileWidget::StaticClass();
	if (!LegendItemClass) LegendItemClass = UGWM_DefaultLegendWidget::StaticClass();
	if (!MarkerMenuClass) MarkerMenuClass = UGWM_DefaultMarkerMenuWidget::StaticClass();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("WorldMapRootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		// 0. Fullscreen dark obsidian backdrop
		UBorder* BackgroundBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MapBackgroundBorder"));
		BackgroundBorder->SetBrushColor(GWM_DefaultUI_Private::BackdropObsidian);
		if (UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(BackgroundBorder))
		{
			BgSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			BgSlot->SetOffsets(FMargin(0.0f));
			BgSlot->SetZOrder(-1);
		}

		// 1. RetainerBox + CanvasPanel_Root
		MapRetainerBox = WidgetTree->ConstructWidget<URetainerBox>(URetainerBox::StaticClass(), TEXT("MapRetainerBox"));
		if (UCanvasPanelSlot* RetainerSlot = RootCanvas->AddChildToCanvas(MapRetainerBox))
		{
			RetainerSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
			RetainerSlot->SetOffsets(FMargin(0.0f));
			RetainerSlot->SetZOrder(0);
		}

		CanvasPanel_Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CanvasPanel_Root"));
		MapRetainerBox->SetContent(CanvasPanel_Root);

		// 2. PlayerArrowWidget proxy (drawn in NativePaint top pass)
		UImage* ArrowImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlayerArrowWidget"));
		ArrowImg->SetDesiredSizeOverride(FVector2D(24.0f, 24.0f));
		ArrowImg->SetVisibility(ESlateVisibility::Hidden);
		if (UCanvasPanelSlot* ArrowSlot = RootCanvas->AddChildToCanvas(ArrowImg))
		{
			ArrowSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			ArrowSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			ArrowSlot->SetSize(FVector2D(24.0f, 24.0f));
			ArrowSlot->SetZOrder(5);
		}
		PlayerArrowWidget = ArrowImg;

		// 3. Bottom-center Zoom ProgressBar framed in Obsidian + Gold
		UBorder* ZoomFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ZoomBarFrame"));
		ZoomFrame->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 6.0f, GWM_DefaultUI_Private::GoldOutline, 1.25f));
		ZoomFrame->SetPadding(FMargin(12.0f, 6.0f));
		if (UCanvasPanelSlot* ZoomSlot = RootCanvas->AddChildToCanvas(ZoomFrame))
		{
			ZoomSlot->SetAnchors(FAnchors(0.5f, 0.96f, 0.5f, 0.96f));
			ZoomSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			ZoomSlot->SetAutoSize(true);
			ZoomSlot->SetZOrder(10);
		}

		UHorizontalBox* ZoomRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ZoomRow"));
		ZoomFrame->SetContent(ZoomRow);

		UTextBlock* ZoomLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ZoomLabel"));
		ZoomLabel->SetText(LOCTEXT("WorldMapZoomLabel", "缩放"));
		ZoomLabel->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12));
		ZoomLabel->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::GoldAccent));
		if (UHorizontalBoxSlot* ZLblSlot = ZoomRow->AddChildToHorizontalBox(ZoomLabel))
		{
			ZLblSlot->SetVerticalAlignment(VAlign_Center);
			ZLblSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
		}

		USizeBox* ZoomBarSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ZoomBarSize"));
		ZoomBarSize->SetWidthOverride(220.0f);
		ZoomBarSize->SetHeightOverride(8.0f);
		if (UHorizontalBoxSlot* ZBarSlot = ZoomRow->AddChildToHorizontalBox(ZoomBarSize))
		{
			ZBarSlot->SetVerticalAlignment(VAlign_Center);
		}

		ProgressBar_Zoom = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("ProgressBar_Zoom"));
		ProgressBar_Zoom->SetPercent(0.5f);
		FProgressBarStyle BarStyle = ProgressBar_Zoom->GetWidgetStyle();
		BarStyle.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(0.09f, 0.10f, 0.13f, 0.95f), 4.0f));
		BarStyle.SetFillImage(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::GoldAccent, 4.0f));
		ProgressBar_Zoom->SetWidgetStyle(BarStyle);
		ProgressBar_Zoom->SetFillColorAndOpacity(FLinearColor::White);
		ZoomBarSize->SetContent(ProgressBar_Zoom);

		// 4. Compact Top-Left Legend Panel (replaces old giant oval WBP_LegendWidget)
		UBorder* LegendBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LegendBorder"));
		LegendBorder->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 8.0f, GWM_DefaultUI_Private::GoldOutline, 1.5f));
		LegendBorder->SetPadding(FMargin(14.0f, 12.0f));
		if (UCanvasPanelSlot* LegendSlot = RootCanvas->AddChildToCanvas(LegendBorder))
		{
			LegendSlot->SetAnchors(FAnchors(0.02f, 0.04f, 0.02f, 0.04f));
			LegendSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			LegendSlot->SetAutoSize(true);
			LegendSlot->SetZOrder(10);
		}

		UVerticalBox* LegendOuterVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LegendOuterVBox"));
		LegendBorder->SetContent(LegendOuterVBox);

		UTextBlock* LegendTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LegendTitle"));
		LegendTitle->SetText(LOCTEXT("WorldMapLegendTitle", "图例筛选"));
		LegendTitle->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14));
		LegendTitle->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::GoldAccent));
		if (UVerticalBoxSlot* LTitleSlot = LegendOuterVBox->AddChildToVerticalBox(LegendTitle))
		{
			LTitleSlot->SetPadding(FMargin(2.0f, 0.0f, 2.0f, 8.0f));
		}

		LegendContainer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LegendContainer"));
		LegendOuterVBox->AddChildToVerticalBox(LegendContainer);

		// 5. Top-Center Operation Guide Bar
		UBorder* TopGuideBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TopGuideBorder"));
		TopGuideBorder->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 8.0f, GWM_DefaultUI_Private::GoldOutline, 1.25f));
		TopGuideBorder->SetPadding(FMargin(20.0f, 9.0f));
		TopGuideBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* GuideSlot = RootCanvas->AddChildToCanvas(TopGuideBorder))
		{
			GuideSlot->SetAnchors(FAnchors(0.5f, 0.025f, 0.5f, 0.025f));
			GuideSlot->SetAlignment(FVector2D(0.5f, 0.0f));
			GuideSlot->SetAutoSize(true);
			GuideSlot->SetZOrder(12);
		}

		UTextBlock* TopGuideText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TopGuideText"));
		TopGuideText->SetText(LOCTEXT("WorldMapTopGuide", "滚轮：缩放  |  左键拖拽：平移  |  双击图标：快速传送  |  右键空白：添加标记  |  右键标记：删除/弱化  |  [M / Esc]：关闭"));
		TopGuideText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::WarmIvory));
		TopGuideText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12));
		TopGuideBorder->SetContent(TopGuideText);

		// 6. Bottom Feedback Toast
		MapToastBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MapToastBorder"));
		MapToastBorder->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 8.0f, GWM_DefaultUI_Private::GoldOutline, 1.5f));
		MapToastBorder->SetPadding(FMargin(22.0f, 10.0f));
		MapToastBorder->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* MapToastSlot = RootCanvas->AddChildToCanvas(MapToastBorder))
		{
			MapToastSlot->SetAnchors(FAnchors(0.5f, 0.90f, 0.5f, 0.90f));
			MapToastSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			MapToastSlot->SetAutoSize(true);
			MapToastSlot->SetZOrder(20);
		}

		MapToastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MapToastText"));
		MapToastText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::GoldAccent));
		MapToastText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13));
		MapToastBorder->SetContent(MapToastText);
	}

	EnsureFallbackBrushes();
	return Super::RebuildWidget();
}

void UGWM_DefaultWorldMapWidget::ShowMapToast(const FString& Message, bool bIsSuccess)
{
	if (!MapToastBorder || !MapToastText) return;
	if (Message.IsEmpty())
	{
		HideMapToast();
		return;
	}

	MapToastText->SetText(FText::FromString(Message));
	MapToastText->SetColorAndOpacity(FSlateColor(bIsSuccess ? GWM_DefaultUI_Private::SuccessEmerald : GWM_DefaultUI_Private::DangerCoral));
	MapToastBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MapToastTimerHandle);
		World->GetTimerManager().SetTimer(MapToastTimerHandle, this, &UGWM_DefaultWorldMapWidget::HideMapToast, 4.0f, false);
	}
}

void UGWM_DefaultWorldMapWidget::HideMapToast()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(MapToastTimerHandle);
	if (!MapToastBorder) return;
	MapToastBorder->SetVisibility(ESlateVisibility::Collapsed);
}

// ============================================================================
// UGWM_DefaultTrackingIndicatorWidget
// ============================================================================

void UGWM_DefaultTrackingIndicatorWidget::EnsureDirectionalArrowBrush()
{
	if (!ArrowImage) return;
	if (ArrowImage->GetBrush().GetResourceObject() != nullptr) return;

	if (!DirectionalArrowTexture)
	{
		DirectionalArrowTexture = GWM_DefaultUI_Private::CreateRightwardTrackingArrowTexture();
	}
	if (!DirectionalArrowTexture) return;

	ArrowImage->SetBrush(GWM_DefaultUI_Private::MakeTextureBrush(DirectionalArrowTexture, FVector2D(26.0f, 26.0f)));
}

void UGWM_DefaultTrackingIndicatorWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureDirectionalArrowBrush();
}

TSharedRef<SWidget> UGWM_DefaultTrackingIndicatorWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	if (!WidgetTree->RootWidget)
	{
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("IndicatorBox"));
		WidgetTree->RootWidget = Box;

		ArrowImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ArrowImage"));
		ArrowImage->SetDesiredSizeOverride(FVector2D(26.0f, 26.0f));
		ArrowImage->SetColorAndOpacity(GWM_DefaultUI_Private::GoldAccent);
		ArrowImage->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		if (UVerticalBoxSlot* ArrowSlot = Box->AddChildToVerticalBox(ArrowImage))
		{
			ArrowSlot->SetHorizontalAlignment(HAlign_Center);
		}

		UBorder* TextPill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("IndicatorLabelPill"));
		TextPill->SetBrush(FSlateRoundedBoxBrush(GWM_DefaultUI_Private::PanelObsidian, 6.0f, GWM_DefaultUI_Private::GoldOutline, 1.0f));
		TextPill->SetPadding(FMargin(8.0f, 3.0f));
		if (UVerticalBoxSlot* PillSlot = Box->AddChildToVerticalBox(TextPill))
		{
			PillSlot->SetHorizontalAlignment(HAlign_Center);
			PillSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));
		}

		UVerticalBox* TextVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("IndicatorTextVBox"));
		TextPill->SetContent(TextVBox);

		TargetNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TargetNameText"));
		TargetNameText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 11));
		TargetNameText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::GoldAccent));
		TargetNameText->SetJustification(ETextJustify::Center);
		TextVBox->AddChildToVerticalBox(TargetNameText);

		DistanceText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DistanceText"));
		DistanceText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 10));
		DistanceText->SetColorAndOpacity(FSlateColor(GWM_DefaultUI_Private::WarmIvory));
		DistanceText->SetJustification(ETextJustify::Center);
		TextVBox->AddChildToVerticalBox(DistanceText);
	}

	EnsureDirectionalArrowBrush();
	return Super::RebuildWidget();
}

#undef LOCTEXT_NAMESPACE
