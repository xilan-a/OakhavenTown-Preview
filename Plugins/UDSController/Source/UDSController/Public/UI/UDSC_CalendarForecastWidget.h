// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Types/UDSC_ClimateTypes.h"
#include "UDSC_CalendarForecastWidget.generated.h"

class UTextBlock;
class UButton;
class UUniformGridPanel;
class UUDSC_TimeWeatherComponent;
struct FUDSC_TimeWeatherState;

/**
 * Authorable UMG Calendar & Weather Forecast Widget.
 * Subclasses in Blueprint author visual layout while C++ binds authoritative calendar dates,
 * navigation, and forward-looking weather forecasts from UUDSC_TimeWeatherComponent.
 */
UCLASS(BlueprintType, Blueprintable)
class UDSCONTROLLER_API UUDSC_CalendarForecastWidget : public UUserWidget
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUDSC_TimeWeather_UIWidgetAndActorIntegrationTest;
#endif

public:
	explicit UUDSC_CalendarForecastWidget(const FObjectInitializer& ObjectInitializer);

	/** Opens and focuses the calendar view for the current active town date. */
	UFUNCTION(BlueprintCallable, Category="UDSC|UI|Calendar")
	void OpenForCurrentDate();

	/** Sets the displayed month and year explicitly and refreshes the view. */
	UFUNCTION(BlueprintCallable, Category="UDSC|UI|Calendar")
	void SetViewedMonth(int32 InYear, int32 InMonth);

	/** Refreshes calendar grid and weather forecast cards. */
	UFUNCTION(BlueprintCallable, Category="UDSC|UI|Calendar")
	void RefreshView(bool bResetViewedMonth = false);

	/** Navigates forward or backward by MonthDelta months. */
	UFUNCTION(BlueprintCallable, Category="UDSC|UI|Calendar")
	void NavigateMonth(int32 MonthDelta);

	/** Closes the forecast widget and restores player focus. */
	UFUNCTION(BlueprintCallable, Category="UDSC|UI|Calendar")
	void CloseForecastWidget();

	/** Resolves localized weather icon glyph for UI presentation. */
	UFUNCTION(BlueprintPure, Category="UDSC|UI|Calendar")
	static FText ResolveWeatherGlyph(FName WeatherPresetId, EUDSC_WeatherFamily Family);

	/** Resolves accent color for the specified weather preset and family. */
	UFUNCTION(BlueprintPure, Category="UDSC|UI|Calendar")
	static FLinearColor ResolveWeatherAccent(FName WeatherPresetId, EUDSC_WeatherFamily Family);

	UFUNCTION(BlueprintPure, Category="UDSC|UI|Calendar")
	int32 GetViewedYear() const { return ViewedYear; }

	UFUNCTION(BlueprintPure, Category="UDSC|UI|Calendar")
	int32 GetViewedMonth() const { return ViewedMonth; }

	/** Fired when the user closes the calendar forecast widget (Escape or Close button). */
	FSimpleMulticastDelegate OnRequestClose;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	void BindWidgetControlEvents();

	// --------------------------------------------------------------------------------------------
	// BindWidget Variables (Strictly BindWidget)
	// --------------------------------------------------------------------------------------------

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Header")
	TObjectPtr<UTextBlock> MonthTitleTextBlock;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Header")
	TObjectPtr<UTextBlock> CurrentDateTextBlock;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Header")
	TObjectPtr<UButton> PrevMonthButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Header")
	TObjectPtr<UButton> NextMonthButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Header")
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Grid")
	TObjectPtr<UUniformGridPanel> CalendarDayGrid;

	// Today Forecast Card
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayLabelText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayDateText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayWeatherSummaryText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayTemperatureText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayHumidityText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayPrecipitationText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodaySampleText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> TodayEventBadgeText;

	// Next Scheduled Day Forecast Card
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayLabelText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayDateText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayWeatherSummaryText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayTemperatureText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayHumidityText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayPrecipitationText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDaySampleText;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|UI|Forecast")
	TObjectPtr<UTextBlock> NextDayEventBadgeText;

private:
	void BuildDefaultWidgetTreeIfNeeded();
	void BindTimeWeatherComponent();
	void UnbindTimeWeatherComponent();
	UUDSC_TimeWeatherComponent* ResolveTimeWeatherComponent() const;

	void UpdateHeader();
	void UpdateCalendarGrid();
	void UpdateForecastCards();

	void PopulateCard(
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
		UTextBlock* OutBadge);

	UFUNCTION()
	void HandlePrevMonthClicked();

	UFUNCTION()
	void HandleNextMonthClicked();

	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleTimeStateChanged(const FUDSC_TimeWeatherState& NewState);

	TWeakObjectPtr<UUDSC_TimeWeatherComponent> BoundTimeComponent;
	int32 ViewedYear = 2026;
	int32 ViewedMonth = 1;
	bool bPendingRefreshWhenVisible = false;
};
