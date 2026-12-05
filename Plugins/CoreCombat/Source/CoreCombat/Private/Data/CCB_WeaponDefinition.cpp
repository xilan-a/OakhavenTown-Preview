#include "Data/CCB_WeaponDefinition.h"

#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_FeelProfile.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_WeaponArchetype.h"
#include "SaveGame/CCB_CustomVersion.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

float FCCB_WeaponHandlingConfiguration::ResolveMovementSpeedMultiplier(
	float AimAlpha) const
{
	return FMath::Lerp(
		FMath::Clamp(MovementSpeedMultiplier, 0.05f, 1.25f),
		FMath::Clamp(AimingMovementSpeedMultiplier, 0.05f, 1.25f),
		FMath::Clamp(AimAlpha, 0.0f, 1.0f));
}

bool FCCB_WeaponHandlingConfiguration::AllowsSprinting(float AimAlpha) const
{
	return bCanSprint && (bCanSprintWhileAiming || AimAlpha <= KINDA_SMALL_NUMBER);
}

UCCB_AttackDefinition* UCCB_WeaponDefinition::FindAttackForInputTag(FGameplayTag InputTag) const
{
	return FindAttackForInputTagForAimState(InputTag, false);
}

UCCB_AttackDefinition* UCCB_WeaponDefinition::FindAttackForInputTagForAimState(
	FGameplayTag InputTag, bool bIsAiming) const
{
	UCCB_AttackDefinition* FallbackAttack = nullptr;
	for (const FCCB_AttackBinding& Binding : AttackBindings)
	{
		if (!Binding.InputTag.MatchesTagExact(InputTag))
		{
			continue;
		}
		if (bIsAiming && Binding.AimedAttackDefinition)
		{
			return Binding.AimedAttackDefinition;
		}
		if (!Binding.AttackDefinition)
		{
			continue;
		}

		if (Binding.AimRequirement == ECCB_AttackAimRequirement::Any)
		{
			FallbackAttack = Binding.AttackDefinition;
		}
		else if ((Binding.AimRequirement == ECCB_AttackAimRequirement::Aiming)
			== bIsAiming)
		{
			return Binding.AttackDefinition;
		}
	}
	return FallbackAttack;
}

UCCB_AttackDefinition* UCCB_WeaponDefinition::FindAttackByTag(FGameplayTag AttackTag) const
{
	for (const FCCB_AttackBinding& Binding : AttackBindings)
	{
		if (Binding.AttackDefinition
			&& Binding.AttackDefinition->AttackTag.MatchesTagExact(AttackTag))
		{
			return Binding.AttackDefinition;
		}
		if (Binding.AimedAttackDefinition
			&& Binding.AimedAttackDefinition->AttackTag.MatchesTagExact(AttackTag))
		{
			return Binding.AimedAttackDefinition;
		}
	}
	for (const FCCB_MeleeComboNode& Node : MeleeComboGraph.Nodes)
	{
		if (Node.AttackDefinition
			&& Node.AttackDefinition->AttackTag.MatchesTagExact(AttackTag))
		{
			return Node.AttackDefinition;
		}
	}
	return nullptr;
}

void FCCB_WeaponHandlingOverrides::ApplyTo(FCCB_WeaponHandlingConfiguration& InOutConfig) const
{
	if (bOverride_AimInSeconds) InOutConfig.AimInSeconds = AimInSeconds;
	if (bOverride_AimOutSeconds) InOutConfig.AimOutSeconds = AimOutSeconds;
	if (bOverride_AimedFieldOfViewDegrees) InOutConfig.AimedFieldOfViewDegrees = AimedFieldOfViewDegrees;
	if (bOverride_TacticalReloadSeconds) InOutConfig.TacticalReloadSeconds = TacticalReloadSeconds;
	if (bOverride_EmptyReloadSeconds) InOutConfig.EmptyReloadSeconds = EmptyReloadSeconds;
	if (bOverride_WeaponMassKilograms) InOutConfig.WeaponMassKilograms = WeaponMassKilograms;
	if (bOverride_MovementSpeedMultiplier) InOutConfig.MovementSpeedMultiplier = MovementSpeedMultiplier;
	if (bOverride_AimingMovementSpeedMultiplier) InOutConfig.AimingMovementSpeedMultiplier = AimingMovementSpeedMultiplier;
	if (bOverride_AimedSpreadDegrees) InOutConfig.AimedSpreadDegrees = AimedSpreadDegrees;
	if (bOverride_HipSpreadDegrees) InOutConfig.HipSpreadDegrees = HipSpreadDegrees;
	if (bOverride_SprintToFireDelaySeconds) InOutConfig.SprintToFireDelaySeconds = SprintToFireDelaySeconds;
	if (bOverride_RecoilControlMultiplier) InOutConfig.RecoilControlMultiplier = RecoilControlMultiplier;
	if (bOverride_RecoilStabilizationMultiplier) InOutConfig.RecoilStabilizationMultiplier = RecoilStabilizationMultiplier;
	if (bOverride_GunKickMultiplier) InOutConfig.GunKickMultiplier = GunKickMultiplier;
}

