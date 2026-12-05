#pragma once

#include "CoreMinimal.h"
#include "Modules/CCB_AttackModules.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Types/CCB_BallisticsTypes.h"
#include "Types/CCB_MeleeTypes.h"
#include "Types/CCB_StatTypes.h"
#include "CCB_BuiltinModules.generated.h"

class UAnimMontage;
class ACCB_Projectile;
class UCCB_AmmoTypeDefinition;
class UCCB_BallisticMaterialTable;
class UCCB_CombatRuleSet;
class UCCB_HitboxProfile;
class UNiagaraSystem;
class USoundBase;
class UStaticMesh;
class UCurveVector;
class UCCB_ShotgunPatternAsset;
class UCCB_GuardProfile;
class FCCB_MeleeWindowExecutor;
enum class ECCB_HitscanRewindResult : uint8;

UENUM(BlueprintType)
enum class ECCB_PresentationAnchor : uint8
{
	Instigator,
	Muzzle,
	Impact
};

namespace CCB_BuiltinModules
{
	CORECOMBAT_API int32 MakeShotSeed(const FCCB_AttackContext& Context, uint32 Salt = 0u);
}

UCLASS(DisplayName="CoreCombat Default Validation")
class CORECOMBAT_API UCCB_DefaultValidationModule : public UCCB_ValidationModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Validation")
	bool bRequireAbilitySystem = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Validation",
		meta=(Categories="CoreCombat.State,CCB.State"))
	FGameplayTagContainer BlockedSourceTags;

	virtual bool Validate_Implementation(const FCCB_AttackContext& Context,
		FText& OutFailureReason) const override;
};

