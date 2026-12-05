// Copyright @Cooker Dev

#include "UI/UDSC_CalendarForecastWidget.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SizeBox.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"

#define LOCTEXT_NAMESPACE "UDSC_CalendarForecastWidget"

namespace
{
	constexpr int32 GCalendarWidgetMinYear = 1;
	constexpr int32 GCalendarWidgetMaxYear = 9999;

	int32 ClampCalendarYear(int32 InYear)
	{
		return FMath::Clamp(InYear, GCalendarWidgetMinYear, GCalendarWidgetMaxYear);
	}

	FButtonStyle MakeCalendarButtonStyle(const FLinearColor& Fill, const FLinearColor& Outline, float Radius = 6.0f)
	{
		FButtonStyle Style = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		const FLinearColor Hovered(
			FMath::Min(1.0f, Fill.R * 1.28f + 0.04f),
			FMath::Min(1.0f, Fill.G * 1.28f + 0.04f),
			FMath::Min(1.0f, Fill.B * 1.28f + 0.04f),
			Fill.A);
		const FLinearColor Pressed(Fill.R * 0.78f, Fill.G * 0.78f, Fill.B * 0.78f, Fill.A);
		Style.SetNormal(FSlateRoundedBoxBrush(Fill, Radius, Outline, 1.2f));
		Style.SetHovered(FSlateRoundedBoxBrush(Hovered, Radius, FLinearColor(0.94f, 0.80f, 0.46f, 0.96f), 1.4f));
		Style.SetPressed(FSlateRoundedBoxBrush(Pressed, Radius, Outline, 1.2f));
		Style.SetNormalPadding(FMargin(14.0f, 7.0f));
		Style.SetPressedPadding(FMargin(14.0f, 8.0f, 14.0f, 6.0f));
		return Style;
	}
}

UUDSC_CalendarForecastWidget::UUDSC_CalendarForecastWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

TSharedRef<SWidget> UUDSC_CalendarForecastWidget::RebuildWidget()
{
	BuildDefaultWidgetTreeIfNeeded();
	return Super::RebuildWidget();
}

