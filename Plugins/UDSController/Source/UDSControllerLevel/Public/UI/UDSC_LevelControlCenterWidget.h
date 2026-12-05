// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UDSC_LevelControlCenterWidget.generated.h"

class UWidgetSwitcher;
class UTextBlock;
class USlider;
class UCheckBox;
class UButton;
class UBorder;
class USizeBox;
class AUDSC_LevelPlayerController;

/**
 * Full-Screen Converged Settings & QA Control Center Widget ([Tab]).
 * Unifies every parameter, mode, preset, sensor control, scalability setting, and QA stress test
 * of the UDSController plugin into a 6-tab panel accessible anytime from anywhere in the level.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API UUDSC_LevelControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	void SetActiveTab(int32 InTabIndex);
	int32 GetActiveTab() const { return CurrentTabIndex; }
	void RefreshControlCenterData();
	void RefreshLanguage(bool bInUseChinese);
	void SetStatusFeedback(const FString& InMessage, const FLinearColor& InColor = FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));
	FString GetLastStatusFeedback() const { return LastFeedbackString; }
	bool IsUsingChinese() const { return bUseChinese; }
	UTextBlock* GetHeaderTitleTextBlock() const { return HeaderTitleText; }
	USizeBox* GetTopBarWidget() const { return TopBarSizeBox; }
	USizeBox* GetTelemetryBoxWidget() const { return TelemetrySizeBox; }
	USizeBox* GetZoneJumpBarWidget() const { return ZoneJumpSizeBox; }
	USizeBox* GetTabBarWidget() const { return TabBarSizeBox; }
	UWidgetSwitcher* GetContentTabSwitcher() const { return ContentTabSwitcher; }

	/** Fired when the user requests closing the Control Center (Close button, Tab, or Escape). */
	FSimpleMulticastDelegate OnRequestClose;

