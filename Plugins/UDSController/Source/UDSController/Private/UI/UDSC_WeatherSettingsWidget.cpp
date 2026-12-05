// Copyright @Cooker Dev

#include "UI/UDSC_WeatherSettingsWidget.h"
#include "Data/UDSC_UserSettings.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/ExpandableArea.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "UDSC_WeatherSettingsWidget"

UUDSC_WeatherSettingsWidget::UUDSC_WeatherSettingsWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

void UUDSC_WeatherSettingsWidget::BindWidgetControlEvents()
{
	if (ParticleDensitySlider)
	{
		ParticleDensitySlider->OnValueChanged.RemoveAll(this);
		ParticleDensitySlider->OnValueChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleParticleDensitySliderChanged);
	}
	if (ParticleDensitySpinBox)
	{
		ParticleDensitySpinBox->OnValueChanged.RemoveAll(this);
		ParticleDensitySpinBox->OnValueChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleParticleDensitySpinBoxChanged);
	}
	if (EnableVolumetricFogCheckBox)
	{
		EnableVolumetricFogCheckBox->OnCheckStateChanged.RemoveAll(this);
		EnableVolumetricFogCheckBox->OnCheckStateChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleVolumetricFogToggled);
	}
	if (VolumetricFogIntensitySlider)
	{
		VolumetricFogIntensitySlider->OnValueChanged.RemoveAll(this);
		VolumetricFogIntensitySlider->OnValueChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleVolumetricFogIntensityChanged);
	}
	if (EnableMaterialWeatherCheckBox)
	{
		EnableMaterialWeatherCheckBox->OnCheckStateChanged.RemoveAll(this);
		EnableMaterialWeatherCheckBox->OnCheckStateChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleMaterialWeatherToggled);
	}
	if (CollisionQualityComboBox)
	{
		CollisionQualityComboBox->OnSelectionChanged.RemoveAll(this);
		CollisionQualityComboBox->OnSelectionChanged.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleCollisionQualityChanged);
	}

	if (QualityLowButton)
	{
		QualityLowButton->OnClicked.RemoveAll(this);
		QualityLowButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleQualityLowClicked);
	}
	if (QualityMediumButton)
	{
		QualityMediumButton->OnClicked.RemoveAll(this);
		QualityMediumButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleQualityMediumClicked);
	}
	if (QualityHighButton)
	{
		QualityHighButton->OnClicked.RemoveAll(this);
		QualityHighButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleQualityHighClicked);
	}
	if (QualityEpicButton)
	{
		QualityEpicButton->OnClicked.RemoveAll(this);
		QualityEpicButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleQualityEpicClicked);
	}

	if (ApplyButton)
	{
		ApplyButton->OnClicked.RemoveAll(this);
		ApplyButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleApplyClicked);
	}
	if (ResetDefaultsButton)
	{
		ResetDefaultsButton->OnClicked.RemoveAll(this);
		ResetDefaultsButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleResetDefaultsClicked);
	}
	if (CloseButton)
	{
		CloseButton->OnClicked.RemoveAll(this);
		CloseButton->OnClicked.AddDynamic(this, &UUDSC_WeatherSettingsWidget::HandleCloseClicked);
	}
}

void UUDSC_WeatherSettingsWidget::InitializeControlRanges()
{
	if (ParticleDensitySlider)
	{
		ParticleDensitySlider->SetMinValue(0.0f);
		ParticleDensitySlider->SetMaxValue(1.0f);
	}
	if (ParticleDensitySpinBox)
	{
		ParticleDensitySpinBox->SetMinValue(0.0f);
		ParticleDensitySpinBox->SetMaxValue(1.0f);
		ParticleDensitySpinBox->SetMinSliderValue(0.0f);
		ParticleDensitySpinBox->SetMaxSliderValue(1.0f);
	}
	if (VolumetricFogIntensitySlider)
	{
		VolumetricFogIntensitySlider->SetMinValue(0.0f);
		VolumetricFogIntensitySlider->SetMaxValue(2.0f);
	}
	if (CloudSpeedSlider)
	{
		CloudSpeedSlider->SetMinValue(0.0f);
		CloudSpeedSlider->SetMaxValue(5.0f);
	}
	if (ScreenShakeSlider)
	{
		ScreenShakeSlider->SetMinValue(0.0f);
		ScreenShakeSlider->SetMaxValue(2.0f);
	}
	if (MaterialWetnessSlider)
	{
		MaterialWetnessSlider->SetMinValue(0.0f);
		MaterialWetnessSlider->SetMaxValue(2.0f);
	}
}

