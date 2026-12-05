// Copyright @Xilan. Showcase Level & QA Testbed Pure C++ Runtime Widgets.

#include "UI/GWM_LevelRuntimeWidgets.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/RetainerBox.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Components/ProgressBar.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "UI/GWM_CompassBarWidget.h"
#include "Styling/CoreStyle.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "TextureResource.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

namespace GWM_LevelRuntimeWidgetsInternal
{
	/**
	 * 生成 64x64 RGBA 朝右 (+X, 0°) 方向性箭头纹理。
	 * 与 UGWM_TrackingMath 的旋转角约定严格一致（0°朝右，90°朝下，-90°朝上，180°朝左）。
	 */
	static UTexture2D* CreateDirectionalArrowTexture(int32 Width = 64, int32 Height = 64)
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
					const float CenterX = (Width - 1) * 0.5f;
					const float CenterY = (Height - 1) * 0.5f;
					const float ScaleX = Width * 0.45f;
					const float ScaleY = Height * 0.45f;

					constexpr float TipX = 1.0f;
					constexpr float BaseX = -0.85f;
					constexpr float IndentX = -0.35f;

					for (int32 Y = 0; Y < Height; ++Y)
					{
						for (int32 X = 0; X < Width; ++X)
						{
							const int32 Index = Y * Width + X;
							const float NormX = (X - CenterX) / ScaleX;
							const float NormY = (Y - CenterY) / ScaleY;
							const float AbsY = FMath::Abs(NormY);

							bool bInsideArrow = false;
							float MinDist = 0.0f;

							if (NormX <= TipX && NormX >= BaseX)
							{
								const float OuterHalfHeight = (TipX - NormX) / (TipX - BaseX) * 0.85f;
								const float InnerCutHalfHeight = (IndentX - NormX) / (IndentX - BaseX) * 0.85f;
								if (AbsY <= OuterHalfHeight)
								{
									if (NormX > IndentX || AbsY >= InnerCutHalfHeight)
									{
										bInsideArrow = true;
										MinDist = (NormX <= IndentX)
											? FMath::Min(OuterHalfHeight - AbsY, AbsY - InnerCutHalfHeight)
											: (OuterHalfHeight - AbsY);
									}
								}
							}

							if (bInsideArrow)
							{
								const float Alpha = FMath::Clamp(MinDist * ScaleY * 1.6f, 0.15f, 1.0f);
								Pixels[Index] = FColor(255, 255, 255, static_cast<uint8>(Alpha * 255.0f));
							}
							else
							{
								Pixels[Index] = FColor(0, 0, 0, 0);
							}
						}
					}

					Mip.BulkData.Unlock();
				}
			}
		}

		Texture->UpdateResource();
		return Texture;
	}
}

// ============================================================================
// UGWM_LevelHUDWidget
// ============================================================================

