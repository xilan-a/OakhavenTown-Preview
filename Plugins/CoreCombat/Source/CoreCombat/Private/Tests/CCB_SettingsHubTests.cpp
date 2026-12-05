// Copyright @Xilan

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Settings/CCB_ConfigDataAsset.h"
#include "Camera/CCB_ViewKick.h"
#include "Camera/CCB_CameraFeedbackReceiver.h"
#include "SaveGame/CCB_CustomVersion.h"
#include "SaveGame/CCB_WeaponStateBlob.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Solvers/CCB_DefenseSolver.h"
#include "Solvers/CCB_BallisticsSolver.h"
#include "Solvers/CCB_PenetrationSolver.h"
#include "Solvers/CCB_SpreadModel.h"
#include "Solvers/CCB_SuppressionSolver.h"
#include "Solvers/CCB_AimAssistSolver.h"
#include "Solvers/CCB_WeaponMechanicsSolvers.h"
#include "Solvers/CCB_MeleeComboSolver.h"
#include "Solvers/CCB_ThrowableContentSolvers.h"
#include "Solvers/CCB_DeployableSolvers.h"
#include "Solvers/CCB_DownedCombatSolver.h"
#include "Solvers/CCB_UseActionSolver.h"
#include "Solvers/CCB_FeelSolver.h"
#include "Solvers/CCB_SecurityHardening.h"
#include "Data/CCB_GuardProfile.h"
#include "Data/CCB_BallisticMaterialTable.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include "Types/CCB_Tags.h"
#include "UObject/Package.h"

namespace
{
	struct FCCB_ScopedSettingsOverrideGuard
	{
		FCCB_ScopedSettingsOverrideGuard()
		{
			UCCB_DeveloperSettings::ClearRuntimeConfigOverride();
		}

		~FCCB_ScopedSettingsOverrideGuard()
		{
			UCCB_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SettingsHubRegistrationAndDualCoreTest,
	"CoreCombat.Settings.RegistrationAndDualCoreResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SettingsHubRegistrationAndDualCoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCCB_ScopedSettingsOverrideGuard Guard;

	const UCCB_DeveloperSettings* DevSettings = UCCB_DeveloperSettings::Get();
	TestNotNull(TEXT("UCCB_DeveloperSettings CDO is valid"), DevSettings);
	if (!DevSettings) return false;

	// Verify Project Settings -> Plugins -> CoreCombat registration contract
	TestEqual(TEXT("ContainerName is Project"), DevSettings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName is Plugins"), DevSettings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName is CoreCombat"), DevSettings->GetSectionName(), FName(TEXT("CoreCombat")));

	// Verify presets on UCCB_ConfigDataAsset
	UCCB_ConfigDataAsset* RealisticAsset = UCCB_ConfigDataAsset::MakeRealisticPreset(GetTransientPackage());
	UCCB_ConfigDataAsset* ArcadeAsset = UCCB_ConfigDataAsset::MakeArcadePreset(GetTransientPackage());
	UCCB_ConfigDataAsset* MinimalAsset = UCCB_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());

	TestNotNull(TEXT("Realistic preset asset created"), RealisticAsset);
	TestNotNull(TEXT("Arcade preset asset created"), ArcadeAsset);
	TestNotNull(TEXT("Minimal preset asset created"), MinimalAsset);
	if (!RealisticAsset || !ArcadeAsset || !MinimalAsset) return false;

	TestTrue(TEXT("Realistic preset enables ballistic gravity"), RealisticAsset->Config.BallisticsAndPenetration.bEnableBallisticGravityAndDrag);
	TestFalse(TEXT("Arcade preset disables ballistic gravity"), ArcadeAsset->Config.BallisticsAndPenetration.bEnableBallisticGravityAndDrag);
	TestFalse(TEXT("Minimal preset disables penetration"), MinimalAsset->Config.BallisticsAndPenetration.bEnablePenetration);
	TestFalse(TEXT("Minimal preset disables suppression"), MinimalAsset->Config.TacticalMechanics.bEnableSuppression);

	// Verify DataAsset override priority
	ArcadeAsset->Config.DamageAndDefense.GlobalDamageScale = 2.75f;
	TestTrue(TEXT("PrimaryAssetId is valid"), ArcadeAsset->GetPrimaryAssetId().IsValid());

	const float BaselineGlobalDamageScale = UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.GlobalDamageScale;
	UCCB_DeveloperSettings::SetRuntimeConfigOverride(ArcadeAsset);
	TestEqual(TEXT("GetActiveConfig resolves runtime DataAsset override"),
		UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.GlobalDamageScale, 2.75f);
	TestFalse(TEXT("GetActiveConfig reflects Arcade preset from DataAsset"),
		UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration.bEnableBallisticGravityAndDrag);