void UUDSC_CalendarForecastWidget::BuildDefaultWidgetTreeIfNeeded()
{
	if (!WidgetTree || WidgetTree->RootWidget) return;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CalendarRootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	// Fullscreen Obsidian scrim backdrop
	UBorder* ScrimBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CalendarScrimBorder"));
	ScrimBorder->SetBrushColor(FLinearColor(0.015f, 0.018f, 0.022f, 0.80f));
	if (UCanvasPanelSlot* ScrimSlot = RootCanvas->AddChildToCanvas(ScrimBorder))
	{
		ScrimSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		ScrimSlot->SetOffsets(FMargin(0.0f));
	}

	// Centered Obsidian + Antique Gold framed card
	USizeBox* CenterBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CalendarCenterSizeBox"));
	CenterBox->SetWidthOverride(1080.0f);
	CenterBox->SetHeightOverride(660.0f);
	if (UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(CenterBox))
	{
		PanelSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		PanelSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		PanelSlot->SetAutoSize(true);
	}

	UBorder* RootBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RootBorder"));
	RootBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.038f, 0.043f, 0.052f, 0.97f),
		10.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.90f),
		1.6f));
	RootBorder->SetPadding(FMargin(26.0f, 22.0f));
	CenterBox->SetContent(RootBorder);

	UVerticalBox* MainVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MainVBox"));
	RootBorder->SetContent(MainVBox);

	// Header Bar
	UBorder* HeaderBar = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HeaderBarBorder"));
	HeaderBar->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.058f, 0.064f, 0.076f, 0.96f),
		8.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.42f),
		1.0f));
	HeaderBar->SetPadding(FMargin(14.0f, 10.0f));
	if (UVerticalBoxSlot* HeaderSlot = MainVBox->AddChildToVerticalBox(HeaderBar))
	{
		HeaderSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 16.0f));
	}

	UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderRow"));
	HeaderBar->SetContent(HeaderRow);

	const FButtonStyle NavBtnStyle = MakeCalendarButtonStyle(
		FLinearColor(0.11f, 0.12f, 0.145f, 0.96f),
		FLinearColor(0.54f, 0.44f, 0.24f, 0.78f),
		6.0f);
	const FButtonStyle CloseBtnStyle = MakeCalendarButtonStyle(
		FLinearColor(0.36f, 0.13f, 0.14f, 0.96f),
		FLinearColor(0.80f, 0.34f, 0.34f, 0.92f),
		6.0f);

	PrevMonthButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("PrevMonthButton"));
	PrevMonthButton->SetStyle(NavBtnStyle);
	UTextBlock* PrevBtnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PrevBtnText"));
	PrevBtnText->SetText(LOCTEXT("PrevMonthBtn", "< 上月"));
	PrevBtnText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
	PrevBtnText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.92f, 0.88f, 1.0f)));
	PrevMonthButton->AddChild(PrevBtnText);
	if (UHorizontalBoxSlot* PrevBtnSlot = HeaderRow->AddChildToHorizontalBox(PrevMonthButton)) PrevBtnSlot->SetVerticalAlignment(VAlign_Center);

	MonthTitleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("MonthTitleTextBlock"));
	MonthTitleTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 20));
	MonthTitleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
	if (UHorizontalBoxSlot* TitleSlot = HeaderRow->AddChildToHorizontalBox(MonthTitleTextBlock))
	{
		TitleSlot->SetPadding(FMargin(18.0f, 0.0f));
		TitleSlot->SetVerticalAlignment(VAlign_Center);
	}

	NextMonthButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("NextMonthButton"));
	NextMonthButton->SetStyle(NavBtnStyle);
	UTextBlock* NextBtnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("NextBtnText"));
	NextBtnText->SetText(LOCTEXT("NextMonthBtn", "下月 >"));
	NextBtnText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
	NextBtnText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.92f, 0.88f, 1.0f)));
	NextMonthButton->AddChild(NextBtnText);
	if (UHorizontalBoxSlot* NextBtnSlot = HeaderRow->AddChildToHorizontalBox(NextMonthButton)) NextBtnSlot->SetVerticalAlignment(VAlign_Center);

	CurrentDateTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CurrentDateTextBlock"));
	CurrentDateTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	CurrentDateTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.92f, 0.88f, 0.95f)));
	if (UHorizontalBoxSlot* CurDateSlot = HeaderRow->AddChildToHorizontalBox(CurrentDateTextBlock))
	{
		CurDateSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		CurDateSlot->SetHorizontalAlignment(HAlign_Center);
		CurDateSlot->SetVerticalAlignment(VAlign_Center);
	}

	CloseButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CloseButton"));
	CloseButton->SetStyle(CloseBtnStyle);
	UTextBlock* CloseBtnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CloseBtnText"));
	CloseBtnText->SetText(LOCTEXT("CloseBtn", "关闭 [Esc/N]"));
	CloseBtnText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
	CloseBtnText->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.95f, 0.95f, 1.0f)));
	CloseButton->AddChild(CloseBtnText);
	if (UHorizontalBoxSlot* CloseBtnSlot = HeaderRow->AddChildToHorizontalBox(CloseButton)) CloseBtnSlot->SetVerticalAlignment(VAlign_Center);

	// Content Row: Calendar Grid + Forecast Cards
	UHorizontalBox* ContentRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ContentRow"));
	if (UVerticalBoxSlot* ContentSlot = MainVBox->AddChildToVerticalBox(ContentRow))
	{
		ContentSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	UBorder* GridFrameBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GridFrameBorder"));
	GridFrameBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.028f, 0.032f, 0.040f, 0.94f),
		8.0f,
		FLinearColor(0.32f, 0.34f, 0.40f, 0.50f),
		1.0f));
	GridFrameBorder->SetPadding(FMargin(10.0f));
	if (UHorizontalBoxSlot* GridBoxSlot = ContentRow->AddChildToHorizontalBox(GridFrameBorder))
	{
		GridBoxSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		GridBoxSlot->SetPadding(FMargin(0.0f, 0.0f, 18.0f, 0.0f));
	}

	CalendarDayGrid = WidgetTree->ConstructWidget<UUniformGridPanel>(UUniformGridPanel::StaticClass(), TEXT("CalendarDayGrid"));
	CalendarDayGrid->SetSlotPadding(FMargin(4.0f));
	GridFrameBorder->SetContent(CalendarDayGrid);

	USizeBox* CardsWidthBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("CardsColumnSizeBox"));
	CardsWidthBox->SetWidthOverride(310.0f);
	ContentRow->AddChildToHorizontalBox(CardsWidthBox);

	UVerticalBox* CardsColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CardsColumn"));
	CardsWidthBox->SetContent(CardsColumn);

	auto BuildCardBox = [this, CardsColumn](
		const TCHAR* BoxName,
		const FLinearColor& AccentOutline,
		TObjectPtr<UTextBlock>& OutLabel, const TCHAR* LabelName,
		TObjectPtr<UTextBlock>& OutDate, const TCHAR* DateName,
		TObjectPtr<UTextBlock>& OutSummary, const TCHAR* SummaryName,
		TObjectPtr<UTextBlock>& OutTemp, const TCHAR* TempName,
		TObjectPtr<UTextBlock>& OutHum, const TCHAR* HumName,
		TObjectPtr<UTextBlock>& OutPrecip, const TCHAR* PrecipName,
		TObjectPtr<UTextBlock>& OutSample, const TCHAR* SampleName,
		TObjectPtr<UTextBlock>& OutBadge, const TCHAR* BadgeName)
	{
		UBorder* CardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		CardBorder->SetBrush(FSlateRoundedBoxBrush(
			FLinearColor(0.058f, 0.064f, 0.076f, 0.96f),
			8.0f,
			AccentOutline,
			1.2f));
		CardBorder->SetPadding(FMargin(16.0f, 14.0f));
		if (UVerticalBoxSlot* CardSlot = CardsColumn->AddChildToVerticalBox(CardBorder))
		{
			CardSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			CardSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 14.0f));
		}

		UVerticalBox* CardBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), BoxName);
		CardBorder->SetContent(CardBox);

		OutLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), LabelName);
		OutLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
		OutLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));

		OutDate = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), DateName);
		OutDate->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 12));
		OutDate->SetColorAndOpacity(FSlateColor(FLinearColor(0.68f, 0.70f, 0.75f, 1.0f)));

		OutSummary = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), SummaryName);
		OutSummary->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 16));
		OutSummary->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.94f, 0.90f, 1.0f)));
		OutSummary->SetAutoWrapText(true);

		OutTemp = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TempName);
		OutTemp->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 13));
		OutTemp->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.76f, 0.42f, 1.0f)));

		OutHum = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), HumName);
		OutHum->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 12));
		OutHum->SetColorAndOpacity(FSlateColor(FLinearColor(0.62f, 0.82f, 0.90f, 1.0f)));

		OutPrecip = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), PrecipName);
		OutPrecip->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 12));
		OutPrecip->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.82f, 0.88f, 1.0f)));

		OutSample = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), SampleName);
		OutSample->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 11));
		OutSample->SetColorAndOpacity(FSlateColor(FLinearColor(0.56f, 0.60f, 0.66f, 1.0f)));

		OutBadge = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), BadgeName);
		OutBadge->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
		OutBadge->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.82f, 0.36f, 1.0f)));

		auto AddLine = [CardBox](UTextBlock* Block, float BottomPad)
		{
			if (UVerticalBoxSlot* S = CardBox->AddChildToVerticalBox(Block)) S->SetPadding(FMargin(0.0f, 0.0f, 0.0f, BottomPad));
		};
		AddLine(OutLabel, 3.0f);
		AddLine(OutDate, 10.0f);
		AddLine(OutSummary, 10.0f);
		AddLine(OutTemp, 4.0f);
		AddLine(OutHum, 4.0f);
		AddLine(OutPrecip, 6.0f);
		AddLine(OutSample, 8.0f);
		AddLine(OutBadge, 0.0f);
	};

	BuildCardBox(
		TEXT("TodayCardBox"),
		FLinearColor(0.76f, 0.59f, 0.28f, 0.72f),
		TodayLabelText, TEXT("TodayLabelText"),
		TodayDateText, TEXT("TodayDateText"),
		TodayWeatherSummaryText, TEXT("TodayWeatherSummaryText"),
		TodayTemperatureText, TEXT("TodayTemperatureText"),
		TodayHumidityText, TEXT("TodayHumidityText"),
		TodayPrecipitationText, TEXT("TodayPrecipitationText"),
		TodaySampleText, TEXT("TodaySampleText"),
		TodayEventBadgeText, TEXT("TodayEventBadgeText"));

	BuildCardBox(
		TEXT("NextDayCardBox"),
		FLinearColor(0.32f, 0.72f, 0.52f, 0.58f),
		NextDayLabelText, TEXT("NextDayLabelText"),
		NextDayDateText, TEXT("NextDayDateText"),
		NextDayWeatherSummaryText, TEXT("NextDayWeatherSummaryText"),
		NextDayTemperatureText, TEXT("NextDayTemperatureText"),
		NextDayHumidityText, TEXT("NextDayHumidityText"),
		NextDayPrecipitationText, TEXT("NextDayPrecipitationText"),
		NextDaySampleText, TEXT("NextDaySampleText"),
		NextDayEventBadgeText, TEXT("NextDayEventBadgeText"));

	BindWidgetControlEvents();
}

