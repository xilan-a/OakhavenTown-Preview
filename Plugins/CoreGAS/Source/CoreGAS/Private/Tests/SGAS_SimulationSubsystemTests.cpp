// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/CGAS_TestScaffold.h"
#include "Actors/SGAS_NPCPawn.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Ports/SGAS_TimeProvider.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_Tags.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"

namespace SGAS_Test
{
	static FCGAS_FeatureConfig MakeDefaultSimConfig()
	{
		FCGAS_FeatureConfig Cfg;
		Cfg.bEnableSimGASSimulation = true;
		Cfg.SimSimulationInterval = 1.0f;
		Cfg.SimNumBuckets = 10;
		Cfg.GlobalSimDecayRateScale = 1.0f;
		Cfg.bEnableSimLOD = true;
		Cfg.SimLOD0MaxDistance = 2000.0f;
		Cfg.SimLOD1MaxDistance = 6000.0f;
		Cfg.SimLODCheckInterval = 1.0f;
		Cfg.bEnableSimClientExtrapolation = true;
		return Cfg;
	}

	struct FSGAS_ScopedFeatureConfig
	{
		explicit FSGAS_ScopedFeatureConfig(const FCGAS_FeatureConfig& InConfig = MakeDefaultSimConfig())
		{
			UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		void Apply(const FCGAS_FeatureConfig& InConfig)
		{
			UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		~FSGAS_ScopedFeatureConfig()
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		}

		FSGAS_ScopedFeatureConfig(const FSGAS_ScopedFeatureConfig&) = delete;
		FSGAS_ScopedFeatureConfig& operator=(const FSGAS_ScopedFeatureConfig&) = delete;
	};

	static USGAS_StatRegistry* CreateHungerStatRegistry(UWorld* World, uint8 MaxValue, uint8 DefaultValue, float DecayPerMinute)
	{
		USGAS_StatRegistry* Reg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
		if (!Reg) return nullptr;

		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = MaxValue;
		Cfg.DefaultValue = DefaultValue;
		Cfg.DecayPerMinute = DecayPerMinute;
		Reg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
		return Reg;
	}

	static USGAS_TagRegistry* CreateSingleTagRegistry(UWorld* World, const FGameplayTag& Tag)
	{
		USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
		if (!TagReg) return nullptr;

		TagReg->TagBindings.Reset();
		FSGAS_TagBinding Binding;
		Binding.Tag = Tag;
		Binding.Bit = 0;
		TagReg->TagBindings.Add(Binding);
		TagReg->RebuildRuntimeCache();
		return TagReg;
	}

	static bool BuildHostedComponent(UWorld* World, USGAS_StatRegistry* SharedRegistry, AActor*& OutActor,
		USGAS_NPCComponent*& OutComp, USGAS_StatRegistry*& OutRegistry)
	{
		if (!World) return false;

		OutActor = World->SpawnActor<AActor>();
		if (!OutActor) return false;
		OutActor->SetRole(ROLE_Authority);

		OutComp = FCGAS_TestScaffold::AddSimNPCComponent(OutActor);
		if (!OutComp) return false;

		OutRegistry = SharedRegistry ? SharedRegistry : FCGAS_TestScaffold::CreateTransientStatRegistry(World);
		if (!OutRegistry) return false;

		OutComp->StatRegistry = OutRegistry;
		return true;
	}

	static ASGAS_NPCPawn* SpawnPositionedNPCPawn(UWorld* World, const FVector& Location, USGAS_StatRegistry* StatReg = nullptr)
	{
		if (!World) return nullptr;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>(ASGAS_NPCPawn::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
		if (!Pawn) return nullptr;

		Pawn->SetRole(ROLE_Authority);
		if (USGAS_NPCComponent* Comp = Pawn->GetSGASComponent())
		{
			if (StatReg)
			{
				Comp->StatRegistry = StatReg;
				Comp->InitializeFromRegistry();
			}
		}
		return Pawn;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_DecayApplyTest,
	"CoreGAS.SimGAS.Decay.ApplyDecay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_DecayApplyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	AActor* Actor = nullptr;
	USGAS_NPCComponent* Comp = nullptr;
	USGAS_StatRegistry* Reg = nullptr;
	if (!TestTrue(TEXT("Hosted component built"), SGAS_Test::BuildHostedComponent(WorldScope, nullptr, Actor, Comp, Reg))) return false;

	// Hunger: max=200, default=100, decay = -60/min => -1/sec.
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 100;
		Cfg.DecayPerMinute = -60.f;
		Reg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
	}
	// Mood: zero decay -> must remain untouched.
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 80;
		Cfg.DecayPerMinute = 0.f;
		Reg->StatConfigs.Add(ESGAS_Stat::Mood, Cfg);
	}

