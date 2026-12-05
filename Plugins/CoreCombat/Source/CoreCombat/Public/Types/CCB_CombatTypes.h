#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "Engine/NetSerialization.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_FireModeTypes.h"
#include "CCB_CombatTypes.generated.h"

class AController;
class UCCB_AttackDefinition;
class UCCB_CostModuleBase;
class UCCB_WeaponDefinition;
class UCurveVector;

UENUM(BlueprintType)
enum class ECCB_AttackResultCode : uint8
{
	Success,
	InvalidRequest,
	NoWeapon,
	NoAttack,
	ValidationFailed,
	CostFailed,
	TargetingFailed,
	EffectFailed,
	Cooldown,
	FriendlyFireBlocked,
	ActionBlocked
};

/** Replicated weapon action that gates authoritative fire and drives presentation. */
UENUM(BlueprintType)
enum class ECCB_WeaponActionState : uint8
{
	Ready,
	Reloading,
	Cycling
};

UENUM(BlueprintType)
enum class ECCB_ValidationRejectionReason : uint8
{
	None,
	OriginError,
	AngleError,
	TimeError,
	FireRateError,
	RevisionMismatch,
	ModeViolation,
	ActionRestricted,
	AttachmentIncompatible,
	Other
};

/**
 * Dynamic validation tolerances configuration (WP0.5; maps 1:1 to Phase 1 FCCB_RulesetValidation).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ValidationTolerances
{
	GENERATED_BODY()

	/** Base allowed error distance for shot origin (cm). Default: 160.0 cm to accommodate third-person shoulder camera and weapon muzzle offset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Validation", meta=(ClampMin="0.0"))
	float BaseOriginToleranceCm = 160.0f;

	/** Additional latency margin when estimating distance error due to network transit (seconds). Default: 0.05s (50ms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Validation", meta=(ClampMin="0.0"))
	float OriginLatencyMarginSeconds = 0.05f;

	/** Maximum allowed angle error between authoritative look direction and request aim direction (degrees). Default: 35.0 deg to support third-person shoulder convergence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Validation", meta=(ClampMin="0.0", ClampMax="90.0"))
	float AimAngleToleranceDegrees = 35.0f;

	/** Hard ceiling on lag compensation rewind / request age (seconds). Default: 0.30s (300ms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Validation", meta=(ClampMin="0.0"))
	float MaxRewindSeconds = 0.30f;

	/** Future request timestamp tolerance window (seconds). Default: 0.05s (50ms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Validation", meta=(ClampMin="0.0"))
	float FutureRequestToleranceSeconds = 0.05f;

	/** Computes dynamic origin tolerance based on character horizontal velocity and estimated RTT. */
	float ComputeDynamicOriginTolerance(float HorizontalSpeedCmPerSec, float RTTSeconds) const
	{
		return BaseOriginToleranceCm + HorizontalSpeedCmPerSec * FMath::Max(RTTSeconds + OriginLatencyMarginSeconds, 0.0f);
	}

	/** Computes dynamic max allowed request age: min(MaxRewindSeconds, RTT * 1.5 + Margin). */
	float ComputeDynamicRequestAgeLimit(float RTTSeconds) const
	{
		const float RttBasedLimit = RTTSeconds * 1.5f + OriginLatencyMarginSeconds;
		return FMath::Min(MaxRewindSeconds, RttBasedLimit);
	}
};

