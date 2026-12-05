// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "UI/UDSC_LevelControlCenterWidget.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CheckBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Data/UDSC_UserSettings.h"
#include "InputCoreTypes.h"

namespace UDSCCenterUI
{
	static int32 ClampReadableFontSize(int32 RequestedSize)
	{
		return FMath::Max(15, RequestedSize);
	}

	static UTextBlock* MakeText(
		UWidgetTree* Tree,
		const FString& Str,
		int32 Size,
		const FLinearColor& Color,
		ETextJustify::Type Justify = ETextJustify::Left,
		bool bSingleLine = false)
	{
		UTextBlock* T = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		T->SetText(FText::FromString(Str));
		T->SetFont(FUDSC_LevelFontUtils::GetLevelFont(ClampReadableFontSize(Size)));
		T->SetColorAndOpacity(FSlateColor(Color));
		T->SetJustification(Justify);
		T->SetAutoWrapText(!bSingleLine);
		if (bSingleLine) T->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
		return T;
	}

	static UButton* MakeBtn(
		UWidgetTree* Tree,
		const FString& Label,
		const FLinearColor& BgColor,
		int32 FontSize = 15,
		bool bSingleLine = true)
	{
		UButton* B = Tree->ConstructWidget<UButton>(UButton::StaticClass());
		B->SetBackgroundColor(BgColor);

		FButtonStyle BtnStyle = B->GetStyle();
		BtnStyle.SetNormalPadding(FMargin(6.0f, 4.0f));
		BtnStyle.SetPressedPadding(FMargin(6.0f, 5.0f, 6.0f, 3.0f));
		B->SetStyle(BtnStyle);

		UTextBlock* T = MakeText(Tree, Label, ClampReadableFontSize(FontSize), FLinearColor::White, ETextJustify::Center, bSingleLine);
		if (UButtonSlot* BtnSlot = Cast<UButtonSlot>(B->AddChild(T)))
		{
			BtnSlot->SetPadding(FMargin(4.0f, 2.0f));
			BtnSlot->SetHorizontalAlignment(HAlign_Fill);
			BtnSlot->SetVerticalAlignment(VAlign_Center);
		}
		return B;
	}

	static UTextBlock* AddSectionHeader(UWidgetTree* Tree, UVerticalBox* Parent, const FString& Title)
	{
		UBorder* B = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		B->SetBrushColor(FLinearColor(0.08f, 0.16f, 0.28f, 0.9f));
		B->SetPadding(FMargin(12.0f, 6.0f));
		if (UVerticalBoxSlot* S = Parent->AddChildToVerticalBox(B))
		{
			S->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 4.0f));
		}
		UTextBlock* T = MakeText(Tree, Title, 17, FLinearColor(1.0f, 0.9f, 0.45f, 1.0f));
		B->SetContent(T);
		return T;
	}

	static UTextBlock* AddSliderRow(
		UWidgetTree* Tree,
		UVerticalBox* Parent,
		const FString& LabelStr,
		TObjectPtr<USlider>& OutSlider,
		TObjectPtr<UTextBlock>& OutValueText,
		float MinVal,
		float MaxVal,
		float InitVal)
	{
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* S = Parent->AddChildToVerticalBox(Row))
		{
			S->SetPadding(FMargin(4.0f, 3.0f));
		}
		UTextBlock* Lbl = MakeText(Tree, LabelStr, 16, FLinearColor(0.86f, 0.92f, 1.0f, 1.0f));
		if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Lbl))
		{
			LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LS->SetVerticalAlignment(VAlign_Center);
			LS->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
		}
		OutSlider = Tree->ConstructWidget<USlider>(USlider::StaticClass());
		OutSlider->SetMinValue(MinVal);
		OutSlider->SetMaxValue(MaxVal);
		OutSlider->SetValue(InitVal);
		FSliderStyle SliderStyle = OutSlider->GetWidgetStyle();
		SliderStyle.SetBarThickness(8.0f);
		SliderStyle.NormalThumbImage.ImageSize = FVector2D(20.0f, 32.0f);
		SliderStyle.HoveredThumbImage.ImageSize = FVector2D(22.0f, 34.0f);
		OutSlider->SetWidgetStyle(SliderStyle);

		USizeBox* SliderBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		SliderBox->SetMinDesiredHeight(34.0f);
		SliderBox->AddChild(OutSlider);
		if (UHorizontalBoxSlot* SS = Row->AddChildToHorizontalBox(SliderBox))
		{
			SS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			SS->SetVerticalAlignment(VAlign_Center);
			SS->SetPadding(FMargin(6.0f, 0.0f));
		}
		OutValueText = MakeText(Tree, FString::Printf(TEXT("%.2f"), InitVal), 15, FLinearColor(0.55f, 0.95f, 1.0f, 1.0f), ETextJustify::Right, true);
		USizeBox* ValueBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		ValueBox->SetMinDesiredWidth(92.0f);
		ValueBox->AddChild(OutValueText);
		if (UHorizontalBoxSlot* VS = Row->AddChildToHorizontalBox(ValueBox))
		{
			VS->SetVerticalAlignment(VAlign_Center);
			VS->SetPadding(FMargin(8.0f, 0.0f, 0.0f, 0.0f));
		}
		return Lbl;
	}

	static UTextBlock* AddCheckRow(
		UWidgetTree* Tree,
		UVerticalBox* Parent,
		const FString& LabelStr,
		TObjectPtr<UCheckBox>& OutCheck,
		bool bInitChecked)
	{
		UHorizontalBox* Row = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* S = Parent->AddChildToVerticalBox(Row))
		{
			S->SetPadding(FMargin(4.0f, 3.0f));
		}
		UTextBlock* Lbl = MakeText(Tree, LabelStr, 16, FLinearColor(0.86f, 0.92f, 1.0f, 1.0f));
		if (UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Lbl))
		{
			LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LS->SetVerticalAlignment(VAlign_Center);
			LS->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
		}
		OutCheck = Tree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass());
		OutCheck->SetIsChecked(bInitChecked);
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
			CS->SetPadding(FMargin(10.0f, 2.0f, 4.0f, 2.0f));
		}
		return Lbl;
	}
}

