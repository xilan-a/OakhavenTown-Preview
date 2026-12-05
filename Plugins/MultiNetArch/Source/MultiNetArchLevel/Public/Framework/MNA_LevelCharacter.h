// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "MNA_LevelCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMNA_LevelWorldWidgetComponent;

/**
 * Saved move carrying compressed sprint flag (FLAG_Custom_0) for lag-free client-side predicted sprinting.
 */
class FMNA_LevelSavedMove : public FSavedMove_Character
{
public:
	using Super = FSavedMove_Character;

	uint8 bSavedWantsToSprint : 1;

	FMNA_LevelSavedMove() : bSavedWantsToSprint(0) {}

	virtual void Clear() override;
	virtual uint8 GetCompressedFlags() const override;
	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override;
	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, class FNetworkPredictionData_Client_Character& ClientData) override;
	virtual void PrepMoveFor(ACharacter* C) override;
};

/**
 * Custom client prediction data allocator for FMNA_LevelSavedMove.
 */
class FMNA_LevelNetworkPredictionData_Client : public FNetworkPredictionData_Client_Character
{
public:
	using Super = FNetworkPredictionData_Client_Character;

	explicit FMNA_LevelNetworkPredictionData_Client(const UCharacterMovementComponent& ClientMovement);

	virtual FSavedMovePtr AllocateNewMove() override;
};

/**
 * Network-predicted CharacterMovementComponent supporting sprint via compressed FSavedMove_Character flags
 * to prevent ClientAdjustPosition rubberbanding under high-latency / packet-loss simulation.
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UMNA_LevelCharacterMovementComponent();

	void SetWantsToSprint(bool bInWantsToSprint) { bWantsToSprint = bInWantsToSprint; }
	bool IsSprinting() const { return bWantsToSprint; }

	virtual float GetMaxSpeed() const override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

	static constexpr float DefaultWalkSpeed = 680.0f;
	static constexpr float SprintWalkSpeed = 1180.0f;

private:
	uint8 bWantsToSprint : 1;
};

/**
 * Self-contained third-person character for the MultiNetArch 10-Station Bidirectional Guided Playtest Hall.
 * Features persistent player accent colors with cached MIDs, dirty-checked 3D overhead nameplate showing
 * Nickname + Short StableId + Role + [AFK]/[Ready]/[断线保留], WASD + network-predicted LeftShift Sprint + mouse look,
 * and proximity/cone lookup for AMNA_LevelActionConsole.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	explicit AMNA_LevelCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void OnRep_PlayerState() override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Find the closest AMNA_LevelActionConsole in front of the character */
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	AActor* FindFocusedInteractActor(float MaxDistance = 420.0f) const;

	/** Refresh the 3D overhead nameplate text and color based on current PlayerState or DisconnectedGrace state */
	UFUNCTION(BlueprintCallable, Category = "MNA|Showcase")
	void RefreshOverheadBadge();

	/** Set custom tint color on body/head meshes (replicates when called on authority) */
	void SetCharacterAccentColor(const FLinearColor& InColor);

	/** Immediately cancel local sprint input (e.g., when modal UI or mandatory vote opens) */
	void ForceStopSprinting();

protected:
	bool IsGameplayInputBlocked() const;

	void MoveForward(float Value);
	void MoveRight(float Value);
	void TurnMouse(float Value);
	void LookUpMouse(float Value);
	void TurnAtRate(float Value);
	void LookUpAtRate(float Value);
	void HandleJumpPressed();
	void StartSprinting();
	void StopSprinting();

	UFUNCTION()
	void OnRep_AccentColor();

	void ApplyAccentColorVisuals(const FLinearColor& InColor);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<UStaticMeshComponent> BodyVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<UStaticMeshComponent> HeadVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<UStaticMeshComponent> VisorVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MNA|Showcase|Components")
	TObjectPtr<UMNA_LevelWorldWidgetComponent> OverheadNameplate;

	UPROPERTY(ReplicatedUsing = OnRep_AccentColor)
	FLinearColor ReplicatedAccentColor = FLinearColor(0.14f, 0.68f, 0.98f, 1.0f);

private:
	static UMaterialInterface* ResolveCharacterBaseMaterial();
	void UpdateMeshColorMID(UStaticMeshComponent* MeshComp, TObjectPtr<UMaterialInstanceDynamic>& InOutMID, const FLinearColor& Color);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyVisualMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HeadVisualMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> VisorVisualMID;

	FLinearColor LastAppliedAccentColor = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);
	bool bHasAppliedAccentColor = false;
	FString LastOverheadBadgeText;
	FLinearColor LastOverheadBadgeColor = FLinearColor(-1.0f, -1.0f, -1.0f, -1.0f);
	float BadgeRefreshAccumulator = 0.0f;
};