UGWM_LevelHUDWidget::UGWM_LevelHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UGWM_LevelHUDWidget::EnsureHUDWidgetTree()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree) return;

	if (!RootCanvas)
	{
		RootCanvas = Cast<UCanvasPanel>(WidgetTree->RootWidget);
		if (!RootCanvas)
		{
			RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HUDCanvas"));
			if (!WidgetTree->RootWidget) WidgetTree->RootWidget = RootCanvas;
		}
	}
	if (!RootCanvas) return;

	// 1. 顶部水平罗盘条容器（Overlay 内嵌半透明背景底托 + 罗盘控件）
	if (!CompassOverlay || !CompassBarWidget)
	{
		if (!CompassOverlay)
		{
			CompassOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("CompassOverlay"));
			if (UCanvasPanelSlot* CompassSlot = RootCanvas->AddChildToCanvas(CompassOverlay))
			{
				CompassSlot->SetAnchors(FAnchors(0.5f, 0.0f, 0.5f, 0.0f));
				CompassSlot->SetAlignment(FVector2D(0.5f, 0.0f));
				CompassSlot->SetPosition(FVector2D(0.0f, 16.0f));
				CompassSlot->SetSize(FVector2D(720.0f, 44.0f));
				CompassSlot->SetZOrder(8);
			}

			UBorder* CompassBg = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CompassBg"));
			CompassBg->SetBrushColor(FLinearColor(0.01f, 0.02f, 0.04f, 0.65f));
			CompassBg->SetPadding(FMargin(0.0f));
			CompassOverlay->AddChildToOverlay(CompassBg);
		}

		if (!CompassBarWidget && CompassOverlay)
		{
			USizeBox* CompassSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CompassSizeBox"));
			CompassSizeBox->SetWidthOverride(700.0f);
			CompassSizeBox->SetHeightOverride(44.0f);
			if (UOverlaySlot* SizeSlot = CompassOverlay->AddChildToOverlay(CompassSizeBox))
			{
				SizeSlot->SetHorizontalAlignment(HAlign_Center);
				SizeSlot->SetVerticalAlignment(VAlign_Center);
			}

			CompassBarWidget = WidgetTree->ConstructWidget<UGWM_CompassBarWidget>(UGWM_CompassBarWidget::StaticClass(), TEXT("CompassBarWidget"));
			CompassSizeBox->SetContent(CompassBarWidget);
		}
	}

	// 2. 右上角小地图外框与小地图控件
	if (!MiniMapWidget)
	{
		UBorder* MiniMapOuterFrame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MiniMapOuterFrame"));
		MiniMapOuterFrame->SetBrushColor(FLinearColor(0.06f, 0.10f, 0.16f, 0.92f));
		MiniMapOuterFrame->SetPadding(FMargin(3.0f));
		if (UCanvasPanelSlot* FrameSlot = RootCanvas->AddChildToCanvas(MiniMapOuterFrame))
		{
			FrameSlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
			FrameSlot->SetAlignment(FVector2D(1.0f, 0.0f));
			FrameSlot->SetPosition(FVector2D(-25.0f, 20.0f));
			FrameSlot->SetSize(FVector2D(266.0f, 266.0f));
			FrameSlot->SetZOrder(12);
		}

		USizeBox* MiniMapSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("MiniMapSizeBox"));
		MiniMapSizeBox->SetWidthOverride(260.0f);
		MiniMapSizeBox->SetHeightOverride(260.0f);
		MiniMapOuterFrame->SetContent(MiniMapSizeBox);

		MiniMapWidget = WidgetTree->ConstructWidget<UGWM_LevelMiniMapWidget>(UGWM_LevelMiniMapWidget::StaticClass(), TEXT("MiniMapWidget"));
		MiniMapSizeBox->SetContent(MiniMapWidget);
	}

	// 3. 3D 屏幕边缘追踪指示器 (直接挂在 RootCanvas 下，其 Slot 必为 UCanvasPanelSlot)
	if (!TrackingIndicatorWidget)
	{
		TrackingIndicatorWidget = WidgetTree->ConstructWidget<UGWM_LevelTrackingIndicatorWidget>(UGWM_LevelTrackingIndicatorWidget::StaticClass(), TEXT("TrackingIndicatorWidget"));
		if (UCanvasPanelSlot* TrackSlot = RootCanvas->AddChildToCanvas(TrackingIndicatorWidget))
		{
			TrackSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
			TrackSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			TrackSlot->SetAutoSize(true);
			TrackSlot->SetZOrder(15);
		}
	}

	// 4. 左上角快捷键与演示说明面板
	if (!HotkeyTipBorder)
	{
		HotkeyTipBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HotkeyTipBorder"));
		HotkeyTipBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.82f));
		HotkeyTipBorder->SetPadding(FMargin(16.0f, 12.0f));
		if (UCanvasPanelSlot* TipSlot = RootCanvas->AddChildToCanvas(HotkeyTipBorder))
		{
			TipSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
			TipSlot->SetAlignment(FVector2D(0.0f, 0.0f));
			TipSlot->SetPosition(FVector2D(25.0f, 20.0f));
			TipSlot->SetAutoSize(true);
			TipSlot->SetZOrder(10);
		}

		UVerticalBox* TipBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TipBox"));
		HotkeyTipBorder->SetContent(TipBox);

		UTextBlock* TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		TitleText->SetText(LOCTEXT("HUDHotkeyTitle", "=== GWM Showcase Controls ==="));
		TitleText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13));
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.8f, 0.2f, 1.0f)));
		if (UVerticalBoxSlot* TitleSlot = TipBox->AddChildToVerticalBox(TitleText))
		{
			TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
		}

		auto AddTipRow = [&](const FText& KeyTextVal, const FText& DescTextVal)
		{
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			if (UVerticalBoxSlot* RowSlot = TipBox->AddChildToVerticalBox(Row))
			{
				RowSlot->SetPadding(FMargin(0.0f, 2.0f));
			}

			UTextBlock* KeyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			KeyText->SetText(KeyTextVal);
			KeyText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12));
			KeyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.2f, 0.85f, 1.0f, 1.0f)));
			Row->AddChildToHorizontalBox(KeyText);

			UTextBlock* SepText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			SepText->SetText(FText::FromString(TEXT("  ")));
			SepText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12));
			Row->AddChildToHorizontalBox(SepText);

			UTextBlock* DescText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			DescText->SetText(DescTextVal);
			DescText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12));
			DescText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.95f, 1.0f, 0.95f)));
			Row->AddChildToHorizontalBox(DescText);
		};

		AddTipRow(LOCTEXT("HUDKeyM", "[M]"), LOCTEXT("HUDKeyMDesc", "World Map (全屏大地图)"));
		AddTipRow(LOCTEXT("HUDKeyTab", "[Tab]"), LOCTEXT("HUDKeyTabDesc", "QA Control Center (控制台)"));
		AddTipRow(LOCTEXT("HUDKeyC", "[C]"), LOCTEXT("HUDKeyCDesc", "Toggle Compass (罗盘显隐)"));
		AddTipRow(LOCTEXT("HUDKeyL", "[L]"), LOCTEXT("HUDKeyLDesc", "Toggle Language (中英切换)"));
		AddTipRow(LOCTEXT("HUDKeyF", "[F]"), LOCTEXT("HUDKeyFDesc", "Interact (瞄准基座/光柱/靶标交互)"));
		AddTipRow(LOCTEXT("HUDKeyWASD", "[WASD]"), LOCTEXT("HUDKeyWASDDesc", "Move / [Shift] Sprint"));
	}

	// 5. 屏幕正中央微准星 (CenterReticleText)
	if (!CenterReticleText)
	{
		CenterReticleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CenterReticleText"));
		if (CenterReticleText)
		{
			CenterReticleText->SetText(FText::FromString(TEXT("·")));
			CenterReticleText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.55f)));
			CenterReticleText->SetJustification(ETextJustify::Center);
			CenterReticleText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			FSlateFontInfo ReticleFont = CenterReticleText->GetFont();
			ReticleFont.Size = 18;
			CenterReticleText->SetFont(ReticleFont);
			if (UCanvasPanelSlot* ReticleSlot = RootCanvas->AddChildToCanvas(CenterReticleText))
			{
				ReticleSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				ReticleSlot->SetAlignment(FVector2D(0.5f, 0.5f));
				ReticleSlot->SetPosition(FVector2D(0.0f, 0.0f));
				ReticleSlot->SetAutoSize(true);
				ReticleSlot->SetZOrder(45);
			}
		}
	}

	// 6. 准星下方实时交互悬停提示面板 (InteractionPromptBorder + InteractionPromptText)
	if (!InteractionPromptBorder)
	{
		InteractionPromptBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InteractionPromptBorder"));
		if (InteractionPromptBorder)
		{
			InteractionPromptBorder->SetBrushColor(FLinearColor(0.015f, 0.035f, 0.065f, 0.88f));
			InteractionPromptBorder->SetPadding(FMargin(18.0f, 8.0f));
			InteractionPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
			if (UCanvasPanelSlot* PromptSlot = RootCanvas->AddChildToCanvas(InteractionPromptBorder))
			{
				PromptSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
				PromptSlot->SetAlignment(FVector2D(0.5f, 0.0f));
				PromptSlot->SetPosition(FVector2D(0.0f, 32.0f));
				PromptSlot->SetAutoSize(true);
				PromptSlot->SetZOrder(48);
			}
		}
	}
	if (!InteractionPromptText && InteractionPromptBorder)
	{
		InteractionPromptText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InteractionPromptText"));
		if (InteractionPromptText)
		{
			InteractionPromptText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.92f, 1.0f, 1.0f)));
			InteractionPromptText->SetJustification(ETextJustify::Center);
			FSlateFontInfo PromptFont = InteractionPromptText->GetFont();
			PromptFont.Size = 14;
			InteractionPromptText->SetFont(PromptFont);
			InteractionPromptBorder->SetContent(InteractionPromptText);
		}
	}

	// 7. 底部正中央 ActionToast 浮动提示面板 (ActionToastBorder + ActionToastText)
	if (!ActionToastBorder)
	{
		ActionToastBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ActionToastBorder"));
		if (ActionToastBorder)
		{
			ActionToastBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.85f));
			ActionToastBorder->SetPadding(FMargin(24.0f, 10.0f));
			ActionToastBorder->SetVisibility(ESlateVisibility::Collapsed);
			if (UCanvasPanelSlot* ToastSlot = RootCanvas->AddChildToCanvas(ActionToastBorder))
			{
				ToastSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
				ToastSlot->SetAlignment(FVector2D(0.5f, 1.0f));
				ToastSlot->SetPosition(FVector2D(0.0f, -120.0f));
				ToastSlot->SetAutoSize(true);
				ToastSlot->SetZOrder(50);
			}
		}
	}
	if (!ActionToastText && ActionToastBorder)
	{
		ActionToastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ActionToastText"));
		if (ActionToastText)
		{
			ActionToastText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.2f, 1.0f)));
			ActionToastText->SetJustification(ETextJustify::Center);
			FSlateFontInfo ToastFont = ActionToastText->GetFont();
			ToastFont.Size = 16;
			ActionToastText->SetFont(ToastFont);
			ActionToastBorder->SetContent(ActionToastText);
		}
	}
}