#ifndef CCB_NET_PROTOCOL_VERSION
#define CCB_NET_PROTOCOL_VERSION 0x00010000u
#endif

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AttackRequest
{
	GENERATED_BODY()

	/** Internal replay-protection sequence; uint32 intentionally stays native-only. */
	UPROPERTY()
	uint32 ClientSequence = 0;

	/** Stable identifier shared by every shot produced by one trigger hold. */
	UPROPERTY()
	uint32 FireSessionId = 0;

	/** Monotonic aim sample used to reject reordered unreliable held-input updates. */
	UPROPERTY()
	uint32 AimSampleSequence = 0;

	/** Zero-based shot ordinal within FireSessionId. */
	UPROPERTY()
	uint32 ShotIndexInSession = 0;

	/** Weapon revision counter for state synchronization (set to 0 in WP0.4). */
	UPROPERTY()
	uint16 WeaponRevision = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(Categories="CoreCombat.Attack"))
	FGameplayTag AttackTag;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantize AimOrigin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantizeNormal AimDirection = FVector::ForwardVector;

	/** Estimated server time from clock synchronization, not local wall-clock time. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	double ClientWorldTimeSeconds = 0.0;

	/** Client entity interpolation delay in milliseconds (0..255ms), subtracted by server for precision lag compensation */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	uint8 ClientInterpDelayMs = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bInputHeld = false;

	/** Packed flags bitmask for network serialization: bit 0: bInputHeld, bit 1: bExtendedOrigin, etc. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	uint8 Flags = 0;

	/** Computes the exact historical target observation timestamp to rewind to */
	double GetTargetRewindTimeSeconds() const
	{
		return ClientWorldTimeSeconds - static_cast<double>(ClientInterpDelayMs) * 0.001;
	}

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FCCB_AttackRequest> : public TStructOpsTypeTraitsBase2<FCCB_AttackRequest>
{
	enum
	{
		WithNetSerializer = true,
	};
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ResourceCost
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Cost",
		meta=(Categories="CoreCombat.Resource"))
	FGameplayTag ResourceTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Cost",
		meta=(ClampMin="1"))
	int32 Quantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Cost")
	bool bRecoverable = false;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_CostReceipt
{
	GENERATED_BODY()

	/**
	 * The module that committed this receipt.  Keeping the originating module
	 * in the ledger is important for custom cost modules: rollback must unwind
	 * the same transaction boundary instead of assuming every provider is a
	 * simple inventory adapter.  This is not replicated; attack contexts are
	 * authoritative/server-side bookkeeping.
	 */
	UPROPERTY(Transient, BlueprintReadOnly, Category="CoreCombat|Cost")
	TObjectPtr<UCCB_CostModuleBase> CostModule = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost")
	FGuid ProviderTransactionId;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost")
	TObjectPtr<UObject> ProviderObject = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost",
		meta=(Categories="CoreCombat.Resource"))
	FGameplayTag ResourceTag;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost")
	int32 Quantity = 0;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost")
	bool bRecoverable = false;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Cost")
	bool bCommitted = false;
};

