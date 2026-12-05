// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EI_LevelArenaBuilder.generated.h"

class AEI_LevelInteractableActor;
class AEI_LevelPureInterfaceActor;
class AEI_LevelHybridInterfaceActor;
class AEI_LevelRivalBotPawn;
class APlayerController;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelArenaBuilder : public AActor
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEI_Level_BuildFloorAndWallsLocalGenerationTest;
#endif

public:
	AEI_LevelArenaBuilder();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena")
	TObjectPtr<UStaticMeshComponent> ArenaFloorMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena")
	bool bAutoBuildOnBeginPlay = true;

	/** 可在编辑器 Details 面板直接点击此按钮，一键清除旧残留 Actor 并重建最新实验室 */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "Arena")
	void RebuildEntireLabInEditor();

	UFUNCTION(BlueprintCallable, Category = "Arena")
	void BuildEntireLab();

	UFUNCTION(BlueprintCallable, Category = "Arena")
	void ClearBuiltLab();

	UFUNCTION(BlueprintCallable, Category = "Arena")
	AEI_LevelRivalBotPawn* EnsureRivalBotSpawned();

	// Spawned References
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TArray<TObjectPtr<AActor>> SpawnedArenaActors;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelRivalBotPawn> RivalBotInstance;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelInteractableActor> StationA1_Press;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelInteractableActor> StationB2_TimedWindow;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelInteractableActor> StationD2_SolidWallStation;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelInteractableActor> StationF1_Exclusive;

	UPROPERTY(Replicated, Transient, BlueprintReadOnly, Category = "Arena|Actors")
	TObjectPtr<AEI_LevelInteractableActor> StationF2_SafeBox;

private:
	void BuildFloorAndWalls();
	void BuildCentralHub();
	void BuildZoneA();
	void BuildZoneB();
	void BuildZoneC();
	void BuildZoneD();
	void BuildZoneE();
	void BuildZoneF();

	AActor* SpawnStaticWall(FVector Location, FVector Extents, const FString& DebugName, const FLinearColor& Color = FLinearColor(0.15f, 0.17f, 0.20f, 1.0f));
	AActor* SpawnZoneBanner(FVector Location, FRotator Rotation, const FString& ZoneTitle, const FString& ZoneDesc, FColor TextColor);
	AEI_LevelInteractableActor* SpawnPedestal(
		FVector Location,
		const FString& Name,
		const FString& Instruction,
		const FString& ExpectedResult,
		const FLinearColor& PedestalColor);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CachedCubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<APlayerController> ManagedRivalBotPC;
};

using AEI_DemoArenaBuilder = AEI_LevelArenaBuilder;
