#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CCB_CombatRuleSet.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Tests/CCB_ScopedTestWorld.h"

namespace CCB_CombatRuleSetTests
{
	using FScopedWorld = FCCB_ScopedTestWorld;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CombatRuleSetSelfAndPvETest,
	"CoreCombat.Rules.SelfAndPvE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatRuleSetSelfAndPvETest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_CombatRuleSetTests::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient combat world is created"), Fixture.World))
	{
		return false;
	}
	AActor* Source = Fixture.World->SpawnActor<AActor>();
	AActor* Target = Fixture.World->SpawnActor<AActor>();
	UCCB_CombatRuleSet* Rules = NewObject<UCCB_CombatRuleSet>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("PvE source actor is created"), Source)
		|| !TestNotNull(TEXT("PvE target actor is created"), Target)
		|| !TestNotNull(TEXT("Combat rule set is created"), Rules))
	{
		return false;
	}

	FText FailureReason;
	TestFalse(TEXT("Default rules reject self damage"),
		Rules->CanDamage(Source, Source, FailureReason));
	TestFalse(TEXT("Self-damage rejection returns a reason"),
		FailureReason.IsEmpty());

	Rules->bAllowSelfDamage = true;
	TestTrue(TEXT("Self damage can be explicitly enabled"),
		Rules->CanDamage(Source, Source, FailureReason));
	TestTrue(TEXT("Successful self-damage validation clears the reason"),
		FailureReason.IsEmpty());

	TestTrue(TEXT("Default rules allow non-player PvE damage"),
		Rules->CanDamage(Source, Target, FailureReason));
	Rules->bEnablePvE = false;
	TestFalse(TEXT("Disabled PvE rejects non-player damage"),
		Rules->CanDamage(Source, Target, FailureReason));
	TestFalse(TEXT("PvE rejection returns a reason"), FailureReason.IsEmpty());
	TestFalse(TEXT("Null source is always rejected"),
		Rules->CanDamage(nullptr, Target, FailureReason));
	TestFalse(TEXT("Null target is always rejected"),
		Rules->CanDamage(Source, nullptr, FailureReason));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CombatRuleSetPlayerFriendlyFireTest,
	"CoreCombat.Rules.PlayerFriendlyFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatRuleSetPlayerFriendlyFireTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_CombatRuleSetTests::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient combat world is created"), Fixture.World))
	{
		return false;
	}
	APawn* SourcePawn = Fixture.World->SpawnActor<APawn>();
	APawn* TargetPawn = Fixture.World->SpawnActor<APawn>();
	APlayerState* SourcePlayerState = Fixture.World->SpawnActor<APlayerState>();
	APlayerState* TargetPlayerState = Fixture.World->SpawnActor<APlayerState>();
	UCCB_CombatRuleSet* Rules = NewObject<UCCB_CombatRuleSet>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("Source player pawn is created"), SourcePawn)
		|| !TestNotNull(TEXT("Target player pawn is created"), TargetPawn)
		|| !TestNotNull(TEXT("Source player state is created"), SourcePlayerState)
		|| !TestNotNull(TEXT("Target player state is created"), TargetPlayerState)
		|| !TestNotNull(TEXT("Combat rule set is created"), Rules))
	{
		return false;
	}

	SourcePawn->SetPlayerState(SourcePlayerState);
	TargetPawn->SetPlayerState(TargetPlayerState);
	if (!TestTrue(TEXT("Source pawn is player controlled"),
		SourcePawn->IsPlayerControlled())
		|| !TestTrue(TEXT("Target pawn is player controlled"),
			TargetPawn->IsPlayerControlled()))
	{
		return false;
	}

	FText FailureReason;
	// FFA default (bTreatPlayersWithoutTeamAsTeammates == false, bEnablePvP == true): teamless players can PvP
	TestTrue(TEXT("FFA default allows PvP between players without team interface"),
		Rules->CanDamage(SourcePawn, TargetPawn, FailureReason));

	// Co-op opt-in: players without team interface are treated as teammates and blocked from friendly fire
	Rules->bTreatPlayersWithoutTeamAsTeammates = true;
	TestFalse(TEXT("Co-op opt-in blocks player friendly fire"),
		Rules->CanDamage(SourcePawn, TargetPawn, FailureReason));
	TestFalse(TEXT("Friendly-fire rejection returns a reason"),
		FailureReason.IsEmpty());

	Rules->bAllowFriendlyFire = true;
	TestTrue(TEXT("Friendly fire can be explicitly enabled when PvP is enabled"),
		Rules->CanDamage(SourcePawn, TargetPawn, FailureReason));
	Rules->bEnablePvP = false;
	TestFalse(TEXT("Disabled PvP still blocks player damage"),
		Rules->CanDamage(SourcePawn, TargetPawn, FailureReason));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CombatRuleSetTargetClassificationTest,
	"CoreCombat.Rules.TargetClassificationAndScaling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatRuleSetTargetClassificationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_CombatRuleSetTests::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient world is created"), Fixture.World)) return false;

	APawn* PlayerPawn = Fixture.World->SpawnActor<APawn>();
	APlayerState* PS = Fixture.World->SpawnActor<APlayerState>();
	PlayerPawn->SetPlayerState(PS);

	AActor* AIActor = Fixture.World->SpawnActor<AActor>();

	UCCB_CombatRuleSet* Rules = NewObject<UCCB_CombatRuleSet>(GetTransientPackage());
	Rules->VsPlayer.DamageScale = 0.8f;
	Rules->VsPlayer.HeadshotDamageScale = 1.4f;
	Rules->VsAI.DamageScale = 1.2f;
	Rules->VsAI.HeadshotDamageScale = 2.5f;

	// Target Classification
	TestTrue(TEXT("Player pawn classified as Player"), Rules->IsTargetPlayer(PlayerPawn));
	TestFalse(TEXT("Non-player actor classified as AI"), Rules->IsTargetPlayer(AIActor));

	// Rule resolution routing
	const FCCB_RulesetCombat& PlayerCombatRules = Rules->GetCombatRulesForTarget(PlayerPawn);
	TestNearlyEqual(TEXT("Player damage scale matches"), PlayerCombatRules.DamageScale, 0.8f, 1e-4f);
	TestNearlyEqual(TEXT("Player headshot scale matches"), PlayerCombatRules.HeadshotDamageScale, 1.4f, 1e-4f);

	const FCCB_RulesetCombat& AICombatRules = Rules->GetCombatRulesForTarget(AIActor);
	TestNearlyEqual(TEXT("AI damage scale matches"), AICombatRules.DamageScale, 1.2f, 1e-4f);
	TestNearlyEqual(TEXT("AI headshot scale matches"), AICombatRules.HeadshotDamageScale, 2.5f, 1e-4f);

	return true;
}