UCLASS(DisplayName="CoreCombat Resource Cost")
class CORECOMBAT_API UCCB_ResourceCostModule : public UCCB_CostModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Cost")
	FCCB_ResourceCost Cost;

	/** Non-shipping opt-in for showcase/sandbox worlds intentionally running without a resource provider. Ignored in Shipping builds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Cost")
	bool bAllowMissingProviderInNonShipping = false;

	virtual bool Commit_Implementation(const FCCB_AttackContext& Context,
		FCCB_CostReceipt& OutReceipt, FText& OutFailureReason) const override;
	virtual void Rollback_Implementation(const FCCB_AttackContext& Context,
		const FCCB_CostReceipt& Receipt) const override;
};

UCLASS(DisplayName="CoreCombat Hitscan Targeting")
class CORECOMBAT_API UCCB_HitscanTargetingModule : public UCCB_TargetingModuleBase
{
	GENERATED_BODY()

public:
	UCCB_HitscanTargetingModule();

	/** Distance at which hitscan damage begins to fall off linearly. 0 disables falloff unless EndDistance > 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Falloff",
		meta=(ClampMin="0.0", Units="cm"))
	float DamageFalloffStartDistance = 0.0f;

	/** Distance at which hitscan damage reaches MinimumDamageScale. <= 0 means no falloff. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Falloff",
		meta=(ClampMin="0.0", Units="cm"))
	float DamageFalloffEndDistance = 0.0f;

	/** Floor scale for damage after DamageFalloffEndDistance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Falloff",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float MinimumDamageScale = 1.0f;

	static float CalculateDistanceDamageScale(float Distance,
		float FalloffStart, float FalloffEnd, float MinimumScale);
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="1.0", Units="cm"))
	float Range = 10000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting")
	bool bUseServerRewind = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting")
	TObjectPtr<UCCB_HitboxProfile> HitboxProfile;

	/** Multiplier applied to base weapon handling spread (1.0 = standard, custom for burst/alt modes). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0"))
	float SpreadScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg", DeprecatedProperty, DeprecationMessage="Base hip spread is owned by WeaponHandlingConfiguration. Use SpreadScale on module for variations."))
	float HipSpreadHalfAngleDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg", DeprecatedProperty, DeprecationMessage="Base aimed spread is owned by WeaponHandlingConfiguration. Use SpreadScale on module for variations."))
	float AimedSpreadHalfAngleDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float MovementSpreadHalfAngleDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float SpreadPerConsecutiveShotDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float MaximumConsecutiveSpreadDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", Units="s"))
	float BloomRecoveryDelaySeconds = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", Units="deg/s"))
	float BloomRecoveryDegreesPerSecond = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="1.0", Units="cm/s"))
	float FullMovementSpeedCentimetersPerSecond = 600.0f;

	/** Horizontal speed at or below which movement adds no spread. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", Units="cm/s"))
	float MovementSpreadNoPenaltySpeedCentimetersPerSecond = 111.0f;

	/** Crouched characters never receive movement spread, including transition momentum. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread")
	bool bIgnoreMovementSpreadWhileCrouched = true;

	/** In-air (jumping/falling) spread penalty half-angle in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float InAirSpreadPenaltyDegrees = 3.5f;

	/** Whether jumping or falling applies an additional spread penalty. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting|Spread")
	bool bApplyInAirSpreadPenalty = true;

	/** Temporary visualization of the exact server-authoritative hitscan ray. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Debug")
	bool bDrawDebugTrajectory = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Debug",
		meta=(ClampMin="0.0", Units="s", EditCondition="bDrawDebugTrajectory"))
	float DebugTrajectoryDuration = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Debug",
		meta=(ClampMin="0.1", Units="cm", EditCondition="bDrawDebugTrajectory"))
	float DebugTrajectoryThickness = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Debug",
		meta=(EditCondition="bDrawDebugTrajectory"))
	FLinearColor DebugTrajectoryColor = FLinearColor(0.0f, 0.75f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Debug")
	FLinearColor DebugHitColor = FLinearColor(1.0f, 0.1f, 0.05f, 1.0f);

	/** Global debug flags to enable debug trajectories across all hitscan weapons dynamically. */
	static bool bGlobalDrawDebugTrajectory;
	static float GlobalDebugTrajectoryDuration;
	static float GlobalDebugTrajectoryThickness;

	/** Maximum number of targets this hitscan shot can penetrate through. 0 means single target (no penetration). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Penetration",
		meta=(ClampMin="0", UIMin="0", UIMax="10"))
	int32 MaxPenetrations = 0;

	/** Multiplier applied to base damage for each successive penetrated target (e.g. 0.7 = 70% of previous hit's damage). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Penetration",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float PenetrationDamageMultiplier = 0.7f;

	/** If true, bullet penetration stops immediately when hitting static environment geometry (walls, floors, obstacles). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Penetration")
	bool bStopPenetrationOnWorldStatic = true;

	/** Optional ballistic material table for data-driven cover penetration via FCCB_PenetrationSolver. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Penetration")
	TObjectPtr<UCCB_BallisticMaterialTable> BallisticMaterialTable = nullptr;

	/** Penetration capability in cm of resistance=1.0 material. <= 0 derives default power from effective MaxPenetrations. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Penetration",
		meta=(ClampMin="0.0", Units="cm"))
	float PenetrationPowerCm = 0.0f;

	/** Optional ammunition definition override providing per-shot penetration/damage/velocity overlay scales. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Ammo")
	TObjectPtr<UCCB_AmmoTypeDefinition> AmmoDefinitionOverride = nullptr;

	/** Resolves effective max penetration count and successive damage multiplier for the attack context. */
	void ResolveEffectivePenetration(const FCCB_AttackContext& Context,
		int32& OutMaxPenetrations, float& OutDamageMultiplier) const;

	float ResolveEffectiveAimedSpread(const FCCB_AttackContext& Context) const;
	float ResolveEffectiveHipSpread(const FCCB_AttackContext& Context) const;
	float CalculateSpreadHalfAngleDegrees(bool bAiming,
		float HorizontalMovementSpeed, int32 ConsecutiveShotIndex) const;
	float CalculateSpreadHalfAngleDegreesFromBloom(float AimAlpha,
		float HorizontalMovementSpeed, float BloomDegrees,
		bool bInAir = false, float CustomAimedSpread = -1.0f,
		float CustomHipSpread = -1.0f) const;
	float RecoverBloom(float CurrentBloomDegrees,
		double SecondsSinceLastShot) const;
	float AdvanceBloom(float CurrentBloomDegrees) const;
	float ResolveSpreadHalfAngleDegrees(const FCCB_AttackContext& Context) const;
	FVector ResolveShotDirection(const FCCB_AttackContext& Context) const;
	static bool CanUseCurrentFrameFallback(bool bTargetHasServerRewind,
		ECCB_HitscanRewindResult RewindResult);

	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const override;
};