UENUM(BlueprintType)
enum class ECCB_HitFeedbackTier : uint8
{
	None = 0,
	Environment,
	Normal,
	ArmorHit,
	Headshot,
	ArmorBroken,
	KillConfirm
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ValidatedHit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	TObjectPtr<AActor> TargetActor = nullptr;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	FHitResult HitResult;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit",
		meta=(Categories="CoreCombat.HitRegion,CCB.Zone"))
	FGameplayTag HitRegionTag;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit",
		meta=(ClampMin="0.0"))
	float HitRegionMultiplier = 1.0f;

	/** Independent pellet/range/explosion multiplier applied before armor mitigation. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit",
		meta=(ClampMin="0.0"))
	float DamageScale = 1.0f;

	/** Opaque elemental / status payload tags forwarded downstream untouched (WP2.8). */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit",
		meta=(Categories="CCB.Payload"))
	FGameplayTagContainer PayloadTags;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	bool bCriticalHit = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	bool bArmorHit = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	bool bShieldBroken = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Hit")
	bool bKilledTarget = false;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AttackResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	ECCB_AttackResultCode ResultCode = ECCB_AttackResultCode::InvalidRequest;

	/** Correlates native/network results without exposing unsupported uint32 to BP. */
	UPROPERTY()
	uint32 ClientSequence = 0;

	/** Stable client-authored correlation key for locally predicted automatic shots. */
	UPROPERTY()
	uint32 FireSessionId = 0;

	/** Zero-based shot ordinal within FireSessionId. */
	UPROPERTY()
	uint32 ShotIndexInSession = 0;

	/** Server-authored per-shot sequence. Unlike ClientSequence, this is unique for automatic fire. */
	UPROPERTY()
	uint32 AuthoritativeShotSequence = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0"))
	int32 ConsecutiveShotIndex = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", Units="deg"))
	float AccuracyBloomDegrees = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bWasAiming = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float AimAlpha = 0.0f;

	/** Compact authoritative shot geometry used by remote presentation modules. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantize10 ShotOrigin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantizeNormal ShotDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bHasImpact = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantize10 ImpactLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantizeNormal ImpactNormal = FVector::UpVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(Categories="CoreCombat.Failure,CCB.Failure"))
	FGameplayTag FailureTag;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TArray<FCCB_ValidatedHit> ValidatedHits;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	float TotalHealthDamage = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	float TotalPoiseDamage = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bAnyCharacterHit = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bAnyHeadshot = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bAnyArmorHit = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bAnyShieldBroken = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bAnyKilledTarget = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	uint8 PrimarySurfaceType = 0;

	/** Optional montage section override propagated to presentation (e.g. melee combo step). */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	FName OverrideMontageSection = NAME_None;

	bool IsSuccess() const { return ResultCode == ECCB_AttackResultCode::Success; }

	ECCB_HitFeedbackTier GetHighestHitFeedbackTier() const
	{
		if (bAnyKilledTarget) return ECCB_HitFeedbackTier::KillConfirm;
		if (bAnyShieldBroken) return ECCB_HitFeedbackTier::ArmorBroken;
		if (bAnyHeadshot) return ECCB_HitFeedbackTier::Headshot;
		if (bAnyArmorHit) return ECCB_HitFeedbackTier::ArmorHit;
		if (bAnyCharacterHit) return ECCB_HitFeedbackTier::Normal;
		if (bHasImpact) return ECCB_HitFeedbackTier::Environment;
		return ECCB_HitFeedbackTier::None;
	}

	static constexpr int32 MaxValidatedHits = 64;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FCCB_AttackResult> : public TStructOpsTypeTraitsBase2<FCCB_AttackResult>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/**
 * 2-byte Octahedral vector compression for unit normals.
 * Precision: max angular error < 0.5 degrees.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_OctahedralNormal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="CoreCombat|Compression")
	int8 EncodedX = 0;

	UPROPERTY(EditAnywhere, Category="CoreCombat|Compression")
	int8 EncodedY = 0;

	FCCB_OctahedralNormal() = default;
	explicit FCCB_OctahedralNormal(const FVector& UnitNormal);

	FVector ToVector() const;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FCCB_OctahedralNormal> : public TStructOpsTypeTraitsBase2<FCCB_OctahedralNormal>
{
	enum { WithNetSerializer = true };
};

/** Compact representation of an impact point for multicast replication (only ~10 bytes). */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_CompactHitPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Presentation")
	FVector_NetQuantize10 ImpactLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Presentation")
	FCCB_OctahedralNormal ImpactNormal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Presentation")
	uint8 SurfaceType = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Presentation")
	uint8 Flags = 0;

	bool IsCharacterHit() const { return (Flags & (1 << 0)) != 0; }
	void SetCharacterHit(bool bInHit) { if (bInHit) Flags |= (1 << 0); else Flags &= ~(1 << 0); }

	bool IsHeadshot() const { return (Flags & (1 << 1)) != 0; }
	void SetHeadshot(bool bInVal) { if (bInVal) Flags |= (1 << 1); else Flags &= ~(1 << 1); }

	bool IsArmorHit() const { return (Flags & (1 << 2)) != 0; }
	void SetArmorHit(bool bInVal) { if (bInVal) Flags |= (1 << 2); else Flags &= ~(1 << 2); }

	bool IsShieldBroken() const { return (Flags & (1 << 3)) != 0; }
	void SetShieldBroken(bool bInVal) { if (bInVal) Flags |= (1 << 3); else Flags &= ~(1 << 3); }

	bool IsKilledTarget() const { return (Flags & (1 << 4)) != 0; }
	void SetKilledTarget(bool bInVal) { if (bInVal) Flags |= (1 << 4); else Flags &= ~(1 << 4); }

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FCCB_CompactHitPoint> : public TStructOpsTypeTraitsBase2<FCCB_CompactHitPoint>
{
	enum { WithNetSerializer = true };
};

