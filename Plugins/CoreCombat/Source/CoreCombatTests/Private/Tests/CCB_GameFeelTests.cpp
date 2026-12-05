// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_CombatFeelComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Serialization/BitReader.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Stubs/CCB_TestResourceProvider.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_Tags.h"
#include "UObject/CoreNet.h"
#include "UObject/Package.h"

namespace
{
	/** RAII guard ensuring transient unit-test UObjects are never leaked with standalone/public flags. */
	struct FCCB_ScopedTransientAttachment
	{
		UCCB_AttachmentDefinition* Object = nullptr;

		explicit FCCB_ScopedTransientAttachment(const TCHAR* ObjectName)
		{
			UPackage* TransientPkg = GetTransientPackage();
			Object = FindObject<UCCB_AttachmentDefinition>(TransientPkg, ObjectName);
			if (!Object)
			{
				Object = NewObject<UCCB_AttachmentDefinition>(TransientPkg, ObjectName, RF_Transient);
			}
			else
			{
				Object->ClearFlags(RF_Public | RF_Standalone);
				Object->SetFlags(RF_Transient);
			}
		}

		~FCCB_ScopedTransientAttachment()
		{
			if (!Object) return;
			Object->ClearFlags(RF_Public | RF_Standalone);
			if (UPackage* Pkg = Object->GetOutermost())
			{
				if (Pkg != GetTransientPackage()) Pkg->SetDirtyFlag(false);
			}
			Object->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			Object->MarkAsGarbage();
			Object = nullptr;
		}
	};
}

