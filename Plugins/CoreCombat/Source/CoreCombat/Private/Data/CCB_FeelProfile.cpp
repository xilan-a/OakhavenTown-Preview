// Copyright Cooker Game. All Rights Reserved.

#include "Data/CCB_FeelProfile.h"
#include "Misc/CoreDelegates.h"
#include "Types/CCB_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_FeelProfile::UCCB_FeelProfile()
{
	ApplyCaliberDefaults(CCB_Tags::Weapon_AssaultRifle);
}

void UCCB_FeelProfile::ApplyCaliberDefaults(const FGameplayTag& WeaponCategoryTag)
{
	// Baseline COD Modern Warfare TPS Assault Rifle calibration
	AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::AssaultRifle;
	AudioLayers.CaliberPitchMultiplier = 1.0f;
	AudioLayers.CaliberVolumeMultiplier = 1.0f;

	TracerSettings.bEnableTracers = true;
	TracerSettings.TracerFrequency = 1;
	TracerSettings.TracerSpeed = 52000.0f;
	TracerSettings.TracerLength = 280.0f;
	TracerSettings.TracerThickness = 1.8f;
	TracerSettings.TracerColor = FLinearColor(1.0f, 0.78f, 0.28f, 1.0f);

	MuzzleSettings.MuzzleFlashScale = 1.0f;
	MuzzleSettings.MuzzleFlashDuration = 0.042f;
	MuzzleSettings.bEnableShellEjection = true;
	MuzzleSettings.EjectionVelocity = FVector(-30.0f, 220.0f, 150.0f);
	MuzzleSettings.EjectionSpread = 14.0f;
	MuzzleSettings.ShellScale = 1.0f;
	MuzzleSettings.DynamicLight.bEnableMuzzlePointLight = true;
	MuzzleSettings.DynamicLight.LightColor = FLinearColor(1.0f, 0.62f, 0.22f, 1.0f);
	MuzzleSettings.DynamicLight.LightIntensity = 3400.0f;
	MuzzleSettings.DynamicLight.LightRadius = 380.0f;
	MuzzleSettings.DynamicLight.LightDurationSeconds = 0.038f;

	ViewKickSettings.FovKickDegrees = 1.35f;
	ViewKickSettings.FovRecoverySpeed = 16.0f;
	ViewKickSettings.LandingDipZ = 5.5f;
	ViewKickSettings.LandingRecoverySpeed = 10.5f;
	ViewKickSettings.WeaponSwayScale = 1.0f;
	ViewKickSettings.CameraRollKickDegrees = 0.65f;

	TPSCameraSettings.HipTargetArmLength = 245.0f;
	TPSCameraSettings.AimedTargetArmLength = 152.0f;
	TPSCameraSettings.SprintTargetArmLength = 272.0f;
	TPSCameraSettings.HipSocketOffset = FVector(0.0f, 48.0f, 24.0f);
	TPSCameraSettings.AimedSocketOffset = FVector(0.0f, 56.0f, 20.0f);
	TPSCameraSettings.CrouchSocketOffsetDelta = FVector(0.0f, 0.0f, -22.0f);
	TPSCameraSettings.SprintFieldOfViewBonusDegrees = 6.5f;
	TPSCameraSettings.StanceTransitionInterpSpeed = 14.0f;

	ScreenSettings.PerShotChromaticPulse = 0.42f;
	ScreenSettings.PerShotVignettePulse = 0.055f;
	ScreenSettings.PerShotMicroShakeScale = 1.0f;
	ScreenSettings.AimEdgeVignetteIntensity = 0.18f;
	ScreenSettings.SuppressionMaxVignette = 0.42f;
	ScreenSettings.SuppressionDesaturation = 0.28f;

	HitStopSettings.bEnableHitStop = false;
	HitStopSettings.PlayRateScale = 0.15f;
	HitStopSettings.DurationSeconds = 0.045f;

	if (!WeaponCategoryTag.IsValid()) return;

	if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_SubmachineGun))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::SubmachineGun;
		AudioLayers.CaliberPitchMultiplier = 1.18f;
		AudioLayers.CaliberVolumeMultiplier = 0.88f;
		TracerSettings.TracerLength = 210.0f;
		TracerSettings.TracerThickness = 1.35f;
		MuzzleSettings.MuzzleFlashScale = 0.78f;
		MuzzleSettings.ShellScale = 0.75f;
		MuzzleSettings.DynamicLight.LightIntensity = 2400.0f;
		MuzzleSettings.DynamicLight.LightRadius = 300.0f;
		ViewKickSettings.FovKickDegrees = 0.90f;
		ViewKickSettings.CameraRollKickDegrees = 0.48f;
		TPSCameraSettings.AimedTargetArmLength = 168.0f;
		TPSCameraSettings.StanceTransitionInterpSpeed = 18.0f;
		ScreenSettings.PerShotChromaticPulse = 0.26f;
		ScreenSettings.PerShotVignettePulse = 0.035f;
		ScreenSettings.PerShotMicroShakeScale = 0.72f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::HeavyMachineGun;
		AudioLayers.CaliberPitchMultiplier = 0.82f;
		AudioLayers.CaliberVolumeMultiplier = 1.18f;
		TracerSettings.TracerFrequency = 2;
		TracerSettings.TracerLength = 340.0f;
		TracerSettings.TracerThickness = 2.4f;
		TracerSettings.TracerColor = FLinearColor(1.0f, 0.35f, 0.18f, 1.0f);
		MuzzleSettings.MuzzleFlashScale = 1.38f;
		MuzzleSettings.ShellScale = 1.25f;
		MuzzleSettings.DynamicLight.LightIntensity = 4600.0f;
		MuzzleSettings.DynamicLight.LightRadius = 460.0f;
		ViewKickSettings.FovKickDegrees = 1.85f;
		ViewKickSettings.CameraRollKickDegrees = 1.05f;
		TPSCameraSettings.AimedTargetArmLength = 160.0f;
		TPSCameraSettings.StanceTransitionInterpSpeed = 10.5f;
		ScreenSettings.PerShotChromaticPulse = 0.65f;
		ScreenSettings.PerShotVignettePulse = 0.085f;
		ScreenSettings.PerShotMicroShakeScale = 1.35f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Pistol) || WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_LightPistol))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::Pistol;
		AudioLayers.CaliberPitchMultiplier = WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_LightPistol) ? 1.24f : 1.08f;
		AudioLayers.CaliberVolumeMultiplier = 0.85f;
		TracerSettings.TracerLength = 180.0f;
		TracerSettings.TracerThickness = 1.2f;
		MuzzleSettings.MuzzleFlashScale = 0.68f;
		MuzzleSettings.ShellScale = 0.70f;
		MuzzleSettings.DynamicLight.LightIntensity = 2100.0f;
		MuzzleSettings.DynamicLight.LightRadius = 260.0f;
		ViewKickSettings.FovKickDegrees = 0.95f;
		ViewKickSettings.CameraRollKickDegrees = 0.42f;
		TPSCameraSettings.AimedTargetArmLength = 175.0f;
		TPSCameraSettings.StanceTransitionInterpSpeed = 19.0f;
		ScreenSettings.PerShotChromaticPulse = 0.25f;
		ScreenSettings.PerShotVignettePulse = 0.03f;
		ScreenSettings.PerShotMicroShakeScale = 0.75f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Shotgun))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::Shotgun;
		AudioLayers.CaliberPitchMultiplier = 0.76f;
		AudioLayers.CaliberVolumeMultiplier = 1.30f;
		TracerSettings.TracerLength = 165.0f;
		TracerSettings.TracerThickness = 1.15f;
		TracerSettings.TracerColor = FLinearColor(1.0f, 0.68f, 0.25f, 0.9f);
		MuzzleSettings.MuzzleFlashScale = 1.65f;
		MuzzleSettings.ShellScale = 1.35f;
		MuzzleSettings.DynamicLight.LightIntensity = 5800.0f;
		MuzzleSettings.DynamicLight.LightRadius = 520.0f;
		MuzzleSettings.DynamicLight.LightDurationSeconds = 0.052f;
		ViewKickSettings.FovKickDegrees = 3.2f;
		ViewKickSettings.CameraRollKickDegrees = 1.45f;
		TPSCameraSettings.AimedTargetArmLength = 165.0f;
		ScreenSettings.PerShotChromaticPulse = 1.05f;
		ScreenSettings.PerShotVignettePulse = 0.14f;
		ScreenSettings.PerShotMicroShakeScale = 1.85f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_SniperRifle))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::SniperRifle;
		AudioLayers.CaliberPitchMultiplier = 0.72f;
		AudioLayers.CaliberVolumeMultiplier = 1.35f;
		TracerSettings.TracerSpeed = 68000.0f;
		TracerSettings.TracerLength = 420.0f;
		TracerSettings.TracerThickness = 2.6f;
		TracerSettings.TracerColor = FLinearColor(1.0f, 0.90f, 0.55f, 1.0f);
		MuzzleSettings.MuzzleFlashScale = 1.75f;
		MuzzleSettings.ShellScale = 1.40f;
		MuzzleSettings.DynamicLight.LightIntensity = 6200.0f;
		MuzzleSettings.DynamicLight.LightRadius = 560.0f;
		ViewKickSettings.FovKickDegrees = 3.6f;
		ViewKickSettings.CameraRollKickDegrees = 1.55f;
		TPSCameraSettings.AimedTargetArmLength = 128.0f;
		ScreenSettings.AimEdgeVignetteIntensity = 0.34f;
		ScreenSettings.PerShotChromaticPulse = 1.20f;
		ScreenSettings.PerShotVignettePulse = 0.16f;
		ScreenSettings.PerShotMicroShakeScale = 2.0f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_RocketLauncher))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::RocketLauncher;
		AudioLayers.CaliberPitchMultiplier = 0.65f;
		AudioLayers.CaliberVolumeMultiplier = 1.40f;
		TracerSettings.bEnableTracers = false;
		MuzzleSettings.bEnableShellEjection = false;
		MuzzleSettings.MuzzleFlashScale = 2.1f;
		MuzzleSettings.DynamicLight.LightIntensity = 7500.0f;
		MuzzleSettings.DynamicLight.LightRadius = 650.0f;
		MuzzleSettings.DynamicLight.LightDurationSeconds = 0.068f;
		ViewKickSettings.FovKickDegrees = 4.2f;
		ViewKickSettings.CameraRollKickDegrees = 1.8f;
		ScreenSettings.PerShotChromaticPulse = 1.35f;
		ScreenSettings.PerShotVignettePulse = 0.18f;
		ScreenSettings.PerShotMicroShakeScale = 2.25f;
	}
	else if (WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_FryingPan)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Torch)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Unarmed)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Melee)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_Thrown)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_ThrowingKnife)
		|| WeaponCategoryTag.MatchesTag(CCB_Tags::Weapon_ThrowingPlate))
	{
		AudioLayers.AcousticArchetype = ECCB_WeaponAcousticArchetype::Melee;
		AudioLayers.CaliberPitchMultiplier = 1.0f;
		TracerSettings.bEnableTracers = false;
		MuzzleSettings.bEnableShellEjection = false;
		MuzzleSettings.MuzzleFlashScale = 0.0f;
		MuzzleSettings.DynamicLight.bEnableMuzzlePointLight = false;
		ViewKickSettings.FovKickDegrees = 1.2f;
		ViewKickSettings.CameraRollKickDegrees = 0.85f;
		ScreenSettings.PerShotChromaticPulse = 0.30f;
		ScreenSettings.PerShotVignettePulse = 0.04f;
		ScreenSettings.PerShotMicroShakeScale = 0.85f;
		HitStopSettings.bEnableHitStop = true;
		HitStopSettings.PlayRateScale = 0.08f;
		HitStopSettings.DurationSeconds = 0.055f;
	}
}