/** Compact multicast attack resolution payload for remote presentation. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_CompactAttackPayload
{
	GENERATED_BODY()

	UPROPERTY()
	uint16 FireSessionId = 0;

	UPROPERTY()
	uint16 ShotIndexInSession = 0;

	UPROPERTY()
	uint32 Seed = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	FVector_NetQuantize10 ShotOrigin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	FVector_NetQuantizeNormal ShotDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	uint8 Flags = 0;

	/** Optional montage section name serialized only when bit 7 of Flags is set. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	FName MontageSection = NAME_None;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	TArray<FCCB_CompactHitPoint> HitPoints;

	static constexpr int32 MaxHitPoints = 16;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);

	static FCCB_CompactAttackPayload FromAttackResult(const FCCB_AttackResult& Result, uint32 InSeed = 0);
	void ToAttackResult(FCCB_AttackResult& OutResult) const;
};

template<>
struct TStructOpsTypeTraits<FCCB_CompactAttackPayload> : public TStructOpsTypeTraitsBase2<FCCB_CompactAttackPayload>
{
	enum { WithNetSerializer = true };
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AttackContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TObjectPtr<AActor> InstigatorActor = nullptr;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TObjectPtr<AController> InstigatorController = nullptr;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TObjectPtr<UCCB_WeaponDefinition> WeaponDefinition = nullptr;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TObjectPtr<UCCB_AttackDefinition> AttackDefinition = nullptr;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TObjectPtr<UObject> ResourceProviderObject = nullptr;

	/** Receipts committed by the cost phase. Deferred targeting (projectiles/melee windows)
	 * keeps these receipts so recoverable resources can be restored exactly. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	TArray<FCCB_CostReceipt> CommittedCosts;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FCCB_AttackRequest Request;

	/** Cached deterministic center direction so targeting never applies spread twice. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	FVector_NetQuantizeNormal ResolvedShotDirection = FVector::ForwardVector;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bHasResolvedShotDirection = false;

	/** Server-authored metadata consumed by deterministic targeting and presentation modules. */
	UPROPERTY()
	uint32 AuthoritativeShotSequence = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0"))
	int32 ConsecutiveShotIndex = 0;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", Units="deg"))
	float AccuracyBloomDegrees = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack")
	bool bWasAiming = false;

	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float AimAlpha = 0.0f;

	/** Active ammunition tag for this shot (WP2.8). */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(Categories="CCB.Ammo"))
	FGameplayTag ActiveAmmoTag;

	/** Opaque status/elemental payload tags inherited from ammo and attachments (WP2.8). */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack",
		meta=(Categories="CCB.Payload"))
	FGameplayTagContainer ActivePayloadTags;

	/** Combo/attack-step damage multiplier applied by direct damage effect modules. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack", meta=(ClampMin="0.0"))
	float DamageMultiplier = 1.0f;

	/** Combo/attack-step poise damage multiplier applied by direct damage effect modules. */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Attack", meta=(ClampMin="0.0"))
	float PoiseMultiplier = 1.0f;

	/** Optional montage section override (e.g. from active melee combo node). */
	UPROPERTY(BlueprintReadWrite, Category="CoreCombat|Presentation")
	FName OverrideMontageSection = NAME_None;

	/** True when AcquireTargets is invoked for a single incremental melee window frame step. */
	UPROPERTY(Transient)
	bool bIsIncrementalWindowStep = false;

	/** Start timestamp (seconds) for an incremental melee window frame step. */
	UPROPERTY(Transient)
	float WindowStepStartTimeSeconds = 0.0f;

	/** Delta duration (seconds) for an incremental melee window frame step. */
	UPROPERTY(Transient)
	float WindowStepDeltaSeconds = 0.0f;
};

/** Provider-neutral ammunition state for the currently equipped weapon. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponResourceSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	bool bHasMagazine = false;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	int32 MagazineRounds = 0;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	int32 MagazineCapacity = 0;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	int32 RoundsPerUse = 1;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	int32 ReserveRounds = 0;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ReloadCommitResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	int32 RoundsLoaded = 0;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Resources")
	FCCB_WeaponResourceSnapshot ResourceSnapshot;
};

/**
 * Convert double seconds to integer milliseconds with NaN/negative/overflow protection.
 */
