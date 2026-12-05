// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "UI/UDSC_LevelRuntimeWidgets.h"
#include "Actors/UDSC_LevelArenaBuilder.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/ExpandableArea.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/Spacer.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace UDSCLevelUIHelpers
{
	static UTextBlock* MakeLabel(UWidgetTree* Tree, const FString& TextStr, int32 FontSize, const FLinearColor& Color, ETextJustify::Type Justify = ETextJustify::Left)
	{
		UTextBlock* TB = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		TB->SetText(FText::FromString(TextStr));
		TB->SetFont(FUDSC_LevelFontUtils::GetLevelFont(FMath::Max(14, FontSize)));
		TB->SetColorAndOpacity(FSlateColor(Color));
		TB->SetJustification(Justify);
		return TB;
	}

	static UButton* MakeButtonWithText(UWidgetTree* Tree, const FName& ButtonName, const FString& Caption, int32 FontSize, const FLinearColor& BgColor)
	{
		UButton* Btn = Tree->ConstructWidget<UButton>(UButton::StaticClass(), ButtonName);
		Btn->SetBackgroundColor(BgColor);

		FButtonStyle BtnStyle = Btn->GetStyle();
		BtnStyle.SetNormalPadding(FMargin(8.0f, 6.0f));
		BtnStyle.SetPressedPadding(FMargin(8.0f, 7.0f, 8.0f, 5.0f));
		Btn->SetStyle(BtnStyle);

		UTextBlock* Cap = MakeLabel(Tree, Caption, FMath::Max(15, FontSize), FLinearColor::White, ETextJustify::Center);
		if (UButtonSlot* BtnSlot = Cast<UButtonSlot>(Btn->AddChild(Cap)))
		{
			BtnSlot->SetPadding(FMargin(10.0f, 7.0f));
			BtnSlot->SetHorizontalAlignment(HAlign_Fill);
			BtnSlot->SetVerticalAlignment(VAlign_Center);
		}
		return Btn;
	}
}

// ============================================================================
// UUDSC_LevelHUDWidget
// ============================================================================

TSharedRef<SWidget> UUDSC_LevelHUDWidget::RebuildWidget()
{
	if (WidgetTree && WidgetTree->RootWidget) return Super::RebuildWidget();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("UDSCHUDWidgetTree"));

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	// Thermal feedback full-screen border overlay (top-right indicator + tint)
	ThermalOverlayBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ThermalOverlayBorder"));
	ThermalOverlayBorder->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	ThermalOverlayBorder->SetPadding(FMargin(12.0f, 8.0f));
	ThermalStatusText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 14, FLinearColor(0.90f, 0.96f, 1.0f, 1.0f), ETextJustify::Right);
	ThermalOverlayBorder->SetContent(ThermalStatusText);
	if (UCanvasPanelSlot* ThermalSlot = RootCanvas->AddChildToCanvas(ThermalOverlayBorder))
	{
		ThermalSlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
		ThermalSlot->SetAlignment(FVector2D(1.0f, 0.0f));
		ThermalSlot->SetPosition(FVector2D(-18.0f, 96.0f));
		ThermalSlot->SetAutoSize(true);
	}

	// Top Live Telemetry Bar
	UBorder* TopBarBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TopBarBorder"));
	TopBarBorder->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.90f));
	TopBarBorder->SetPadding(FMargin(20.0f, 10.0f));
	if (UCanvasPanelSlot* TopSlot = RootCanvas->AddChildToCanvas(TopBarBorder))
	{
		TopSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 0.0f));
		TopSlot->SetOffsets(FMargin(16.0f, 10.0f, 16.0f, 0.0f));
		TopSlot->SetAutoSize(true);
	}

	UVerticalBox* TopVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TopBarBorder->SetContent(TopVBox);

	TopBarPrimaryText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT("UDSController Showcase — Initializing..."), 16, FLinearColor(0.96f, 0.99f, 1.0f, 1.0f), ETextJustify::Center);
	TopBarPrimaryText->SetAutoWrapText(false);
	TopBarPrimaryText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	TopBarSecondaryText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT("Sensor & Subsystem Ready"), 14, FLinearColor(0.68f, 0.90f, 1.0f, 1.0f), ETextJustify::Center);
	TopBarSecondaryText->SetAutoWrapText(false);
	TopBarSecondaryText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
	TopVBox->AddChildToVerticalBox(TopBarPrimaryText);
	if (UVerticalBoxSlot* SubSlot = TopVBox->AddChildToVerticalBox(TopBarSecondaryText))
	{
		SubSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
	}

	// Top-Center Sleep Consensus Waiting Banner (shown while local player is in bed)
	SleepConsensusBannerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SleepConsensusBannerBorder"));
	SleepConsensusBannerBorder->SetBrushColor(FLinearColor(0.06f, 0.14f, 0.28f, 0.95f));
	SleepConsensusBannerBorder->SetPadding(FMargin(24.0f, 12.0f));
	SleepConsensusBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
	SleepConsensusBannerText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 17, FLinearColor(1.0f, 0.92f, 0.45f, 1.0f), ETextJustify::Center);
	SleepConsensusBannerBorder->SetContent(SleepConsensusBannerText);
	if (UCanvasPanelSlot* SleepSlot = RootCanvas->AddChildToCanvas(SleepConsensusBannerBorder))
	{
		SleepSlot->SetAnchors(FAnchors(0.5f, 0.0f, 0.5f, 0.0f));
		SleepSlot->SetAlignment(FVector2D(0.5f, 0.0f));
		SleepSlot->SetPosition(FVector2D(0.0f, 98.0f));
		SleepSlot->SetAutoSize(true);
	}

	// Top-Left Stacked Cards: [1] Hotkey Reference + [2] Live Zone Playtest Objective Guide
	UVerticalBox* LeftGuideStack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftGuideStack"));
	if (UCanvasPanelSlot* LeftSlot = RootCanvas->AddChildToCanvas(LeftGuideStack))
	{
		LeftSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
		LeftSlot->SetPosition(FVector2D(16.0f, 96.0f));
		LeftSlot->SetAutoSize(true);
	}

	UBorder* GuideBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GuideBorder"));
	GuideBorder->SetBrushColor(FLinearColor(0.02f, 0.04f, 0.08f, 0.85f));
	GuideBorder->SetPadding(FMargin(14.0f, 10.0f));
	HotkeyGuideText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 14, FLinearColor(0.88f, 0.94f, 1.0f, 1.0f));
	GuideBorder->SetContent(HotkeyGuideText);
	LeftGuideStack->AddChildToVerticalBox(GuideBorder);

	USizeBox* ZoneGuideSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ZoneGuideSizeBox"));
	ZoneGuideSizeBox->SetMaxDesiredWidth(540.0f);
	if (UVerticalBoxSlot* ZoneSlot = LeftGuideStack->AddChildToVerticalBox(ZoneGuideSizeBox))
	{
		ZoneSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 0.0f));
	}

	UBorder* ZoneGuideBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ZoneGuideBorder"));
	ZoneGuideBorder->SetBrushColor(FLinearColor(0.03f, 0.11f, 0.18f, 0.88f));
	ZoneGuideBorder->SetPadding(FMargin(14.0f, 10.0f));
	ZoneGuideText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 14, FLinearColor(0.98f, 0.92f, 0.58f, 1.0f));
	ZoneGuideText->SetAutoWrapText(true);
	ZoneGuideBorder->SetContent(ZoneGuideText);
	ZoneGuideSizeBox->AddChild(ZoneGuideBorder);

	// Crisp Center Crosshair Dot + High-Contrast Interaction Prompt Badge
	CrosshairDotBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CrosshairDotBorder"));
	CrosshairDotBorder->SetBrushColor(FLinearColor(0.02f, 0.05f, 0.09f, 0.58f));
	CrosshairDotBorder->SetPadding(FMargin(5.0f, 2.0f));
	CrosshairDotBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	CrosshairDotText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT("●"), 15, FLinearColor(0.92f, 0.96f, 1.0f, 0.86f), ETextJustify::Center);
	CrosshairDotBorder->SetContent(CrosshairDotText);
	if (UCanvasPanelSlot* RetSlot = RootCanvas->AddChildToCanvas(CrosshairDotBorder))
	{
		RetSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		RetSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		RetSlot->SetPosition(FVector2D(0.0f, 0.0f));
		RetSlot->SetAutoSize(true);
	}

	InteractPromptBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InteractPromptBorder"));
	InteractPromptBorder->SetBrushColor(FLinearColor(0.02f, 0.06f, 0.12f, 0.90f));
	InteractPromptBorder->SetPadding(FMargin(18.0f, 8.0f));
	InteractPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
	InteractPromptText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 17, FLinearColor(1.0f, 0.93f, 0.38f, 1.0f), ETextJustify::Center);
	InteractPromptBorder->SetContent(InteractPromptText);
	if (UCanvasPanelSlot* PromptSlot = RootCanvas->AddChildToCanvas(InteractPromptBorder))
	{
		PromptSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PromptSlot->SetAlignment(FVector2D(0.5f, 0.0f));
		PromptSlot->SetPosition(FVector2D(0.0f, 30.0f));
		PromptSlot->SetAutoSize(true);
	}

	// Bottom Toast Notification Banner
	ToastBannerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ToastBannerBorder"));
	ToastBannerBorder->SetBrushColor(FLinearColor(0.03f, 0.08f, 0.14f, 0.94f));
	ToastBannerBorder->SetPadding(FMargin(22.0f, 11.0f));
	ToastBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* ToastSlot = RootCanvas->AddChildToCanvas(ToastBannerBorder))
	{
		ToastSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
		ToastSlot->SetAlignment(FVector2D(0.5f, 1.0f));
		ToastSlot->SetPosition(FVector2D(0.0f, -32.0f));
		ToastSlot->SetAutoSize(true);
	}

	ToastBannerText = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT(""), 16, FLinearColor(0.32f, 0.96f, 0.62f, 1.0f), ETextJustify::Center);
	ToastBannerBorder->SetContent(ToastBannerText);

	RefreshLanguage(bUseChinese);
	RefreshZoneGuideForLocation(FVector::ZeroVector, true);
	RefreshTelemetryNow();
	return Super::RebuildWidget();
}