TSharedRef<SWidget> UUDSC_LevelControlCenterWidget::RebuildWidget()
{
	SetIsFocusable(true);
	if (WidgetTree && WidgetTree->RootWidget) return Super::RebuildWidget();
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("UDSCControlCenterTree"));
	LocalizedTextEntries.Reset();

	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) bUseChinese = PC->IsUsingChinese();

	auto MakeLocBtn = [&](const TCHAR* Zh, const TCHAR* En, const FLinearColor& BgColor, int32 FontSize = 15) -> UButton*
	{
		UButton* B = UDSCCenterUI::MakeBtn(WidgetTree, Zh, BgColor, FontSize, true);
		RegisterLocalizedButtonText(B, Zh, En);
		return B;
	};
	auto AddLocHeader = [&](UVerticalBox* Parent, const TCHAR* Zh, const TCHAR* En)
	{
		UTextBlock* T = UDSCCenterUI::AddSectionHeader(WidgetTree, Parent, Zh);
		RegisterLocalizedText(T, Zh, En);
	};
	auto AddLocSlider = [&](UVerticalBox* Parent, const TCHAR* Zh, const TCHAR* En, TObjectPtr<USlider>& OutSld, TObjectPtr<UTextBlock>& OutValTxt, float MinV, float MaxV, float InitV)
	{
		UTextBlock* Lbl = UDSCCenterUI::AddSliderRow(WidgetTree, Parent, Zh, OutSld, OutValTxt, MinV, MaxV, InitV);
		RegisterLocalizedText(Lbl, Zh, En);
	};
	auto AddLocCheck = [&](UVerticalBox* Parent, const TCHAR* Zh, const TCHAR* En, TObjectPtr<UCheckBox>& OutChk, bool bInit)
	{
		UTextBlock* Lbl = UDSCCenterUI::AddCheckRow(WidgetTree, Parent, Zh, OutChk, bInit);
		RegisterLocalizedText(Lbl, Zh, En);
	};
	auto FillBtnRow = [](UHorizontalBox* Row, const TArray<UButton*>& Buttons, float HPad = 2.0f)
	{
		for (UButton* B : Buttons)
		{
			if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(B))
			{
				S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				S->SetVerticalAlignment(VAlign_Center);
				S->SetPadding(FMargin(HPad, 2.0f));
			}
		}
	};

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	UBorder* FullPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FullPanel"));
	FullPanel->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.96f));
	FullPanel->SetPadding(FMargin(14.0f, 8.0f));
	if (UCanvasPanelSlot* FullSlot = RootCanvas->AddChildToCanvas(FullPanel))
	{
		FullSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		FullSlot->SetOffsets(FMargin(16.0f, 10.0f, 16.0f, 10.0f));
	}

	UVerticalBox* MainVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	FullPanel->SetContent(MainVBox);

	// 1. Top Title & Utility Bar (fixed compact single-line height so long titles never squeeze content)
	TopBarSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TopBarSizeBox"));
	TopBarSizeBox->SetMinDesiredHeight(38.0f);
	TopBarSizeBox->SetMaxDesiredHeight(44.0f);
	if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(TopBarSizeBox))
	{
		S->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	}

	UHorizontalBox* TopBar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TopBar"));
	TopBarSizeBox->SetContent(TopBar);

	HeaderTitleText = UDSCCenterUI::MakeText(
		WidgetTree,
		TEXT("UDSController 总控与 QA 中心 [Tab]"),
		22,
		FLinearColor(1.0f, 0.92f, 0.48f, 1.0f),
		ETextJustify::Left,
		true);
	RegisterLocalizedText(
		HeaderTitleText,
		TEXT("UDSController 总控与 QA 中心 [Tab]"),
		TEXT("UDSController Settings & QA Center [Tab]"));
	if (UHorizontalBoxSlot* TS = TopBar->AddChildToHorizontalBox(HeaderTitleText))
	{
		TS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		TS->SetVerticalAlignment(VAlign_Center);
		TS->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
	}

	UButton* BtnSkyMode = MakeLocBtn(TEXT("天空驱动: UDS/C++"), TEXT("Sky: UDS/C++"), FLinearColor(0.16f, 0.44f, 0.56f, 1.0f));
	BtnSkyMode->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnToggleSkyDriverModeClicked);
	UButton* BtnLang = MakeLocBtn(TEXT("语言: 中/EN [L]"), TEXT("Lang: CN/EN [L]"), FLinearColor(0.18f, 0.32f, 0.48f, 1.0f));
	BtnLang->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnToggleLanguageClicked);
	UButton* BtnForecast = MakeLocBtn(TEXT("日历预报 [C]"), TEXT("Forecast [C]"), FLinearColor(0.16f, 0.42f, 0.36f, 1.0f));
	BtnForecast->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnOpenForecastModalClicked);
	UButton* BtnSettings = MakeLocBtn(TEXT("画质设置 [O]"), TEXT("Quality [O]"), FLinearColor(0.28f, 0.24f, 0.52f, 1.0f));
	BtnSettings->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnOpenSettingsModalClicked);
	UButton* BtnReset = MakeLocBtn(TEXT("重置默认"), TEXT("Reset"), FLinearColor(0.48f, 0.32f, 0.14f, 1.0f));
	BtnReset->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnResetAllDefaultsClicked);
	UButton* BtnClose = MakeLocBtn(TEXT("关闭 [Tab/Esc]"), TEXT("Close [Tab/Esc]"), FLinearColor(0.58f, 0.15f, 0.18f, 1.0f));
	BtnClose->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCloseControlCenterClicked);

	for (UButton* B : { BtnSkyMode, BtnLang, BtnForecast, BtnSettings, BtnReset, BtnClose })
	{
		if (UHorizontalBoxSlot* S = TopBar->AddChildToHorizontalBox(B))
		{
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(3.0f, 0.0f));
		}
	}

	// 2. Live Telemetry Dashboard Box (clamped compact 4 single-line banner)
	TelemetrySizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TelemetrySizeBox"));
	TelemetrySizeBox->SetMaxDesiredHeight(104.0f);
	if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(TelemetrySizeBox))
	{
		S->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 4.0f));
	}

	UBorder* TelemetryBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TelemetryBox"));
	TelemetryBox->SetBrushColor(FLinearColor(0.04f, 0.08f, 0.14f, 0.95f));
	TelemetryBox->SetPadding(FMargin(10.0f, 4.0f));
	TelemetrySizeBox->SetContent(TelemetryBox);

	UVerticalBox* TelVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	TelemetryBox->SetContent(TelVBox);
	TelemetryLine1Text = UDSCCenterUI::MakeText(WidgetTree, TEXT("[时间日历] 载入中..."), 15, FLinearColor(0.9f, 0.98f, 1.0f, 1.0f), ETextJustify::Left, true);
	TelemetryLine2Text = UDSCCenterUI::MakeText(WidgetTree, TEXT("[天气引擎] 载入中..."), 15, FLinearColor(0.7f, 0.92f, 1.0f, 1.0f), ETextJustify::Left, true);
	TelemetryLine3Text = UDSCCenterUI::MakeText(WidgetTree, TEXT("[天空与传感] 载入中..."), 15, FLinearColor(0.75f, 0.95f, 0.78f, 1.0f), ETextJustify::Left, true);
	StatusFeedbackText = UDSCCenterUI::MakeText(WidgetTree, TEXT(">> 就绪。"), 15, FLinearColor(1.0f, 0.88f, 0.4f, 1.0f), ETextJustify::Left, true);
	TelVBox->AddChildToVerticalBox(TelemetryLine1Text);
	TelVBox->AddChildToVerticalBox(TelemetryLine2Text);
	TelVBox->AddChildToVerticalBox(TelemetryLine3Text);
	TelVBox->AddChildToVerticalBox(StatusFeedbackText);

	// 3. Quick Zone Teleport Row (Zones 0~7 + Observatory)
	ZoneJumpSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ZoneJumpSizeBox"));
	ZoneJumpSizeBox->SetMinDesiredHeight(32.0f);
	ZoneJumpSizeBox->SetMaxDesiredHeight(36.0f);
	if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(ZoneJumpSizeBox))
	{
		S->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	}
	UHorizontalBox* TpRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ZoneJumpBar"));
	ZoneJumpSizeBox->SetContent(TpRow);

	UButton* Tp0 = MakeLocBtn(TEXT("Z0:总控大厅"), TEXT("Z0:Hub"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp0->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone0Clicked);
	UButton* Tp1 = MakeLocBtn(TEXT("Z1:日历睡眠"), TEXT("Z1:Calendar"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp1->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone1Clicked);
	UButton* Tp2 = MakeLocBtn(TEXT("Z2:时钟暂停"), TEXT("Z2:Clock"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp2->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone2Clicked);
	UButton* Tp3 = MakeLocBtn(TEXT("Z3:马尔可夫"), TEXT("Z3:Markov"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone3Clicked);
	UButton* Tp4 = MakeLocBtn(TEXT("Z4:天空光源"), TEXT("Z4:SkyLight"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp4->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone4Clicked);
	UButton* Tp5 = MakeLocBtn(TEXT("Z5:遮雨热感"), TEXT("Z5:Thermal"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp5->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone5Clicked);
	UButton* Tp6 = MakeLocBtn(TEXT("Z6:画质防闪"), TEXT("Z6:Quality"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp6->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone6Clicked);
	UButton* Tp7 = MakeLocBtn(TEXT("Z7:存档压测"), TEXT("Z7:Save/QA"), FLinearColor(0.12f, 0.28f, 0.42f, 1.0f));
	Tp7->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportZone7Clicked);
	UButton* Tp8 = MakeLocBtn(TEXT("Z8:高空观测"), TEXT("Z8:SkyDeck"), FLinearColor(0.24f, 0.20f, 0.45f, 1.0f));
	Tp8->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTeleportObservatoryClicked);
	FillBtnRow(TpRow, { Tp0, Tp1, Tp2, Tp3, Tp4, Tp5, Tp6, Tp7, Tp8 }, 2.0f);

	// 4. 6-Tab Selector Bar
	TabBarSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TabBarSizeBox"));
	TabBarSizeBox->SetMinDesiredHeight(36.0f);
	TabBarSizeBox->SetMaxDesiredHeight(40.0f);
	if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(TabBarSizeBox))
	{
		S->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}
	UHorizontalBox* TabBar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TabBar"));
	TabBarSizeBox->SetContent(TabBar);
	TabButtonBorders.Reset();

	struct FTabTitlePair { const TCHAR* Zh; const TCHAR* En; };
	const FTabTitlePair TabTitles[] = {
		{ TEXT("1. 时钟与窗口"),     TEXT("1. Clock & Window") },
		{ TEXT("2. 日历与排程"),     TEXT("2. Calendar & Sched") },
		{ TEXT("3. 气候与马尔可夫"), TEXT("3. Climate & Markov") },
		{ TEXT("4. 天气与视觉参数"), TEXT("4. Weather & Visuals") },
		{ TEXT("5. 传感与画质无障碍"), TEXT("5. Sensor & Quality") },
		{ TEXT("6. 存档与QA压测"),   TEXT("6. Save & QA Suites") }
	};
	UButton* TabBtns[6];
	for (int32 i = 0; i < 6; ++i)
	{
		UBorder* TB = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		TB->SetBrushColor(FLinearColor(0.08f, 0.14f, 0.22f, 1.0f));
		TB->SetPadding(FMargin(2.0f));
		TabButtonBorders.Add(TB);
		TabBtns[i] = MakeLocBtn(TabTitles[i].Zh, TabTitles[i].En, FLinearColor(0.12f, 0.22f, 0.36f, 1.0f));
		TB->SetContent(TabBtns[i]);
		if (UHorizontalBoxSlot* S = TabBar->AddChildToHorizontalBox(TB))
		{
			S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S->SetVerticalAlignment(VAlign_Center);
			S->SetPadding(FMargin(2.0f, 0.0f));
		}
	}
	TabBtns[0]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab0Clicked);
	TabBtns[1]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab1Clicked);
	TabBtns[2]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab2Clicked);
	TabBtns[3]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab3Clicked);
	TabBtns[4]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab4Clicked);
	TabBtns[5]->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTab5Clicked);

	// 5. Content Tab Switcher
	ContentTabSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("ContentTabSwitcher"));
	if (UVerticalBoxSlot* S = MainVBox->AddChildToVerticalBox(ContentTabSwitcher))
	{
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	auto MakeTabScrollVBox = [&]() -> UVerticalBox*
	{
		UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
		ContentTabSwitcher->AddChild(Scroll);
		UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Scroll->AddChild(VBox);
		return VBox;
	};

	// --- TAB 0: Time & Clock Window ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("权威时钟参数与时间窗口"), TEXT("Authoritative Clock Window & Cadence"));
		AddLocSlider(V, TEXT("当前时刻 TimeOfDay (00:00~26:00)"), TEXT("TimeOfDay (00:00~26:00 Continuous)"), TimeOfDaySlider, TimeOfDayValueText, 0.0f, 1560.0f, 516.0f);
		AddLocSlider(V, TEXT("每日起始时刻 ClockStartTime (00:00~12:00)"), TEXT("ClockStartTime (00:00~12:00)"), ClockStartSlider, ClockStartValueText, 0.0f, 720.0f, 480.0f);
		AddLocSlider(V, TEXT("每日截止/昏睡时刻 ClockStopTime (12:00~26:00)"), TEXT("ClockStopTime (12:00~26:00)"), ClockStopSlider, ClockStopValueText, 720.0f, 1560.0f, 1440.0f);
		AddLocSlider(V, TEXT("游戏日现实秒数 FullDayRealSeconds"), TEXT("FullDayRealSeconds (Real Sec / Game Day)"), FullDaySecondsSlider, FullDaySecondsValueText, 60.0f, 3600.0f, 1200.0f);
		AddLocSlider(V, TEXT("步进粒度(游戏分钟) UpdateCadence"), TEXT("ClockUpdateGameMinutes (Step Cadence)"), UpdateCadenceSlider, UpdateCadenceValueText, 1.0f, 60.0f, 10.0f);
		AddLocSlider(V, TEXT("时间流速倍率 TimeSpeed"), TEXT("TimeSpeed (Time Multiplier)"), TimeSpeedSlider, TimeSpeedValueText, 0.1f, 50.0f, 1.0f);
		AddLocCheck(V, TEXT("启用权威时钟自动步进"), TEXT("Enable Authoritative Clock Advancement"), ClockAdvancementCheck, true);

		TimeOfDaySlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTimeOfDaySliderChanged);
		TimeOfDaySlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTimeOfDayCaptureEnd);
		ClockStartSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockStartSliderChanged);
		ClockStartSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd);
		ClockStopSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockStopSliderChanged);
		ClockStopSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd);
		FullDaySecondsSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnFullDaySecondsSliderChanged);
		FullDaySecondsSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd);
		UpdateCadenceSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUpdateCadenceMinutesSliderChanged);
		UpdateCadenceSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd);
		TimeSpeedSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTimeSpeedSliderChanged);
		TimeSpeedSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd);
		ClockAdvancementCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClockAdvancementCheckChanged);

		UHorizontalBox* QuickTimeRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(QuickTimeRow);
		UButton* B06 = MakeLocBtn(TEXT("06:00 拂晓(钳制)"), TEXT("06:00 Dawn (Clamp)"), FLinearColor(0.18f, 0.30f, 0.45f, 1.0f));
		B06->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeDawnClicked);
		UButton* B08 = MakeLocBtn(TEXT("08:00 起始窗口"), TEXT("08:00 Window Start"), FLinearColor(0.18f, 0.35f, 0.45f, 1.0f));
		B08->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeStartClicked);
		UButton* B12 = MakeLocBtn(TEXT("12:00 正午天顶"), TEXT("12:00 Noon Zenith"), FLinearColor(0.22f, 0.42f, 0.52f, 1.0f));
		B12->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeNoonClicked);
		UButton* B18 = MakeLocBtn(TEXT("18:00 日落黄昏"), TEXT("18:00 Sunset Dusk"), FLinearColor(0.45f, 0.28f, 0.18f, 1.0f));
		B18->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeDuskClicked);
		UButton* B2350 = MakeLocBtn(TEXT("23:50 临近截止"), TEXT("23:50 Near Stop"), FLinearColor(0.50f, 0.20f, 0.22f, 1.0f));
		B2350->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeNearStopClicked);
		UButton* B2550 = MakeLocBtn(TEXT("25:50 深夜昏睡"), TEXT("25:50 Late Night"), FLinearColor(0.46f, 0.18f, 0.48f, 1.0f));
		B2550->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnQuickTimeLateNight2550Clicked);
		UButton* BPlus3 = MakeLocBtn(TEXT("+3小时跨整点"), TEXT("+3h Hour Catchup"), FLinearColor(0.25f, 0.48f, 0.32f, 1.0f));
		BPlus3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpPlus3HoursClicked);
		FillBtnRow(QuickTimeRow, { B06, B08, B12, B18, B2350, B2550, BPlus3 }, 3.0f);

		AddLocHeader(V, TEXT("多源暂停令牌引用计数管理"), TEXT("Multi-Source Pause Reason Tokens"));
		ActivePauseTokensText = UDSCCenterUI::MakeText(WidgetTree, TEXT("暂停令牌: 载入中"), 15, FLinearColor(0.65f, 0.95f, 0.85f, 1.0f));
		V->AddChildToVerticalBox(ActivePauseTokensText);

		UHorizontalBox* TokenRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(TokenRow);
		UButton* T_UI = MakeLocBtn(TEXT("令牌: UI菜单"), TEXT("Token: UI_Menu"), FLinearColor(0.22f, 0.32f, 0.48f, 1.0f));
		T_UI->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTogglePauseTokenUIClicked);
		UButton* T_Cut = MakeLocBtn(TEXT("令牌: 过场动画"), TEXT("Token: Cutscene"), FLinearColor(0.28f, 0.26f, 0.48f, 1.0f));
		T_Cut->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTogglePauseTokenCutsceneClicked);
		UButton* T_Dlg = MakeLocBtn(TEXT("令牌: 对话中"), TEXT("Token: Dialogue"), FLinearColor(0.26f, 0.36f, 0.42f, 1.0f));
		T_Dlg->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTogglePauseTokenDialogueClicked);
		UButton* T_Dbg = MakeLocBtn(TEXT("令牌: 调试冻结"), TEXT("Token: DebugFreeze"), FLinearColor(0.38f, 0.28f, 0.22f, 1.0f));
		T_Dbg->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTogglePauseTokenDebugClicked);
		UButton* T_Clr = MakeLocBtn(TEXT("清空全部令牌"), TEXT("Clear All Tokens"), FLinearColor(0.18f, 0.52f, 0.32f, 1.0f));
		T_Clr->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClearAllPauseTokensClicked);
		FillBtnRow(TokenRow, { T_UI, T_Cut, T_Dlg, T_Dbg, T_Clr }, 3.0f);
	}

	// --- TAB 1: Calendar & Schedule Modes ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("4种日历推进模式切换"), TEXT("Calendar Progression Modes (EUDSC_CalendarMode)"));
		ActiveCalendarModeSummaryText = UDSCCenterUI::MakeText(WidgetTree, TEXT("当前模式: 载入中"), 15, FLinearColor(0.8f, 0.95f, 1.0f, 1.0f));
		V->AddChildToVerticalBox(ActiveCalendarModeSummaryText);

		UHorizontalBox* ModeRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(ModeRow);
		UButton* M0 = MakeLocBtn(TEXT("1. 公历与闰年"), TEXT("1. Gregorian"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		M0->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCalendarModeGregorianClicked);
		UButton* M1 = MakeLocBtn(TEXT("2. 固定月长"), TEXT("2. FixedDays"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		M1->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCalendarModeFixedClicked);
		UButton* M2 = MakeLocBtn(TEXT("3. 稀疏事件排程"), TEXT("3. SparseEvents"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		M2->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCalendarModeSparseClicked);
		UButton* M3 = MakeLocBtn(TEXT("4. 自定义日期序列"), TEXT("4. CustomSequence"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		M3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCalendarModeCustomSeqClicked);
		FillBtnRow(ModeRow, { M0, M1, M2, M3 }, 3.0f);

		AddLocSlider(V, TEXT("固定月天数 FixedDaysCount (1~31)"), TEXT("FixedDaysCount (Days / Month 1~31)"), FixedDaysCountSlider, FixedDaysCountValueText, 1.0f, 31.0f, 28.0f);
		AddLocCheck(V, TEXT("非事件城镇日启用随机天气"), TEXT("Randomize Town Weather on Non-Event Days"), RandomizeTownWeatherCheck, true);
		FixedDaysCountSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnFixedDaysCountSliderChanged);
		FixedDaysCountSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnFixedDaysCountCaptureEnd);
		RandomizeTownWeatherCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRandomizeTownWeatherCheckChanged);

		AddLocHeader(V, TEXT("关键日期边界跳转与隔日推进"), TEXT("Date Boundary Jumps & AdvanceDay"));
		UHorizontalBox* DateRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(DateRow);
		UButton* D1 = MakeLocBtn(TEXT("2026-03-01 春季首日"), TEXT("2026-03-01 Spring"), FLinearColor(0.18f, 0.34f, 0.42f, 1.0f));
		D1->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpDateSpring2026Clicked);
		UButton* D2 = MakeLocBtn(TEXT("2028-02-28 闰年前夕"), TEXT("2028-02-28 Leap Eve"), FLinearColor(0.22f, 0.42f, 0.34f, 1.0f));
		D2->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpDateLeapEve2028Clicked);
		UButton* D3 = MakeLocBtn(TEXT("2028-02-29 闰日当天"), TEXT("2028-02-29 Leap Day"), FLinearColor(0.28f, 0.48f, 0.32f, 1.0f));
		D3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpDateLeapDay2028Clicked);
		UButton* D4 = MakeLocBtn(TEXT("2026-02-28 平年2月尾"), TEXT("2026-02-28 NonLeap"), FLinearColor(0.38f, 0.32f, 0.20f, 1.0f));
		D4->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpDateNonLeapEve2026Clicked);
		UButton* D5 = MakeLocBtn(TEXT("2026-12-31 跨年边界"), TEXT("2026-12-31 YearEnd"), FLinearColor(0.42f, 0.24f, 0.36f, 1.0f));
		D5->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnJumpDateYearEnd2026Clicked);
		UButton* DAdv = MakeLocBtn(TEXT(">> 推进至下一日 [N]"), TEXT(">> Next Day [N]"), FLinearColor(0.15f, 0.55f, 0.32f, 1.0f));
		DAdv->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnAdvanceNextDayClicked);
		UButton* DSeed = MakeLocBtn(TEXT("刷新随机排程种子"), TEXT("Reseed Schedule"), FLinearColor(0.32f, 0.28f, 0.48f, 1.0f));
		DSeed->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnReseedScheduleClicked);
		FillBtnRow(DateRow, { D1, D2, D3, D4, D5, DAdv, DSeed }, 2.0f);

		GeneratedSchedulePreviewText = UDSCCenterUI::MakeText(WidgetTree, TEXT("本月排程预览: 载入中..."), 15, FLinearColor(0.75f, 0.9f, 1.0f, 1.0f));
		V->AddChildToVerticalBox(GeneratedSchedulePreviewText);
	}

	// --- TAB 2: Climate Probability & Markov Engine ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("三源气候数据源与评估粒度"), TEXT("3-Mode Climate Source & Granularity"));
		ActiveClimateSourceSummaryText = UDSCCenterUI::MakeText(WidgetTree, TEXT("气候源摘要: 载入中..."), 15, FLinearColor(0.8f, 0.95f, 1.0f, 1.0f));
		V->AddChildToVerticalBox(ActiveClimateSourceSummaryText);

		UHorizontalBox* SrcRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(SrcRow);
		UButton* S_CSV = MakeLocBtn(TEXT("模式A: CSV数据表"), TEXT("Mode A: CSV Table"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		S_CSV->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClimateSourceCSVClicked);
		UButton* S_JSON = MakeLocBtn(TEXT("模式B: 外部JSON"), TEXT("Mode B: JSON Reload"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		S_JSON->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClimateSourceJsonClicked);
		UButton* S_Bake = MakeLocBtn(TEXT("模式C: 365天烘焙"), TEXT("Mode C: Baked 365d"), FLinearColor(0.16f, 0.38f, 0.52f, 1.0f));
		S_Bake->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClimateSourceBakedClicked);
		UButton* S_Recomp = MakeLocBtn(TEXT("重烘焙 365天数组"), TEXT("Rebake 365d"), FLinearColor(0.32f, 0.42f, 0.20f, 1.0f));
		S_Recomp->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRecompileBakedDataClicked);
		UButton* G_D = MakeLocBtn(TEXT("粒度: Daily (1/日)"), TEXT("Gran: Daily (1/d)"), FLinearColor(0.24f, 0.28f, 0.46f, 1.0f));
		G_D->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnGranularityDailyClicked);
		UButton* G_P = MakeLocBtn(TEXT("粒度: Period (4/日)"), TEXT("Gran: Period (4/d)"), FLinearColor(0.24f, 0.28f, 0.46f, 1.0f));
		G_P->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnGranularityPeriodClicked);
		UButton* G_H = MakeLocBtn(TEXT("粒度: Hourly (24/日)"), TEXT("Gran: Hourly (24/d)"), FLinearColor(0.24f, 0.28f, 0.46f, 1.0f));
		G_H->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnGranularityHourlyClicked);
		FillBtnRow(SrcRow, { S_CSV, S_JSON, S_Bake, S_Recomp, G_D, G_P, G_H }, 2.0f);

		AddLocHeader(V, TEXT("马尔可夫天气连续性与太阳地理仿真"), TEXT("Markov Weather Continuity & Solar Simulation"));
		AddLocCheck(V, TEXT("启用马尔可夫连续性状态机"), TEXT("Enable Markov Weather Continuity"), ContinuityEnabledCheck, true);
		AddLocCheck(V, TEXT("晴与雨雪切换强制经过多云/雾过渡桥"), TEXT("Require Cloud/Fog Bridge for Clear <-> Precip"), RequireCloudBridgeCheck, true);
		AddLocSlider(V, TEXT("晴天最短持续槽数 DryMinSlots"), TEXT("DryMinSlots (Min Clear Streak)"), DryMinSlotsSlider, DryMinSlotsValueText, 1.0f, 12.0f, 3.0f);
		AddLocSlider(V, TEXT("降水最短持续槽数 PrecipMinSlots"), TEXT("PrecipitationMinSlots (Min Wet Streak)"), PrecipMinSlotsSlider, PrecipMinSlotsValueText, 1.0f, 12.0f, 2.0f);
		AddLocSlider(V, TEXT("持续衰减软上限槽数 SoftMaxSlots"), TEXT("SoftMaxSlots (Persistence Decay Limit)"), SoftMaxSlotsSlider, SoftMaxSlotsValueText, 1.0f, 24.0f, 8.0f);
		AddLocSlider(V, TEXT("保持当前天气权重倍率 StayWeight"), TEXT("StayWeightMultiplier"), StayWeightSlider, StayWeightValueText, 1.0f, 5.0f, 2.2f);
		AddLocSlider(V, TEXT("雨雪跨族突变惩罚系数 AbruptChance"), TEXT("AbruptChangeChance (Rain <-> Snow)"), AbruptChanceSlider, AbruptChanceValueText, 0.0f, 1.0f, 0.12f);
		AddLocSlider(V, TEXT("过渡桥多云增益倍率 CloudBridge"), TEXT("CloudBridgeWeightMultiplier"), CloudBridgeWeightSlider, CloudBridgeWeightValueText, 1.0f, 4.0f, 1.65f);
		AddLocSlider(V, TEXT("地理纬度 Latitude (-90~90)"), TEXT("Solar Latitude (-90~90)"), SolarLatitudeSlider, SolarLatitudeValueText, -90.0f, 90.0f, 35.0f);
		AddLocSlider(V, TEXT("地理经度 Longitude (-180~180)"), TEXT("Solar Longitude (-180~180)"), SolarLongitudeSlider, SolarLongitudeValueText, -180.0f, 180.0f, 120.0f);
		AddLocSlider(V, TEXT("UTC 时区 TimeZone (-12~14)"), TEXT("Solar TimeZone (UTC -12~14)"), SolarTimeZoneSlider, SolarTimeZoneValueText, -12.0f, 14.0f, 8.0f);
		AddLocCheck(V, TEXT("应用夏令时 (DST)"), TEXT("Apply Daylight Saving Time (DST)"), SolarDSTCheck, false);

		ContinuityEnabledCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnContinuityEnabledCheckChanged);
		RequireCloudBridgeCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRequireCloudBridgeCheckChanged);
		DryMinSlotsSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnDryMinSlotsSliderChanged);
		PrecipMinSlotsSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnPrecipMinSlotsSliderChanged);
		SoftMaxSlotsSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSoftMaxSlotsSliderChanged);
		StayWeightSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnStayWeightSliderChanged);
		AbruptChanceSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnAbruptChanceSliderChanged);
		CloudBridgeWeightSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCloudBridgeWeightSliderChanged);
		SolarLatitudeSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSolarLatitudeSliderChanged);
		SolarLongitudeSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSolarLongitudeSliderChanged);
		SolarTimeZoneSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSolarTimeZoneSliderChanged);
		for (USlider* Sld : { DryMinSlotsSlider.Get(), PrecipMinSlotsSlider.Get(), SoftMaxSlotsSlider.Get(),
			StayWeightSlider.Get(), AbruptChanceSlider.Get(), CloudBridgeWeightSlider.Get(),
			SolarLatitudeSlider.Get(), SolarLongitudeSlider.Get(), SolarTimeZoneSlider.Get() })
		{
			Sld->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnContinuitySolarCaptureEnd);
		}
		SolarDSTCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSolarDSTCheckChanged);

		UHorizontalBox* AuditRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(AuditRow);
		UButton* B_Reeval = MakeLocBtn(TEXT("重采样当前时段天气"), TEXT("Resample Current Slot"), FLinearColor(0.18f, 0.42f, 0.48f, 1.0f));
		B_Reeval->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnReevaluateCurrentSlotClicked);
		UButton* B_Markov = MakeLocBtn(TEXT("执行 100步马尔可夫审计"), TEXT("Run 100-Step Markov Audit"), FLinearColor(0.22f, 0.52f, 0.34f, 1.0f));
		B_Markov->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRun100RollMarkovAuditClicked);
		FillBtnRow(AuditRow, { B_Reeval, B_Markov }, 4.0f);

		MarkovAuditReportText = UDSCCenterUI::MakeText(WidgetTree, TEXT("点击 [执行 100步马尔可夫审计] 进行评估。"), 15, FLinearColor(0.7f, 0.95f, 0.8f, 1.0f));
		V->AddChildToVerticalBox(MarkovAuditReportText);
	}

	// --- TAB 3: Weather Presets & Sky/Weather Visual Profile ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("9种天气调色板切换与过渡时长"), TEXT("Direct Weather Palette & TransitionSeconds"));
		AddLocSlider(V, TEXT("天气渐变过渡时长 (0~30秒)"), TEXT("TransitionSeconds (0~30s)"), TransitionSecondsSlider, TransitionSecondsValueText, 0.0f, 30.0f, 6.0f);
		TransitionSecondsSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTransitionSecondsSliderChanged);

		UHorizontalBox* WRow1 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UHorizontalBox* WRow2 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(WRow1);
		V->AddChildToVerticalBox(WRow2);

		UButton* W_Clear = MakeLocBtn(TEXT("晴空 (Clear)"), TEXT("Clear_Skies"), FLinearColor(0.15f, 0.42f, 0.58f, 1.0f));
		W_Clear->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherClearClicked);
		UButton* W_PCloud = MakeLocBtn(TEXT("少云 (Partly)"), TEXT("Partly_Cloudy"), FLinearColor(0.18f, 0.38f, 0.52f, 1.0f));
		W_PCloud->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherPartlyCloudyClicked);
		UButton* W_Cloud = MakeLocBtn(TEXT("多云 (Cloudy)"), TEXT("Cloudy"), FLinearColor(0.22f, 0.34f, 0.46f, 1.0f));
		W_Cloud->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherCloudyClicked);
		UButton* W_Over = MakeLocBtn(TEXT("阴天 (Overcast)"), TEXT("Overcast"), FLinearColor(0.26f, 0.30f, 0.38f, 1.0f));
		W_Over->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherOvercastClicked);
		UButton* W_Fog = MakeLocBtn(TEXT("浓雾 (Foggy)"), TEXT("Foggy"), FLinearColor(0.32f, 0.36f, 0.38f, 1.0f));
		W_Fog->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherFoggyClicked);
		FillBtnRow(WRow1, { W_Clear, W_PCloud, W_Cloud, W_Over, W_Fog }, 2.0f);

		UButton* W_RL = MakeLocBtn(TEXT("小雨 (LightRain)"), TEXT("Rain_Light"), FLinearColor(0.16f, 0.32f, 0.52f, 1.0f));
		W_RL->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherRainLightClicked);
		UButton* W_R = MakeLocBtn(TEXT("中雨 (Rain)"), TEXT("Rain"), FLinearColor(0.14f, 0.26f, 0.48f, 1.0f));
		W_R->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherRainClicked);
		UButton* W_TS = MakeLocBtn(TEXT("雷暴 (Storm)"), TEXT("Rain_Thunderstorm"), FLinearColor(0.36f, 0.18f, 0.48f, 1.0f));
		W_TS->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherThunderstormClicked);
		UButton* W_Snow = MakeLocBtn(TEXT("降雪 (Snow)"), TEXT("Snow"), FLinearColor(0.28f, 0.46f, 0.58f, 1.0f));
		W_Snow->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceWeatherSnowClicked);
		FillBtnRow(WRow2, { W_RL, W_R, W_TS, W_Snow }, 2.0f);

		AddLocHeader(V, TEXT("5种天空气象预设与 27项反射参数微调"), TEXT("Sky/Weather Profile Presets & Visual Tuning"));
		UHorizontalBox* PRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(PRow);
		UButton* P0 = MakeLocBtn(TEXT("预设: 晴朗清晨"), TEXT("Preset: ClearMorning"), FLinearColor(0.18f, 0.40f, 0.48f, 1.0f));
		P0->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnLoadPresetClearMorningClicked);
		UButton* P1 = MakeLocBtn(TEXT("预设: 阴云正午"), TEXT("Preset: OvercastNoon"), FLinearColor(0.24f, 0.34f, 0.44f, 1.0f));
		P1->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnLoadPresetOvercastNoonClicked);
		UButton* P2 = MakeLocBtn(TEXT("预设: 暴雨黄昏"), TEXT("Preset: StormDusk"), FLinearColor(0.38f, 0.22f, 0.44f, 1.0f));
		P2->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnLoadPresetStormDuskClicked);
		UButton* P3 = MakeLocBtn(TEXT("预设: 晴朗寒夜"), TEXT("Preset: ClearNight"), FLinearColor(0.14f, 0.22f, 0.42f, 1.0f));
		P3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnLoadPresetClearNightClicked);
		UButton* P4 = MakeLocBtn(TEXT("预设: 飞雪夜空"), TEXT("Preset: SnowNight"), FLinearColor(0.24f, 0.42f, 0.56f, 1.0f));
		P4->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnLoadPresetSnowNightClicked);
		FillBtnRow(PRow, { P0, P1, P2, P3, P4 }, 2.0f);

		AddLocCheck(V, TEXT("总视觉开关 bVisualsActive (关闭时强制晴空/无雾/无雨雪)"), TEXT("Master Visuals Active (bVisualsActive)"), VisualsActiveCheck, true);
		AddLocCheck(V, TEXT("真实天文太阳轨迹 (SimulateRealSun)"), TEXT("Simulate Real Astronomical Sun"), RealSunCheck, false);
		AddLocCheck(V, TEXT("真实天文月亮轨迹 (SimulateRealMoon)"), TEXT("Simulate Real Astronomical Moon"), RealMoonCheck, false);
		AddLocCheck(V, TEXT("真实星空星历 (SimulateRealStars)"), TEXT("Simulate Real Star Catalog"), RealStarsCheck, false);
		AddLocSlider(V, TEXT("云量覆盖 CloudCoverage (0~6)"), TEXT("Clouds.CloudCoverage (0~6)"), CloudCoverageSlider, CloudCoverageValueText, 0.0f, 6.0f, 1.1f);
		AddLocSlider(V, TEXT("云层移动速度 CloudSpeed (0~5)"), TEXT("Clouds.CloudSpeed (0~5)"), CloudSpeedProfileSlider, CloudSpeedProfileValueText, 0.0f, 5.0f, 0.25f);
		AddLocSlider(V, TEXT("云层高度缩放 LayerHeight (0.1~3)"), TEXT("Clouds.LayerHeightScale (0.1~3)"), LayerHeightScaleSlider, LayerHeightScaleValueText, 0.1f, 3.0f, 1.0f);
		AddLocSlider(V, TEXT("卷云丝不透明度 WispsOpacity (0~2)"), TEXT("Clouds.WispsOpacityScale (0~2)"), WispsOpacitySlider, WispsOpacityValueText, 0.0f, 2.0f, 1.0f);
		AddLocSlider(V, TEXT("月亮尺寸缩放 MoonScale (0.1~3)"), TEXT("Celestial.MoonScale (0.1~3)"), MoonScaleSlider, MoonScaleValueText, 0.1f, 3.0f, 1.0f);
		AddLocSlider(V, TEXT("星光强度 StarsIntensity (0~5)"), TEXT("Celestial.StarsIntensity (0~5)"), StarsIntensitySlider, StarsIntensityValueText, 0.0f, 5.0f, 1.0f);
		AddLocSlider(V, TEXT("极光强度 AuroraIntensity (0~2)"), TEXT("Celestial.AuroraIntensity (0~2)"), AuroraIntensitySlider, AuroraIntensityValueText, 0.0f, 2.0f, 0.15f);
		AddLocSlider(V, TEXT("体积雾消光 FogExtinction (0~8)"), TEXT("Fog.VolumetricFogExtinction (0~8)"), FogExtinctionSlider, FogExtinctionValueText, 0.0f, 8.0f, 1.0f);
		AddLocSlider(V, TEXT("暮光吸收缩放 AbsorptionScale (0~3)"), TEXT("Atmosphere.AbsorptionScale (0~3)"), AbsorptionScaleSlider, AbsorptionScaleValueText, 0.0f, 3.0f, 1.0f);
		AddLocSlider(V, TEXT("最大地表沙尘覆盖 MaxDust (0~1)"), TEXT("Surface.MaxDustCoverage (0~1)"), MaxDustCoverageSlider, MaxDustCoverageValueText, 0.0f, 1.0f, 0.0f);
		AddLocSlider(V, TEXT("风力强度 WindIntensity (0~2)"), TEXT("Surface.WindIntensity (0~2)"), WindIntensitySlider, WindIntensityValueText, 0.0f, 2.0f, 0.25f);
		AddLocSlider(V, TEXT("最大地表积雪覆盖 MaxSnow (0~1)"), TEXT("Surface.MaxSnowCoverage (0~1)"), MaxSnowCoverageSlider, MaxSnowCoverageValueText, 0.0f, 1.0f, 0.0f);
		AddLocSlider(V, TEXT("最大地表湿润度 MaxWetness (0~1)"), TEXT("Surface.MaxMaterialWetness (0~1)"), MaxMaterialWetnessSlider, MaxMaterialWetnessValueText, 0.0f, 1.0f, 1.0f);
		AddLocSlider(V, TEXT("雷电闪光强度缩放 LightningScale (0~1)"), TEXT("Surface.LightningFlashScale (0~1)"), LightningFlashScaleSlider, LightningFlashScaleValueText, 0.0f, 1.0f, 1.0f);

		VisualsActiveCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnVisualsActiveCheckChanged);
		RealSunCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRealSunCheckChanged);
		RealMoonCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRealMoonCheckChanged);
		RealStarsCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRealStarsCheckChanged);
		for (USlider* Sld : { CloudCoverageSlider.Get(), CloudSpeedProfileSlider.Get(), LayerHeightScaleSlider.Get(), WispsOpacitySlider.Get(),
			MoonScaleSlider.Get(), StarsIntensitySlider.Get(), AuroraIntensitySlider.Get(), FogExtinctionSlider.Get(), MaxDustCoverageSlider.Get(),
			WindIntensitySlider.Get(), AbsorptionScaleSlider.Get(), MaxSnowCoverageSlider.Get(), MaxMaterialWetnessSlider.Get(), LightningFlashScaleSlider.Get() })
		{
			Sld->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnProfileSliderChanged);
			Sld->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSkyProfileCaptureEnd);
		}

		UHorizontalBox* LightRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(LightRow);
		UButton* B_SkyDrv = MakeLocBtn(TEXT("切换天空驱动 (UDS/C++)"), TEXT("Toggle Sky Driver (UDS/C++)"), FLinearColor(0.16f, 0.44f, 0.56f, 1.0f));
		B_SkyDrv->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnToggleSkyDriverModeClicked);
		UButton* B_Dis = MakeLocBtn(TEXT("接管并抑制冲突原生光源"), TEXT("Suppress Conflicting Lights"), FLinearColor(0.45f, 0.24f, 0.16f, 1.0f));
		B_Dis->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnDisableConflictingLightsClicked);
		UButton* B_Res = MakeLocBtn(TEXT("恢复场景原生冲突光源"), TEXT("Restore Conflicting Lights"), FLinearColor(0.18f, 0.45f, 0.32f, 1.0f));
		B_Res->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRestoreConflictingLightsClicked);
		UButton* B_Aud = MakeLocBtn(TEXT("审计反射绑定属性"), TEXT("Audit Reflection Bindings"), FLinearColor(0.24f, 0.36f, 0.54f, 1.0f));
		B_Aud->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRun26FieldBindingAuditClicked);
		FillBtnRow(LightRow, { B_SkyDrv, B_Dis, B_Res, B_Aud }, 3.0f);

		BindingAuditReportText = UDSCCenterUI::MakeText(WidgetTree, TEXT("点击 [审计反射绑定属性] 检查 27 项反射字段绑定。"), 15, FLinearColor(0.75f, 0.92f, 1.0f, 1.0f));
		V->AddChildToVerticalBox(BindingAuditReportText);
	}

	// --- TAB 4: Local Sensor, Shelter & User Scalability ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("玩家局部天气传感器与模拟注入"), TEXT("Local Weather Sensor & Mock Injection"));
		LiveSensorReadoutText = UDSCCenterUI::MakeText(WidgetTree, TEXT("局部传感器读数: 载入中..."), 15, FLinearColor(0.65f, 0.98f, 0.82f, 1.0f));
		V->AddChildToVerticalBox(LiveSensorReadoutText);

		AddLocSlider(V, TEXT("采样节流间隔 Throttle (0.0~2.0秒)"), TEXT("SampleThrottleInterval (0.0~2.0s)"), SensorThrottleSlider, SensorThrottleValueText, 0.0f, 2.0f, 0.25f);
		AddLocCheck(V, TEXT("启用传感器模拟覆写 (MockMode)"), TEXT("Enable Sensor Mock Override (MockMode)"), MockSensorModeCheck, false);
		AddLocSlider(V, TEXT("模拟有效温度 (-25~45C)"), TEXT("Mock EffectiveTemperature (-25~45C)"), MockTempSlider, MockTempValueText, -25.0f, 45.0f, 20.0f);
		AddLocSlider(V, TEXT("模拟表面湿润度 Wetness (0~1)"), TEXT("Mock Wetness (0~1)"), MockWetnessSlider, MockWetnessValueText, 0.0f, 1.0f, 0.0f);
		AddLocSlider(V, TEXT("模拟直击淋雨 DirectRainHit (0~1)"), TEXT("Mock DirectRainHit (0~1)"), MockRainHitSlider, MockRainHitValueText, 0.0f, 1.0f, 0.0f);
		AddLocSlider(V, TEXT("模拟受风强度 WindExposure (0~2)"), TEXT("Mock WindExposure (0~2)"), MockWindSlider, MockWindValueText, 0.0f, 2.0f, 0.2f);
		AddLocSlider(V, TEXT("模拟室内遮挡 InteriorAlpha (0=露天, 1=室内)"), TEXT("Mock InteriorAlpha (0=Outdoor, 1=Indoor)"), MockInteriorAlphaSlider, MockInteriorAlphaValueText, 0.0f, 1.0f, 0.0f);

		SensorThrottleSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnSensorThrottleSliderChanged);
		MockSensorModeCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnMockSensorModeCheckChanged);
		for (USlider* Sld : { MockTempSlider.Get(), MockWetnessSlider.Get(), MockRainHitSlider.Get(), MockWindSlider.Get(), MockInteriorAlphaSlider.Get() })
		{
			Sld->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnMockSensorSliderChanged);
		}

		AddLocHeader(V, TEXT("镜头寒霜与热浪屏幕反馈"), TEXT("Screen Frost & Heat Thermal Feedback"));
		AddLocSlider(V, TEXT("屏幕结霜强度 FrostAlpha (0~1)"), TEXT("FrostAlpha (Screen Frost 0~1)"), FrostAlphaSlider, FrostAlphaValueText, 0.0f, 1.0f, 0.0f);
		AddLocSlider(V, TEXT("屏幕热浪扭曲 HeatAlpha (0~1)"), TEXT("HeatDistortionAlpha (Heat 0~1)"), HeatAlphaSlider, HeatAlphaValueText, 0.0f, 1.0f, 0.0f);
		FrostAlphaSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnFrostAlphaSliderChanged);
		HeatAlphaSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnHeatAlphaSliderChanged);

		UHorizontalBox* SActRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(SActRow);
		UButton* B_FUpd = MakeLocBtn(TEXT("强制刷新传感器"), TEXT("Force Sample"), FLinearColor(0.18f, 0.42f, 0.48f, 1.0f));
		B_FUpd->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceSensorSampleUpdateClicked);
		UButton* B_ColdStorm = MakeLocBtn(TEXT("暴雨寒潮对比(Z5)"), TEXT("Cold Storm (Z5)"), FLinearColor(0.16f, 0.34f, 0.58f, 1.0f));
		B_ColdStorm->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnForceColdRainStormContrastClicked);
		UButton* B_Brazier = MakeLocBtn(TEXT("重新点燃露天火盆"), TEXT("Relight Brazier"), FLinearColor(0.54f, 0.28f, 0.14f, 1.0f));
		B_Brazier->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRelightOutdoorBrazierClicked);
		UButton* B_ClrTh = MakeLocBtn(TEXT("清除冷热反馈"), TEXT("Clear Thermal"), FLinearColor(0.38f, 0.26f, 0.22f, 1.0f));
		B_ClrTh->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnClearThermalFeedbackClicked);
		UButton* B_Strike = MakeLocBtn(TEXT("触发玩家附近雷击"), TEXT("Trigger Lightning"), FLinearColor(0.45f, 0.32f, 0.14f, 1.0f));
		B_Strike->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTriggerLightningNearPlayerClicked);
		FillBtnRow(SActRow, { B_FUpd, B_ColdStorm, B_Brazier, B_ClrTh, B_Strike }, 3.0f);

		AddLocHeader(V, TEXT("用户画质分级与光敏无障碍设置"), TEXT("User Scalability & Photosensitive Accessibility"));
		ScalabilitySummaryText = UDSCCenterUI::MakeText(WidgetTree, TEXT("画质预设: 载入中..."), 15, FLinearColor(1.0f, 0.9f, 0.45f, 1.0f));
		V->AddChildToVerticalBox(ScalabilitySummaryText);

		UHorizontalBox* QRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(QRow);
		UButton* QL = MakeLocBtn(TEXT("低 (Low)"), TEXT("Low"), FLinearColor(0.20f, 0.28f, 0.38f, 1.0f));
		QL->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnScalabilityLowClicked);
		UButton* QM = MakeLocBtn(TEXT("中 (Medium)"), TEXT("Medium"), FLinearColor(0.20f, 0.34f, 0.46f, 1.0f));
		QM->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnScalabilityMediumClicked);
		UButton* QH = MakeLocBtn(TEXT("高 (High)"), TEXT("High"), FLinearColor(0.20f, 0.40f, 0.56f, 1.0f));
		QH->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnScalabilityHighClicked);
		UButton* QE = MakeLocBtn(TEXT("史诗 (Epic)"), TEXT("Epic"), FLinearColor(0.24f, 0.48f, 0.68f, 1.0f));
		QE->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnScalabilityEpicClicked);
		UButton* QCol = MakeLocBtn(TEXT("切换碰撞精度"), TEXT("Cycle Collision"), FLinearColor(0.32f, 0.28f, 0.48f, 1.0f));
		QCol->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCycleCollisionQualityClicked);
		FillBtnRow(QRow, { QL, QM, QH, QE, QCol }, 2.0f);

		AddLocSlider(V, TEXT("粒子密度缩放 ParticleDensity (0~1)"), TEXT("ParticleDensityScale (0~1)"), ParticleDensityScaleSlider, ParticleDensityScaleValueText, 0.0f, 1.0f, 1.0f);
		AddLocCheck(V, TEXT("启用体积雾渲染 (VolumetricFog)"), TEXT("Enable Volumetric Fog"), VolumetricFogCheck, true);
		AddLocSlider(V, TEXT("体积雾强度缩放 FogIntensity (0~2)"), TEXT("VolumetricFogIntensity (0~2)"), VolumetricFogIntensitySlider, VolumetricFogIntensityValueText, 0.0f, 2.0f, 1.0f);
		AddLocSlider(V, TEXT("云层动画速度缩放 CloudSpeed (0~2)"), TEXT("CloudAnimationSpeedScale (0~2)"), CloudSpeedScaleSlider, CloudSpeedScaleValueText, 0.0f, 2.0f, 1.0f);
		AddLocCheck(V, TEXT("光敏无障碍保护 (强光闪屏钳制 <= 0.10)"), TEXT("Reduce Lightning Flashes (Clamp <= 0.10)"), ReduceLightningFlashesCheck, false);
		AddLocSlider(V, TEXT("雷暴震屏强度缩放 ScreenShake (0~2)"), TEXT("ScreenShakeScale (0~2)"), ScreenShakeScaleSlider, ScreenShakeScaleValueText, 0.0f, 2.0f, 1.0f);
		AddLocCheck(V, TEXT("启用地表材质湿润/积雪效果"), TEXT("Enable Material Weather Effects"), MaterialWeatherCheck, true);
		AddLocSlider(V, TEXT("地表湿润缩放 MaterialWetness (0~2)"), TEXT("MaterialWetnessScale (0~2)"), MaterialWetnessScaleSlider, MaterialWetnessScaleValueText, 0.0f, 2.0f, 1.0f);
		AddLocCheck(V, TEXT("启用温度屏幕视觉反馈 (寒霜/热浪)"), TEXT("Enable Temperature Screen Visuals"), TemperatureVisualsCheck, true);

		ParticleDensityScaleSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnParticleDensityScaleSliderChanged);
		ParticleDensityScaleSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd);
		VolumetricFogCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnVolumetricFogCheckChanged);
		VolumetricFogIntensitySlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnVolumetricFogIntensitySliderChanged);
		VolumetricFogIntensitySlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd);
		CloudSpeedScaleSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCloudSpeedScaleSliderChanged);
		CloudSpeedScaleSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd);
		ReduceLightningFlashesCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnReduceLightningFlashesCheckChanged);
		ScreenShakeScaleSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnScreenShakeScaleSliderChanged);
		ScreenShakeScaleSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd);
		MaterialWeatherCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnMaterialWeatherCheckChanged);
		MaterialWetnessScaleSlider->OnValueChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnMaterialWetnessScaleSliderChanged);
		MaterialWetnessScaleSlider->OnMouseCaptureEnd.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd);
		TemperatureVisualsCheck->OnCheckStateChanged.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnTemperatureVisualsCheckChanged);
	}

	// --- TAB 5: Save/Load, Mid-Transition & QA Stress Suites ---
	{
		UVerticalBox* V = MakeTabScrollVBox();
		AddLocHeader(V, TEXT("无损存档/读档与半途天气过渡快照恢复"), TEXT("Save/Load & Mid-Transition Snapshot Recovery"));
		SaveSlotStatusText = UDSCCenterUI::MakeText(WidgetTree, TEXT("存档槽位：空"), 15, FLinearColor(0.8f, 0.95f, 1.0f, 1.0f));
		V->AddChildToVerticalBox(SaveSlotStatusText);

		UHorizontalBox* SaveRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(SaveRow);
		UButton* B_Cap = MakeLocBtn(TEXT("1. 捕获完整状态快照"), TEXT("1. Capture SaveState"), FLinearColor(0.16f, 0.45f, 0.34f, 1.0f));
		B_Cap->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnCaptureSaveSlotClicked);
		UButton* B_Mut = MakeLocBtn(TEXT("2. 篡改当前世界状态"), TEXT("2. Mutate World State"), FLinearColor(0.48f, 0.28f, 0.16f, 1.0f));
		B_Mut->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnMutateWorldStateClicked);
		UButton* B_Res = MakeLocBtn(TEXT("3. 恢复存档状态快照"), TEXT("3. Apply SaveState"), FLinearColor(0.18f, 0.38f, 0.56f, 1.0f));
		B_Res->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRestoreSaveSlotClicked);
		UButton* B_Mid = MakeLocBtn(TEXT("4. 注入并恢复50%过渡"), TEXT("4. Inject 50% Transition"), FLinearColor(0.36f, 0.24f, 0.52f, 1.0f));
		B_Mid->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnInjectMidTransitionSnapshotClicked);
		FillBtnRow(SaveRow, { B_Cap, B_Mut, B_Res, B_Mid }, 3.0f);

		AddLocHeader(V, TEXT("10项专业边界与对抗性 QA 压力验证套件"), TEXT("10 Adversarial QA Stress Suites"));
		UHorizontalBox* QARow1 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UHorizontalBox* QARow2 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		V->AddChildToVerticalBox(QARow1);
		V->AddChildToVerticalBox(QARow2);

		UButton* QA1 = MakeLocBtn(TEXT("QA-1: 闰年与跨年"), TEXT("QA-1: Leap/YearEnd"), FLinearColor(0.18f, 0.32f, 0.46f, 1.0f));
		QA1->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA1LeapYearClicked);
		UButton* QA2 = MakeLocBtn(TEXT("QA-2: 暂停引用计数"), TEXT("QA-2: Pause Tokens"), FLinearColor(0.18f, 0.32f, 0.46f, 1.0f));
		QA2->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA2PauseTokensClicked);
		UButton* QA3 = MakeLocBtn(TEXT("QA-3: 整点追赶截止"), TEXT("QA-3: Hour Catchup"), FLinearColor(0.18f, 0.32f, 0.46f, 1.0f));
		QA3->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA3HourCatchupDeadlineClicked);
		UButton* QA4 = MakeLocBtn(TEXT("QA-4: 马尔可夫过渡桥"), TEXT("QA-4: Markov Bridge"), FLinearColor(0.18f, 0.32f, 0.46f, 1.0f));
		QA4->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA4MarkovBridgeClicked);
		UButton* QA5 = MakeLocBtn(TEXT("QA-5: 三源与2/29回退"), TEXT("QA-5: 3-Mode/Feb29"), FLinearColor(0.18f, 0.32f, 0.46f, 1.0f));
		QA5->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA5ThreeModeClimateClicked);
		FillBtnRow(QARow1, { QA1, QA2, QA3, QA4, QA5 }, 2.0f);

		UButton* QA6 = MakeLocBtn(TEXT("QA-6: 光敏闪屏<=0.10"), TEXT("QA-6: Flash Clamp"), FLinearColor(0.22f, 0.30f, 0.48f, 1.0f));
		QA6->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA6PhotosensitiveClampClicked);
		UButton* QA7 = MakeLocBtn(TEXT("QA-7: 半途过渡恢复"), TEXT("QA-7: Mid-Trans Save"), FLinearColor(0.22f, 0.30f, 0.48f, 1.0f));
		QA7->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA7MidTransitionSaveClicked);
		UButton* QA8 = MakeLocBtn(TEXT("QA-8: 光源抑制与豁免"), TEXT("QA-8: Light Suppress"), FLinearColor(0.22f, 0.30f, 0.48f, 1.0f));
		QA8->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA8LightSuppressionClicked);
		UButton* QA9 = MakeLocBtn(TEXT("QA-9: 传感越界清洗"), TEXT("QA-9: Sensor Clamp"), FLinearColor(0.22f, 0.30f, 0.48f, 1.0f));
		QA9->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA9SensorSanitizationClicked);
		UButton* QA10 = MakeLocBtn(TEXT(">> QA-10: 一键全跑 <<"), TEXT(">> QA-10: Run All <<"), FLinearColor(0.14f, 0.56f, 0.34f, 1.0f));
		QA10->OnClicked.AddDynamic(this, &UUDSC_LevelControlCenterWidget::OnRunQA10AllSuitesClicked);
		FillBtnRow(QARow2, { QA6, QA7, QA8, QA9, QA10 }, 2.0f);

		UBorder* ConsoleBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		ConsoleBorder->SetBrushColor(FLinearColor(0.03f, 0.06f, 0.10f, 0.95f));
		ConsoleBorder->SetPadding(FMargin(12.0f, 8.0f));
		if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(ConsoleBorder))
		{
			S->SetPadding(FMargin(0.0f, 6.0f));
		}
		QAReportConsoleText = UDSCCenterUI::MakeText(WidgetTree, TEXT("就绪：可一键或分项执行 10 项专业 QA 压力测试套件。"), 15, FLinearColor(0.45f, 0.98f, 0.65f, 1.0f));
		ConsoleBorder->SetContent(QAReportConsoleText);
	}

	SetLocalizedStatusFeedback(
		TEXT("就绪。点击上方标签页或 [Z0~Z8] 快速跳转测试区。"),
		TEXT("Ready. Select a tab or click [Z0~Z8] to jump to a test zone."),
		FLinearColor(1.0f, 0.88f, 0.4f, 1.0f));
	ApplyLocalizedStaticTexts();
	SetActiveTab(0);
	RefreshControlCenterData();
	return Super::RebuildWidget();
}