TSharedRef<SWidget> UGWM_LevelHUDWidget::RebuildWidget()
{
	EnsureHUDWidgetTree();
	return Super::RebuildWidget();
}

void UGWM_LevelHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureHUDWidgetTree();
}

void UGWM_LevelHUDWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ToastTimerHandle);
	Super::NativeDestruct();
}

void UGWM_LevelHUDWidget::ShowActionToast(const FString& Message)
{
	if (!ActionToastBorder || !ActionToastText) EnsureHUDWidgetTree();
	if (!ActionToastText || !ActionToastBorder) return;

	ActionToastText->SetText(FText::FromString(Message));
	ActionToastBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ToastTimerHandle);
		World->GetTimerManager().SetTimer(ToastTimerHandle, this, &UGWM_LevelHUDWidget::HideActionToast, 4.0f, false);
	}
}

void UGWM_LevelHUDWidget::HideActionToast()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ToastTimerHandle);
	if (!ActionToastBorder) return;
	ActionToastBorder->SetVisibility(ESlateVisibility::Collapsed);
}

void UGWM_LevelHUDWidget::ShowInteractionPrompt(const FString& PromptMessage)
{
	if (!InteractionPromptBorder || !InteractionPromptText) EnsureHUDWidgetTree();
	if (!InteractionPromptBorder || !InteractionPromptText) return;

	if (PromptMessage.IsEmpty())
	{
		HideInteractionPrompt();
		return;
	}

	InteractionPromptText->SetText(FText::FromString(PromptMessage));
	InteractionPromptBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (CenterReticleText)
	{
		CenterReticleText->SetText(FText::FromString(TEXT("◈")));
		CenterReticleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.92f, 1.0f, 0.95f)));
	}
}