void UUDSC_LevelHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (ToastRemainingSeconds > 0.0f)
	{
		ToastRemainingSeconds -= InDeltaTime;
		if (ToastRemainingSeconds <= 0.0f && ToastBannerBorder)
		{
			ToastBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	TelemetryTimer += InDeltaTime;
	if (TelemetryTimer >= 0.15f)
	{
		TelemetryTimer = 0.0f;
		RefreshTelemetryNow();
	}
}

void UUDSC_LevelHUDWidget::ShowActionToast(const FString& InMessage, const FLinearColor& InColor)
{
	LastToastString = InMessage;
	ToastRemainingSeconds = 5.5f;
	if (ToastBannerText)
	{
		ToastBannerText->SetText(FText::FromString(InMessage));
		ToastBannerText->SetColorAndOpacity(FSlateColor(InColor));
	}
	if (ToastBannerBorder)
	{
		ToastBannerBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void UUDSC_LevelHUDWidget::SetInteractionPrompt(const FString& InPrompt)
{
	if (InteractPromptText) InteractPromptText->SetText(FText::FromString(InPrompt));
	if (InteractPromptBorder)
	{
		InteractPromptBorder->SetVisibility(
			InPrompt.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
}

void UUDSC_LevelHUDWidget::SetCrosshairVisible(bool bVisible, bool bHighlighted)
{
	bCrosshairVisible = bVisible;
	bCrosshairHighlighted = bVisible && bHighlighted;
	if (!CrosshairDotBorder) return;

	if (!bVisible)
	{
		CrosshairDotBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	CrosshairDotBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	CrosshairDotBorder->SetBrushColor(
		bHighlighted
			? FLinearColor(0.04f, 0.24f, 0.14f, 0.90f)
			: FLinearColor(0.02f, 0.05f, 0.09f, 0.58f));
	if (CrosshairDotText)
	{
		CrosshairDotText->SetText(FText::FromString(bHighlighted ? TEXT("◉") : TEXT("●")));
		CrosshairDotText->SetColorAndOpacity(FSlateColor(
			bHighlighted
				? FLinearColor(0.35f, 1.0f, 0.65f, 1.0f)
				: FLinearColor(0.92f, 0.96f, 1.0f, 0.86f)));
	}
}

int32 UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(const FVector& WorldLoc)
{
	if (WorldLoc.Z >= 900.0f) return 8;

	int32 BestZone = 0;
	float BestDistSq = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const float DistSq = FVector::DistSquared2D(WorldLoc, AUDSC_LevelArenaBuilder::GetZoneCenter(Index));
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestZone = Index;
		}
	}
	return BestZone;
}

FString UUDSC_LevelHUDWidget::BuildZoneGuideString(int32 ZoneIndex, bool bInUseChinese)
{
	switch (FMath::Clamp(ZoneIndex, 0, 8))
	{
	case 0:
		return bInUseChinese
			? TEXT("【当前区域 Zone 0：中央总控与传送大厅】\n游玩指引：准星对准彩色光柱按 [F] 或直接按数字键 [1~8] 直达各测试馆；对准右前方气象公告牌按 [F]（或按 [C]）查看月历与双日预报；按 [Tab] 打开全屏总控台。")
			: TEXT("[Current Area — Zone 0: Central Command & Teleport Hub]\nGuide: Aim at any colored beam pillar and press [F], or press [1~8] to teleport to any test zone. Interact with the Forecast Notice Board [F] (or press [C]) for monthly forecasts; press [Tab] for Control Center.");
	case 1:
		return bInUseChinese
			? TEXT("【当前区域 Zone 1：4种日历模式、闰年与多人就寝测试馆】\n游玩指引：按 [F] 切换公历/星露谷/自定义日历，体验 2028-02-28 跨闰日；对准双人床按 [F] 测试多人全员就寝跨日（按 [Space] 起床取消）；体验 25:50 深夜昏厥保底。")
			: TEXT("[Current Area — Zone 1: Calendar Modes, Leap Day & Sleep Consensus]\nGuide: Press [F] on pedestals to switch Gregorian/FixedSeason/Custom calendars & test 2028-02-29 Leap Day; lie in either Bed [F] to test multiplayer sleep consensus ([Space] leaves bed) or 25:50 pass-out.");
	case 2:
		return bInUseChinese
			? TEXT("【当前区域 Zone 2：权威时钟窗、多源暂停锁与整点塔测试馆】\n游玩指引：观察中央双球报时塔；依次切换 UI/过场/对话暂停锁验证非零引用暂停与全清恢复；测试连续太阳流逝 + 整点事件单次广播。")
			: TEXT("[Current Area — Zone 2: Clock Window, Pause Tokens & Event Tower]\nGuide: Watch the central Clock Tower orbs; toggle UI/Cutscene/Dialogue pause tokens to verify reference-counted clock locking, continuous sky progression, and hourly broadcast events.");
	case 3:
		return bInUseChinese
			? TEXT("【当前区域 Zone 3：三源气候概率引擎与马尔可夫链实验室】\n游玩指引：切换季节曲线/月度表/节气锚点三套气候源，锁定晴/雨/雷暴/降雪/沙尘天气，或连续推演多日验证同种子确定性与最大连阴雨保护。")
			: TEXT("[Current Area — Zone 3: 3-Source Climate & Markov Continuity Lab]\nGuide: Switch Seasonal/Monthly/Anchor climate profiles, force Clear/Rain/Storm/Snow/Dust presets, or roll multi-day forecasts to verify deterministic seeds and Markov streak caps.");
	case 4:
		return bInUseChinese
			? TEXT("【当前区域 Zone 4：二级视觉配置与冲突光源接管测试台】\n游玩指引：运行 27 项反射属性绑定审计（验证 Unbound=0），测试未豁免方向光自动接管与 Tag 豁免光源保留，观察纯 C++ 环境探针实时读数。")
			: TEXT("[Current Area — Zone 4: SkyWeatherProfile & Conflicting Light Lab]\nGuide: Run the 27-field reflection binding audit (Unbound=0), verify non-exempt DirectionalLight takeover vs tag-exempt light preservation, and inspect the live C++ environment probe.");
	case 5:
		return bInUseChinese
			? TEXT("【当前区域 Zone 5：遮雨亭、篝火淋灭、农田灌溉与热感反馈馆】\n游玩指引：先触发冷雨雷暴，走进/走出遮雨亭对比角色头顶遮蔽度与室内外火盆（露天淋灭 vs 亭内常亮增温）；踩上冰霜/热浪踏板体验屏幕结霜与热浪反馈。")
			: TEXT("[Current Area — Zone 5: Shelter Pavilion, Braziers, Crop & Thermal Lab]\nGuide: Trigger Cold Rainstorm, walk in/out of the Pavilion to compare overhead shelter & outdoor vs sheltered fire braziers, advance a rainy day for the Crop Plot, and step on Frost/Heat pads.");
	case 6:
		return bInUseChinese
			? TEXT("【当前区域 Zone 6：画质分级缩放与光敏防闪无障碍实验室】\n游玩指引：切换 低/中/高/史诗 画质档或按 [O] 打开无障碍设置，开启【光敏保护】后触发闪电基座，验证闪电强度被安全钳制在 <= 0.10。")
			: TEXT("[Current Area — Zone 6: Scalability Presets & Photosensitive Lab]\nGuide: Cycle Low/Medium/High/Epic presets or press [O] to enable Photosensitive Protection, then trigger the Lightning Strike pedestal to verify flash intensity clamping (<= 0.10).");
	case 7:
		return bInUseChinese
			? TEXT("【当前区域 Zone 7：半途过渡无损存档与 9大 QA 压测中心】\n游玩指引：按顺序点击【1.捕获快照 -> 2.篡改世界 -> 3.无损还原】验证状态恢复，测试 50% 半途天气过渡恢复，或一键运行全部 9 项自动化 QA 压测套件。")
			: TEXT("[Current Area — Zone 7: Mid-Transition Save/Restore & QA Stress Lab]\nGuide: Run [1. Capture -> 2. Mutate -> 3. Restore] to verify lossless save/load, inject a 50% mid-weather transition resume, or trigger all 9 automated QA stress suites.");
	case 8:
	default:
		return bInUseChinese
			? TEXT("【当前区域 Zone 8：高空天象与日月星辰全景近距观测台】\n游玩指引：无遮挡俯瞰全场并平视太阳弧线！体验日出/正午/黄昏/极光午夜与高倍率连续平滑流逝（无准点瞬移），按 [0] 或传送柱返回中央大厅。")
			: TEXT("[Current Area — Zone 8: High-Altitude Solar & Celestial Observatory]\nGuide: Unobstructed 360° sky & arena view! Trigger Sunrise/Noon/Dusk/Midnight presets and fast smooth sky speed (zero hourly sun snapping). Press [0] or use the pillar to return to Hub.");
	}
}

FString UUDSC_LevelHUDWidget::GetCurrentZoneGuideString() const
{
	return ZoneGuideText ? ZoneGuideText->GetText().ToString() : FString();
}

void UUDSC_LevelHUDWidget::RefreshZoneGuideForLocation(const FVector& WorldLoc, bool bForceUpdate)
{
	const int32 DetectedZone = DetectZoneIndexAtLocation(WorldLoc);
	if (!bForceUpdate && DetectedZone == CachedZoneIndex && ZoneGuideText && !ZoneGuideText->GetText().IsEmpty()) return;

	CachedZoneIndex = DetectedZone;
	if (ZoneGuideText)
	{
		ZoneGuideText->SetText(FText::FromString(BuildZoneGuideString(CachedZoneIndex, bUseChinese)));
	}
}

void UUDSC_LevelHUDWidget::RefreshLanguage(bool bInUseChinese)
{
	bUseChinese = bInUseChinese;
	if (HotkeyGuideText)
	{
		const FString Guide = bUseChinese
			? TEXT("[Tab]   全屏总控与QA中心\n[C / K] 月历与双日气象预报\n[O]     画质与光敏无障碍设置\n[0 ~ 8] 数字键一键直达9大展区\n[F / E] 与基座/床位/公告栏/光柱交互\n[Space] 跳跃 / 就寝时起床取消\n[P]     快速暂停/恢复时钟\n[N]     推进至下一日 (AdvanceDay)\n[L]     中/英语言切换  |  [Shift] 冲刺")
			: TEXT("[Tab]   Full-Screen Control & QA Center\n[C / K] Monthly Calendar & Forecast UI\n[O]     Scalability & Accessibility UI\n[0 ~ 8] Quick Teleport To Zones 0..8\n[F / E] Interact (Pedestal/Bed/Board/Pillar)\n[Space] Jump / Leave Bed While Sleeping\n[P]     Quick Pause / Resume Clock\n[N]     Advance To Next Day\n[L]     Language (ZH/EN) | [Shift] Sprint");
		HotkeyGuideText->SetText(FText::FromString(Guide));
	}

	FVector ReferenceLoc = FVector::ZeroVector;
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* Pawn = PC->GetPawn()) ReferenceLoc = Pawn->GetActorLocation();
	}
	RefreshZoneGuideForLocation(ReferenceLoc, true);
	RefreshTelemetryNow();
}

void UUDSC_LevelHUDWidget::RefreshTelemetryNow()
{
	AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this);
	if (!LevelGS || !LevelGS->GetTimeWeatherComponent()) return;

	UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent();
	const FUDSC_TimeWeatherState& St = TW->GetState();
	const int32 TotalMinutes = FMath::Max(0, UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(St.TimeOfDay));
	const int32 HH = TotalMinutes / 60;
	const int32 MM = TotalMinutes % 60;
	const FString ClockStr = (HH >= 24)
		? (bUseChinese
			? FString::Printf(TEXT("%02d:%02d(次日%02d:%02d)"), HH, MM, HH % 24, MM)
			: FString::Printf(TEXT("%02d:%02d(+1d %02d:%02d)"), HH, MM, HH % 24, MM))
		: FString::Printf(TEXT("%02d:%02d"), HH, MM);

	const FString SeasonStr = FUDSC_LevelFontUtils::LocalizeSeasonName(TW->GetSeasonId(), bUseChinese);
	const FString WeatherStr = FUDSC_LevelFontUtils::LocalizeWeatherPresetName(St.WeatherPresetId, bUseChinese);

	const FString PrimaryStr = bUseChinese
		? FString::Printf(
			TEXT("日期: %s (周%d | 季节:%s)  |  时刻: %s [%.0f / %.0f~%.0f]  |  %.1fx %s  |  天气: %s (%.1fC, 湿%.0f%%, %d槽)"),
			*St.CurrentDate.ToDateString(),
			St.DayOfWeek,
			*SeasonStr,
			*ClockStr, St.TimeOfDay, St.ClockStartTime, St.ClockStopTime,
			St.TimeSpeed,
			TW->IsClockPaused() ? *FString::Printf(TEXT("[暂停:%d]"), TW->GetActivePauseReasons().Num()) : TEXT("[运行中]"),
			*WeatherStr,
			St.CurrentTemperatureCelsius,
			St.CurrentHumidityPercent,
			St.WeatherConsecutiveSlots)
		: FString::Printf(
			TEXT("Date: %s (DayOfWeek:%d | Season:%s)  |  Time: %s [%.0f / %.0f~%.0f]  |  Speed: %.1fx %s  |  Weather: %s (%.1fC, Hum %.0f%%, Slots:%d)"),
			*St.CurrentDate.ToDateString(),
			St.DayOfWeek,
			*SeasonStr,
			*ClockStr, St.TimeOfDay, St.ClockStartTime, St.ClockStopTime,
			St.TimeSpeed,
			TW->IsClockPaused() ? *FString::Printf(TEXT("[PAUSED:%d]"), TW->GetActivePauseReasons().Num()) : TEXT("[RUNNING]"),
			*WeatherStr,
			St.CurrentTemperatureCelsius,
			St.CurrentHumidityPercent,
			St.WeatherConsecutiveSlots);

	if (TopBarPrimaryText) TopBarPrimaryText->SetText(FText::FromString(PrimaryStr));

	const FString SkyModeLabel = LevelGS->IsRealUDSCurrentlyActive()
		? (bUseChinese ? TEXT("天空驱动=真实UDS/UDW") : TEXT("SkyDriver=Real UDS/UDW"))
		: (bUseChinese ? TEXT("天空驱动=纯C++反射靶") : TEXT("SkyDriver=Pure-C++ Sky+Probe"));

	FString SensorStr = FString::Printf(TEXT("%s | %s"), *SkyModeLabel, bUseChinese ? TEXT("局部传感: 无") : TEXT("LocalSensor: N/A"));
	float Frost = 0.0f;
	float Heat = 0.0f;
	bool bSleepingNow = false;
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelPlayerController* LevelPC = Cast<AUDSC_LevelPlayerController>(PC))
		{
			bSleepingNow = LevelPC->IsLocalPlayerSleeping();
		}
		if (APawn* Pawn = PC->GetPawn())
		{
			RefreshZoneGuideForLocation(Pawn->GetActorLocation(), false);
		}
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			Frost = Char->ThermalFrostAlpha;
			Heat = Char->ThermalHeatAlpha;
			if (UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent())
			{
				FUDSC_LocalWeatherSample S;
				Sensor->SampleLocalWeather(S, false);
				const FUDSC_ThermalSnapshot& Therm = Sensor->GetThermalSnapshot();
				SensorStr = bUseChinese
					? FString::Printf(
						TEXT("%s | 环境=%.1fC | 体感=%.1fC (热源+%.1fC) | 湿润=%.2f | 直淋=%.2f | 遮挡=%.2f%s"),
						*SkyModeLabel,
						S.TemperatureCelsius,
						Therm.EffectiveTemperatureCelsius,
						Therm.LocalHeatDeltaCelsius,
						S.Wetness,
						S.DirectRainHit,
						S.InteriorAlpha,
						Char->bMockSensorActive ? TEXT(" [模拟]") : TEXT(""))
					: FString::Printf(
						TEXT("%s | Amb=%.1fC | Eff=%.1fC (Heat+%.1fC) | Wet=%.2f | RainHit=%.2f | Shelter=%.2f%s"),
						*SkyModeLabel,
						S.TemperatureCelsius,
						Therm.EffectiveTemperatureCelsius,
						Therm.LocalHeatDeltaCelsius,
						S.Wetness,
						S.DirectRainHit,
						S.InteriorAlpha,
						Char->bMockSensorActive ? TEXT(" [MOCK]") : TEXT(""));
			}
		}
	}

	if (SleepConsensusBannerBorder && SleepConsensusBannerText)
	{
		if (bSleepingNow)
		{
			const int32 SleepingCount = FMath::Max(1, TW->GetPlayersWaitingForSleepCount());
			const int32 TotalPlayers = FMath::Max(1, TW->GetActivePlayerCount());
			const FString BannerMsg = bUseChinese
				? FString::Printf(TEXT("就寝等待共识中 (%d/%d)... 按 [F] 或 [Space] 起床取消"), SleepingCount, TotalPlayers)
				: FString::Printf(TEXT("Waiting for Sleep Consensus (%d/%d)... Press [F] or [Space] to Leave Bed"), SleepingCount, TotalPlayers);
			SleepConsensusBannerText->SetText(FText::FromString(BannerMsg));
			SleepConsensusBannerBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			SleepConsensusBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	if (ThermalOverlayBorder && ThermalStatusText)
	{
		if (Frost > 0.01f || Heat > 0.01f)
		{
			ThermalOverlayBorder->SetBrushColor(
				Frost >= Heat
					? FLinearColor(0.1f, 0.55f, 0.95f, FMath::Clamp(Frost * 0.65f, 0.15f, 0.7f))
					: FLinearColor(0.95f, 0.35f, 0.08f, FMath::Clamp(Heat * 0.65f, 0.15f, 0.7f)));
			ThermalStatusText->SetText(FText::FromString(
				bUseChinese
					? FString::Printf(TEXT("[体感屏幕特效生效中] 结霜 Frost=%.2f | 热浪 Heat=%.2f"), Frost, Heat)
					: FString::Printf(TEXT("[Thermal VFX Active] Frost=%.2f | Heat=%.2f"), Frost, Heat)));
		}
		else
		{
			ThermalOverlayBorder->SetBrushColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
			ThermalStatusText->SetText(FText::GetEmpty());
		}
	}

	if (TopBarSecondaryText) TopBarSecondaryText->SetText(FText::FromString(SensorStr));
}

FString UUDSC_LevelHUDWidget::GetTopTelemetryString() const
{
	return TopBarPrimaryText ? TopBarPrimaryText->GetText().ToString() : FString();
}

// ============================================================================
// UUDSC_LevelCalendarForecastWidget (Pure-C++ BindWidget Construction)
// ============================================================================

TSharedRef<SWidget> UUDSC_LevelCalendarForecastWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("UDSCCalendarForecastTree"));

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		UBorder* ModalCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ModalCard"));
		ModalCardBorder = ModalCard;
		ModalCard->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.09f, 0.96f));
		ModalCard->SetPadding(FMargin(18.0f, 14.0f));
		if (UCanvasPanelSlot* CardSlot = RootCanvas->AddChildToCanvas(ModalCard))
		{
			CardSlot->SetAnchors(FAnchors(0.03f, 0.04f, 0.97f, 0.96f));
			CardSlot->SetOffsets(FMargin(0.0f));
		}

		UVerticalBox* MainVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		ModalCard->SetContent(MainVBox);

		// Header Row: PrevMonthButton, MonthTitleTextBlock, CurrentDateTextBlock, NextMonthButton, CloseButton
		UHorizontalBox* HeaderHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		MainVBox->AddChildToVerticalBox(HeaderHBox);

		PrevMonthButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("PrevMonthButton"), TEXT(" < 上一月 Prev "), 16, FLinearColor(0.15f, 0.28f, 0.48f, 1.0f));
		MonthTitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MonthTitleTextBlock"));
		MonthTitleTextBlock->SetFont(FUDSC_LevelFontUtils::GetLevelFont(23));
		MonthTitleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.92f, 0.55f, 1.0f)));

		CurrentDateTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CurrentDateTextBlock"));
		CurrentDateTextBlock->SetFont(FUDSC_LevelFontUtils::GetLevelFont(16));
		CurrentDateTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.75f, 0.9f, 1.0f, 1.0f)));

		NextMonthButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("NextMonthButton"), TEXT(" 下一月 Next > "), 16, FLinearColor(0.15f, 0.28f, 0.48f, 1.0f));
		CloseButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("CloseButton"), TEXT(" 关闭月历 [C/Esc] "), 16, FLinearColor(0.55f, 0.16f, 0.18f, 1.0f));

		HeaderHBox->AddChildToHorizontalBox(PrevMonthButton);
		if (UHorizontalBoxSlot* S = HeaderHBox->AddChildToHorizontalBox(MonthTitleTextBlock))
		{
			S->SetPadding(FMargin(18.0f, 4.0f));
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
		}
		if (UHorizontalBoxSlot* S = HeaderHBox->AddChildToHorizontalBox(CurrentDateTextBlock))
		{
			S->SetPadding(FMargin(12.0f, 6.0f));
			S->SetVerticalAlignment(VAlign_Center);
		}
		HeaderHBox->AddChildToHorizontalBox(NextMonthButton);
		if (UHorizontalBoxSlot* S = HeaderHBox->AddChildToHorizontalBox(CloseButton))
		{
			S->SetPadding(FMargin(10.0f, 0.0f, 0.0f, 0.0f));
		}

		// Body Split: Left = CalendarDayGrid (UniformGridPanel), Right = Today & NextDay Forecast Cards
		UHorizontalBox* BodyHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* BodySlot = MainVBox->AddChildToVerticalBox(BodyHBox))
		{
			BodySlot->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 0.0f));
			BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		UBorder* GridBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		GridBorder->SetBrushColor(FLinearColor(0.05f, 0.08f, 0.14f, 0.92f));
		GridBorder->SetPadding(FMargin(12.0f));
		if (UHorizontalBoxSlot* GridSlot = BodyHBox->AddChildToHorizontalBox(GridBorder))
		{
			GridSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			GridSlot->SetPadding(FMargin(0.0f, 0.0f, 14.0f, 0.0f));
		}

		CalendarDayGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("CalendarDayGrid"));
		CalendarDayGrid->SetSlotPadding(FMargin(3.0f));
		GridBorder->SetContent(CalendarDayGrid);

		UScrollBox* ForecastCardsScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ForecastCardsScroll"));
		if (UHorizontalBoxSlot* CardsSlot = BodyHBox->AddChildToHorizontalBox(ForecastCardsScroll))
		{
			CardsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}

		UVerticalBox* ForecastCardsVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ForecastCardsVBox"));
		ForecastCardsScroll->AddChild(ForecastCardsVBox);

		auto BuildForecastCard = [&](
			const FString& CardHeader,
			const FLinearColor& CardColor,
			TObjectPtr<UTextBlock>& OutLabel, const FName& LabelName,
			TObjectPtr<UTextBlock>& OutDate, const FName& DateName,
			TObjectPtr<UTextBlock>& OutSummary, const FName& SummaryName,
			TObjectPtr<UTextBlock>& OutTemp, const FName& TempName,
			TObjectPtr<UTextBlock>& OutHum, const FName& HumName,
			TObjectPtr<UTextBlock>& OutPrecip, const FName& PrecipName,
			TObjectPtr<UTextBlock>& OutSample, const FName& SampleName,
			TObjectPtr<UTextBlock>& OutEvent, const FName& EventName)
		{
			UBorder* Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
			Card->SetBrushColor(CardColor);
			Card->SetPadding(FMargin(16.0f, 12.0f));
			if (UVerticalBoxSlot* S = ForecastCardsVBox->AddChildToVerticalBox(Card))
			{
				S->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
			}

			UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			Card->SetContent(VBox);

			auto AddNamedText = [&](TObjectPtr<UTextBlock>& TargetPtr, const FName& WName, int32 Size, const FLinearColor& Col)
			{
				TargetPtr = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), WName);
				TargetPtr->SetFont(FUDSC_LevelFontUtils::GetLevelFont(Size));
				TargetPtr->SetColorAndOpacity(FSlateColor(Col));
				TargetPtr->SetText(FText::FromString(CardHeader));
				TargetPtr->SetAutoWrapText(true);
				if (UVerticalBoxSlot* TextSlot = VBox->AddChildToVerticalBox(TargetPtr))
				{
					TextSlot->SetPadding(FMargin(0.0f, 2.0f));
				}
			};

			AddNamedText(OutLabel, LabelName, 19, FLinearColor(1.0f, 0.9f, 0.45f, 1.0f));
			AddNamedText(OutDate, DateName, 16, FLinearColor(0.8f, 0.95f, 1.0f, 1.0f));
			AddNamedText(OutSummary, SummaryName, 17, FLinearColor::White);
			AddNamedText(OutTemp, TempName, 15, FLinearColor(0.85f, 0.92f, 1.0f, 1.0f));
			AddNamedText(OutHum, HumName, 15, FLinearColor(0.75f, 0.88f, 1.0f, 1.0f));
			AddNamedText(OutPrecip, PrecipName, 15, FLinearColor(0.65f, 0.88f, 1.0f, 1.0f));
			AddNamedText(OutSample, SampleName, 15, FLinearColor(0.75f, 0.95f, 0.8f, 1.0f));
			AddNamedText(OutEvent, EventName, 16, FLinearColor(1.0f, 0.65f, 0.35f, 1.0f));
		};

		BuildForecastCard(
			TEXT("今日气象预报 Today Forecast"),
			FLinearColor(0.06f, 0.11f, 0.18f, 0.95f),
			TodayLabelText, TEXT("TodayLabelText"),
			TodayDateText, TEXT("TodayDateText"),
			TodayWeatherSummaryText, TEXT("TodayWeatherSummaryText"),
			TodayTemperatureText, TEXT("TodayTemperatureText"),
			TodayHumidityText, TEXT("TodayHumidityText"),
			TodayPrecipitationText, TEXT("TodayPrecipitationText"),
			TodaySampleText, TEXT("TodaySampleText"),
			TodayEventBadgeText, TEXT("TodayEventBadgeText"));

		BuildForecastCard(
			TEXT("次日气象预报 Next Day Forecast"),
			FLinearColor(0.05f, 0.09f, 0.15f, 0.95f),
			NextDayLabelText, TEXT("NextDayLabelText"),
			NextDayDateText, TEXT("NextDayDateText"),
			NextDayWeatherSummaryText, TEXT("NextDayWeatherSummaryText"),
			NextDayTemperatureText, TEXT("NextDayTemperatureText"),
			NextDayHumidityText, TEXT("NextDayHumidityText"),
			NextDayPrecipitationText, TEXT("NextDayPrecipitationText"),
			NextDaySampleText, TEXT("NextDaySampleText"),
			NextDayEventBadgeText, TEXT("NextDayEventBadgeText"));

		SetIsFocusable(true);
		BindWidgetControlEvents();
	}

	return Super::RebuildWidget();
}

