// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "EI_LevelPlayerController.generated.h"

class UEI_LevelControlCenterWidget;
class UEI_LevelTelemetryHUDWidget;
class UEI_InteractorComponent;
class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AEI_LevelPlayerController();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void AcknowledgePossession(APawn* P) override;

	void BindPawnInteractorDelegates(APawn* InPawn);
	void UnbindPawnInteractorDelegates();
	void EnsureLevelInputMappingContextRegistered(APawn* InPawn);
	void RemoveLevelInputMappingContext();

	UFUNCTION(BlueprintCallable, Category = "UI")
	void ToggleControlCenterUI();

	UFUNCTION(BlueprintCallable, Category = "UI")
	void LogTelemetry(const FString& Category, const FString& Message);

	UFUNCTION(BlueprintPure, Category = "UI")
	UEI_LevelControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidget; }

	void SetControlCenterWidget(UEI_LevelControlCenterWidget* InWidget) { ControlCenterWidget = InWidget; }

	UFUNCTION(BlueprintPure, Category = "UI")
	UEI_LevelTelemetryHUDWidget* GetTelemetryHUDWidget() const { return TelemetryHUDWidget; }

	void SetTelemetryHUDWidget(UEI_LevelTelemetryHUDWidget* InHUD) { TelemetryHUDWidget = InHUD; }

	UFUNCTION()
	void HandleInteractionValidatedWithReason(AActor* Target, bool bAccepted, const FString& FailureReason);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_TeleportPlayer(FVector TargetLocation, FRotator TargetRotation);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_TogglePlayerTag(UPARAM(meta = (Categories = "Ability,State,Status,Interaction")) const FGameplayTag& InTag);

	UFUNCTION(Client, Reliable)
	void Client_ReceiveTelemetryLog(const FString& Category, const FString& Message);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_InjectExploit(int32 ExploitIndex);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_SyncInteractorPerception(bool bCheckLoS, uint8 LoSChannel);

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_CommandBotOccupyF1();

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_CommandBotDisconnectDestroy();

	UFUNCTION(Server, Reliable, WithValidation, BlueprintCallable, Category = "ControlCenter|Server")
	void Server_ResetAllWorldStates();

protected:
	UPROPERTY(Transient)
	TObjectPtr<UEI_LevelControlCenterWidget> ControlCenterWidget;

	UPROPERTY(Transient)
	TObjectPtr<UEI_LevelTelemetryHUDWidget> TelemetryHUDWidget;

private:
	TWeakObjectPtr<UEI_InteractorComponent> BoundInteractorComponent;
	TWeakObjectPtr<UInputMappingContext> RegisteredLevelIMC;
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> RegisteredIMCSubsystem;
};

using AEI_DemoPlayerController = AEI_LevelPlayerController;