#include "Subsystems/CCB_RulesetSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CombatRulesetSubsystemFallbackTest,
	"CoreCombat.Rules.SubsystemLifecycleAndFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CombatRulesetSubsystemFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_CombatRuleSetTests::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient world is created"), Fixture.World)) return false;

	UCCB_RulesetSubsystem* Subsystem = Fixture.World->GetSubsystem<UCCB_RulesetSubsystem>();
	if (!TestNotNull(TEXT("Ruleset subsystem exists in world"), Subsystem)) return false;

	// Fallback when no ruleset is assigned
	UCCB_CombatRuleSet* FallbackRuleset = Subsystem->GetActiveRuleset();
	TestNotNull(TEXT("Fallback ruleset created automatically"), FallbackRuleset);
	TestEqual(TEXT("Default server recoil replay is false"), Subsystem->ShouldServerReplayRecoil(), false);

	// Assign custom ruleset
	UCCB_CombatRuleSet* CustomRuleset = NewObject<UCCB_CombatRuleSet>(GetTransientPackage());
	CustomRuleset->bServerRecoilReplay = true;
	CustomRuleset->ValidationTolerances.BaseOriginToleranceCm = 120.0f;

	Subsystem->SetRuleset(CustomRuleset);
	TestEqual(TEXT("Active ruleset updated to custom"), Subsystem->GetActiveRuleset(), CustomRuleset);
	TestTrue(TEXT("Custom server recoil replay is true"), Subsystem->ShouldServerReplayRecoil());
	TestNearlyEqual(TEXT("Custom base origin tolerance matches"), Subsystem->GetValidationTolerances().BaseOriginToleranceCm, 120.0f, 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
