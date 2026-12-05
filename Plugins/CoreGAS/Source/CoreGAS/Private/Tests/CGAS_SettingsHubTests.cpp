// Copyright Cooker. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Settings/CGAS_DeveloperSettings.h"
#include "Settings/CGAS_ConfigDataAsset.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/SGAS_NPCComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Data/SGAS_StatRegistry.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Modules/CGAS_WaitTargetDataWithTrace.h"
#include "SaveGame/CGAS_SaveGame.h"
#include "SaveGame/SGAS_SaveGame.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	struct FCGAS_ScopedConfigOverrideReset
	{
		~FCGAS_ScopedConfigOverrideReset()
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};
}

/**
 * 1. 验证 UCGAS_DeveloperSettings 严格注册至 Project Settings -> Plugins -> CoreGAS 且双核预设资产覆盖生效
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_SettingsRegistrationAndPresetsTest,
	"CoreGAS.Settings.RegistrationAndPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SettingsRegistrationAndPresetsTest::RunTest(const FString& Parameters)
{
	FCGAS_ScopedConfigOverrideReset ScopeReset;

	const UCGAS_DeveloperSettings* Settings = UCGAS_DeveloperSettings::Get();
	if (!TestNotNull(TEXT("UCGAS_DeveloperSettings CDO is valid"), Settings)) return false;

	TestEqual(TEXT("ContainerName is Project"), Settings->GetContainerName(), FName(TEXT("Project")));
	TestEqual(TEXT("CategoryName is Plugins"), Settings->GetCategoryName(), FName(TEXT("Plugins")));
	TestEqual(TEXT("SectionName is CoreGAS"), Settings->GetSectionName(), FName(TEXT("CoreGAS")));

	UCGAS_ConfigDataAsset* RealisticPreset = UCGAS_ConfigDataAsset::MakeRealisticPreset();
	UCGAS_ConfigDataAsset* ArcadePreset = UCGAS_ConfigDataAsset::MakeArcadePreset();
	UCGAS_ConfigDataAsset* MinimalPreset = UCGAS_ConfigDataAsset::MakeMinimalPerformancePreset();

	if (!TestNotNull(TEXT("RealisticPreset created"), RealisticPreset)) return false;
	if (!TestNotNull(TEXT("ArcadePreset created"), ArcadePreset)) return false;
	if (!TestNotNull(TEXT("MinimalPreset created"), MinimalPreset)) return false;

	TestEqual(TEXT("PrimaryAssetType is CGAS_ConfigDataAsset"),
		RealisticPreset->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("CGAS_ConfigDataAsset")));

	UCGAS_DeveloperSettings::SetRuntimeConfigOverride(RealisticPreset);
	TestEqual(TEXT("Realistic preset GlobalDamageScale active"), UCGAS_DeveloperSettings::GetActiveConfig().GlobalDamageScale, 1.25f);
	TestEqual(TEXT("Realistic preset GlobalSimDecayRateScale active"), UCGAS_DeveloperSettings::GetActiveConfig().GlobalSimDecayRateScale, 1.5f);

	UCGAS_DeveloperSettings::SetRuntimeConfigOverride(ArcadePreset);
	TestEqual(TEXT("Arcade preset GlobalHealingScale active"), UCGAS_DeveloperSettings::GetActiveConfig().GlobalHealingScale, 1.5f);

	UCGAS_DeveloperSettings::SetRuntimeConfigOverride(MinimalPreset);
	TestFalse(TEXT("Minimal preset disables DamageMulticastRPC"), UCGAS_DeveloperSettings::GetActiveConfig().bEnableDamageMulticastRPC);
	TestFalse(TEXT("Minimal preset disables SimClientExtrapolation"), UCGAS_DeveloperSettings::GetActiveConfig().bEnableSimClientExtrapolation);

	UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
	TestTrue(TEXT("Default config re-enables DamageMulticastRPC"), UCGAS_DeveloperSettings::GetActiveConfig().bEnableDamageMulticastRPC);

	return true;
}

/**
 * 2. 验证战斗/治疗结算开关、全局倍率、护甲常数与护盾吸收真实接线
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_SettingsCombatAndHealingWiringTest,
	"CoreGAS.Settings.CombatAndHealingWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SettingsCombatAndHealingWiringTest::RunTest(const FString& Parameters)
{
	FCGAS_ScopedConfigOverrideReset ScopeReset;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	ACharacter* Character = World->SpawnActor<ACharacter>();
	if (!TestNotNull(TEXT("Character spawned"), Character)) return false;
	Character->SetRole(ROLE_Authority);
	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(Character);
	Character->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Character, Character);

	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(Character);
	UCGAS_CombatSet* CombatSet = NewObject<UCGAS_CombatSet>(Character);
	UCGAS_MetaSet* MetaSet = NewObject<UCGAS_MetaSet>(Character);
	ASC->AddAttributeSetSubobject(VitalSet);
	ASC->AddAttributeSetSubobject(CombatSet);
	ASC->AddAttributeSetSubobject(MetaSet);

	VitalSet->InitMaxHealth(200.0f);
	VitalSet->InitHealth(200.0f);
	VitalSet->InitMaxShield(50.0f);
	VitalSet->InitShield(50.0f);
	CombatSet->InitAttackPower(0.0f);
	CombatSet->InitCriticalRate(0.0f);
	CombatSet->InitArmor(100.0f);

	auto ApplyTestDamage = [&](float RawDamage)
	{
		FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UCGAS_GameplayEffect_Damage::StaticClass(), 1.0f, Ctx);
		Spec.Data->SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, RawDamage);
		ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	};

	// (a) 关闭 bEnableDamageCalculation -> 0 扣血、0 扣盾
	FCGAS_FeatureConfig DisabledDamageCfg;
	DisabledDamageCfg.bEnableDamageCalculation = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DisabledDamageCfg);
	ApplyTestDamage(40.0f);
	TestEqual(TEXT("Shield unchanged when damage calculation disabled"), VitalSet->GetShield(), 50.0f);
	TestEqual(TEXT("Health unchanged when damage calculation disabled"), VitalSet->GetHealth(), 200.0f);

	// (b) 关闭护盾吸收 + 关闭护甲减伤 + GlobalDamageScale = 2.0 -> 20 * 2.0 = 40 直接扣 Health，Shield 保持 50
	FCGAS_FeatureConfig DirectDamageCfg;
	DirectDamageCfg.bEnableDamageCalculation = true;
	DirectDamageCfg.bEnableArmorMitigation = false;
	DirectDamageCfg.bEnableShieldAbsorption = false;
	DirectDamageCfg.GlobalDamageScale = 2.0f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DirectDamageCfg);
	ApplyTestDamage(20.0f);
	TestEqual(TEXT("Shield bypassed when bEnableShieldAbsorption is false"), VitalSet->GetShield(), 50.0f);
	TestEqual(TEXT("Health reduced by scaled unmitigated damage (200 - 40 = 160)"), VitalSet->GetHealth(), 160.0f);

	// (c) 治疗结算开关与 GlobalHealingScale = 1.5
	auto ApplyTestHealing = [&](float RawHeal)
	{
		FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UCGAS_GameplayEffect_Healing::StaticClass(), 1.0f, Ctx);
		Spec.Data->SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Healing, RawHeal);
		ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	};

	FCGAS_FeatureConfig DisabledHealCfg;
	DisabledHealCfg.bEnableHealingCalculation = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DisabledHealCfg);
	ApplyTestHealing(20.0f);
	TestEqual(TEXT("Health unchanged when healing calculation disabled"), VitalSet->GetHealth(), 160.0f);

	FCGAS_FeatureConfig ScaledHealCfg;
	ScaledHealCfg.bEnableHealingCalculation = true;
	ScaledHealCfg.GlobalHealingScale = 1.5f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(ScaledHealCfg);
	ApplyTestHealing(20.0f);
	TestEqual(TEXT("Health increased by scaled healing (160 + 30 = 190)"), VitalSet->GetHealth(), 190.0f);

	return true;
}

/**
 * 3. 验证移速同步、双后端晋升/降级、SimGAS 衰减倍率、服务端目标数据校验及持久化开关真实接线
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_SettingsSystemsAndPersistenceWiringTest,
	"CoreGAS.Settings.SystemsAndPersistenceWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SettingsSystemsAndPersistenceWiringTest::RunTest(const FString& Parameters)
{
	FCGAS_ScopedConfigOverrideReset ScopeReset;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World created"), World)) return false;

	ACharacter* Character = World->SpawnActor<ACharacter>();
	if (!TestNotNull(TEXT("Character spawned"), Character)) return false;
	Character->SetRole(ROLE_Authority);
	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(Character);
	Character->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Character, Character);

	UCGAS_MovementSet* MovementSet = NewObject<UCGAS_MovementSet>(Character);
	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(Character);
	ASC->AddAttributeSetSubobject(MovementSet);
	ASC->AddAttributeSetSubobject(VitalSet);

	// (a) 移速同步开关 bEnableMovementSpeedSync
	UCharacterMovementComponent* CMC = Character->GetCharacterMovement();
	if (TestNotNull(TEXT("CMC valid"), CMC))
	{
		CMC->MaxWalkSpeed = 500.0f;
		FCGAS_FeatureConfig NoMoveSyncCfg;
		NoMoveSyncCfg.bEnableMovementSpeedSync = false;
		UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(NoMoveSyncCfg);

		ASC->SetNumericAttributeBase(UCGAS_MovementSet::GetMoveSpeedAttribute(), 850.0f);
		TestEqual(TEXT("MaxWalkSpeed unchanged when bEnableMovementSpeedSync is false"), CMC->MaxWalkSpeed, 500.0f);

		FCGAS_FeatureConfig MoveSyncCfg;
		MoveSyncCfg.bEnableMovementSpeedSync = true;
		UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(MoveSyncCfg);
		MovementSet->SyncMovementSpeedToAvatar();
		TestEqual(TEXT("MaxWalkSpeed synced when bEnableMovementSpeedSync is true"), CMC->MaxWalkSpeed, 850.0f);
	}

	// (b) SimGAS 全局衰减倍率与模拟开关
	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(Character);
	Character->AddOwnedComponent(NPCComp);
	NPCComp->SimNPCIdentifier = TEXT("TestNPC_Settings");
	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(Character);
	FSGAS_StatConfig HungerCfg;
	HungerCfg.DefaultValue = 100;
	HungerCfg.MaxValue = 200;
	HungerCfg.DecayPerMinute = -60.0f;
	StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);
	NPCComp->StatRegistry = StatReg;
	NPCComp->RegisterComponent();
	NPCComp->InitializeFromRegistry();

	FCGAS_FeatureConfig ScaledSimCfg;
	ScaledSimCfg.bEnableSimGASSimulation = true;
	ScaledSimCfg.GlobalSimDecayRateScale = 2.5f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(ScaledSimCfg);
	TestEqual(TEXT("ComputeRateMultiplier reflects GlobalSimDecayRateScale=2.5"),
		NPCComp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 2.5f);

	FCGAS_FeatureConfig DisabledSimCfg;
	DisabledSimCfg.bEnableSimGASSimulation = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DisabledSimCfg);
	TestEqual(TEXT("ComputeRateMultiplier is 0 when SimGAS simulation disabled"),
		NPCComp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 0.0f);

	// (c) 晋升/降级开关 bEnableSimToFullPromotion
	UCGAS_FullProfile* FullProfile = NewObject<UCGAS_FullProfile>(Character);
	FCGAS_FeatureConfig DisabledPromoCfg;
	DisabledPromoCfg.bEnableSimToFullPromotion = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DisabledPromoCfg);
	TestEqual(TEXT("PromoteSimToFull rejected when bEnableSimToFullPromotion is false"),
		UCGAS_CharacterInitializer::PromoteSimToFull(Character, nullptr, FullProfile),
		ECGAS_InitResult::Failed_MissingProfile);

	FCGAS_FeatureConfig CustomFreqPromoCfg;
	CustomFreqPromoCfg.bEnableSimToFullPromotion = true;
	CustomFreqPromoCfg.PromotedNetUpdateFrequency = 88.0f;
	CustomFreqPromoCfg.DemotedNetUpdateFrequency = 4.0f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(CustomFreqPromoCfg);
	TestEqual(TEXT("PromoteSimToFull succeeds when enabled"),
		UCGAS_CharacterInitializer::PromoteSimToFull(Character, nullptr, FullProfile),
		ECGAS_InitResult::Success);
	TestEqual(TEXT("Actor NetUpdateFrequency set to PromotedNetUpdateFrequency (88Hz)"),
		Character->GetNetUpdateFrequency(), 88.0f);

	UCGAS_SimProfile* SimProfile = NewObject<UCGAS_SimProfile>(Character);
	TestEqual(TEXT("DemoteFullToSim succeeds when enabled"),
		UCGAS_CharacterInitializer::DemoteFullToSim(Character, nullptr, SimProfile),
		ECGAS_InitResult::Success);
	TestEqual(TEXT("Actor NetUpdateFrequency set to DemotedNetUpdateFrequency (4Hz)"),
		Character->GetNetUpdateFrequency(), 4.0f);

	// (d) 服务端 TargetData 反作弊开关 bEnableServerTargetDataValidation
	FHitResult OutOfRangeHit;
	OutOfRangeHit.TraceStart = Character->GetActorLocation();
	OutOfRangeHit.Location = Character->GetActorLocation() + FVector(5000.0f, 0.0f, 0.0f);
	FGameplayAbilityTargetDataHandle TargetDataHandle;
	FGameplayAbilityTargetData_SingleTargetHit* SingleHit = new FGameplayAbilityTargetData_SingleTargetHit(OutOfRangeHit);
	TargetDataHandle.Add(SingleHit);

	FCGAS_FeatureConfig StrictTargetCfg;
	StrictTargetCfg.bEnableServerTargetDataValidation = true;
	StrictTargetCfg.ServerTargetDataRangeTolerance = 50.0f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(StrictTargetCfg);
	TestFalse(TEXT("Out-of-range TargetData rejected when validation enabled"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(TargetDataHandle, Character, 1000.0f, NAME_None, ECC_Visibility));

	FCGAS_FeatureConfig BypassTargetCfg;
	BypassTargetCfg.bEnableServerTargetDataValidation = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(BypassTargetCfg);
	TestTrue(TEXT("Out-of-range TargetData accepted when validation disabled"),
		UCGAS_WaitTargetDataWithTrace::IsReplicatedTargetDataValidForServer(TargetDataHandle, Character, 1000.0f, NAME_None, ECC_Visibility));

	// (e) 持久化存档开关 bEnablePersistence
	FCGAS_AttributeSnapshot Snapshot;
	FCGAS_FeatureConfig DisabledPersistCfg;
	DisabledPersistCfg.bEnablePersistence = false;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DisabledPersistCfg);
	TestFalse(TEXT("CaptureFromASC blocked when bEnablePersistence is false"),
		UCGAS_SaveGame::CaptureFromASC(ASC, Snapshot));
	TestFalse(TEXT("CaptureFromSimComponent blocked when bEnablePersistence is false"),
		UCGAS_SaveGame::CaptureFromSimComponent(NPCComp, Snapshot));

	UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
	TestTrue(TEXT("CaptureFromASC succeeds when bEnablePersistence restored"),
		UCGAS_SaveGame::CaptureFromASC(ASC, Snapshot));
	TestTrue(TEXT("CaptureFromSimComponent succeeds when bEnablePersistence restored"),
		UCGAS_SaveGame::CaptureFromSimComponent(NPCComp, Snapshot));

	return true;
}

/**
 * 4. [CGAS-P1-25 回归测试] 验证 SetRuntimeConfigOverride 传入瞬态预设资产后，
 * 经历 CollectGarbage 回收瞬态资产对象后，运行时配置覆盖依然有效不退回默认值
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_SettingsRuntimePresetSurvivesGCTest,
	"CoreGAS.Settings.RuntimePresetSurvivesGC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SettingsRuntimePresetSurvivesGCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_ScopedConfigOverrideReset ScopeReset;

	TWeakObjectPtr<UCGAS_ConfigDataAsset> WeakPreset;
	{
		UCGAS_ConfigDataAsset* TransientPreset = UCGAS_ConfigDataAsset::MakeRealisticPreset();
		if (!TestNotNull(TEXT("Transient RealisticPreset created"), TransientPreset)) return false;
		WeakPreset = TransientPreset;

		UCGAS_DeveloperSettings::SetRuntimeConfigOverride(TransientPreset);
		TestEqual(TEXT("GlobalDamageScale active immediately before GC"),
			UCGAS_DeveloperSettings::GetActiveConfig().GlobalDamageScale, 1.25f);
		TestEqual(TEXT("GlobalSimDecayRateScale active immediately before GC"),
			UCGAS_DeveloperSettings::GetActiveConfig().GlobalSimDecayRateScale, 1.5f);
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	TestFalse(TEXT("Unreferenced transient preset asset should be collected by GC"), WeakPreset.IsValid());

	const FCGAS_FeatureConfig& ConfigAfterGC = UCGAS_DeveloperSettings::GetActiveConfig();
	TestEqual(TEXT("GlobalDamageScale survives GC via value copy"), ConfigAfterGC.GlobalDamageScale, 1.25f);
	TestEqual(TEXT("GlobalSimDecayRateScale survives GC via value copy"), ConfigAfterGC.GlobalSimDecayRateScale, 1.5f);

	UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
	TestEqual(TEXT("ClearRuntimeConfigOverride restores default GlobalDamageScale"),
		UCGAS_DeveloperSettings::GetActiveConfig().GlobalDamageScale, 1.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
