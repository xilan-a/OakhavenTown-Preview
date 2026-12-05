// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagAssetInterface.h"
#include "AbilitySystemInterface.h"
#include "Components/SGAS_NPCComponent.h"
#include "SGAS_NPCPawn.generated.h"

class USphereComponent;
class USkeletalMeshComponent;
class UFloatingPawnMovement;
class UAbilitySystemComponent;
class UCGAS_CharacterClassInfo;

/**
 * Lightweight NPC base for the Cooker town simulation.
 *
 * Deliberately NOT a UE Character: we avoid UCharacterMovementComponent
 * (heavyweight prediction / capsule sweep / network smoothing) since these
 * NPCs only need NavMesh-driven mathematical motion. The cost savings matter
 * at the 200-NPC scale this project targets.
 *
 * Composition:
 *   - USphereComponent      : root, collision profile lets NPCs overlap (no push)
 *   - USkeletalMeshComponent: visual representation (attached, no sim)
 *   - UFloatingPawnMovement : NavMesh-friendly UPawnMovementComponent
 *   - USGAS_NPCComponent    : stat block + GameplayTag bitmap
 *
 * Implements IGameplayTagAssetInterface so BehaviorTree GameplayTag decorators
 * and other native systems transparently see the bitmap-backed traits (including
 * O(1) parent-tag hierarchy queries) without any custom wiring.
 */
UCLASS()
class COREGAS_API ASGAS_NPCPawn : public APawn, public IGameplayTagAssetInterface, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	explicit ASGAS_NPCPawn(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	// IAbilitySystemInterface — helper to resolve ASC if promoted to FullGAS
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|通用")
	USGAS_NPCComponent* GetSGASComponent() const { return SGASComponent; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|通用")
	USkeletalMeshComponent* GetMeshComponent() const { return MeshComponent; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|通用")
	USphereComponent* GetCollisionComponent() const { return CollisionComponent; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|通用")
	UFloatingPawnMovement* GetFloatingMovementComponent() const { return MovementComponent; }

	/** 服务端设置并同步角色 ClassInfo 与确定性随机种子 */
	void SetReplicatedPawnInitData(UCGAS_CharacterClassInfo* InClassInfo, int32 InSeed);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Init")
	int32 GetRandomSeed() const;

	// IGameplayTagAssetInterface — transparent hierarchical dispatch into the SimGAS bitmap + dynamic ASC.
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool HasMatchingGameplayTag(FGameplayTag TagToCheck) const override;
	virtual bool HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;
	virtual bool HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|组件",
		meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|组件",
		meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USkeletalMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|组件",
		meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UFloatingPawnMovement> MovementComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|组件",
		meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USGAS_NPCComponent> SGASComponent;
};