void UGWM_LevelHUDWidget::HideInteractionPrompt()
{
	if (InteractionPromptBorder) InteractionPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (CenterReticleText)
	{
		CenterReticleText->SetText(FText::FromString(TEXT("·")));
		CenterReticleText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f, 0.55f)));
	}
}

// ============================================================================
// UGWM_LevelMapTileWidget
// ============================================================================

UGWM_LevelMapTileWidget::UGWM_LevelMapTileWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LockedFogAmount = 0.90f;
}

TSharedRef<SWidget> UGWM_LevelMapTileWidget::RebuildWidget()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		if (!TileImage) TileImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("TileImage"));
		WidgetTree->RootWidget = TileImage;
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_LevelMiniMapWidget
// ============================================================================

TSharedRef<SWidget> UGWM_LevelMiniMapWidget::RebuildWidget()
{
	if (!MapTileClass) MapTileClass = UGWM_LevelMapTileWidget::StaticClass();

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MiniMapRootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		// 1. Clipping Border
		UBorder* ClipBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ClipBorder"));
		ClipBorder->SetClipping(EWidgetClipping::ClipToBoundsAlways);
		ClipBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.95f));
		if (UCanvasPanelSlot* BorderSlot = RootCanvas->AddChildToCanvas(ClipBorder))
		{
			BorderSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			BorderSlot->SetOffsets(FMargin(0.f));
		}

		// 2. MapBackgroundWidget (CanvasPanel inside ClipBorder for translation & tiles)
		UCanvasPanel* BgCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MapBackgroundWidget"));
		ClipBorder->SetContent(BgCanvas);
		MapBackgroundWidget = BgCanvas;

		// 3. PlayerArrowWidget (Image, centered)
		UImage* ArrowImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlayerArrowWidget"));
		ArrowImg->SetDesiredSizeOverride(FVector2D(20.f, 20.f));
		ArrowImg->SetColorAndOpacity(FLinearColor(0.1f, 0.9f, 1.0f, 1.0f));
		if (UCanvasPanelSlot* ArrowSlot = RootCanvas->AddChildToCanvas(ArrowImg))
		{
			ArrowSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			ArrowSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			ArrowSlot->SetSize(FVector2D(20.f, 20.f));
		}
		PlayerArrowWidget = ArrowImg;
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_LevelWorldMapWidget
// ============================================================================

