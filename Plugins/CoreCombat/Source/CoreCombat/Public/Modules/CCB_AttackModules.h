#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_AttackModules.generated.h"

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_AttackModuleBase : public UObject
{
	GENERATED_BODY()
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_ValidationModuleBase : public UCCB_AttackModuleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	bool Validate(const FCCB_AttackContext& Context, FText& OutFailureReason) const;
	virtual bool Validate_Implementation(const FCCB_AttackContext& Context,
		FText& OutFailureReason) const;
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_CostModuleBase : public UCCB_AttackModuleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	bool Commit(const FCCB_AttackContext& Context, FCCB_CostReceipt& OutReceipt,
		FText& OutFailureReason) const;
	virtual bool Commit_Implementation(const FCCB_AttackContext& Context,
		FCCB_CostReceipt& OutReceipt, FText& OutFailureReason) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	void Rollback(const FCCB_AttackContext& Context, const FCCB_CostReceipt& Receipt) const;
	virtual void Rollback_Implementation(const FCCB_AttackContext& Context,
		const FCCB_CostReceipt& Receipt) const;
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_TargetingModuleBase : public UCCB_AttackModuleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	bool AcquireTargets(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const;
	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const;

	/** Melee modules can defer acquisition until an AnimNotifyState opens the hit window. */
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category="CoreCombat|Modules")
	bool ShouldDeferToAttackWindow() const;
	virtual bool ShouldDeferToAttackWindow_Implementation() const;

	/** A non-negative delay enables the server fallback window if animation notifies are absent. */
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category="CoreCombat|Modules")
	float GetFallbackWindowDelaySeconds() const;
	virtual float GetFallbackWindowDelaySeconds_Implementation() const;

	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category="CoreCombat|Modules")
	float GetFallbackWindowDurationSeconds() const;
	virtual float GetFallbackWindowDurationSeconds_Implementation() const;

	/**
	 * Spawns an owning-client-only cosmetic preview of this attack (e.g. a fake
	 * projectile) so the press feels instant despite server-authoritative targeting.
	 * Returns null when the module has nothing to predict.
	 */
	virtual AActor* SpawnPredictedCosmetic(const FCCB_AttackContext& Context) const
	{
		return nullptr;
	}
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_EffectModuleBase : public UCCB_AttackModuleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	bool ApplyEffects(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
		FText& OutFailureReason) const;
	virtual bool ApplyEffects_Implementation(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
		FText& OutFailureReason) const;
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class CORECOMBAT_API UCCB_PresentationModuleBase : public UCCB_AttackModuleBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Modules")
	void PlayPresentation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const;
	virtual void PlayPresentation_Implementation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const;

	/** Adds soft assets that should be ready before the first local presentation. */
	virtual void GatherPreloadAssets(TArray<FSoftObjectPath>& OutAssets) const;
};
