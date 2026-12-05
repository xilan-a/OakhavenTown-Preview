// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_PingRadialWheelWidget.generated.h"

class APlayerController;
class SBorder;
class STextBlock;
class SConstraintCanvas;

/**
 * Core Zero-Blueprint 5-Sector Tactical Ping Radial Wheel Widget.
 * Hold hotkey (e.g. [V]), flick mouse toward one of the 5 sectors (Location, Danger, Item, Help, Acknowledge),
 * and release to fire a crosshair world ping; release inside WorldPingRadialDeadzonePx to cancel cleanly.
 */
UCLASS()
class MULTINETARCH_API UMNA_PingRadialWheelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UMNA_PingRadialWheelWidget(const FObjectInitializer& ObjectInitializer);

	/**
	 * Pure 5-sector radial angle classifier (0=Top Location, 1=TopRight Danger, 2=BottomRight Item, 3=BottomLeft Help, 4=TopLeft Acknowledge).
	 * Returns false and sets OutSectorIndex = -1 when CursorDeltaFromCenter is inside DeadzoneRadiusPx.
	 */
	UFUNCTION(BlueprintPure, Category = "MNA|Ping|UI")
	static bool EvaluateRadialWheelSelection(
		const FVector2D& CursorDeltaFromCenter,
		float DeadzoneRadiusPx,
		EMNA_PingType& OutSelectedType,
		int32& OutSectorIndex);

	static EMNA_PingType SectorIndexToPingType(int32 SectorIndex);

	/** Open wheel at screen center, lock camera look via UI input layer, and show mouse cursor */
	void OpenWheel(APlayerController* InOwningPC = nullptr);

	/** Update cursor delta directly (used both by NativeTick mouse polling and headless automation tests) */
	void UpdateCursorDelta(const FVector2D& InCursorDelta);

	/** Commit selection and close wheel; returns true if a valid sector outside deadzone was selected */
	bool CommitAndCloseWheel(EMNA_PingType& OutCommittedType);

	/** Cancel and close wheel without committing */
	void CancelWheel();

	bool IsWheelOpen() const { return bWheelOpen; }
	int32 GetSelectedSectorIndex() const { return SelectedSectorIndex; }
	EMNA_PingType GetHoveredPingType() const { return HoveredPingType; }
	const FString& GetCenterStatusText() const { return CachedCenterTitle; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	void RefreshVisualState(bool bForceRefresh = false);
	void RestoreTemporaryCursorState();

	static constexpr int32 NumSectors = 5;

	struct FSectorCardWidgets
	{
		TSharedPtr<SBorder> OuterAccentBorder;
		TSharedPtr<SBorder> InnerFillBorder;
		TSharedPtr<STextBlock> TitleText;
		TSharedPtr<STextBlock> SubtitleText;
	};

	TSharedPtr<SConstraintCanvas> WheelCanvas;
	TArray<FSectorCardWidgets> SectorWidgets;
	TSharedPtr<SBorder> CenterHubBorder;
	TSharedPtr<STextBlock> CenterTitleText;
	TSharedPtr<STextBlock> CenterHintText;

	TWeakObjectPtr<APlayerController> CachedWheelPC;
	FVector2D AnchorMousePosition = FVector2D::ZeroVector;
	FVector2D CurrentCursorDelta = FVector2D::ZeroVector;
	bool bWheelOpen = false;
	bool bPushedInputLayer = false;
	bool bTemporarilyShowedMouse = false;
	bool bTemporarilyIgnoredLook = false;
	int32 SelectedSectorIndex = -1;
	int32 LastRenderedSectorIndex = -2;
	EMNA_PingType HoveredPingType = EMNA_PingType::Location;
	FString CachedCenterTitle;
	FString CachedCenterHint;
};