UGWM_LevelWorldMapWidget::UGWM_LevelWorldMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UGWM_LevelWorldMapWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(MapToastTimerHandle);
	Super::NativeDestruct();
}

TSharedRef<SWidget> UGWM_LevelWorldMapWidget::RebuildWidget()
{
	if (!MapTileClass) MapTileClass = UGWM_LevelMapTileWidget::StaticClass();
	if (!LegendItemClass) LegendItemClass = UGWM_LevelLegendWidget::StaticClass();
	if (!MarkerMenuClass) MarkerMenuClass = UGWM_LevelMarkerMenuWidget::StaticClass();

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("WorldMapRootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		// 0. 全屏防刺眼深色底板 (ZOrder = -1，防止拖拽地图超出边界时露出场景背景或刺眼白边)
		UBorder* BackgroundBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MapBackgroundBorder"));
		BackgroundBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.96f));
		if (UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(BackgroundBorder))
		{
			BgSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			BgSlot->SetOffsets(FMargin(0.f));
			BgSlot->SetZOrder(-1);
		}

		// 1. MapRetainerBox (Bottom layer, full screen)
		MapRetainerBox = WidgetTree->ConstructWidget<URetainerBox>(URetainerBox::StaticClass(), TEXT("MapRetainerBox"));
		if (UCanvasPanelSlot* RetainerSlot = RootCanvas->AddChildToCanvas(MapRetainerBox))
		{
			RetainerSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			RetainerSlot->SetOffsets(FMargin(0.f));
			RetainerSlot->SetZOrder(0);
		}

		// 2. CanvasPanel_Root (Inside RetainerBox)
		CanvasPanel_Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CanvasPanel_Root"));
		MapRetainerBox->SetContent(CanvasPanel_Root);

		// 3. PlayerArrowWidget (Image proxy for rotation & brush extraction)
		UImage* ArrowImg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("PlayerArrowWidget"));
		ArrowImg->SetDesiredSizeOverride(FVector2D(24.f, 24.f));
		ArrowImg->SetVisibility(ESlateVisibility::Hidden); // Hidden in UMG tree; NativePaint renders rotated box
		if (UCanvasPanelSlot* ArrowSlot = RootCanvas->AddChildToCanvas(ArrowImg))
		{
			ArrowSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
			ArrowSlot->SetAlignment(FVector2D(0.5f, 0.5f));
			ArrowSlot->SetSize(FVector2D(24.f, 24.f));
			ArrowSlot->SetZOrder(5);
		}
		PlayerArrowWidget = ArrowImg;

		// 4. ProgressBar_Zoom (Bottom center)
		ProgressBar_Zoom = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("ProgressBar_Zoom"));
		ProgressBar_Zoom->SetPercent(0.5f);
		if (UCanvasPanelSlot* ProgressSlot = RootCanvas->AddChildToCanvas(ProgressBar_Zoom))
		{
			ProgressSlot->SetAnchors(FAnchors(0.5f, 0.95f, 0.5f, 0.95f));
			ProgressSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			ProgressSlot->SetSize(FVector2D(240.f, 10.f));
			ProgressSlot->SetZOrder(10);
		}

		// 5. LegendContainer (VerticalBox in Top-Left Border)
		UBorder* LegendBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LegendBorder"));
		LegendBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.85f));
		LegendBorder->SetPadding(FMargin(10.f));
		if (UCanvasPanelSlot* LegendSlot = RootCanvas->AddChildToCanvas(LegendBorder))
		{
			LegendSlot->SetAnchors(FAnchors(0.02f, 0.05f, 0.02f, 0.05f));
			LegendSlot->SetAlignment(FVector2D(0.f, 0.f));
			LegendSlot->SetAutoSize(true);
			LegendSlot->SetZOrder(10);
		}

		LegendContainer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LegendContainer"));
		LegendBorder->SetContent(LegendContainer);

		// 6. 顶部中央大地图操作引导栏 (Indie Showcase 级清晰指引)
		UBorder* TopGuideBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TopGuideBorder"));
		TopGuideBorder->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.90f));
		TopGuideBorder->SetPadding(FMargin(20.f, 8.f));
		TopGuideBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* GuideSlot = RootCanvas->AddChildToCanvas(TopGuideBorder))
		{
			GuideSlot->SetAnchors(FAnchors(0.5f, 0.02f, 0.5f, 0.02f));
			GuideSlot->SetAlignment(FVector2D(0.5f, 0.f));
			GuideSlot->SetAutoSize(true);
			GuideSlot->SetZOrder(12);
		}

		UTextBlock* TopGuideText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TopGuideText"));
		TopGuideText->SetText(LOCTEXT("WorldMapTopGuide", "【全屏大地图操作指南】 滚轮: 缩放  |  左键拖拽: 平移  |  左键双击图标: 快速传送  |  右键空白处: 添加标记  |  右键自己标记: 删除  |  右键他人标记: 半透明弱化/恢复  |  [M]: 关闭"));
		TopGuideText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.95f, 1.0f, 1.0f)));
		TopGuideText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13));
		TopGuideBorder->SetContent(TopGuideText);

		// 7. 底部大地图实时反馈浮层 (显示快速传送成功/冷却拦截/迷雾未解锁提示)
		MapToastBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MapToastBorder"));
		MapToastBorder->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.07f, 0.92f));
		MapToastBorder->SetPadding(FMargin(22.f, 9.f));
		MapToastBorder->SetVisibility(ESlateVisibility::Collapsed);
		if (UCanvasPanelSlot* MapToastSlot = RootCanvas->AddChildToCanvas(MapToastBorder))
		{
			MapToastSlot->SetAnchors(FAnchors(0.5f, 0.91f, 0.5f, 0.91f));
			MapToastSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			MapToastSlot->SetAutoSize(true);
			MapToastSlot->SetZOrder(20);
		}

		MapToastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MapToastText"));
		MapToastText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.2f, 1.0f)));
		FSlateFontInfo MapToastFont = MapToastText->GetFont();
		MapToastFont.Size = 13;
		MapToastText->SetFont(MapToastFont);
		MapToastBorder->SetContent(MapToastText);
	}
	return Super::RebuildWidget();
}