void UUDSC_CalendarForecastWidget::BindWidgetControlEvents()
{
	if (PrevMonthButton)
	{
		PrevMonthButton->OnClicked.RemoveAll(this);
		PrevMonthButton->OnClicked.AddDynamic(this, &UUDSC_CalendarForecastWidget::HandlePrevMonthClicked);
	}
	if (NextMonthButton)
	{
		NextMonthButton->OnClicked.RemoveAll(this);
		NextMonthButton->OnClicked.AddDynamic(this, &UUDSC_CalendarForecastWidget::HandleNextMonthClicked);
	}
	if (CloseButton)
	{
		CloseButton->OnClicked.RemoveAll(this);
		CloseButton->OnClicked.AddDynamic(this, &UUDSC_CalendarForecastWidget::HandleCloseClicked);
	}
}

void UUDSC_CalendarForecastWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BindWidgetControlEvents();
}

void UUDSC_CalendarForecastWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindWidgetControlEvents();
	BindTimeWeatherComponent();
	RefreshView(true);
}

void UUDSC_CalendarForecastWidget::NativeDestruct()
{
	UnbindTimeWeatherComponent();
	Super::NativeDestruct();
}

FReply UUDSC_CalendarForecastWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey PressedKey = InKeyEvent.GetKey();
	if (PressedKey == EKeys::Escape || PressedKey == EKeys::N)
	{
		CloseForecastWidget();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UUDSC_CalendarForecastWidget::OpenForCurrentDate()
{
	BindTimeWeatherComponent();
	RefreshView(true);
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (PC->GetLocalPlayer())
		{
			SetUserFocus(PC);
			SetKeyboardFocus();
		}
	}
}

