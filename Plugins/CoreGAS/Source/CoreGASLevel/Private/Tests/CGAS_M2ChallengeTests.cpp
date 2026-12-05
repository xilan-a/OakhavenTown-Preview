// Copyright Cooker. All Rights Reserved.
// [Empirical Challenge Test Suite for Milestone 2 - Showcase Level Network Sync]

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "Components/StaticMeshComponent.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Actors/CGAS_ShowcaseZoneRigs.h"
#include "Actors/CGAS_ShowcaseConsole.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Framework/CGAS_ShowcasePlayerController.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"

namespace CGAS_M2Challenge
{
	// [P1-53 Fix] 按值返回 TOptional<FLifetimeProperty>，彻底消除返回局部数组元素指针悬空 UB
	template <typename T>
	TOptional<FLifetimeProperty> FindLifetimeProp(const T* Object, const FName& PropName)
	{
		if (!Object) return TOptional<FLifetimeProperty>();
		const_cast<UClass*>(Object->GetClass())->SetUpRuntimeReplicationData();
		FProperty* ClassProp = Object->GetClass()->FindPropertyByName(PropName);
		if (!ClassProp) return TOptional<FLifetimeProperty>();

		TArray<FLifetimeProperty> Props;
		Object->GetLifetimeReplicatedProps(Props);
		for (const FLifetimeProperty& Prop : Props)
		{
			if (Prop.RepIndex == ClassProp->RepIndex) return Prop;
		}
		return TOptional<FLifetimeProperty>();
	}
}