	Comp->InitializeFromRegistry();
	TestEqual(TEXT("Hunger init"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestEqual(TEXT("Mood init"), Comp->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(80));

	// 60 ticks of 1 second @ -1/sec -> Hunger = 100 - 60 = 40.
	for (int32 i = 0; i < 60; ++i)
	{
		Comp->ApplyDecay(1.f);
	}
	TestEqual(TEXT("Hunger after 60s of -1/s"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(40));
	TestEqual(TEXT("Mood untouched"), Comp->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(80));

	// Sub-byte rate: -0.5/min over 4 minutes (240s) at 1s steps.
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 100;
		Cfg.DecayPerMinute = -0.5f;
		Reg->StatConfigs.Add(ESGAS_Stat::Energy, Cfg);
	}
	Comp->SetStat(ESGAS_Stat::Energy, 100);
	for (int32 i = 0; i < 240; ++i)
	{
		Comp->ApplyDecay(1.f);
	}
	const uint8 EnergyAfter = Comp->GetStat(ESGAS_Stat::Energy);
	TestTrue(
		FString::Printf(TEXT("Energy after 240s of -0.5/min in [97,99] (got %u)"), EnergyAfter),
		EnergyAfter >= 97 && EnergyAfter <= 99);

	// bAutoSimulate=false should freeze the component.
	Comp->bAutoSimulate = false;
	const uint8 FrozenBefore = Comp->GetStat(ESGAS_Stat::Hunger);
	for (int32 i = 0; i < 30; ++i)
	{
		Comp->ApplyDecay(1.f);
	}
	TestEqual(TEXT("bAutoSimulate=false freezes"), Comp->GetStat(ESGAS_Stat::Hunger), FrozenBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimulationSubsystemRegistryTest,
	"CoreGAS.SimGAS.Decay.SubsystemRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimulationSubsystemRegistryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	AActor* Actor = nullptr;
	USGAS_NPCComponent* Comp = nullptr;
	if (!TestTrue(TEXT("Hosted component built"), SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg))) return false;
	Comp->InitializeFromRegistry();

	// Register/unregister bookkeeping.
	TestEqual(TEXT("Initially empty"), Sim->GetRegisteredComponentCount(), 0);
	Sim->RegisterComponent(Comp);
	TestEqual(TEXT("After register count=1"), Sim->GetRegisteredComponentCount(), 1);
	Sim->RegisterComponent(Comp); // dedupe
	TestEqual(TEXT("Re-register no-op"), Sim->GetRegisteredComponentCount(), 1);

	for (int32 i = 0; i < 30; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("Hunger 100 - 30 = 70"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(70));

	Sim->UnregisterComponent(Comp);
	TestEqual(TEXT("Unregistered"), Sim->GetRegisteredComponentCount(), 0);

	const uint8 PreTick = Comp->GetStat(ESGAS_Stat::Hunger);
	for (int32 i = 0; i < 10; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("Unregistered stays still"), Comp->GetStat(ESGAS_Stat::Hunger), PreTick);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimulationSubsystemStressTest,
	"CoreGAS.SimGAS.Decay.Stress100Components",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimulationSubsystemStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	constexpr int32 N = 100;
	TArray<USGAS_NPCComponent*> Comps;
	Comps.Reserve(N);

	for (int32 i = 0; i < N; ++i)
	{
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Comp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg)) return false;
		Comp->InitializeFromRegistry();
		Sim->RegisterComponent(Comp);
		Comps.Add(Comp);
	}

	TestEqual(TEXT("100 components registered"), Sim->GetRegisteredComponentCount(), N);

	for (int32 i = 0; i < 30; ++i)
	{
		Sim->TickSimulation(1.f);
	}

	for (int32 i = 0; i < N; ++i)
	{
		TestEqual(FString::Printf(TEXT("Comp[%d] Hunger == 70"), i),
			Comps[i]->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(70));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TimeSlicingTest,
	"CoreGAS.SimGAS.Scheduling.TimeSlicing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TimeSlicingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	constexpr int32 TotalComponents = 50;
	TArray<USGAS_NPCComponent*> Comps;
	Comps.Reserve(TotalComponents);

	for (int32 i = 0; i < TotalComponents; ++i)
	{
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Comp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg)) return false;
		Comp->InitializeFromRegistry();
		Sim->RegisterComponent(Comp);
		Comps.Add(Comp);
	}

	TestEqual(TEXT("50 components registered"), Sim->GetRegisteredComponentCount(), TotalComponents);

	// Tick 1 slice (0.1s DeltaSeconds, 10 buckets => 5 components per bucket).
	Sim->TickSimulationSliced(0.1f);
	TestEqual(TEXT("Processed 1/10th batch (5 items) in slice 0"), Sim->GetLastFrameProcessedCount(), 5);
	TestEqual(TEXT("Next bucket is 1"), Sim->GetCurrentBucketIndex(), 1);

	for (int32 i = 1; i < 10; ++i)
	{
		Sim->TickSimulationSliced(0.1f);
		TestEqual(FString::Printf(TEXT("Slice %d processed 5 items"), i), Sim->GetLastFrameProcessedCount(), 5);
	}

	for (int32 i = 10; i < 20; ++i)
	{
		Sim->TickSimulationSliced(0.1f);
		TestEqual(FString::Printf(TEXT("Slice %d processed 5 items"), i), Sim->GetLastFrameProcessedCount(), 5);
	}

	for (int32 i = 0; i < TotalComponents; ++i)
	{
		const uint8 HungerVal = Comps[i]->GetStat(ESGAS_Stat::Hunger);
		TestTrue(FString::Printf(TEXT("Comp[%d] Hunger decayed (got %u <= 99)"), i, HungerVal), HungerVal <= 99);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_TimeDilationAndPauseTest,
	"CoreGAS.SimGAS.Scheduling.TimeDilationAndPause",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_TimeDilationAndPauseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	AActor* Actor = nullptr;
	USGAS_NPCComponent* Comp = nullptr;
	if (!TestTrue(TEXT("Hosted component built"), SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg))) return false;
	Comp->InitializeFromRegistry();
	Sim->RegisterComponent(Comp);

	// Test 1: Pause.
	Sim->SetPaused(true);
	TestTrue(TEXT("IsPaused is true"), Sim->IsPaused());

	Sim->TickSimulation(10.f);
	TestEqual(TEXT("SimTime remains 0 when paused"), Sim->GetCurrentSimTime(), 0.0);
	TestEqual(TEXT("Hunger untouched when paused"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));

	// Test 2: Unpause & Time Dilation 2.0x.
	Sim->SetPaused(false);
	Sim->SetTimeDilation(2.0f);
	TestEqual(TEXT("TimeDilation is 2.0"), Sim->GetTimeDilation(), 2.0f);

	Sim->TickSimulation(10.f); // 10s * 2.0 = 20s SimTime.
	TestEqual(TEXT("SimTime advanced by 20s"), Sim->GetCurrentSimTime(), 20.0);
	TestEqual(TEXT("Hunger decayed by 20 (100 -> 80)"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));

	// Test 3: Time Dilation 0.5x.
	Sim->SetTimeDilation(0.5f);
	TestEqual(TEXT("TimeDilation is 0.5"), Sim->GetTimeDilation(), 0.5f);