void UUDSC_LevelCalendarForecastWidget::RefreshLanguage(bool bInUseChinese)
{
	auto SetButtonLabel = [](UButton* Btn, const TCHAR* TextStr)
	{
		if (!Btn) return;
		if (UTextBlock* Cap = Cast<UTextBlock>(Btn->GetChildAt(0)))
		{
			Cap->SetText(FText::FromString(TextStr));
		}
	};

	SetButtonLabel(PrevMonthButton, bInUseChinese ? TEXT(" < 上一月 ") : TEXT(" < Prev Month "));
	SetButtonLabel(NextMonthButton, bInUseChinese ? TEXT(" 下一月 > ") : TEXT(" Next Month > "));
	SetButtonLabel(CloseButton, bInUseChinese ? TEXT(" 关闭月历 [C/Esc] ") : TEXT(" Close Calendar [C/Esc] "));
	RefreshView(false);
}

FReply UUDSC_LevelCalendarForecastWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::C || Key == EKeys::K)
	{
		CloseForecastWidget();
		return FReply::Handled();
	}
	if (Key == EKeys::L)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->ToggleDisplayLanguage();
			return FReply::Handled();
		}
	}
	if (Key == EKeys::Tab)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetControlCenterOpen(true);
			return FReply::Handled();
		}
	}
	if (Key == EKeys::O || Key == EKeys::G)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetWeatherSettingsOpen(true);
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UUDSC_LevelCalendarForecastWidget::AreAllBoundWidgetsValid() const
{
	return MonthTitleTextBlock != nullptr
		&& CurrentDateTextBlock != nullptr
		&& PrevMonthButton != nullptr
		&& NextMonthButton != nullptr
		&& CloseButton != nullptr
		&& CalendarDayGrid != nullptr
		&& TodayLabelText != nullptr
		&& TodayDateText != nullptr
		&& TodayWeatherSummaryText != nullptr
		&& TodayTemperatureText != nullptr
		&& TodayHumidityText != nullptr
		&& TodayPrecipitationText != nullptr
		&& TodaySampleText != nullptr
		&& TodayEventBadgeText != nullptr
		&& NextDayLabelText != nullptr
		&& NextDayDateText != nullptr
		&& NextDayWeatherSummaryText != nullptr
		&& NextDayTemperatureText != nullptr
		&& NextDayHumidityText != nullptr
		&& NextDayPrecipitationText != nullptr
		&& NextDaySampleText != nullptr
		&& NextDayEventBadgeText != nullptr;
}

