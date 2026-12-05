// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Chaos/ChaosEngineInterface.h"
#include "NiagaraSystem.h"
#include "Sound/SoundBase.h"
#include "Materials/MaterialInterface.h"
#include "CCB_BallisticMaterialTable.generated.h"

/** Ballistic interaction parameters for a single physical surface */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticMaterialEntry
{
	GENERATED_BODY()

	/** Name or description of this surface entry */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	FName SurfaceName = NAME_None;

	/** Resistance multiplier applied to physical thickness (e.g. Wood = 1.0, Concrete = 2.5, Steel = 6.0) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.1"))
	float PenetrationResistance = 1.0f;

	/** Fractional damage loss per cm of penetration (e.g. 0.02 = 2% per cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.0", ClampMax="1.0"))
	float DamageLossPerCm = 0.02f;

	/** Whether bullets can penetrate this material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	bool bCanPenetrate = true;

	/** Maximum grazing angle in degrees for ricochets (angle between trajectory and surface plane) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float MaxRicochetAngle = 15.0f;

	/** Energy/damage retention multiplier after a ricochet occurs (e.g. 0.6 = 60% damage remains) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.0", ClampMax="1.0"))
	float RicochetEnergyRetention = 0.6f;

	/** Fallback thickness in cm for single-sided meshes where back-face exit trace fails */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.1", Units="cm"))
	float DefaultThicknessCm = 10.0f;

	/** Visual impact effect Niagara asset */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UNiagaraSystem> ImpactVFX;

	/** Impact decal material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UMaterialInterface> ImpactDecal;

	/** Impact audio sound */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects", meta=(AssetBundles="Game"))
	TSoftObjectPtr<USoundBase> ImpactSound;
};

/**
 * Data asset mapping physical surfaces to ballistic penetration and ricochet behaviors.
 * Replaces hardcoded WorldStatic blocking with materials-driven ballistics.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_BallisticMaterialTable : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_BallisticMaterialTable();

	/** Specific surface properties mapped by physical surface type */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	TMap<TEnumAsByte<EPhysicalSurface>, FCCB_BallisticMaterialEntry> SurfaceEntries;

	/** Fallback entry used when surface is unmapped or unknown */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FCCB_BallisticMaterialEntry DefaultEntry;

	/** Look up ballistic parameters for a given physical surface */
	const FCCB_BallisticMaterialEntry& GetEntryForSurface(EPhysicalSurface SurfaceType) const;

	/** Factory creating a default configured table with common materials (Wood, Concrete, Metal, Flesh) */
	static UCCB_BallisticMaterialTable* CreateDefaultTable(UObject* Outer = nullptr);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
