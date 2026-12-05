// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_StatTypes.h"
#include "CCB_AmmoTypeDefinition.generated.h"

/**
 * Lightweight per-shot overlay stats for dynamic ammo modifications.
 * Designed to minimize computation during chambering / firing without recalculating full snapshots.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AmmoOverlayStats
{
	GENERATED_BODY()

	/** Direct scale applied to final base damage. 1.0 = baseline. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Overlay", meta=(ClampMin="0.1", ClampMax="5.0"))
	float DamageMultiplier = 1.0f;

	/** Direct scale applied to penetration thickness threshold. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Overlay", meta=(ClampMin="0.0", ClampMax="5.0"))
	float PenetrationMultiplier = 1.0f;

	/** Armor pierce multiplier against target armor absorption. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Overlay", meta=(ClampMin="0.0", ClampMax="5.0"))
	float ArmorPierceMultiplier = 1.0f;

	/** Acoustic loudness multiplier (e.g. 0.3 for subsonic ammo). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Overlay", meta=(ClampMin="0.0", ClampMax="5.0"))
	float NoiseMultiplier = 1.0f;

	/** Muzzle velocity multiplier for projectiles / ballistics. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Overlay", meta=(ClampMin="0.1", ClampMax="5.0"))
	float VelocityMultiplier = 1.0f;
};

/**
 * Authoritative ammunition definition asset.
 * Contains ammo identity tag, lightweight overlay scales, visual effects, and opaque payload tags.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_AmmoTypeDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_AmmoTypeDefinition();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** GameplayTag uniquely identifying this ammunition type (e.g. CCB.Ammo.ArmorPiercing). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo", meta=(Categories="CCB.Ammo"), AssetRegistrySearchable)
	FGameplayTag AmmoTag;

	/** Human-readable display name. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo")
	FText DisplayName;

	/** Fast per-shot overlay statistics. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Stats")
	FCCB_AmmoOverlayStats OverlayStats;

	/** Optional fine-grained stat modifiers for full snapshot integration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Stats")
	TArray<FCCB_StatModifier> AdditionalModifiers;

	/**
	 * Opaque payload tags forwarded untouched to damage packets (e.g. CCB.Payload.Incendiary, Toxic).
	 * CoreCombat passes these downstream to Port B without interpreting game-specific status effects.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Payload", meta=(Categories="CCB.Payload"))
	FGameplayTagContainer PayloadTags;

	/** Soft reference to custom tracer / projectile particle or visual asset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Presentation", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UObject> CustomTracerEffect;

	/** Soft reference to custom impact visual / decal / sound asset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ammo|Presentation", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UObject> CustomImpactEffect;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
