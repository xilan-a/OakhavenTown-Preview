// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/SlateEnums.h"
#include "Data/UDSC_UserSettings.h"
#include "UDSC_WeatherSettingsWidget.generated.h"

class USlider;
class USpinBox;
class UCheckBox;
class UComboBoxString;
class UButton;
class UTextBlock;
class UExpandableArea;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FUDSC_OnWeatherSettingsClosed);

/**
 * Client-side user settings widget for Ultra Dynamic Sky and Weather scalability & accessibility.
 * Binds directly to UUDSC_UserSettings and applies changes through UUDSC_ControlSubsystem.
 */
UCLASS(BlueprintType, Blueprintable)
class UDSCONTROLLER_API UUDSC_WeatherSettingsWidget : public UUserWidget
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FUDSC_TimeWeather_WeatherSettingsWidgetSyncTest;
#endif

public:
	explicit UUDSC_WeatherSettingsWidget(const FObjectInitializer& ObjectInitializer);

	/** Reads current settings from UUDSC_UserSettings and initializes all widget controls. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Settings")
	void LoadSettings();

	/** Applies widget control values into UUDSC_UserSettings, validates, saves config, and syncs UDS/UDW. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Settings")
	void ApplySettings();

	/** Resets all settings to their project defaults and refreshes controls. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Settings")
	void ResetToDefaults();

	/** Closes the settings widget. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Settings")
	void CloseSettingsWidget();

	/** Read-only notification fired whenever the settings widget closes. */
	UPROPERTY(BlueprintAssignable, Category="UDSC|Settings|Events")
	FUDSC_OnWeatherSettingsClosed OnClosed;

	/** Native close-ownership delegate: when bound, the owning controller/menu handles hiding and input mode. */
	FSimpleMulticastDelegate OnRequestClose;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	void BindWidgetControlEvents();
	void InitializeControlRanges();
	void CachePresetButtonBaseColors();

	// --------------------------------------------------------------------------------------------
	// BindWidget Variables (Strictly BindWidget)
	// --------------------------------------------------------------------------------------------

	// Quality presets (one click sets particles / volumetric fog / collision / surface effects)
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UButton> QualityLowButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UButton> QualityMediumButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UButton> QualityHighButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UButton> QualityEpicButton;

	/** One-line description of what the current preset enables. */
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UTextBlock> QualitySummaryText;

	/** Collapsed by default; holds all the fine-grained controls below. */
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Quality")
	TObjectPtr<UExpandableArea> AdvancedExpandableArea;

	// Scalability Controls
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<USlider> ParticleDensitySlider;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<USpinBox> ParticleDensitySpinBox;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<UComboBoxString> CollisionQualityComboBox;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<UCheckBox> EnableVolumetricFogCheckBox;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<USlider> VolumetricFogIntensitySlider;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Scalability")
	TObjectPtr<USlider> CloudSpeedSlider;

	// Accessibility Controls
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Accessibility")
	TObjectPtr<UCheckBox> ReduceLightningFlashesCheckBox;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Accessibility")
	TObjectPtr<USlider> ScreenShakeSlider;

	// Surface & Camera Controls
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Surface")
	TObjectPtr<UCheckBox> EnableMaterialWeatherCheckBox;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Surface")
	TObjectPtr<USlider> MaterialWetnessSlider;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Camera")
	TObjectPtr<UCheckBox> EnableTemperatureVisualsCheckBox;

	// Actions
	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Actions")
	TObjectPtr<UButton> ApplyButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Actions")
	TObjectPtr<UButton> ResetDefaultsButton;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="UDSC|Settings|Actions")
	TObjectPtr<UButton> CloseButton;

private:
	UFUNCTION()
	void HandleParticleDensitySliderChanged(float Value);

	UFUNCTION()
	void HandleParticleDensitySpinBoxChanged(float Value);

	UFUNCTION()
	void HandleVolumetricFogToggled(bool bIsChecked);

	UFUNCTION()
	void HandleVolumetricFogIntensityChanged(float Value);

	UFUNCTION()
	void HandleMaterialWeatherToggled(bool bIsChecked);

	UFUNCTION()
	void HandleCollisionQualityChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	void HandleQualityLowClicked();

	UFUNCTION()
	void HandleQualityMediumClicked();

	UFUNCTION()
	void HandleQualityHighClicked();

	UFUNCTION()
	void HandleQualityEpicClicked();

	/** Applies a preset immediately (updates the 5 graphics preset controls while preserving unsaved accessibility/cloud/wetness edits). */
	void ApplyPresetFromUI(EUDSC_WeatherQualityPreset Preset);

	/** Re-detects which preset the controls currently match and refreshes the summary text / button highlight. */
	void RefreshPresetUI();

	UFUNCTION()
	void HandleApplyClicked();

	UFUNCTION()
	void HandleResetDefaultsClicked();

	UFUNCTION()
	void HandleCloseClicked();

	bool bUpdatingControls = false;
	bool bClosingWidget = false;
	bool bHasCachedPresetButtonColors = false;
	FLinearColor CachedUnselectedButtonColors[4] = {
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f),
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f),
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f),
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f)
	};
};