/** Deterministic multi-pellet pattern for authoritative pump-shotgun attacks. */
UCLASS(DisplayName="CoreCombat Fixed Pattern Shotgun Targeting")
class CORECOMBAT_API UCCB_ShotgunTargetingModule
	: public UCCB_HitscanTargetingModule
{
	GENERATED_BODY()

public:
	UCCB_ShotgunTargetingModule();

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Shotgun",
		meta=(ClampMin="1", ClampMax="32"))
	int32 PelletCount = 8;

	/** Optional shotgun pellet dispersion pattern asset (overrides FixedPelletPattern). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Shotgun")
	TObjectPtr<UCCB_ShotgunPatternAsset> PatternAsset = nullptr;

	/** Normalized X/Y offsets; points repeat deterministically when fewer than PelletCount. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Shotgun")
	TArray<FVector2D> FixedPelletPattern;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Targeting|Shotgun",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float PatternHalfAngleDegrees = 10.0f;

	FVector ResolvePelletDirection(const FCCB_AttackContext& Context,
		int32 PelletIndex) const;

	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits,
		FText& OutFailureReason) const override;
};

/** Authoritative ballistic trajectory simulation targeting module using UCCB_BallisticsSubsystem. */
UCLASS(DisplayName="CoreCombat Ballistic Targeting")
class CORECOMBAT_API UCCB_BallisticTargetingModule : public UCCB_HitscanTargetingModule
{
	GENERATED_BODY()

public:
	UCCB_BallisticTargetingModule();

	/** Configuration for the physical bullet simulation (velocity, gravity, drag, penetration). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Ballistics")
	FCCB_BallisticBulletConfig BulletConfig;

	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const override;
	virtual AActor* SpawnPredictedCosmetic(const FCCB_AttackContext& Context) const override;
};

UCLASS(DisplayName="CoreCombat Melee Sweep Targeting")
class CORECOMBAT_API UCCB_MeleeSweepTargetingModule : public UCCB_TargetingModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="1.0", Units="cm"))
	float Range = 170.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="1.0", Units="cm"))
	float SweepRadius = 45.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="0.0", Units="cm"))
	float StartOffset = 25.0f;

	/** Accepted swing arc, as a yaw half-angle measured from the attacker's facing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="1.0", ClampMax="180.0", Units="deg"))
	float MaxYawHalfAngleDegrees = 60.0f;

	/** Accepted vertical band above/below the attacker's location. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting",
		meta=(ClampMin="1.0", Units="cm"))
	float VerticalHalfHeightCentimeters = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Attack Window")
	bool bDeferToAttackWindow = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Attack Window",
		meta=(ClampMin="-1.0", Units="s"))
	float FallbackWindowDelay = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Attack Window",
		meta=(ClampMin="0.0", Units="s"))
	float FallbackWindowDuration = 0.18f;

	/** 烘焙的近战攻击窗口与轨迹配置 Profile（用于服务端权威轨迹防穿透判定） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Melee")
	FCCB_MeleeAttackProfile MeleeProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Targeting")
	TObjectPtr<UCCB_HitboxProfile> HitboxProfile;

	/**
	 * Pure arc acceptance test, exposed for automation tests. TargetPoint should be
	 * the closest point on the target's collision to the attacker location.
	 */
	static bool IsHitWithinMeleeArc(const FVector& AttackerLocation,
		const FVector& AttackerForward2D, const FVector& TargetPoint,
		float MaxRange, float CosMaxYawHalfAngle, float VerticalHalfHeight);

