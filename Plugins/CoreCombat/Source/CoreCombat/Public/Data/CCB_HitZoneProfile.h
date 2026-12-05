// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CCB_HitZoneProfile.generated.h"

UENUM(BlueprintType)
enum class ECCB_RewindPrecision : uint8
{
	Full,        // All mapped rigid bodies recorded
	Simplified,  // Head and Torso segments only
	Off          // No rewind tracking
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_HitZoneEntry
{
	GENERATED_BODY()

	/** Bone name or PhysicsAsset body name */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone")
	FName BoneOrBodyName = NAME_None;

	/** Hit zone categorization tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone", meta=(Categories="CCB.Zone,CoreCombat.HitRegion"))
	FGameplayTag ZoneTag;

	/** Precedence when rays intersect overlapping rigid bodies (higher takes precedence) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone")
	int32 Priority = 0;

	/** Damage scale retained after penetrating this body part (1.0 = lossless, 0.5 = 50% retained) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone", meta=(ClampMin="0.0", ClampMax="1.0"))
	float PenetrationDamageFactor = 0.8f;

	/** Rewind precision level for this specific body part */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone")
	ECCB_RewindPrecision RewindPrecision = ECCB_RewindPrecision::Full;
};

/** Table mapping body zones to damage multipliers */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ZoneMultiplierTable
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HitZone", meta=(Categories="CCB.Zone,CoreCombat.HitRegion"))
	TMap<FGameplayTag, float> Multipliers;

	/** Queries multiplier for a given zone tag with fallback */
	float GetMultiplier(const FGameplayTag& ZoneTag, float FallbackMult = 1.0f) const;

	/** Creates standard default multiplier table (Head 2.0x, Neck 1.5x, Chest 1.0x, Limbs 0.75x) */
	static FCCB_ZoneMultiplierTable MakeDefaultTable();
};

/**
 * Data asset configuring the mapping between character physics bodies and hit zones.
 * Shared across server-side lag compensation and real-time hit testing.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_HitZoneProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_HitZoneProfile();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HitZone")
	TArray<FCCB_HitZoneEntry> ZoneEntries;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HitZone", meta=(Categories="CCB.Zone,CoreCombat.HitRegion"))
	FGameplayTag DefaultZoneTag;

	/** Resolves body part into HitZone entry; falls back to default if unmapped */
	bool ResolveHitZone(FName BoneName, FCCB_HitZoneEntry& OutEntry) const;

	/** Resolves zone tag directly; falls back to DefaultZoneTag */
	FGameplayTag GetZoneTag(FName BoneName) const;

	/** Returns penetration damage retention factor for the specified bone */
	float GetPenetrationFactor(FName BoneName) const;

	/** Factory creating a standard UE Mannequin HitZone Profile */
	static UCCB_HitZoneProfile* CreateDefaultMannequinProfile(UObject* Outer = nullptr);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
