// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "MNA_WorldPingOverlayWidget.generated.h"

class SBorder;
class STextBlock;
class UMNA_LobbyStateComponent;

/**
 * Pure screen-edge projection result for 3D World Ping off-screen directional guidance.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_PingScreenProjectionResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping|UI")
	bool bIsOffScreen = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping|UI")
	bool bIsBehindCamera = false;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping|UI")
	FVector2D ClampedScreenPosition = FVector2D::ZeroVector;

	/** Screen-space direction angle in degrees (-180..180, 0 = Right, -90 = Up, 90 = Down, +-180 = Left) */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Ping|UI")
	float ArrowAngleDegrees = 0.0f;
};

/**
 * Core 2D Off-Screen World Ping Directional Edge Overlay Widget.
 * Clamps off-screen and behind-camera 3D tactical pings onto the viewport safe margin with theme-colored directional arrows and capsule-accurate distances.
 */
UCLASS()
class MULTINETARCH_API UMNA_WorldPingOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_WorldPingOverlayWidget(const FObjectInitializer& ObjectInitializer);

	/**
	 * Pure math camera-to-viewport edge projection (behind-camera safe, zero inverted X/Y bug).
	 * Separates genuine off-screen detection ([0, ViewW] x [0, ViewH]) from EdgeMarginPx safe-border clamping.
	 */
	UFUNCTION(BlueprintPure, Category = "MNA|Ping|UI")
	static FMNA_PingScreenProjectionResult ComputePingEdgeProjection(
		const FVector& CameraLocation,
		const FRotator& CameraRotation,
		float HorizontalFOVDegrees,
		const FVector2D& ViewportSize,
		float EdgeMarginPx,
		const FVector& PingWorldLocation);

	/** Convert screen-space angle (-180..180) to 8-way tactical arrow glyph */
	static FString ResolveDirectionalArrowGlyph(float AngleDegrees);

	/** Refresh indicators immediately for the owning local PlayerController */
	void RefreshIndicatorsNow();

	int32 GetLastVisibleIndicatorCount() const { return LastVisibleIndicatorCount; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	void HideAllIndicatorSlots();

	static constexpr int32 MaxIndicatorSlots = 16;

	struct FIndicatorSlotWidgets
	{
		SConstraintCanvas::FSlot* CanvasSlot = nullptr;
		TSharedPtr<SBorder> PillBorder;
		TSharedPtr<STextBlock> ArrowText;
		TSharedPtr<STextBlock> LabelText;
		TSharedPtr<STextBlock> DistanceText;
		FString LastArrowStr;
		FString LastLabelStr;
		FString LastDistanceStr;
	};

	TWeakObjectPtr<UMNA_LobbyStateComponent> CachedLobbyState;
	TSharedPtr<SConstraintCanvas> RootCanvas;
	TArray<FIndicatorSlotWidgets> IndicatorSlots;
	int32 LastVisibleIndicatorCount = 0;
	bool bHasAnyVisibleIndicators = false;
};