void UGWM_LevelWorldMapWidget::ShowMapToast(const FString& Message, bool bIsSuccess)
{
	if (!MapToastBorder || !MapToastText) return;
	if (Message.IsEmpty())
	{
		HideMapToast();
		return;
	}

	MapToastText->SetText(FText::FromString(Message));
	MapToastText->SetColorAndOpacity(FSlateColor(bIsSuccess ? FLinearColor(0.3f, 1.0f, 0.5f, 1.0f) : FLinearColor(1.0f, 0.45f, 0.3f, 1.0f)));
	MapToastBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(MapToastTimerHandle);
		World->GetTimerManager().SetTimer(MapToastTimerHandle, this, &UGWM_LevelWorldMapWidget::HideMapToast, 4.0f, false);
	}
}

void UGWM_LevelWorldMapWidget::HideMapToast()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(MapToastTimerHandle);
	if (!MapToastBorder) return;
	MapToastBorder->SetVisibility(ESlateVisibility::Collapsed);
}

// ============================================================================
// UGWM_LevelLegendWidget
// ============================================================================

TSharedRef<SWidget> UGWM_LevelLegendWidget::RebuildWidget()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("LegendRow"));
		WidgetTree->RootWidget = Row;

		IconImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("IconImage"));
		IconImage->SetDesiredSizeOverride(FVector2D(22.f, 22.f));
		if (UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(IconImage))
		{
			IconSlot->SetPadding(FMargin(4.f, 4.f, 10.f, 4.f));
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}

		NameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NameText"));
		NameText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13));
		NameText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f)));
		if (UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(NameText))
		{
			TextSlot->SetPadding(FMargin(0.f, 4.f, 6.f, 4.f));
			TextSlot->SetVerticalAlignment(VAlign_Center);
		}

		if (bHasCachedConfig) ApplyLegendVisuals();
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_LevelMarkerMenuItemWidget
// ============================================================================