void UUDSC_CalendarForecastWidget::SetViewedMonth(int32 InYear, int32 InMonth)
{
	ViewedYear = ClampCalendarYear(InYear);
	ViewedMonth = FMath::Clamp(InMonth, 1, 12);
	RefreshView(false);
}

void UUDSC_CalendarForecastWidget::CloseForecastWidget()
{
	if (OnRequestClose.IsBound())
	{
		OnRequestClose.Broadcast();
		return;
	}

	RemoveFromParent();
	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	FInputModeGameOnly InputMode;
	PC->SetInputMode(InputMode);
	PC->SetShowMouseCursor(false);
}

void UUDSC_CalendarForecastWidget::NavigateMonth(int32 MonthDelta)
{
	const int64 SafeYear = static_cast<int64>(ClampCalendarYear(ViewedYear));
	const int64 SafeMonth = static_cast<int64>(FMath::Clamp(ViewedMonth, 1, 12));
	const int64 TotalMonths = (SafeYear - 1LL) * 12LL + (SafeMonth - 1LL) + static_cast<int64>(MonthDelta);
	constexpr int64 MinTotalMonths = 0LL;
	constexpr int64 MaxTotalMonths = static_cast<int64>(GCalendarWidgetMaxYear - 1) * 12LL + 11LL;
	const int64 ClampedTotal = FMath::Clamp(TotalMonths, MinTotalMonths, MaxTotalMonths);

	ViewedYear = static_cast<int32>(ClampedTotal / 12LL) + 1;
	ViewedMonth = static_cast<int32>(ClampedTotal % 12LL) + 1;
	RefreshView(false);
}

void UUDSC_CalendarForecastWidget::HandlePrevMonthClicked()
{
	NavigateMonth(-1);
}

void UUDSC_CalendarForecastWidget::HandleNextMonthClicked()
{
	NavigateMonth(1);
}

void UUDSC_CalendarForecastWidget::HandleCloseClicked()
{
	CloseForecastWidget();
}

UUDSC_TimeWeatherComponent* UUDSC_CalendarForecastWidget::ResolveTimeWeatherComponent() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World))
	{
		if (UUDSC_TimeWeatherComponent* Registered = ControlSub->GetTimeWeatherComponent()) return Registered;
	}

	AGameStateBase* GS = World->GetGameState();
	if (!GS) return nullptr;
	return GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
}

