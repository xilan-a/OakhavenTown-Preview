// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/EI_InteractableInterface.h"
#include "EI_LevelPureInterfaceActor.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelPureInterfaceActor : public AActor, public IEI_InteractableInterface
{
	GENERATED_BODY()

public:
	AEI_LevelPureInterfaceActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BasePedestalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> FloatingStatusText;

	//~ Begin IEI_InteractableInterface
	virtual FEI_InteractableData EI_GetInteractionData_Implementation() const override;
	virtual bool EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const override;
	virtual FEI_InteractionQueryResult EI_QueryInteractable_Implementation(UEI_InteractorComponent* Interactor) const override;
	virtual void EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType) override;
	virtual void EI_ExecutePredictedInteraction_Implementation(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType) override;
	virtual int32 EI_GetInteractablePriority_Implementation() const override;
	virtual bool EI_IsInteractableActive_Implementation() const override;
	//~ End IEI_InteractableInterface

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	int32 GetInteractionCount() const { return InteractionCount; }

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	int32 GetPredictedCount() const { return PredictedCount; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_InteractionCount();

	UFUNCTION()
	void OnRep_LastInteractionLog();

private:
	UPROPERTY(EditAnywhere, Category = "Interaction")
	FEI_InteractableData PureInterfaceData;

	UPROPERTY(ReplicatedUsing = OnRep_InteractionCount)
	int32 InteractionCount = 0;

	int32 PredictedCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_LastInteractionLog)
	FString LastInteractionLog = TEXT("Idle");

	UPROPERTY(Replicated)
	double ServerCooldownEndTime = 0.0;

	void RefreshText();
};

using AEI_DemoPureInterfaceActor = AEI_LevelPureInterfaceActor;