FORCEINLINE uint32 CCB_SecondsToMs(double Seconds)
{
	if (!FMath::IsFinite(Seconds) || Seconds <= 0.0) return 0u;
	const double TotalMs = FMath::FloorToDouble(Seconds * 1000.0);
	const double WrappedMs = FMath::Clamp(FMath::Fmod(TotalMs, 4294967296.0), 0.0, 4294967295.0);
	return static_cast<uint32>(WrappedMs);
}

/**
 * Convert integer milliseconds to double seconds.
 */
FORCEINLINE double CCB_MsToSeconds(uint32 Milliseconds)
{
	return static_cast<double>(Milliseconds) * 0.001;
}

/**
 * Calculates wrap-around safe signed time delta: TimeA - TimeB in milliseconds.
 * Safe across uint32 rollover boundaries (~49.7 days).
 * Positive if TimeA is newer/later than TimeB; Negative if TimeA is older/earlier than TimeB.
 */
FORCEINLINE int32 CCB_TimeDeltaMs(uint32 TimeA, uint32 TimeB)
{
	return static_cast<int32>(TimeA - TimeB);
}

/**
 * Checks whether TimeA is strictly newer (later) than TimeB, accounting for 32-bit wrap-around.
 */
FORCEINLINE bool CCB_TimeIsNewer(uint32 TimeA, uint32 TimeB)
{
	return CCB_TimeDeltaMs(TimeA, TimeB) > 0;
}

/**
 * Checks whether TimeA is strictly older (earlier) than TimeB, accounting for 32-bit wrap-around.
 */
FORCEINLINE bool CCB_TimeIsOlder(uint32 TimeA, uint32 TimeB)
{
	return CCB_TimeDeltaMs(TimeA, TimeB) < 0;
}

/**
 * Individual clock synchronization sample containing probe RTT and offset.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ClockSyncSample
{
	GENERATED_BODY()

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	uint8 PingId = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double RTT = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double ServerTimeOffset = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double ClientReceiveTime = 0.0;
};

/**
 * Pure-logic clock synchronization state (decoupled from RPC transport).
 * Samples client/server ping-pong times, maintains a sliding window of recent samples,
 * selects the minimum RTT probe to minimize queuing jitter, and applies exponential smoothing.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ClockSync
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxSampleCount = 8;
	static constexpr int32 InitialFastSampleTarget = 8;
	static constexpr double FastSampleInterval = 0.2;
	static constexpr double RegularSampleInterval = 1.5;
	static constexpr double PingTimeoutDuration = 1.0;
	static constexpr double DiscontinuityThreshold = 0.1;

	FCCB_ClockSync();

	void Reset();

	bool ShouldSendPing(double CurrentLocalTimeSeconds, uint8& OutPingId);
	void RegisterPingSent(uint8 PingId, double ClientSendTimeSeconds);
	bool ProcessPong(uint8 PingId, double ClientSendTimeSeconds, double ServerTimeSeconds, double ClientReceiveTimeSeconds);

	double EstimateServerTime(double CurrentLocalTimeSeconds, double FallbackServerTimeSeconds = 0.0) const;
	double GetSmoothedRTT() const { return SmoothedRTT; }
	double GetClockSyncUncertainty() const { return MinRTT * 0.5; }
	bool IsSynchronized() const { return SampleCount > 0; }
	int32 GetSampleCount() const { return SampleCount; }
	double GetMinRTT() const { return MinRTT; }
	double GetSmoothedOffset() const { return SmoothedOffset; }

private:
	void UpdateEstimation();

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	TArray<FCCB_ClockSyncSample> Samples;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	int32 SampleCount = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	int32 NextSampleIndex = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double SmoothedOffset = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double SmoothedRTT = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double MinRTT = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	uint8 NextPingId = 1;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	uint8 PendingPingId = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	double LastPingSendTime = -100.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	bool bWaitingForPong = false;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|ClockSync")
	int32 TotalSuccessfulPongs = 0;
};

/**
 * Dual-layer server authoritative fire rate validator and token bucket.
 * Layer 1: Validates client shot interval against weapon cycle time (with configurable tolerance).
 * Layer 2: Server-side token bucket with burst capacity to absorb UDP batch arrival jitter while strictly bounding overall throughput.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FireRateValidator
{
	GENERATED_BODY()

public:
	static constexpr float DefaultIntervalTolerance = 0.10f; // 10% tolerance on adjacent client intervals
	static constexpr float DefaultRateTolerance = 0.05f;     // 5% rate allowance for network/clock drift
	static constexpr float DefaultBurstCapacity = 10.0f;     // Accommodates max batch (8) + 2 margin
	static constexpr int32 SuspiciousViolationThreshold = 5;

	FCCB_FireRateValidator();

	/** Initializes or reconfigures for a specific weapon RPM. */
	void Initialize(float InRPM, double ServerStartTimeSeconds);

	/**
	 * Validates a single shot request using both Layer 1 (interval) and Layer 2 (token bucket).
	 * @param ClientShotTimeSeconds Estimated server time stamped on the shot request
	 * @param ServerReceiveTimeSeconds Current authoritative server time when processing
	 * @param OutFailureReason Detailed reason text if validation fails
	 * @return True if shot conforms to fire rate constraints, False if rate-limited or illegal
	 */
	bool ValidateShot(double ClientShotTimeSeconds, double ServerReceiveTimeSeconds, FText& OutFailureReason);

	void Reset();
	void SetRPM(float InRPM);

	bool IsSpeedHackSuspected() const { return bSuspectedSpeedHack; }
	int32 GetConsecutiveViolations() const { return ConsecutiveViolations; }
	int32 GetTotalViolations() const { return TotalViolations; }
	float GetCurrentTokens() const { return CurrentTokens; }
	double GetCycleSeconds() const { return CycleSeconds; }
	float GetRPM() const { return RPM; }