	/** Returns true when this melee module defines baked multi-frame trace windows. */
	bool HasBakedMeleeWindows() const { return MeleeProfile.Windows.Num() > 0; }

	/** Initializes a stateful melee executor aligned to the specified window start time. */
	bool BeginIncrementalWindow(const FCCB_AttackContext& Context,
		FCCB_MeleeWindowExecutor& InOutExecutor, int32 WindowIndex = 0) const;

	/** Steps an active melee window forward by DeltaSeconds against live world candidates. */
	bool StepIncrementalTargets(const FCCB_AttackContext& Context,
		FCCB_MeleeWindowExecutor& InOutExecutor, float DeltaSeconds,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const;

	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const override;
	virtual bool ShouldDeferToAttackWindow_Implementation() const override;
	virtual float GetFallbackWindowDelaySeconds_Implementation() const override;
	virtual float GetFallbackWindowDurationSeconds_Implementation() const override;
};

UCLASS(DisplayName="CoreCombat Projectile Targeting")
class CORECOMBAT_API UCCB_ProjectileTargetingModule : public UCCB_TargetingModuleBase
{
	GENERATED_BODY()

public:
	UCCB_ProjectileTargetingModule();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile")
	TSubclassOf<ACCB_Projectile> ProjectileClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UStaticMesh> ProjectileMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="0.0", Units="cm"))
	float SpawnOffset = 12.0f;

	/** Uses the equipped weapon's attach socket on the instigator mesh as the launch origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile")
	bool bUseWeaponAttachSocketAsLaunchOrigin = true;

	/** Camera-ray distance used to converge a hand-launched projectile toward the reticle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="1.0", Units="cm",
			EditCondition="bUseWeaponAttachSocketAsLaunchOrigin"))
	float AimConvergenceDistance = 10000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="1.0", Units="cm/s"))
	float InitialSpeed = 1600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile")
	float GravityScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile",
		meta=(ClampMin="0.1", Units="s"))
	float MaximumLifetime = 10.0f;

	/** Upward pitch added to the resolved launch direction; lobbed items use it for their arc. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(ClampMin="-45.0", ClampMax="45.0", Units="deg"))
	float LaunchPitchOffsetDegrees = 0.0f;

	/** Instigator Strength value at which the launch-speed multiplier equals 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(ClampMin="1.0"))
	float ReferenceStrength = 100.0f;

	/** Port A stat key resolved from ICCB_StatModifierSource around ReferenceStrength when computing launch speed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory")
	ECCB_StatKey StrengthStatKey = ECCB_StatKey::Damage_Base;

	/** 0 keeps the fixed legacy speed; 1 scales speed proportionally with Strength. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(ClampMin="0.0"))
	float StrengthSpeedInfluence = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float MinSpeedMultiplier = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(ClampMin="1.0"))
	float MaxSpeedMultiplier = 1.5f;

	/** Cosmetic yaw spin of the projectile mesh (plates tumble); never affects the flight path. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Projectile|Trajectory",
		meta=(Units="deg/s"))
	float SpinRateDegreesPerSecond = 0.0f;

	/** Zero keeps legacy direct-impact behavior; positive values enable radial damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion",
		meta=(ClampMin="0.0", Units="cm"))
	float ExplosionRadius = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion",
		meta=(ClampMin="0.0"))
	float CenterDamageScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion",
		meta=(ClampMin="0.0"))
	float EdgeDamageScale = 0.27f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion")
	bool bExplosionRequiresLineOfSight = true;

	/** Optional multi-stage falloff profile for radial damage (overrides simple linear falloff). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion")
	FCCB_FalloffProfile ExplosionFalloffProfile;

	/** Number of points checked on target for partial cover / line-of-sight occlusion (1 to 5). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Projectile|Explosion",
		meta=(ClampMin="1", ClampMax="5"))
	int32 LineOfSightSamplePoints = 3;

	/** Resolves the exact spawn point and direction used by both preview and authority. */
	bool ResolveLaunchTransform(const FCCB_AttackContext& Context,
		FVector& OutSpawnLocation, FVector& OutLaunchDirection) const;

	/**
	 * Deterministic launch-speed formula shared by the server spawn, the owning-client
	 * predicted cosmetic and the HUD trajectory preview. Pure data + one replicated
	 * attribute in, speed out — never fork this computation.
	 */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	float ComputeLaunchSpeed(float StrengthValue) const;

	/** Reads the instigator's Strength attribute, falling back to ReferenceStrength. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Projectile")
	float ResolveInstigatorStrength(const FCCB_AttackContext& Context) const;

	/** Builds direct or radial authoritative hits from a projectile impact. */
	bool BuildImpactHits(const FCCB_AttackContext& Context,
		const FHitResult& ImpactResult,
		TArray<FCCB_ValidatedHit>& OutHits) const;

	static float CalculateRadialDamageScale(float Distance, float Radius,
		float CenterScale, float EdgeScale);

	virtual bool AcquireTargets_Implementation(const FCCB_AttackContext& Context,
		TArray<FCCB_ValidatedHit>& OutHits, FText& OutFailureReason) const override;
	virtual AActor* SpawnPredictedCosmetic(const FCCB_AttackContext& Context) const override;

