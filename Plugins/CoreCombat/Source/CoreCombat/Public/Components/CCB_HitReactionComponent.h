// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortD_Gating.h"
#include "Types/CCB_DirectionalHitReactionTypes.h"
#include "CCB_HitReactionComponent.generated.h"

class UAnimMontage;
class UCCB_HitReactionProfile;
class UCCB_StateTagsComponent;

/**
 * Server-authoritative hit reaction and poise recovery for combat-capable actors.
 * Implements Port D (ICCB_HitReactionReceiver) to receive hit reaction and knockback requests without GAS coupling.
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_HitReactionComponent : public UActorComponent, public ICCB_HitReactionReceiver
{
	GENERATED_BODY()

public:
	UCCB_HitReactionComponent();

	// ICCB_HitReactionReceiver (Port D)
	virtual int32 GetPortVersion() const override { return CCB_Ports::PortD_Gating_Version; }
	virtual bool RequestHitReaction(const FCCB_HitReactionRequest& Request) override;
	virtual bool RequestKnockback(const FVector& Direction, float Magnitude, TWeakObjectPtr<UObject> Instigator) override;

	/** Authoritative combat impact entry point */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Hit Reaction")
	void HandleCombatImpact(const FHitResult& HitResult, float HealthDamage, float PoiseDamage);

	/** Authoritative directional combat impact entry point (WP4.5) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="CoreCombat|Hit Reaction")
	void HandleDirectionalCombatImpact(
		const FHitResult& HitResult,
		float HealthDamage,
		float PoiseDamage,
		const FVector& IncomingDirection,
		ECCB_HitRegionGroup RegionGroup = ECCB_HitRegionGroup::UpperBody);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Hit Reaction")
	float GetCurrentFlinch() const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Hit Reaction")
	float GetCurrentPoise() const { return CurrentPoise; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Hit Reaction")
	float GetMaxPoise() const { return MaxPoise; }

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Hit Reaction")
	void SetHitReactionProfile(UCCB_HitReactionProfile* NewProfile);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Hit Reaction")
	UCCB_HitReactionProfile* GetHitReactionProfile() const { return HitReactionProfile; }

	/** Asynchronously preloads reaction montages referenced by HitReactionProfile to avoid hit hitches. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Hit Reaction")
	void PreloadReactionMontages();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Server-selected reaction data; the RPC is cosmetic and intentionally unreliable. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayHitReaction(UAnimMontage* Montage);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hit Reaction")
	TObjectPtr<UCCB_HitReactionProfile> HitReactionProfile;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Poise",
		meta=(ClampMin="0.0", Units="s"))
	float PoiseRecoveryDelay = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Poise",
		meta=(ClampMin="0.0"))
	float PoiseRecoveryRate = 25.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Poise",
		meta=(ClampMin="0.01", Units="s"))
	float PoiseRecoveryTickInterval = 0.1f;

private:
	UCCB_StateTagsComponent* ResolveStateTagsComponent() const;
	float ComputeDecayedFlinch(double CurrentTimeSeconds) const;
	void PresentAuthoritativeImpact(const FHitResult& HitResult, float HealthDamage);
	void MaintainPoiseAfterImpact(float PoiseDamage);
	bool UpdatePoiseBrokenTag(bool bBroken);
	void BeginPoiseRecovery();
	void RecoverPoiseTick();
	void StopPoiseRecovery();

	UPROPERTY(Replicated)
	float CurrentPoise = 100.0f;

	UPROPERTY(Replicated)
	float MaxPoise = 100.0f;

	float CurrentFlinch = 0.0f;
	double LastFlinchUpdateTime = -1.0;
	double LastFlinchTriggerTime = -1.0;
	int32 CurrentActivePriority = 0;
	double ReactionEndTime = -1.0;

	FTimerHandle PoiseRecoveryDelayTimer;
	FTimerHandle PoiseRecoveryTickTimer;

	TSharedPtr<struct FStreamableHandle> MontagePreloadHandle;
};