// -----------------------------------------------------------------------------
// Challenge 1: HasAuthority Guards on Dynamic Entity Spawning & Destruction
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M2Challenge_AuthorityGuardsTest,
	"CoreGAS.M2Challenge.Showcase.AuthorityGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M2Challenge_AuthorityGuardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. CrowdRig Authority Guard Check
	ACGAS_ShowcaseCrowdRig* Rig = World->SpawnActor<ACGAS_ShowcaseCrowdRig>(
		ACGAS_ShowcaseCrowdRig::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("CrowdRig should be spawned"), Rig)) return false;

	// 1a. Simulated Proxy (Client) cannot spawn crowd
	Rig->SetRole(ROLE_SimulatedProxy);
	const int32 ClientSpawned = Rig->SpawnCrowd(10);
	TestEqual(TEXT("Client cannot spawn crowd (returns 0)"), ClientSpawned, 0);
	TestEqual(TEXT("Crowd count is 0 on client spawn attempt"), Rig->GetSpawnedCount(), 0);

	// 1b. Authority (Server) can spawn crowd
	Rig->SetRole(ROLE_Authority);
	const int32 ServerSpawned = Rig->SpawnCrowd(10);
	TestEqual(TEXT("Server can spawn crowd (returns 10)"), ServerSpawned, 10);
	TestEqual(TEXT("Crowd count is 10 on server"), Rig->GetSpawnedCount(), 10);

	// 1c. Simulated Proxy (Client) cannot clear server crowd
	Rig->SetRole(ROLE_SimulatedProxy);
	const int32 ClientCleared = Rig->ClearCrowd();
	TestEqual(TEXT("Client cannot clear crowd (returns 0)"), ClientCleared, 0);
	TestEqual(TEXT("Crowd count remains 10 after unauthorized clear call"), Rig->GetSpawnedCount(), 10);

	// 1d. Simulated Proxy (Client) cannot run chaos unregister test
	Rig->TriggerMidIterationUnregisterChaosTest();
	TestEqual(TEXT("Crowd count remains 10 after unauthorized chaos trigger"), Rig->GetSpawnedCount(), 10);

	// 1e. Authority (Server) clears crowd cleanly
	Rig->SetRole(ROLE_Authority);
	const int32 ServerCleared = Rig->ClearCrowd();
	TestEqual(TEXT("Server clears all 10 crowd actors"), ServerCleared, 10);
	TestEqual(TEXT("Crowd count is now 0"), Rig->GetSpawnedCount(), 0);

	// 2. Architect ClearSpawnedShowcaseActors Authority Guard Check
	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Architect should be spawned"), Arch)) return false;

	// Spawn a dummy in the world
	ACGAS_ShowcaseDummy* TestDummy = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("TestDummy should be spawned"), TestDummy)) return false;

	// Client calling ClearSpawnedShowcaseActors must be rejected
	Arch->SetRole(ROLE_SimulatedProxy);
	Arch->ClearSpawnedShowcaseActors();
	TestTrue(TEXT("TestDummy still valid after client ClearSpawnedShowcaseActors call"), IsValid(TestDummy));

	// Server calling ClearSpawnedShowcaseActors successfully destroys dummy
	Arch->SetRole(ROLE_Authority);
	Arch->ClearSpawnedShowcaseActors();
	TestFalse(TEXT("TestDummy destroyed after authoritative ClearSpawnedShowcaseActors call"), IsValid(TestDummy));

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 2: Showcase PlayerController Server RPC Validation
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M2Challenge_ServerRPCValidationTest,
	"CoreGAS.M2Challenge.Showcase.ServerRPCValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M2Challenge_ServerRPCValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcasePlayerController* PC = World->SpawnActor<ACGAS_ShowcasePlayerController>(
		ACGAS_ShowcasePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ShowcasePlayerController should be spawned"), PC)) return false;

	// 1. Server_TeleportToZone_Validate
	// Valid range: ZoneIndex [0, 8], ViewPreset [0, 2]
	TestTrue(TEXT("Teleport (0, 0) is valid"), PC->Server_TeleportToZone_Validate(0, 0));
	TestTrue(TEXT("Teleport (8, 2) is valid"), PC->Server_TeleportToZone_Validate(8, 2));
	TestTrue(TEXT("Teleport (4, 1) is valid"), PC->Server_TeleportToZone_Validate(4, 1));

	// Invalid ZoneIndex
	TestFalse(TEXT("Teleport (-1, 0) is invalid"), PC->Server_TeleportToZone_Validate(-1, 0));
	TestFalse(TEXT("Teleport (9, 0) is invalid"), PC->Server_TeleportToZone_Validate(9, 0));
	TestFalse(TEXT("Teleport (999, 1) is invalid"), PC->Server_TeleportToZone_Validate(999, 1));

	// Invalid ViewPreset
	TestFalse(TEXT("Teleport (0, -1) is invalid"), PC->Server_TeleportToZone_Validate(0, -1));
	TestFalse(TEXT("Teleport (0, 3) is invalid"), PC->Server_TeleportToZone_Validate(0, 3));
	TestFalse(TEXT("Teleport (2, 10) is invalid"), PC->Server_TeleportToZone_Validate(2, 10));

	// 2. Server_PerformPlayerSkill_Validate
	// Valid SkillType: 0 (Laser), 1 (Secondary), 2 (SelfHeal), 3 (Dash)
	FHitResult DummyHit;
	TestTrue(TEXT("Skill 0 (Laser) is valid"), PC->Server_PerformPlayerSkill_Validate(0, DummyHit));
	TestTrue(TEXT("Skill 1 (Secondary) is valid"), PC->Server_PerformPlayerSkill_Validate(1, DummyHit));
	TestTrue(TEXT("Skill 2 (SelfHeal) is valid"), PC->Server_PerformPlayerSkill_Validate(2, DummyHit));
	TestTrue(TEXT("Skill 3 (Dash) is valid"), PC->Server_PerformPlayerSkill_Validate(3, DummyHit));

	// Invalid SkillType
	TestFalse(TEXT("Skill 4 is invalid"), PC->Server_PerformPlayerSkill_Validate(4, DummyHit));
	TestFalse(TEXT("Skill 10 is invalid"), PC->Server_PerformPlayerSkill_Validate(10, DummyHit));
	TestFalse(TEXT("Skill 255 is invalid"), PC->Server_PerformPlayerSkill_Validate(255, DummyHit));

	// 3. Server_ExecuteShowcaseCommand_Validate
	// Valid CommandId: Non-empty FName
	TestTrue(TEXT("Zone0_ToggleSimPause is valid"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone0_ToggleSimPause")), 0.f));
	TestTrue(TEXT("Zone1_DoubleMaxHealth is valid"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("Zone1_DoubleMaxHealth")), 0.f));
	TestTrue(TEXT("RunAllQATests is valid"), PC->Server_ExecuteShowcaseCommand_Validate(FName(TEXT("RunAllQATests")), 0.f));

	// Invalid CommandId
	TestFalse(TEXT("Empty command NAME_None is invalid"), PC->Server_ExecuteShowcaseCommand_Validate(NAME_None, 0.f));
	TestFalse(TEXT("Default FName() is invalid"), PC->Server_ExecuteShowcaseCommand_Validate(FName(), 1.f));

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 3: HasZoneTag and Dummy Replication Safety
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M2Challenge_DummyReplicationAndTagsTest,
	"CoreGAS.M2Challenge.Showcase.DummyReplicationAndTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M2Challenge_DummyReplicationAndTagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseDummy* Dummy = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Dummy should be spawned"), Dummy)) return false;

	// 1. Verify bReplicates
	TestTrue(TEXT("Dummy has bReplicates enabled"), Dummy->GetIsReplicated());

	// 2. Verify HasZoneTag works without AActor::Tags (simulating client where Tags is empty)
	Dummy->Tags.Empty();
	Dummy->DummyZoneTag = FName(TEXT("Dummy2A"));
	TestTrue(TEXT("HasZoneTag finds DummyZoneTag even when AActor::Tags is empty"), Dummy->HasZoneTag(FName(TEXT("Dummy2A"))));
	TestFalse(TEXT("HasZoneTag returns false for non-matching tag"), Dummy->HasZoneTag(FName(TEXT("Dummy1A_1"))));

	// 3. Verify backward compatibility with AActor::Tags
	Dummy->Tags.Add(FName(TEXT("LegacyTag")));
	TestTrue(TEXT("HasZoneTag also checks AActor::Tags for backward compatibility"), Dummy->HasZoneTag(FName(TEXT("LegacyTag"))));

	// 4. Verify replicated properties registration
	TestTrue(TEXT("DummyDisplayName is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("DummyDisplayName")).IsSet());
	TestTrue(TEXT("RoleDescription is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("RoleDescription")).IsSet());
	TestTrue(TEXT("DummyPreset is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("DummyPreset")).IsSet());
	TestTrue(TEXT("DummyZoneTag is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("DummyZoneTag")).IsSet());
	TestTrue(TEXT("LastShieldAbsorbedInContext is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("LastShieldAbsorbedInContext")).IsSet());
	TestTrue(TEXT("LastDamageMitigated is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("LastDamageMitigated")).IsSet());
	TestTrue(TEXT("CurrentLOD is replicated"), CGAS_M2Challenge::FindLifetimeProp(Dummy, TEXT("CurrentLOD")).IsSet());

	// 5. Verify OnRep_DummyPreset material refresh
	Dummy->DummyPreset = ECGAS_DummyPreset::Sim_PromotableGuard;
	Dummy->OnRep_DummyPreset();
	// Should execute cleanly without null crashes
	TestEqual(TEXT("DummyPreset set to Sim_PromotableGuard"), Dummy->DummyPreset, ECGAS_DummyPreset::Sim_PromotableGuard);

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 4: BlockerWall Mesh Offset, Collision Toggle & Replication
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M2Challenge_BlockerWallReplicationTest,
	"CoreGAS.M2Challenge.Showcase.BlockerWallReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M2Challenge_BlockerWallReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseBlockerWall* Wall = World->SpawnActor<ACGAS_ShowcaseBlockerWall>(
		ACGAS_ShowcaseBlockerWall::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("BlockerWall should be spawned"), Wall)) return false;

	TestTrue(TEXT("BlockerWall has bReplicates enabled"), Wall->GetIsReplicated());
	TestTrue(TEXT("BlockerWall has bAlwaysRelevant enabled"), Wall->bAlwaysRelevant);

	UStaticMeshComponent* MeshComp = Wall->FindComponentByClass<UStaticMeshComponent>();
	if (!TestNotNull(TEXT("BlockerWall must have StaticMeshComponent"), MeshComp)) return false;

	// Initial state: bIsRaised = true (raised)
	TestTrue(TEXT("Initial bIsRaised is true"), Wall->bIsRaised);
	TestEqual(TEXT("Initial mesh location Z is 140.f"), static_cast<float>(MeshComp->GetRelativeLocation().Z), 140.f);
	TestEqual(TEXT("Initial collision is QueryAndPhysics"), MeshComp->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);

	// Lower wall via SetRaised(false)
	Wall->SetRaised(false);
	TestFalse(TEXT("bIsRaised is now false"), Wall->bIsRaised);
	TestEqual(TEXT("Lowered mesh location Z is -300.f"), static_cast<float>(MeshComp->GetRelativeLocation().Z), -300.f);
	TestEqual(TEXT("Lowered collision is NoCollision"), MeshComp->GetCollisionEnabled(), ECollisionEnabled::NoCollision);

	// Simulate client receiving bIsRaised = true via replication
	Wall->bIsRaised = true;
	Wall->OnRep_IsRaised();
	TestEqual(TEXT("Raised again mesh location Z is 140.f"), static_cast<float>(MeshComp->GetRelativeLocation().Z), 140.f);
	TestEqual(TEXT("Raised again collision is QueryAndPhysics"), MeshComp->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);

	// Verify bIsRaised is in lifetime replicated properties
	TestTrue(TEXT("bIsRaised is replicated"), CGAS_M2Challenge::FindLifetimeProp(Wall, TEXT("bIsRaised")).IsSet());

	// Verify ShowcaseConsole & TelemetryWall replication [P1-43 / P1-44]
	ACGAS_ShowcaseConsole* Console = World->SpawnActor<ACGAS_ShowcaseConsole>(
		ACGAS_ShowcaseConsole::StaticClass(), FVector(200.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("ShowcaseConsole should spawn"), Console))
	{
		TestTrue(TEXT("ShowcaseConsole has bReplicates enabled"), Console->GetIsReplicated());
		TestTrue(TEXT("ShowcaseConsole ReplicatedButtons is replicated"), CGAS_M2Challenge::FindLifetimeProp(Console, TEXT("ReplicatedButtons")).IsSet());
	}

	ACGAS_ShowcaseTelemetryWall* TelWall = World->SpawnActor<ACGAS_ShowcaseTelemetryWall>(
		ACGAS_ShowcaseTelemetryWall::StaticClass(), FVector(300.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("TelemetryWall should spawn"), TelWall))
	{
		TestTrue(TEXT("TelemetryWall WallTitle is replicated"), CGAS_M2Challenge::FindLifetimeProp(TelWall, TEXT("WallTitle")).IsSet());
		TestTrue(TEXT("TelemetryWall ReplicatedWallContent is replicated"), CGAS_M2Challenge::FindLifetimeProp(TelWall, TEXT("ReplicatedWallContent")).IsSet());
		TestTrue(TEXT("TelemetryWall ReplicatedWallColor is replicated"), CGAS_M2Challenge::FindLifetimeProp(TelWall, TEXT("ReplicatedWallColor")).IsSet());
	}

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 5: Level Architect Replication & Client Deterministic Registry Binding
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_M2Challenge_LevelArchitectAndRegistryBindingTest,
	"CoreGAS.M2Challenge.Showcase.LevelArchitectAndRegistryBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_M2Challenge_LevelArchitectAndRegistryBindingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World must be valid"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACGAS_ShowcaseLevelArchitect* Arch = World->SpawnActor<ACGAS_ShowcaseLevelArchitect>(
		ACGAS_ShowcaseLevelArchitect::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelArchitect should be spawned"), Arch)) return false;
	Arch->DispatchBeginPlay();

	// 1. Verify Architect Replication Flags
	TestTrue(TEXT("LevelArchitect has bReplicates enabled"), Arch->GetIsReplicated());
	TestTrue(TEXT("LevelArchitect has bAlwaysRelevant enabled"), Arch->bAlwaysRelevant);

	// 2. Verify Replicated Properties on Architect
	TestTrue(TEXT("LastActionFeedback is replicated"), CGAS_M2Challenge::FindLifetimeProp(Arch, TEXT("LastActionFeedback")).IsSet());
	TestTrue(TEXT("LatestQARecords is replicated"), CGAS_M2Challenge::FindLifetimeProp(Arch, TEXT("LatestQARecords")).IsSet());
	TestTrue(TEXT("ReplicatedSimTime is replicated"), CGAS_M2Challenge::FindLifetimeProp(Arch, TEXT("ReplicatedSimTime")).IsSet());
	TestTrue(TEXT("ReplicatedTimeDilation is replicated"), CGAS_M2Challenge::FindLifetimeProp(Arch, TEXT("ReplicatedTimeDilation")).IsSet());
	TestTrue(TEXT("bReplicatedIsPaused is replicated"), CGAS_M2Challenge::FindLifetimeProp(Arch, TEXT("bReplicatedIsPaused")).IsSet());

	// 3. Verify Deterministic Registry Binding on Client Dummy
	ACGAS_ShowcaseDummy* ClientDummy = World->SpawnActor<ACGAS_ShowcaseDummy>(
		ACGAS_ShowcaseDummy::StaticClass(), FVector(500.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ClientDummy should be spawned"), ClientDummy)) return false;

	ClientDummy->SetRole(ROLE_SimulatedProxy);
	ClientDummy->DummyZoneTag = FName(TEXT("Dummy7A_Left"));

	// Clear registries to simulate un-replicated pointer state on client
	if (USGAS_NPCComponent* Comp = ClientDummy->GetShowcaseNPCComponent())
	{
		Comp->StatRegistry = nullptr;
		Comp->TagRegistry = nullptr;
		Comp->ThresholdRuleSets.Empty();
	}

	// Trigger client binding
	ClientDummy->BindDeterministicRegistries();

	USGAS_NPCComponent* Comp = ClientDummy->GetShowcaseNPCComponent();
	if (!TestNotNull(TEXT("NPCComponent must exist on Dummy"), Comp)) return false;

	if (TestNotNull(TEXT("Client deterministic binding populates StatRegistry"), Comp->StatRegistry.Get()))
	{
		TestEqual(TEXT("Dummy7A_Left binds ActiveDecayStatRegistry with Hunger decay -120/min"),
			Comp->StatRegistry->GetConfig(ESGAS_Stat::Hunger).DecayPerMinute, -120.0f);
	}
	TestNotNull(TEXT("Client deterministic binding populates TagRegistry"), Comp->TagRegistry.Get());
	TestFalse(TEXT("Client deterministic binding populates ThresholdRuleSets"), Comp->ThresholdRuleSets.IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