	Sim->TickSimulation(10.f); // 10s * 0.5 = 5s SimTime (total 25s).
	TestEqual(TEXT("SimTime advanced to 25s"), Sim->GetCurrentSimTime(), 25.0);
	TestEqual(TEXT("Hunger decayed by 5 (80 -> 75)"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(75));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_CustomTimeProviderTest,
	"CoreGAS.SimGAS.Scheduling.CustomTimeProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_CustomTimeProviderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_SimpleTimeProvider* Provider = NewObject<USGAS_SimpleTimeProvider>(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SimpleTimeProvider"), Provider)) return false;

	Provider->CurrentTimeSeconds = 100.0;
	Sim->SetCustomTimeProvider(Provider);

	Sim->TickSimulation(0.f);
	TestEqual(TEXT("Subsystem adopted provider time 100.0"), Sim->GetCurrentSimTime(), 100.0);

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	AActor* Actor = nullptr;
	USGAS_NPCComponent* Comp = nullptr;
	if (!TestTrue(TEXT("Hosted component built"), SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg))) return false;
	Comp->InitializeFromRegistry();
	Sim->RegisterComponent(Comp);
	TestEqual(TEXT("Registered comp synced to provider time"), Comp->GetLastSimTime(), 100.0);

	Provider->CurrentTimeSeconds = 130.0;
	Sim->TickSimulation(0.f);

	TestEqual(TEXT("Subsystem updated to 130.0"), Sim->GetCurrentSimTime(), 130.0);
	TestEqual(TEXT("Hunger decayed by 30 (100 -> 70)"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(70));

	Sim->ClearCustomTimeProvider();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_MidwayRegistrationTest,
	"CoreGAS.SimGAS.Scheduling.MidwayRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_MidwayRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	// CompA starts at time 0.
	AActor* ActorA = nullptr;
	USGAS_NPCComponent* CompA = nullptr;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, ActorA, CompA, Reg)) return false;
	CompA->InitializeFromRegistry();
	Sim->RegisterComponent(CompA);

	for (int32 i = 0; i < 50; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("CompA Hunger dropped to 50"), CompA->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(50));
	TestEqual(TEXT("CurrentSimTime is 50s"), Sim->GetCurrentSimTime(), 50.0);

	// CompB dynamically spawned midway at SimTime = 50s.
	AActor* ActorB = nullptr;
	USGAS_NPCComponent* CompB = nullptr;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, ActorB, CompB, Reg)) return false;
	CompB->InitializeFromRegistry();
	Sim->RegisterComponent(CompB);

	TestEqual(TEXT("CompB LastSimTime synced to 50s"), CompB->GetLastSimTime(), 50.0);
	TestEqual(TEXT("CompB Hunger starts fresh at 100"), CompB->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));

	for (int32 i = 0; i < 10; ++i)
	{
		Sim->TickSimulation(1.f);
	}

	TestEqual(TEXT("CompA decayed 60s total (Hunger 40)"), CompA->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(40));
	TestEqual(TEXT("CompB decayed only 10s (Hunger 90)"), CompB->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(90));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SafeUnregisterDuringIterationTest,
	"CoreGAS.SimGAS.Scheduling.SafeUnregisterDuringIteration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SafeUnregisterDuringIterationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	TArray<USGAS_NPCComponent*> Comps;
	constexpr int32 N = 10;
	for (int32 i = 0; i < N; ++i)
	{
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Comp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg)) return false;
		Comp->InitializeFromRegistry();
		Sim->RegisterComponent(Comp);
		Comps.Add(Comp);
	}
	TestEqual(TEXT("Initial 10 components"), Sim->GetRegisteredComponentCount(), 10);

	// Comp[3] unregisters itself inside the stat change delegate during simulation tick.
	USGAS_NPCComponent* TargetComp = Comps[3];
	TargetComp->OnStatChangedNative.AddLambda([Sim, TargetComp](ESGAS_Stat Stat, uint8 OldVal, uint8 NewVal)
	{
		Sim->UnregisterComponent(TargetComp);
	});

	Sim->TickSimulation(1.f);
	TestEqual(TEXT("Component count is now 9"), Sim->GetRegisteredComponentCount(), 9);

	const uint8 UnregisteredHunger = TargetComp->GetStat(ESGAS_Stat::Hunger);
	Sim->TickSimulation(1.f);
	TestEqual(TEXT("Unregistered component received no further decay"), TargetComp->GetStat(ESGAS_Stat::Hunger), UnregisteredHunger);

	return true;
}

