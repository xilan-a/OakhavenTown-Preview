// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Ports/IHB_SoilComponent.h"
#include "HBF_SoilActor.generated.h"

class UHB_SnapProviderComponent;
class AHBF_PlantActor;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class UStaticMeshComponent;
class UHBF_PlantAssetDefinition;
struct FHBF_SoilData;

UENUM(BlueprintType)
enum class EHBF_SoilVisualPreset : uint8
{
	Outdoor     UMETA(DisplayName="Outdoor"),
	Golden      UMETA(DisplayName="Golden"),
	Greenhouse  UMETA(DisplayName="Greenhouse"),
	PlanterBox  UMETA(DisplayName="PlanterBox"),
	Wild        UMETA(DisplayName="Wild")
};

/**
 * 展厅与农耕体系交互土壤 Actor
 * 支持播种 (Plant)、施肥 (Fertilize)、浇水 (Water Soil) 与空手观察土壤状态。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHBF_SoilActor : public AHB_PlacedActorBase, public IHB_InteractableTarget, public IHB_SoilTarget
{
	GENERATED_BODY()

public:
	AHBF_SoilActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostInitializeComponents() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//~ Begin IHB_SoilTarget
	virtual int32 GetDryVariantBits() const override { return DryVariantBits; }
	virtual int32 GetWateredVariantBits() const override { return WateredVariantBits; }
	virtual bool IsOutdoorSoil() const override { return bIsOutdoor; }
	//~ End IHB_SoilTarget

	//~ Begin IHB_PlacedActorInterface
	virtual void OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState) override;
	virtual void OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState) override;
	virtual void OnVariantChanged_Implementation(int32 InNewVariantBits) override;
	virtual void OnRemovedFromLayout_Implementation() override;
	virtual TArray<uint8> CaptureRuntimeStateForSave_Implementation() const override;
	//~ End IHB_PlacedActorInterface

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	virtual void NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Farm")
	void WaterSoil();

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Farm")
	void SetIsWatered(bool bInWatered);

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Farm")
	bool GetIsWatered() const { return bIsWatered; }

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Farm")
	void SetIsOutdoor(bool bInOutdoor);

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Farm")
	bool GetIsOutdoor() const { return bIsOutdoor; }

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Farm")
	void SetWateringCanTag(const FGameplayTag& InTag) { WateringCanTag = InTag; }

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Farm")
	virtual FGameplayTag GetWateringCanTag() const override { return WateringCanTag; }

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Farm")
	void SetWildSpawnPreferred(bool bInPreferred);

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Farm")
	virtual bool IsWildSpawnPreferred() const override { return ResolveEffectiveWildPreferred(); }

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Visual")
	EHBF_SoilVisualPreset GetSoilVisualPreset() const { return SoilVisualPreset; }

	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Visual")
	virtual void ApplySoilVisuals();

	bool ApplySavedRuntimeState(const TArray<uint8>& InRuntimeState);
	void SyncVisualsFromSoilData(const FHBF_SoilData& InSoilData);

protected:
	void HideSeedPreview();
	void UpdateSeedPreview(UHBF_PlantAssetDefinition* PlantDef, const FTransform& PlantingTransform, int32 SocketIndex);
	static UMaterialInstanceDynamic* EnsureBasicColorMID(
		UStaticMeshComponent* MeshComp,
		TObjectPtr<UMaterialInstanceDynamic>& InOutMID,
		const FLinearColor& Color);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapProviderComponent> SnapProvider;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> SoilBorderMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> FertilizerMarkerMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Visual")
	TObjectPtr<UTextRenderComponent> SoilStatusText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Farm")
	TWeakObjectPtr<AActor> CurrentPlantActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm", meta=(Categories="GameItems.Tools"))
	FGameplayTag WateringCanTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	bool bIsWatered = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	bool bIsOutdoor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	bool bWildSpawnPreferred = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	int32 DryVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	int32 WateredVariantBits = 1;

	/** 仅对关卡独立预置（未纳入 BuildReplicationComponent）的土壤开启自身属性复制，避免与 FastArray 渲染器冲突 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Farm")
	bool bReplicateStandaloneState = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Visual")
	EHBF_SoilVisualPreset SoilVisualPreset = EHBF_SoilVisualPreset::Outdoor;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|Farm", meta=(Categories="Farming.Fertilizer,GameItems"))
	FGameplayTag ActiveFertilizerTag;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|Farm")
	int32 FertilizerDaysRemaining = 0;

	UPROPERTY(ReplicatedUsing=OnRep_ReplicatedSoilState, Transient)
	TArray<uint8> ReplicatedSoilState;

	UFUNCTION()
	void OnRep_ReplicatedSoilState();

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> SeedPreviewMeshComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SoilSurfaceMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SoilBorderMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FertilizerMarkerMID;

private:
	bool ResolveEffectiveWildPreferred() const;
	void PushReplicatedSoilStateIfLevelPlaced();
	void SyncClientSoilStateToSubsystem();

	FGuid LastRegisteredSoilId;
	TArray<uint8> LastAppliedRuntimeState;
	FPrimaryAssetId CachedPreviewAssetId;
	int32 CachedPreviewSocketIndex = INDEX_NONE;
	FTransform CachedPreviewWorldTransform = FTransform::Identity;
	bool bSeedPreviewVisible = false;
};