private:
	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	float RPM = 600.0f;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	double CycleSeconds = 0.1;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	double LastClientShotTime = -1.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	double LastServerRefillTime = 0.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	float CurrentTokens = 10.0f;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	int32 ConsecutiveViolations = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	int32 TotalViolations = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireRate")
	bool bSuspectedSpeedHack = false;
};

/**
 * Authoritative validator for fire-mode temporal constraints (Burst count limit, intra-burst intervals,
 * post-burst cooldown, Charge accumulation, and SpinUp completion).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FireModeValidator
{
	GENERATED_BODY()

	static constexpr float DefaultTimingToleranceSeconds = 0.05f;

	/**
	 * Validates an incoming shot request against the active fire mode rules.
	 * @param ModeConfig The active fire mode parameters.
	 * @param FireSessionId Fire session identifier from attack request.
	 * @param ShotIndexInSession Zero-based shot ordinal within this session.
	 * @param ClientShotTimeSeconds Time stamped on the shot request.
	 * @param SessionStartTimeSeconds Estimated server time when trigger was pulled.
	 * @param OutFailureReason Explanatory failure reason if rejected.
	 * @return True if valid, False if illegal traffic or mode constraint violated.
	 */
	bool ValidateModeShot(const FCCB_FireModeConfig& ModeConfig, uint32 FireSessionId, uint32 ShotIndexInSession,
		double ClientShotTimeSeconds, double SessionStartTimeSeconds, FText& OutFailureReason);

	void Reset();

	int32 GetBurstShotsCount() const { return ShotsInCurrentSession; }
	double GetLastBurstEndTime() const { return LastBurstEndTime; }

private:
	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireMode")
	uint32 ActiveSessionId = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireMode")
	int32 ShotsInCurrentSession = 0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireMode")
	double LastShotTimeSeconds = -1.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireMode")
	double LastBurstEndTime = -1.0;

	UPROPERTY(VisibleInstanceOnly, Category="CoreCombat|FireMode")
	bool bActiveSessionWasBurst = false;
};