/**
 * 验证 SetGlobalFactor 与 ClearGlobalFactor 的真实倍率生效、重复早退、LOD2 结清与恢复 [CGAS-P1-50]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_GlobalFactorDynamicSwitchingTest,
	"CoreGAS.SimGAS.Scheduling.GlobalFactorDynamicSwitching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_GlobalFactorDynamicSwitchingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag FactorTag = CGAS_Tags::Sim::Factor::Temperature.GetTag();
	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("Native Sim.Factor.Temperature tag is valid"), FactorTag.IsValid())) return false;
	if (!TestTrue(TEXT("Native Sim.Trait.Brave tag is valid"), BraveTag.IsValid())) return false;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f); // -1/sec base
	USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(WorldScope, BraveTag);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;
	if (!TestNotNull(TEXT("TagRegistry"), TagReg)) return false;

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	RuleSet->RateModifierRules.Add(FSGAS_RateModifierRule(ESGAS_Stat::Hunger, BraveTag, 1.0f, FactorTag));

	AActor* Actor = nullptr;
	USGAS_NPCComponent* Comp = nullptr;
	if (!TestTrue(TEXT("Hosted component built"), SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg))) return false;
	Comp->TagRegistry = TagReg;
	Comp->ThresholdRuleSets.Add(RuleSet);
	Comp->InitializeFromRegistry();
	Comp->BuildThresholdIndex();
	Comp->AddSimTag(BraveTag);
	Sim->RegisterComponent(Comp);

	int32 FactorBroadcastCount = 0;
	Sim->OnGlobalFactorChangedNative.AddLambda([&FactorBroadcastCount](FGameplayTag Tag, float NewVal)
	{
		++FactorBroadcastCount;
	});

	// 1. 推进 20 秒 (默认环境因子 1.0x): 100 -> 80
	for (int32 i = 0; i < 20; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("Hunger after 20s base decay is 80"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));

	// 2. Clear 一个未设置的 FactorTag，应立即早退，不广播且不改动属性
	Sim->ClearGlobalFactor(FactorTag);
	TestEqual(TEXT("Unset ClearGlobalFactor does not broadcast"), FactorBroadcastCount, 0);
	TestEqual(TEXT("Hunger unchanged on clearing unset factor"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));

	// 3. 设置 FactorTag = 2.0x，真实加速衰减率 (10s @ -2/s => 80 -> 60)
	Sim->SetGlobalFactor(FactorTag, 2.0f);
	TestEqual(TEXT("SetGlobalFactor broadcasted once"), FactorBroadcastCount, 1);
	TestEqual(TEXT("GlobalFactor set to 2.0"), Sim->GetGlobalFactor(FactorTag), 2.0f);
	TestNearlyEqual(TEXT("RateMultiplier reflects 2.0x global factor"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 2.0f, 0.001f);

	for (int32 i = 0; i < 10; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("Hunger after 10s at 2.0x decay is 60"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));

	// 4. 重复设置相同数值应早退，不再次广播
	Sim->SetGlobalFactor(FactorTag, 2.0f);
	TestEqual(TEXT("Duplicate SetGlobalFactor is idempotent"), FactorBroadcastCount, 1);
	TestEqual(TEXT("Hunger unchanged after duplicate SetGlobalFactor"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));

	// 5. 置为 LOD2_Far 后推进 5s (无玩家控制器，LOD2 保持惰性未结算)，随后 ClearGlobalFactor 应先以 2.0x 结清 5s (-10: 60 -> 50)
	Comp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
	Sim->TickSimulationSliced(5.0f);
	TestEqual(TEXT("LOD2_Far raw Hunger stays 60 before settlement"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));

	Sim->ClearGlobalFactor(FactorTag);
	TestEqual(TEXT("ClearGlobalFactor broadcasted"), FactorBroadcastCount, 2);
	TestEqual(TEXT("GlobalFactor cleared to default 1.0"), Sim->GetGlobalFactor(FactorTag, 1.0f), 1.0f);
	TestNearlyEqual(TEXT("RateMultiplier restored to 1.0x"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 1.0f, 0.001f);
	TestEqual(TEXT("Pending 5s @ 2.0x settled before clear (60 -> 50)"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(50));

	// 6. 恢复 LOD0_Near 后再推进 10s，应回到 1.0x 基准速率 (50 -> 40)
	Comp->SetSimLOD(ESGAS_SimLOD::LOD0_Near);
	for (int32 i = 0; i < 10; ++i)
	{
		Sim->TickSimulation(1.f);
	}
	TestEqual(TEXT("Hunger after 10s back at 1.0x base decay is 40"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(40));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimulationSubsystemMultiSliceAccumulationTest,
	"CoreGAS.SimGAS.SimulationSubsystem.MultiSliceAccumulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimulationSubsystemMultiSliceAccumulationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_FeatureConfig Cfg = SGAS_Test::MakeDefaultSimConfig();
	Cfg.SimSimulationInterval = 1.0f;
	Cfg.SimNumBuckets = 10;
	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard(Cfg);

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	AActor* A1 = nullptr;
	USGAS_NPCComponent* C1 = nullptr;
	AActor* A2 = nullptr;
	USGAS_NPCComponent* C2 = nullptr;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, A1, C1, Reg)) return false;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, A2, C2, Reg)) return false;
	C1->InitializeFromRegistry();
	C2->InitializeFromRegistry();
	Sim->RegisterComponent(C1); // Bucket 0
	Sim->RegisterComponent(C2); // Bucket 1

	// SlicedInterval = 1.0s / 10 = 0.1s; 传入 0.25s 精确触发 2 次切片循环 (Bucket 0 + Bucket 1)
	Sim->Tick(0.25f);
	TestEqual(TEXT("Multi-slice Tick processed exactly 2 components across 2 slices"), Sim->GetLastFrameProcessedCount(), 2);
	TestEqual(TEXT("Bucket index advanced to 2 after 2 slices"), Sim->GetCurrentBucketIndex(), 2);
	TestTrue(TEXT("Multi-slice Tick measured total simulation time >= 0"), Sim->GetLastFrameSimulationTimeMs() >= 0.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimulationSubsystemCachedCountAndMetricsTest,
	"CoreGAS.SimGAS.SimulationSubsystem.CachedCountAndMetrics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimulationSubsystemCachedCountAndMetricsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_FeatureConfig Cfg = SGAS_Test::MakeDefaultSimConfig();
	Cfg.SimNumBuckets = 1;
	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard(Cfg);

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 100, -60.f);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;

	AActor* A1 = nullptr;
	USGAS_NPCComponent* C1 = nullptr;
	AActor* A2 = nullptr;
	USGAS_NPCComponent* C2 = nullptr;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, A1, C1, Reg)) return false;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, A2, C2, Reg)) return false;
	C1->InitializeFromRegistry();
	C2->InitializeFromRegistry();
	Sim->RegisterComponent(C1);
	Sim->RegisterComponent(C2);

	TestEqual(TEXT("Initial RegisteredCount is 2"), Sim->GetRegisteredComponentCount(), 2);

	// 1. 验证 TickSimulationSliced 迭代回调内延迟注销在切片结束后精确扣减 CachedRegisteredCount
	bool bCallbackFired = false;
	int32 CountDuringCallback = -1;
	C1->OnStatChangedNative.AddLambda([Sim, C1, &bCallbackFired, &CountDuringCallback](ESGAS_Stat Stat, uint8 OldVal, uint8 NewVal)
	{
		if (bCallbackFired) return;
		bCallbackFired = true;
		Sim->UnregisterComponent(C1);
		CountDuringCallback = Sim->GetRegisteredComponentCount();
	});

	Sim->TickSimulationSliced(1.0f);
	TestTrue(TEXT("Deferred unregister callback fired during slice"), bCallbackFired);
	TestEqual(TEXT("Count stays 2 while unregister is deferred during iteration"), CountDuringCallback, 2);
	TestEqual(TEXT("Count decremented to 1 after deferred unregister flushed at slice end"), Sim->GetRegisteredComponentCount(), 1);

	// 2. 验证 TickSimulation 中失效对象 (弱指针失效) 迭代清理扣减 CachedRegisteredCount
	WorldScope.GetWorld()->DestroyActor(A2);
	Sim->TickSimulation(1.0f);
	TestEqual(TEXT("Count decremented to 0 after stale component cleared in TickSimulation"), Sim->GetRegisteredComponentCount(), 0);

	// 3. 验证 TickSimulation 尾部指标赋值为非累加赋值 (= 而非 +=)
	AActor* A3 = nullptr;
	USGAS_NPCComponent* C3 = nullptr;
	if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, A3, C3, Reg)) return false;
	C3->InitializeFromRegistry();
	Sim->RegisterComponent(C3);

	Sim->TickSimulation(1.0f);
	TestEqual(TEXT("First TickSimulation processes 1 component"), Sim->GetLastFrameProcessedCount(), 1);

	Sim->TickSimulation(1.0f);
	TestEqual(TEXT("Second TickSimulation does not accumulate with +=, stays 1"), Sim->GetLastFrameProcessedCount(), 1);

	return true;
}

/**
 * 回归测试 A [CGAS-P0-08]：验证事件最小堆在 100s -> 5s -> 30s 乱序入堆后仍严格按最早时间唤醒 LOD2_Far NPC
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_MinHeapOutOfOrderWakeupTest,
	"CoreGAS.SimGAS.Scheduling.MinHeapOutOfOrderWakeup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_MinHeapOutOfOrderWakeupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	if (!TestTrue(TEXT("Native Sim.State.Hungry tag is valid"), HungryTag.IsValid())) return false;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 150, -60.f); // -1/sec
	USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(WorldScope, HungryTag);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;
	if (!TestNotNull(TEXT("TagRegistry"), TagReg)) return false;

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag));

	auto PrepareFarNPC = [&](uint8 InitialHunger) -> USGAS_NPCComponent*
	{
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Comp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg)) return nullptr;

		Comp->TagRegistry = TagReg;
		Comp->ThresholdRuleSets.Add(RuleSet);
		Comp->InitializeFromRegistry();
		Comp->SetStat(ESGAS_Stat::Hunger, InitialHunger);
		Comp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
		Comp->BuildThresholdIndex();
		Comp->RefreshAllAnchors(0.0);
		return Comp;
	};

	// 目标触发时刻：Slow=100s (150->50), Fast=5s (55->50), Mid=30s (80->50)
	USGAS_NPCComponent* SlowNPC = PrepareFarNPC(150);
	USGAS_NPCComponent* FastNPC = PrepareFarNPC(55);
	USGAS_NPCComponent* MidNPC  = PrepareFarNPC(80);
	if (!TestNotNull(TEXT("SlowNPC"), SlowNPC) || !TestNotNull(TEXT("FastNPC"), FastNPC) || !TestNotNull(TEXT("MidNPC"), MidNPC)) return false;

	TestEqual(TEXT("Heap empty before out-of-order registration"), Sim->GetScheduledEventCount(), 0);

	// 故意按 100s -> 5s -> 30s 乱序入堆，直接检验 Min-Heap 谓词方向
	Sim->RegisterComponent(SlowNPC);
	Sim->RegisterComponent(FastNPC);
	Sim->RegisterComponent(MidNPC);
	TestEqual(TEXT("3 events scheduled in heap"), Sim->GetScheduledEventCount(), 3);
	TestFalse(TEXT("FastNPC initially not hungry"), FastNPC->HasTag(HungryTag));
	TestFalse(TEXT("MidNPC initially not hungry"), MidNPC->HasTag(HungryTag));
	TestFalse(TEXT("SlowNPC initially not hungry"), SlowNPC->HasTag(HungryTag));

	// T = 10s：仅 FastNPC (5s) 被事件堆精确唤醒，MidNPC / SlowNPC 保持休眠
	Sim->TickSimulationSliced(10.0f);
	TestTrue(TEXT("T=10s: FastNPC woken and tagged Hungry"), FastNPC->HasTag(HungryTag));
	TestTrue(TEXT("T=10s: FastNPC Hunger <= 50"), FastNPC->GetStat(ESGAS_Stat::Hunger) <= 50);
	TestFalse(TEXT("T=10s: MidNPC still sleeping"), MidNPC->HasTag(HungryTag));
	TestEqual(TEXT("T=10s: MidNPC raw Hunger untouched at 80"), MidNPC->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));
	TestFalse(TEXT("T=10s: SlowNPC still sleeping"), SlowNPC->HasTag(HungryTag));
	TestEqual(TEXT("T=10s: SlowNPC raw Hunger untouched at 150"), SlowNPC->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(150));

	// T = 35s：MidNPC (30s) 被唤醒，SlowNPC 仍休眠
	Sim->TickSimulationSliced(25.0f);
	TestTrue(TEXT("T=35s: MidNPC woken and tagged Hungry"), MidNPC->HasTag(HungryTag));
	TestTrue(TEXT("T=35s: MidNPC Hunger <= 50"), MidNPC->GetStat(ESGAS_Stat::Hunger) <= 50);
	TestFalse(TEXT("T=35s: SlowNPC still sleeping"), SlowNPC->HasTag(HungryTag));
	TestEqual(TEXT("T=35s: SlowNPC raw Hunger untouched at 150"), SlowNPC->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(150));

	// T = 105s：SlowNPC (100s) 最终被唤醒
	Sim->TickSimulationSliced(70.0f);
	TestTrue(TEXT("T=105s: SlowNPC woken and tagged Hungry"), SlowNPC->HasTag(HungryTag));
	TestTrue(TEXT("T=105s: SlowNPC Hunger <= 50"), SlowNPC->GetStat(ESGAS_Stat::Hunger) <= 50);

	return true;
}

/**
 * 回归测试 B [CGAS-P0-09]：验证禁用自动模拟/晋升 FullGAS、系统暂停、以及 0 推进重编规则后 ProcessScheduledEvents 绝不死循环
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ProcessScheduledEventsNoInfiniteLoopTest,
	"CoreGAS.SimGAS.Scheduling.ProcessScheduledEventsNoInfiniteLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ProcessScheduledEventsNoInfiniteLoopTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	if (!TestTrue(TEXT("Native Sim.State.Hungry tag is valid"), HungryTag.IsValid())) return false;

	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard;

	// ---- 场景 1：bAutoSimulate = false 与 SetPromotedToFullGAS(true) ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Case1 world created"), WorldScope.IsValid())) return false;

		USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Case1 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 55, -60.f);
		USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(WorldScope, HungryTag);
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
		RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag));

		auto MakeScheduledNPC = [&]() -> USGAS_NPCComponent*
		{
			AActor* Actor = nullptr;
			USGAS_NPCComponent* Comp = nullptr;
			if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, Comp, Reg)) return nullptr;
			Comp->TagRegistry = TagReg;
			Comp->ThresholdRuleSets.Add(RuleSet);
			Comp->InitializeFromRegistry();
			Comp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
			Comp->BuildThresholdIndex();
			Comp->RefreshAllAnchors(0.0);
			Sim->RegisterComponent(Comp);
			return Comp;
		};

		USGAS_NPCComponent* FrozenComp = MakeScheduledNPC();
		USGAS_NPCComponent* PromotedComp = MakeScheduledNPC();
		if (!TestNotNull(TEXT("FrozenComp"), FrozenComp) || !TestNotNull(TEXT("PromotedComp"), PromotedComp)) return false;
		TestEqual(TEXT("Case1: 2 events initially scheduled"), Sim->GetScheduledEventCount(), 2);

		FrozenComp->bAutoSimulate = false;
		PromotedComp->SetPromotedToFullGAS(true);

		// 推进超过 5s 到期点，必须有限步安全退出且不再重复压栈
		Sim->TickSimulationSliced(10.0f);
		Sim->ProcessScheduledEvents();

		TestEqual(TEXT("Case1: FrozenComp Hunger untouched"), FrozenComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
		TestFalse(TEXT("Case1: FrozenComp not tagged Hungry"), FrozenComp->HasTag(HungryTag));
		TestEqual(TEXT("Case1: PromotedComp Hunger untouched"), PromotedComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
		TestFalse(TEXT("Case1: PromotedComp not tagged Hungry"), PromotedComp->HasTag(HungryTag));
		TestEqual(TEXT("Case1: Heap drained without re-push loop"), Sim->GetScheduledEventCount(), 0);
	}

	// ---- 场景 2：SetPaused(true) 期间存在到期事件 ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Case2 world created"), WorldScope.IsValid())) return false;

		USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Case2 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 55, -60.f);
		USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(WorldScope, HungryTag);
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
		RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag));

		AActor* Actor = nullptr;
		USGAS_NPCComponent* PausedComp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, PausedComp, Reg)) return false;
		PausedComp->TagRegistry = TagReg;
		PausedComp->ThresholdRuleSets.Add(RuleSet);
		PausedComp->InitializeFromRegistry();
		PausedComp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
		PausedComp->BuildThresholdIndex();
		PausedComp->RefreshAllAnchors(0.0);
		Sim->RegisterComponent(PausedComp);

		Sim->SetPaused(true);
		Sim->SetCurrentSimTime(10.0);
		Sim->ProcessScheduledEvents();
		Sim->TickSimulationSliced(1.0f);

		TestEqual(TEXT("Case2: PausedComp untouched while paused"), PausedComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(55));
		TestFalse(TEXT("Case2: PausedComp not tagged Hungry while paused"), PausedComp->HasTag(HungryTag));

		// 取消暂停后应正常唤醒并结清阈值
		Sim->SetPaused(false);
		Sim->TickSimulationSliced(0.1f);
		TestTrue(TEXT("Case2: PausedComp wakes after unpause"), PausedComp->HasTag(HungryTag));
		TestTrue(TEXT("Case2: PausedComp Hunger <= 50 after unpause"), PausedComp->GetStat(ESGAS_Stat::Hunger) <= 50);
	}

	// ---- 场景 3：属性已满足阈值时调用 BuildThresholdIndex() 且时钟零推进 ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Case3 world created"), WorldScope.IsValid())) return false;

		USGAS_SimulationSubsystem* Sim = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Case3 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(WorldScope, 200, 40, -60.f);
		USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(WorldScope, HungryTag);
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
		RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag));

		AActor* Actor = nullptr;
		USGAS_NPCComponent* RebuiltComp = nullptr;
		if (!SGAS_Test::BuildHostedComponent(WorldScope, Reg, Actor, RebuiltComp, Reg)) return false;
		RebuiltComp->TagRegistry = TagReg;
		RebuiltComp->ThresholdRuleSets.Add(RuleSet);
		RebuiltComp->InitializeFromRegistry();
		RebuiltComp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
		RebuiltComp->SetLastSimTime(0.0);
		RebuiltComp->BuildThresholdIndex(); // RuleStates 全置 false，但当前 Hunger=40 <= 50
		RebuiltComp->RefreshAllAnchors(0.0);
		Sim->RegisterComponent(RebuiltComp); // ComputeNextThresholdEventTime 返回 0.0 (== CurrentSimTime)

		Sim->ProcessScheduledEvents();
		Sim->TickSimulationSliced(0.0f);

		TestTrue(TEXT("Case3: Rebuilt rule evaluated cleanly without infinite loop"), RebuiltComp->HasTag(HungryTag));
	}

	return true;
}

/**
 * 回归测试 C [CGAS-P0-10]：验证 TickSimulationSliced / SetGlobalFactor / UpdateSimulationLODs 遍历回调中
 * 同时 Spawn+Register 新 NPC 与 Destroy+Unregister 自身/同伴 NPC 的重入安全与延迟队列落盘
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_IterationReentrancyRegisterAndDestroyTest,
	"CoreGAS.SimGAS.Scheduling.IterationReentrancyRegisterAndDestroy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_IterationReentrancyRegisterAndDestroyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	const FGameplayTag BraveTag  = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag TempTag   = CGAS_Tags::Sim::Factor::Temperature.GetTag();
	if (!TestTrue(TEXT("Native Hungry tag valid"), HungryTag.IsValid())) return false;
	if (!TestTrue(TEXT("Native Brave tag valid"), BraveTag.IsValid())) return false;
	if (!TestTrue(TEXT("Native Temperature tag valid"), TempTag.IsValid())) return false;

	FCGAS_FeatureConfig Cfg = SGAS_Test::MakeDefaultSimConfig();
	Cfg.SimNumBuckets = 1; // 全部集中到 Bucket 0 以放大重入迭代器失效风险
	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard(Cfg);

	// ---- 驱动 1：TickSimulationSliced (在 OnSimStatChanged 与 OnSimTagChanged 内同时注册与销毁) ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Driver1 world created"), WorldScope.IsValid())) return false;

		UWorld* World = WorldScope.GetWorld();
		USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Driver1 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(World, 200, 100, -60.f);
		USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(World, HungryTag);
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(World);
		RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 99, 100, HungryTag));

		auto SpawnSimActor = [&](bool bWithThresholdRule) -> TPair<AActor*, USGAS_NPCComponent*>
		{
			AActor* Actor = nullptr;
			USGAS_NPCComponent* Comp = nullptr;
			if (!SGAS_Test::BuildHostedComponent(World, Reg, Actor, Comp, Reg)) return { nullptr, nullptr };
			Comp->TagRegistry = TagReg;
			if (bWithThresholdRule) Comp->ThresholdRuleSets.Add(RuleSet);
			Comp->InitializeFromRegistry();
			if (bWithThresholdRule) Comp->BuildThresholdIndex();
			Comp->RefreshAllAnchors(Sim->GetCurrentSimTime());
			return { Actor, Comp };
		};

		// C0/C2 无阈值规则 -> 仅在 TickSimulationSliced 桶遍历内触发 OnSimStatChanged；
		// C1 带阈值规则 -> 在 ProcessScheduledEvents 事件堆内触发 OnSimTagChanged，双路径同时验证重入安全
		auto [A0, C0] = SpawnSimActor(false);
		auto [A1, C1] = SpawnSimActor(true);
		auto [A2, C2] = SpawnSimActor(false);
		if (!TestNotNull(TEXT("C0"), C0) || !TestNotNull(TEXT("C1"), C1) || !TestNotNull(TEXT("C2"), C2)) return false;

		Sim->RegisterComponent(C0);
		Sim->RegisterComponent(C1);
		Sim->RegisterComponent(C2);
		TestEqual(TEXT("Driver1 initial count == 3"), Sim->GetRegisteredComponentCount(), 3);

		bool bStatCallbackRan = false;
		bool bTagCallbackRan = false;
		USGAS_NPCComponent* SpawnedFromStat = nullptr;
		USGAS_NPCComponent* SpawnedFromTag  = nullptr;

		C0->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId StatId, uint8 NewVal)
		{
			if (bStatCallbackRan) return;
			bStatCallbackRan = true;

			auto [NewActor, NewComp] = SpawnSimActor(false);
			SpawnedFromStat = NewComp;
			Sim->RegisterComponent(NewComp);

			Sim->UnregisterComponent(C0);
			World->DestroyActor(A0);
			Sim->UnregisterComponent(C2);
			World->DestroyActor(A2);
		});

		C1->OnSimTagChangedNative.AddLambda([&](FGameplayTag Tag, bool bAdded)
		{
			if (bTagCallbackRan || !bAdded || Tag != HungryTag) return;
			bTagCallbackRan = true;

			auto [NewActor, NewComp] = SpawnSimActor(false);
			SpawnedFromTag = NewComp;
			Sim->RegisterComponent(NewComp);
		});

		Sim->TickSimulationSliced(1.5f);

		TestTrue(TEXT("Driver1 OnSimStatChanged re-entrancy callback ran"), bStatCallbackRan);
		TestTrue(TEXT("Driver1 OnSimTagChanged re-entrancy callback ran"), bTagCallbackRan);
		TestEqual(TEXT("Driver1 post-flush count == 3 (C1 + SpawnedFromStat + SpawnedFromTag)"), Sim->GetRegisteredComponentCount(), 3);

		TArray<USGAS_NPCComponent*> Registered;
		Sim->GetAllRegisteredComponents(Registered);
		TestTrue(TEXT("Driver1 Registered contains C1"), Registered.Contains(C1));
		TestTrue(TEXT("Driver1 Registered contains SpawnedFromStat"), Registered.Contains(SpawnedFromStat));
		TestTrue(TEXT("Driver1 Registered contains SpawnedFromTag"), Registered.Contains(SpawnedFromTag));
		TestFalse(TEXT("Driver1 Registered excludes destroyed C0"), Registered.Contains(C0));
		TestFalse(TEXT("Driver1 Registered excludes destroyed C2"), Registered.Contains(C2));
	}

	// ---- 驱动 2：SetGlobalFactor (在环境因子变更前结清衰减的回调内同时注册与销毁) ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Driver2 world created"), WorldScope.IsValid())) return false;

		UWorld* World = WorldScope.GetWorld();
		USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Driver2 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(World, 200, 100, -60.f);
		USGAS_TagRegistry* TagReg = SGAS_Test::CreateSingleTagRegistry(World, BraveTag);
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(World);
		RuleSet->RateModifierRules.Add(FSGAS_RateModifierRule(ESGAS_Stat::Hunger, BraveTag, 1.0f, TempTag));

		auto SpawnFactorActor = [&]() -> TPair<AActor*, USGAS_NPCComponent*>
		{
			AActor* Actor = nullptr;
			USGAS_NPCComponent* Comp = nullptr;
			if (!SGAS_Test::BuildHostedComponent(World, Reg, Actor, Comp, Reg)) return { nullptr, nullptr };
			Comp->TagRegistry = TagReg;
			Comp->ThresholdRuleSets.Add(RuleSet);
			Comp->InitializeFromRegistry();
			Comp->BuildThresholdIndex();
			Comp->AddSimTag(BraveTag);
			Comp->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
			return { Actor, Comp };
		};

		auto [A0, G0] = SpawnFactorActor();
		auto [A1, G1] = SpawnFactorActor();
		if (!TestNotNull(TEXT("G0"), G0) || !TestNotNull(TEXT("G1"), G1)) return false;

		Sim->RegisterComponent(G0);
		Sim->RegisterComponent(G1);

		// 推进 2s（LOD2_Far 保持待结清衰减）
		Sim->TickSimulationSliced(2.0f);

		bool bFactorCallbackRan = false;
		USGAS_NPCComponent* SpawnedInFactor = nullptr;
		G0->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId StatId, uint8 NewVal)
		{
			if (bFactorCallbackRan) return;
			bFactorCallbackRan = true;

			auto [NewActor, NewComp] = SpawnFactorActor();
			SpawnedInFactor = NewComp;
			Sim->RegisterComponent(NewComp);

			Sim->UnregisterComponent(G1);
			World->DestroyActor(A1);
		});

		Sim->SetGlobalFactor(TempTag, 2.0f);

		TestTrue(TEXT("Driver2 SetGlobalFactor re-entrancy callback ran"), bFactorCallbackRan);
		TestEqual(TEXT("Driver2 post-flush count == 2 (G0 + SpawnedInFactor)"), Sim->GetRegisteredComponentCount(), 2);

		TArray<USGAS_NPCComponent*> Registered;
		Sim->GetAllRegisteredComponents(Registered);
		TestTrue(TEXT("Driver2 Registered contains G0"), Registered.Contains(G0));
		TestTrue(TEXT("Driver2 Registered contains SpawnedInFactor"), Registered.Contains(SpawnedInFactor));
		TestFalse(TEXT("Driver2 Registered excludes destroyed G1"), Registered.Contains(G1));
	}

	// ---- 驱动 3：UpdateSimulationLODs (在 LOD2->LOD0 补算触发的回调内同时注册与销毁) ----
	{
		FCGAS_TestWorldScope WorldScope;
		if (!TestTrue(TEXT("Driver3 world created"), WorldScope.IsValid())) return false;

		UWorld* World = WorldScope.GetWorld();
		USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
		if (!TestNotNull(TEXT("Driver3 subsystem"), Sim)) return false;

		USGAS_StatRegistry* Reg = SGAS_Test::CreateHungerStatRegistry(World, 200, 100, -60.f);
		if (!TestNotNull(TEXT("Driver3 StatRegistry"), Reg)) return false;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		ASGAS_NPCPawn* PlayerPawn = SGAS_Test::SpawnPositionedNPCPawn(World, FVector::ZeroVector);
		if (!TestNotNull(TEXT("Driver3 PC"), PC) || !TestNotNull(TEXT("Driver3 PlayerPawn"), PlayerPawn)) return false;
		World->AddController(PC);
		if (PlayerPawn->GetSGASComponent()) Sim->UnregisterComponent(PlayerPawn->GetSGASComponent());
		PC->SetPawn(PlayerPawn);

		ASGAS_NPCPawn* Pawn0 = SGAS_Test::SpawnPositionedNPCPawn(World, FVector(500.0, 0.0, 0.0), Reg);
		ASGAS_NPCPawn* Pawn1 = SGAS_Test::SpawnPositionedNPCPawn(World, FVector(500.0, 0.0, 0.0), Reg);
		if (!TestNotNull(TEXT("Driver3 Pawn0"), Pawn0) || !TestNotNull(TEXT("Driver3 Pawn1"), Pawn1)) return false;

		USGAS_NPCComponent* Comp0 = Pawn0->GetSGASComponent();
		USGAS_NPCComponent* Comp1 = Pawn1->GetSGASComponent();
		Comp0->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
		Comp1->SetSimLOD(ESGAS_SimLOD::LOD2_Far);
		Sim->RegisterComponent(Comp0);
		Sim->RegisterComponent(Comp1);
		TestEqual(TEXT("Driver3 initial count == 2"), Sim->GetRegisteredComponentCount(), 2);

		// 推进 SimTime 使 LOD2->LOD0 切回时触发 3s 衰减结清回调
		Sim->SetCurrentSimTime(Sim->GetCurrentSimTime() + 3.0);

		bool bLODCallbackRan = false;
		USGAS_NPCComponent* SpawnedInLOD = nullptr;
		Comp0->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId StatId, uint8 NewVal)
		{
			if (bLODCallbackRan) return;
			bLODCallbackRan = true;

			ASGAS_NPCPawn* NewPawn = SGAS_Test::SpawnPositionedNPCPawn(World, FVector(500.0, 0.0, 0.0), Reg);
			if (NewPawn && NewPawn->GetSGASComponent())
			{
				SpawnedInLOD = NewPawn->GetSGASComponent();
				Sim->RegisterComponent(SpawnedInLOD);
			}

			Sim->UnregisterComponent(Comp0);
			World->DestroyActor(Pawn0);
			Sim->UnregisterComponent(Comp1);
			World->DestroyActor(Pawn1);
		});

		Sim->UpdateSimulationLODs();

		TestTrue(TEXT("Driver3 UpdateSimulationLODs re-entrancy callback ran"), bLODCallbackRan);
		TestEqual(TEXT("Driver3 post-flush count == 1 (only SpawnedInLOD remains)"), Sim->GetRegisteredComponentCount(), 1);

		TArray<USGAS_NPCComponent*> Registered;
		Sim->GetAllRegisteredComponents(Registered);
		TestTrue(TEXT("Driver3 Registered contains SpawnedInLOD"), Registered.Contains(SpawnedInLOD));
	}

	return true;
}

/**
 * 回归测试 D [CGAS-P1-21]：验证 UpdateSimulationLODs 的 LWC double 大世界坐标距离计算、
 * 运行期热切换 LOD 距离阈值以及热关闭 bEnableSimLOD 自动全员复位 LOD0_Near
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_UpdateSimulationLODsHotConfigAndLWCTest,
	"CoreGAS.SimGAS.LOD.UpdateHotConfigAndLWC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_UpdateSimulationLODsHotConfigAndLWCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_FeatureConfig Cfg = SGAS_Test::MakeDefaultSimConfig();
	Cfg.bEnableSimLOD = true;
	Cfg.SimLOD0MaxDistance = 2000.0f;
	Cfg.SimLOD1MaxDistance = 6000.0f;
	Cfg.SimLODCheckInterval = 0.1f;
	SGAS_Test::FSGAS_ScopedFeatureConfig ConfigGuard(Cfg);

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world created"), WorldScope.IsValid())) return false;

	UWorld* World = WorldScope.GetWorld();
	USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Sim subsystem"), Sim)) return false;

	// 使用 UE 5.9 LWC 大世界坐标 (1e9 cm = 10,000 km)，若误用 float 平方将严重溢出/精度塌缩
	const FVector LWCOrigin(1.0e9, -1.0e9, 0.0);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), LWCOrigin, FRotator::ZeroRotator, SpawnParams);
	ASGAS_NPCPawn* PlayerPawn = SGAS_Test::SpawnPositionedNPCPawn(World, LWCOrigin);
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("PlayerPawn spawned"), PlayerPawn)) return false;
	World->AddController(PC);
	if (PlayerPawn->GetSGASComponent()) Sim->UnregisterComponent(PlayerPawn->GetSGASComponent());
	PC->SetPawn(PlayerPawn);

	TestTrue(TEXT("PlayerPawn located at LWC origin"), PlayerPawn->GetActorLocation().Equals(LWCOrigin, 1.0));

	ASGAS_NPCPawn* NearPawn     = SGAS_Test::SpawnPositionedNPCPawn(World, LWCOrigin + FVector(1000.0, 0.0, 0.0));
	ASGAS_NPCPawn* MidPawn      = SGAS_Test::SpawnPositionedNPCPawn(World, LWCOrigin + FVector(4000.0, 0.0, 0.0));
	ASGAS_NPCPawn* FarPawn      = SGAS_Test::SpawnPositionedNPCPawn(World, LWCOrigin + FVector(10000.0, 0.0, 0.0));
	ASGAS_NPCPawn* UltraFarPawn = SGAS_Test::SpawnPositionedNPCPawn(World, LWCOrigin + FVector(1.0e9, 0.0, 0.0));
	if (!TestNotNull(TEXT("NearPawn"), NearPawn) || !TestNotNull(TEXT("MidPawn"), MidPawn)
		|| !TestNotNull(TEXT("FarPawn"), FarPawn) || !TestNotNull(TEXT("UltraFarPawn"), UltraFarPawn))
	{
		return false;
	}

	USGAS_NPCComponent* NearComp     = NearPawn->GetSGASComponent();
	USGAS_NPCComponent* MidComp      = MidPawn->GetSGASComponent();
	USGAS_NPCComponent* FarComp      = FarPawn->GetSGASComponent();
	USGAS_NPCComponent* UltraFarComp = UltraFarPawn->GetSGASComponent();
	Sim->RegisterComponent(NearComp);
	Sim->RegisterComponent(MidComp);
	Sim->RegisterComponent(FarComp);
	Sim->RegisterComponent(UltraFarComp);
	TestEqual(TEXT("4 NPC pawns registered"), Sim->GetRegisteredComponentCount(), 4);

	// 阶段 1：初始阈值 (LOD0 <= 2000, LOD1 <= 6000)，通过 TickSimulationSliced 驱动首次周期 LOD 计算
	Sim->TickSimulationSliced(0.15f);
	TestEqual(TEXT("Phase1: Near (1000cm) is LOD0_Near"), NearComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);
	TestEqual(TEXT("Phase1: Mid (4000cm) is LOD1_Mid"), MidComp->GetSimLOD(), ESGAS_SimLOD::LOD1_Mid);
	TestEqual(TEXT("Phase1: Far (10000cm) is LOD2_Far"), FarComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);
	TestEqual(TEXT("Phase1: UltraFar (1e9cm LWC) is LOD2_Far"), UltraFarComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);

	// 阶段 2：运行期热切换 FCGAS_FeatureConfig 收紧距离阈值 (LOD0 <= 500, LOD1 <= 2500，均避开 200cm 滞回带)
	Cfg.SimLOD0MaxDistance = 500.0f;
	Cfg.SimLOD1MaxDistance = 2500.0f;
	ConfigGuard.Apply(Cfg);
	Sim->UpdateSimulationLODs();

	TestEqual(TEXT("Phase2: Near (1000cm > 500+200) demoted to LOD1_Mid"), NearComp->GetSimLOD(), ESGAS_SimLOD::LOD1_Mid);
	TestEqual(TEXT("Phase2: Mid (4000cm > 2500+200) demoted to LOD2_Far"), MidComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);
	TestEqual(TEXT("Phase2: Far stays LOD2_Far"), FarComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);
	TestEqual(TEXT("Phase2: UltraFar stays LOD2_Far"), UltraFarComp->GetSimLOD(), ESGAS_SimLOD::LOD2_Far);

	// 阶段 3：热关闭 bEnableSimLOD (true -> false)，TickSimulationSliced 必须自动将全部远距 NPC 复位回 LOD0_Near
	Cfg.bEnableSimLOD = false;
	ConfigGuard.Apply(Cfg);
	Sim->TickSimulationSliced(0.2f);

	TestEqual(TEXT("Phase3: Near reset to LOD0_Near on LOD disable"), NearComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);
	TestEqual(TEXT("Phase3: Mid reset to LOD0_Near on LOD disable"), MidComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);
	TestEqual(TEXT("Phase3: Far reset to LOD0_Near on LOD disable"), FarComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);
	TestEqual(TEXT("Phase3: UltraFar reset to LOD0_Near on LOD disable"), UltraFarComp->GetSimLOD(), ESGAS_SimLOD::LOD0_Near);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
