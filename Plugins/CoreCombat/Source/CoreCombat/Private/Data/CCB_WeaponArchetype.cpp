// Copyright @Xilan

#include "Data/CCB_WeaponArchetype.h"
#include "Types/CCB_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_WeaponArchetype::UCCB_WeaponArchetype()
{
	HandlingDefaults.WeaponMassKilograms = 3.0f;
}

const FCCB_FireModeConfig* UCCB_WeaponArchetype::FindFireModeConfig(const FGameplayTag& FireModeTag) const
{
	if (!FireModeTag.IsValid()) return nullptr;
	for (const FCCB_FireModeConfig& ModeCfg : FireModeConfigurations)
	{
		if (ModeCfg.FireModeTag.MatchesTagExact(FireModeTag)) return &ModeCfg;
	}
	return nullptr;
}

const FCCB_FireModeConfig& UCCB_WeaponArchetype::GetDefaultFireModeConfig() const
{
	if (!FireModeConfigurations.IsEmpty())
	{
		return FireModeConfigurations[0];
	}

	static const FCCB_FireModeConfig DefaultFallbackAuto = []()
	{
		FCCB_FireModeConfig Fallback;
		Fallback.FireModeTag = CCB_Tags::FireMode_Auto;
		Fallback.ModeType = ECCB_FireModeType::Auto;
		Fallback.RoundsPerMinute = 600.0f;
		return Fallback;
	}();
	return DefaultFallbackAuto;
}

