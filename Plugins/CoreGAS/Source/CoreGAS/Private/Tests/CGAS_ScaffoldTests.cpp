// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/CGAS_TestScaffold.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_ScaffoldBaselineTest,
	"CoreGAS.Baseline.Scaffold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ScaffoldBaselineTest::RunTest(const FString& Parameters)
{
	// 1. Verify Test World RAII Scope
	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	TestTrue(TEXT("WorldScope should be valid"), WorldScope.IsValid());
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World pointer must be valid"), World)) return false;

	// 2. Verify Actor with ASC creation
	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, true);
	TestTrue(TEXT("ActorCtx should be valid"), ActorCtx.IsValid());
	if (!TestNotNull(TEXT("OwnerActor must not be null"), ActorCtx.OwnerActor)) return false;
	if (!TestNotNull(TEXT("ASC must not be null"), ActorCtx.ASC)) return false;
	if (!TestNotNull(TEXT("AttributeSet must not be null"), ActorCtx.AttributeSet)) return false;

	TestEqual(TEXT("OwnerActor role should be Authority"), ActorCtx.OwnerActor->GetLocalRole(), ROLE_Authority);
	TestTrue(TEXT("ASC should be registered"), ActorCtx.ASC->IsRegistered());
	TestEqual(TEXT("Initial Health should be 100"), ActorCtx.AttributeSet->GetHealth(), 100.f);
	TestEqual(TEXT("Initial MaxHealth should be 100"), ActorCtx.AttributeSet->GetMaxHealth(), 100.f);

	// 3. Verify transient data asset factories
	UCGAS_CharacterClassInfo* TransientClassInfo = FCGAS_TestScaffold::CreateTransientClassInfo();
	TestNotNull(TEXT("Transient ClassInfo should be created"), TransientClassInfo);

	USGAS_StatRegistry* TransientStatRegistry = FCGAS_TestScaffold::CreateTransientStatRegistry();
	TestNotNull(TEXT("Transient StatRegistry should be created"), TransientStatRegistry);

	USGAS_TagRegistry* TransientTagRegistry = FCGAS_TestScaffold::CreateTransientTagRegistry();
	TestNotNull(TEXT("Transient TagRegistry should be created"), TransientTagRegistry);

	// 4. Verify Sim NPC component attachment
	AActor* SimActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("SimActor must be spawned"), SimActor)) return false;

	USGAS_NPCComponent* NPCComp = FCGAS_TestScaffold::AddSimNPCComponent(SimActor);
	TestNotNull(TEXT("NPCComponent should be added"), NPCComp);
	if (NPCComp)
	{
		TestTrue(TEXT("NPCComponent should be registered"), NPCComp->IsRegistered());
		TestEqual(TEXT("NPCComponent owner must match"), NPCComp->GetOwner(), SimActor);
	}

	// 5. Verify modular V2 AttributeSet scaffold factory
	FCGAS_TestModularActorWithASC ModularCtx = FCGAS_TestScaffold::CreateActorWithModularSets(World, true, true, true);
	TestTrue(TEXT("ModularCtx should be valid"), ModularCtx.IsValid());
	TestNotNull(TEXT("Modular VitalSet attached"), ModularCtx.VitalSet);
	TestNotNull(TEXT("Modular MetaSet attached"), ModularCtx.MetaSet);
	TestNotNull(TEXT("Modular ResourceSet attached"), ModularCtx.ResourceSet);
	TestNotNull(TEXT("Modular CombatSet attached"), ModularCtx.CombatSet);
	TestNotNull(TEXT("Modular MovementSet attached"), ModularCtx.MovementSet);

	// 6. Verify unique transient package name generator
	const FString PkgNameA = FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_Scaffold"));
	const FString PkgNameB = FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_Scaffold"));
	TestTrue(TEXT("PkgNameA starts with /Engine/Transient/"), PkgNameA.StartsWith(TEXT("/Engine/Transient/CGAS_Scaffold_")));
	TestNotEqual(TEXT("Consecutive transient package names must be unique"), PkgNameA, PkgNameB);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
