// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "EI_LevelRivalBotPawn.generated.h"

class UEI_InteractorComponent;
class UEI_InteractableComponent;
class UStaticMeshComponent;
class AEI_LevelPlayerController;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelRivalBotPawn : public APawn
{
	GENERATED_BODY()

public:
	AEI_LevelRivalBotPawn();
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	void ReleaseHeldTarget();
	void BindValidationDelegate();
	void SetTelemetryRecipientPC(AEI_LevelPlayerController* InPC);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BotMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UEI_InteractorComponent> InteractorComponent;

	UFUNCTION(BlueprintCallable, Category = "Bot|Commands")
	void CommandStartHold(UEI_InteractableComponent* Target);

	UFUNCTION(BlueprintCallable, Category = "Bot|Commands")
	void CommandCancelHold();

	UFUNCTION(BlueprintCallable, Category = "Bot|Commands")
	void CommandSimulateDisconnectDestroy();

protected:
	UFUNCTION()
	void HandleBotValidationResult(AActor* Target, bool bAccepted, const FString& FailureReason);

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UEI_InteractableComponent> CurrentHeldTarget;

	UPROPERTY(Transient)
	TWeakObjectPtr<AEI_LevelPlayerController> TelemetryRecipientPC;
};

using AEI_DemoRivalBotPawn = AEI_LevelRivalBotPawn;