void UUDSC_LevelControlCenterWidget::RegisterLocalizedText(UTextBlock* InTextWidget, const FString& InChinese, const FString& InEnglish)
{
	if (!InTextWidget) return;
	FLocalizedTextEntry Entry;
	Entry.TextWidget = InTextWidget;
	Entry.ChineseText = InChinese;
	Entry.EnglishText = InEnglish;
	LocalizedTextEntries.Add(MoveTemp(Entry));
}

UTextBlock* UUDSC_LevelControlCenterWidget::RegisterLocalizedButtonText(UButton* InButton, const FString& InChinese, const FString& InEnglish)
{
	if (!InButton) return nullptr;
	UTextBlock* LabelBlock = Cast<UTextBlock>(InButton->GetChildAt(0));
	RegisterLocalizedText(LabelBlock, InChinese, InEnglish);
	return LabelBlock;
}

void UUDSC_LevelControlCenterWidget::ApplyLocalizedStaticTexts()
{
	for (const FLocalizedTextEntry& Entry : LocalizedTextEntries)
	{
		if (UTextBlock* TextBlock = Entry.TextWidget.Get())
		{
			TextBlock->SetText(FText::FromString(bUseChinese ? Entry.ChineseText : Entry.EnglishText));
		}
	}
}

void UUDSC_LevelControlCenterWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) bUseChinese = PC->IsUsingChinese();
	ApplyLocalizedStaticTexts();
	RefreshControlCenterData();
}