// ============================================================================
// UUDSC_LevelWeatherSettingsWidget (Pure-C++ BindWidget Construction)
// ============================================================================

void UUDSC_LevelWeatherSettingsWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	GeneratedComboOptionWidgets.Reset();
}

UWidget* UUDSC_LevelWeatherSettingsWidget::HandleGenerateCollisionQualityItem(FString Item)
{
	GeneratedComboOptionWidgets.RemoveAll([](const TObjectPtr<UWidget>& Entry)
	{
		return !IsValid(Entry) || !Entry->GetCachedWidget().IsValid();
	});

	UBorder* ItemBorder = NewObject<UBorder>(this);
	ItemBorder->SetBrushColor(FLinearColor(0.06f, 0.11f, 0.18f, 1.0f));
	ItemBorder->SetPadding(FMargin(10.0f, 6.0f));

	UTextBlock* ItemText = NewObject<UTextBlock>(this);
	ItemText->SetText(FText::FromString(Item));
	ItemText->SetFont(FUDSC_LevelFontUtils::GetLevelFont(15));
	ItemText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f)));
	ItemBorder->SetContent(ItemText);
	GeneratedComboOptionWidgets.Add(ItemBorder);
	return ItemBorder;
}

TSharedRef<SWidget> UUDSC_LevelWeatherSettingsWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("UDSCWeatherSettingsTree"));

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		UBorder* ModalCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SettingsModalCard"));
		ModalCardBorder = ModalCard;
		ModalCard->SetBrushColor(FLinearColor(0.03f, 0.05f, 0.09f, 0.97f));
		ModalCard->SetPadding(FMargin(22.0f, 14.0f));
		if (UCanvasPanelSlot* CardSlot = RootCanvas->AddChildToCanvas(ModalCard))
		{
			CardSlot->SetAnchors(FAnchors(0.08f, 0.05f, 0.92f, 0.95f));
			CardSlot->SetOffsets(FMargin(0.0f));
		}

		UVerticalBox* MainVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		ModalCard->SetContent(MainVBox);

		ModalTitleLabel = UDSCLevelUIHelpers::MakeLabel(
			WidgetTree,
			TEXT("UDSC 天气画质分级、性能缩放与光敏无障碍设置 [O]"),
			20,
			FLinearColor(1.0f, 0.92f, 0.55f, 1.0f));
		ModalTitleLabel->SetAutoWrapText(false);
		ModalTitleLabel->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		MainVBox->AddChildToVerticalBox(ModalTitleLabel);

		// Preset Buttons Row
		UHorizontalBox* PresetRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(PresetRow))
		{
			S->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 6.0f));
		}

		QualityLowButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("QualityLowButton"), TEXT(" 低画质 (Low) "), 16, FLinearColor(0.18f, 0.25f, 0.35f, 1.0f));
		QualityMediumButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("QualityMediumButton"), TEXT(" 中画质 (Medium) "), 16, FLinearColor(0.18f, 0.32f, 0.45f, 1.0f));
		QualityHighButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("QualityHighButton"), TEXT(" 高画质 (High) "), 16, FLinearColor(0.18f, 0.38f, 0.55f, 1.0f));
		QualityEpicButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("QualityEpicButton"), TEXT(" 史诗级 (Epic) "), 16, FLinearColor(0.22f, 0.46f, 0.68f, 1.0f));

		for (UButton* Btn : { QualityLowButton.Get(), QualityMediumButton.Get(), QualityHighButton.Get(), QualityEpicButton.Get() })
		{
			if (UHorizontalBoxSlot* BS = PresetRow->AddChildToHorizontalBox(Btn))
			{
				BS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				BS->SetPadding(FMargin(5.0f, 0.0f));
			}
		}

		QualitySummaryText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("QualitySummaryText"));
		QualitySummaryText->SetFont(FUDSC_LevelFontUtils::GetLevelFont(16));
		QualitySummaryText->SetColorAndOpacity(FSlateColor(FLinearColor(0.65f, 0.92f, 1.0f, 1.0f)));
		MainVBox->AddChildToVerticalBox(QualitySummaryText);

		// Advanced Expandable Area + Scrollable Body
		UScrollBox* SettingsScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
		if (UVerticalBoxSlot* ScrollSlot = MainVBox->AddChildToVerticalBox(SettingsScroll))
		{
			ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ScrollSlot->SetPadding(FMargin(0.0f, 8.0f));
		}

		AdvancedExpandableArea = WidgetTree->ConstructWidget<UExpandableArea>(UExpandableArea::StaticClass(), TEXT("AdvancedExpandableArea"));
		AdvancedExpandableArea->SetIsExpanded(true);
		AdvancedHeaderLabel = UDSCLevelUIHelpers::MakeLabel(
			WidgetTree,
			TEXT("高级自定义画质与光敏无障碍细项 (Advanced Scalability & Accessibility)"),
			17,
			FLinearColor(1.0f, 0.9f, 0.45f, 1.0f));
		UVerticalBox* AdvBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AdvancedExpandableArea->SetContentForSlot(TEXT("Header"), AdvancedHeaderLabel);
		AdvancedExpandableArea->SetContentForSlot(TEXT("Body"), AdvBox);
		SettingsScroll->AddChild(AdvancedExpandableArea);

		auto AddSliderRow = [&](const FString& LabelStr, TObjectPtr<USlider>& OutSlider, const FName& SliderName, float MinV, float MaxV, float DefaultV) -> UHorizontalBox*
		{
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			if (UVerticalBoxSlot* RS = AdvBox->AddChildToVerticalBox(Row))
			{
				RS->SetPadding(FMargin(4.0f, 4.0f));
			}
			UTextBlock* Lbl = UDSCLevelUIHelpers::MakeLabel(WidgetTree, LabelStr, 16, FLinearColor(0.88f, 0.93f, 1.0f, 1.0f));
			if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Lbl))
			{
				LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				LS->SetVerticalAlignment(VAlign_Center);
				LS->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
			}
			OutSlider = WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), SliderName);
			OutSlider->SetMinValue(MinV);
			OutSlider->SetMaxValue(MaxV);
			OutSlider->SetValue(DefaultV);
			FSliderStyle SliderStyle = OutSlider->GetWidgetStyle();
			SliderStyle.SetBarThickness(8.0f);
			SliderStyle.NormalThumbImage.ImageSize = FVector2D(20.0f, 32.0f);
			SliderStyle.HoveredThumbImage.ImageSize = FVector2D(22.0f, 34.0f);
			OutSlider->SetWidgetStyle(SliderStyle);

			USizeBox* SliderBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			SliderBox->SetMinDesiredHeight(34.0f);
			SliderBox->AddChild(OutSlider);
			if (UHorizontalBoxSlot* SS = Row->AddChildToHorizontalBox(SliderBox))
			{
				SS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				SS->SetVerticalAlignment(VAlign_Center);
				SS->SetPadding(FMargin(8.0f, 0.0f));
			}
			return Row;
		};

		auto AddCheckRow = [&](const FString& LabelStr, TObjectPtr<UCheckBox>& OutCheck, const FName& CheckName, bool bChecked)
		{
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			if (UVerticalBoxSlot* RS = AdvBox->AddChildToVerticalBox(Row))
			{
				RS->SetPadding(FMargin(4.0f, 4.0f));
			}
			UTextBlock* Lbl = UDSCLevelUIHelpers::MakeLabel(WidgetTree, LabelStr, 16, FLinearColor(0.88f, 0.93f, 1.0f, 1.0f));
			if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Lbl))
			{
				LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				LS->SetVerticalAlignment(VAlign_Center);
				LS->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
			}
			OutCheck = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), CheckName);
			OutCheck->SetIsChecked(bChecked);
			FCheckBoxStyle CheckStyle = OutCheck->GetWidgetStyle();
			const FVector2D BoxSize(26.0f, 26.0f);
			CheckStyle.UncheckedImage.ImageSize = BoxSize;
			CheckStyle.UncheckedHoveredImage.ImageSize = BoxSize;
			CheckStyle.UncheckedPressedImage.ImageSize = BoxSize;
			CheckStyle.CheckedImage.ImageSize = BoxSize;
			CheckStyle.CheckedHoveredImage.ImageSize = BoxSize;
			CheckStyle.CheckedPressedImage.ImageSize = BoxSize;
			CheckStyle.UndeterminedImage.ImageSize = BoxSize;
			CheckStyle.UndeterminedHoveredImage.ImageSize = BoxSize;
			CheckStyle.UndeterminedPressedImage.ImageSize = BoxSize;
			OutCheck->SetWidgetStyle(CheckStyle);
			if (UHorizontalBoxSlot* CS = Row->AddChildToHorizontalBox(OutCheck))
			{
				CS->SetVerticalAlignment(VAlign_Center);
				CS->SetPadding(FMargin(12.0f, 2.0f, 4.0f, 2.0f));
			}
		};

		UHorizontalBox* ParticleRow = AddSliderRow(TEXT("雨雪粒子密度倍率 Particle Density Scale (0.0 ~ 1.0)"), ParticleDensitySlider, TEXT("ParticleDensitySlider"), 0.0f, 1.0f, 1.0f);
		ParticleDensitySpinBox = WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(), TEXT("ParticleDensitySpinBox"));
		ParticleDensitySpinBox->SetMinValue(0.0f);
		ParticleDensitySpinBox->SetMaxValue(1.0f);
		ParticleDensitySpinBox->SetValue(1.0f);
		ParticleDensitySpinBox->SetFont(FUDSC_LevelFontUtils::GetLevelFont(15));
		USizeBox* SpinSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		SpinSizeBox->SetMinDesiredWidth(110.0f);
		SpinSizeBox->SetMinDesiredHeight(36.0f);
		SpinSizeBox->AddChild(ParticleDensitySpinBox);
		if (UHorizontalBoxSlot* SpinSlot = ParticleRow->AddChildToHorizontalBox(SpinSizeBox))
		{
			SpinSlot->SetVerticalAlignment(VAlign_Center);
			SpinSlot->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
		}

		// Collision Quality ComboBox Row
		{
			UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			if (UVerticalBoxSlot* RS = AdvBox->AddChildToVerticalBox(Row))
			{
				RS->SetPadding(FMargin(4.0f, 6.0f));
			}
			UTextBlock* Lbl = UDSCLevelUIHelpers::MakeLabel(WidgetTree, TEXT("雨雪粒子碰撞品质 Particle Collision Quality"), 16, FLinearColor(0.88f, 0.93f, 1.0f, 1.0f));
			if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Lbl))
			{
				LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				LS->SetVerticalAlignment(VAlign_Center);
			}
			CollisionQualityComboBox = WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("CollisionQualityComboBox"));
			CollisionQualityComboBox->OnGenerateWidgetEvent.BindDynamic(this, &UUDSC_LevelWeatherSettingsWidget::HandleGenerateCollisionQualityItem);
			USizeBox* ComboSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			ComboSizeBox->SetMinDesiredWidth(220.0f);
			ComboSizeBox->SetMinDesiredHeight(38.0f);
			ComboSizeBox->AddChild(CollisionQualityComboBox);
			if (UHorizontalBoxSlot* ComboSlot = Row->AddChildToHorizontalBox(ComboSizeBox))
			{
				ComboSlot->SetVerticalAlignment(VAlign_Center);
			}
		}

		AddCheckRow(TEXT("启用体积雾 Enable Volumetric Fog"), EnableVolumetricFogCheckBox, TEXT("EnableVolumetricFogCheckBox"), true);
		AddSliderRow(TEXT("体积雾浓度倍率 Volumetric Fog Intensity Scale"), VolumetricFogIntensitySlider, TEXT("VolumetricFogIntensitySlider"), 0.0f, 2.0f, 1.0f);
		AddSliderRow(TEXT("云层流动速度倍率 Cloud Animation Speed Scale"), CloudSpeedSlider, TEXT("CloudSpeedSlider"), 0.0f, 2.0f, 1.0f);
		AddCheckRow(TEXT("光敏防闪保护：限制闪电强光 (<= 0.10) Photosensitive Protection"), ReduceLightningFlashesCheckBox, TEXT("ReduceLightningFlashesCheckBox"), false);
		AddSliderRow(TEXT("雷暴镜头震动倍率 Thunder Screen Shake Scale (0.0 ~ 2.0)"), ScreenShakeSlider, TEXT("ScreenShakeSlider"), 0.0f, 2.0f, 1.0f);
		AddCheckRow(TEXT("启用地表雨水湿润/积雪材质 Enable Material Weather"), EnableMaterialWeatherCheckBox, TEXT("EnableMaterialWeatherCheckBox"), true);
		AddSliderRow(TEXT("地表湿润强度倍率 Material Wetness Scale (0.0 ~ 2.0)"), MaterialWetnessSlider, TEXT("MaterialWetnessSlider"), 0.0f, 2.0f, 1.0f);
		AddCheckRow(TEXT("启用屏幕结霜/热浪温度特效 Enable Temperature Screen Visuals"), EnableTemperatureVisualsCheckBox, TEXT("EnableTemperatureVisualsCheckBox"), true);

		// Bottom Action Buttons Row: ApplyButton, ResetDefaultsButton, CloseButton
		UHorizontalBox* FooterRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* FS = MainVBox->AddChildToVerticalBox(FooterRow))
		{
			FS->SetPadding(FMargin(0.0f, 14.0f, 0.0f, 0.0f));
		}

		ApplyButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("ApplyButton"), TEXT(" 应用并保存 Apply & Save "), 16, FLinearColor(0.15f, 0.55f, 0.32f, 1.0f));
		ResetDefaultsButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("ResetDefaultsButton"), TEXT(" 恢复默认 Reset Defaults "), 16, FLinearColor(0.45f, 0.35f, 0.15f, 1.0f));
		CloseButton = UDSCLevelUIHelpers::MakeButtonWithText(WidgetTree, TEXT("CloseButton"), TEXT(" 关闭设置 Close [O/Esc] "), 16, FLinearColor(0.55f, 0.16f, 0.18f, 1.0f));

		for (UButton* Btn : { ApplyButton.Get(), ResetDefaultsButton.Get(), CloseButton.Get() })
		{
			if (UHorizontalBoxSlot* BS = FooterRow->AddChildToHorizontalBox(Btn))
			{
				BS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				BS->SetPadding(FMargin(6.0f, 0.0f));
			}
		}

		if (CollisionQualityComboBox && CollisionQualityComboBox->GetOptionCount() == 0)
		{
			CollisionQualityComboBox->AddOption(TEXT("关闭 (Off)"));
			CollisionQualityComboBox->AddOption(TEXT("低 (Low)"));
			CollisionQualityComboBox->AddOption(TEXT("高 (High)"));
		}

		SetIsFocusable(true);
		BindWidgetControlEvents();
	}

	return Super::RebuildWidget();
}