/** Redundant batch payload for unreliable shot submission. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ShotBatch
{
	GENERATED_BODY()

	static constexpr int32 MaxShotsPerBatch = 16;

	UPROPERTY()
	uint32 FireSessionId = 0;

	UPROPERTY()
	TArray<FCCB_AttackRequest> Shots;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FCCB_ShotBatch> : public TStructOpsTypeTraitsBase2<FCCB_ShotBatch>
{
	enum
	{
		WithNetSerializer = true,
	};
};

/** Pure recoil calculation configuration decoupled from any UObject or rendering pipeline. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_RecoilModelConfiguration
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Vertical")
	float VerticalRecoilMinDegrees = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Vertical")
	float VerticalRecoilMaxDegrees = 0.9f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Vertical")
	float VerticalRecoilPerShotDegrees = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Vertical")
	float MaxVerticalRecoilDegrees = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Horizontal")
	float HorizontalRecoilMinDegrees = -0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Horizontal")
	float HorizontalRecoilMaxDegrees = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Horizontal")
	float HorizontalRecoilBias = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Horizontal")
	float HorizontalRecoilPerShotDegrees = 0.04f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Horizontal")
	float MaxHorizontalRecoilDegrees = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Jitter")
	float RandomPitchJitterDegrees = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Jitter")
	float RandomYawJitterDegrees = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Pattern")
	TObjectPtr<UCurveVector> RecoilPatternCurve = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Pattern")
	TArray<FVector2D> RecoilPattern;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Pattern")
	bool bAddProceduralJitterToPattern = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|FirstShot", meta=(ClampMin="0.0"))
	float FirstShotScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Randomness", meta=(ClampMin="0.0"))
	float RecoilRandomness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Randomness", meta=(ClampMin="0.0"))
	float RulesetRandomnessScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Climb", meta=(ClampMin="0.0"))
	float BurstClimbPerShot = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Multipliers")
	float AimingMultiplier = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Multipliers")
	float HipFireMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Multipliers")
	float RecoilControlMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil|Multipliers")
	float RecoilStabilizationMultiplier = 1.0f;
};

/** Shooter transient state for recoil calculation. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_RecoilState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Recoil")
	bool bIsAiming = false;
};

/**
 * Pure recoil model function (decoupled from any UObject or rendering pipeline).
 * Computes authoritative pitch and yaw angular recoil displacement for a specific shot.
 */
CORECOMBAT_API void CCB_ComputeRecoilStep(
	int32 ShotIndex,
	uint32 Seed,
	const FCCB_RecoilModelConfiguration& ResolvedStats,
	const FCCB_RecoilState& State,
	float& OutDeltaPitch,
	float& OutDeltaYaw);

CORECOMBAT_API FVector2D CCB_ComputeRecoilStep(
	int32 ShotIndex,
	uint32 Seed,
	const FCCB_RecoilModelConfiguration& ResolvedStats,
	const FCCB_RecoilState& State);

namespace CCB_Math
{
	/**
	 * Evaluates a second-order critically damped harmonic oscillator using closed-form analytical solution:
	 *   x(t) = (C1 + C2 * t) * exp(-omega * t)
	 *   v(t) = (v0 - omega * C2 * t) * exp(-omega * t)
	 * Guaranteed unconditionally stable, non-oscillating and monotonic for any DeltaTime >= 0.
	 */
	template<typename T>
	FORCEINLINE void StepCriticallyDamped(T& InOutPosition, T& InOutVelocity, float AngularFrequency, float DeltaTime)
	{
		if (DeltaTime <= 0.0f) return;
		const T Omega = static_cast<T>(FMath::Max(AngularFrequency, 0.001f));
		const T ExpTerm = static_cast<T>(FMath::Exp(-Omega * static_cast<T>(DeltaTime)));
		const T C1 = InOutPosition;
		const T C2 = InOutVelocity + Omega * C1;
		InOutPosition = (C1 + C2 * static_cast<T>(DeltaTime)) * ExpTerm;
		InOutVelocity = (InOutVelocity - Omega * C2 * static_cast<T>(DeltaTime)) * ExpTerm;
	}