FReply UUDSC_LevelControlCenterWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Tab)
	{
		OnCloseControlCenterClicked();
		return FReply::Handled();
	}
	if (Key == EKeys::C || Key == EKeys::K)
	{
		OnOpenForecastModalClicked();
		return FReply::Handled();
	}
	if (Key == EKeys::O || Key == EKeys::G)
	{
		OnOpenSettingsModalClicked();
		return FReply::Handled();
	}
	if (Key == EKeys::L)
	{
		OnToggleLanguageClicked();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UUDSC_LevelControlCenterWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	TelemetryRefreshTimer += InDeltaTime;
	if (TelemetryRefreshTimer >= 0.25f)
	{
		TelemetryRefreshTimer = 0.0f;
		RefreshControlCenterData();
	}
}

void UUDSC_LevelControlCenterWidget::SetActiveTab(int32 InTabIndex)
{
	CurrentTabIndex = FMath::Clamp(InTabIndex, 0, 5);
	if (ContentTabSwitcher) ContentTabSwitcher->SetActiveWidgetIndex(CurrentTabIndex);
	for (int32 i = 0; i < TabButtonBorders.Num(); ++i)
	{
		if (TabButtonBorders[i])
		{
			TabButtonBorders[i]->SetBrushColor(
				(i == CurrentTabIndex)
					? FLinearColor(0.25f, 0.85f, 1.0f, 1.0f)
					: FLinearColor(0.08f, 0.14f, 0.22f, 1.0f));
		}
	}
}