void UUDSC_WeatherSettingsWidget::CachePresetButtonBaseColors()
{
	if (bHasCachedPresetButtonColors) return;

	const UButton* Buttons[4] = { QualityLowButton, QualityMediumButton, QualityHighButton, QualityEpicButton };
	bool bAnyValid = false;
	for (int32 Idx = 0; Idx < 4; ++Idx)
	{
		if (!Buttons[Idx]) continue;
		CachedUnselectedButtonColors[Idx] = Buttons[Idx]->GetBackgroundColor();
		bAnyValid = true;
	}
	if (bAnyValid) bHasCachedPresetButtonColors = true;
}

void UUDSC_WeatherSettingsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	InitializeControlRanges();
	CachePresetButtonBaseColors();
	BindWidgetControlEvents();

	if (CollisionQualityComboBox && CollisionQualityComboBox->GetOptionCount() == 0)
	{
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionOff", "关闭 (Off)").ToString());
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionLow", "低 (Low)").ToString());
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionHigh", "高 (High)").ToString());
	}
}

void UUDSC_WeatherSettingsWidget::NativeConstruct()
{
	Super::NativeConstruct();
	InitializeControlRanges();
	CachePresetButtonBaseColors();
	BindWidgetControlEvents();
	LoadSettings();
}