	UCCB_DeveloperSettings::ClearRuntimeConfigOverride();
	TestNearlyEqual(TEXT("ClearRuntimeConfigOverride restores DevSettings baseline GlobalDamageScale"),
		UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.GlobalDamageScale, BaselineGlobalDamageScale, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SettingsHubDamageAndDefenseWiringTest,
	"CoreCombat.Settings.FullChainWiring.DamageAndDefense",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SettingsHubDamageAndDefenseWiringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCCB_ScopedSettingsOverrideGuard Guard;

	FCCB_DamageCalculationInput Input;
	Input.BaseDamage = 100.0f;
	Input.DistanceMeters = 50.0f;
	Input.MinScale = 0.5f;
	Input.FalloffProfile = FCCB_FalloffProfile::MakeLegacyLinearProfile(10.0f, 50.0f, 0.5f);
	Input.HitZoneTag = CCB_CoreTags::Zone_Head;
	Input.ZoneMultiplierTable = FCCB_ZoneMultiplierTable::MakeDefaultTable();
	Input.TargetArmor = 100.0f;

	// Default: Base (100) * Falloff (0.5) * Headshot (2.0) * Armor (100/(100+100)=0.5) = 50.0
	const FCCB_DamageCalculationResult DefaultOut = FCCB_DamageCalculator::ComputeDamage(Input);
	TestNearlyEqual(TEXT("Default FinalDamage is 50.0 with falloff, headshot, and armor"), DefaultOut.FinalDamage, 50.0f, 1e-2f);

	// Disable Falloff, HitZone, and ArmorMitigation + scale GlobalDamageScale = 1.5
	FCCB_FeatureConfig CustomCfg = FCCB_FeatureConfig();
	CustomCfg.DamageAndDefense.bEnableDamageFalloff = false;
	CustomCfg.DamageAndDefense.bEnableHitZoneMultipliers = false;
	CustomCfg.DamageAndDefense.bEnableArmorMitigation = false;
	CustomCfg.DamageAndDefense.GlobalDamageScale = 1.5f;
	CustomCfg.DamageAndDefense.GlobalPoiseDamageScale = 0.5f;
	UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	const FCCB_DamageCalculationResult OverrideOut = FCCB_DamageCalculator::ComputeDamage(Input);
	TestNearlyEqual(TEXT("GlobalDamageScale=1.5 without falloff/hitzone/armor produces FinalDamage=150"), OverrideOut.FinalDamage, 150.0f, 1e-2f);
	TestNearlyEqual(TEXT("GlobalPoiseDamageScale=0.5 scales CalculatePoiseDamage"),
		FCCB_DamageCalculator::CalculatePoiseDamage(40.0f), 20.0f, 1e-3f);

	// Verify DefenseSolver toggle
	UCCB_GuardProfile* GuardProfile = NewObject<UCCB_GuardProfile>(GetTransientPackage(), TEXT("GP_SettingsTest"));
	GuardProfile->HalfAngleDegrees = 90.0f;
	GuardProfile->ParryWindowDurationSeconds = 0.25f;
	GuardProfile->DamageMitigationRatio = 0.8f;

	const FCCB_DefenseOutput EnabledDefOut = FCCB_DefenseSolver::EvaluateDefense(
		FVector::ForwardVector, FVector::ForwardVector, FGameplayTag(), GuardProfile, 100.0f, 100.0f, 1.0, 1.1, 0.0f);
	TestEqual(TEXT("Defense enabled yields Parried within window"), EnabledDefOut.Result, ECCB_DefenseResult::Parried);

	CustomCfg.DamageAndDefense.bEnableDefenseAndParry = false;
	UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	const FCCB_DefenseOutput DisabledDefOut = FCCB_DefenseSolver::EvaluateDefense(
		FVector::ForwardVector, FVector::ForwardVector, FGameplayTag(), GuardProfile, 100.0f, 100.0f, 1.0, 1.1, 0.0f);
	TestEqual(TEXT("Defense disabled bypasses block/parry and deals full damage"), DisabledDefOut.Result, ECCB_DefenseResult::None);
	TestNearlyEqual(TEXT("Defense disabled FinalDamage == IncomingDamage"), DisabledDefOut.FinalDamage, 100.0f, 1e-3f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SettingsHubBallisticsSpreadAndRecoilWiringTest,
	"CoreCombat.Settings.FullChainWiring.BallisticsSpreadAndRecoil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SettingsHubBallisticsSpreadAndRecoilWiringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCCB_ScopedSettingsOverrideGuard Guard;

	// 1. Ballistic gravity & drag toggle
	FCCB_BallisticBulletConfig BulletCfg;
	BulletCfg.GravityScale = 1.0f;
	BulletCfg.DragCoefficient = 0.001f;

	FVector PosGravity = FVector::ZeroVector;
	FVector VelGravity(50000.0f, 0.0f, 0.0f);
	UCCB_BallisticsSolver::StepBullet(PosGravity, VelGravity, BulletCfg, 0.1f);
	TestTrue(TEXT("Default StepBullet applies downward Z drop from gravity"), PosGravity.Z < -1.0f);

	FCCB_FeatureConfig CustomCfg = FCCB_FeatureConfig();
	CustomCfg.BallisticsAndPenetration.bEnableBallisticGravityAndDrag = false;
	CustomCfg.BallisticsAndPenetration.bEnablePenetration = false;
	CustomCfg.BallisticsAndPenetration.bEnableRicochet = false;
	CustomCfg.SpreadAndRecoil.bEnableWeaponSpread = false;
	CustomCfg.SpreadAndRecoil.bEnableSpreadBloom = false;
	CustomCfg.SpreadAndRecoil.bEnableCameraRecoil = false;
	CustomCfg.SpreadAndRecoil.bEnableGunKickSpring = false;
	UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	FVector PosFlat = FVector::ZeroVector;
	FVector VelFlat(50000.0f, 0.0f, 0.0f);
	UCCB_BallisticsSolver::StepBullet(PosFlat, VelFlat, BulletCfg, 0.1f);
	TestNearlyEqual(TEXT("Disabled GravityAndDrag keeps Z == 0"), float(PosFlat.Z), 0.0f, 1e-3f);
	TestNearlyEqual(TEXT("Disabled GravityAndDrag preserves exact speed"), float(VelFlat.X), 50000.0f, 1e-2f);

	// 2. Penetration & Ricochet toggles
	FCCB_BallisticMaterialEntry MatEntry;
	MatEntry.bCanPenetrate = true;
	MatEntry.PenetrationResistance = 1.0f;
	float RemainingPower = 100.0f;
	float CumulativeMult = 1.0f;
	float EffectiveThick = 0.0f;
	const bool bPenetrated = FCCB_PenetrationSolver::EvaluateMaterialPenetration(
		MatEntry, 10.0f, RemainingPower, CumulativeMult, EffectiveThick);
	TestFalse(TEXT("Disabled bEnablePenetration blocks material penetration"), bPenetrated);

	const FVector RicochetDir = FCCB_PenetrationSolver::CalculateRicochetDirection(
		FVector(1.0f, 0.0f, -0.1f).GetSafeNormal(), FVector::UpVector, 1337, 0);
	TestTrue(TEXT("Disabled bEnableRicochet returns ZeroVector ricochet direction"), RicochetDir.IsNearlyZero());

	// 3. Spread & Bloom toggles
	FCCB_SpreadModelConfiguration SpreadConfig;
	SpreadConfig.BaseHipSpreadDegrees = 3.0f;
	SpreadConfig.BloomPerShotDegrees = 1.0f;
	SpreadConfig.MaxBloomDegrees = 8.0f;
	FCCB_SpreadState SpreadState;
	SpreadState.CurrentBloomDegrees = 2.0f;
	TestNearlyEqual(TEXT("Disabled bEnableWeaponSpread returns 0 cone degrees"),
		FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(SpreadConfig, SpreadState), 0.0f, 1e-4f);
	FCCB_SpreadModel::AddSpreadBloom(SpreadState, SpreadConfig);
	TestNearlyEqual(TEXT("Disabled bEnableSpreadBloom keeps CurrentBloomDegrees at 0"),
		SpreadState.CurrentBloomDegrees, 0.0f, 1e-4f);

	// 4. Camera Recoil & ViewKick toggles
	FCCB_RecoilModelConfiguration RecoilConfig;
	RecoilConfig.VerticalRecoilMinDegrees = 2.0f;
	RecoilConfig.VerticalRecoilMaxDegrees = 2.0f;
	FCCB_RecoilState RecoilState;
	float DeltaPitch = 1.0f;
	float DeltaYaw = 1.0f;
	CCB_ComputeRecoilStep(0, 12345u, RecoilConfig, RecoilState, DeltaPitch, DeltaYaw);
	TestNearlyEqual(TEXT("Disabled bEnableCameraRecoil zeros OutDeltaPitch"), DeltaPitch, 0.0f, 1e-4f);

	FCCB_ViewKick ViewKick;
	ViewKick.ApplyLocalGunKick(5.0f, 0.0f);
	ViewKick.Tick(0.016f, nullptr, true);
	FVector GunTrans = FVector::ZeroVector;
	FRotator GunRot = FRotator::ZeroRotator;
	ViewKick.GetGunKickTransform(GunTrans, GunRot);
	TestTrue(TEXT("Disabled bEnableGunKickSpring suppresses gun kick offset"), GunTrans.IsNearlyZero());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SettingsHubTacticalFeelSecurityAndSaveGameTest,
	"CoreCombat.Settings.FullChainWiring.TacticalFeelSecurityAndSaveGame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SettingsHubTacticalFeelSecurityAndSaveGameTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCCB_ScopedSettingsOverrideGuard Guard;

	FCCB_FeatureConfig CustomCfg = FCCB_FeatureConfig();
	CustomCfg.TacticalMechanics.bEnableSuppression = false;
	CustomCfg.TacticalMechanics.bEnableAimAssist = false;
	CustomCfg.TacticalMechanics.bEnableWeaponOverheat = false;
	CustomCfg.TacticalMechanics.bEnableHoldBreath = false;
	CustomCfg.TacticalMechanics.bEnableMeleeCombo = false;
	CustomCfg.TacticalMechanics.bEnableThrowables = false;
	CustomCfg.TacticalMechanics.bEnableDeployables = false;
	CustomCfg.TacticalMechanics.bEnableDownedCombat = false;
	CustomCfg.TacticalMechanics.bEnableUseActions = false;
	CustomCfg.PresentationAndFeel.bEnableHitStop = false;
	CustomCfg.PresentationAndFeel.bEnableBulletTracers = false;
	CustomCfg.PresentationAndFeel.bEnableViewModelSwayAndBob = false;
	CustomCfg.NetworkAndLagComp.bEnableSecuritySanitization = false;
	UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);

	// Suppression disabled
	TestNearlyEqual(TEXT("Suppression disabled returns 0 intensity"),
		UCCB_SuppressionSolver::ComputeSuppressionIntensity(50.0f, UCCB_SuppressionSolver::MakeDefaultSuppressionConfig()), 0.0f, 1e-4f);

	// Aim Assist disabled
	TArray<FCCB_AimAssistCandidate> Candidates;
	FCCB_AimAssistCandidate Cand;
	Cand.ScreenPosition = FVector2D(0.05f, 0.0f);
	Cand.DistanceToTarget = 500.0f;
	Cand.bIsOccluded = false;
	Candidates.Add(Cand);
	const FVector2D FilteredInput(4.0f, 0.0f);
	const FVector2D AimDelta = UCCB_AimAssistSolver::ComputeAimAssistDelta(
		FilteredInput, Candidates, UCCB_AimAssistSolver::MakeDefaultAimAssistParams(), false);
	TestTrue(TEXT("AimAssist disabled returns unmodified FilteredInput"), AimDelta.Equals(FilteredInput, 1e-4f));

	// Weapon Overheat & Hold Breath disabled
	FCCB_WeaponHeatState HeatState;
	HeatState.CurrentHeat = 0.5f;
	TestTrue(TEXT("Overheat disabled allows firing"),
		UCCB_WeaponMechanicsSolvers::StepHeat(HeatState, FCCB_WeaponHeatConfig(), true, 0.1f));
	TestNearlyEqual(TEXT("Overheat disabled resets heat to 0"), HeatState.CurrentHeat, 0.0f, 1e-4f);

	float BreathRemaining = 2.0f;
	float OutSwayMult = 0.5f;
	TestFalse(TEXT("HoldBreath disabled prevents holding breath"),
		UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, true, FCCB_BreathConfig(), 0.1f, OutSwayMult));
	TestNearlyEqual(TEXT("HoldBreath disabled forces OutSwayMultiplier = 1.0"), OutSwayMult, 1.0f, 1e-4f);