FCCB_WeaponHandlingConfiguration UCCB_WeaponDefinition::GetResolvedHandlingConfiguration() const
{
	FCCB_WeaponHandlingConfiguration Resolved;
	if (Archetype)
	{
		Resolved = Archetype->HandlingDefaults;
	}
	else if (WeaponTag.IsValid())
	{
		Resolved = UCCB_WeaponArchetype::GetDefaultHandlingForTag(WeaponTag);
		static const FCCB_WeaponHandlingConfiguration Defaults;
		auto MergeFloat = [](float Authored, float DefaultVal, float& OutField)
		{
			if (!FMath::IsNearlyEqual(Authored, DefaultVal, 1e-4f)) OutField = Authored;
		};

		MergeFloat(HandlingConfiguration.AimInSeconds, Defaults.AimInSeconds, Resolved.AimInSeconds);
		MergeFloat(HandlingConfiguration.AimOutSeconds, Defaults.AimOutSeconds, Resolved.AimOutSeconds);
		MergeFloat(HandlingConfiguration.AimedFieldOfViewDegrees, Defaults.AimedFieldOfViewDegrees, Resolved.AimedFieldOfViewDegrees);
		if (HandlingConfiguration.ReloadStyle != Defaults.ReloadStyle) Resolved.ReloadStyle = HandlingConfiguration.ReloadStyle;
		MergeFloat(HandlingConfiguration.TacticalReloadSeconds, Defaults.TacticalReloadSeconds, Resolved.TacticalReloadSeconds);
		MergeFloat(HandlingConfiguration.EmptyReloadSeconds, Defaults.EmptyReloadSeconds, Resolved.EmptyReloadSeconds);
		MergeFloat(HandlingConfiguration.ReloadStartSeconds, Defaults.ReloadStartSeconds, Resolved.ReloadStartSeconds);
		MergeFloat(HandlingConfiguration.ReloadInsertSeconds, Defaults.ReloadInsertSeconds, Resolved.ReloadInsertSeconds);
		MergeFloat(HandlingConfiguration.ReloadEndSeconds, Defaults.ReloadEndSeconds, Resolved.ReloadEndSeconds);
		MergeFloat(HandlingConfiguration.CycleSeconds, Defaults.CycleSeconds, Resolved.CycleSeconds);
		if (HandlingConfiguration.WeaponMassKilograms > 0.0f) Resolved.WeaponMassKilograms = HandlingConfiguration.WeaponMassKilograms;
		MergeFloat(HandlingConfiguration.MovementSpeedMultiplier, Defaults.MovementSpeedMultiplier, Resolved.MovementSpeedMultiplier);
		MergeFloat(HandlingConfiguration.AimingMovementSpeedMultiplier, Defaults.AimingMovementSpeedMultiplier, Resolved.AimingMovementSpeedMultiplier);
		if (HandlingConfiguration.bCanSprint != Defaults.bCanSprint) Resolved.bCanSprint = HandlingConfiguration.bCanSprint;
		if (HandlingConfiguration.bCanSprintWhileAiming != Defaults.bCanSprintWhileAiming) Resolved.bCanSprintWhileAiming = HandlingConfiguration.bCanSprintWhileAiming;
		MergeFloat(HandlingConfiguration.CameraMotionMultiplier, Defaults.CameraMotionMultiplier, Resolved.CameraMotionMultiplier);
		MergeFloat(HandlingConfiguration.IdleSwayPitchDegrees, Defaults.IdleSwayPitchDegrees, Resolved.IdleSwayPitchDegrees);
		if (HandlingConfiguration.AimedSpreadDegrees > 0.0f) Resolved.AimedSpreadDegrees = HandlingConfiguration.AimedSpreadDegrees;
		if (HandlingConfiguration.HipSpreadDegrees > 0.0f) Resolved.HipSpreadDegrees = HandlingConfiguration.HipSpreadDegrees;
		MergeFloat(HandlingConfiguration.IdleSwayYawDegrees, Defaults.IdleSwayYawDegrees, Resolved.IdleSwayYawDegrees);
		MergeFloat(HandlingConfiguration.IdleSwayFrequencyHz, Defaults.IdleSwayFrequencyHz, Resolved.IdleSwayFrequencyHz);
		MergeFloat(HandlingConfiguration.MovementBobVerticalCentimeters, Defaults.MovementBobVerticalCentimeters, Resolved.MovementBobVerticalCentimeters);
		MergeFloat(HandlingConfiguration.MovementBobLateralCentimeters, Defaults.MovementBobLateralCentimeters, Resolved.MovementBobLateralCentimeters);
		MergeFloat(HandlingConfiguration.MovementBobRollDegrees, Defaults.MovementBobRollDegrees, Resolved.MovementBobRollDegrees);
		MergeFloat(HandlingConfiguration.MovementBobFrequencyHz, Defaults.MovementBobFrequencyHz, Resolved.MovementBobFrequencyHz);
		MergeFloat(HandlingConfiguration.AimingCameraMotionMultiplier, Defaults.AimingCameraMotionMultiplier, Resolved.AimingCameraMotionMultiplier);
		MergeFloat(HandlingConfiguration.RecoilControlMultiplier, Defaults.RecoilControlMultiplier, Resolved.RecoilControlMultiplier);
		MergeFloat(HandlingConfiguration.RecoilStabilizationMultiplier, Defaults.RecoilStabilizationMultiplier, Resolved.RecoilStabilizationMultiplier);
		MergeFloat(HandlingConfiguration.SprintToFireDelaySeconds, Defaults.SprintToFireDelaySeconds, Resolved.SprintToFireDelaySeconds);
		MergeFloat(HandlingConfiguration.GunKickMultiplier, Defaults.GunKickMultiplier, Resolved.GunKickMultiplier);
		MergeFloat(HandlingConfiguration.ViewKickToGunKickRatio, Defaults.ViewKickToGunKickRatio, Resolved.ViewKickToGunKickRatio);
		MergeFloat(HandlingConfiguration.GunKickSpringFrequency, Defaults.GunKickSpringFrequency, Resolved.GunKickSpringFrequency);
		MergeFloat(HandlingConfiguration.GunKickDampingRatio, Defaults.GunKickDampingRatio, Resolved.GunKickDampingRatio);
		if (!HandlingConfiguration.GunKickTranslationKick.Equals(Defaults.GunKickTranslationKick, 1e-4f)) Resolved.GunKickTranslationKick = HandlingConfiguration.GunKickTranslationKick;
		if (!HandlingConfiguration.GunKickRotationKick.Equals(Defaults.GunKickRotationKick, 1e-4f)) Resolved.GunKickRotationKick = HandlingConfiguration.GunKickRotationKick;
		MergeFloat(HandlingConfiguration.GunKickHorizontalTranslationBias, Defaults.GunKickHorizontalTranslationBias, Resolved.GunKickHorizontalTranslationBias);
		MergeFloat(HandlingConfiguration.GunKickHorizontalYawBias, Defaults.GunKickHorizontalYawBias, Resolved.GunKickHorizontalYawBias);
		MergeFloat(HandlingConfiguration.GunKickHorizontalRollBias, Defaults.GunKickHorizontalRollBias, Resolved.GunKickHorizontalRollBias);
	}
	else
	{
		Resolved = HandlingConfiguration;
	}

	HandlingOverrides.ApplyTo(Resolved);
	return Resolved;
}

const UCCB_FeelProfile* UCCB_WeaponDefinition::GetResolvedFeelProfile() const
{
	if (FeelProfileOverride) return FeelProfileOverride;
	if (Archetype && Archetype->DefaultFeelProfile) return Archetype->DefaultFeelProfile;
	const FGameplayTag ResolvedTag = WeaponTag.IsValid()
		? WeaponTag
		: (Archetype ? Archetype->WeaponCategoryTag : FGameplayTag());
	return UCCB_FeelProfile::GetFallbackProfileForTag(ResolvedTag);
}

#if WITH_EDITOR
EDataValidationResult UCCB_WeaponDefinition::IsDataValid(class FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!WeaponTag.IsValid())
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidWeaponTag", "WeaponDefinition has an invalid WeaponTag."));
		Result = EDataValidationResult::Invalid;
	}

	if (!Archetype && !WeaponTag.IsValid())
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "MissingArchetypeAndTag", "WeaponDefinition must specify an Archetype or a valid recognized WeaponTag."));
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