void UUDSC_LevelControlCenterWidget::RefreshLanguage(bool bInUseChinese)
{
	bUseChinese = bInUseChinese;
	ApplyLocalizedStaticTexts();
	if (bHasLocalizedStatusFeedback && StatusFeedbackText)
	{
		const FString& ActiveMsg = bUseChinese ? LastFeedbackChinese : LastFeedbackEnglish;
		LastFeedbackString = ActiveMsg;
		StatusFeedbackText->SetText(FText::FromString(FString::Printf(TEXT(">> %s"), *ActiveMsg)));
	}
	RefreshControlCenterData();
}

void UUDSC_LevelControlCenterWidget::SetLocalizedStatusFeedback(const FString& InChinese, const FString& InEnglish, const FLinearColor& InColor)
{
	LastFeedbackChinese = InChinese;
	LastFeedbackEnglish = InEnglish;
	bHasLocalizedStatusFeedback = true;
	const FString& ActiveMsg = bUseChinese ? LastFeedbackChinese : LastFeedbackEnglish;
	LastFeedbackString = ActiveMsg;
	if (StatusFeedbackText)
	{
		StatusFeedbackText->SetText(FText::FromString(FString::Printf(TEXT(">> %s"), *ActiveMsg)));
		StatusFeedbackText->SetColorAndOpacity(FSlateColor(InColor));
	}
}

void UUDSC_LevelControlCenterWidget::SetStatusFeedback(const FString& InMessage, const FLinearColor& InColor)
{
	bHasLocalizedStatusFeedback = false;
	LastFeedbackString = InMessage;
	if (StatusFeedbackText)
	{
		StatusFeedbackText->SetText(FText::FromString(FString::Printf(TEXT(">> %s"), *InMessage)));
		StatusFeedbackText->SetColorAndOpacity(FSlateColor(InColor));
	}
}

AUDSC_LevelPlayerController* UUDSC_LevelControlCenterWidget::ResolveLevelPC() const
{
	return Cast<AUDSC_LevelPlayerController>(GetOwningPlayer());
}

void UUDSC_LevelControlCenterWidget::RefreshControlCenterData()
{
	AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this);
	if (!LevelGS || !LevelGS->GetTimeWeatherComponent()) return;

	TGuardValue<bool> SuppressGuard(bSuppressProgrammaticCallbacks, true);

	UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent();
	const UUDSC_CalendarConfigAsset* CalCfg = TW->GetCalendarConfig() ? TW->GetCalendarConfig() : LevelGS->GetRuntimeCalendarConfig();
	const UUDSC_ClimateProfileAsset* ClimCfg = TW->GetClimateProfile() ? TW->GetClimateProfile() : LevelGS->GetRuntimeClimateProfile();
	UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this);

	const FUDSC_TimeWeatherState& St = TW->GetState();
	const FUDSC_CalendarDate Date = St.CurrentDate;
	const int32 TotalMinutes = FMath::Max(0, UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(St.TimeOfDay));
	const int32 HH = TotalMinutes / 60;
	const int32 MM = TotalMinutes % 60;
	const FString ClockStr = (HH >= 24)
		? (bUseChinese
			? FString::Printf(TEXT("%02d:%02d(次日%02d:%02d)"), HH, MM, HH % 24, MM)
			: FString::Printf(TEXT("%02d:%02d(+1d %02d:%02d)"), HH, MM, HH % 24, MM))
		: FString::Printf(TEXT("%02d:%02d"), HH, MM);

	auto FormatBoolText = [this](bool bVal) -> FString
	{
		return bUseChinese ? (bVal ? TEXT("是") : TEXT("否")) : (bVal ? TEXT("YES") : TEXT("NO"));
	};

	auto FormatWeatherFamily = [this](EUDSC_WeatherFamily Family) -> FString
	{
		switch (Family)
		{
		case EUDSC_WeatherFamily::Clear:  return PickLang(TEXT("晴朗"), TEXT("Clear"));
		case EUDSC_WeatherFamily::Cloudy: return PickLang(TEXT("多云"), TEXT("Cloudy"));
		case EUDSC_WeatherFamily::Fog:    return PickLang(TEXT("雾"), TEXT("Fog"));
		case EUDSC_WeatherFamily::Rain:   return PickLang(TEXT("雨"), TEXT("Rain"));
		case EUDSC_WeatherFamily::Snow:   return PickLang(TEXT("雪"), TEXT("Snow"));
		case EUDSC_WeatherFamily::Storm:  return PickLang(TEXT("雷暴"), TEXT("Storm"));
		case EUDSC_WeatherFamily::Dust:   return PickLang(TEXT("沙尘"), TEXT("Dust"));
		default:                          return PickLang(TEXT("自定义"), TEXT("Custom"));
		}
	};

	const FString SeasonStr = FUDSC_LevelFontUtils::LocalizeSeasonName(TW->GetSeasonId(), bUseChinese);
	const FString WeatherStr = FUDSC_LevelFontUtils::LocalizeWeatherPresetName(St.WeatherPresetId, bUseChinese);

	if (TelemetryLine1Text)
	{
		const FString Line1 = bUseChinese
			? FString::Printf(
				TEXT("[时间日历] %s (周%d/%s) | 时刻=%s | 窗口=%.0f~%.0f | %.1fx | 暂停=%s(%d) | 闭锁=%s"),
				*Date.ToDateString(),
				St.DayOfWeek,
				*SeasonStr,
				*ClockStr,
				St.ClockStartTime, St.ClockStopTime,
				St.TimeSpeed,
				*FormatBoolText(TW->IsClockPaused()),
				TW->GetActivePauseReasons().Num(),
				*FormatBoolText(St.bClockStopReached))
			: FString::Printf(
				TEXT("[Time] %s (D%d/%s) | %s | Win=%.0f~%.0f | %.1fx | Paused=%s(%d) | Latched=%s"),
				*Date.ToDateString(),
				St.DayOfWeek,
				*SeasonStr,
				*ClockStr,
				St.ClockStartTime, St.ClockStopTime,
				St.TimeSpeed,
				*FormatBoolText(TW->IsClockPaused()),
				TW->GetActivePauseReasons().Num(),
				*FormatBoolText(St.bClockStopReached));
		TelemetryLine1Text->SetText(FText::FromString(Line1));
	}

	if (TelemetryLine2Text)
	{
		const FString FamilyStr = FormatWeatherFamily(St.WeatherFamily);
		const FString Line2 = bUseChinese
			? FString::Printf(
				TEXT("[天气引擎] 天气=%s (%s) | 温度=%.1fC | 湿度=%.0f%% | 连槽=%d | 天空预设=%s | 整点/日切=%d/%d"),
				*WeatherStr,
				*FamilyStr,
				St.CurrentTemperatureCelsius,
				St.CurrentHumidityPercent,
				St.WeatherConsecutiveSlots,
				*LevelGS->ActiveSkyPresetName,
				LevelGS->HourChangedCount,
				LevelGS->DayAdvancedCount)
			: FString::Printf(
				TEXT("[Weather] %s (%s) | Temp=%.1fC | Hum=%.0f%% | Streak=%d | Profile=%s | Hr/Day=%d/%d"),
				*WeatherStr,
				*FamilyStr,
				St.CurrentTemperatureCelsius,
				St.CurrentHumidityPercent,
				St.WeatherConsecutiveSlots,
				*LevelGS->ActiveSkyPresetName,
				LevelGS->HourChangedCount,
				LevelGS->DayAdvancedCount);
		TelemetryLine2Text->SetText(FText::FromString(Line2));
	}

	float FrostAlphaVal = 0.0f;
	float HeatAlphaVal = 0.0f;
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			FrostAlphaVal = Char->ThermalFrostAlpha;
			HeatAlphaVal = Char->ThermalHeatAlpha;
		}
	}

	if (TelemetryLine3Text && Subsys)
	{
		const FString ModeStr = LevelGS->IsRealUDSCurrentlyActive()
			? PickLang(TEXT("真实 UDS/UDW"), TEXT("Real UDS/UDW"))
			: PickLang(TEXT("纯 C++ 天空反射靶"), TEXT("Pure-C++ Sky+Probe"));
		const FString NoneStr = PickLang(TEXT("无"), TEXT("None"));
		const FString Line3 = bUseChinese
			? FString::Printf(
				TEXT("[天空与传感] 驱动=%s | 天空=%s | 天气=%s | 寒霜=%.2f | 热浪=%.2f"),
				*ModeStr,
				Subsys->GetSkyActor() ? *Subsys->GetSkyActor()->GetName() : *NoneStr,
				Subsys->GetWeatherActor() ? *Subsys->GetWeatherActor()->GetName() : *NoneStr,
				FrostAlphaVal,
				HeatAlphaVal)
			: FString::Printf(
				TEXT("[Sky & Thermal] Driver=%s | Sky=%s | Weather=%s | Frost=%.2f | Heat=%.2f"),
				*ModeStr,
				Subsys->GetSkyActor() ? *Subsys->GetSkyActor()->GetName() : *NoneStr,
				Subsys->GetWeatherActor() ? *Subsys->GetWeatherActor()->GetName() : *NoneStr,
				FrostAlphaVal,
				HeatAlphaVal);
		TelemetryLine3Text->SetText(FText::FromString(Line3));
	}

	auto SyncSliderAndText = [](USlider* Sld, UTextBlock* Txt, float SliderVal, const FString& FormattedVal)
	{
		if (Sld && Sld->HasMouseCapture()) return;
		if (Sld) Sld->SetValue(SliderVal);
		if (Txt) Txt->SetText(FText::FromString(FormattedVal));
	};

	auto FormatHHMMClock = [](float HHMMVal) -> FString
	{
		const int32 Mins = FMath::Max(0, UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(HHMMVal));
		return FString::Printf(TEXT("%02d:%02d (%.0f)"), Mins / 60, Mins % 60, HHMMVal);
	};

	// Tab 0 Sync
	SyncSliderAndText(TimeOfDaySlider, TimeOfDayValueText, static_cast<float>(TotalMinutes), FString::Printf(TEXT("%s (%.0f)"), *ClockStr, St.TimeOfDay));
	SyncSliderAndText(ClockStartSlider, ClockStartValueText, static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(St.ClockStartTime)), FormatHHMMClock(St.ClockStartTime));
	SyncSliderAndText(ClockStopSlider, ClockStopValueText, static_cast<float>(UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(St.ClockStopTime)), FormatHHMMClock(St.ClockStopTime));
	SyncSliderAndText(FullDaySecondsSlider, FullDaySecondsValueText, St.FullDayRealSeconds, FString::Printf(TEXT("%.0fs"), St.FullDayRealSeconds));
	SyncSliderAndText(UpdateCadenceSlider, UpdateCadenceValueText, St.ClockUpdateGameMinutes, FString::Printf(TEXT("%.1fm"), St.ClockUpdateGameMinutes));
	SyncSliderAndText(TimeSpeedSlider, TimeSpeedValueText, St.TimeSpeed, FString::Printf(TEXT("%.1fx"), St.TimeSpeed));
	if (ClockAdvancementCheck) ClockAdvancementCheck->SetIsChecked(!TW->IsClockPaused() && !St.bClockStopReached);

	if (ActivePauseTokensText)
	{
		TArray<FString> Tokens;
		for (const FName& N : TW->GetActivePauseReasons()) Tokens.Add(N.ToString());
		const FString EmptyTok = PickLang(TEXT("无 (时钟正常推进中)"), TEXT("None (Clock Running)"));
		const FString TokLine = bUseChinese
			? FString::Printf(TEXT("当前生效暂停令牌 (%d): %s"), Tokens.Num(), Tokens.Num() > 0 ? *FString::Join(Tokens, TEXT(", ")) : *EmptyTok)
			: FString::Printf(TEXT("Active Pause Reason Tokens (%d): %s"), Tokens.Num(), Tokens.Num() > 0 ? *FString::Join(Tokens, TEXT(", ")) : *EmptyTok);
		ActivePauseTokensText->SetText(FText::FromString(TokLine));
	}

	// Tab 1 Sync
	if (CalCfg)
	{
		SyncSliderAndText(
			FixedDaysCountSlider,
			FixedDaysCountValueText,
			static_cast<float>(CalCfg->FixedDaysCount),
			bUseChinese ? FString::Printf(TEXT("%d 天"), CalCfg->FixedDaysCount) : FString::Printf(TEXT("%d Days"), CalCfg->FixedDaysCount));
		if (RandomizeTownWeatherCheck) RandomizeTownWeatherCheck->SetIsChecked(CalCfg->DefaultRandomDaysWithoutEvents > 0);
		if (ActiveCalendarModeSummaryText)
		{
			FString CalModeName;
			switch (CalCfg->CalendarMode)
			{
			case EUDSC_CalendarMode::ContinuousGregorian: CalModeName = PickLang(TEXT("公历与闰年 (ContinuousGregorian)"), TEXT("ContinuousGregorian")); break;
			case EUDSC_CalendarMode::FixedDaysPerMonth:   CalModeName = PickLang(TEXT("固定月长 (FixedDaysPerMonth)"), TEXT("FixedDaysPerMonth")); break;
			case EUDSC_CalendarMode::SparseEventDriven:   CalModeName = PickLang(TEXT("稀疏事件排程 (SparseEventDriven)"), TEXT("SparseEventDriven")); break;
			default:                                      CalModeName = PickLang(TEXT("自定义日期序列 (CustomDateSequence)"), TEXT("CustomDateSequence")); break;
			}
			const FString ModeSummary = bUseChinese
				? FString::Printf(TEXT("当前日历模式: %s | 本月天数(%d-%02d)=%d | 默认城镇随机日=%d"),
					*CalModeName, Date.Year, Date.Month, CalCfg->GetDaysInMonth(Date.Year, Date.Month), CalCfg->DefaultRandomDaysWithoutEvents)
				: FString::Printf(TEXT("CalendarMode=%s | DaysInMonth(%d-%02d)=%d | DefaultRandomDays=%d"),
					*CalModeName, Date.Year, Date.Month, CalCfg->GetDaysInMonth(Date.Year, Date.Month), CalCfg->DefaultRandomDaysWithoutEvents);
			ActiveCalendarModeSummaryText->SetText(FText::FromString(ModeSummary));
		}
		if (GeneratedSchedulePreviewText)
		{
			const TArray<FUDSC_CalendarDate> Sched = TW->GetMonthSchedule(Date.Year, Date.Month);
			TArray<FString> Items;
			const FString TownTag = PickLang(TEXT("城镇日"), TEXT("Town"));
			for (int32 i = 0; i < FMath::Min(8, Sched.Num()); ++i)
			{
				Items.Add(FString::Printf(TEXT("D%d:%s"),
					Sched[i].Day,
					!Sched[i].EventId.IsNone() ? *Sched[i].EventId.ToString() : *TownTag));
			}
			const FString SchedText = bUseChinese
				? FString::Printf(TEXT("本月生成排程 (%d 日): %s%s"), Sched.Num(), *FString::Join(Items, TEXT(" | ")), Sched.Num() > 8 ? TEXT(" ...") : TEXT(""))
				: FString::Printf(TEXT("Month Schedule (%d Generated Days): %s%s"), Sched.Num(), *FString::Join(Items, TEXT(" | ")), Sched.Num() > 8 ? TEXT(" ...") : TEXT(""));
			GeneratedSchedulePreviewText->SetText(FText::FromString(SchedText));
		}
	}

	// Tab 2 Sync
	if (ClimCfg)
	{
		const int32 SlotsPerDay = (ClimCfg->Granularity == EUDSC_WeatherGranularity::Daily)
			? 1
			: ((ClimCfg->Granularity == EUDSC_WeatherGranularity::Period) ? 4 : 24);
		if (ActiveClimateSourceSummaryText)
		{
			FString SrcName;
			switch (static_cast<int32>(ClimCfg->SourceType))
			{
			case 0:  SrcName = PickLang(TEXT("CSV 数据表"), TEXT("CSV DataTable")); break;
			case 1:  SrcName = PickLang(TEXT("外部 JSON"), TEXT("External JSON")); break;
			default: SrcName = PickLang(TEXT("365天烘焙资产"), TEXT("Baked 365d Asset")); break;
			}
			const FString GranName = (ClimCfg->Granularity == EUDSC_WeatherGranularity::Daily)
				? PickLang(TEXT("每日(1槽)"), TEXT("Daily (1/d)"))
				: ((ClimCfg->Granularity == EUDSC_WeatherGranularity::Period)
					? PickLang(TEXT("四时段(4槽)"), TEXT("Period (4/d)"))
					: PickLang(TEXT("逐小时(24槽)"), TEXT("Hourly (24/d)")));
			const int32 ActiveSlot = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(St.TimeOfDay, ClimCfg->Granularity);
			const FString ClimSummary = bUseChinese
				? FString::Printf(TEXT("数据源=%s (烘焙%d天) | 粒度=%s (%d 槽/日) | 当前激活槽位=%d"), *SrcName, ClimCfg->CompiledEntries.Num(), *GranName, SlotsPerDay, ActiveSlot)
				: FString::Printf(TEXT("Source=%s (Baked=%d days) | Granularity=%s (%d Slots/Day) | ActiveSlot=%d"), *SrcName, ClimCfg->CompiledEntries.Num(), *GranName, SlotsPerDay, ActiveSlot);
			ActiveClimateSourceSummaryText->SetText(FText::FromString(ClimSummary));
		}
		const FUDSC_WeatherContinuityRules& CR = ClimCfg->ContinuityRules;
		if (ContinuityEnabledCheck) ContinuityEnabledCheck->SetIsChecked(CR.bEnableWeatherContinuity);
		if (RequireCloudBridgeCheck) RequireCloudBridgeCheck->SetIsChecked(CR.bRequireCloudTransitionForPrecipitation);
		SyncSliderAndText(DryMinSlotsSlider, DryMinSlotsValueText, static_cast<float>(CR.DryMinSlots), FString::Printf(TEXT("%d"), CR.DryMinSlots));
		SyncSliderAndText(PrecipMinSlotsSlider, PrecipMinSlotsValueText, static_cast<float>(CR.PrecipitationMinSlots), FString::Printf(TEXT("%d"), CR.PrecipitationMinSlots));
		SyncSliderAndText(SoftMaxSlotsSlider, SoftMaxSlotsValueText, static_cast<float>(CR.SoftMaxSlots), FString::Printf(TEXT("%d"), CR.SoftMaxSlots));
		SyncSliderAndText(StayWeightSlider, StayWeightValueText, CR.StayWeightMultiplier, FString::Printf(TEXT("%.2f"), CR.StayWeightMultiplier));
		SyncSliderAndText(AbruptChanceSlider, AbruptChanceValueText, CR.AbruptChangeChance, FString::Printf(TEXT("%.2f"), CR.AbruptChangeChance));
		SyncSliderAndText(CloudBridgeWeightSlider, CloudBridgeWeightValueText, CR.CloudBridgeWeightMultiplier, FString::Printf(TEXT("%.2f"), CR.CloudBridgeWeightMultiplier));

		const FUDSC_SolarSimulationSettings& Sol = ClimCfg->Geography;
		SyncSliderAndText(SolarLatitudeSlider, SolarLatitudeValueText, Sol.Latitude, FString::Printf(TEXT("%.1f"), Sol.Latitude));
		SyncSliderAndText(SolarLongitudeSlider, SolarLongitudeValueText, Sol.Longitude, FString::Printf(TEXT("%.1f"), Sol.Longitude));
		SyncSliderAndText(SolarTimeZoneSlider, SolarTimeZoneValueText, Sol.TimeZone, FString::Printf(TEXT("UTC%+d"), FMath::RoundToInt(Sol.TimeZone)));
		if (SolarDSTCheck) SolarDSTCheck->SetIsChecked(Sol.bApplyDaylightSavingTime);
	}
	if (MarkovAuditReportText)
	{
		const FString MarkovStr = (bUseChinese && LevelGS->LastMarkovAuditReport == TEXT("Click [Run 100-Step Markov Audit] to evaluate."))
			? TEXT("点击 [执行 100步马尔可夫审计] 进行评估。")
			: LevelGS->LastMarkovAuditReport;
		MarkovAuditReportText->SetText(FText::FromString(MarkovStr));
	}

	// Tab 3 Sync
	if (const UUDSC_SkyWeatherProfile* Prof = TW->GetVisualProfile() ? TW->GetVisualProfile() : LevelGS->GetCustomMutableSkyProfile())
	{
		if (VisualsActiveCheck) VisualsActiveCheck->SetIsChecked(LevelGS->bCustomVisualsActive);
		if (ClimCfg)
		{
			if (RealSunCheck) RealSunCheck->SetIsChecked(ClimCfg->Geography.bSimulateRealSun);
			if (RealMoonCheck) RealMoonCheck->SetIsChecked(ClimCfg->Geography.bSimulateRealMoon);
			if (RealStarsCheck) RealStarsCheck->SetIsChecked(ClimCfg->Geography.bSimulateRealStars);
		}
		SyncSliderAndText(CloudCoverageSlider, CloudCoverageValueText, Prof->Clouds.CloudCoverage, FString::Printf(TEXT("%.2f"), Prof->Clouds.CloudCoverage));
		SyncSliderAndText(CloudSpeedProfileSlider, CloudSpeedProfileValueText, Prof->Clouds.CloudSpeed, FString::Printf(TEXT("%.2f"), Prof->Clouds.CloudSpeed));
		SyncSliderAndText(LayerHeightScaleSlider, LayerHeightScaleValueText, Prof->Clouds.LayerHeightScale, FString::Printf(TEXT("%.2f"), Prof->Clouds.LayerHeightScale));
		SyncSliderAndText(WispsOpacitySlider, WispsOpacityValueText, Prof->Clouds.WispsOpacityScale, FString::Printf(TEXT("%.2f"), Prof->Clouds.WispsOpacityScale));
		SyncSliderAndText(MoonScaleSlider, MoonScaleValueText, Prof->Celestial.MoonScale, FString::Printf(TEXT("%.2f"), Prof->Celestial.MoonScale));
		SyncSliderAndText(StarsIntensitySlider, StarsIntensityValueText, Prof->Celestial.StarsIntensity, FString::Printf(TEXT("%.2f"), Prof->Celestial.StarsIntensity));
		SyncSliderAndText(AuroraIntensitySlider, AuroraIntensityValueText, Prof->Celestial.AuroraIntensity, FString::Printf(TEXT("%.2f"), Prof->Celestial.AuroraIntensity));
		SyncSliderAndText(FogExtinctionSlider, FogExtinctionValueText, Prof->AtmosphereAndFog.VolumetricFogExtinction, FString::Printf(TEXT("%.2f"), Prof->AtmosphereAndFog.VolumetricFogExtinction));
		SyncSliderAndText(MaxDustCoverageSlider, MaxDustCoverageValueText, Prof->SurfaceAndWind.MaxMaterialDustCoverage, FString::Printf(TEXT("%.2f"), Prof->SurfaceAndWind.MaxMaterialDustCoverage));
		SyncSliderAndText(WindIntensitySlider, WindIntensityValueText, Prof->SurfaceAndWind.WindIntensity, FString::Printf(TEXT("%.2f"), Prof->SurfaceAndWind.WindIntensity));
		SyncSliderAndText(AbsorptionScaleSlider, AbsorptionScaleValueText, Prof->AtmosphereAndFog.AbsorptionScale, FString::Printf(TEXT("%.2f"), Prof->AtmosphereAndFog.AbsorptionScale));
		SyncSliderAndText(MaxSnowCoverageSlider, MaxSnowCoverageValueText, Prof->SurfaceAndWind.MaxMaterialSnowCoverage, FString::Printf(TEXT("%.2f"), Prof->SurfaceAndWind.MaxMaterialSnowCoverage));
		SyncSliderAndText(MaxMaterialWetnessSlider, MaxMaterialWetnessValueText, Prof->SurfaceAndWind.MaxMaterialWetness, FString::Printf(TEXT("%.2f"), Prof->SurfaceAndWind.MaxMaterialWetness));
		SyncSliderAndText(LightningFlashScaleSlider, LightningFlashScaleValueText, Prof->SurfaceAndWind.LightningFlashIntensityScale, FString::Printf(TEXT("%.2f"), Prof->SurfaceAndWind.LightningFlashIntensityScale));
	}
	if (BindingAuditReportText)
	{
		const FString BindStr = (bUseChinese && LevelGS->LastBindingAuditReport == TEXT("Click [Run 26-Field Binding Audit] to inspect reflection bindings."))
			? TEXT("点击 [审计反射绑定属性] 检查 27 项反射字段绑定。")
			: LevelGS->LastBindingAuditReport;
		BindingAuditReportText->SetText(FText::FromString(BindStr));
	}

	// Tab 4 Sync
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			if (UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent())
			{
				FUDSC_LocalWeatherSample S;
				Sensor->SampleLocalWeather(S, false);
				if (LiveSensorReadoutText)
				{
					const FString MockStateStr = bUseChinese
						? (Char->bMockSensorActive ? TEXT("开启") : TEXT("关闭"))
						: (Char->bMockSensorActive ? TEXT("ON") : TEXT("OFF"));
					const FString SensorLine = bUseChinese
						? FString::Printf(TEXT("局部传感器: 温度=%.1fC | 湿润=%.2f | 淋雨=%.2f | 受风=%.2f | 室内遮挡=%.2f | 模拟覆写=%s"),
							S.TemperatureCelsius, S.Wetness, S.DirectRainHit, S.WindExposure, S.InteriorAlpha, *MockStateStr)
						: FString::Printf(TEXT("Player Sensor: Temp=%.1fC | Wetness=%.2f | DirectRainHit=%.2f | Wind=%.2f | InteriorAlpha=%.2f | Mock=%s"),
							S.TemperatureCelsius, S.Wetness, S.DirectRainHit, S.WindExposure, S.InteriorAlpha, *MockStateStr);
					LiveSensorReadoutText->SetText(FText::FromString(SensorLine));
				}
				SyncSliderAndText(SensorThrottleSlider, SensorThrottleValueText, Sensor->SampleThrottleInterval, FString::Printf(TEXT("%.2fs"), Sensor->SampleThrottleInterval));
				if (MockSensorModeCheck) MockSensorModeCheck->SetIsChecked(Char->bMockSensorActive);
			}
			SyncSliderAndText(FrostAlphaSlider, FrostAlphaValueText, Char->ThermalFrostAlpha, FString::Printf(TEXT("%.2f"), Char->ThermalFrostAlpha));
			SyncSliderAndText(HeatAlphaSlider, HeatAlphaValueText, Char->ThermalHeatAlpha, FString::Printf(TEXT("%.2f"), Char->ThermalHeatAlpha));
		}
	}
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		if (ScalabilitySummaryText)
		{
			const EUDSC_WeatherQualityPreset Preset = US->DetectCurrentPreset();
			FString PresetStr;
			switch (Preset)
			{
			case EUDSC_WeatherQualityPreset::Low:    PresetStr = PickLang(TEXT("低 (Low)"), TEXT("Low")); break;
			case EUDSC_WeatherQualityPreset::Medium: PresetStr = PickLang(TEXT("中 (Medium)"), TEXT("Medium")); break;
			case EUDSC_WeatherQualityPreset::High:   PresetStr = PickLang(TEXT("高 (High)"), TEXT("High")); break;
			case EUDSC_WeatherQualityPreset::Epic:   PresetStr = PickLang(TEXT("史诗 (Epic)"), TEXT("Epic")); break;
			default:                                 PresetStr = PickLang(TEXT("自定义 (Custom)"), TEXT("Custom")); break;
			}
			const FString CollisionStr = (US->CollisionQuality <= 0)
				? PickLang(TEXT("关闭(0)"), TEXT("Off(0)"))
				: ((US->CollisionQuality == 1) ? PickLang(TEXT("基础(1)"), TEXT("Basic(1)")) : PickLang(TEXT("高精度(2)"), TEXT("High(2)")));
			const FString FlashStr = US->bReduceLightningFlashes
				? PickLang(TEXT("开启 (<=0.10)"), TEXT("ON (<=0.10)"))
				: PickLang(TEXT("关闭"), TEXT("OFF"));
			const FString ScaleSummary = bUseChinese
				? FString::Printf(TEXT("画质预设=%s | 粒子碰撞=%s | 光敏防闪=%s"), *PresetStr, *CollisionStr, *FlashStr)
				: FString::Printf(TEXT("Preset=%s | CollisionQuality=%s | PhotosensitiveClamp=%s"), *PresetStr, *CollisionStr, *FlashStr);
			ScalabilitySummaryText->SetText(FText::FromString(ScaleSummary));
		}
		SyncSliderAndText(ParticleDensityScaleSlider, ParticleDensityScaleValueText, US->ParticleDensityScale, FString::Printf(TEXT("%.2f"), US->ParticleDensityScale));
		if (VolumetricFogCheck) VolumetricFogCheck->SetIsChecked(US->bEnableVolumetricFog);
		SyncSliderAndText(VolumetricFogIntensitySlider, VolumetricFogIntensityValueText, US->VolumetricFogIntensity, FString::Printf(TEXT("%.2f"), US->VolumetricFogIntensity));
		SyncSliderAndText(CloudSpeedScaleSlider, CloudSpeedScaleValueText, US->CloudSpeedScale, FString::Printf(TEXT("%.2f"), US->CloudSpeedScale));
		if (ReduceLightningFlashesCheck) ReduceLightningFlashesCheck->SetIsChecked(US->bReduceLightningFlashes);
		SyncSliderAndText(ScreenShakeScaleSlider, ScreenShakeScaleValueText, US->ScreenShakeScale, FString::Printf(TEXT("%.2f"), US->ScreenShakeScale));
		if (MaterialWeatherCheck) MaterialWeatherCheck->SetIsChecked(US->bEnableMaterialWeatherEffects);
		SyncSliderAndText(MaterialWetnessScaleSlider, MaterialWetnessScaleValueText, US->MaterialWetnessIntensity, FString::Printf(TEXT("%.2f"), US->MaterialWetnessIntensity));
		if (TemperatureVisualsCheck) TemperatureVisualsCheck->SetIsChecked(US->bEnableTemperatureVisualEffects);
	}

	// Tab 5 Sync
	if (SaveSlotStatusText)
	{
		const FString SaveStr = (bUseChinese && LevelGS->SavedSnapshotSummary == TEXT("Slot Empty"))
			? TEXT("存档槽位：空")
			: LevelGS->SavedSnapshotSummary;
		SaveSlotStatusText->SetText(FText::FromString(SaveStr));
	}
	if (QAReportConsoleText)
	{
		const FString QAStr = (bUseChinese && LevelGS->LastQAStressReport == TEXT("Ready to execute 10 Professional QA Verification Suites."))
			? TEXT("就绪：可一键或分项执行 10 项专业 QA 压力测试套件。")
			: LevelGS->LastQAStressReport;
		QAReportConsoleText->SetText(FText::FromString(QAStr));
	}
}