	// Melee Combo, Throwables, Deployables, Downed Combat, Use Actions disabled
	FCCB_MeleeComboRuntimeState ComboState;
	TestFalse(TEXT("MeleeCombo disabled rejects input buffering"),
		UCCB_MeleeComboSolver::TryBufferInput(ComboState, FCCB_MeleeComboNode(), ECCB_MeleeInputType::Light));

	const FCCB_FlashbangResult FlashOut = UCCB_ThrowableContentSolvers::EvaluateFlashbang(
		FVector::ZeroVector, FVector::ForwardVector, FVector(100.0f, 0.0f, 0.0f), 1000.0f, 5.0f, true);
	TestNearlyEqual(TEXT("Throwables disabled returns 0 flashbang duration"), FlashOut.BlindDurationSeconds, 0.0f, 1e-4f);

	TestFalse(TEXT("Deployables disabled denies placement"),
		UCCB_DeployableSolvers::CheckPlacementValidity(FVector::UpVector, 45.0f));
	const FCCB_DownedCombatConfig DownedCfg = UCCB_DownedCombatSolver::MakeDefaultConfig();
	const FGameplayTag TestDownedTag = DownedCfg.AllowedWeaponCategories.First();
	TestFalse(TEXT("DownedCombat disabled denies weapon category"),
		UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(TestDownedTag, DownedCfg));

