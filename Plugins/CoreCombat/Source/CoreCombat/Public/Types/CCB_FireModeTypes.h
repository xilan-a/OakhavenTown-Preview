// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_FireModeTypes.generated.h"

class UCCB_AttackDefinition;

/**
 * Fundamental weapon firing modes.
 */
UENUM(BlueprintType)
enum class ECCB_FireModeType : uint8
{
	/** Semi-automatic: fires one shot per trigger pull. Must release and pull again. */
	Semi,

	/** Burst fire: fires a preset count of rounds per trigger pull with fixed intra-burst interval and post-burst cooldown. */
	Burst,

	/** Fully automatic: continuously cycles rounds at configured RPM while trigger is held. */
	Auto,

	/** Charge-up: requires holding trigger for ChargeDurationSeconds before firing. */
	Charge,

	/** Spin-up: requires a warm-up spin delay before entering full-auto cycling. */
	SpinUp
};

/**
 * Data configuration for a single weapon fire mode.
 * Defined on UCCB_WeaponArchetype with optional sparse overrides on UCCB_WeaponDefinition.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FireModeConfig
{
	GENERATED_BODY()

	/** Identifying tag for this fire mode (e.g. CCB.FireMode.Auto). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode",
		meta=(Categories="CCB.FireMode"))
	FGameplayTag FireModeTag;

	/** High-level behavior archetype for this mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode")
	ECCB_FireModeType ModeType = ECCB_FireModeType::Auto;

	/** Base rounds-per-minute cycling rate for continuous or burst fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode",
		meta=(ClampMin="10.0", ClampMax="3000.0"))
	float RoundsPerMinute = 600.0f;

	/** Number of rounds fired per burst (Burst mode only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Burst",
		meta=(ClampMin="2", ClampMax="30"))
	int32 BurstCount = 3;

	/** Delay between consecutive rounds within the same burst. If <= 0, defaults to 60.0 / RPM. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Burst",
		meta=(ClampMin="0.0", Units="s"))
	float BurstIntervalSeconds = 0.08f;

	/** Mandatory cooldown after completing a burst cycle before another burst can initiate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Burst",
		meta=(ClampMin="0.0", Units="s"))
	float BurstCooldownSeconds = 0.20f;

	/** If true, releasing the trigger mid-burst will still fire out remaining rounds in the burst. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Burst")
	bool bBurstRequiresFullCycle = true;

	/** Time required to reach full charge (Charge mode only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Charge",
		meta=(ClampMin="0.05", Units="s"))
	float ChargeDurationSeconds = 0.50f;

	/** If true, shot fires automatically upon reaching full charge. If false, releases on trigger release. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Charge")
	bool bAutoReleaseOnFullCharge = false;

	/** Pre-firing warm-up time required before the first shot cycles (SpinUp mode only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|SpinUp",
		meta=(ClampMin="0.05", Units="s"))
	float SpinUpDurationSeconds = 0.40f;

	/** Time required for the spin mechanism to wind down after trigger is released. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|SpinUp",
		meta=(ClampMin="0.0", Units="s"))
	float SpinDownDurationSeconds = 0.30f;

	/** Required transition duration when switching into or out of this fire mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode",
		meta=(ClampMin="0.0", Units="s"))
	float ModeSwitchTimeSeconds = 0.30f;

	/** Independent spread multiplier applied while firing in this mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Handling",
		meta=(ClampMin="0.1", ClampMax="10.0"))
	float SpreadMultiplier = 1.0f;

	/** Independent recoil multiplier applied while firing in this mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode|Handling",
		meta=(ClampMin="0.1", ClampMax="10.0"))
	float RecoilMultiplier = 1.0f;

	/** Optional alternate attack definition (e.g. for underbarrel launchers or secondary modes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|FireMode", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UCCB_AttackDefinition> AlternateAttackDefinition = nullptr;

	/** Computes the nominal time between consecutive rounds (seconds) based on RPM. */
	double GetCycleIntervalSeconds() const
	{
		const double SafeRpm = FMath::Max(static_cast<double>(RoundsPerMinute), 1.0);
		return 60.0 / SafeRpm;
	}

	/** Returns effective interval between consecutive burst shots. */
	double GetEffectiveBurstIntervalSeconds() const
	{
		if (BurstIntervalSeconds > 0.0f) return BurstIntervalSeconds;
		return GetCycleIntervalSeconds();
	}
};
