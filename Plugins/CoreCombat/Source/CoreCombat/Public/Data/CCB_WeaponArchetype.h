// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Types/CCB_FireModeTypes.h"
#include "CCB_WeaponArchetype.generated.h"

/**
 * Authoritative weapon archetype definition.
 * Holds baseline handling defaults, fire modes, attachment slots, and damage falloff rules
 * for a specific category of weapons, replacing legacy hardcoded presets.
 */
class UCCB_FeelProfile;

UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_WeaponArchetype : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_WeaponArchetype();

	/** Tag identifying this weapon category (e.g. CoreCombat.Weapon.AssaultRifle). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype",
		meta=(Categories="CoreCombat.Weapon"), AssetRegistrySearchable)
	FGameplayTag WeaponCategoryTag;

	/** Human-readable display label for this archetype. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype")
	FText ArchetypeName;

	/** Baseline handling and view parameters for all weapons belonging to this archetype. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Handling")
	FCCB_WeaponHandlingConfiguration HandlingDefaults;

	/** Baseline audio, camera shake, screen FX, tracer, muzzle flash and shell ejection feel profile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Feel")
	TObjectPtr<UCCB_FeelProfile> DefaultFeelProfile = nullptr;

	/** Supported fire mode tags for this archetype (e.g. CCB.FireMode.Auto, Semi). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Capabilities", meta=(Categories="CCB.FireMode,CoreCombat.FireMode"))
	TArray<FGameplayTag> SupportedFireModes;

	/** Detailed fire mode configurations available on this archetype. Default mode is at index 0. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|FireMode")
	TArray<FCCB_FireModeConfig> FireModeConfigurations;

	/** Supported attachment slot tags for this archetype (e.g. CCB.Attachment.Muzzle, Optic). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Capabilities", meta=(Categories="CCB.Attachment.Slot,CoreCombat.Attachment"))
	TArray<FGameplayTag> SupportedAttachmentSlots;

	/** Finds configuration for the specified fire mode tag, or nullptr if not configured. */
	const FCCB_FireModeConfig* FindFireModeConfig(const FGameplayTag& FireModeTag) const;

	/** Returns default fire mode configuration for this archetype (falls back to a default Auto config). */
	const FCCB_FireModeConfig& GetDefaultFireModeConfig() const;

	/** Default damage falloff start distance in meters. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Damage",
		meta=(ClampMin="0.0", Units="m"))
	float DefaultDamageRangeStartMeters = 15.0f;

	/** Default damage falloff end distance in meters. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Damage",
		meta=(ClampMin="0.1", Units="m"))
	float DefaultDamageRangeEndMeters = 50.0f;

	/** Minimum damage multiplier at and beyond RangeEnd. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Archetype|Damage",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float DefaultMinDamageScale = 0.3f;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("CCB_WeaponArchetype"), GetFName());
	}

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	/** Returns the authoritative baseline handling configuration for a standard weapon tag. */
	static FCCB_WeaponHandlingConfiguration GetDefaultHandlingForTag(const FGameplayTag& Tag);
};