	FCCB_UseActionState UseState;
	UseState.bIsActive = true;
	bool bJustCommitted = false;
	bool bJustFinished = false;
	UCCB_UseActionSolver::StepUseAction(UseState, UCCB_UseActionSolver::MakePresetDefinition(TEXT("Bandage")), 2.0f, bJustCommitted, bJustFinished);
	TestFalse(TEXT("UseActions disabled deactivates UseState"), UseState.bIsActive);

	// Presentation & Feel disabled
	FCCB_HitStopSettings HitStopSettings;
	HitStopSettings.DurationSeconds = 0.05f;
	TestNearlyEqual(TEXT("HitStop disabled returns 0 duration"),
		UCCB_FeelSolver::GetClampedHitStopDuration(HitStopSettings), 0.0f, 1e-4f);
	FCCB_TracerVisualSettings TracerSettings;
	TracerSettings.TracerFrequency = 1;
	TestFalse(TEXT("BulletTracers disabled never triggers tracer"),
		UCCB_FeelSolver::ShouldTriggerTracer(1, TracerSettings));
	const FCCB_ViewModelOffsets SwayOffsets = UCCB_FeelSolver::ComputeViewModelOffsets(
		600.0f, 1.0f, 0.5f, 0.0f, FVector::ZeroVector, UCCB_FeelSolver::MakeDefaultFeelProfile());
	TestTrue(TEXT("ViewModelSway disabled keeps LocationOffset zero"), SwayOffsets.LocationOffset.IsNearlyZero());