private:
	FVector ApplyLaunchPitch(const FVector& Direction) const;
};

UCLASS(DisplayName="CoreCombat Direct Damage Effect")
class CORECOMBAT_API UCCB_DirectDamageEffectModule : public UCCB_EffectModuleBase
{
	GENERATED_BODY()

public:
	UCCB_DirectDamageEffectModule();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Rules")
	TObjectPtr<UCCB_CombatRuleSet> RuleSetOverride;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects")
	bool bNotifyImpactReceiver = true;

	/** 是否计算部位倍率 (头、胸、肢体倍率结算) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects")
	bool bApplyHitRegionMultiplier = true;

	/** 多弹丸命中同一目标时是否合并基础伤害 (若开启则多弹丸基础伤害强行抹平为 1.0f，保持单测与下游统一倍率兼容；默认 false 精确结算部位倍率) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects")
	bool bConsolidateBaseDamageForMultiPellets = false;

	/** Optional guard profile used for defense / parry evaluation (if null, defaults to target profile or bypasses). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Defense")
	TObjectPtr<UCCB_GuardProfile> GuardProfileOverride;

	/** Optional ammunition definition override when resolving ActiveAmmoTag overlay multipliers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Ammo")
	TObjectPtr<UCCB_AmmoTypeDefinition> AmmoDefinitionOverride = nullptr;

	virtual bool ApplyEffects_Implementation(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
		FText& OutFailureReason) const override;
};

UCLASS(DisplayName="CoreCombat Impulse")
class CORECOMBAT_API UCCB_ImpulseEffectModule : public UCCB_EffectModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects",
		meta=(ClampMin="0.0"))
	float Strength = 400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects",
		meta=(ClampMin="0.0"))
	float UpwardStrength = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Effects")
	bool bVelocityChange = true;

	virtual bool ApplyEffects_Implementation(const FCCB_AttackContext& Context,
		const TArray<FCCB_ValidatedHit>& Hits, FCCB_AttackResult& InOutResult,
		FText& OutFailureReason) const override;
};

UCLASS(DisplayName="CoreCombat Montage Presentation")
class CORECOMBAT_API UCCB_MontagePresentationModule : public UCCB_PresentationModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(ClampMin="0.01"))
	float PlayRate = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation")
	FName StartSection;

	virtual void PlayPresentation_Implementation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const override;
	virtual void GatherPreloadAssets(TArray<FSoftObjectPath>& OutAssets) const override;
};

/** Local-camera recoil. Runtime recovery state remains on each CombatComponent. */
UCLASS(DisplayName="CoreCombat Camera Recoil Presentation")
class CORECOMBAT_API UCCB_CameraRecoilPresentationModule
	: public UCCB_PresentationModuleBase
{
	GENERATED_BODY()

public:
	// =========================================================================
	// Vertical Recoil (竖直后坐力 - Pitch)
	// =========================================================================

	/** Minimum vertical upward kick per shot in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Vertical",
		meta=(ClampMin="0.0", Units="deg"))
	float VerticalRecoilMinDegrees = 0.7f;

	/** Maximum vertical upward kick per shot in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Vertical",
		meta=(ClampMin="0.0", Units="deg"))
	float VerticalRecoilMaxDegrees = 0.9f;

	/** Additional vertical upward kick accumulated per consecutive shot in sustained fire. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Vertical",
		meta=(ClampMin="0.0", Units="deg"))
	float VerticalRecoilPerShotDegrees = 0.08f;

	/** Maximum cumulative vertical kick per shot in sustained fire. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Vertical",
		meta=(ClampMin="0.0", Units="deg"))
	float MaxVerticalRecoilDegrees = 2.2f;

	// =========================================================================
	// Horizontal Recoil (水平后坐力 - Yaw)
	// =========================================================================

	/** Minimum horizontal kick angle in degrees (negative kicks left, e.g. -0.3). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Horizontal",
		meta=(Units="deg"))
	float HorizontalRecoilMinDegrees = -0.3f;

	/** Maximum horizontal kick angle in degrees (positive kicks right, e.g. +0.5). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Horizontal",
		meta=(Units="deg"))
	float HorizontalRecoilMaxDegrees = 0.5f;

	/** Horizontal bias from -1.0 (pulls left) to +1.0 (pulls right). 0.0 is balanced random shake. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Horizontal",
		meta=(ClampMin="-1.0", ClampMax="1.0"))
	float HorizontalRecoilBias = 0.0f;

	/** Additional horizontal instability added per consecutive shot in sustained fire. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Horizontal",
		meta=(ClampMin="0.0", Units="deg"))
	float HorizontalRecoilPerShotDegrees = 0.04f;

	/** Maximum horizontal kick magnitude clamp in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Horizontal",
		meta=(ClampMin="0.0", Units="deg"))
	float MaxHorizontalRecoilDegrees = 1.2f;

	// =========================================================================
	// Multipliers & Procedural Pattern (瞄准与控制系数)
	// =========================================================================

	/** Recoil multiplier when aiming down sights (ADS). 0.65 = 35% recoil reduction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float AimingMultiplier = 0.65f;

	/** Recoil multiplier when hip-firing. Default is 1.0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", ClampMax="2.0"))
	float HipFireMultiplier = 1.0f;

	/** Optional vector curve defining (Yaw = X, Pitch = Y) recoil offset per shot index. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil|Pattern")
	TObjectPtr<UCurveVector> RecoilPatternCurve = nullptr;

	/** Optional deterministic spray pattern. X is yaw and Y is upward pitch, both in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil")
	TArray<FVector2D> RecoilPattern;

	/** Adds deterministic micro-variation without changing the authored spray curve. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil")
	bool bAddProceduralJitterToPattern = true;

	/** Multiplier applied to recoil of the very first shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0"))
	float FirstShotScale = 1.0f;

	/** Overall scale of recoil procedural randomness jitter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0"))
	float RecoilRandomness = 1.0f;

	/** Additional upward pitch climb accumulated per shot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", Units="deg"))
	float BurstClimbPerShot = 0.0f;

	// =========================================================================
	// View Recovery (后坐力回正系统)
	// =========================================================================

	/** If disabled, recoil permanently moves the view until the player corrects it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly,
		Category="CoreCombat|Presentation|Recoil")
	bool bRecoverViewRotation = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", Units="s",
			EditCondition="bRecoverViewRotation"))
	float RecoveryDelaySeconds = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.01", Units="deg/s",
			EditCondition="bRecoverViewRotation"))
	float RecoverySpeedDegreesPerSecond = 8.0f;

	/** Percentage of recoil to recover (0.0 to 1.0). 1.0 = 100% full recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", ClampMax="1.0", EditCondition="bRecoverViewRotation"))
	float RecoveryPercentage = 1.0f;

	/** Controls how quickly the recoil kick is applied to the view.
	 *  Higher values make the kick snappier; lower values make it smoother. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="1.0"))
	float KickApplicationSpeed = 20.0f;

	/** If true, player downward pitch input during recoil/recovery reduces remaining view recovery, preventing crosshair dip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(EditCondition="bRecoverViewRotation"))
	bool bCompensatePitchUserPull = true;

	/** If true, player opposite yaw input during recoil/recovery reduces remaining horizontal recovery. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(EditCondition="bRecoverViewRotation"))
	bool bCompensateYawUserPull = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", Units="deg"))
	float RandomPitchJitterDegrees = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Recoil",
		meta=(ClampMin="0.0", Units="deg"))
	float RandomYawJitterDegrees = 0.12f;

	/** Deterministically computes the pseudo-random seed for a recoil kick. */
	static uint32 CalculateShotSeed(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result);

	/** Calculates effective vertical (pitch) and horizontal (yaw) recoil kick for a shot. */
	void CalculateRecoilKick(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result, float& OutPitchKick, float& OutYawKick) const;

	/** Fraction of the authoritative view kick also applied as transient camera motion. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="2.0"))
	float CameraPitchImpulseMultiplier = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="2.0"))
	float CameraYawImpulseMultiplier = 0.16f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="5.0", Units="deg"))
	float CameraRollImpulseDegrees = 0.08f;

	/** Camera-local recoil displacement (X forward, Y right, Z up). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(Units="cm"))
	FVector CameraTranslationImpulseCentimeters = FVector(-0.65f, 0.0f, 0.08f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="10.0", Units="deg"))
	float CameraFieldOfViewImpulseDegrees = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.01", ClampMax="1.0", Units="s"))
	float CameraImpulseDurationSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="40.0", Units="Hz"))
	float CameraImpulseFrequencyHz = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Camera",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float CameraImpulseDampingRatio = 0.65f;

	virtual void PlayPresentation_Implementation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const override;
};

UCLASS(DisplayName="CoreCombat Spatial Sound Presentation")
class CORECOMBAT_API UCCB_SpatialSoundPresentationModule
	: public UCCB_PresentationModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio")
	ECCB_PresentationAnchor Anchor = ECCB_PresentationAnchor::Muzzle;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio")
	FName MuzzleComponentTag = TEXT("WeaponPresentation");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio")
	FName MuzzleSocketName = TEXT("Muzzle");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio",
		meta=(ClampMin="0.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Audio",
		meta=(ClampMin="0.01"))
	float PitchMultiplier = 1.0f;

	virtual void PlayPresentation_Implementation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const override;
	virtual void GatherPreloadAssets(TArray<FSoftObjectPath>& OutAssets) const override;
};

UCLASS(DisplayName="CoreCombat Niagara Presentation")
class CORECOMBAT_API UCCB_NiagaraPresentationModule
	: public UCCB_PresentationModuleBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UNiagaraSystem> System;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara")
	ECCB_PresentationAnchor Anchor = ECCB_PresentationAnchor::Muzzle;

	/** Useful for shotgun pellet decals; ignored unless Anchor is Impact. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara",
		meta=(EditCondition="Anchor == ECCB_PresentationAnchor::Impact"))
	bool bSpawnForEveryValidatedHit = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara")
	FName MuzzleComponentTag = TEXT("WeaponPresentation");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara")
	FName MuzzleSocketName = TEXT("Muzzle");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Presentation|Niagara",
		meta=(ClampMin="0.01"))
	float WorldScale = 1.0f;

	virtual void PlayPresentation_Implementation(const FCCB_AttackContext& Context,
		const FCCB_AttackResult& Result) const override;
	virtual void GatherPreloadAssets(TArray<FSoftObjectPath>& OutAssets) const override;
};