void UUDSC_CalendarForecastWidget::BindTimeWeatherComponent()
{
	UUDSC_TimeWeatherComponent* TimeComp = ResolveTimeWeatherComponent();
	if (BoundTimeComponent.Get() == TimeComp) return;

	UnbindTimeWeatherComponent();
	if (!TimeComp) return;

	BoundTimeComponent = TimeComp;
	TimeComp->OnTimeStateChanged.AddUniqueDynamic(this, &UUDSC_CalendarForecastWidget::HandleTimeStateChanged);
}

void UUDSC_CalendarForecastWidget::UnbindTimeWeatherComponent()
{
	UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
	if (TimeComp) TimeComp->OnTimeStateChanged.RemoveDynamic(this, &UUDSC_CalendarForecastWidget::HandleTimeStateChanged);
	BoundTimeComponent.Reset();
}

void UUDSC_CalendarForecastWidget::HandleTimeStateChanged(const FUDSC_TimeWeatherState& NewState)
{
	(void)NewState;
	if (!IsVisible())
	{
		bPendingRefreshWhenVisible = true;
		return;
	}
	RefreshView(false);
}

void UUDSC_CalendarForecastWidget::RefreshView(bool bResetViewedMonth)
{
	if (!BoundTimeComponent.IsValid()) BindTimeWeatherComponent();

	bPendingRefreshWhenVisible = false;
	UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
	if (TimeComp && bResetViewedMonth)
	{
		const FUDSC_TimeWeatherState& State = TimeComp->GetState();
		ViewedYear = ClampCalendarYear(State.CurrentDate.Year);
		ViewedMonth = FMath::Clamp(State.CurrentDate.Month, 1, 12);
	}
	else
	{
		ViewedYear = ClampCalendarYear(ViewedYear);
		ViewedMonth = FMath::Clamp(ViewedMonth, 1, 12);
	}

	UpdateHeader();
	UpdateCalendarGrid();
	UpdateForecastCards();
}