	// Security Sanitization toggle verification (verify override reflected and active enforcement when enabled)
	TestFalse(TEXT("Active config reflects bEnableSecuritySanitization=false override"),
		UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.bEnableSecuritySanitization);
	TestTrue(TEXT("Disabled bEnableSecuritySanitization bypasses batch hard limit in non-Shipping"),
		UCCB_SecurityHardening::ValidateBatchSize(64, 32));
	CustomCfg.NetworkAndLagComp.bEnableSecuritySanitization = true;
	UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomCfg);
	TestFalse(TEXT("Enabled bEnableSecuritySanitization rejects oversized batch"),
		UCCB_SecurityHardening::ValidateBatchSize(64, 32));
	const FVector NanInput(FMath::Sqrt(-1.0f), 0.0, 0.0);
	TestEqual(TEXT("Enabled bEnableSecuritySanitization sanitizes NaN vector to fallback"),
		UCCB_SecurityHardening::SanitizeVector(NanInput, FVector::ForwardVector), FVector::ForwardVector);

	// SaveGame blob roundtrip check (`SaveGame/CCB_WeaponStateBlob.h`)
	FCCB_WeaponPublicState SourcePublicState;
	SourcePublicState.DefinitionId = FPrimaryAssetId(TEXT("CCB_WeaponDefinition"), TEXT("W_TestRifle"));
	SourcePublicState.Durability = 0.85f;
	SourcePublicState.Revision = 7;
	FCCB_WeaponPrivateState SourcePrivateState;
	SourcePrivateState.MagazineRounds = 24;

	const FCCB_WeaponStateBlob SavedBlob = FCCB_WeaponStateBlob::ExportFrom(SourcePublicState, SourcePrivateState);
	TestTrue(TEXT("FCCB_WeaponStateBlob::ExportFrom produces non-empty payload"), SavedBlob.RawBytes.Num() > 0);

	FCCB_WeaponPublicState LoadedPublicState;
	FCCB_WeaponPrivateState LoadedPrivateState;
	FString ErrorReport;
	TestTrue(TEXT("FCCB_WeaponStateBlob::ImportTo succeeds"),
		FCCB_WeaponStateBlob::ImportTo(SavedBlob, LoadedPublicState, LoadedPrivateState, ErrorReport));
	TestEqual(TEXT("Loaded ammo matches saved state"), LoadedPrivateState.MagazineRounds, 24);
	TestNearlyEqual(TEXT("Loaded durability matches saved state"), LoadedPublicState.Durability, 0.85f, 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
