// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Types/EI_InteractableData.h"
#include "EI_LevelCharacter.generated.h"

class UEI_InteractorComponent;
class USpringArmComponent;
class UCameraComponent;
class UEI_InteractableComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelCharacter : public ACharacter, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AEI_LevelCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UEI_InteractorComponent> InteractorComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCameraComponent> FollowCamera;

	//~ Begin IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool HasMatchingGameplayTag(FGameplayTag TagToCheck) const override;
	virtual bool HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;
	virtual bool HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;
	//~ End IGameplayTagAssetInterface

	UFUNCTION(BlueprintCallable, Category = "Character|Tags")
	void AddGameplayTag(UPARAM(meta = (Categories = "Ability,State,Status,Interaction")) const FGameplayTag& InTag);

	UFUNCTION(BlueprintCallable, Category = "Character|Tags")
	void RemoveGameplayTag(UPARAM(meta = (Categories = "Ability,State,Status,Interaction")) const FGameplayTag& InTag);

	UFUNCTION(BlueprintCallable, Category = "Character|Tags")
	void ToggleGameplayTag(UPARAM(meta = (Categories = "Ability,State,Status,Interaction")) const FGameplayTag& InTag);

	UFUNCTION(BlueprintCallable, Category = "Character|Camera")
	void ToggleViewAndDetectionMode();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetUseControllerRotationYaw(bool bInUseControllerRotationYaw);

	UFUNCTION(BlueprintCallable, Category = "Character|Input")
	void CycleInteractionOption(bool bForward = true);

	UFUNCTION(BlueprintPure, Category = "Character|Camera")
	bool IsFirstPersonMode() const { return bIsFirstPerson; }

	UFUNCTION(BlueprintCallable, Category = "Character|Aligning")
	void StartAligningToTarget(const FTransform& TargetSyncTransform, float AlignDuration, UEI_InteractableComponent* TargetComponent = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Character|Aligning")
	void StopAligning();

	UFUNCTION(BlueprintCallable, Category = "Character|Input")
	void OnInteractPressed();

	UFUNCTION(BlueprintCallable, Category = "Character|Input")
	void OnInteractReleased();

	/** 创建或获取演示角色默认 EnhancedInput 映射上下文（含 WASD/视角/跳跃/滚轮/切视角及 E/F 交互回退键） */
	UInputMappingContext* GetOrCreateDefaultInputMappingContext();

protected:
	UPROPERTY(ReplicatedUsing = OnRep_OwnedGameplayTags, EditAnywhere, BlueprintReadWrite, Category = "Tags", meta = (Categories = "Ability,State,Status,Interaction"))
	FGameplayTagContainer OwnedGameplayTags;

	UFUNCTION()
	void OnRep_OwnedGameplayTags();

	UFUNCTION()
	void HandleInteractorFailed(UEI_InteractorComponent* Interactor, AActor* TargetActor, EEI_InteractionTriggerType FailType);

	void EnsureDefaultInputActions();
	void NotifyLocalControlCenterRefresh();

	void HandleEnhancedMove(const FInputActionValue& Value);
	void HandleEnhancedLook(const FInputActionValue& Value);
	void MoveForward(float Value);
	void MoveRight(float Value);
	void TurnAtRate(float Rate);
	void LookUpAtRate(float Rate);
	void OnScrollUp();
	void OnScrollDown();
	void OnToggleView();

private:
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveInputAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookInputAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpInputAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ToggleViewInputAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ScrollUpInputAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ScrollDownInputAction;

	TWeakObjectPtr<UEI_InteractableComponent> AligningTargetComponent;
	bool bIsFirstPerson = false;
	bool bIsAligning = false;
	FTransform DesiredAlignTransform;
	float AlignRemainingTime = 0.f;
};

using AEI_DemoCharacter = AEI_LevelCharacter;
