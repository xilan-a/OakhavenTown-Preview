// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GameFramework/Character.h"
#include "UObject/ScriptInterface.h"
#include "HB_DemoCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class IHB_InteractableTarget;
class SWidget;
class UGameViewportClient;

UCLASS(BlueprintType)
class HOMELANDBUILDERLEVEL_API AHB_DemoCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AHB_DemoCharacter();
	virtual ~AHB_DemoCharacter() override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;
	virtual void PawnClientRestart() override;
	virtual void OnRep_Controller() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Demo")
	FText GetCurrentPromptText() const { return CurrentPromptText; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Demo")
	AActor* GetCurrentTargetActor() const;

protected:
	UGameViewportClient* ResolveViewportClient() const;

	void MoveForward(float Value);
	void MoveRight(float Value);
	void OnSprintStarted();
	void OnSprintStopped();
	void ApplyMovementSpeed();
	void OnInteractPressed();
	void OnToggleBuildModePressed();

	UFUNCTION()
	void OnRep_IsSprinting();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetSprinting(bool bNewSprinting);

	void UpdateDemoTickEnabled();
	void PerformInteractionTrace();
	void ClearInteractionTarget(APlayerController* PC);
	void CreatePromptWidget();
	void DestroyPromptWidget();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Visual")
	TObjectPtr<UStaticMeshComponent> BodyVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Visual")
	TObjectPtr<UStaticMeshComponent> DirectionConeMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Demo", meta=(ClampMin="120.0", ClampMax="500.0"))
	float InteractionTraceDistance = 360.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Demo", meta=(ClampMin="100.0"))
	float DefaultWalkSpeed = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Demo", meta=(ClampMin="100.0"))
	float SprintWalkSpeed = 1600.0f;

	UPROPERTY(ReplicatedUsing=OnRep_IsSprinting, Transient, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	bool bIsSprinting = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	TScriptInterface<IHB_InteractableTarget> CurrentTarget;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Demo")
	FText CurrentPromptText;

private:
	TSharedPtr<SWidget> PromptWidget;
	TWeakObjectPtr<UGameViewportClient> BoundViewportClient;
	uint64 LastInteractFrame = MAX_uint64;
	float InteractionTraceAccumulator = 0.05f;
	float InteractionTraceInterval = 0.05f;
	FVector LastTraceActorLocation = FVector::ZeroVector;
	float LastTraceActorYaw = 0.0f;
	bool bHasCompletedInitialTrace = false;
	FGameplayTag LastHoverHeldItemTag;
	FText LastHoverPromptText;
};
