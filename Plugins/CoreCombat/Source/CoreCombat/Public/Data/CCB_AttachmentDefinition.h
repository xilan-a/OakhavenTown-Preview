// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_StatTypes.h"
#include "CCB_AttachmentDefinition.generated.h"

class UStaticMesh;
class UTexture2D;
class UCCB_AttackDefinition;

/**
 * Optic-specific parameters.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_OpticAttachmentData
{
	GENERATED_BODY()

	/** Camera / eye-point local offset when aiming down sight with this optic equipped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Optic")
	FVector AimDownSightOffset = FVector::ZeroVector;

	/** Optical magnification factor (e.g. 1.0 = red dot / holographic, 4.0 = ACOG scope). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Optic", meta=(ClampMin="1.0", ClampMax="20.0"))
	float Magnification = 1.0f;

	/** Optional target FOV when aiming. 0.0 means calculate FOV dynamically from base FOV / Magnification. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Optic", meta=(ClampMin="0.0", ClampMax="120.0", Units="deg"))
	float TargetFieldOfViewDegrees = 0.0f;

	/** Reticle / crosshair UI texture for this optic. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Optic", meta=(AssetBundles="UI"))
	TSoftObjectPtr<UTexture2D> CrosshairTexture;
};

/**
 * Muzzle-specific parameters.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MuzzleAttachmentData
{
	GENERATED_BODY()

	/** If true, fires are treated as suppressed (adds CCB.State.Suppressed to fire context). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Muzzle")
	bool bIsSuppressed = false;

	/** Suppresses cosmetic muzzle flash visual effects. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Muzzle")
	bool bSuppressMuzzleFlash = false;

	/** Suppresses cosmetic bullet tracer line effects. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Muzzle")
	bool bSuppressTracer = false;
};

/**
 * Underbarrel-specific parameters.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_UnderbarrelAttachmentData
{
	GENERATED_BODY()

	/** Optional alternate attack definition (e.g. underbarrel grenade launcher or shotgun). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Underbarrel")
	TObjectPtr<UCCB_AttackDefinition> AlternateAttackDefinition = nullptr;
};

/**
 * Magazine-specific parameters.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MagazineAttachmentData
{
	GENERATED_BODY()

	/** Delta added to base weapon magazine capacity (positive for extended mags, negative for quick mags). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Magazine")
	int32 MagazineCapacityDelta = 0;

	/** Supported ammo type tags for this magazine. If empty, all archetype default ammos are permitted. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Magazine", meta=(Categories="CCB.Ammo"))
	TArray<FGameplayTag> SupportedAmmoTags;
};

/**
 * Authoritative attachment definition asset.
 * Defines slot, compatibility rules, stat modifiers, visual representation, and type-specific parameters.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_AttachmentDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_AttachmentDefinition();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** Tag identifying which slot this attachment occupies (e.g. CCB.Attachment.Slot.Muzzle). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment", meta=(Categories="CCB.Attachment.Slot"), AssetRegistrySearchable)
	FGameplayTag SlotTag;

	/** Unique tag representing this attachment instance (e.g. CCB.Attachment.Muzzle.SilencerA). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment", meta=(Categories="CCB.Attachment"), AssetRegistrySearchable)
	FGameplayTag AttachmentTag;

	/** Human-readable display name. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment")
	FText DisplayName;

	// Compatibility Rules
	/** Weapon archetypes permitted to equip this attachment (empty means all archetypes supporting this slot). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Compatibility", meta=(Categories="CoreCombat.Weapon"))
	FGameplayTagContainer SupportedArchetypeTags;

	/** Prerequisites: other attachments required to be equipped for this attachment to fit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Compatibility", meta=(Categories="CCB.Attachment"))
	FGameplayTagContainer RequiredAttachmentTags;

	/** Mutual exclusions: other attachments that cannot coexist with this attachment. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Compatibility", meta=(Categories="CCB.Attachment"))
	FGameplayTagContainer IncompatibleAttachmentTags;

	/** Incompatible group tags (e.g. only one heavy barrel modification allowed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Compatibility", meta=(Categories="CCB.Attachment.Group"))
	FGameplayTagContainer IncompatibleGroupTags;

	// Stat Modifiers
	/** Attribute modifiers applied when this attachment is equipped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Stats")
	TArray<FCCB_StatModifier> StatModifiers;

	// Visual Presentation
	/** Static mesh model for this attachment. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Visual", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UStaticMesh> AttachmentMesh;

	/** Default weapon socket name where this attachment mounts. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Visual")
	FName AttachSocketName = TEXT("MuzzleSocket");

	/** Socket overrides per weapon archetype category. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Visual", meta=(Categories="CoreCombat.Weapon"))
	TMap<FGameplayTag, FName> ArchetypeSocketOverrides;

	// Type-Specific Parameters
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Specialization")
	FCCB_OpticAttachmentData OpticData;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Specialization")
	FCCB_MuzzleAttachmentData MuzzleData;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Specialization")
	FCCB_UnderbarrelAttachmentData UnderbarrelData;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachment|Specialization")
	FCCB_MagazineAttachmentData MagazineData;

	/** Resolves the mounting socket for a given weapon archetype tag. */
	FName ResolveSocketName(const FGameplayTag& ArchetypeTag) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