	/**
	 * Evaluates a second-order damped spring oscillator using exact analytical solutions for any damping ratio:
	 *   - Underdamped (0 <= zeta < 1): exponentially decaying sinusoidal oscillation
	 *   - Critically damped (zeta == 1): fastest monotonic return without overshoot
	 *   - Overdamped (zeta > 1): two decaying exponential modes
	 * Unconditionally stable across all frame rates (30, 60, 120, 144+ fps) and time steps.
	 */
	template<typename T>
	FORCEINLINE void StepDampedSpring(T& InOutPosition, T& InOutVelocity, float AngularFrequency, float DampingRatio, float DeltaTime)
	{
		if (DeltaTime <= 0.0f) return;
		const T Omega = static_cast<T>(FMath::Max(AngularFrequency, 0.001f));
		const T Zeta = static_cast<T>(FMath::Max(DampingRatio, 0.0f));

		if (FMath::IsNearlyEqual(static_cast<float>(Zeta), 1.0f, 1e-4f))
		{
			StepCriticallyDamped(InOutPosition, InOutVelocity, AngularFrequency, DeltaTime);
			return;
		}

		if (Zeta < static_cast<T>(1.0))
		{
			const T OmegaD = Omega * FMath::Sqrt(static_cast<T>(1.0) - Zeta * Zeta);
			const T ExpTerm = static_cast<T>(FMath::Exp(-Zeta * Omega * static_cast<T>(DeltaTime)));
			const T SinVal = static_cast<T>(FMath::Sin(OmegaD * static_cast<T>(DeltaTime)));
			const T CosVal = static_cast<T>(FMath::Cos(OmegaD * static_cast<T>(DeltaTime)));
			const T X0 = InOutPosition;
			const T V0 = InOutVelocity;
			const T C1 = X0;
			const T C2 = (V0 + Zeta * Omega * X0) / OmegaD;
			InOutPosition = ExpTerm * (C1 * CosVal + C2 * SinVal);
			InOutVelocity = ExpTerm * (V0 * CosVal - (Zeta * Omega * C2 + OmegaD * C1) * SinVal);
			return;
		}

		// Overdamped
		const T SqrtZeta = FMath::Sqrt(Zeta * Zeta - static_cast<T>(1.0));
		const T R1 = -Omega * (Zeta - SqrtZeta);
		const T R2 = -Omega * (Zeta + SqrtZeta);
		const T X0 = InOutPosition;
		const T V0 = InOutVelocity;
		const T C2 = (V0 - R1 * X0) / (R2 - R1);
		const T C1 = X0 - C2;
		const T Exp1 = static_cast<T>(FMath::Exp(R1 * static_cast<T>(DeltaTime)));
		const T Exp2 = static_cast<T>(FMath::Exp(R2 * static_cast<T>(DeltaTime)));
		InOutPosition = C1 * Exp1 + C2 * Exp2;
		InOutVelocity = C1 * R1 * Exp1 + C2 * R2 * Exp2;
	}

	FORCEINLINE void StepDampedSpring(FVector& InOutPosition, FVector& InOutVelocity, float AngularFrequency, float DampingRatio, float DeltaTime)
	{
		if (DeltaTime <= 0.0f) return;
		StepDampedSpring(InOutPosition.X, InOutVelocity.X, AngularFrequency, DampingRatio, DeltaTime);
		StepDampedSpring(InOutPosition.Y, InOutVelocity.Y, AngularFrequency, DampingRatio, DeltaTime);
		StepDampedSpring(InOutPosition.Z, InOutVelocity.Z, AngularFrequency, DampingRatio, DeltaTime);
	}

	FORCEINLINE void StepDampedSpring(FRotator& InOutRotation, FRotator& InOutAngularVelocity, float AngularFrequency, float DampingRatio, float DeltaTime)
	{
		if (DeltaTime <= 0.0f) return;
		StepDampedSpring(InOutRotation.Pitch, InOutAngularVelocity.Pitch, AngularFrequency, DampingRatio, DeltaTime);
		StepDampedSpring(InOutRotation.Yaw, InOutAngularVelocity.Yaw, AngularFrequency, DampingRatio, DeltaTime);
		StepDampedSpring(InOutRotation.Roll, InOutAngularVelocity.Roll, AngularFrequency, DampingRatio, DeltaTime);
	}
}
