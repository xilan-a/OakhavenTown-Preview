// Copyright Cooker. All Rights Reserved.
// [Empirical Challenge Test Suite for Milestone 3 - Zone 4 Thresholds, Decay Settlement & HUD Tag Queries]

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Framework/CGAS_ShowcaseCharacter.h"
#include "UI/SCGAS_ShowcaseConsoleUI.h"
#include "UI/SCGAS_ShowcaseHUD.h"
#include "Types/CGAS_Tags.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_StatRegistry.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/CGAS_AbilitySystemComponent.h"

// -----------------------------------------------------------------------------
// Challenge 1: Zone 4 Threshold Math & Hysteresis Deadzone (45 / 55 / 65)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_Zone4ThresholdHysteresisTest,
	"CoreGAS.M3Challenge.Showcase.Zone4ThresholdHysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_Zone4ThresholdHysteresisTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should spawn"), Arch)) return false;

	Arch->DispatchBeginPlay();

	ACGAS_ShowcaseDummy* Dummy4C = nullptr;
	for (TActorIterator<ACGAS_ShowcaseDummy> It(World); It; ++It)
	{
		if (It->DummyZoneTag == FName(TEXT("Dummy4C")))
		{
			Dummy4C = *It;
			break;
		}
	}
	if (!TestNotNull(TEXT("Dummy4C must exist in Zone 4"), Dummy4C)) return false;

	USGAS_NPCComponent* Comp = Dummy4C->GetShowcaseNPCComponent();
	if (!TestNotNull(TEXT("Dummy4C must have USGAS_NPCComponent"), Comp)) return false;

	// 1. Initial State: Hunger = 100, not hungry
	TestEqual(TEXT("Initial Satiety is 100"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestFalse(TEXT("Initially Sim.State.Hungry is false"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 2. Set Satiety = 55 (Within deadzone (50, 60] while currently NOT hungry)
	Arch->ExecuteZone4_SetSatiety(55.f);
	TestEqual(TEXT("Satiety set to 55"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
	TestFalse(TEXT("In deadzone (50, 60], hunger does not flicker on prematurely"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 3. Set Satiety = 45 (<= 50, triggers Sim.State.Hungry)
	Arch->ExecuteZone4_SetSatiety(45.f);
	TestEqual(TEXT("Satiety set to 45"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(45));
	TestTrue(TEXT("Satiety <= 50 triggers Sim.State.Hungry"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 4. Set Satiety = 55 (Within deadzone (50, 60] while currently hungry)
	Arch->ExecuteZone4_SetSatiety(55.f);
	TestEqual(TEXT("Satiety set to 55"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
	TestTrue(TEXT("In deadzone (50, 60], hunger is held without flickering off"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 5. Set Satiety = 60 (Boundary condition: 60 is upper bound of deadzone, still <= ExitThreshold 60)
	Arch->ExecuteZone4_SetSatiety(60.f);
	TestEqual(TEXT("Satiety set to 60"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));
	TestTrue(TEXT("Satiety = 60 is still hungry (ExitThreshold is > 60 to clear)"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 6. Set Satiety = 65 (> 60, clears Sim.State.Hungry)
	Arch->ExecuteZone4_SetSatiety(65.f);
	TestEqual(TEXT("Satiety set to 65"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(65));
	TestFalse(TEXT("Satiety > 60 clears Sim.State.Hungry"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	// 7. Set Satiety = 55 again (Within deadzone (50, 60] while currently NOT hungry)
	Arch->ExecuteZone4_SetSatiety(55.f);
	TestEqual(TEXT("Satiety set to 55"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
	TestFalse(TEXT("In deadzone (50, 60], cleared state is held without flickering on"), Comp->HasTag(CGAS_Tags::Sim::State::Hungry));

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 2: Zone 4 Historical Decay Settlement Before Mutation
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_Zone4DecaySettlementTest,
	"CoreGAS.M3Challenge.Showcase.Zone4DecaySettlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_Zone4DecaySettlementTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should spawn"), Arch)) return false;

	Arch->DispatchBeginPlay();

	ACGAS_ShowcaseDummy* Dummy4D = nullptr;
	for (TActorIterator<ACGAS_ShowcaseDummy> It(World); It; ++It)
	{
		if (It->DummyZoneTag == FName(TEXT("Dummy4D")))
		{
			Dummy4D = *It;
			break;
		}
	}
	if (!TestNotNull(TEXT("Dummy4D must exist in Zone 4"), Dummy4D)) return false;

	USGAS_NPCComponent* Comp = Dummy4D->GetShowcaseNPCComponent();
	if (!TestNotNull(TEXT("Dummy4D must have USGAS_NPCComponent"), Comp)) return false;

	// [P1-48 Fix] 即使在 PIE 启动前 20 秒 (SimTime == 0.0)，ExecuteZone4_TestSettleDecay 也必须自动安全推进时钟完成结清
	USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (Sim) Sim->SetCurrentSimTime(0.0);

	// Execute decay settlement test
	// Initial: Satiety=100, DecayRate=-120/min (-2/s), 20s dormant -> settles -40 to 60 -> AddStat(-15) -> 45
	Arch->ExecuteZone4_TestSettleDecay();

	const uint8 FinalHunger = Comp->GetStat(ESGAS_Stat::Hunger);
	TestEqual(TEXT("Dummy4D hunger after decay settlement (-40) and mutation (-15) must equal 45"), FinalHunger, static_cast<uint8>(45));

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 3: HUD Inspected Target Tag Query Validity & Value Matching
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_HUDTagQueryTest,
	"CoreGAS.M3Challenge.Showcase.HUDTagQueryAndValueMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_HUDTagQueryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Verify that all 5 HUD attribute tags are valid and non-empty
	const FGameplayTag HealthTag = CGAS_Tags::Attribute::Vital::Health;
	TestTrue(TEXT("Health tag must be valid"), HealthTag.IsValid());
	TestEqual(TEXT("Health tag name must match Attribute.Vital.Health"),
		HealthTag.GetTagName(), FName(TEXT("Attribute.Vital.Health")));

	const FGameplayTag MaxHealthTag = CGAS_Tags::Attribute::Vital::MaxHealth;
	TestTrue(TEXT("MaxHealth tag must be valid"), MaxHealthTag.IsValid());
	TestEqual(TEXT("MaxHealth tag name must match Attribute.Vital.MaxHealth"),
		MaxHealthTag.GetTagName(), FName(TEXT("Attribute.Vital.MaxHealth")));

	const FGameplayTag ShieldTag = CGAS_Tags::Attribute::Vital::Shield;
	TestTrue(TEXT("Shield tag must be valid"), ShieldTag.IsValid());
	TestEqual(TEXT("Shield tag name must match Attribute.Vital.Shield"),
		ShieldTag.GetTagName(), FName(TEXT("Attribute.Vital.Shield")));

	const FGameplayTag ArmorTag = CGAS_Tags::Attribute::Combat::Armor;
	TestTrue(TEXT("Armor tag must be valid"), ArmorTag.IsValid());
	TestEqual(TEXT("Armor tag name must match Attribute.Combat.Armor"),
		ArmorTag.GetTagName(), FName(TEXT("Attribute.Combat.Armor")));

	const FGameplayTag MoveSpeedTag = CGAS_Tags::Attribute::Movement::MoveSpeed;
	TestTrue(TEXT("MoveSpeed tag must be valid"), MoveSpeedTag.IsValid());
	TestEqual(TEXT("MoveSpeed tag name must match Attribute.Movement.MoveSpeed"),
		MoveSpeedTag.GetTagName(), FName(TEXT("Attribute.Movement.MoveSpeed")));

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry;
	TestTrue(TEXT("Sim Hungry tag must be valid"), HungryTag.IsValid());
	TestEqual(TEXT("Sim Hungry tag name must match Sim.State.Hungry"),
		HungryTag.GetTagName(), FName(TEXT("Sim.State.Hungry")));

	// 2. Spawn World and test AttributeSource queries
	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should spawn"), Arch)) return false;
	Arch->DispatchBeginPlay();

	// 2a. FullGAS Dummy Attribute Source Verification
	ACGAS_ShowcaseDummy* FullDummy = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("FullDummy should spawn"), FullDummy)) return false;

	FullDummy->DummyPreset = ECGAS_DummyPreset::Full_VitalAndMeta;
	FullDummy->InitialHealth = 100.f;
	FullDummy->InitialMaxHealth = 100.f;
	FullDummy->InitialShield = 50.f;
	FullDummy->InitialMaxShield = 100.f;
	FullDummy->InitialArmor = 20.f;
	FullDummy->InitialMoveSpeed = 600.f;
	FullDummy->ApplyPresetConfig();

	TScriptInterface<ICGAS_AttributeSource> FullSourceInterface = UCGAS_AttributeLibrary::FindAttributeSource(FullDummy);
	ICGAS_AttributeSource* FullSource = FullSourceInterface.GetInterface();
	if (!TestNotNull(TEXT("FullSource interface must be resolved"), FullSource)) return false;

	float HealthVal = 0.f, MaxHealthVal = 0.f, ShieldVal = 0.f, ArmorVal = 0.f, MoveSpeedVal = 0.f;
	TestTrue(TEXT("Query Health on FullDummy"), FullSource->GetAttributeValue(CGAS_Tags::Attribute::Vital::Health, HealthVal));
	TestEqual(TEXT("Health matches ASC"), HealthVal, 100.f);

	TestTrue(TEXT("Query MaxHealth on FullDummy"), FullSource->GetAttributeValue(CGAS_Tags::Attribute::Vital::MaxHealth, MaxHealthVal));
	TestEqual(TEXT("MaxHealth matches ASC"), MaxHealthVal, 100.f);

	TestTrue(TEXT("Query Shield on FullDummy"), FullSource->GetAttributeValue(CGAS_Tags::Attribute::Vital::Shield, ShieldVal));
	TestEqual(TEXT("Shield matches ASC"), ShieldVal, 50.f);

	TestTrue(TEXT("Query Armor on FullDummy"), FullSource->GetAttributeValue(CGAS_Tags::Attribute::Combat::Armor, ArmorVal));
	TestEqual(TEXT("Armor matches ASC"), ArmorVal, 20.f);

	TestTrue(TEXT("Query MoveSpeed on FullDummy"), FullSource->GetAttributeValue(CGAS_Tags::Attribute::Movement::MoveSpeed, MoveSpeedVal));
	TestEqual(TEXT("MoveSpeed matches ASC"), MoveSpeedVal, 600.f);

	// Add State.Dead to test badge rendering
	UAbilitySystemComponent* FullASC = FullDummy->GetAbilitySystemComponent();
	if (TestNotNull(TEXT("FullDummy ASC must be valid"), FullASC))
	{
		FullASC->AddLooseGameplayTag(CGAS_Tags::State::Dead);
		TestTrue(TEXT("FullSource HasStateTag Dead"), FullSource->HasStateTag(CGAS_Tags::State::Dead));
	}

	// 2b. SimGAS Dummy Component Attribute Source Verification
	ACGAS_ShowcaseDummy* SimDummy = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(200.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("SimDummy should spawn"), SimDummy)) return false;

	SimDummy->DummyPreset = ECGAS_DummyPreset::Sim_StandardCitizen;
	SimDummy->ApplyPresetConfig();

	USGAS_NPCComponent* SimComp = SimDummy->GetShowcaseNPCComponent();
	if (!TestNotNull(TEXT("SimDummy NPCComponent must be valid"), SimComp)) return false;

	SimComp->StatRegistry = Arch->GetShowcaseStatRegistry();

	// Test ICGAS_AttributeSource interface implemented by USGAS_NPCComponent directly
	ICGAS_AttributeSource* SimSource = SimComp;
	float SimHealthVal = 0.f, SimMaxHealthVal = 0.f;
	TestTrue(TEXT("Query Health on SimDummy via SimComp"), SimSource->GetAttributeValue(CGAS_Tags::Attribute::Vital::Health, SimHealthVal));
	TestEqual(TEXT("Sim Health matches NPCComponent Health"), SimHealthVal, static_cast<float>(SimComp->GetStat(ESGAS_Stat::Health)));

	TestTrue(TEXT("Query MaxHealth on SimDummy via SimComp"), SimSource->GetAttributeValue(CGAS_Tags::Attribute::Vital::MaxHealth, SimMaxHealthVal));
	TestEqual(TEXT("Sim MaxHealth matches NPCComponent MaxHealth"), SimMaxHealthVal, static_cast<float>(SimComp->ResolveMaxValue(ESGAS_Stat::Health)));

	TestEqual(TEXT("Sim Hunger stat is 100"), SimComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestEqual(TEXT("Sim Energy stat is 80"), SimComp->GetStat(ESGAS_Stat::Energy), static_cast<uint8>(80));
	TestEqual(TEXT("Sim Mood stat is 70"), SimComp->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(70));

	// 3. Test SCGAS_ShowcaseHUD inspected target text rendering
	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);

	TSharedRef<SCGAS_ShowcaseHUD> HUD = SNew(SCGAS_ShowcaseHUD).PlayerController(PC);

	// 3a. Inspect FullDummy
	HUD->SetInspectedActor(FullDummy);
	const FString FullText = HUD->GetInspectedTargetText().ToString();
	TestTrue(TEXT("HUD displays Health correctly"), FullText.Contains(TEXT("生命: 100.0 / 100.0")));
	TestTrue(TEXT("HUD displays Shield correctly"), FullText.Contains(TEXT("护盾: 50.0")));
	TestTrue(TEXT("HUD displays Armor correctly"), FullText.Contains(TEXT("护甲: 20.0")));
	TestTrue(TEXT("HUD displays MoveSpeed correctly"), FullText.Contains(TEXT("移速: 600")));
	TestTrue(TEXT("HUD displays Dead badge"), FullText.Contains(TEXT("[💀 已死亡]")));

	// 3b. Inspect SimDummy
	HUD->SetInspectedActor(SimDummy);
	const FString SimText = HUD->GetInspectedTargetText().ToString();
	TestTrue(TEXT("HUD displays SimGAS section"), SimText.Contains(TEXT("SimGAS轻量模拟:")));
	TestTrue(TEXT("HUD displays Sim stats correctly"), SimText.Contains(TEXT("饱食: 100 | 活力: 80 | 心情: 70")));

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 4: Server RPC Routing & Role Dispatch in ExecuteShowcaseCommand
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_ServerRPCAndRoutingTest,
	"CoreGAS.M3Challenge.Showcase.ServerRPCAndRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_ServerRPCAndRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;
	World->InitializeActorsForPlay(FURL());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. Spawning PlayerController and LevelArchitect
	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ShowcasePlayerController should spawn"), PC)) return false;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should spawn"), Arch)) return false;
	Arch->DispatchBeginPlay();

	// 2. Server RPC Validation (Server_ExecuteShowcaseCommand_Validate)
	TestFalse(TEXT("NAME_None command validation fails"), PC->Server_ExecuteShowcaseCommand_Validate(NAME_None, 0.f));
	TestFalse(TEXT("Default FName() validation fails"), PC->Server_ExecuteShowcaseCommand_Validate(FName(), 1.f));
	TestTrue(TEXT("Zone0_SetSimDilation validation succeeds"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone0_SetSimDilation")), 5.f));
	TestTrue(TEXT("Zone4_SetSatiety validation succeeds"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone4_SetSatiety")), 45.f));
	TestTrue(TEXT("RunAllQATests validation succeeds"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("RunAllQATests")), 0.f));

	// 3. Null Guard in ExecuteShowcaseCommand
	TSharedRef<SCGAS_ShowcaseConsoleUI> NullPCUI = SNew(SCGAS_ShowcaseConsoleUI).PlayerController(nullptr);
	NullPCUI->ExecuteShowcaseCommand(FName(TEXT("Zone0_ToggleSimPause")), 0.f);
	TestTrue(TEXT("Calling ExecuteShowcaseCommand with null PC does not crash"), true);

	// 4. Server Authority Routing in ExecuteShowcaseCommand
	TSharedRef<SCGAS_ShowcaseConsoleUI> ConsoleUI = SNew(SCGAS_ShowcaseConsoleUI).PlayerController(PC);
	PC->SetShowcaseConsoleUIForTesting(ConsoleUI);

	// Role: Authority
	PC->SetRole(ROLE_Authority);
	TestTrue(TEXT("PC has authority"), PC->HasAuthority());

	// Execute via ConsoleUI helper: should invoke Server_ExecuteShowcaseCommand_Implementation
	ConsoleUI->ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 5.0f);

	USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (TestNotNull(TEXT("SimSubsystem must exist"), Sim))
	{
		TestEqual(TEXT("SimTime dilation updated to 5.0x via authoritative command"), Sim->GetTimeDilation(), 5.0f);
	}
	TestTrue(TEXT("Action feedback recorded 5.0x"), Arch->GetLastActionFeedback().Contains(TEXT("5.0x")));

	// 5. Client Proxy Routing Simulation
	PC->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("PC is client proxy (no authority)"), PC->HasAuthority());

	// Calling ExecuteShowcaseCommand on client calls Server_ExecuteShowcaseCommand (which without net driver does nothing locally)
	ConsoleUI->ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 20.0f);
	if (Sim)
	{
		TestEqual(TEXT("Client proxy does not execute local state change without authority"), Sim->GetTimeDilation(), 5.0f);
	}

	// 6. Zone 3 Q-Heal Skill Forwarding
	PC->SetRole(ROLE_Authority);
	ACGAS_ShowcaseCharacter* Char = World->SpawnActor<ACGAS_ShowcaseCharacter>(
		ACGAS_ShowcaseCharacter::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Character should spawn"), Char)) return false;
	PC->Possess(Char);

	// Validate skill RPC
	FHitResult DummyHit;
	TestTrue(TEXT("Skill 2 (SelfHeal) validation succeeds"), PC->Server_PerformPlayerSkill_Validate(2, DummyHit));
	TestFalse(TEXT("Skill 99 validation fails"), PC->Server_PerformPlayerSkill_Validate(99, DummyHit));

	// Test SelfHeal execution on authority
	if (UAbilitySystemComponent* ASC = Char->GetAbilitySystemComponent())
	{
		ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 50.0f);
		ASC->SetNumericAttributeBase(UCGAS_ResourceSet::GetStaminaAttribute(), 20.0f);

		// Execute skill 2 implementation
		PC->Server_PerformPlayerSkill_Implementation(2, DummyHit);

		const float HealthAfter = ASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
		const float StaminaAfter = ASC->GetNumericAttribute(UCGAS_ResourceSet::GetStaminaAttribute());
		TestEqual(TEXT("Stamina restored to 100 after SelfHeal"), StaminaAfter, 100.0f);
		TestTrue(TEXT("Health increased after SelfHeal (+40 magnitude)"), HealthAfter > 50.0f);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 5: Exhaustive Command Switchboard Dispatch
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_CommandSwitchboardTest,
	"CoreGAS.M3Challenge.Showcase.CommandSwitchboard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_CommandSwitchboardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("PlayerController should spawn"), PC)) return false;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should spawn"), Arch)) return false;
	Arch->DispatchBeginPlay();

	// Test all 38 commands in switchboard
	const TArray<FName> AllCommands = {
		FName(TEXT("Zone0_ToggleSimPause")),
		FName(TEXT("Zone0_SetSimDilation")),
		FName(TEXT("Zone0_SetTemperature")),
		FName(TEXT("RunAllQATests")),
		FName(TEXT("Zone1_DoubleMaxHealth")),
		FName(TEXT("Zone1_ReduceMaxHealth")),
		FName(TEXT("Zone1_CheckBuffBake")),
		FName(TEXT("Zone1_BoostMoveSpeed")),
		FName(TEXT("Zone1_ResetMoveSpeed")),
		FName(TEXT("Zone1_SetDummyHealth")),
		FName(TEXT("Zone1_SetDummyMaxHealth")),
		FName(TEXT("Zone1_SetDummyMoveSpeed")),
		FName(TEXT("Zone2_ApplyShieldAbsorbDamage")),
		FName(TEXT("Zone2_ApplyPierceDamage")),
		FName(TEXT("Zone2_ApplyCritDamage")),
		FName(TEXT("Zone2_ResetDummy2A")),
		FName(TEXT("Zone2_ToggleInvincible")),
		FName(TEXT("Zone2_SetDummyShield")),
		FName(TEXT("Zone2_SetDummyArmor")),
		FName(TEXT("Zone3_ToggleBlockerWall")),
		FName(TEXT("Zone3_SimulateLegitHit")),
		FName(TEXT("Zone3_SimulateCheatPacket")),
		FName(TEXT("Zone4_DeltaSatiety")),
		FName(TEXT("Zone4_TestMutexTags")),
		FName(TEXT("Zone4_TestSettleDecay")),
		FName(TEXT("Zone4_SetSatiety")),
		FName(TEXT("Zone4_SetEnergy")),
		FName(TEXT("Zone4_SetMood")),
		FName(TEXT("Zone5_PromoteGuard")),
		FName(TEXT("Zone5_ReloadSchema")),
		FName(TEXT("Zone5_TestFallbackHealth")),
		FName(TEXT("Zone6_SaveFullGAS")),
		FName(TEXT("Zone6_SaveSimGAS")),
		FName(TEXT("Zone6_LoadV1ToV2")),
		FName(TEXT("Zone7_SpawnCrowd")),
		FName(TEXT("Zone7_ChaosUnregister")),
		FName(TEXT("Zone7_ClearCrowd")),
		FName(TEXT("ResetAllShowcaseEntities"))
	};

	for (const FName& Cmd : AllCommands)
	{
		TestTrue(FString::Printf(TEXT("Validate command %s"), *Cmd.ToString()),
			PC->Server_ExecuteShowcaseCommand_Validate(Cmd, 1.0f));

		// [P1-51 Fix] 每条命令执行前清空 LastActionFeedback，杜绝历史残留反馈造成假阳性
		Arch->ClearLastActionFeedbackForTesting();

		// Execute implementation
		PC->Server_ExecuteShowcaseCommand_Implementation(Cmd, 1.0f);
		TestFalse(FString::Printf(TEXT("Command %s must actively write non-empty feedback"), *Cmd.ToString()),
			Arch->GetLastActionFeedback().IsEmpty());
	}

	// 校验 RunAllQATests 全部 24 项真实运行并通过
	TestEqual(TEXT("RunAllQATests populated 24 records"), Arch->GetLatestQARecords().Num(), 24);
	for (const FCGAS_QATestRecord& Rec : Arch->GetLatestQARecords())
	{
		TestTrue(FString::Printf(TEXT("Real QA %s (%s) must pass: %s"), *Rec.TestId, *Rec.Title, *Rec.ActualDesc), Rec.bPassed);
	}

	// [P1-48 Fix] 校验非法参数被 _Validate 拦截
	TestFalse(TEXT("Zone7_SpawnCrowd > 2000 must fail validation"),
		PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone7_SpawnCrowd")), 10000.0f));
	TestFalse(TEXT("NaN Param must fail validation"),
		PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone0_SetSimDilation")), NAN));

	// Unknown command safe fallthrough
	Arch->ClearLastActionFeedbackForTesting();
	PC->Server_ExecuteShowcaseCommand_Implementation(FName(TEXT("NonExistent_Command_999")), 0.f);
	TestTrue(TEXT("Unknown command leaves feedback empty"), Arch->GetLastActionFeedback().IsEmpty());

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 6: Client Proxy Dummy Resolution & Tag Independence in UpdateCachedActiveZoneDummies
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M3Challenge_DummyResolutionTest,
	"CoreGAS.M3Challenge.Showcase.DummyResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M3Challenge_DummyResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("PlayerController should spawn"), PC)) return false;

	TSharedRef<SCGAS_ShowcaseConsoleUI> ConsoleUI = SNew(SCGAS_ShowcaseConsoleUI).PlayerController(PC);
	PC->SetShowcaseConsoleUIForTesting(ConsoleUI);

	// Spawn client dummy proxies with empty AActor::Tags
	ACGAS_ShowcaseDummy* Dummy2A = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy2A should spawn"), Dummy2A)) return false;
	Dummy2A->Tags.Empty();
	Dummy2A->DummyZoneTag = FName(TEXT("Dummy2A"));

	ACGAS_ShowcaseDummy* Dummy2B_1 = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(200.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy2B_1 should spawn"), Dummy2B_1)) return false;
	Dummy2B_1->Tags.Empty();
	Dummy2B_1->DummyZoneTag = FName(TEXT("Dummy2B_1"));

	// Legacy dummy: empty DummyZoneTag, legacy Tags
	ACGAS_ShowcaseDummy* Dummy2D = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(300.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy2D should spawn"), Dummy2D)) return false;
	Dummy2D->DummyZoneTag = NAME_None;
	Dummy2D->Tags.Empty();
	Dummy2D->Tags.Add(FName(TEXT("Dummy2D_1")));

	// Zone 4 dummy: empty Tags
	ACGAS_ShowcaseDummy* Dummy4A = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(400.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy4A should spawn"), Dummy4A)) return false;
	Dummy4A->Tags.Empty();
	Dummy4A->DummyZoneTag = FName(TEXT("Dummy4A"));

	// Zone 7 dummy: empty Tags
	ACGAS_ShowcaseDummy* Dummy7A = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(500.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy7A should spawn"), Dummy7A)) return false;
	Dummy7A->Tags.Empty();
	Dummy7A->DummyZoneTag = FName(TEXT("Dummy7A_Left"));

	// 1. Select Zone 2
	ConsoleUI->SelectZone(2);
	TestEqual(TEXT("ConsoleUI ActiveZoneIndex is 2"), ConsoleUI->GetActiveZoneIndex(), 2);
	TestEqual(TEXT("Zone 2 caches exactly 3 dummies"), ConsoleUI->CachedActiveZoneDummies.Num(), 3);
	TestTrue(TEXT("Zone 2 contains Dummy2A (via replicated DummyZoneTag with empty Tags)"),
		ConsoleUI->CachedActiveZoneDummies.Contains(Dummy2A));
	TestTrue(TEXT("Zone 2 contains Dummy2B_1 (via replicated DummyZoneTag with empty Tags)"),
		ConsoleUI->CachedActiveZoneDummies.Contains(Dummy2B_1));
	TestTrue(TEXT("Zone 2 contains Dummy2D (via backward compatible Tags fallback)"),
		ConsoleUI->CachedActiveZoneDummies.Contains(Dummy2D));
	TestFalse(TEXT("Zone 2 does not contain Dummy4A"), ConsoleUI->CachedActiveZoneDummies.Contains(Dummy4A));
	TestFalse(TEXT("Zone 2 does not contain Dummy7A"), ConsoleUI->CachedActiveZoneDummies.Contains(Dummy7A));

	FText TelemetryZ2 = ConsoleUI->GetActiveZoneLiveTelemetryText();
	TestFalse(TEXT("Zone 2 telemetry is not empty"), TelemetryZ2.IsEmpty());

	// 2. Select Zone 4
	ConsoleUI->SelectZone(4);
	TestEqual(TEXT("ConsoleUI ActiveZoneIndex is 4"), ConsoleUI->GetActiveZoneIndex(), 4);
	TestEqual(TEXT("Zone 4 caches exactly 1 dummy"), ConsoleUI->CachedActiveZoneDummies.Num(), 1);
	TestTrue(TEXT("Zone 4 contains Dummy4A"), ConsoleUI->CachedActiveZoneDummies.Contains(Dummy4A));
	TestFalse(TEXT("Zone 4 does not contain Dummy2A"), ConsoleUI->CachedActiveZoneDummies.Contains(Dummy2A));

	// 3. Select Zone 7
	ConsoleUI->SelectZone(7);
	TestEqual(TEXT("ConsoleUI ActiveZoneIndex is 7"), ConsoleUI->GetActiveZoneIndex(), 7);
	TestEqual(TEXT("Zone 7 caches exactly 1 dummy"), ConsoleUI->CachedActiveZoneDummies.Num(), 1);
	TestTrue(TEXT("Zone 7 contains Dummy7A"), ConsoleUI->CachedActiveZoneDummies.Contains(Dummy7A));

	// 4. Select Zone 0 (no dummies in Zone 0)
	ConsoleUI->SelectZone(0);
	TestEqual(TEXT("Zone 0 caches 0 dummies"), ConsoleUI->CachedActiveZoneDummies.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
