// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/SoftObjectPath.h"
#include "AOC_CodexPreviewStage.generated.h"

class UAnimSequenceBase;
class UDirectionalLightComponent;
class UOC_CodexEntryData;
class UPrimitiveComponent;
class USceneCaptureComponent2D;
class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UStreamableRenderAsset;
class UTextureRenderTarget2D;
struct FStreamableHandle;

/**
 * 3D inspection capture studio for Codex entries.
 * Features show-only & view-channel isolation, isolated 3-point studio lighting,
 * zero-tick camera orbit pivot, async asset streaming, and automatic mesh framing.
 */
UCLASS(BlueprintType, Blueprintable)
class OMNICODEX_API AOC_CodexPreviewStage : public AActor
{
	GENERATED_BODY()

public:
	AOC_CodexPreviewStage();
	virtual ~AOC_CodexPreviewStage() override;

	/** Sets the entry data to preview in 3D, streaming its 3D preview fragment asynchronously if needed. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void SetPreviewEntry(const UOC_CodexEntryData* EntryData);

	/** Automatically calculates optimal camera distance and centers pivot on the active mesh bounds. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void UpdateAutoFraming();

	/** Orbit rotates preview camera around the focused preview mesh (works instantaneously even when game is paused). */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void RotatePreview(float PitchDelta, float YawDelta);

	/** Zooms preview camera in/out by adjusting the camera offset from the orbit pivot. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void ZoomPreview(float ZoomDelta);

	/** Requests a deferred single-frame scene capture to the assigned render target. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void RequestCaptureUpdate();

	/** Triggers an immediate synchronous scene capture when the caller requires same-frame render target output. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void CapturePreviewImmediate();

	/** Sets the render target for the capture component. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void SetRenderTarget(UTextureRenderTarget2D* InRenderTarget);

	/** Returns the currently assigned render target. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	UTextureRenderTarget2D* GetRenderTarget() const;

	/** Cancels pending streaming, clears current preview meshes/lights, and clears the render target. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void ClearPreview();

	/** Applies active PreviewStage feature config (enabled gate, lighting scale, shadows, idle anim, framing scale). */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Preview")
	void ApplyStageSettings();

	/** Returns the currently active primitive component (StaticMesh or SkeletalMesh). */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	UPrimitiveComponent* GetActiveMeshComponent() const;

	/** Returns the zero-tick camera orbit pivot component. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	USceneComponent* GetCameraPivot() const { return CameraPivot; }

	/** Returns the current camera distance from the orbit pivot. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	float GetCurrentArmLength() const { return CurrentArmLength; }

	/** Returns the current relative rotation of the camera orbit pivot. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	FRotator GetCameraPivotRotation() const;

	/** Returns true while an asynchronous preview asset load is currently in flight. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Preview")
	bool IsPreviewLoading() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> StageRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneComponent> CameraPivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USceneCaptureComponent2D> CaptureComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PreviewStaticMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USkeletalMeshComponent> PreviewSkeletalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UDirectionalLightComponent> KeyLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UDirectionalLightComponent> FillLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UDirectionalLightComponent> RimLight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preview", meta = (ClampMin = "1.0"))
	float MinArmLength = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preview", meta = (ClampMin = "1.0"))
	float MaxArmLength = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preview", meta = (ClampMin = "1.0"))
	float DefaultArmLength = 300.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(Transient)
	float CurrentDistanceMultiplier = 1.2f;

	UPROPERTY(Transient)
	float CurrentArmLength = 300.0f;

private:
	bool CanRenderPreview() const;
	void CaptureBaseLightIntensities();
	void ConfigureCaptureIsolation();
	void ConfigureLightIsolation(UDirectionalLightComponent* Light) const;
	void SetStageLightsVisible(bool bVisible);
	void SetCurrentArmLength(float NewArmLength);
	void UpdateCaptureCadence();
	void CancelActiveStreaming();
	void ApplyLoadedPreviewAssets(uint64 RequestId, UStreamableRenderAsset* RenderAsset, UAnimSequenceBase* IdleAnim, const FTransform& MeshTransform);
	void OnPreviewAssetsLoaded(uint64 RequestId, FSoftObjectPath MeshPath, FSoftObjectPath IdleAnimPath, FTransform MeshTransform);
	void ClearRenderTargetSurface();

	UPROPERTY(Transient)
	float BaseKeyLightIntensity = 3.0f;

	UPROPERTY(Transient)
	float BaseFillLightIntensity = 1.2f;

	UPROPERTY(Transient)
	float BaseRimLightIntensity = 2.5f;

	UPROPERTY(Transient)
	bool bBaseLightIntensitiesCaptured = false;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> CurrentIdleAnimation = nullptr;

	TSharedPtr<FStreamableHandle> ActiveStreamingHandle;
	uint64 PreviewRequestId = 0;
	FSoftObjectPath PendingMeshPath;
	FSoftObjectPath PendingIdleAnimPath;
};