void UUDSC_CalendarForecastWidget::UpdateHeader()
{
	if (MonthTitleTextBlock)
	{
		MonthTitleTextBlock->SetText(FText::Format(
			LOCTEXT("MonthTitleFormat", "{0}年 {1}月"),
			FText::AsNumber(ViewedYear, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(ViewedMonth, &FNumberFormattingOptions::DefaultNoGrouping())));
	}

	if (CurrentDateTextBlock)
	{
		UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
		if (TimeComp)
		{
			const FUDSC_TimeWeatherState& State = TimeComp->GetState();
			CurrentDateTextBlock->SetText(FText::Format(
				LOCTEXT("CurrentDateFormat", "今天  {0}年{1}月{2}日"),
				FText::AsNumber(State.CurrentDate.Year, &FNumberFormattingOptions::DefaultNoGrouping()),
				FText::AsNumber(State.CurrentDate.Month, &FNumberFormattingOptions::DefaultNoGrouping()),
				FText::AsNumber(State.CurrentDate.Day, &FNumberFormattingOptions::DefaultNoGrouping())));
		}
	}
}

void UUDSC_CalendarForecastWidget::UpdateCalendarGrid()
{
	if (!CalendarDayGrid || !WidgetTree) return;
	CalendarDayGrid->ClearChildren();

	const int32 SafeYear = ClampCalendarYear(ViewedYear);
	const int32 SafeMonth = FMath::Clamp(ViewedMonth, 1, 12);

	const FSlateFontInfo InheritedFont = TodayLabelText
		? TodayLabelText->GetFont()
		: (MonthTitleTextBlock ? MonthTitleTextBlock->GetFont() : FSlateFontInfo());

	static const FText WeekdayLabels[7] = {
		LOCTEXT("WeekdayMon", "周一"),
		LOCTEXT("WeekdayTue", "周二"),
		LOCTEXT("WeekdayWed", "周三"),
		LOCTEXT("WeekdayThu", "周四"),
		LOCTEXT("WeekdayFri", "周五"),
		LOCTEXT("WeekdaySat", "周六"),
		LOCTEXT("WeekdaySun", "周日")
	};

	for (int32 WeekdayCol = 0; WeekdayCol < 7; ++WeekdayCol)
	{
		UBorder* HeaderCell = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		if (!HeaderCell) continue;
		HeaderCell->SetPadding(FMargin(4.0f, 6.0f));
		HeaderCell->SetBrush(FSlateRoundedBoxBrush(
			FLinearColor(0.068f, 0.075f, 0.088f, 0.96f),
			5.0f,
			FLinearColor(0.76f, 0.59f, 0.28f, WeekdayCol >= 5 ? 0.55f : 0.24f),
			1.0f));

		UTextBlock* HeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		if (HeaderText)
		{
			if (InheritedFont.HasValidFont())
			{
				FSlateFontInfo HeaderFont = InheritedFont;
				HeaderFont.Size = 14;
				HeaderText->SetFont(HeaderFont);
			}
			HeaderText->SetJustification(ETextJustify::Center);
			HeaderText->SetColorAndOpacity(FSlateColor(WeekdayCol >= 5
				? FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)
				: FLinearColor(0.86f, 0.84f, 0.78f, 1.0f)));
			HeaderText->SetText(WeekdayLabels[WeekdayCol]);
			HeaderCell->SetContent(HeaderText);
		}

		if (UUniformGridSlot* HeaderSlot = CalendarDayGrid->AddChildToUniformGrid(HeaderCell, 0, WeekdayCol))
		{
			HeaderSlot->SetHorizontalAlignment(HAlign_Fill);
			HeaderSlot->SetVerticalAlignment(VAlign_Fill);
		}
	}

	UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
	const UUDSC_CalendarConfigAsset* CalendarCfg = TimeComp ? TimeComp->GetCalendarConfig() : nullptr;
	const UUDSC_ClimateProfileAsset* ClimateProfile = TimeComp ? TimeComp->GetClimateProfile() : nullptr;
	const FUDSC_TimeWeatherState State = TimeComp ? TimeComp->GetState() : FUDSC_TimeWeatherState();
	const TArray<FUDSC_CalendarDate> Schedule = TimeComp ? TimeComp->GetMonthSchedule(SafeYear, SafeMonth) : TArray<FUDSC_CalendarDate>();

	TMap<int32, FUDSC_CalendarDate> ScheduledDates;
	int32 MaxScheduledDay = 0;
	for (const FUDSC_CalendarDate& Date : Schedule)
	{
		ScheduledDates.Add(Date.Day, Date);
		MaxScheduledDay = FMath::Max(MaxScheduledDay, Date.Day);
	}

	const int32 FirstWeekday = static_cast<int32>(FDateTime(SafeYear, SafeMonth, 1).GetDayOfWeek());
	int32 DaysInMonth = FDateTime::DaysInMonth(SafeYear, SafeMonth);
	if (CalendarCfg)
	{
		if (CalendarCfg->CalendarMode == EUDSC_CalendarMode::FixedDaysPerMonth)
		{
			DaysInMonth = FMath::Clamp(CalendarCfg->FixedDaysCount > 0 ? CalendarCfg->FixedDaysCount : 28, 1, 31);
		}
		else
		{
			DaysInMonth = CalendarCfg->GetDaysInMonth(SafeYear, SafeMonth);
		}
	}
	DaysInMonth = FMath::Clamp(FMath::Max(DaysInMonth, MaxScheduledDay), 1, 31);

	for (int32 CellIndex = 0; CellIndex < 42; ++CellIndex)
	{
		const int32 Day = CellIndex - FirstWeekday + 1;
		const int32 Column = CellIndex % 7;
		const int32 Row = (CellIndex / 7) + 1;
		if (Day < 1 || Day > DaysInMonth) continue;

		UBorder* CellBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		if (!CellBorder) continue;
		CellBorder->SetPadding(FMargin(7.0f, 6.0f));

		const FUDSC_CalendarDate* ScheduledDate = ScheduledDates.Find(Day);
		const bool bScheduled = (ScheduledDate != nullptr);
		const bool bEvent = ScheduledDate && ScheduledDate->bFixedEvent;
		const bool bToday = (SafeYear == State.CurrentDate.Year && SafeMonth == State.CurrentDate.Month && Day == State.CurrentDate.Day);

		FLinearColor BgColor(0.052f, 0.058f, 0.070f, 0.96f);
		FLinearColor OutlineColor(0.24f, 0.26f, 0.30f, 0.45f);
		float OutlineWidth = 1.0f;
		if (bScheduled)
		{
			BgColor = FLinearColor(0.058f, 0.145f, 0.118f, 0.96f);
			OutlineColor = FLinearColor(0.28f, 0.64f, 0.46f, 0.65f);
		}
		if (bEvent)
		{
			BgColor = FLinearColor(0.195f, 0.138f, 0.045f, 0.96f);
			OutlineColor = FLinearColor(0.76f, 0.59f, 0.28f, 0.78f);
		}
		if (bToday)
		{
			BgColor = FLinearColor(0.28f, 0.20f, 0.06f, 0.98f);
			OutlineColor = FLinearColor(0.96f, 0.82f, 0.44f, 0.96f);
			OutlineWidth = 1.8f;
		}
		CellBorder->SetBrush(FSlateRoundedBoxBrush(BgColor, 6.0f, OutlineColor, OutlineWidth));

		UVerticalBox* CellContent = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (CellContent)
		{
			CellBorder->SetContent(CellContent);

			UTextBlock* DayNumText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			if (DayNumText)
			{
				if (InheritedFont.HasValidFont())
				{
					FSlateFontInfo DayFont = InheritedFont;
					DayFont.Size = 15;
					DayNumText->SetFont(DayFont);
				}
				DayNumText->SetColorAndOpacity(FSlateColor(bToday
					? FLinearColor(1.0f, 0.95f, 0.60f, 1.0f)
					: FLinearColor(0.90f, 0.95f, 1.0f, 1.0f)));
				DayNumText->SetText(FText::AsNumber(Day, &FNumberFormattingOptions::DefaultNoGrouping()));
				CellContent->AddChildToVerticalBox(DayNumText);
			}

			if (TimeComp)
			{
				const FUDSC_CalendarDate CellDate = ScheduledDate
					? *ScheduledDate
					: FUDSC_CalendarDate{ SafeYear, SafeMonth, Day, 0, NAME_None, false };
				FUDSC_WeatherForecastSummary CellForecast;
				if (TimeComp->BuildWeatherForecastForDate(CellDate, bToday, CellForecast))
				{
					const EUDSC_WeatherFamily WeatherFamily = ClimateProfile
						? ClimateProfile->FindFamily(CellForecast.PrimaryWeatherPresetId)
						: EUDSC_WeatherFamily::Clear;
					UTextBlock* GlyphText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
					if (GlyphText)
					{
						if (InheritedFont.HasValidFont())
						{
							FSlateFontInfo GlyphFont = InheritedFont;
							GlyphFont.Size = 16;
							GlyphText->SetFont(GlyphFont);
						}
						GlyphText->SetJustification(ETextJustify::Center);
						GlyphText->SetText(ResolveWeatherGlyph(CellForecast.PrimaryWeatherPresetId, WeatherFamily));
						GlyphText->SetColorAndOpacity(FSlateColor(ResolveWeatherAccent(CellForecast.PrimaryWeatherPresetId, WeatherFamily)));
						CellContent->AddChildToVerticalBox(GlyphText);
					}
				}
			}
		}

		UUniformGridSlot* GridSlot = CalendarDayGrid->AddChildToUniformGrid(CellBorder, Row, Column);
		if (GridSlot)
		{
			GridSlot->SetHorizontalAlignment(HAlign_Fill);
			GridSlot->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

void UUDSC_CalendarForecastWidget::UpdateForecastCards()
{
	UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
	if (!TimeComp) return;

	const FUDSC_TimeWeatherState& State = TimeComp->GetState();
	FUDSC_CalendarDate TodayDate = State.CurrentDate;

	FUDSC_WeatherForecastSummary TodaySummary;
	const bool bTodayValid = TimeComp->BuildWeatherForecastForDate(TodayDate, true, TodaySummary);
	PopulateCard(
		LOCTEXT("TodayLabel", "今天"),
		TodayDate,
		TodaySummary,
		bTodayValid,
		TodayLabelText,
		TodayDateText,
		TodayWeatherSummaryText,
		TodayTemperatureText,
		TodayHumidityText,
		TodayPrecipitationText,
		TodaySampleText,
		TodayEventBadgeText);

	FUDSC_CalendarDate NextDate;
	const bool bHasNext = TimeComp->GetNextScheduledDate(NextDate);
	FUDSC_WeatherForecastSummary NextSummary;
	const bool bNextValid = bHasNext && TimeComp->BuildWeatherForecastForDate(NextDate, false, NextSummary);
	PopulateCard(
		LOCTEXT("NextDayLabel", "下一个排期日"),
		NextDate,
		NextSummary,
		bNextValid,
		NextDayLabelText,
		NextDayDateText,
		NextDayWeatherSummaryText,
		NextDayTemperatureText,
		NextDayHumidityText,
		NextDayPrecipitationText,
		NextDaySampleText,
		NextDayEventBadgeText);
}

void UUDSC_CalendarForecastWidget::PopulateCard(
	const FText& Label,
	const FUDSC_CalendarDate& Date,
	const FUDSC_WeatherForecastSummary& Summary,
	bool bValid,
	UTextBlock* OutLabel,
	UTextBlock* OutDate,
	UTextBlock* OutSummary,
	UTextBlock* OutTemp,
	UTextBlock* OutHumidity,
	UTextBlock* OutPrecip,
	UTextBlock* OutSample,
	UTextBlock* OutBadge)
{
	if (OutLabel) OutLabel->SetText(Label);
	if (OutDate)
	{
		OutDate->SetText(FText::Format(
			LOCTEXT("DateFormat", "{0}年{1}月{2}日"),
			FText::AsNumber(Date.Year, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(Date.Month, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(Date.Day, &FNumberFormattingOptions::DefaultNoGrouping())));
	}

	if (!bValid)
	{
		if (OutSummary) OutSummary->SetText(LOCTEXT("UnavailableSummary", "预报数据暂不可用"));
		if (OutTemp) OutTemp->SetText(FText::GetEmpty());
		if (OutHumidity) OutHumidity->SetText(FText::GetEmpty());
		if (OutPrecip) OutPrecip->SetText(FText::GetEmpty());
		if (OutSample) OutSample->SetText(FText::GetEmpty());
		if (OutBadge) OutBadge->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	if (OutSummary)
	{
		OutSummary->SetText(!Summary.WeatherSummary.IsEmpty()
			? Summary.WeatherSummary
			: FUDSC_WeatherDisplayInfo::GetDefaultDisplayName(Summary.PrimaryWeatherPresetId));
	}
	if (OutTemp)
	{
		OutTemp->SetText(FText::Format(
			LOCTEXT("TempRangeFormat", "{0} ~ {1} °C"),
			FText::AsNumber(FMath::RoundToInt(Summary.MinTemperatureCelsius), &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(FMath::RoundToInt(Summary.MaxTemperatureCelsius), &FNumberFormattingOptions::DefaultNoGrouping())));
	}
	if (OutHumidity)
	{
		OutHumidity->SetText(FText::Format(
			LOCTEXT("HumidityRangeFormat", "{0}% ~ {1}%"),
			FText::AsNumber(Summary.MinHumidityPercent, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(Summary.MaxHumidityPercent, &FNumberFormattingOptions::DefaultNoGrouping())));
	}
	if (OutPrecip)
	{
		OutPrecip->SetText(FText::Format(
			LOCTEXT("PrecipFormat", "降水倾向 {0}%"),
			FText::AsNumber(FMath::RoundToInt(Summary.PrecipitationTendency * 100.0f), &FNumberFormattingOptions::DefaultNoGrouping())));
	}
	if (OutSample)
	{
		OutSample->SetText(FText::Format(
			LOCTEXT("SampleFormat", "{0} 年同期样本"),
			FText::AsNumber(Summary.HistoricalSampleYears, &FNumberFormattingOptions::DefaultNoGrouping())));
	}
	if (OutBadge)
	{
		const bool bShowEvent = Date.bFixedEvent && !Date.EventId.IsNone();
		OutBadge->SetVisibility(bShowEvent ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (bShowEvent)
		{
			const UUDSC_TimeWeatherComponent* TimeComp = BoundTimeComponent.Get();
			const FText EventDisplay = TimeComp ? TimeComp->ResolveCalendarEventDisplayName(Date) : FText::FromName(Date.EventId);
			OutBadge->SetText(FText::Format(LOCTEXT("EventBadgeFormat", "◆ {0}"), EventDisplay));
		}
	}
}

FText UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName WeatherPresetId, EUDSC_WeatherFamily Family)
{
	return FUDSC_WeatherDisplayInfo::GetShortGlyph(WeatherPresetId, Family);
}

FLinearColor UUDSC_CalendarForecastWidget::ResolveWeatherAccent(FName WeatherPresetId, EUDSC_WeatherFamily Family)
{
	return FUDSC_WeatherDisplayInfo::GetAccentColor(WeatherPresetId, Family);
}

#undef LOCTEXT_NAMESPACE