/**
 * 1. COD 4-Tier Hitmarker Priority & Zero-Extra-Byte Network Bitpacking Roundtrip
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_GameFeelHitTierBitpackTest,
	"CoreCombat.GameFeel.HitTierPriorityAndBitpacking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_GameFeelHitTierBitpackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Verify strict enum priority ordering: KillConfirm > ArmorBroken > Headshot > ArmorHit > Normal > Environment > None
	TestTrue(TEXT("KillConfirm > ArmorBroken"), static_cast<uint8>(ECCB_HitFeedbackTier::KillConfirm) > static_cast<uint8>(ECCB_HitFeedbackTier::ArmorBroken));
	TestTrue(TEXT("ArmorBroken > Headshot"), static_cast<uint8>(ECCB_HitFeedbackTier::ArmorBroken) > static_cast<uint8>(ECCB_HitFeedbackTier::Headshot));
	TestTrue(TEXT("Headshot > ArmorHit"), static_cast<uint8>(ECCB_HitFeedbackTier::Headshot) > static_cast<uint8>(ECCB_HitFeedbackTier::ArmorHit));
	TestTrue(TEXT("ArmorHit > Normal"), static_cast<uint8>(ECCB_HitFeedbackTier::ArmorHit) > static_cast<uint8>(ECCB_HitFeedbackTier::Normal));
	TestTrue(TEXT("Normal > Environment"), static_cast<uint8>(ECCB_HitFeedbackTier::Normal) > static_cast<uint8>(ECCB_HitFeedbackTier::Environment));
	TestTrue(TEXT("Environment > None"), static_cast<uint8>(ECCB_HitFeedbackTier::Environment) > static_cast<uint8>(ECCB_HitFeedbackTier::None));

	// Pure wall impact must classify as Environment (never triggers false COD hitmarker)
	FCCB_AttackResult WallResult;
	WallResult.ResultCode = ECCB_AttackResultCode::Success;
	WallResult.bHasImpact = true;
	FCCB_ValidatedHit WallHit;
	WallHit.HitResult.bBlockingHit = true;
	WallHit.HitResult.ImpactPoint = FVector(1000.0, 0.0, 80.0);
	WallHit.HitResult.ImpactNormal = FVector(-1.0, 0.0, 0.0);
	WallResult.ValidatedHits.Add(WallHit);
	TestEqual(TEXT("Wall hit resolves to Environment tier"), WallResult.GetHighestHitFeedbackTier(), ECCB_HitFeedbackTier::Environment);

	// Multi-pellet hit result carrying all 4 COD character tiers across pellets
	FCCB_AttackResult MultiResult;
	MultiResult.ResultCode = ECCB_AttackResultCode::Success;
	MultiResult.FireSessionId = 42;
	MultiResult.ShotIndexInSession = 3;
	MultiResult.bHasImpact = true;
	MultiResult.bAnyCharacterHit = true;
	MultiResult.bAnyKilledTarget = true;
	MultiResult.bAnyHeadshot = true;
	MultiResult.bAnyArmorHit = true;
	MultiResult.bAnyShieldBroken = true;

	auto MakePellet = [](bool bChar, bool bCrit, bool bArmor, bool bBreak, bool bKill, double OffsetY)
	{
		FCCB_ValidatedHit H;
		H.HitResult.bBlockingHit = true;
		H.HitResult.ImpactPoint = FVector(1200.0, OffsetY, 100.0);
		H.HitResult.Location = H.HitResult.ImpactPoint;
		H.HitResult.ImpactNormal = FVector(-1.0, 0.0, 0.0);
		H.HitResult.Normal = H.HitResult.ImpactNormal;
		H.bCriticalHit = bCrit;
		H.bArmorHit = bArmor;
		H.bShieldBroken = bBreak;
		H.bKilledTarget = bKill;
		if (bChar) H.HitRegionMultiplier = 1.0f;
		if (bCrit) H.HitRegionTag = CCB_Tags::HitRegion_Head;
		return H;
	};

	FCCB_ValidatedHit EnvPellet = MakePellet(false, false, false, false, false, -20.0);
	FCCB_ValidatedHit ArmorPellet = MakePellet(true, false, true, false, false, 0.0);
	FCCB_ValidatedHit BreakHeadKillPellet = MakePellet(true, true, true, true, true, 20.0);
	MultiResult.ValidatedHits.Add(EnvPellet);
	MultiResult.ValidatedHits.Add(ArmorPellet);
	MultiResult.ValidatedHits.Add(BreakHeadKillPellet);

	FCCB_CompactAttackPayload Compact = FCCB_CompactAttackPayload::FromAttackResult(MultiResult, 1337u);
	Compact.HitPoints[1].SetCharacterHit(true);
	Compact.HitPoints[2].SetCharacterHit(true);

	FNetBitWriter Writer(nullptr, 1024 * 8);
	bool bWriteOk = false;
	Compact.NetSerialize(Writer, nullptr, bWriteOk);
	TestTrue(TEXT("Compact bitpack NetSerialize write succeeded"), bWriteOk);
	TestTrue(TEXT("3-pellet compact payload stays ultra-compact (< 64 bytes)"), Writer.GetNumBytes() < 64);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_CompactAttackPayload Unpacked;
	bool bReadOk = false;
	Unpacked.NetSerialize(Reader, nullptr, bReadOk);
	TestTrue(TEXT("Compact bitpack NetSerialize read succeeded"), bReadOk);

	FCCB_AttackResult Restored;
	Unpacked.ToAttackResult(Restored);

	TestEqual(TEXT("Restored hit count"), Restored.ValidatedHits.Num(), 3);
	TestTrue(TEXT("Restored bAnyKilledTarget"), Restored.bAnyKilledTarget);
	TestTrue(TEXT("Restored bAnyShieldBroken"), Restored.bAnyShieldBroken);
	TestTrue(TEXT("Restored bAnyHeadshot"), Restored.bAnyHeadshot);
	TestTrue(TEXT("Restored bAnyArmorHit"), Restored.bAnyArmorHit);
	TestFalse(TEXT("Pellet 0 stays non-character Environment"), Restored.ValidatedHits[0].bArmorHit || Restored.ValidatedHits[0].bCriticalHit);
	TestTrue(TEXT("Pellet 1 restores bArmorHit"), Restored.ValidatedHits[1].bArmorHit);
	TestTrue(TEXT("Pellet 2 restores bKilledTarget & bShieldBroken & bCriticalHit"),
		Restored.ValidatedHits[2].bKilledTarget && Restored.ValidatedHits[2].bShieldBroken && Restored.ValidatedHits[2].bCriticalHit);
	TestEqual(TEXT("Aggregate highest tier is KillConfirm"), Restored.GetHighestHitFeedbackTier(), ECCB_HitFeedbackTier::KillConfirm);

	return true;
}

/**
 * 2. Caliber FeelProfile Presets & WeaponDefinition Resolution Chain
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_GameFeelCaliberResolutionTest,
	"CoreCombat.GameFeel.CaliberFeelProfileAndResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_GameFeelCaliberResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const UCCB_FeelProfile* AR = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_AssaultRifle);
	const UCCB_FeelProfile* SMG = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_SubmachineGun);
	const UCCB_FeelProfile* HMG = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_HeavyMachineGun);
	const UCCB_FeelProfile* Shotgun = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_Shotgun);
	const UCCB_FeelProfile* Sniper = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_SniperRifle);
	const UCCB_FeelProfile* Melee = UCCB_FeelProfile::GetFallbackProfileForTag(CCB_Tags::Weapon_FryingPan);

	if (!TestNotNull(TEXT("AR profile valid"), AR)) return false;
	if (!TestNotNull(TEXT("SMG profile valid"), SMG)) return false;
	if (!TestNotNull(TEXT("HMG profile valid"), HMG)) return false;
	if (!TestNotNull(TEXT("Shotgun profile valid"), Shotgun)) return false;
	if (!TestNotNull(TEXT("Sniper profile valid"), Sniper)) return false;
	if (!TestNotNull(TEXT("Melee profile valid"), Melee)) return false;

	TestEqual(TEXT("AR acoustic archetype"), AR->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::AssaultRifle);
	TestEqual(TEXT("SMG acoustic archetype"), SMG->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::SubmachineGun);
	TestEqual(TEXT("HMG acoustic archetype"), HMG->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::HeavyMachineGun);
	TestEqual(TEXT("Shotgun acoustic archetype"), Shotgun->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::Shotgun);
	TestEqual(TEXT("Sniper acoustic archetype"), Sniper->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::SniperRifle);
	TestEqual(TEXT("Melee acoustic archetype"), Melee->AudioLayers.AcousticArchetype, ECCB_WeaponAcousticArchetype::Melee);

	TestTrue(TEXT("Sniper per-shot chromatic pulse exceeds SMG"), Sniper->ScreenSettings.PerShotChromaticPulse > SMG->ScreenSettings.PerShotChromaticPulse);
	TestTrue(TEXT("Shotgun muzzle light brighter than SMG"), Shotgun->MuzzleSettings.DynamicLight.LightIntensity > SMG->MuzzleSettings.DynamicLight.LightIntensity);
	TestFalse(TEXT("Melee disables ballistic muzzle flash light"), Melee->MuzzleSettings.DynamicLight.bEnableMuzzlePointLight);
	TestFalse(TEXT("Melee disables shell casing ejection"), Melee->MuzzleSettings.bEnableShellEjection);

	// Resolution chain: Override > Archetype > Tag Fallback
	UCCB_WeaponArchetype* Archetype = NewObject<UCCB_WeaponArchetype>(GetTransientPackage());
	Archetype->WeaponCategoryTag = CCB_Tags::Weapon_AssaultRifle;

	UCCB_WeaponDefinition* WeaponDef = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	WeaponDef->WeaponTag = CCB_Tags::Weapon_SniperRifle;
	WeaponDef->Archetype = Archetype;

	TestEqual(TEXT("Fallback resolves by WeaponTag"),
		WeaponDef->GetResolvedFeelProfile()->AudioLayers.AcousticArchetype,
		ECCB_WeaponAcousticArchetype::SniperRifle);

	UCCB_FeelProfile* ArchetypeProfile = NewObject<UCCB_FeelProfile>(GetTransientPackage());
	ArchetypeProfile->ApplyCaliberDefaults(CCB_Tags::Weapon_AssaultRifle);
	Archetype->DefaultFeelProfile = ArchetypeProfile;
	TestEqual(TEXT("Archetype DefaultFeelProfile resolves second"),
		WeaponDef->GetResolvedFeelProfile(), static_cast<const UCCB_FeelProfile*>(ArchetypeProfile));

	UCCB_FeelProfile* OverrideProfile = NewObject<UCCB_FeelProfile>(GetTransientPackage());
	OverrideProfile->ApplyCaliberDefaults(CCB_Tags::Weapon_Shotgun);
	WeaponDef->FeelProfileOverride = OverrideProfile;
	TestEqual(TEXT("Weapon FeelProfileOverride resolves first"),
		WeaponDef->GetResolvedFeelProfile(), static_cast<const UCCB_FeelProfile*>(OverrideProfile));

	return true;
}

/**
 * 3. Suppressor Attachment Detection & Empty-Mag Dry-Fire Trigger Hook
 * Uses GetTransientPackage() + RAII cleanup (zero dirty packages under /CoreCombat/Data/)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_GameFeelSuppressorAndDryFireTest,
	"CoreCombat.GameFeel.SuppressorDetectionAndDryFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_GameFeelSuppressorAndDryFireTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Use GetTransientPackage() + RAII cleanup so ResolveAttachmentDefinition resolves it without polluting /CoreCombat/Data/
	FCCB_ScopedTransientAttachment SilencerGuard(TEXT("DA_CCB_UnitTestSilencer"));
	UCCB_AttachmentDefinition* Silencer = SilencerGuard.Object;
	if (!TestNotNull(TEXT("Transient silencer created"), Silencer)) return false;

	Silencer->SlotTag = CCB_Tags::Attachment_Slot_Muzzle;
	Silencer->AttachmentTag = CCB_Tags::Attachment_Slot_Muzzle;
	Silencer->MuzzleData.bIsSuppressed = true;
	Silencer->MuzzleData.bSuppressMuzzleFlash = true;

	UCCB_WeaponArchetype* Archetype = NewObject<UCCB_WeaponArchetype>(GetTransientPackage());
	Archetype->WeaponCategoryTag = CCB_Tags::Weapon_AssaultRifle;
	Archetype->SupportedAttachmentSlots = { CCB_Tags::Attachment_Slot_Muzzle };

	UCCB_AttackDefinition* PrimaryAttack = NewObject<UCCB_AttackDefinition>(GetTransientPackage());
	PrimaryAttack->AttackTag = CCB_Tags::Attack_Hitscan_Automatic;
	PrimaryAttack->TargetingModule = NewObject<UCCB_HitscanTargetingModule>(PrimaryAttack);
	UCCB_ResourceCostModule* CostMod = NewObject<UCCB_ResourceCostModule>(PrimaryAttack);
	CostMod->Cost.ResourceTag = CCB_Tags::Resource_Ammo_Rifle;
	CostMod->Cost.Quantity = 1;
	PrimaryAttack->CostModules.Add(CostMod);

	UCCB_WeaponDefinition* WeaponDef = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	WeaponDef->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	WeaponDef->Archetype = Archetype;
	FCCB_AttackBinding Binding;
	Binding.InputTag = CCB_Tags::Input_Primary;
	Binding.AttackDefinition = PrimaryAttack;
	WeaponDef->AttackBindings.Add(Binding);

	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_FeelUnitTestWorld"), /*bRegisterContext=*/true);
	if (!TestNotNull(TEXT("Transient Game World created"), TestWorld.Get())) return false;

	AActor* HostActor = TestWorld->SpawnActor<AActor>();
	UCCB_CombatComponent* CombatComp = NewObject<UCCB_CombatComponent>(HostActor);
	CombatComp->RegisterComponent();

	UCCB_TestResourceProvider* ZeroAmmoProvider = NewObject<UCCB_TestResourceProvider>(HostActor);
	ZeroAmmoProvider->WeaponResourceSnapshot.bHasMagazine = true;
	ZeroAmmoProvider->WeaponResourceSnapshot.MagazineRounds = 0;
	ZeroAmmoProvider->WeaponResourceSnapshot.MagazineCapacity = 30;
	ZeroAmmoProvider->WeaponResourceSnapshot.ReserveRounds = 90;
	CombatComp->SetResourceProviderObject(ZeroAmmoProvider);
	CombatComp->SetWeaponDefinition(WeaponDef);

	TestFalse(TEXT("Unsuppressed by default"), CombatComp->IsMuzzleSuppressed());
	TestFalse(TEXT("Muzzle flash enabled by default"), CombatComp->ShouldSuppressMuzzleFlash());

	const FPrimaryAssetId SilencerId(TEXT("CCB_AttachmentDefinition"), TEXT("DA_CCB_UnitTestSilencer"));
	CombatComp->RequestSetAttachment(CCB_Tags::Attachment_Slot_Muzzle, SilencerId);
	TestTrue(TEXT("Equipping silencer enables IsMuzzleSuppressed"), CombatComp->IsMuzzleSuppressed());
	TestTrue(TEXT("Equipping silencer enables ShouldSuppressMuzzleFlash"), CombatComp->ShouldSuppressMuzzleFlash());

	CombatComp->RequestSetAttachment(CCB_Tags::Attachment_Slot_Muzzle, FPrimaryAssetId());
	TestFalse(TEXT("Removing silencer clears IsMuzzleSuppressed"), CombatComp->IsMuzzleSuppressed());
	TestFalse(TEXT("Removing silencer clears ShouldSuppressMuzzleFlash"), CombatComp->ShouldSuppressMuzzleFlash());

	// Dry-fire test: pulling trigger at 0 magazine ammo fires OnDryFireTriggered
	CombatComp->OnDryFireTriggered.AddUniqueDynamic(ZeroAmmoProvider, &UCCB_TestResourceProvider::MarkDryFireObserved);
	CombatComp->AttackInputPressed(CCB_Tags::Input_Primary, FVector::ZeroVector, FVector::ForwardVector);
	CombatComp->AttackInputReleased(CCB_Tags::Input_Primary);

	TestTrue(TEXT("Empty magazine trigger pull broadcasts OnDryFireTriggered"), ZeroAmmoProvider->DryFireObservedCount >= 1);

	return true;
}

