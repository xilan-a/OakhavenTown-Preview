#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_ActionTypes.h"
#include "Types/CCB_MeleeComboTypes.h"
#include "CCB_WeaponDefinition.generated.h"

class UAnimMontage;
class UCCB_AttackDefinition;
class UCCB_FeelProfile;
class USkeletalMesh;
class UStaticMesh;
class UTexture2D;

UENUM(BlueprintType)
enum class ECCB_AttackAimRequirement : uint8
{
	Any,
	NotAiming,
	Aiming
};

UENUM(BlueprintType)
enum class ECCB_AimIndicatorType : uint8
{
	None,
	Crosshair,
	ProjectileTrajectory,
	SniperScope
};

UENUM(BlueprintType)
enum class ECCB_ReloadStyle : uint8
{
	Magazine,
	PerRound
};

/** Timing and view-response data shared by CCB, HUD and host-project adapters. */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponHandlingConfiguration
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s"))
	float AimInSeconds = 0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s"))
	float AimOutSeconds = 0.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="5.0", ClampMax="170.0", Units="deg"))
	float AimedFieldOfViewDegrees = 65.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling")
	ECCB_ReloadStyle ReloadStyle = ECCB_ReloadStyle::Magazine;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s", EditCondition="ReloadStyle == ECCB_ReloadStyle::Magazine"))
	float TacticalReloadSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s", EditCondition="ReloadStyle == ECCB_ReloadStyle::Magazine"))
	float EmptyReloadSeconds = 2.4f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s", EditCondition="ReloadStyle == ECCB_ReloadStyle::PerRound"))
	float ReloadStartSeconds = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s", EditCondition="ReloadStyle == ECCB_ReloadStyle::PerRound"))
	float ReloadInsertSeconds = 0.55f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s", EditCondition="ReloadStyle == ECCB_ReloadStyle::PerRound"))
	float ReloadEndSeconds = 0.35f;

	/** Bolt/pump lockout after a successful shot; zero means no cycle action. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling",
		meta=(ClampMin="0.0", Units="s"))
	float CycleSeconds = 0.0f;

	/** Design-facing carried mass. Zero selects the tag-based classic firearm preset. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Weight",
		meta=(ClampMin="0.0", ClampMax="50.0", Units="kg"))
	float WeaponMassKilograms = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Weight",
		meta=(ClampMin="0.05", ClampMax="1.25"))
	float MovementSpeedMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Weight",
		meta=(ClampMin="0.05", ClampMax="1.25"))
	float AimingMovementSpeedMultiplier = 0.85f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Weight")
	bool bCanSprint = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Weight",
		meta=(EditCondition="bCanSprint"))
	bool bCanSprintWhileAiming = false;

	/** Scales all continuous weapon camera motion without changing recoil aim displacement. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="3.0"))
	float CameraMotionMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="2.0", Units="deg"))
	float IdleSwayPitchDegrees = 0.035f;

	/** Base spread half-angle when aiming in degrees; 0 means use weapon tag preset / module setting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float AimedSpreadDegrees = 0.0f;

	/** Base spread half-angle in hip fire in degrees; 0 means use weapon tag preset / module setting. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Spread",
		meta=(ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float HipSpreadDegrees = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="2.0", Units="deg"))
	float IdleSwayYawDegrees = 0.05f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="5.0", Units="Hz"))
	float IdleSwayFrequencyHz = 0.85f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="5.0", Units="cm"))
	float MovementBobVerticalCentimeters = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="5.0", Units="cm"))
	float MovementBobLateralCentimeters = 0.22f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="5.0", Units="deg"))
	float MovementBobRollDegrees = 0.1f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="8.0", Units="Hz"))
	float MovementBobFrequencyHz = 1.7f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Camera",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float AimingCameraMotionMultiplier = 0.32f;

	/** Scales vertical upward recoil pitch; e.g. 0.8 reduces vertical kick by 20%. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Recoil",
		meta=(ClampMin="0.05", ClampMax="3.0"))
	float RecoilControlMultiplier = 1.0f;

	/** Scales horizontal recoil yaw jitter and bias; e.g. 0.7 reduces side-to-side jitter by 30%. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Recoil",
		meta=(ClampMin="0.05", ClampMax="3.0"))
	float RecoilStabilizationMultiplier = 1.0f;

	/** Hard delay required to fire after transitioning from sprinting. 0 means instant fire. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|Mobility",
		meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
	float SprintToFireDelaySeconds = 0.0f;

	/** Visual weapon model displacement scale (first-person spring impulse). 1.0 is standard. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="0.0", ClampMax="5.0"))
	float GunKickMultiplier = 1.0f;

	/** Ratio of view kick (camera rotation) vs gun kick (model kick).
	 *  1.0 = equal, 0.65 = subtle camera kick with punchy gun model reaction (COD style). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="0.0", ClampMax="2.0"))
	float ViewKickToGunKickRatio = 0.65f;

	/** Angular frequency (omega) for gun kick recovery spring in rad/s. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="1.0", ClampMax="200.0", Units="rad/s"))
	float GunKickSpringFrequency = 45.0f;

	/** Damping ratio (zeta) for gun kick spring. 1.0 = critical damping (no oscillation). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="0.0", ClampMax="5.0"))
	float GunKickDampingRatio = 1.0f;

	/** Base translation kick impulse applied per shot (X=recoil backward, Y=lateral, Z=muzzle rise). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick")
	FVector GunKickTranslationKick = FVector(-20.0f, 0.0f, 7.5f);

	/** Base rotation kick impulse applied per shot (Pitch=upward muzzle rise, Yaw=lateral, Roll=twist). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick")
	FRotator GunKickRotationKick = FRotator(16.0f, 0.0f, 0.0f);

	/** Lateral translation kick multiplier per unit horizontal bias. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="0.0", ClampMax="20.0"))
	float GunKickHorizontalTranslationBias = 3.5f;

	/** Lateral rotation yaw kick multiplier per unit horizontal bias. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="0.0", ClampMax="20.0"))
	float GunKickHorizontalYawBias = 5.0f;

	/** Lateral rotation roll twist multiplier per unit horizontal bias. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling|GunKick",
		meta=(ClampMin="-20.0", ClampMax="20.0"))
	float GunKickHorizontalRollBias = -2.5f;

	float ResolveMovementSpeedMultiplier(float AimAlpha) const;
	bool AllowsSprinting(float AimAlpha) const;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponAimConfiguration
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Aim")
	bool bCanAim = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Aim",
		meta=(Categories="CoreCombat.Input", EditCondition="bCanAim"))
	FGameplayTag PrimaryInputTagWhileAiming;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Aim",
		meta=(EditCondition="bCanAim"))
	ECCB_AimIndicatorType IndicatorType = ECCB_AimIndicatorType::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Aim",
		meta=(EditCondition="bCanAim"))
	bool bShowIndicatorWhenNotAiming = false;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AttackBinding
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon",
		meta=(Categories="CoreCombat.Input"))
	FGameplayTag InputTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon")
	TObjectPtr<UCCB_AttackDefinition> AttackDefinition = nullptr;

	/** Optional replacement used by the same input while the weapon is aiming. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon")
	TObjectPtr<UCCB_AttackDefinition> AimedAttackDefinition = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon")
	ECCB_AttackAimRequirement AimRequirement = ECCB_AttackAimRequirement::Any;
};

class UCCB_WeaponArchetype;

/**
 * Sparse handling override container.
 * Only properties explicitly flagged with bOverride_* are applied over the Archetype baseline.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponHandlingOverrides
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_AimInSeconds = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_AimInSeconds", ClampMin="0.0", Units="s"))
	float AimInSeconds = 0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_AimOutSeconds = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_AimOutSeconds", ClampMin="0.0", Units="s"))
	float AimOutSeconds = 0.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_AimedFieldOfViewDegrees = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_AimedFieldOfViewDegrees", ClampMin="5.0", ClampMax="170.0", Units="deg"))
	float AimedFieldOfViewDegrees = 65.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_TacticalReloadSeconds = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_TacticalReloadSeconds", ClampMin="0.0", Units="s"))
	float TacticalReloadSeconds = 2.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_EmptyReloadSeconds = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_EmptyReloadSeconds", ClampMin="0.0", Units="s"))
	float EmptyReloadSeconds = 2.4f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_WeaponMassKilograms = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_WeaponMassKilograms", ClampMin="0.01", ClampMax="50.0", Units="kg"))
	float WeaponMassKilograms = 3.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_MovementSpeedMultiplier = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_MovementSpeedMultiplier", ClampMin="0.05", ClampMax="1.25"))
	float MovementSpeedMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_AimingMovementSpeedMultiplier = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_AimingMovementSpeedMultiplier", ClampMin="0.05", ClampMax="1.25"))
	float AimingMovementSpeedMultiplier = 0.85f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_AimedSpreadDegrees = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_AimedSpreadDegrees", ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float AimedSpreadDegrees = 0.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_HipSpreadDegrees = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_HipSpreadDegrees", ClampMin="0.0", ClampMax="45.0", Units="deg"))
	float HipSpreadDegrees = 1.8f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_SprintToFireDelaySeconds = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_SprintToFireDelaySeconds", ClampMin="0.0", ClampMax="2.0", Units="s"))
	float SprintToFireDelaySeconds = 0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_RecoilControlMultiplier = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_RecoilControlMultiplier", ClampMin="0.05", ClampMax="3.0"))
	float RecoilControlMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_RecoilStabilizationMultiplier = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_RecoilStabilizationMultiplier", ClampMin="0.05", ClampMax="3.0"))
	float RecoilStabilizationMultiplier = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides")
	bool bOverride_GunKickMultiplier = false;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HandlingOverrides",
		meta=(EditCondition="bOverride_GunKickMultiplier", ClampMin="0.0", ClampMax="5.0"))
	float GunKickMultiplier = 1.0f;

	void ApplyTo(FCCB_WeaponHandlingConfiguration& InOutConfig) const;
};

UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_WeaponDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon",
		meta=(Categories="CoreCombat.Weapon"), AssetRegistrySearchable)
	FGameplayTag WeaponTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Archetype",
		AssetRegistrySearchable)
	TObjectPtr<UCCB_WeaponArchetype> Archetype = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Versioning")
	int32 WeaponRevision = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon")
	TArray<FCCB_AttackBinding> AttackBindings;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Aim")
	FCCB_WeaponAimConfiguration AimConfiguration;

	/** Sparse overrides applied on top of the Archetype handling defaults. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling")
	FCCB_WeaponHandlingOverrides HandlingOverrides;

	/** Fallback handling configuration maintained for backwards compatibility. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Weapon|Handling")
	FCCB_WeaponHandlingConfiguration HandlingConfiguration;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(AssetBundles="UI", ToolTip="武器 UI 图标。用于工作台缩略图、快捷栏与 UI 显示。"))
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UStaticMesh> WorldStaticMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<USkeletalMesh> WorldSkeletalMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation")
	FName AttachSocket = TEXT("hand_rSocket");

	/** Optional weapon-specific feel profile overriding Archetype->DefaultFeelProfile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation")
	TObjectPtr<UCCB_FeelProfile> FeelProfileOverride = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Melee")
	FCCB_MeleeComboGraph MeleeComboGraph;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Animation",
		meta=(AssetBundles="Game"))
	TMap<ECCB_ActionState, TSoftObjectPtr<UAnimMontage>> ActionMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Animation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> GuardLoopMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Animation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> ParryMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat|Animation",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> BlockImpactMontage;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	TSoftObjectPtr<UTexture2D> GetIcon() const { return Icon; }

	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	UCCB_AttackDefinition* FindAttackForInputTag(FGameplayTag InputTag) const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	UCCB_AttackDefinition* FindAttackForInputTagForAimState(
		FGameplayTag InputTag, bool bIsAiming) const;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon")
	UCCB_AttackDefinition* FindAttackByTag(FGameplayTag AttackTag) const;

	/** Resolves authoritative handling configuration combining Archetype baseline and sparse overrides. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Weapon|Handling")
	FCCB_WeaponHandlingConfiguration GetResolvedHandlingConfiguration() const;

	/** Resolves feel profile from FeelProfileOverride -> Archetype->DefaultFeelProfile -> caliber fallback. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Presentation")
	const UCCB_FeelProfile* GetResolvedFeelProfile() const;
};