FReply UUDSC_WeatherSettingsWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		CloseSettingsWidget();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UUDSC_WeatherSettingsWidget::LoadSettings()
{
	const UUDSC_UserSettings* Settings = UUDSC_UserSettings::Get();
	if (!Settings) return;

	InitializeControlRanges();
	CachePresetButtonBaseColors();

	if (CollisionQualityComboBox && CollisionQualityComboBox->GetOptionCount() == 0)
	{
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionOff", "关闭 (Off)").ToString());
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionLow", "低 (Low)").ToString());
		CollisionQualityComboBox->AddOption(LOCTEXT("CollisionHigh", "高 (High)").ToString());
	}

	{
		TGuardValue<bool> UpdatingGuard(bUpdatingControls, true);

		if (ParticleDensitySlider) ParticleDensitySlider->SetValue(Settings->ParticleDensityScale);
		if (ParticleDensitySpinBox) ParticleDensitySpinBox->SetValue(Settings->ParticleDensityScale);
		if (EnableVolumetricFogCheckBox) EnableVolumetricFogCheckBox->SetIsChecked(Settings->bEnableVolumetricFog);
		if (VolumetricFogIntensitySlider)
		{
			VolumetricFogIntensitySlider->SetValue(Settings->VolumetricFogIntensity);
			VolumetricFogIntensitySlider->SetIsEnabled(Settings->bEnableVolumetricFog);
		}
		if (CloudSpeedSlider) CloudSpeedSlider->SetValue(Settings->CloudSpeedScale);
		if (ReduceLightningFlashesCheckBox) ReduceLightningFlashesCheckBox->SetIsChecked(Settings->bReduceLightningFlashes);
		if (ScreenShakeSlider) ScreenShakeSlider->SetValue(Settings->ScreenShakeScale);
		if (EnableMaterialWeatherCheckBox) EnableMaterialWeatherCheckBox->SetIsChecked(Settings->bEnableMaterialWeatherEffects);
		if (MaterialWetnessSlider)
		{
			MaterialWetnessSlider->SetValue(Settings->MaterialWetnessIntensity);
			MaterialWetnessSlider->SetIsEnabled(Settings->bEnableMaterialWeatherEffects);
		}
		if (EnableTemperatureVisualsCheckBox) EnableTemperatureVisualsCheckBox->SetIsChecked(Settings->bEnableTemperatureVisualEffects);

		if (CollisionQualityComboBox)
		{
			const int32 Index = FMath::Clamp(Settings->CollisionQuality, 0, 2);
			CollisionQualityComboBox->SetSelectedIndex(Index);
		}
	}

	if (AdvancedExpandableArea && Settings->DetectCurrentPreset() == EUDSC_WeatherQualityPreset::Custom && !AdvancedExpandableArea->GetIsExpanded())
	{
		AdvancedExpandableArea->SetIsExpanded(true);
	}

	RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::ApplySettings()
{
	UUDSC_UserSettings* MutableSettings = GetMutableDefault<UUDSC_UserSettings>();
	if (!MutableSettings) return;

	if (ParticleDensitySlider) MutableSettings->ParticleDensityScale = ParticleDensitySlider->GetValue();
	if (EnableVolumetricFogCheckBox) MutableSettings->bEnableVolumetricFog = EnableVolumetricFogCheckBox->IsChecked();
	if (VolumetricFogIntensitySlider) MutableSettings->VolumetricFogIntensity = VolumetricFogIntensitySlider->GetValue();
	if (CloudSpeedSlider) MutableSettings->CloudSpeedScale = CloudSpeedSlider->GetValue();
	if (ReduceLightningFlashesCheckBox) MutableSettings->bReduceLightningFlashes = ReduceLightningFlashesCheckBox->IsChecked();
	if (ScreenShakeSlider) MutableSettings->ScreenShakeScale = ScreenShakeSlider->GetValue();
	if (EnableMaterialWeatherCheckBox) MutableSettings->bEnableMaterialWeatherEffects = EnableMaterialWeatherCheckBox->IsChecked();
	if (MaterialWetnessSlider) MutableSettings->MaterialWetnessIntensity = MaterialWetnessSlider->GetValue();
	if (EnableTemperatureVisualsCheckBox) MutableSettings->bEnableTemperatureVisualEffects = EnableTemperatureVisualsCheckBox->IsChecked();

	if (CollisionQualityComboBox)
	{
		const int32 SelectedIdx = CollisionQualityComboBox->GetSelectedIndex();
		MutableSettings->CollisionQuality = (SelectedIdx != INDEX_NONE) ? SelectedIdx : 2;
	}

	MutableSettings->SaveUserSettings();

	if (UUDSC_ControlSubsystem* Subsystem = UUDSC_ControlSubsystem::Get(GetWorld()))
	{
		Subsystem->ApplyUserSettings(MutableSettings);
	}
}

void UUDSC_WeatherSettingsWidget::ResetToDefaults()
{
	UUDSC_UserSettings* MutableSettings = GetMutableDefault<UUDSC_UserSettings>();
	if (!MutableSettings) return;

	MutableSettings->ParticleDensityScale = 1.0f;
	MutableSettings->bEnableVolumetricFog = true;
	MutableSettings->VolumetricFogIntensity = 1.0f;
	MutableSettings->CloudSpeedScale = 1.0f;
	MutableSettings->bReduceLightningFlashes = false;
	MutableSettings->ScreenShakeScale = 1.0f;
	MutableSettings->bEnableMaterialWeatherEffects = true;
	MutableSettings->MaterialWetnessIntensity = 1.0f;
	MutableSettings->bEnableTemperatureVisualEffects = true;
	MutableSettings->CollisionQuality = 2;

	MutableSettings->SaveUserSettings();
	LoadSettings();

	if (UUDSC_ControlSubsystem* Subsystem = UUDSC_ControlSubsystem::Get(GetWorld()))
	{
		Subsystem->ApplyUserSettings(MutableSettings);
	}
}

void UUDSC_WeatherSettingsWidget::CloseSettingsWidget()
{
	if (bClosingWidget) return;
	TGuardValue<bool> ClosingGuard(bClosingWidget, true);

	if (OnRequestClose.IsBound())
	{
		OnRequestClose.Broadcast();
		OnClosed.Broadcast();
		return;
	}

	RemoveFromParent();
	if (APlayerController* PC = GetOwningPlayer())
	{
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(false);
	}
	OnClosed.Broadcast();
}

void UUDSC_WeatherSettingsWidget::HandleParticleDensitySliderChanged(float Value)
{
	if (bUpdatingControls) return;
	{
		TGuardValue<bool> UpdatingGuard(bUpdatingControls, true);
		if (ParticleDensitySpinBox) ParticleDensitySpinBox->SetValue(Value);
	}
	RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleParticleDensitySpinBoxChanged(float Value)
{
	if (bUpdatingControls) return;
	{
		TGuardValue<bool> UpdatingGuard(bUpdatingControls, true);
		if (ParticleDensitySlider) ParticleDensitySlider->SetValue(Value);
	}
	RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleVolumetricFogToggled(bool bIsChecked)
{
	if (bUpdatingControls) return;
	if (VolumetricFogIntensitySlider) VolumetricFogIntensitySlider->SetIsEnabled(bIsChecked);
	RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleVolumetricFogIntensityChanged(float Value)
{
	(void)Value;
	if (!bUpdatingControls) RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleMaterialWeatherToggled(bool bIsChecked)
{
	if (bUpdatingControls) return;
	if (MaterialWetnessSlider) MaterialWetnessSlider->SetIsEnabled(bIsChecked);
	RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleCollisionQualityChanged(FString SelectedItem, ESelectInfo::Type SelectionType)
{
	(void)SelectedItem;
	(void)SelectionType;
	if (!bUpdatingControls) RefreshPresetUI();
}

void UUDSC_WeatherSettingsWidget::HandleApplyClicked()
{
	ApplySettings();
}

void UUDSC_WeatherSettingsWidget::HandleResetDefaultsClicked()
{
	ResetToDefaults();
}

void UUDSC_WeatherSettingsWidget::HandleCloseClicked()
{
	CloseSettingsWidget();
}

void UUDSC_WeatherSettingsWidget::HandleQualityLowClicked() { ApplyPresetFromUI(EUDSC_WeatherQualityPreset::Low); }
void UUDSC_WeatherSettingsWidget::HandleQualityMediumClicked() { ApplyPresetFromUI(EUDSC_WeatherQualityPreset::Medium); }
void UUDSC_WeatherSettingsWidget::HandleQualityHighClicked() { ApplyPresetFromUI(EUDSC_WeatherQualityPreset::High); }
void UUDSC_WeatherSettingsWidget::HandleQualityEpicClicked() { ApplyPresetFromUI(EUDSC_WeatherQualityPreset::Epic); }

void UUDSC_WeatherSettingsWidget::ApplyPresetFromUI(EUDSC_WeatherQualityPreset Preset)
{
	if (Preset == EUDSC_WeatherQualityPreset::Custom) return;

	UUDSC_UserSettings* PresetScratch = NewObject<UUDSC_UserSettings>(GetTransientPackage());
	if (!PresetScratch) return;
	PresetScratch->ApplyQualityPreset(Preset);

	// Update ONLY the 5 graphics preset controls so unsaved accessibility/cloud/wetness edits are preserved.
	{
		TGuardValue<bool> UpdatingGuard(bUpdatingControls, true);
		if (ParticleDensitySlider) ParticleDensitySlider->SetValue(PresetScratch->ParticleDensityScale);
		if (ParticleDensitySpinBox) ParticleDensitySpinBox->SetValue(PresetScratch->ParticleDensityScale);
		if (EnableVolumetricFogCheckBox) EnableVolumetricFogCheckBox->SetIsChecked(PresetScratch->bEnableVolumetricFog);
		if (VolumetricFogIntensitySlider)
		{
			VolumetricFogIntensitySlider->SetValue(PresetScratch->VolumetricFogIntensity);
			VolumetricFogIntensitySlider->SetIsEnabled(PresetScratch->bEnableVolumetricFog);
		}
		if (CollisionQualityComboBox)
		{
			CollisionQualityComboBox->SetSelectedIndex(FMath::Clamp(PresetScratch->CollisionQuality, 0, 2));
		}
		if (EnableMaterialWeatherCheckBox) EnableMaterialWeatherCheckBox->SetIsChecked(PresetScratch->bEnableMaterialWeatherEffects);
		if (MaterialWetnessSlider) MaterialWetnessSlider->SetIsEnabled(PresetScratch->bEnableMaterialWeatherEffects);
	}

	RefreshPresetUI();
	// 菜单背景就是游戏画面，点预设立即生效，玩家能直接看到变化。
	ApplySettings();
}

void UUDSC_WeatherSettingsWidget::RefreshPresetUI()
{
	CachePresetButtonBaseColors();

	// 用控件当前的值判断，而不是已保存的设置：玩家拖动滑块的瞬间就会跳到“自定义”。
	const UUDSC_UserSettings* Settings = UUDSC_UserSettings::Get();
	const float Particle = ParticleDensitySlider ? ParticleDensitySlider->GetValue() : (Settings ? Settings->ParticleDensityScale : 1.0f);
	const bool bFog = EnableVolumetricFogCheckBox ? EnableVolumetricFogCheckBox->IsChecked() : (Settings ? Settings->bEnableVolumetricFog : true);
	const float FogIntensity = VolumetricFogIntensitySlider ? VolumetricFogIntensitySlider->GetValue() : (Settings ? Settings->VolumetricFogIntensity : 1.0f);
	int32 Collision = Settings ? Settings->CollisionQuality : 2;
	if (CollisionQualityComboBox && CollisionQualityComboBox->GetSelectedIndex() != INDEX_NONE) Collision = CollisionQualityComboBox->GetSelectedIndex();
	const bool bMaterial = EnableMaterialWeatherCheckBox ? EnableMaterialWeatherCheckBox->IsChecked() : (Settings ? Settings->bEnableMaterialWeatherEffects : true);

	const EUDSC_WeatherQualityPreset Detected = UUDSC_UserSettings::DetectPresetFromValues(Particle, bFog, FogIntensity, Collision, bMaterial);
	if (QualitySummaryText) QualitySummaryText->SetText(UUDSC_UserSettings::GetQualityPresetSummary(Detected));

	const FLinearColor Selected(0.15f, 0.45f, 0.95f, 1.0f);
	UButton* Buttons[4] = { QualityLowButton, QualityMediumButton, QualityHighButton, QualityEpicButton };
	const EUDSC_WeatherQualityPreset Presets[4] = {
		EUDSC_WeatherQualityPreset::Low,
		EUDSC_WeatherQualityPreset::Medium,
		EUDSC_WeatherQualityPreset::High,
		EUDSC_WeatherQualityPreset::Epic
	};

	for (int32 Idx = 0; Idx < 4; ++Idx)
	{
		if (!Buttons[Idx]) continue;
		Buttons[Idx]->SetBackgroundColor(Detected == Presets[Idx] ? Selected : CachedUnselectedButtonColors[Idx]);
	}
}

#undef LOCTEXT_NAMESPACE