/**
 * 4. Camera Dual-Spring Damping, TPS Shoulder-Swap & Incoming Damage Azimuth Math
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_GameFeelCameraSpringAndAzimuthTest,
	"CoreCombat.GameFeel.CameraSpringStanceAndAzimuth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_GameFeelCameraSpringAndAzimuthTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Pure directional damage azimuth verification (0=Ahead, +90=Right, -90=Left, +-180=Behind)
	const FVector ViewerPos(100.0, 200.0, 90.0);
	const FRotator FacingNorth(0.0, 0.0, 0.0); // +X forward, +Y right

	TestEqual(TEXT("Damage dead ahead is 0 deg"),
		UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(ViewerPos, FacingNorth, ViewerPos + FVector(500.0, 0.0, 0.0)),
		0.0f, 0.25f);
	TestEqual(TEXT("Damage from right (+Y) is +90 deg"),
		UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(ViewerPos, FacingNorth, ViewerPos + FVector(0.0, 500.0, 0.0)),
		90.0f, 0.25f);
	TestEqual(TEXT("Damage from left (-Y) is -90 deg"),
		UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(ViewerPos, FacingNorth, ViewerPos + FVector(0.0, -500.0, 0.0)),
		-90.0f, 0.25f);
	TestTrue(TEXT("Damage from behind (-X) is +-180 deg"),
		FMath::Abs(UCCB_CombatFeelComponent::ComputeDamageAzimuthDegrees(ViewerPos, FacingNorth, ViewerPos + FVector(-500.0, 0.0, 0.0))) > 179.5f);

	// Component state, shoulder swap & damped spring settling inside RAII world with non-Pawn host actor
	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_FeelCameraTestWorld"), /*bRegisterContext=*/true);
	if (!TestNotNull(TEXT("Camera test world created"), TestWorld.Get())) return false;

	AActor* HostActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("HostActor spawned"), HostActor)) return false;

	UCCB_CombatFeelComponent* FeelComp = NewObject<UCCB_CombatFeelComponent>(HostActor);
	FeelComp->RegisterComponent();

	TestEqual(TEXT("Default right-shoulder sign is +1"), FeelComp->GetShoulderSideSign(), 1.0f, 0.01f);
	FeelComp->ToggleShoulderSide();
	TestEqual(TEXT("Toggled shoulder sign flips to -1"), FeelComp->GetShoulderSideSign(), -1.0f, 0.01f);
	FeelComp->ToggleShoulderSide();
	TestEqual(TEXT("Second toggle restores +1"), FeelComp->GetShoulderSideSign(), 1.0f, 0.01f);

	FCCB_CameraImpulseData Impulse;
	Impulse.LocalTranslation = FVector(-3.5f, 0.0f, 1.0f);
	Impulse.LocalRotation = FRotator(2.2f, -0.6f, 1.4f);
	Impulse.FieldOfViewKickDegrees = 2.5f;
	Impulse.DurationSeconds = 0.14f;
	ICCB_CameraFeedbackReceiver::Execute_ReceiveCombatCameraImpulse(FeelComp, Impulse);

	// Advance spring for 2 frames -> displacement rises from velocity impulse
	FeelComp->TickComponent(0.016f, LEVELTICK_All, nullptr);
	FeelComp->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Camera spring displaces after combat impulse"), !FeelComp->GetCurrentCameraSpringRotation().IsNearlyZero(0.01f));
	TestTrue(TEXT("FOV kick spring displaces after combat impulse"), FMath::Abs(FeelComp->GetCurrentFovKickOffset()) > 0.05f);

	// Advance 1.5 seconds of 60Hz ticks -> spring settles cleanly back to zero without drift
	for (int32 Step = 0; Step < 90; ++Step)
	{
		FeelComp->TickComponent(1.0f / 60.0f, LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("Camera rotation spring settles back near zero without drift"), FeelComp->GetCurrentCameraSpringRotation().IsNearlyZero(0.05f));
	TestTrue(TEXT("FOV kick spring settles back near zero"), FMath::Abs(FeelComp->GetCurrentFovKickOffset()) < 0.05f);

	// Nearby incoming damage azimuths (<= 18 deg) merge rather than spamming duplicates
	FeelComp->NotifyIncomingDamage(25.0f, FVector(1000.0, 0.0, 0.0), true, false);
	FeelComp->NotifyIncomingDamage(30.0f, FVector(1000.0, 50.0, 0.0), true, true); // ~2.86 deg apart -> merges!
	FeelComp->NotifyIncomingDamage(20.0f, FVector(0.0, -1000.0, 0.0), false, false); // -90 deg -> distinct!
	TestEqual(TEXT("Nearby azimuths merge into 2 indicators"), FeelComp->GetActiveDamageIndicators().Num(), 2);
	if (FeelComp->GetActiveDamageIndicators().Num() > 0)
	{
		TestTrue(TEXT("Merged indicator upgrades bShieldBroken"), FeelComp->GetActiveDamageIndicators()[0].bShieldBroken);
	}

	return true;
}

