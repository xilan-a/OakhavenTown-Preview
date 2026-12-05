// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "UDSC_LevelArenaBuilder.generated.h"

class APlayerStart;

/**
 * Procedural 8-Zone Showcase & QA Testbed Arena Builder for UDSCController.
 * Constructs all floors, walls, bilingual 3D signboards, interactive pedestals,
 * teleport pillars, 3D calendar notice boards, clock event tower, physical shelter pavilion,
 * beds, outdoor/sheltered fire braziers, auto-watered crop plot, thermal step-pads, and conflicting light test rig in C++.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelArenaBuilder : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelArenaBuilder();

	virtual void BeginPlay() override;

	/** Builds static collision floors, walkways, observatory deck, and spaced PlayerStarts (safe & idempotent on Server + Clients). */
	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Arena")
	void BuildStaticArenaGeometry();

	/** Guarantees solid collision floors exist immediately on any world (Server or Client) before replicated actors settle. */
	static void EnsureStaticArenaFloorsForWorld(UWorld* World);

	/** Ensures 4 spaced non-overlapping APlayerStart actors exist on solid plaza ground before Pawn spawning. */
	void EnsureSpacedPlayerStarts();

	/** Builds replicated interactive exhibits on Authority (Server / Standalone). */
	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Arena")
	void BuildAuthorityInteractiveActors();

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "UDSCLevel|Arena")
	void BuildShowcaseArena();

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "UDSCLevel|Arena")
	void ClearShowcaseArena();

	void RefreshArenaLanguage(bool bUseChinese);
	static void RefreshWorldArenaLanguage(UWorld* World, bool bUseChinese);

	static FVector GetZoneCenter(int32 ZoneIndex);
	static FTransform GetZoneTeleportTransform(int32 ZoneIndex, FString& OutLabelZh, FString& OutLabelEn);

#if WITH_EDITOR
	/** Explicit editor helper to regenerate /UDSController/UDSCLevel/L_UDSC_Showcase.umap cleanly (never called by ProductFilter tests). */
	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Arena")
	static bool RegenerateShowcaseMap();

	static bool RegenerateShowcaseMapAsset(FString* OutError = nullptr);
#endif

	int32 GetSpawnedActorCount() const;
	bool IsStaticGeometryBuilt() const { return bStaticGeometryBuilt; }
	const TArray<TObjectPtr<AUDSC_LevelInteractPedestal>>& GetSpawnedPedestals() const { return SpawnedPedestals; }
	const TArray<TObjectPtr<AUDSC_LevelSignboard>>& GetSpawnedSignboards() const { return SpawnedSignboards; }
	const TArray<TObjectPtr<AUDSC_LevelTeleportPillar>>& GetSpawnedTeleportPillars() const { return SpawnedTeleportPillars; }
	const TArray<TObjectPtr<AUDSC_LevelCalendarForecastActor>>& GetSpawnedForecastBoards() const { return SpawnedForecastBoards; }
	const TArray<TObjectPtr<AUDSC_LevelBedExhibitActor>>& GetSpawnedBeds() const { return SpawnedBeds; }
	const TArray<TObjectPtr<APlayerStart>>& GetSpawnedPlayerStarts() const { return SpawnedPlayerStarts; }
	AUDSC_LevelShelterPavilion* GetSpawnedShelterPavilion() const { return SpawnedShelterPavilion; }
	AUDSC_LevelClockEventTower* GetSpawnedClockTower() const { return SpawnedClockTower; }
	AUDSC_LevelMockEnvironmentActor* GetSpawnedMockEnvironmentRig() const { return SpawnedMockEnvironmentRig; }
	AUDSC_LevelMockEnvironmentActor* GetSpawnedMockWeatherRig() const { return SpawnedMockEnvironmentRig; }
	AUDSC_LevelCropPlotActor* GetSpawnedCropPlot() const { return SpawnedCropPlot; }
	AUDSC_LevelThermalPadActor* GetSpawnedFrostPad() const { return SpawnedFrostPad; }
	AUDSC_LevelThermalPadActor* GetSpawnedHeatPad() const { return SpawnedHeatPad; }
	AUDSC_LevelFireBrazierActor* GetSpawnedOutdoorBrazier() const { return SpawnedOutdoorBrazier; }
	AUDSC_LevelFireBrazierActor* GetSpawnedShelteredBrazier() const { return SpawnedShelteredBrazier; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Arena")
	bool bAutoBuildOnBeginPlay = true;

protected:
	AActor* SpawnFloorBlock(
		const FName& NameTag,
		const FVector& Location,
		const FVector& Scale3D,
		const FLinearColor& Color);

	AUDSC_LevelSignboard* SpawnZoneSignboard(
		int32 ZoneIndex,
		const FVector& Location,
		const FRotator& Rotation,
		const FString& TitleZh,
		const FString& TitleEn,
		const FString& BodyZh,
		const FString& BodyEn,
		const FLinearColor& AccentColor);

	AUDSC_LevelInteractPedestal* SpawnPedestal(
		const FVector& Location,
		EUDSC_PedestalActionType ActionType,
		const FString& TitleZh,
		const FString& TitleEn,
		const FString& DescZh,
		const FString& DescEn,
		const FLinearColor& OrbColor);

	AUDSC_LevelTeleportPillar* SpawnTeleportPillar(
		const FVector& Location,
		int32 TargetZoneIndex,
		const FString& TitleZh,
		const FString& TitleEn,
		const FLinearColor& BeamColor);

	AUDSC_LevelCalendarForecastActor* SpawnForecastNoticeBoard(
		const FVector& Location,
		const FRotator& Rotation);

private:
	UPROPERTY(VisibleAnywhere, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> AllSpawnedActors;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AUDSC_LevelInteractPedestal>> SpawnedPedestals;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AUDSC_LevelSignboard>> SpawnedSignboards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AUDSC_LevelTeleportPillar>> SpawnedTeleportPillars;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AUDSC_LevelCalendarForecastActor>> SpawnedForecastBoards;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelShelterPavilion> SpawnedShelterPavilion;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelClockEventTower> SpawnedClockTower;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelMockEnvironmentActor> SpawnedMockEnvironmentRig;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AUDSC_LevelBedExhibitActor>> SpawnedBeds;

	UPROPERTY(Transient)
	TArray<TObjectPtr<APlayerStart>> SpawnedPlayerStarts;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelCropPlotActor> SpawnedCropPlot;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelThermalPadActor> SpawnedFrostPad;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelThermalPadActor> SpawnedHeatPad;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelFireBrazierActor> SpawnedOutdoorBrazier;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelFireBrazierActor> SpawnedShelteredBrazier;

	bool bStaticGeometryBuilt = false;
	bool bAuthorityExhibitsBuilt = false;
};