FCCB_WeaponHandlingConfiguration UCCB_WeaponArchetype::GetDefaultHandlingForTag(const FGameplayTag& Tag)
{
	FCCB_WeaponHandlingConfiguration Config;

	auto Populate = [&Config](float Mass, float HipSpeed, float AimedSpeed, bool bSprint, float CameraMotion,
		float SwayPitch, float SwayYaw, float SwayFreq,
		float BobVert, float BobLat, float BobRoll, float BobFreq,
		float AimedCameraMotion, float AimedSpread, float HipSpread,
		float SprintToFireDelay, float RecoilControl, float RecoilStab,
		float GunKick, float ViewKickRatio, float AimedFov = 65.0f)
	{
		Config.WeaponMassKilograms = Mass;
		Config.MovementSpeedMultiplier = HipSpeed;
		Config.AimingMovementSpeedMultiplier = AimedSpeed;
		Config.bCanSprint = bSprint;
		Config.bCanSprintWhileAiming = false;
		Config.CameraMotionMultiplier = CameraMotion;
		Config.IdleSwayPitchDegrees = SwayPitch;
		Config.IdleSwayYawDegrees = SwayYaw;
		Config.IdleSwayFrequencyHz = SwayFreq;
		Config.MovementBobVerticalCentimeters = BobVert;
		Config.MovementBobLateralCentimeters = BobLat;
		Config.MovementBobRollDegrees = BobRoll;
		Config.MovementBobFrequencyHz = BobFreq;
		Config.AimingCameraMotionMultiplier = AimedCameraMotion;
		Config.AimedSpreadDegrees = AimedSpread;
		Config.HipSpreadDegrees = HipSpread;
		Config.SprintToFireDelaySeconds = SprintToFireDelay;
		Config.RecoilControlMultiplier = RecoilControl;
		Config.RecoilStabilizationMultiplier = RecoilStab;
		Config.GunKickMultiplier = GunKick;
		Config.ViewKickToGunKickRatio = ViewKickRatio;
		Config.AimedFieldOfViewDegrees = AimedFov;
	};

	if (Tag.MatchesTagExact(CCB_Tags::Weapon_LightPistol))
	{
		Populate(0.8f, 0.99f, 0.92f, true, 0.78f,
			0.025f, 0.035f, 0.95f, 0.35f, 0.18f, 0.08f, 1.85f, 0.42f,
			0.55f, 2.2f, 0.10f, 0.95f, 0.95f, 0.85f, 0.60f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_Pistol))
	{
		Populate(1.1f, 0.98f, 0.88f, true, 0.88f,
			0.03f, 0.045f, 0.9f, 0.4f, 0.2f, 0.09f, 1.8f, 0.38f,
			0.50f, 2.0f, 0.12f, 1.0f, 1.0f, 0.9f, 0.65f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_SubmachineGun))
	{
		Populate(2.8f, 0.96f, 0.82f, true, 0.9f,
			0.03f, 0.04f, 0.9f, 0.45f, 0.22f, 0.1f, 1.85f, 0.34f,
			0.35f, 2.4f, 0.15f, 1.05f, 1.10f, 1.1f, 0.65f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_AssaultRifle))
	{
		Populate(3.6f, 0.94f, 0.78f, true, 1.0f,
			0.035f, 0.05f, 0.85f, 0.45f, 0.22f, 0.1f, 1.7f, 0.32f,
			0.12f, 1.8f, 0.22f, 1.0f, 1.0f, 1.0f, 0.65f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_Shotgun))
	{
		Populate(4.2f, 0.92f, 0.7f, true, 1.25f,
			0.045f, 0.065f, 0.75f, 0.52f, 0.27f, 0.14f, 1.55f, 0.28f,
			2.0f, 4.0f, 0.25f, 1.15f, 1.0f, 1.25f, 0.70f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_SniperRifle))
	{
		Populate(5.5f, 0.88f, 0.28f, true, 1.35f,
			0.06f, 0.08f, 0.65f, 0.5f, 0.28f, 0.16f, 1.4f, 0.18f,
			0.02f, 4.5f, 0.35f, 1.20f, 0.90f, 1.35f, 0.80f, 18.0f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_HeavyMachineGun))
	{
		Populate(9.5f, 0.78f, 0.32f, false, 1.15f,
			0.055f, 0.07f, 0.62f, 0.65f, 0.34f, 0.18f, 1.35f, 0.24f,
			0.25f, 3.0f, 0.40f, 1.25f, 1.20f, 1.40f, 0.70f);
	}
	else if (Tag.MatchesTagExact(CCB_Tags::Weapon_RocketLauncher))
	{
		Populate(7.0f, 0.82f, 0.35f, true, 1.55f,
			0.07f, 0.09f, 0.58f, 0.72f, 0.35f, 0.22f, 1.25f, 0.2f,
			0.05f, 1.0f, 0.45f, 1.30f, 1.10f, 1.50f, 0.85f);
	}

	return Config;
}

#if WITH_EDITOR
EDataValidationResult UCCB_WeaponArchetype::IsDataValid(class FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!WeaponCategoryTag.IsValid())
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidArchetypeTag", "WeaponCategoryTag is invalid or empty."));
		Result = EDataValidationResult::Invalid;
	}

	if (DefaultDamageRangeEndMeters <= DefaultDamageRangeStartMeters)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CoreCombat", "InvertedDamageRange", "DefaultDamageRangeEndMeters ({0}) must be strictly greater than RangeStartMeters ({1})."),
			FText::AsNumber(DefaultDamageRangeEndMeters),
			FText::AsNumber(DefaultDamageRangeStartMeters)));
		Result = EDataValidationResult::Invalid;
	}

	if (DefaultMinDamageScale < 0.0f || DefaultMinDamageScale > 1.0f)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CoreCombat", "InvalidMinDamageScale", "DefaultMinDamageScale ({0}) must be between 0.0 and 1.0."),
			FText::AsNumber(DefaultMinDamageScale)));
		Result = EDataValidationResult::Invalid;
	}

	if (HandlingDefaults.WeaponMassKilograms <= 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidArchetypeMass", "Archetype HandlingDefaults.WeaponMassKilograms must be greater than 0."));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() > 0)
	{
		Result = EDataValidationResult::Invalid;
	}
	else if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