/**
 * 5. Procedural 44.1kHz Studio-Enveloped Audio Synthesis Integrity Across All 26 Cues
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_GameFeelProceduralAudioSynthesisTest,
	"CoreCombat.GameFeel.ProceduralAudioBankSynthesis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_GameFeelProceduralAudioSynthesisTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TArray<FName> CueKeys;
	UCCB_ProceduralFeelAudioBank::GetAllStandardCueKeys(CueKeys);
	TestEqual(TEXT("All 26 standard COD firearm/foley/hitmarker cues registered"), CueKeys.Num(), 26);

	for (const FName& Key : CueKeys)
	{
		TArray<uint8> PCMBytes;
		int32 SampleRate = 0;
		float DurationSec = 0.0f;
		const bool bOk = UCCB_ProceduralFeelAudioBank::GetSynthesizedPCM(Key, PCMBytes, SampleRate, DurationSec);
		TestTrue(FString::Printf(TEXT("Synthesized %s succeeded"), *Key.ToString()), bOk);
		TestEqual(FString::Printf(TEXT("%s sample rate is 44100 Hz"), *Key.ToString()), SampleRate, 44100);
		TestTrue(FString::Printf(TEXT("%s duration (%.3fs) > 0.02s"), *Key.ToString(), DurationSec), DurationSec > 0.02f);
		TestTrue(FString::Printf(TEXT("%s byte count is 16-bit aligned"), *Key.ToString()), (PCMBytes.Num() % 2) == 0 && PCMBytes.Num() > 200);

		const int16* Samples = reinterpret_cast<const int16*>(PCMBytes.GetData());
		const int32 NumSamples = PCMBytes.Num() / sizeof(int16);
		int32 PeakAbs = 0;
		for (int32 i = 0; i < NumSamples; ++i)
		{
			PeakAbs = FMath::Max(PeakAbs, FMath::Abs(static_cast<int32>(Samples[i])));
		}
		TestTrue(FString::Printf(TEXT("%s has audible peak (%d >= 2000)"), *Key.ToString(), PeakAbs), PeakAbs >= 2000);
		TestEqual(FString::Printf(TEXT("%s first sample faded cleanly to 0 (no pop)"), *Key.ToString()), static_cast<int32>(Samples[0]), 0);
		TestEqual(FString::Printf(TEXT("%s final sample faded cleanly to 0 (no pop)"), *Key.ToString()), static_cast<int32>(Samples[NumSamples - 1]), 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
