// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Types/HB_CoreTypes.h"
#include "HB_DemoStatefulGadgetActor.generated.h"

class UPointLightComponent;
class UTextRenderComponent;

UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoStatefulGadgetActor : public AHB_PlacedActorBase, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHB_DemoStatefulGadgetActor();

	virtual void OnConstruction(const FTransform& Transform) override;

	//~ Begin IHB_PlacedActorInterface
	virtual void OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState) override;
	virtual void OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState) override;
	virtual TArray<uint8> CaptureRuntimeStateForSave_Implementation() const override;
	//~ End IHB_PlacedActorInterface

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	virtual void NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Demo")
	uint8 GetCounter() const { return Counter; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Demo")
	void SetCounter(uint8 InCounter);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Demo")
	void SetExplicitParcelId(const FParcelId& InId) { ExplicitParcelId = InId; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Demo")
	FParcelId GetExplicitParcelId() const { return ExplicitParcelId; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Demo")
	FParcelId ResolveOwningParcelId() const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Demo")
	void RefreshVisualState();

protected:
	virtual void BeginPlay() override;

	void UnpackRuntimeState(const TArray<uint8>& InStateBytes);
	TArray<uint8> PackRuntimeState() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	TObjectPtr<UPointLightComponent> BeaconLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	TObjectPtr<UTextRenderComponent> StateText;

	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="HomelandBuilder|Demo")
	FParcelId ExplicitParcelId;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	uint8 Counter = 0;
};