void UUDSC_LevelWeatherSettingsWidget::RefreshLanguage(bool bInUseChinese)
{
	auto SetButtonLabel = [](UButton* Btn, const TCHAR* TextStr)
	{
		if (!Btn) return;
		if (UTextBlock* Cap = Cast<UTextBlock>(Btn->GetChildAt(0)))
		{
			Cap->SetText(FText::FromString(TextStr));
		}
	};

	if (ModalTitleLabel)
	{
		ModalTitleLabel->SetText(FText::FromString(
			bInUseChinese
				? TEXT("UDSC 天气画质分级、性能缩放与光敏无障碍设置 [O]")
				: TEXT("UDSC Weather Scalability & Photosensitive Accessibility Settings [O]")));
	}
	if (AdvancedHeaderLabel)
	{
		AdvancedHeaderLabel->SetText(FText::FromString(
			bInUseChinese
				? TEXT("高级自定义画质与光敏无障碍细项 (Advanced Scalability & Accessibility)")
				: TEXT("Advanced Custom Scalability & Photosensitive Accessibility")));
	}
	SetButtonLabel(QualityLowButton, bInUseChinese ? TEXT(" 低画质 (Low) ") : TEXT(" Low "));
	SetButtonLabel(QualityMediumButton, bInUseChinese ? TEXT(" 中画质 (Medium) ") : TEXT(" Medium "));
	SetButtonLabel(QualityHighButton, bInUseChinese ? TEXT(" 高画质 (High) ") : TEXT(" High "));
	SetButtonLabel(QualityEpicButton, bInUseChinese ? TEXT(" 史诗级 (Epic) ") : TEXT(" Epic "));
	SetButtonLabel(ApplyButton, bInUseChinese ? TEXT(" 应用并保存 ") : TEXT(" Apply & Save "));
	SetButtonLabel(ResetDefaultsButton, bInUseChinese ? TEXT(" 恢复默认 ") : TEXT(" Reset Defaults "));
	SetButtonLabel(CloseButton, bInUseChinese ? TEXT(" 关闭设置 [O/Esc] ") : TEXT(" Close [O/Esc] "));
}

