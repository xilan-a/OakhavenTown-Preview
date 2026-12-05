// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "MNA_NetHealthWidget.generated.h"

class SBorder;
class STextBlock;

/**
 * Core Top-Right Adaptive Weak-Network Warning HUD Widget.
 * Driven by a single FTimerHandle (cleaned up in NativeDestruct). Top-level widget stays SelfHitTestInvisible
 * while only OuterAccentBorder collapses when Good, preventing Collapsed-no-Tick stalls and dynamically avoiding UMNA_LobbyHUDWidget.
 */
UCLASS()
class MULTINETARCH_API UMNA_NetHealthWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_NetHealthWidget(const FObjectInitializer& ObjectInitializer);

	/** Headless-safe snapshot evaluation & visibility update */
	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics|UI")
	void ApplyNetHealthSnapshot(const FMNA_NetHealthSnapshot& InSnapshot);

	/** Sample owning local PlayerController connection immediately */
	UFUNCTION(BlueprintCallable, Category = "MNA|Diagnostics|UI")
	void RefreshNetHealthNow();

	const FMNA_NetHealthSnapshot& GetLastSnapshot() const { return LastSnapshot; }
	const FString& GetDisplayedBadgeText() const { return CachedBadgeText; }
	const FString& GetDisplayedMetricsText() const { return CachedMetricsText; }
	int32 GetLitSignalBarCount() const { return CachedLitBarCount; }
	bool IsAlertBadgeVisible() const { return bCachedAlertBadgeVisible; }
	bool IsNetHealthCardVisible() const { return bIndicatorVisible; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	bool ShouldAvoidLobbyHUDCard() const;
	void SyncSlateVisuals();

	TSharedPtr<SConstraintCanvas> RootCanvas;
	SConstraintCanvas::FSlot* CardCanvasSlot = nullptr;
	TSharedPtr<SBorder> OuterAccentBorder;
	TSharedPtr<SBorder> SignalBarBorders[4];
	TSharedPtr<SBorder> AlertBadgeBorder;
	TSharedPtr<STextBlock> AlertBadgeTextBlock;
	TSharedPtr<STextBlock> BadgeTextBlock;
	TSharedPtr<STextBlock> MetricsTextBlock;

	FTimerHandle SampleTimerHandle;
	FMNA_NetHealthSnapshot LastSnapshot;
	FString CachedBadgeText;
	FString CachedMetricsText;
	FLinearColor CachedAccentColor = FLinearColor(0.16f, 0.85f, 0.50f, 1.0f);
	int32 CachedLitBarCount = 4;
	bool bCachedAlertBadgeVisible = false;
	bool bIndicatorVisible = false;
	float LastSampledPingMs = -1.0f;
	float SmoothedJitterMs = 0.0f;
	EMNA_NetSimPreset LastSampledSimPreset = EMNA_NetSimPreset::Off;
};
