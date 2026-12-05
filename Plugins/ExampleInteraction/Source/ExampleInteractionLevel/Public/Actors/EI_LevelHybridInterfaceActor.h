// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/EI_InteractableInterface.h"
#include "EI_LevelHybridInterfaceActor.generated.h"

class UStaticMeshComponent;
class UEI_InteractableComponent;
class UTextRenderComponent;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelHybridInterfaceActor : public AActor, public IEI_InteractableInterface
{
	GENERATED_BODY()

public:
	AEI_LevelHybridInterfaceActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BasePedestalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UEI_InteractableComponent> InteractableComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> FloatingStatusText;

	//~ Begin IEI_InteractableInterface
	virtual FEI_InteractableData EI_GetInteractionData_Implementation() const override;
	virtual bool EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const override;
	virtual void EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType) override;
	virtual int32 EI_GetInteractablePriority_Implementation() const override;
	virtual bool EI_IsInteractableActive_Implementation() const override;
	//~ End IEI_InteractableInterface

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	bool WasInterfaceMethodCalled() const { return bInterfaceMethodCalled; }

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	bool IsHybridActivated() const { return bHybridActivated; }

protected:
	UPROPERTY(ReplicatedUsing = OnRep_HybridActivated, BlueprintReadOnly, Category = "Visual")
	bool bHybridActivated = false;

	UFUNCTION()
	void OnRep_HybridActivated();

	void ApplyPedestalVisualColor();

private:
	mutable bool bInterfaceMethodCalled = false;
};

using AEI_DemoHybridInterfaceActor = AEI_LevelHybridInterfaceActor;
