// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/WidgetComponent.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_WorldPingActor.generated.h"

class UStaticMeshComponent;
class APawn;
class SBorder;
class STextBlock;
struct FStreamableHandle;

/**
 * Headless-safe 3D Slate label component used by AMNA_WorldPingActor inside core MultiNetArch.
 */
UCLASS()
class MULTINETARCH_API UMNA_WorldPingCardComponent : public UWidgetComponent
{
	GENERATED_BODY()

public:
	UMNA_WorldPingCardComponent();

	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	void SetPingCardContent(
		const FString& InHeaderTitle,
		const FString& InSublineText,
		const FString& InDistanceStatus,
		const FLinearColor& InAccentColor);

	void FaceViewerCamera();

	const FString& GetHeaderTitleText() const { return CachedHeader; }
	const FString& GetSublineText() const { return CachedSubline; }
	const FString& GetDistanceStatusText() const { return CachedStatus; }

protected:
	void EnsureSlateCardBuilt();
	void ApplyCachedVisuals();

	TSharedPtr<SBorder> OuterBorder;
	TSharedPtr<SBorder> TopAccentBar;
	TSharedPtr<STextBlock> HeaderTextBlock;
	TSharedPtr<STextBlock> SublineTextBlock;
	TSharedPtr<STextBlock> StatusTextBlock;

	FString CachedHeader;
	FString CachedSubline;
	FString CachedStatus;
	FLinearColor CachedAccent = FLinearColor(0.122f, 0.839f, 1.0f, 1.0f);
	bool bHasAppliedContent = false;
};

/**
 * Core client-local 3D Tactical World Ping Beacon Actor in MultiNetArch.
 * Automatically spawned and reconciled on clients/listen-server by UMNA_LobbyStateComponent when bAutoSpawnWorldPingActors = true.
 * Renders configurable FMNA_WorldPingTypeStyle shapes/meshes, vibrant tints, animated silhouettes, and 0.0m capsule-accurate distance.
 */
UCLASS(BlueprintType)
class MULTINETARCH_API AMNA_WorldPingActor : public AActor
{
	GENERATED_BODY()

public:
	AMNA_WorldPingActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Apply/refresh ping data and configured visual style */
	void UpdateFromPingItemAndStyle(
		const FMNA_WorldPingItem& InPingItem,
		const FMNA_WorldPingTypeStyle& InStyle,
		double CurrentWorldTime);

	/** Compute surface-to-ping distance in meters from a Pawn's vertical capsule segment (0.0m when touching floor or chest-high wall) */
	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	static float ComputePingDistanceMetersForPawn(const APawn* ViewerPawn, const FVector& PingWorldLocation);

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	int32 GetTrackedPingId() const { return TrackedPingId; }

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	const FString& GetTrackedSenderStableId() const { return TrackedSenderStableId; }

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	EMNA_PingType GetTrackedPingType() const { return TrackedPingType; }

	UFUNCTION(BlueprintPure, Category = "MNA|Ping")
	EMNA_PingVisualShape GetAppliedVisualShape() const { return AppliedShapePreset; }

	int32 GetVisibleShapeComponentMask() const;
	FString GetDisplayedHeaderText() const;
	FString GetDisplayedStatusText() const;

protected:
	void ApplyVisualStyle(const FMNA_WorldPingTypeStyle& InStyle);
	void ApplyResolvedVisualStyle(const FMNA_WorldPingTypeStyle& InStyle, UStaticMesh* LoadedCustomMesh, UMaterialInterface* LoadedCustomMat);
	void HandleCustomAssetsLoaded();
	void CancelPendingCustomAssetLoad();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<USceneComponent> ShapePivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> GroundRingMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> LocationConeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> DangerBarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> DangerDotMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> ItemDiamondMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> HelpCrossVerticalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> HelpCrossHorizontalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> AckFlagPoleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> AckFlagBannerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> AckFlagTopSphereMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> SphereBeaconMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UStaticMeshComponent> CustomShapeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Ping")
	TObjectPtr<UMNA_WorldPingCardComponent> PingCardComp;

private:
	int32 TrackedPingId = 0;
	FString TrackedSenderStableId;
	EMNA_PingType TrackedPingType = EMNA_PingType::Location;
	EMNA_PingVisualShape AppliedShapePreset = EMNA_PingVisualShape::DownwardCone;

	// Raw requested style fields used for dirty checks (never compared against fallback-overridden AppliedShapePreset)
	EMNA_PingVisualShape RequestedShapePreset = EMNA_PingVisualShape::DownwardCone;
	FLinearColor RequestedThemeColor = FLinearColor::White;
	FSoftObjectPath RequestedCustomMeshPath;
	FSoftObjectPath RequestedCustomMatPath;
	FVector RequestedMeshScale = FVector::OneVector;
	float RequestedBeaconScale = 1.0f;
	float RequestedLabelHeightOffset = 368.0f;
	bool bRequestedShowGroundRing = true;
	FMNA_WorldPingTypeStyle CachedRequestedStyle;

	TSharedPtr<FStreamableHandle> CustomAssetLoadHandle;
	TSet<FSoftObjectPath> AttemptedNonStreamableAssetPaths;

	bool bHasAppliedInitialStyle = false;
	bool bHasRefreshedCardOnce = false;
	double LastCardRefreshWallTime = -1.0;
	float AnimationElapsedSeconds = 0.0f;
};