protected:
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	AUDSC_LevelPlayerController* ResolveLevelPC() const;

	// ========================================================================
	// Navigation & Header Callbacks
	// ========================================================================
	UFUNCTION() void OnTab0Clicked();
	UFUNCTION() void OnTab1Clicked();
	UFUNCTION() void OnTab2Clicked();
	UFUNCTION() void OnTab3Clicked();
	UFUNCTION() void OnTab4Clicked();
	UFUNCTION() void OnTab5Clicked();
	UFUNCTION() void OnToggleSkyDriverModeClicked();
	UFUNCTION() void OnToggleLanguageClicked();
	UFUNCTION() void OnOpenForecastModalClicked();
	UFUNCTION() void OnOpenSettingsModalClicked();
	UFUNCTION() void OnResetAllDefaultsClicked();
	UFUNCTION() void OnCloseControlCenterClicked();

	// ========================================================================
	// Quick Teleport Callbacks (Zones 0~7 + Observatory)
	// ========================================================================
	UFUNCTION() void OnTeleportZone0Clicked();
	UFUNCTION() void OnTeleportZone1Clicked();
	UFUNCTION() void OnTeleportZone2Clicked();
	UFUNCTION() void OnTeleportZone3Clicked();
	UFUNCTION() void OnTeleportZone4Clicked();
	UFUNCTION() void OnTeleportZone5Clicked();
	UFUNCTION() void OnTeleportZone6Clicked();
	UFUNCTION() void OnTeleportZone7Clicked();
	UFUNCTION() void OnTeleportObservatoryClicked();

	// ========================================================================
	// Tab 0: Time & Clock Window Callbacks
	// ========================================================================
	UFUNCTION() void OnTimeOfDaySliderChanged(float NewValue);
	UFUNCTION() void OnTimeOfDayCaptureEnd();
	UFUNCTION() void OnClockStartSliderChanged(float NewValue);
	UFUNCTION() void OnClockStopSliderChanged(float NewValue);
	UFUNCTION() void OnFullDaySecondsSliderChanged(float NewValue);
	UFUNCTION() void OnUpdateCadenceMinutesSliderChanged(float NewValue);
	UFUNCTION() void OnTimeSpeedSliderChanged(float NewValue);
	UFUNCTION() void OnClockWindowCaptureEnd();
	UFUNCTION() void OnClockAdvancementCheckChanged(bool bIsChecked);
	UFUNCTION() void OnQuickTimeDawnClicked();
	UFUNCTION() void OnQuickTimeStartClicked();
	UFUNCTION() void OnQuickTimeNoonClicked();
	UFUNCTION() void OnQuickTimeDuskClicked();
	UFUNCTION() void OnQuickTimeNearStopClicked();
	UFUNCTION() void OnQuickTimeLateNight2550Clicked();
	UFUNCTION() void OnJumpPlus3HoursClicked();
	UFUNCTION() void OnTogglePauseTokenUIClicked();
	UFUNCTION() void OnTogglePauseTokenCutsceneClicked();
	UFUNCTION() void OnTogglePauseTokenDialogueClicked();
	UFUNCTION() void OnTogglePauseTokenDebugClicked();
	UFUNCTION() void OnClearAllPauseTokensClicked();

	// ========================================================================
	// Tab 1: Calendar & Schedule Callbacks
	// ========================================================================
	UFUNCTION() void OnCalendarModeGregorianClicked();
	UFUNCTION() void OnCalendarModeFixedClicked();
	UFUNCTION() void OnCalendarModeSparseClicked();
	UFUNCTION() void OnCalendarModeCustomSeqClicked();
	UFUNCTION() void OnFixedDaysCountSliderChanged(float NewValue);
	UFUNCTION() void OnFixedDaysCountCaptureEnd();
	UFUNCTION() void OnRandomizeTownWeatherCheckChanged(bool bIsChecked);
	UFUNCTION() void OnReseedScheduleClicked();
	UFUNCTION() void OnJumpDateSpring2026Clicked();
	UFUNCTION() void OnJumpDateLeapEve2028Clicked();
	UFUNCTION() void OnJumpDateLeapDay2028Clicked();
	UFUNCTION() void OnJumpDateNonLeapEve2026Clicked();
	UFUNCTION() void OnJumpDateYearEnd2026Clicked();
	UFUNCTION() void OnAdvanceNextDayClicked();

	// ========================================================================
	// Tab 2: Climate Probability & Markov Engine Callbacks
	// ========================================================================
	UFUNCTION() void OnClimateSourceCSVClicked();
	UFUNCTION() void OnClimateSourceJsonClicked();
	UFUNCTION() void OnClimateSourceBakedClicked();
	UFUNCTION() void OnRecompileBakedDataClicked();
	UFUNCTION() void OnGranularityDailyClicked();
	UFUNCTION() void OnGranularityPeriodClicked();
	UFUNCTION() void OnGranularityHourlyClicked();
	UFUNCTION() void OnContinuityEnabledCheckChanged(bool bIsChecked);
	UFUNCTION() void OnRequireCloudBridgeCheckChanged(bool bIsChecked);
	UFUNCTION() void OnDryMinSlotsSliderChanged(float NewValue);
	UFUNCTION() void OnPrecipMinSlotsSliderChanged(float NewValue);
	UFUNCTION() void OnSoftMaxSlotsSliderChanged(float NewValue);
	UFUNCTION() void OnStayWeightSliderChanged(float NewValue);
	UFUNCTION() void OnAbruptChanceSliderChanged(float NewValue);
	UFUNCTION() void OnCloudBridgeWeightSliderChanged(float NewValue);
	UFUNCTION() void OnSolarLatitudeSliderChanged(float NewValue);
	UFUNCTION() void OnSolarLongitudeSliderChanged(float NewValue);
	UFUNCTION() void OnSolarTimeZoneSliderChanged(float NewValue);
	UFUNCTION() void OnContinuitySolarCaptureEnd();
	UFUNCTION() void OnSolarDSTCheckChanged(bool bIsChecked);
	UFUNCTION() void OnReevaluateCurrentSlotClicked();
	UFUNCTION() void OnRun100RollMarkovAuditClicked();

	// ========================================================================
	// Tab 3: Weather Presets & Sky/Weather Visual Profile Callbacks
	// ========================================================================
	UFUNCTION() void OnTransitionSecondsSliderChanged(float NewValue);
	UFUNCTION() void OnForceWeatherClearClicked();
	UFUNCTION() void OnForceWeatherPartlyCloudyClicked();
	UFUNCTION() void OnForceWeatherCloudyClicked();
	UFUNCTION() void OnForceWeatherOvercastClicked();
	UFUNCTION() void OnForceWeatherFoggyClicked();
	UFUNCTION() void OnForceWeatherRainLightClicked();
	UFUNCTION() void OnForceWeatherRainClicked();
	UFUNCTION() void OnForceWeatherThunderstormClicked();
	UFUNCTION() void OnForceWeatherSnowClicked();
	UFUNCTION() void OnLoadPresetClearMorningClicked();
	UFUNCTION() void OnLoadPresetOvercastNoonClicked();
	UFUNCTION() void OnLoadPresetStormDuskClicked();
	UFUNCTION() void OnLoadPresetClearNightClicked();
	UFUNCTION() void OnLoadPresetSnowNightClicked();
	UFUNCTION() void OnVisualsActiveCheckChanged(bool bIsChecked);
	UFUNCTION() void OnRealSunCheckChanged(bool bIsChecked);
	UFUNCTION() void OnRealMoonCheckChanged(bool bIsChecked);
	UFUNCTION() void OnRealStarsCheckChanged(bool bIsChecked);
	UFUNCTION() void OnProfileSliderChanged(float NewValue);
	UFUNCTION() void OnSkyProfileCaptureEnd();
	UFUNCTION() void OnDisableConflictingLightsClicked();
	UFUNCTION() void OnRestoreConflictingLightsClicked();
	UFUNCTION() void OnRun26FieldBindingAuditClicked();

	// ========================================================================
	// Tab 4: Local Sensor, Shelter & User Scalability Callbacks
	// ========================================================================
	UFUNCTION() void OnSensorThrottleSliderChanged(float NewValue);
	UFUNCTION() void OnForceSensorSampleUpdateClicked();
	UFUNCTION() void OnMockSensorModeCheckChanged(bool bIsChecked);
	UFUNCTION() void OnMockSensorSliderChanged(float NewValue);
	UFUNCTION() void OnFrostAlphaSliderChanged(float NewValue);
	UFUNCTION() void OnHeatAlphaSliderChanged(float NewValue);
	UFUNCTION() void OnClearThermalFeedbackClicked();
	UFUNCTION() void OnScalabilityLowClicked();
	UFUNCTION() void OnScalabilityMediumClicked();
	UFUNCTION() void OnScalabilityHighClicked();
	UFUNCTION() void OnScalabilityEpicClicked();
	UFUNCTION() void OnParticleDensityScaleSliderChanged(float NewValue);
	UFUNCTION() void OnVolumetricFogCheckChanged(bool bIsChecked);
	UFUNCTION() void OnVolumetricFogIntensitySliderChanged(float NewValue);
	UFUNCTION() void OnCloudSpeedScaleSliderChanged(float NewValue);
	UFUNCTION() void OnCycleCollisionQualityClicked();
	UFUNCTION() void OnReduceLightningFlashesCheckChanged(bool bIsChecked);
	UFUNCTION() void OnScreenShakeScaleSliderChanged(float NewValue);
	UFUNCTION() void OnMaterialWeatherCheckChanged(bool bIsChecked);
	UFUNCTION() void OnMaterialWetnessScaleSliderChanged(float NewValue);
	UFUNCTION() void OnUserSettingsCaptureEnd();
	UFUNCTION() void OnTemperatureVisualsCheckChanged(bool bIsChecked);
	UFUNCTION() void OnTriggerLightningNearPlayerClicked();
	UFUNCTION() void OnForceColdRainStormContrastClicked();
	UFUNCTION() void OnRelightOutdoorBrazierClicked();

	// ========================================================================
	// Tab 5: Save/Load, Mid-Transition & QA Stress Suites Callbacks
	// ========================================================================
	UFUNCTION() void OnCaptureSaveSlotClicked();
	UFUNCTION() void OnMutateWorldStateClicked();
	UFUNCTION() void OnRestoreSaveSlotClicked();
	UFUNCTION() void OnInjectMidTransitionSnapshotClicked();
	UFUNCTION() void OnRunQA1LeapYearClicked();
	UFUNCTION() void OnRunQA2PauseTokensClicked();
	UFUNCTION() void OnRunQA3HourCatchupDeadlineClicked();
	UFUNCTION() void OnRunQA4MarkovBridgeClicked();
	UFUNCTION() void OnRunQA5ThreeModeClimateClicked();
	UFUNCTION() void OnRunQA6PhotosensitiveClampClicked();
	UFUNCTION() void OnRunQA7MidTransitionSaveClicked();
	UFUNCTION() void OnRunQA8LightSuppressionClicked();
	UFUNCTION() void OnRunQA9SensorSanitizationClicked();
	UFUNCTION() void OnRunQA10AllSuitesClicked();

