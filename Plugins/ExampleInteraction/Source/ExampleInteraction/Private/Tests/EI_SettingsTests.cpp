// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Settings/EI_InteractionSettings.h"
#include "Settings/EI_ConfigDataAsset.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"

namespace
{
	/**
	 * RAII guard that snapshots and fully restores UEI_InteractionSettings global state
	 * (DefaultConfig, OverrideConfigAsset, RuntimeOverrideConfigAsset, and legacy mirror fields),
	 * preventing cross-test contamination and INI pollution.
	 */
	struct FEI_ScopedSettingsRestore
	{
		UEI_InteractionSettings* Settings = nullptr;
		FEI_FeatureConfig SavedDefaultConfig;
		TSoftObjectPtr<UEI_ConfigDataAsset> SavedOverrideConfigAsset;
		TSoftObjectPtr<UEI_InteractionKey> SavedLegacyKey;
		TSoftClassPtr<UUserWidget> SavedLegacyWidget;

		explicit FEI_ScopedSettingsRestore(UEI_InteractionSettings* InSettings)
			: Settings(InSettings)
		{
			if (!Settings) return;
			SavedDefaultConfig = Settings->DefaultConfig;
			SavedOverrideConfigAsset = Settings->OverrideConfigAsset;
			SavedLegacyKey = Settings->DefaultInteractionKey;
			SavedLegacyWidget = Settings->DefaultPromptWidgetClass;
		}

		~FEI_ScopedSettingsRestore()
		{
			if (!Settings) return;
			Settings->SetRuntimeOverrideConfigAsset(nullptr);
			Settings->DefaultConfig = SavedDefaultConfig;
			Settings->OverrideConfigAsset = SavedOverrideConfigAsset;
			Settings->DefaultInteractionKey = SavedLegacyKey;
			Settings->DefaultPromptWidgetClass = SavedLegacyWidget;
			Settings->RefreshActiveConfigCache();
		}

		FEI_ScopedSettingsRestore(const FEI_ScopedSettingsRestore&) = delete;
		FEI_ScopedSettingsRestore& operator=(const FEI_ScopedSettingsRestore&) = delete;
	};
}

