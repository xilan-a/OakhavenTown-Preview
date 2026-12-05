#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_CombatTypes.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "CCB_Projectile.generated.h"

class UProjectileMovementComponent;
class USphereComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** Small, immutable presentation payload replicated with the spawned projectile. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ProjectilePresentationState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile")
	TSoftObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(Categories="CoreCombat.Attack"))
	FGameplayTag AttackTag;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile")
	FVector_NetQuantizeNormal LaunchDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="0.0", Units="cm/s"))
	float Speed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile")
	float GravityScale = 1.0f;

	/** Cosmetic mesh spin around its local yaw axis; never affects the flight path. */
	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(Units="deg/s"))
	float SpinRateDegreesPerSecond = 0.0f;

	/** Pairs the authoritative projectile with the throwing client's predicted cosmetic. */
	UPROPERTY()
	uint32 ClientSequence = 0;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Projectile")
	bool bInitialized = false;
};

/**
 * Server-authoritative projectile used by deferred CoreCombat attacks.
 *
 * Only the server resolves impacts and restores recoverable cost receipts. Clients
 * receive movement plus the minimal state required to render the same projectile.
 */
UCLASS(Blueprintable)
class CORECOMBAT_API ACCB_Projectile : public AActor
{
	GENERATED_BODY()

public:
	ACCB_Projectile();

	/**
	 * Initializes a freshly spawned projectile. This is rejected on clients and may
	 * only succeed once. Launch direction is read from InContext.Request.AimDirection.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
		Category="CoreCombat|Projectile")
	bool InitializeProjectile(const FCCB_AttackContext& InContext,
		TSoftObjectPtr<UStaticMesh> InMesh, float InSpeed,
		float InGravityScale, float InLifetimeSeconds,
		float InSpinRateDegreesPerSecond = 0.0f);

	/**
	 * Flags this instance as an owning-client cosmetic double before BeginPlay runs.
	 * Locally spawned actors report ROLE_Authority, so every server-only code path
	 * in this class must additionally check IsCosmeticPredicted().
	 */
	void MarkCosmeticPredicted();

	/**
	 * Initializes a non-replicated, damage-free visual double on the owning client.
	 * The real projectile replicated from the server destroys it on arrival via
	 * UCCB_CombatComponent::NotifyPredictedProjectileReconciled; a short lifespan
	 * bounds ghosting when both the acceptance and the rejection are lost.
	 */
	bool InitializeCosmetic(const FCCB_AttackContext& InContext,
		TSoftObjectPtr<UStaticMesh> InMesh, float InSpeed,
		float InGravityScale, float InSpinRateDegreesPerSecond);

	bool IsCosmeticPredicted() const { return bCosmeticPredicted; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	bool IsInitialized() const { return PresentationState.bInitialized; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	FGameplayTag GetAttackTag() const { return PresentationState.AttackTag; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	USphereComponent* GetCollisionComponent() const { return CollisionComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	UStaticMeshComponent* GetMeshComponent() const { return MeshComponent; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	UProjectileMovementComponent* GetProjectileMovementComponent() const
	{
		return ProjectileMovementComponent;
	}

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void LifeSpanExpired() override;
	virtual void OnRep_Instigator() override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="0.0", Units="cm"))
	float RecoverablePickupSurfaceOffset = 8.0f;

	/** Fail-safe lifespan of a predicted cosmetic double; reconciliation normally
	 * destroys it after roughly one round-trip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="0.1", Units="s"))
	float PredictedCosmeticLifetimeSeconds = 1.5f;

private:
	UFUNCTION()
	void OnRep_PresentationState();

	UFUNCTION()
	void OnRep_Finalized();

	UFUNCTION()
	void HandleComponentHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, FVector NormalImpulse,
		const FHitResult& Hit);

	UFUNCTION()
	void HandleProjectileStopped(const FHitResult& ImpactResult);

	void ApplyPresentationState();
	void ApplyPresentationMesh();
	void NotifyInstigatorOfAuthoritativeArrival() const;
	void FinalizeProjectile(const FHitResult* ImpactResult, bool bDestroyActor);
	void ResolveCombatImpact(const FHitResult& ImpactResult);
	void RecoverCommittedCosts(const FHitResult* ImpactResult);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(AllowPrivateAccess="true"))
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(AllowPrivateAccess="true"))
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(AllowPrivateAccess="true"))
	TObjectPtr<UProjectileMovementComponent> ProjectileMovementComponent;

	UPROPERTY(ReplicatedUsing=OnRep_PresentationState)
	FCCB_ProjectilePresentationState PresentationState;

	/** Server-only state; UPROPERTY keeps data assets/providers alive through flight. */
	UPROPERTY(Transient)
	FCCB_AttackContext AuthoritativeContext;

	TSharedPtr<struct FStreamableHandle> MeshStreamingHandle;

	UPROPERTY(ReplicatedUsing=OnRep_Finalized)
	bool bFinalized = false;
	bool bCosmeticPredicted = false;
};
