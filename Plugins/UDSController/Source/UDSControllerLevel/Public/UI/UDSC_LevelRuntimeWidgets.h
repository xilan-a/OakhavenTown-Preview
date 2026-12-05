// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/UDSC_CalendarForecastWidget.h"
#include "UI/UDSC_WeatherSettingsWidget.h"
#include "UDSC_LevelRuntimeWidgets.generated.h"

class UTextBlock;
class UBorder;
class UCanvasPanel;

/**
 * Pure-C++ HUD Widget for UDSCLevel displaying real-time Time/Calendar/Weather/Sensor telemetry,
 * hotkey instructions, center reticle, interaction prompt, action toast, and thermal screen vignette.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API UUDSC_LevelHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	void ShowActionToast(const FString& InMessage, const FLinearColor& InColor = FLinearColor(0.2f, 0.9f, 0.55f, 1.0f));
	void SetInteractionPrompt(const FString& InPrompt);
	void SetCrosshairVisible(bool bVisible, bool bHighlighted);
	void RefreshLanguage(bool bInUseChinese);
	void RefreshTelemetryNow();

	FString GetTopTelemetryString() const;
	FString GetCurrentZoneGuideString() const;
	int32 GetCurrentDetectedZoneIndex() const { return CachedZoneIndex; }
	FString GetLastToastMessage() const { return LastToastString; }
	bool IsCrosshairVisible() const { return bCrosshairVisible; }
	bool IsCrosshairHighlighted() const { return bCrosshairHighlighted; }

	static int32 DetectZoneIndexAtLocation(const FVector& WorldLoc);
	static FString BuildZoneGuideString(int32 ZoneIndex, bool bInUseChinese);

private:
	void RefreshZoneGuideForLocation(const FVector& WorldLoc, bool bForceUpdate = false);

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TopBarPrimaryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TopBarSecondaryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HotkeyGuideText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ZoneGuideText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> CrosshairDotBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CrosshairDotText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> InteractPromptBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> InteractPromptText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> SleepConsensusBannerBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> SleepConsensusBannerText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> ToastBannerBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ToastBannerText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> ThermalOverlayBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ThermalStatusText;

	FString LastToastString;
	float ToastRemainingSeconds = 0.0f;
	float TelemetryTimer = 0.0f;
	int32 CachedZoneIndex = 0;
	bool bUseChinese = true;
	bool bCrosshairVisible = true;
	bool bCrosshairHighlighted = false;
};

/**
 * Pure-C++ Calendar Forecast Widget subclass that constructs all 22 protected BindWidget
 * controls in RebuildWidget() without requiring any Widget Blueprint (.uasset).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API UUDSC_LevelCalendarForecastWidget : public UUDSC_CalendarForecastWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** Refreshes header button labels and forecast cards when user toggles display language. */
	void RefreshLanguage(bool bInUseChinese);

	/** Verify all 22 BindWidget pointers are non-null (used by UDSCLevel automation tests). */
	bool AreAllBoundWidgetsValid() const;
	UBorder* GetModalCard() const { return ModalCardBorder; }

protected:
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UBorder> ModalCardBorder;
};

/**
 * Pure-C++ Weather Settings Widget subclass that constructs all 19 protected BindWidget
 * controls in RebuildWidget() without requiring any Widget Blueprint (.uasset).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API UUDSC_LevelWeatherSettingsWidget : public UUDSC_WeatherSettingsWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	/** Refreshes title and button labels when user toggles display language. */
	void RefreshLanguage(bool bInUseChinese);

	/** Verify all 19 BindWidget pointers are non-null (used by UDSCLevel automation tests). */
	bool AreAllBoundWidgetsValid() const;
	UBorder* GetModalCard() const { return ModalCardBorder; }

protected:
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	UFUNCTION()
	UWidget* HandleGenerateCollisionQualityItem(FString Item);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> GeneratedComboOptionWidgets;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> ModalCardBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ModalTitleLabel;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> AdvancedHeaderLabel;
};