// ============================================================================
// Navigation & Teleport Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::OnTab0Clicked() { SetActiveTab(0); }
void UUDSC_LevelControlCenterWidget::OnTab1Clicked() { SetActiveTab(1); }
void UUDSC_LevelControlCenterWidget::OnTab2Clicked() { SetActiveTab(2); }
void UUDSC_LevelControlCenterWidget::OnTab3Clicked() { SetActiveTab(3); }
void UUDSC_LevelControlCenterWidget::OnTab4Clicked() { SetActiveTab(4); }
void UUDSC_LevelControlCenterWidget::OnTab5Clicked() { SetActiveTab(5); }

void UUDSC_LevelControlCenterWidget::OnToggleSkyDriverModeClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Sky_ToggleRealUDSOrMock);
}
void UUDSC_LevelControlCenterWidget::OnToggleLanguageClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ToggleDisplayLanguage();
}
void UUDSC_LevelControlCenterWidget::OnOpenForecastModalClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ToggleCalendarForecastUI();
}
void UUDSC_LevelControlCenterWidget::OnOpenSettingsModalClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ToggleWeatherSettingsUI();
}
void UUDSC_LevelControlCenterWidget::OnResetAllDefaultsClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::ResetShowcaseDefault);
}
void UUDSC_LevelControlCenterWidget::OnCloseControlCenterClicked()
{
	if (OnRequestClose.IsBound())
	{
		OnRequestClose.Broadcast();
		return;
	}
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->CloseControlCenter();
}

void UUDSC_LevelControlCenterWidget::OnTeleportZone0Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(0); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone1Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(1); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone2Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(2); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone3Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(3); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone4Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(4); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone5Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(5); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone6Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(6); }
void UUDSC_LevelControlCenterWidget::OnTeleportZone7Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(7); }
void UUDSC_LevelControlCenterWidget::OnTeleportObservatoryClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->TeleportToZoneByIndex(8); }

// ============================================================================
// Tab 0 Callbacks
// ============================================================================
static FString FormatMinutesAsClockLabel(float MinutesVal, bool bUseChinese)
{
	const int32 TotalMinutes = FMath::Clamp(FMath::RoundToInt(MinutesVal), 0, 1560);
	const int32 HH = TotalMinutes / 60;
	const int32 MM = TotalMinutes % 60;
	const float HHMM = UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(TotalMinutes);
	if (HH >= 24)
	{
		return bUseChinese
			? FString::Printf(TEXT("%02d:%02d(次日%02d:%02d) (%.0f)"), HH, MM, HH % 24, MM, HHMM)
			: FString::Printf(TEXT("%02d:%02d(+1d %02d:%02d) (%.0f)"), HH, MM, HH % 24, MM, HHMM);
	}
	return FString::Printf(TEXT("%02d:%02d (%.0f)"), HH, MM, HHMM);
}

