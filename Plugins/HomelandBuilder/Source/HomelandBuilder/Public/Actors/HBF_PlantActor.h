// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Actors/HB_PlacedActorBase.h"
#include "HBF_PlantActor.generated.h"

class UActorComponent;
class UMaterialInstanceDynamic;

/**
 * Data-driven plant Actor shared by every ordinary crop.
 *
 * Implements IHB_InteractableTarget for core interaction decoupling,
 * allowing bridge modules or Blueprint subclasses to attach specialized interaction components.
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup=(Farming))
class HOMELANDBUILDER_API AHBF_PlantActor : public AHB_PlacedActorBase, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHBF_PlantActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	//~ Begin IHB_PlacedActorInterface
	virtual void OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState) override;
	virtual void OnVariantChanged_Implementation(int32 InNewVariantBits) override;
	//~ End IHB_PlacedActorInterface

	UFUNCTION(BlueprintPure, Category="Farming|Plant")
	UActorComponent* GetPlantInteractableComponent() const
	{
		return PlantInteractableComponent;
	}

	void ApplyPlantVisuals(int32 InVariantBits);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Farming|Components")
	TObjectPtr<UActorComponent> PlantInteractableComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlantVisualMID;
};
