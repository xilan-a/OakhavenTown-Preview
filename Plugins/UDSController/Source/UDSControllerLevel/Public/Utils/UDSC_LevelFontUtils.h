// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "Fonts/SlateFontInfo.h"
#include "UDSC_LevelFontUtils.generated.h"

class AActor;
class UTextRenderComponent;

/**
 * One-sided 3D world-space text widget component for UDSCLevel.
 * When bBillboardToCamera is true, rotates +X toward the local player camera every frame so floating
 * overhead labels are readable from 360 degrees and never render mirrored/backwards.
 * When bBillboardToCamera is false, stays aligned to its parent flat signboard with backface culling enabled.
 */
UCLASS(Transient, NotBlueprintable)
class UDSCONTROLLERLEVEL_API UUDSC_LevelWorldTextWidgetComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	UUDSC_LevelWorldTextWidgetComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, enum ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void SetBillboardToCamera(bool bInBillboard, float InMaxPitchDegrees = 24.0f);
	bool IsBillboardingToCamera() const { return bBillboardToCamera; }

	void UpdateBillboardFacing();
	void UpdateBillboardFacingToLocation(const FVector& CameraLocation);

	static FRotator ComputeBillboardWorldRotation(
		const FVector& WidgetLocation,
		const FVector& CameraLocation,
		float MaxPitchDegrees = 24.0f);

private:
	bool bBillboardToCamera = true;
	float MaxBillboardPitchDegrees = 24.0f;
};

/**
 * Helper utility to configure 3D text components and Slate fonts with Chinese glyph support
 * in the UDSCLevel showcase without polluting core UDSController runtime classes.
 */
struct UDSCONTROLLERLEVEL_API FUDSC_LevelFontUtils
{
	/**
	 * Configure a 3D TextRenderComponent and attach a one-sided high-DPI Slate WidgetComponent.
	 * @param bBillboardToCamera True for floating overhead labels (rotates +X toward camera); false for flat signboards.
	 * @param bForceCreateInTests True in dedicated automation tests to instantiate the widget component when unattended.
	 */
	static UUDSC_LevelWorldTextWidgetComponent* SetupChinese3DText(
		UTextRenderComponent* TextComp,
		AActor* OwnerActor = nullptr,
		bool bBillboardToCamera = true,
		bool bForceCreateInTests = false);

	/** Return a SlateFontInfo using NotoSansSC-Black if available, falling back to core Engine fonts. */
	static FSlateFontInfo GetLevelFont(int32 Size = 12, FName TypefaceName = TEXT("Regular"));

	/** Release cached transient runtime font references on module shutdown. */
	static void ShutdownFontCaches();

	/** Canonical localized display name for weather preset IDs across UDSControllerLevel. */
	static FString LocalizeWeatherPresetName(FName WeatherId, bool bUseChinese);

	/** Canonical localized display name for season IDs across UDSControllerLevel. */
	static FString LocalizeSeasonName(FName SeasonId, bool bUseChinese);
};