void UUDSC_LevelControlCenterWidget::OnTimeOfDaySliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (TimeOfDayValueText) TimeOfDayValueText->SetText(FText::FromString(FormatMinutesAsClockLabel(NewValue, bUseChinese)));
	if (TimeOfDaySlider && TimeOfDaySlider->HasMouseCapture()) return;
	OnTimeOfDayCaptureEnd();
}

void UUDSC_LevelControlCenterWidget::OnTimeOfDayCaptureEnd()
{
	if (bSuppressProgrammaticCallbacks || !TimeOfDaySlider) return;
	const float HHMM = UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(FMath::Clamp(FMath::RoundToInt(TimeOfDaySlider->GetValue()), 0, 1560));
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_SetTimeOfDay(HHMM);
}

static void SendClockWindowFromSliders(
	AUDSC_LevelPlayerController* PC,
	USlider* StartS,
	USlider* StopS,
	USlider* DaySecS,
	USlider* CadenceS,
	USlider* SpeedS,
	UCheckBox* AdvC)
{
	if (!PC) return;
	const float StartHHMM = StartS
		? UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(FMath::Clamp(FMath::RoundToInt(StartS->GetValue()), 0, 720))
		: 800.0f;
	const float StopHHMM = StopS
		? UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(FMath::Clamp(FMath::RoundToInt(StopS->GetValue()), 720, 1560))
		: 2400.0f;
	PC->Server_SetClockWindowAndCadence(
		StartHHMM,
		StopHHMM,
		DaySecS ? DaySecS->GetValue() : 1200.0f,
		CadenceS ? CadenceS->GetValue() : 10.0f,
		SpeedS ? SpeedS->GetValue() : 1.0f,
		AdvC ? AdvC->IsChecked() : true);
}

void UUDSC_LevelControlCenterWidget::OnClockStartSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (ClockStartValueText) ClockStartValueText->SetText(FText::FromString(FormatMinutesAsClockLabel(NewValue, bUseChinese)));
	if (ClockStartSlider && ClockStartSlider->HasMouseCapture()) return;
	OnClockWindowCaptureEnd();
}
void UUDSC_LevelControlCenterWidget::OnClockStopSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (ClockStopValueText) ClockStopValueText->SetText(FText::FromString(FormatMinutesAsClockLabel(NewValue, bUseChinese)));
	if (ClockStopSlider && ClockStopSlider->HasMouseCapture()) return;
	OnClockWindowCaptureEnd();
}
void UUDSC_LevelControlCenterWidget::OnFullDaySecondsSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (FullDaySecondsValueText) FullDaySecondsValueText->SetText(FText::FromString(FString::Printf(TEXT("%.0fs"), NewValue)));
	if (FullDaySecondsSlider && FullDaySecondsSlider->HasMouseCapture()) return;
	OnClockWindowCaptureEnd();
}
void UUDSC_LevelControlCenterWidget::OnUpdateCadenceMinutesSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (UpdateCadenceValueText) UpdateCadenceValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1fm"), NewValue)));
	if (UpdateCadenceSlider && UpdateCadenceSlider->HasMouseCapture()) return;
	OnClockWindowCaptureEnd();
}
void UUDSC_LevelControlCenterWidget::OnTimeSpeedSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (TimeSpeedValueText) TimeSpeedValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1fx"), NewValue)));
	if (TimeSpeedSlider && TimeSpeedSlider->HasMouseCapture()) return;
	OnClockWindowCaptureEnd();
}
void UUDSC_LevelControlCenterWidget::OnClockWindowCaptureEnd()
{
	if (bSuppressProgrammaticCallbacks) return;
	SendClockWindowFromSliders(ResolveLevelPC(), ClockStartSlider, ClockStopSlider, FullDaySecondsSlider, UpdateCadenceSlider, TimeSpeedSlider, ClockAdvancementCheck);
}
void UUDSC_LevelControlCenterWidget::OnClockAdvancementCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	SendClockWindowFromSliders(ResolveLevelPC(), ClockStartSlider, ClockStopSlider, FullDaySecondsSlider, UpdateCadenceSlider, TimeSpeedSlider, ClockAdvancementCheck);
}

void UUDSC_LevelControlCenterWidget::OnQuickTimeDawnClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Clock_JumpDawn0600); }
void UUDSC_LevelControlCenterWidget::OnQuickTimeStartClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_SetTimeOfDay(800.0f); }
void UUDSC_LevelControlCenterWidget::OnQuickTimeNoonClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Clock_JumpNoon1200); }
void UUDSC_LevelControlCenterWidget::OnQuickTimeDuskClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_SetTimeOfDay(1800.0f); }
void UUDSC_LevelControlCenterWidget::OnQuickTimeNearStopClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Clock_JumpNearDeadline2350); }
void UUDSC_LevelControlCenterWidget::OnQuickTimeLateNight2550Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Sleep_FastForwardLateNight2550); }
void UUDSC_LevelControlCenterWidget::OnJumpPlus3HoursClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Clock_JumpPlus3Hours); }
void UUDSC_LevelControlCenterWidget::OnTogglePauseTokenUIClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_TogglePauseToken(FName(TEXT("UI_Menu"))); }
void UUDSC_LevelControlCenterWidget::OnTogglePauseTokenCutsceneClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_TogglePauseToken(FName(TEXT("Cutscene"))); }
void UUDSC_LevelControlCenterWidget::OnTogglePauseTokenDialogueClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_TogglePauseToken(FName(TEXT("Dialogue"))); }
void UUDSC_LevelControlCenterWidget::OnTogglePauseTokenDebugClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_TogglePauseToken(FName(TEXT("DebugFreeze"))); }
void UUDSC_LevelControlCenterWidget::OnClearAllPauseTokensClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ClearAllPauseTokens(); }

// ============================================================================
// Tab 1 Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::OnCalendarModeGregorianClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_ModeGregorian); }
void UUDSC_LevelControlCenterWidget::OnCalendarModeFixedClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_ModeFixed28); }
void UUDSC_LevelControlCenterWidget::OnCalendarModeSparseClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_ModeSparseEvents); }
void UUDSC_LevelControlCenterWidget::OnCalendarModeCustomSeqClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_ModeCustomSequence); }

void UUDSC_LevelControlCenterWidget::OnFixedDaysCountSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	const int32 DaysVal = FMath::Clamp(FMath::RoundToInt(NewValue), 1, 31);
	if (FixedDaysCountValueText)
	{
		FixedDaysCountValueText->SetText(FText::FromString(
			bUseChinese ? FString::Printf(TEXT("%d 天"), DaysVal) : FString::Printf(TEXT("%d Days"), DaysVal)));
	}
	if (FixedDaysCountSlider && FixedDaysCountSlider->HasMouseCapture()) return;
	OnFixedDaysCountCaptureEnd();
}

void UUDSC_LevelControlCenterWidget::OnFixedDaysCountCaptureEnd()
{
	if (bSuppressProgrammaticCallbacks || !FixedDaysCountSlider) return;
	AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this);
	const UUDSC_CalendarConfigAsset* ActiveCal = (GS && GS->GetTimeWeatherComponent() && GS->GetTimeWeatherComponent()->GetCalendarConfig())
		? GS->GetTimeWeatherComponent()->GetCalendarConfig()
		: (GS ? GS->GetRuntimeCalendarConfig() : nullptr);
	const uint8 ModeByte = ActiveCal ? static_cast<uint8>(ActiveCal->CalendarMode) : 1;
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC())
	{
		PC->Server_SetCalendarModeAndSchedule(ModeByte, FMath::RoundToInt(FixedDaysCountSlider->GetValue()), RandomizeTownWeatherCheck ? RandomizeTownWeatherCheck->IsChecked() : true, -1);
	}
}
void UUDSC_LevelControlCenterWidget::OnRandomizeTownWeatherCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this);
	const UUDSC_CalendarConfigAsset* ActiveCal = (GS && GS->GetTimeWeatherComponent() && GS->GetTimeWeatherComponent()->GetCalendarConfig())
		? GS->GetTimeWeatherComponent()->GetCalendarConfig()
		: (GS ? GS->GetRuntimeCalendarConfig() : nullptr);
	const uint8 ModeByte = ActiveCal ? static_cast<uint8>(ActiveCal->CalendarMode) : 0;
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC())
	{
		PC->Server_SetCalendarModeAndSchedule(ModeByte, FixedDaysCountSlider ? FMath::RoundToInt(FixedDaysCountSlider->GetValue()) : 28, bIsChecked, -1);
	}
}
void UUDSC_LevelControlCenterWidget::OnReseedScheduleClicked()
{
	AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this);
	const UUDSC_CalendarConfigAsset* ActiveCal = (GS && GS->GetTimeWeatherComponent() && GS->GetTimeWeatherComponent()->GetCalendarConfig())
		? GS->GetTimeWeatherComponent()->GetCalendarConfig()
		: (GS ? GS->GetRuntimeCalendarConfig() : nullptr);
	const uint8 ModeByte = ActiveCal ? static_cast<uint8>(ActiveCal->CalendarMode) : 2;
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC())
	{
		PC->Server_SetCalendarModeAndSchedule(ModeByte, FixedDaysCountSlider ? FMath::RoundToInt(FixedDaysCountSlider->GetValue()) : 28, RandomizeTownWeatherCheck ? RandomizeTownWeatherCheck->IsChecked() : true, FMath::RandRange(1000, 999999));
	}
}

void UUDSC_LevelControlCenterWidget::OnJumpDateSpring2026Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_JumpToDate(2026, 3, 1, 836.0f); }
void UUDSC_LevelControlCenterWidget::OnJumpDateLeapEve2028Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_JumpLeapEve2028); }
void UUDSC_LevelControlCenterWidget::OnJumpDateLeapDay2028Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_JumpToDate(2028, 2, 29, 1000.0f); }
void UUDSC_LevelControlCenterWidget::OnJumpDateNonLeapEve2026Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_JumpNonLeapEve2026); }
void UUDSC_LevelControlCenterWidget::OnJumpDateYearEnd2026Clicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Calendar_JumpYearEndDec31); }
void UUDSC_LevelControlCenterWidget::OnAdvanceNextDayClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_AdvanceToNextDay(); }

// ============================================================================
// Tab 2 Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::OnClimateSourceCSVClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_SourceDataTableCSV); }
void UUDSC_LevelControlCenterWidget::OnClimateSourceJsonClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_SourceExternalJson); }
void UUDSC_LevelControlCenterWidget::OnClimateSourceBakedClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_SourceBakedAsset); }
void UUDSC_LevelControlCenterWidget::OnRecompileBakedDataClicked()
{
	AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this);
	const UUDSC_ClimateProfileAsset* ActiveClim = (GS && GS->GetTimeWeatherComponent() && GS->GetTimeWeatherComponent()->GetClimateProfile())
		? GS->GetTimeWeatherComponent()->GetClimateProfile()
		: (GS ? GS->GetRuntimeClimateProfile() : nullptr);
	const uint8 GByte = ActiveClim ? static_cast<uint8>(ActiveClim->Granularity) : 1;
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_SetClimateSourceAndGranularity(2, GByte, true);
}
void UUDSC_LevelControlCenterWidget::OnGranularityDailyClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_GranularityDaily); }
void UUDSC_LevelControlCenterWidget::OnGranularityPeriodClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_GranularityPeriod); }
void UUDSC_LevelControlCenterWidget::OnGranularityHourlyClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_GranularityHourly); }

void UUDSC_LevelControlCenterWidget::PushContinuityAndSolarSettingsToServer()
{
	if (bSuppressProgrammaticCallbacks) return;
	AUDSC_LevelPlayerController* PC = ResolveLevelPC();
	if (!PC) return;

	FUDSC_WeatherContinuityRules CR;
	FUDSC_SolarSimulationSettings Sol;
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		const UUDSC_ClimateProfileAsset* ClimCfg = (GS->GetTimeWeatherComponent() && GS->GetTimeWeatherComponent()->GetClimateProfile())
			? GS->GetTimeWeatherComponent()->GetClimateProfile()
			: GS->GetRuntimeClimateProfile();
		if (ClimCfg)
		{
			CR = ClimCfg->ContinuityRules;
			Sol = ClimCfg->Geography;
		}
	}

	CR.bEnableWeatherContinuity = ContinuityEnabledCheck ? ContinuityEnabledCheck->IsChecked() : CR.bEnableWeatherContinuity;
	CR.bRequireCloudTransitionForPrecipitation = RequireCloudBridgeCheck ? RequireCloudBridgeCheck->IsChecked() : CR.bRequireCloudTransitionForPrecipitation;
	CR.DryMinSlots = DryMinSlotsSlider ? FMath::RoundToInt(DryMinSlotsSlider->GetValue()) : CR.DryMinSlots;
	CR.PrecipitationMinSlots = PrecipMinSlotsSlider ? FMath::RoundToInt(PrecipMinSlotsSlider->GetValue()) : CR.PrecipitationMinSlots;
	CR.SoftMaxSlots = SoftMaxSlotsSlider ? FMath::RoundToInt(SoftMaxSlotsSlider->GetValue()) : CR.SoftMaxSlots;
	CR.StayWeightMultiplier = StayWeightSlider ? StayWeightSlider->GetValue() : CR.StayWeightMultiplier;
	CR.PrecipitationStayWeightMultiplier = CR.StayWeightMultiplier;
	CR.AbruptChangeChance = AbruptChanceSlider ? AbruptChanceSlider->GetValue() : CR.AbruptChangeChance;
	CR.CloudBridgeWeightMultiplier = CloudBridgeWeightSlider ? CloudBridgeWeightSlider->GetValue() : CR.CloudBridgeWeightMultiplier;

	// Preserve existing bSimulateRealSun/Moon/Stars from ClimCfg->Geography while updating Tab 2 geographic fields.
	Sol.Latitude = SolarLatitudeSlider ? SolarLatitudeSlider->GetValue() : Sol.Latitude;
	Sol.Longitude = SolarLongitudeSlider ? SolarLongitudeSlider->GetValue() : Sol.Longitude;
	Sol.TimeZone = SolarTimeZoneSlider ? static_cast<float>(FMath::RoundToInt(SolarTimeZoneSlider->GetValue())) : Sol.TimeZone;
	Sol.bApplyDaylightSavingTime = SolarDSTCheck ? SolarDSTCheck->IsChecked() : Sol.bApplyDaylightSavingTime;

	PC->Server_UpdateContinuityAndSolar(CR, Sol);
}

void UUDSC_LevelControlCenterWidget::OnContinuityEnabledCheckChanged(bool bIsChecked) { PushContinuityAndSolarSettingsToServer(); }
void UUDSC_LevelControlCenterWidget::OnRequireCloudBridgeCheckChanged(bool bIsChecked) { PushContinuityAndSolarSettingsToServer(); }
void UUDSC_LevelControlCenterWidget::OnDryMinSlotsSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (DryMinSlotsValueText) DryMinSlotsValueText->SetText(FText::FromString(FString::Printf(TEXT("%d"), FMath::RoundToInt(NewValue))));
	if (DryMinSlotsSlider && DryMinSlotsSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnPrecipMinSlotsSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (PrecipMinSlotsValueText) PrecipMinSlotsValueText->SetText(FText::FromString(FString::Printf(TEXT("%d"), FMath::RoundToInt(NewValue))));
	if (PrecipMinSlotsSlider && PrecipMinSlotsSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnSoftMaxSlotsSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (SoftMaxSlotsValueText) SoftMaxSlotsValueText->SetText(FText::FromString(FString::Printf(TEXT("%d"), FMath::RoundToInt(NewValue))));
	if (SoftMaxSlotsSlider && SoftMaxSlotsSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnStayWeightSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (StayWeightValueText) StayWeightValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (StayWeightSlider && StayWeightSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnAbruptChanceSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (AbruptChanceValueText) AbruptChanceValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (AbruptChanceSlider && AbruptChanceSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnCloudBridgeWeightSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (CloudBridgeWeightValueText) CloudBridgeWeightValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (CloudBridgeWeightSlider && CloudBridgeWeightSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnSolarLatitudeSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (SolarLatitudeValueText) SolarLatitudeValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), NewValue)));
	if (SolarLatitudeSlider && SolarLatitudeSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnSolarLongitudeSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (SolarLongitudeValueText) SolarLongitudeValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), NewValue)));
	if (SolarLongitudeSlider && SolarLongitudeSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnSolarTimeZoneSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (SolarTimeZoneValueText) SolarTimeZoneValueText->SetText(FText::FromString(FString::Printf(TEXT("UTC%+d"), FMath::RoundToInt(NewValue))));
	if (SolarTimeZoneSlider && SolarTimeZoneSlider->HasMouseCapture()) return;
	PushContinuityAndSolarSettingsToServer();
}
void UUDSC_LevelControlCenterWidget::OnContinuitySolarCaptureEnd() { PushContinuityAndSolarSettingsToServer(); }
void UUDSC_LevelControlCenterWidget::OnSolarDSTCheckChanged(bool bIsChecked) { PushContinuityAndSolarSettingsToServer(); }