private:
	struct FLocalizedTextEntry
	{
		TWeakObjectPtr<UTextBlock> TextWidget;
		FString ChineseText;
		FString EnglishText;
	};

	void RegisterLocalizedText(UTextBlock* InTextWidget, const FString& InChinese, const FString& InEnglish);
	UTextBlock* RegisterLocalizedButtonText(UButton* InButton, const FString& InChinese, const FString& InEnglish);
	void ApplyLocalizedStaticTexts();
	void SetLocalizedStatusFeedback(const FString& InChinese, const FString& InEnglish, const FLinearColor& InColor = FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));
	FString PickLang(const TCHAR* InChinese, const TCHAR* InEnglish) const { return bUseChinese ? FString(InChinese) : FString(InEnglish); }

	void PushContinuityAndSolarSettingsToServer();
	void PushSkyProfileSlidersToServer();
	void PushMockSensorSlidersToLocalSensor();

	UPROPERTY(Transient) TObjectPtr<USizeBox> TopBarSizeBox;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TelemetrySizeBox;
	UPROPERTY(Transient) TObjectPtr<USizeBox> ZoneJumpSizeBox;
	UPROPERTY(Transient) TObjectPtr<USizeBox> TabBarSizeBox;
	UPROPERTY(Transient) TObjectPtr<UWidgetSwitcher> ContentTabSwitcher;
	UPROPERTY(Transient) TArray<TObjectPtr<UBorder>> TabButtonBorders;

	// Header Telemetry Texts
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HeaderTitleText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TelemetryLine1Text;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TelemetryLine2Text;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TelemetryLine3Text;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> StatusFeedbackText;

	// Tab 0 Controls
	UPROPERTY(Transient) TObjectPtr<USlider> TimeOfDaySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TimeOfDayValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> ClockStartSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ClockStartValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> ClockStopSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ClockStopValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> FullDaySecondsSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FullDaySecondsValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> UpdateCadenceSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> UpdateCadenceValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> TimeSpeedSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TimeSpeedValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> ClockAdvancementCheck;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ActivePauseTokensText;

	// Tab 1 Controls
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ActiveCalendarModeSummaryText;
	UPROPERTY(Transient) TObjectPtr<USlider> FixedDaysCountSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FixedDaysCountValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RandomizeTownWeatherCheck;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> GeneratedSchedulePreviewText;

	// Tab 2 Controls
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ActiveClimateSourceSummaryText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> ContinuityEnabledCheck;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RequireCloudBridgeCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> DryMinSlotsSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> DryMinSlotsValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> PrecipMinSlotsSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> PrecipMinSlotsValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> SoftMaxSlotsSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SoftMaxSlotsValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> StayWeightSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> StayWeightValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> AbruptChanceSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AbruptChanceValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> CloudBridgeWeightSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CloudBridgeWeightValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> SolarLatitudeSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SolarLatitudeValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> SolarLongitudeSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SolarLongitudeValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> SolarTimeZoneSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SolarTimeZoneValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> SolarDSTCheck;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MarkovAuditReportText;

	// Tab 3 Controls
	UPROPERTY(Transient) TObjectPtr<USlider> TransitionSecondsSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TransitionSecondsValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> VisualsActiveCheck;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RealSunCheck;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RealMoonCheck;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> RealStarsCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> CloudCoverageSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CloudCoverageValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> CloudSpeedProfileSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CloudSpeedProfileValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> LayerHeightScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LayerHeightScaleValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> WispsOpacitySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WispsOpacityValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MoonScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MoonScaleValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> StarsIntensitySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> StarsIntensityValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> AuroraIntensitySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AuroraIntensityValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> FogExtinctionSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FogExtinctionValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MaxDustCoverageSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MaxDustCoverageValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> WindIntensitySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> WindIntensityValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> AbsorptionScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> AbsorptionScaleValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MaxSnowCoverageSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MaxSnowCoverageValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MaxMaterialWetnessSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MaxMaterialWetnessValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> LightningFlashScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LightningFlashScaleValueText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> BindingAuditReportText;

	// Tab 4 Controls
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LiveSensorReadoutText;
	UPROPERTY(Transient) TObjectPtr<USlider> SensorThrottleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SensorThrottleValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> MockSensorModeCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> MockTempSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MockTempValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MockWetnessSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MockWetnessValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MockRainHitSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MockRainHitValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MockWindSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MockWindValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> MockInteriorAlphaSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MockInteriorAlphaValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> FrostAlphaSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> FrostAlphaValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> HeatAlphaSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HeatAlphaValueText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ScalabilitySummaryText;
	UPROPERTY(Transient) TObjectPtr<USlider> ParticleDensityScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ParticleDensityScaleValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> VolumetricFogCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> VolumetricFogIntensitySlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> VolumetricFogIntensityValueText;
	UPROPERTY(Transient) TObjectPtr<USlider> CloudSpeedScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> CloudSpeedScaleValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> ReduceLightningFlashesCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> ScreenShakeScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ScreenShakeScaleValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> MaterialWeatherCheck;
	UPROPERTY(Transient) TObjectPtr<USlider> MaterialWetnessScaleSlider;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> MaterialWetnessScaleValueText;
	UPROPERTY(Transient) TObjectPtr<UCheckBox> TemperatureVisualsCheck;

	// Tab 5 Controls
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SaveSlotStatusText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> QAReportConsoleText;

	int32 CurrentTabIndex = 0;
	float SelectedTransitionSeconds = 6.0f;
	float TelemetryRefreshTimer = 0.0f;
	bool bSuppressProgrammaticCallbacks = false;
	bool bUseChinese = true;
	bool bHasLocalizedStatusFeedback = false;
	FString LastFeedbackString;
	FString LastFeedbackChinese;
	FString LastFeedbackEnglish;
	TArray<FLocalizedTextEntry> LocalizedTextEntries;
};