TSharedRef<SWidget> UGWM_LevelMarkerMenuItemWidget::RebuildWidget()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		MarkerButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("MarkerButton"));
		WidgetTree->RootWidget = MarkerButton;

		MarkerImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("MarkerImage"));
		MarkerImage->SetDesiredSizeOverride(FVector2D(32.f, 32.f));
		MarkerButton->SetContent(MarkerImage);
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_LevelMarkerMenuWidget
// ============================================================================

TSharedRef<SWidget> UGWM_LevelMarkerMenuWidget::RebuildWidget()
{
	if (!MenuItemClass) MenuItemClass = UGWM_LevelMarkerMenuItemWidget::StaticClass();

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UBorder* MenuBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MenuBorder"));
		MenuBorder->SetBrushColor(FLinearColor(0.05f, 0.06f, 0.08f, 0.95f));
		MenuBorder->SetPadding(FMargin(8.f));
		WidgetTree->RootWidget = MenuBorder;

		UHorizontalBox* Container = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("MenuContainer"));
		MenuBorder->SetContent(Container);
		MenuContainer = Container;
	}
	return Super::RebuildWidget();
}

// ============================================================================
// UGWM_LevelTrackingIndicatorWidget
// ============================================================================

void UGWM_LevelTrackingIndicatorWidget::EnsureDirectionalArrowBrush()
{
	if (!ArrowImage) return;
	if (ArrowImage->GetBrush().GetResourceObject() != nullptr) return;

	if (!DirectionalArrowTexture)
	{
		DirectionalArrowTexture = GWM_LevelRuntimeWidgetsInternal::CreateDirectionalArrowTexture(64, 64);
	}
	if (!DirectionalArrowTexture) return;

	FSlateBrush ArrowBrush;
	ArrowBrush.DrawAs = ESlateBrushDrawType::Image;
	ArrowBrush.SetResourceObject(DirectionalArrowTexture);
	ArrowBrush.ImageSize = FVector2D(28.0f, 28.0f);
	ArrowImage->SetBrush(ArrowBrush);
}

void UGWM_LevelTrackingIndicatorWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureDirectionalArrowBrush();
}

TSharedRef<SWidget> UGWM_LevelTrackingIndicatorWidget::RebuildWidget()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("IndicatorBox"));
		WidgetTree->RootWidget = Box;

		ArrowImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("ArrowImage"));
		ArrowImage->SetDesiredSizeOverride(FVector2D(28.f, 28.f));
		ArrowImage->SetColorAndOpacity(FLinearColor(0.2f, 0.9f, 1.0f, 1.0f));
		ArrowImage->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		if (UVerticalBoxSlot* ArrowSlot = Box->AddChildToVerticalBox(ArrowImage))
		{
			ArrowSlot->SetHorizontalAlignment(HAlign_Center);
		}

		TargetNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TargetNameText"));
		TargetNameText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12));
		TargetNameText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.9f, 0.3f, 1.0f)));
		if (UVerticalBoxSlot* NameSlot = Box->AddChildToVerticalBox(TargetNameText))
		{
			NameSlot->SetHorizontalAlignment(HAlign_Center);
		}

		DistanceText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DistanceText"));
		DistanceText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11));
		DistanceText->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.95f, 1.0f, 1.0f)));
		if (UVerticalBoxSlot* DistSlot = Box->AddChildToVerticalBox(DistanceText))
		{
			DistSlot->SetHorizontalAlignment(HAlign_Center);
		}
	}

	EnsureDirectionalArrowBrush();
	return Super::RebuildWidget();
}

#undef LOCTEXT_NAMESPACE