const UCCB_FeelProfile* UCCB_FeelProfile::GetFallbackProfileForTag(const FGameplayTag& WeaponCategoryTag)
{
	if (IsEngineExitRequested()) return GetDefault<UCCB_FeelProfile>();

	static TMap<FGameplayTag, TStrongObjectPtr<UCCB_FeelProfile>> CachedFallbacks;
	static bool bRegisteredCleanup = false;
	if (!bRegisteredCleanup)
	{
		bRegisteredCleanup = true;
		FCoreDelegates::OnPreExit.AddLambda([]()
		{
			CachedFallbacks.Reset();
		});
	}

	const FGameplayTag LookupKey = WeaponCategoryTag.IsValid() ? WeaponCategoryTag : CCB_Tags::Weapon_AssaultRifle;
	if (const TStrongObjectPtr<UCCB_FeelProfile>* Existing = CachedFallbacks.Find(LookupKey))
	{
		if (Existing->IsValid()) return Existing->Get();
	}

	const FName UniqueName = MakeUniqueObjectName(GetTransientPackage(), UCCB_FeelProfile::StaticClass(),
		*FString::Printf(TEXT("CCB_FallbackFeel_%s"), *LookupKey.GetTagName().ToString().Replace(TEXT("."), TEXT("_"))));
	UCCB_FeelProfile* Created = NewObject<UCCB_FeelProfile>(GetTransientPackage(), UniqueName, RF_Transient);
	if (!Created) return GetDefault<UCCB_FeelProfile>();

	Created->ApplyCaliberDefaults(LookupKey);
	CachedFallbacks.Add(LookupKey, TStrongObjectPtr<UCCB_FeelProfile>(Created));
	return Created;
}

#if WITH_EDITOR
EDataValidationResult UCCB_FeelProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (TracerSettings.TracerFrequency < 1)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidTracerFreq", "TracerSettings.TracerFrequency must be >= 1."));
		Result = EDataValidationResult::Invalid;
	}
	if (TracerSettings.TracerSpeed <= 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidTracerSpeed", "TracerSettings.TracerSpeed must be > 0."));
		Result = EDataValidationResult::Invalid;
	}
	if (MuzzleSettings.MuzzleFlashDuration <= 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidMuzzleFlashDuration", "MuzzleSettings.MuzzleFlashDuration must be > 0."));
		Result = EDataValidationResult::Invalid;
	}
	if (HitStopSettings.DurationSeconds < 0.0f || HitStopSettings.DurationSeconds > 0.08f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidHitStopDuration", "HitStopSettings.DurationSeconds must be in [0.0, 0.08] seconds (R19)."));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