void UUDSC_LevelControlCenterWidget::OnReevaluateCurrentSlotClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC())
	{
		PC->Server_ResampleCurrentSlotWeather();
	}
}
void UUDSC_LevelControlCenterWidget::OnRun100RollMarkovAuditClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit);
}

// ============================================================================
// Tab 3 Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::OnTransitionSecondsSliderChanged(float NewValue)
{
	SelectedTransitionSeconds = NewValue;
	if (TransitionSecondsValueText) TransitionSecondsValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1fs"), NewValue)));
}

void UUDSC_LevelControlCenterWidget::OnForceWeatherClearClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Clear_Skies")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherPartlyCloudyClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Partly_Cloudy")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherCloudyClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Cloudy")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherOvercastClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Overcast")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherFoggyClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Foggy")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherRainLightClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Rain_Light")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherRainClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Rain")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherThunderstormClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Rain_Thunderstorm")), SelectedTransitionSeconds); }
void UUDSC_LevelControlCenterWidget::OnForceWeatherSnowClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_ForceWeatherById(FName(TEXT("Snow")), SelectedTransitionSeconds); }

void UUDSC_LevelControlCenterWidget::OnLoadPresetClearMorningClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_LoadPresetProfileByIndex(0); }
void UUDSC_LevelControlCenterWidget::OnLoadPresetOvercastNoonClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_LoadPresetProfileByIndex(1); }
void UUDSC_LevelControlCenterWidget::OnLoadPresetStormDuskClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_LoadPresetProfileByIndex(2); }
void UUDSC_LevelControlCenterWidget::OnLoadPresetClearNightClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_LoadPresetProfileByIndex(3); }
void UUDSC_LevelControlCenterWidget::OnLoadPresetSnowNightClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_LoadPresetProfileByIndex(4); }

void UUDSC_LevelControlCenterWidget::PushSkyProfileSlidersToServer()
{
	if (bSuppressProgrammaticCallbacks) return;
	AUDSC_LevelPlayerController* PC = ResolveLevelPC();
	if (!PC) return;

	PC->Server_ApplyCustomSkyProfile(
		VisualsActiveCheck ? VisualsActiveCheck->IsChecked() : true,
		RealSunCheck ? RealSunCheck->IsChecked() : false,
		RealMoonCheck ? RealMoonCheck->IsChecked() : false,
		RealStarsCheck ? RealStarsCheck->IsChecked() : false,
		CloudCoverageSlider ? CloudCoverageSlider->GetValue() : 1.1f,
		CloudSpeedProfileSlider ? CloudSpeedProfileSlider->GetValue() : 0.25f,
		LayerHeightScaleSlider ? LayerHeightScaleSlider->GetValue() : 1.0f,
		WispsOpacitySlider ? WispsOpacitySlider->GetValue() : 1.0f,
		MoonScaleSlider ? MoonScaleSlider->GetValue() : 1.0f,
		StarsIntensitySlider ? StarsIntensitySlider->GetValue() : 1.0f,
		AuroraIntensitySlider ? AuroraIntensitySlider->GetValue() : 0.15f,
		FogExtinctionSlider ? FogExtinctionSlider->GetValue() : 1.0f,
		MaxDustCoverageSlider ? MaxDustCoverageSlider->GetValue() : 0.0f,
		WindIntensitySlider ? WindIntensitySlider->GetValue() : 0.25f,
		AbsorptionScaleSlider ? AbsorptionScaleSlider->GetValue() : 1.0f,
		MaxSnowCoverageSlider ? MaxSnowCoverageSlider->GetValue() : 0.0f,
		MaxMaterialWetnessSlider ? MaxMaterialWetnessSlider->GetValue() : 1.0f,
		LightningFlashScaleSlider ? LightningFlashScaleSlider->GetValue() : 1.0f);
}

void UUDSC_LevelControlCenterWidget::OnVisualsActiveCheckChanged(bool bIsChecked) { PushSkyProfileSlidersToServer(); }
void UUDSC_LevelControlCenterWidget::OnRealSunCheckChanged(bool bIsChecked) { PushSkyProfileSlidersToServer(); }
void UUDSC_LevelControlCenterWidget::OnRealMoonCheckChanged(bool bIsChecked) { PushSkyProfileSlidersToServer(); }
void UUDSC_LevelControlCenterWidget::OnRealStarsCheckChanged(bool bIsChecked) { PushSkyProfileSlidersToServer(); }
void UUDSC_LevelControlCenterWidget::OnProfileSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;

	auto UpdatePreview = [](USlider* Sld, UTextBlock* Txt) -> bool
	{
		if (Sld && Txt) Txt->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), Sld->GetValue())));
		return Sld && Sld->HasMouseCapture();
	};

	bool bAnyCaptured = false;
	bAnyCaptured |= UpdatePreview(CloudCoverageSlider, CloudCoverageValueText);
	bAnyCaptured |= UpdatePreview(CloudSpeedProfileSlider, CloudSpeedProfileValueText);
	bAnyCaptured |= UpdatePreview(LayerHeightScaleSlider, LayerHeightScaleValueText);
	bAnyCaptured |= UpdatePreview(WispsOpacitySlider, WispsOpacityValueText);
	bAnyCaptured |= UpdatePreview(MoonScaleSlider, MoonScaleValueText);
	bAnyCaptured |= UpdatePreview(StarsIntensitySlider, StarsIntensityValueText);
	bAnyCaptured |= UpdatePreview(AuroraIntensitySlider, AuroraIntensityValueText);
	bAnyCaptured |= UpdatePreview(FogExtinctionSlider, FogExtinctionValueText);
	bAnyCaptured |= UpdatePreview(MaxDustCoverageSlider, MaxDustCoverageValueText);
	bAnyCaptured |= UpdatePreview(WindIntensitySlider, WindIntensityValueText);
	bAnyCaptured |= UpdatePreview(AbsorptionScaleSlider, AbsorptionScaleValueText);
	bAnyCaptured |= UpdatePreview(MaxSnowCoverageSlider, MaxSnowCoverageValueText);
	bAnyCaptured |= UpdatePreview(MaxMaterialWetnessSlider, MaxMaterialWetnessValueText);
	bAnyCaptured |= UpdatePreview(LightningFlashScaleSlider, LightningFlashScaleValueText);

	if (bAnyCaptured) return;
	PushSkyProfileSlidersToServer();
}
void UUDSC_LevelControlCenterWidget::OnSkyProfileCaptureEnd() { PushSkyProfileSlidersToServer(); }
void UUDSC_LevelControlCenterWidget::OnDisableConflictingLightsClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Profile_DisableConflictingLights); }
void UUDSC_LevelControlCenterWidget::OnRestoreConflictingLightsClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Profile_RestoreConflictingLights); }
void UUDSC_LevelControlCenterWidget::OnRun26FieldBindingAuditClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Profile_Run26FieldBindingAudit); }

// ============================================================================
// Tab 4 Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::PushMockSensorSlidersToLocalSensor()
{
	if (bSuppressProgrammaticCallbacks) return;
	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;
	AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn());
	if (!Char || !Char->GetWeatherSensorComponent()) return;

	UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent();
	FUDSC_LocalWeatherSample MockS;
	MockS.TemperatureCelsius = MockTempSlider ? MockTempSlider->GetValue() : 20.0f;
	MockS.Wetness = MockWetnessSlider ? MockWetnessSlider->GetValue() : 0.0f;
	MockS.DirectRainHit = MockRainHitSlider ? MockRainHitSlider->GetValue() : 0.0f;
	MockS.WindExposure = MockWindSlider ? MockWindSlider->GetValue() : 0.2f;
	MockS.InteriorAlpha = MockInteriorAlphaSlider ? MockInteriorAlphaSlider->GetValue() : 0.0f;
	MockS.bValid = true;

	if (MockTempValueText) MockTempValueText->SetText(FText::FromString(FString::Printf(TEXT("%.1fC"), MockS.TemperatureCelsius)));
	if (MockWetnessValueText) MockWetnessValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), MockS.Wetness)));
	if (MockRainHitValueText) MockRainHitValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), MockS.DirectRainHit)));
	if (MockWindValueText) MockWindValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), MockS.WindExposure)));
	if (MockInteriorAlphaValueText) MockInteriorAlphaValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), MockS.InteriorAlpha)));

	const bool bMock = MockSensorModeCheck ? MockSensorModeCheck->IsChecked() : false;
	Char->bMockSensorActive = bMock;
	Sensor->SetMockMode(bMock, MockS);
}

void UUDSC_LevelControlCenterWidget::OnSensorThrottleSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			if (UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent())
			{
				Sensor->SetSampleThrottleInterval(FMath::Clamp(NewValue, 0.0f, 2.0f));
			}
		}
	}
}
void UUDSC_LevelControlCenterWidget::OnForceSensorSampleUpdateClicked()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			if (UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent())
			{
				FUDSC_LocalWeatherSample Sample;
				Sensor->SampleLocalWeather(Sample, true);
				SetLocalizedStatusFeedback(
					TEXT("已强制刷新玩家局部天气传感器采样。"),
					TEXT("Forced local UUDSC_WeatherSensorComponent sample update."));
			}
		}
	}
}
void UUDSC_LevelControlCenterWidget::OnMockSensorModeCheckChanged(bool bIsChecked) { PushMockSensorSlidersToLocalSensor(); }
void UUDSC_LevelControlCenterWidget::OnMockSensorSliderChanged(float NewValue) { PushMockSensorSlidersToLocalSensor(); }

void UUDSC_LevelControlCenterWidget::OnFrostAlphaSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (FrostAlphaValueText) FrostAlphaValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			Char->SetManualScreenThermalFeedback(NewValue, HeatAlphaSlider ? HeatAlphaSlider->GetValue() : 0.0f);
		}
	}
}
void UUDSC_LevelControlCenterWidget::OnHeatAlphaSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (HeatAlphaValueText) HeatAlphaValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			Char->SetManualScreenThermalFeedback(FrostAlphaSlider ? FrostAlphaSlider->GetValue() : 0.0f, NewValue);
		}
	}
}
void UUDSC_LevelControlCenterWidget::OnClearThermalFeedbackClicked()
{
	TGuardValue<bool> SuppressGuard(bSuppressProgrammaticCallbacks, true);
	if (FrostAlphaSlider) FrostAlphaSlider->SetValue(0.0f);
	if (FrostAlphaValueText) FrostAlphaValueText->SetText(FText::FromString(TEXT("0.00")));
	if (HeatAlphaSlider) HeatAlphaSlider->SetValue(0.0f);
	if (HeatAlphaValueText) HeatAlphaValueText->SetText(FText::FromString(TEXT("0.00")));

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(PC->GetPawn()))
		{
			Char->ClearManualScreenThermalFeedback();
			SetLocalizedStatusFeedback(
				TEXT("已清除局部屏幕冷热体感反馈 (Frost=0, Heat=0)。"),
				TEXT("Cleared local screen thermal feedback (Frost=0, Heat=0)."));
		}
	}
}

static void ApplyUserSettingsLive(UObject* WorldContext, bool bPersistToDisk)
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->ValidateAndClampSettings();
		if (bPersistToDisk)
		{
			US->SaveUserSettings();
		}
		if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(WorldContext))
		{
			Subsys->ApplyUserSettings(US);
		}
	}
}

static void ApplyAndSaveUserSettings(UObject* WorldContext)
{
	ApplyUserSettingsLive(WorldContext, true);
}

void UUDSC_LevelControlCenterWidget::OnScalabilityLowClicked()
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Low); ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnScalabilityMediumClicked()
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Medium); ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnScalabilityHighClicked()
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->ApplyQualityPreset(EUDSC_WeatherQualityPreset::High); ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnScalabilityEpicClicked()
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Epic); ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnCycleCollisionQualityClicked()
{
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		const int32 Next = (US->CollisionQuality + 1) % 3;
		US->CollisionQuality = Next;
		ApplyAndSaveUserSettings(this);
	}
}
void UUDSC_LevelControlCenterWidget::OnParticleDensityScaleSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (ParticleDensityScaleValueText) ParticleDensityScaleValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->ParticleDensityScale = NewValue;
		ApplyUserSettingsLive(this, !(ParticleDensityScaleSlider && ParticleDensityScaleSlider->HasMouseCapture()));
	}
}
void UUDSC_LevelControlCenterWidget::OnVolumetricFogCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->bEnableVolumetricFog = bIsChecked; ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnVolumetricFogIntensitySliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (VolumetricFogIntensityValueText) VolumetricFogIntensityValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->VolumetricFogIntensity = NewValue;
		ApplyUserSettingsLive(this, !(VolumetricFogIntensitySlider && VolumetricFogIntensitySlider->HasMouseCapture()));
	}
}
void UUDSC_LevelControlCenterWidget::OnCloudSpeedScaleSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (CloudSpeedScaleValueText) CloudSpeedScaleValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->CloudSpeedScale = NewValue;
		ApplyUserSettingsLive(this, !(CloudSpeedScaleSlider && CloudSpeedScaleSlider->HasMouseCapture()));
	}
}
void UUDSC_LevelControlCenterWidget::OnReduceLightningFlashesCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->bReduceLightningFlashes = bIsChecked; ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnScreenShakeScaleSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (ScreenShakeScaleValueText) ScreenShakeScaleValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->ScreenShakeScale = NewValue;
		ApplyUserSettingsLive(this, !(ScreenShakeScaleSlider && ScreenShakeScaleSlider->HasMouseCapture()));
	}
}
void UUDSC_LevelControlCenterWidget::OnMaterialWeatherCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->bEnableMaterialWeatherEffects = bIsChecked; ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnMaterialWetnessScaleSliderChanged(float NewValue)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (MaterialWetnessScaleValueText) MaterialWetnessScaleValueText->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
	{
		US->MaterialWetnessIntensity = NewValue;
		ApplyUserSettingsLive(this, !(MaterialWetnessScaleSlider && MaterialWetnessScaleSlider->HasMouseCapture()));
	}
}
void UUDSC_LevelControlCenterWidget::OnUserSettingsCaptureEnd()
{
	if (bSuppressProgrammaticCallbacks) return;
	ApplyAndSaveUserSettings(this);
}
void UUDSC_LevelControlCenterWidget::OnTemperatureVisualsCheckChanged(bool bIsChecked)
{
	if (bSuppressProgrammaticCallbacks) return;
	if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>()) { US->bEnableTemperatureVisualEffects = bIsChecked; ApplyAndSaveUserSettings(this); }
}
void UUDSC_LevelControlCenterWidget::OnTriggerLightningNearPlayerClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Scalability_TriggerLightningStrike);
}
void UUDSC_LevelControlCenterWidget::OnForceColdRainStormContrastClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Sensor_ForceColdRainStormContrast);
}
void UUDSC_LevelControlCenterWidget::OnRelightOutdoorBrazierClicked()
{
	if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::Heat_RelightOutdoorBrazier);
}

// ============================================================================
// Tab 5 Callbacks
// ============================================================================
void UUDSC_LevelControlCenterWidget::OnCaptureSaveSlotClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::SaveLoad_CaptureSlot); }
void UUDSC_LevelControlCenterWidget::OnMutateWorldStateClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::SaveLoad_MutateWorldState); }
void UUDSC_LevelControlCenterWidget::OnRestoreSaveSlotClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::SaveLoad_RestoreSlot); }
void UUDSC_LevelControlCenterWidget::OnInjectMidTransitionSnapshotClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->ExecutePedestalAction(EUDSC_PedestalActionType::SaveLoad_InjectMidTransition50Pct); }

void UUDSC_LevelControlCenterWidget::OnRunQA1LeapYearClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(1); }
void UUDSC_LevelControlCenterWidget::OnRunQA2PauseTokensClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(2); }
void UUDSC_LevelControlCenterWidget::OnRunQA3HourCatchupDeadlineClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(3); }
void UUDSC_LevelControlCenterWidget::OnRunQA4MarkovBridgeClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(4); }
void UUDSC_LevelControlCenterWidget::OnRunQA5ThreeModeClimateClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(5); }
void UUDSC_LevelControlCenterWidget::OnRunQA6PhotosensitiveClampClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(6); }
void UUDSC_LevelControlCenterWidget::OnRunQA7MidTransitionSaveClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(7); }
void UUDSC_LevelControlCenterWidget::OnRunQA8LightSuppressionClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(8); }
void UUDSC_LevelControlCenterWidget::OnRunQA9SensorSanitizationClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(9); }
void UUDSC_LevelControlCenterWidget::OnRunQA10AllSuitesClicked() { if (AUDSC_LevelPlayerController* PC = ResolveLevelPC()) PC->Server_RunQAStressSuite(10); }