FReply UUDSC_LevelWeatherSettingsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::O || Key == EKeys::G)
	{
		CloseSettingsWidget();
		return FReply::Handled();
	}
	if (Key == EKeys::L)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->ToggleDisplayLanguage();
			return FReply::Handled();
		}
	}
	if (Key == EKeys::Tab)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetControlCenterOpen(true);
			return FReply::Handled();
		}
	}
	if (Key == EKeys::C || Key == EKeys::K)
	{
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(GetOwningPlayer()))
		{
			PC->SetCalendarForecastOpen(true);
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UUDSC_LevelWeatherSettingsWidget::AreAllBoundWidgetsValid() const
{
	return QualityLowButton != nullptr
		&& QualityMediumButton != nullptr
		&& QualityHighButton != nullptr
		&& QualityEpicButton != nullptr
		&& QualitySummaryText != nullptr
		&& AdvancedExpandableArea != nullptr
		&& ParticleDensitySlider != nullptr
		&& ParticleDensitySpinBox != nullptr
		&& CollisionQualityComboBox != nullptr
		&& EnableVolumetricFogCheckBox != nullptr
		&& VolumetricFogIntensitySlider != nullptr
		&& CloudSpeedSlider != nullptr
		&& ReduceLightningFlashesCheckBox != nullptr
		&& ScreenShakeSlider != nullptr
		&& EnableMaterialWeatherCheckBox != nullptr
		&& MaterialWetnessSlider != nullptr
		&& EnableTemperatureVisualsCheckBox != nullptr
		&& ApplyButton != nullptr
		&& ResetDefaultsButton != nullptr
		&& CloseButton != nullptr;
}