/**
 * Test 1: DeveloperSettings Registration & FEI_FeatureConfig C++ Default Contract
 * Verifies Project Settings -> Plugins -> ExampleInteraction registration,
 * UEI_DeveloperSettings alias compatibility, and FEI_FeatureConfig C++ struct defaults
 * without coupling assertions to host DefaultGame.ini overrides.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Settings_DeveloperSettingsRegistrationTest,
	"ExampleInteraction.Settings.DeveloperSettingsRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Settings_DeveloperSettingsRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get();
	const UEI_DeveloperSettings* AliasSettings = UEI_DeveloperSettings::Get();
	if (!TestNotNull(TEXT("UEI_InteractionSettings::Get() must be valid"), Settings)) return false;
	TestEqual(TEXT("UEI_DeveloperSettings alias must resolve to UEI_InteractionSettings CDO"), AliasSettings, Settings);

	TestEqual(TEXT("ContainerName must be Project"), Settings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName must be Plugins"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName must be ExampleInteraction"), Settings->GetSectionName(), FName(TEXT("ExampleInteraction")));

	// Verify fresh C++ struct defaults independently of host DefaultGame.ini mutations
	const FEI_FeatureConfig FreshDefaults;
	TestTrue(TEXT("C++ default bEnableInteractionDetection is true"), FreshDefaults.bEnableInteractionDetection);
	TestTrue(TEXT("C++ default bEnableLineOfSightCheck is true"), FreshDefaults.bEnableLineOfSightCheck);
	TestTrue(TEXT("C++ default bEnableDirectionalConeCheck is true"), FreshDefaults.bEnableDirectionalConeCheck);
	TestEqual(TEXT("C++ default DetectionRangeScale is 1.0"), FreshDefaults.DetectionRangeScale, 1.0f);
	TestEqual(TEXT("C++ default DetectionFrequencyScale is 1.0"), FreshDefaults.DetectionFrequencyScale, 1.0f);
	TestEqual(TEXT("C++ default GlobalDurationScale is 1.0"), FreshDefaults.GlobalDurationScale, 1.0f);
	TestEqual(TEXT("C++ default GlobalDecayRateScale is 1.0"), FreshDefaults.GlobalDecayRateScale, 1.0f);
	TestEqual(TEXT("C++ default GlobalCooldownScale is 1.0"), FreshDefaults.GlobalCooldownScale, 1.0f);
	TestEqual(TEXT("C++ default GlobalMashIncrementScale is 1.0"), FreshDefaults.GlobalMashIncrementScale, 1.0f);
	TestTrue(TEXT("C++ default bEnableGameplayTagFiltering is true"), FreshDefaults.bEnableGameplayTagFiltering);
	TestTrue(TEXT("C++ default bEnableMultiActionOptions is true"), FreshDefaults.bEnableMultiActionOptions);
	TestTrue(TEXT("C++ default bEnablePhaseLifecycleDelays is true"), FreshDefaults.bEnablePhaseLifecycleDelays);
	TestTrue(TEXT("C++ default bEnableAnimNotifyQTE is true"), FreshDefaults.bEnableAnimNotifyQTE);
	TestTrue(TEXT("C++ default bEnableQTETimeDilation is true"), FreshDefaults.bEnableQTETimeDilation);
	TestTrue(TEXT("C++ default bEnableAnimationScrubbing is true"), FreshDefaults.bEnableAnimationScrubbing);
	TestTrue(TEXT("C++ default bEnableClientPrediction is true"), FreshDefaults.bEnableClientPrediction);
	TestTrue(TEXT("C++ default bEnableServerOccupancyLock is true"), FreshDefaults.bEnableServerOccupancyLock);
	TestTrue(TEXT("C++ default bEnableServerHoldDurationValidation is true"), FreshDefaults.bEnableServerHoldDurationValidation);
	TestTrue(TEXT("C++ default bEnableInteractionPromptUI is true"), FreshDefaults.bEnableInteractionPromptUI);
	TestEqual(TEXT("C++ default PromptFadeDurationScale is 1.0"), FreshDefaults.PromptFadeDurationScale, 1.0f);
	TestFalse(TEXT("C++ default bForceShowDebugTraces is false"), FreshDefaults.bForceShowDebugTraces);
	TestFalse(TEXT("C++ default FallbackChineseFont path is non-null"), FreshDefaults.FallbackChineseFont.IsNull());

	return true;
}

/**
 * Test 2: UEI_ConfigDataAsset Override Priority & Fallback
 * Uses explicit baseline values and RAII settings restore so INI customizations cannot break assertions.
 * Verifies RuntimeOverride > OverrideConfigAsset > DefaultConfig priority and clean fallback.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Settings_DataAssetOverridePriorityTest,
	"ExampleInteraction.Settings.DataAssetOverridePriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Settings_DataAssetOverridePriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEI_InteractionSettings* MutableSettings = UEI_InteractionSettings::GetMutable();
	if (!TestNotNull(TEXT("Mutable settings must be valid"), MutableSettings)) return false;

	FEI_ScopedSettingsRestore SettingsGuard(MutableSettings);

	// Establish deterministic baseline independent of DefaultGame.ini
	MutableSettings->SetRuntimeOverrideConfigAsset(nullptr);
	MutableSettings->OverrideConfigAsset.Reset();
	MutableSettings->DefaultConfig = FEI_FeatureConfig();
	MutableSettings->DefaultConfig.GlobalDurationScale = 1.25f;
	MutableSettings->DefaultConfig.bEnableDirectionalConeCheck = true;
	MutableSettings->DefaultConfig.bEnableServerOccupancyLock = true;
	MutableSettings->RefreshActiveConfigCache();

	const FEI_FeatureConfig& BaselineCfg = UEI_InteractionSettings::GetActiveConfig();
	TestEqual(TEXT("Baseline GlobalDurationScale reflects DefaultConfig (1.25)"), BaselineCfg.GlobalDurationScale, 1.25f);
	TestTrue(TEXT("Baseline bEnableDirectionalConeCheck is true"), BaselineCfg.bEnableDirectionalConeCheck);
	TestTrue(TEXT("Baseline bEnableServerOccupancyLock is true"), BaselineCfg.bEnableServerOccupancyLock);

	// Priority 2: OverrideConfigAsset overrides DefaultConfig
	UEI_ConfigDataAsset* SettingsPresetAsset = NewObject<UEI_ConfigDataAsset>(GetTransientPackage(), TEXT("DA_EI_TestSettingsPreset"));
	if (!TestNotNull(TEXT("SettingsPresetAsset created"), SettingsPresetAsset)) return false;
	SettingsPresetAsset->Config.GlobalDurationScale = 1.8f;
	MutableSettings->OverrideConfigAsset = SettingsPresetAsset;
	MutableSettings->RefreshActiveConfigCache();

	TestEqual(TEXT("OverrideConfigAsset overrides DefaultConfig GlobalDurationScale (1.8)"),
		UEI_InteractionSettings::GetActiveConfig().GlobalDurationScale, 1.8f);

	// Priority 1: RuntimeOverrideConfigAsset overrides both OverrideConfigAsset and DefaultConfig
	UEI_ConfigDataAsset* CustomAsset = NewObject<UEI_ConfigDataAsset>(GetTransientPackage(), TEXT("DA_EI_TestOverrideConfig"));
	if (!TestNotNull(TEXT("UEI_ConfigDataAsset created"), CustomAsset)) return false;
	TestEqual(TEXT("PrimaryAssetType is EI_ConfigDataAsset"), CustomAsset->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("EI_ConfigDataAsset")));

	CustomAsset->Config.GlobalDurationScale = 2.5f;
	CustomAsset->Config.GlobalCooldownScale = 0.25f;
	CustomAsset->Config.DetectionRangeScale = 1.75f;
	CustomAsset->Config.bEnableDirectionalConeCheck = false;
	CustomAsset->Config.bEnableServerOccupancyLock = false;
	CustomAsset->Config.bEnableInteractionPromptUI = false;

	MutableSettings->SetRuntimeOverrideConfigAsset(CustomAsset);

	const FEI_FeatureConfig& ActiveCfg = UEI_InteractionSettings::GetActiveConfig();
	TestEqual(TEXT("Runtime override GlobalDurationScale beats OverrideConfigAsset (2.5)"), ActiveCfg.GlobalDurationScale, 2.5f);
	TestEqual(TEXT("Runtime override GlobalCooldownScale is 0.25"), ActiveCfg.GlobalCooldownScale, 0.25f);
	TestEqual(TEXT("Runtime override DetectionRangeScale is 1.75"), ActiveCfg.DetectionRangeScale, 1.75f);
	TestFalse(TEXT("Runtime override bEnableDirectionalConeCheck is false"), ActiveCfg.bEnableDirectionalConeCheck);
	TestFalse(TEXT("Runtime override bEnableServerOccupancyLock is false"), ActiveCfg.bEnableServerOccupancyLock);
	TestFalse(TEXT("Runtime override bEnableInteractionPromptUI is false"), ActiveCfg.bEnableInteractionPromptUI);

	// Clear runtime override -> falls back to OverrideConfigAsset (1.8)
	MutableSettings->SetRuntimeOverrideConfigAsset(nullptr);
	TestEqual(TEXT("Clearing runtime override falls back to OverrideConfigAsset (1.8)"),
		UEI_InteractionSettings::GetActiveConfig().GlobalDurationScale, 1.8f);

	// Clear OverrideConfigAsset -> falls back to explicit DefaultConfig baseline (1.25)
	MutableSettings->OverrideConfigAsset.Reset();
	MutableSettings->RefreshActiveConfigCache();
	const FEI_FeatureConfig& FallbackCfg = UEI_InteractionSettings::GetActiveConfig();
	TestEqual(TEXT("Clearing OverrideConfigAsset falls back to DefaultConfig baseline (1.25)"), FallbackCfg.GlobalDurationScale, 1.25f);
	TestTrue(TEXT("Fallback bEnableDirectionalConeCheck returns to baseline true"), FallbackCfg.bEnableDirectionalConeCheck);
	TestTrue(TEXT("Fallback bEnableServerOccupancyLock returns to baseline true"), FallbackCfg.bEnableServerOccupancyLock);

	return true;
}

/**
 * Test 3: Runtime Feature Toggles & Multipliers Full-Chain Effect
 * Verifies that toggling features and changing multipliers in FEI_FeatureConfig
 * directly alters runtime execution across Interactable, Interactor, WorldSubsystem, and AnimNotify.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Settings_FeatureTogglesRuntimeEffectTest,
	"ExampleInteraction.Settings.FeatureTogglesRuntimeEffect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Settings_FeatureTogglesRuntimeEffectTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UEI_InteractionSettings* MutableSettings = UEI_InteractionSettings::GetMutable();
	if (!TestNotNull(TEXT("Mutable settings must be valid"), MutableSettings)) return false;

	FEI_ScopedSettingsRestore SettingsGuard(MutableSettings);

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false, TEXT("EI_SettingsTestWorld"));
	if (!TestNotNull(TEXT("TestWorld must be created"), TestWorld)) return false;
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(TestWorld);

	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(TestWorld);
		TestWorld->DestroyWorld(false);
	};

	UEI_ConfigDataAsset* CustomAsset = NewObject<UEI_ConfigDataAsset>(GetTransientPackage(), TEXT("DA_EI_RuntimeToggleTest"));
	if (!TestNotNull(TEXT("CustomAsset created"), CustomAsset)) return false;
	MutableSettings->SetRuntimeOverrideConfigAsset(CustomAsset);

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor spawned"), TargetActor)) return false;
	USceneComponent* RootComp = NewObject<USceneComponent>(TargetActor, TEXT("Root"));
	TargetActor->SetRootComponent(RootComp);
	RootComp->RegisterComponent();

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor, TEXT("Interactable"));
	Interactable->SetupAttachment(RootComp);
	Interactable->RegisterComponent();

	AEI_TestTagPawn* PawnA = TestWorld->SpawnActor<AEI_TestTagPawn>();
	if (!TestNotNull(TEXT("PawnA spawned"), PawnA)) return false;
	USceneComponent* PawnARoot = NewObject<USceneComponent>(PawnA, TEXT("PawnARoot"));
	PawnA->SetRootComponent(PawnARoot);
	PawnARoot->RegisterComponent();
	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA, TEXT("InteractorA"));
	InteractorA->RegisterComponent();

	AEI_TestTagPawn* PawnB = TestWorld->SpawnActor<AEI_TestTagPawn>();
	if (!TestNotNull(TEXT("PawnB spawned"), PawnB)) return false;
	USceneComponent* PawnBRoot = NewObject<USceneComponent>(PawnB, TEXT("PawnBRoot"));
	PawnB->SetRootComponent(PawnBRoot);
	PawnBRoot->RegisterComponent();
	UEI_InteractorComponent* InteractorB = NewObject<UEI_InteractorComponent>(PawnB, TEXT("InteractorB"));
	InteractorB->RegisterComponent();

	// 1. GlobalDurationScale & GlobalDecayRateScale
	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 2.0f;
	Data.DecayRate = 0.5f;
	Data.AligningPhaseDuration = 1.5f;
	Data.DelayBetweenInteraction = 3.0f;
	Interactable->SetInteractableData(Data);

	CustomAsset->Config.GlobalDurationScale = 2.0f;
	CustomAsset->Config.GlobalDecayRateScale = 3.0f;
	EEI_InteractionType OutType = EEI_InteractionType::EIT_Press;
	float OutDuration = 0.f;
	float OutDecay = 0.f;
	Interactable->GetEffectiveInteractionDetails(OutType, OutDuration, OutDecay);
	TestEqual(TEXT("Effective duration scaled by 2.0x (2.0 * 2.0 = 4.0)"), OutDuration, 4.0f);
	TestEqual(TEXT("Effective decay rate scaled by 3.0x (0.5 * 3.0 = 1.5)"), OutDecay, 1.5f);

	const float ProgressAt1Sec = Interactable->SetCurrentInteractionTime(1.0f, InteractorA);
	TestTrue(TEXT("Progress at 1.0s with 4.0s scaled duration is 0.25"), FMath::IsNearlyEqual(ProgressAt1Sec, 0.25f, 0.01f));
	Interactable->SetCurrentInteractionTime(0.f, InteractorA);
	CustomAsset->Config.GlobalDurationScale = 1.0f;
	CustomAsset->Config.GlobalDecayRateScale = 1.0f;

	// 2. bEnableDirectionalConeCheck
	TargetActor->SetActorLocation(FVector::ZeroVector);
	TargetActor->SetActorRotation(FRotator::ZeroRotator); // Forward = +X
	Interactable->SetMaxInteractionAngle(30.f);
	PawnA->SetActorLocation(FVector(-200.f, 0.f, 0.f)); // Behind target (-X)

	CustomAsset->Config.bEnableDirectionalConeCheck = true;
	TestFalse(TEXT("Behind target fails cone check when bEnableDirectionalConeCheck is true"), Interactable->CanInteract(InteractorA));

	CustomAsset->Config.bEnableDirectionalConeCheck = false;
	TestTrue(TEXT("Behind target passes cone check when bEnableDirectionalConeCheck is false"), Interactable->CanInteract(InteractorA));
	Interactable->SetMaxInteractionAngle(180.f);
	CustomAsset->Config.bEnableDirectionalConeCheck = true;

	// 3. bEnableServerOccupancyLock (Component & WorldSubsystem - never silently skip null WorldSub)
	Interactable->SetAllowConcurrentInteractors(false);
	CustomAsset->Config.bEnableServerOccupancyLock = true;
	TestTrue(TEXT("InteractorA reserves interactable"), Interactable->ReserveInteractable(InteractorA));
	TestTrue(TEXT("InteractorB sees interactable as occupied when lock enabled"), Interactable->IsOccupiedByOther(InteractorB));

	CustomAsset->Config.bEnableServerOccupancyLock = false;
	TestFalse(TEXT("InteractorB does NOT see interactable as occupied when bEnableServerOccupancyLock is false"), Interactable->IsOccupiedByOther(InteractorB));

	UEI_InteractionWorldSubsystem* WorldSub = UEI_InteractionWorldSubsystem::Get(TestWorld);
	if (TestNotNull(TEXT("UEI_InteractionWorldSubsystem must be valid in Game TestWorld"), WorldSub))
	{
		CustomAsset->Config.bEnableServerOccupancyLock = true;
		TestTrue(TEXT("WorldSubsystem TryOccupyActor succeeds for A"), WorldSub->TryOccupyActor(TargetActor, InteractorA));
		TestTrue(TEXT("WorldSubsystem reports occupied for B when lock enabled"), WorldSub->IsActorOccupiedByOther(TargetActor, InteractorB));
		TestEqual(TEXT("WorldSubsystem GetActorOccupant returns A when lock enabled"), WorldSub->GetActorOccupant(TargetActor), InteractorA);

		CustomAsset->Config.bEnableServerOccupancyLock = false;
		TestFalse(TEXT("WorldSubsystem reports NOT occupied for B when lock disabled"), WorldSub->IsActorOccupiedByOther(TargetActor, InteractorB));
		TestNull(TEXT("WorldSubsystem GetActorOccupant returns nullptr when lock disabled"), WorldSub->GetActorOccupant(TargetActor));
		TestTrue(TEXT("WorldSubsystem TryOccupyActor allows B when lock disabled"), WorldSub->TryOccupyActor(TargetActor, InteractorB));
		WorldSub->ReleaseActorOccupancy(TargetActor, nullptr);
	}
	Interactable->ReleaseReservation(InteractorA);
	CustomAsset->Config.bEnableServerOccupancyLock = true;

	// 4. bEnablePhaseLifecycleDelays
	CustomAsset->Config.bEnablePhaseLifecycleDelays = true;
	Interactable->BeginInteractionPhase(InteractorA);
	TestEqual(TEXT("Enters Aligning phase when bEnablePhaseLifecycleDelays is true"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Aligning);
	Interactable->ResetInteractionCooldown();

	CustomAsset->Config.bEnablePhaseLifecycleDelays = false;
	Interactable->BeginInteractionPhase(InteractorA);
	TestEqual(TEXT("Skips Aligning/Starting directly to ActiveLoop when bEnablePhaseLifecycleDelays is false"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	Interactable->ResetInteractionCooldown();
	CustomAsset->Config.bEnablePhaseLifecycleDelays = true;

	// 5. GlobalCooldownScale
	CustomAsset->Config.GlobalCooldownScale = 0.0f;
	Interactable->FinalizeCommitInteraction(InteractorA);
	TestEqual(TEXT("Skips Cooldown directly to Idle when GlobalCooldownScale is 0.0"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Idle);
	CustomAsset->Config.GlobalCooldownScale = 1.0f;

	// 6. bEnableAnimNotifyQTE
	USkeletalMeshComponent* SkelMesh = NewObject<USkeletalMeshComponent>(TargetActor, TEXT("SkelMesh"));
	SkelMesh->SetupAttachment(RootComp);
	SkelMesh->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>(GetTransientPackage());
	CustomAsset->Config.bEnableAnimNotifyQTE = false;
	FAnimNotifyEventReference DummyRef;
	QTENotify->NotifyBegin(SkelMesh, nullptr, 1.0f, DummyRef);
	TestFalse(TEXT("NotifyBegin does not activate QTE window when bEnableAnimNotifyQTE is false"), Interactable->IsNotifyDrivenQTE());
	CustomAsset->Config.bEnableAnimNotifyQTE = true;

	// 7. bEnableInteractionDetection
	FEI_InteractionTestHelper::HoveringInteractable(InteractorA) = Interactable;
	FEI_InteractionTestHelper::bIsBeingHovered(Interactable) = true;
	CustomAsset->Config.bEnableInteractionDetection = false;
	InteractorA->UpdateDetection(0.016f);
	TestNull(TEXT("UpdateDetection clears HoveringInteractable when bEnableInteractionDetection is false"), InteractorA->GetHoveringInteractable());
	CustomAsset->Config.bEnableInteractionDetection = true;

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
