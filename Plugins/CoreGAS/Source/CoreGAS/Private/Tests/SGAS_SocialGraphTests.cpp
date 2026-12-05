// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SaveGame/SGAS_SaveGame.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Subsystems/SGAS_SocialGraphSubsystem.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_SocialGraphTypes.h"
#include "Types/SGAS_TagTypes.h"
#include "UObject/Package.h"

namespace SGAS_SocialGraphTest
{
	struct FScopedSettingsReset
	{
		~FScopedSettingsReset()
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};

	struct FRecordedThresholdEvent
	{
		FName SourceId;
		FName TargetId;
		ESGAS_SocialAxis Axis = ESGAS_SocialAxis::Affinity;
		float NewValue = 0.0f;
		FName ThresholdId;
	};
}

// -----------------------------------------------------------------------------
// Test 1: Player<->NPC & NPC<->NPC parity, asymmetry, native Sim.Relation tags, validation
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphParityAndTagsTest,
	"CoreGAS.SimGAS.SocialGraph.ParityAndNativeTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphParityAndTagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world valid"), WorldScope.IsValid())) return false;

	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SocialGraphSubsystem created"), SocialSub)) return false;

	// Verify all 8 native Sim.Relation.* tags are registered and valid.
	TestTrue(TEXT("Sim.Relation.Friend valid"), CGAS_Tags::Sim::Relation::Friend.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.Rival valid"), CGAS_Tags::Sim::Relation::Rival.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.Enemy valid"), CGAS_Tags::Sim::Relation::Enemy.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.Employer valid"), CGAS_Tags::Sim::Relation::Employer.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.Debtor valid"), CGAS_Tags::Sim::Relation::Debtor.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.Family valid"), CGAS_Tags::Sim::Relation::Family.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.WantedCriminal valid"), CGAS_Tags::Sim::Relation::WantedCriminal.GetTag().IsValid());
	TestTrue(TEXT("Sim.Relation.TrustedAlly valid"), SGAS_RelationTags::TrustedAlly.GetTag().IsValid());

	const FName PlayerId(TEXT("Player_Alpha"));
	const FName MerchantId(TEXT("Entity_Merchant"));
	const FName GuardId(TEXT("Entity_Guard"));

	// Default non-existent edge returns neutral baseline while HasEdge is false.
	TestFalse(TEXT("No edge initially"), SocialSub->HasEdge(MerchantId, PlayerId));
	const FSGAS_SocialEdge Neutral = SocialSub->GetEdge(MerchantId, PlayerId);
	TestEqual(TEXT("Neutral Affinity == 0"), Neutral.Affinity, 0.0f);
	TestEqual(TEXT("Neutral Trust == 50"), Neutral.Trust, 50.0f);
	TestEqual(TEXT("Neutral Fear == 0"), Neutral.Fear, 0.0f);
	TestEqual(TEXT("Neutral DebtCoins == 0"), Neutral.DebtCoins, 0);

	// Player <-> NPC asymmetric directed edges.
	FSGAS_SocialEdgeDelta MerchantToPlayer;
	MerchantToPlayer.AffinityDelta = 35.0f;
	MerchantToPlayer.TrustDelta = 15.0f;
	MerchantToPlayer.DebtCoinsDelta = 25;
	MerchantToPlayer.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Friend.GetTag());
	MerchantToPlayer.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());
	const FSGAS_SocialEdge EdgeMP = SocialSub->ModifyEdgeAuthoritative(MerchantId, PlayerId, MerchantToPlayer, FName(TEXT("TradeFavor")));

	FSGAS_SocialEdgeDelta PlayerToMerchant;
	PlayerToMerchant.AffinityDelta = -10.0f;
	PlayerToMerchant.DebtCoinsDelta = -25;
	const FSGAS_SocialEdge EdgePM = SocialSub->ModifyEdgeAuthoritative(PlayerId, MerchantId, PlayerToMerchant, FName(TEXT("OwedDebt")));

	// NPC <-> NPC directed edge using exact same API.
	FSGAS_SocialEdgeDelta GuardToMerchant;
	GuardToMerchant.AffinityDelta = 50.0f;
	GuardToMerchant.TrustDelta = 30.0f;
	GuardToMerchant.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::TrustedAlly.GetTag());
	SocialSub->ModifyEdgeAuthoritative(GuardId, MerchantId, GuardToMerchant, FName(TEXT("PatrolBond")));

	TestTrue(TEXT("HasEdge Merchant->Player"), SocialSub->HasEdge(MerchantId, PlayerId));
	TestTrue(TEXT("HasEdge Player->Merchant"), SocialSub->HasEdge(PlayerId, MerchantId));
	TestTrue(TEXT("HasEdge Guard->Merchant"), SocialSub->HasEdge(GuardId, MerchantId));
	TestFalse(TEXT("No reverse edge Merchant->Guard"), SocialSub->HasEdge(MerchantId, GuardId));
	TestTrue(TEXT("HasAnyRelations Merchant"), SocialSub->HasAnyRelations(MerchantId));
	TestEqual(TEXT("TotalEdgeCount == 3"), SocialSub->GetTotalEdgeCount(), 3);

	TestEqual(TEXT("Merchant->Player Affinity"), EdgeMP.Affinity, 35.0f);
	TestEqual(TEXT("Merchant->Player Trust"), EdgeMP.Trust, 65.0f);
	TestEqual(TEXT("Merchant->Player DebtCoins"), EdgeMP.DebtCoins, 25);
	TestTrue(TEXT("Merchant->Player has Friend tag"), EdgeMP.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Friend.GetTag()));
	TestTrue(TEXT("Merchant->Player has Debtor tag"), EdgeMP.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag()));

	TestEqual(TEXT("Player->Merchant Affinity asymmetric"), EdgePM.Affinity, -10.0f);
	TestEqual(TEXT("Player->Merchant DebtCoins asymmetric"), EdgePM.DebtCoins, -25);

	// Tag removal works cleanly.
	FSGAS_SocialEdgeDelta ClearDebtDelta;
	ClearDebtDelta.DebtCoinsDelta = -25;
	ClearDebtDelta.TagsToRemove.AddTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());
	const FSGAS_SocialEdge AfterRepay = SocialSub->ModifyEdgeAuthoritative(MerchantId, PlayerId, ClearDebtDelta, FName(TEXT("Repaid")));
	TestEqual(TEXT("Debt cleared to 0"), AfterRepay.DebtCoins, 0);
	TestFalse(TEXT("Debtor tag removed"), AfterRepay.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag()));
	TestTrue(TEXT("Friend tag preserved"), AfterRepay.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Friend.GetTag()));

	// Invalid self-edge and empty ID rejected.
	FSGAS_SocialEdge SelfEdge;
	SelfEdge.SourceEntityId = MerchantId;
	SelfEdge.TargetEntityId = MerchantId;
	SelfEdge.Affinity = 99.0f;
	TestFalse(TEXT("Self-edge rejected"), SocialSub->SetEdgeAuthoritative(SelfEdge));

	FSGAS_SocialEdge EmptyEdge;
	EmptyEdge.SourceEntityId = NAME_None;
	EmptyEdge.TargetEntityId = PlayerId;
	TestFalse(TEXT("Empty source rejected"), SocialSub->SetEdgeAuthoritative(EmptyEdge));

	// Clamping / sanitization enforced.
	FSGAS_SocialEdge OutOfBoundsEdge;
	OutOfBoundsEdge.SourceEntityId = GuardId;
	OutOfBoundsEdge.TargetEntityId = PlayerId;
	OutOfBoundsEdge.Affinity = 999.0f;
	OutOfBoundsEdge.Trust = -50.0f;
	OutOfBoundsEdge.Fear = 250.0f;
	TestTrue(TEXT("Out-of-bounds edge sanitized & stored"), SocialSub->SetEdgeAuthoritative(OutOfBoundsEdge));
	const FSGAS_SocialEdge Clamped = SocialSub->GetEdge(GuardId, PlayerId);
	TestEqual(TEXT("Affinity clamped to 100"), Clamped.Affinity, 100.0f);
	TestEqual(TEXT("Trust clamped to 0"), Clamped.Trust, 0.0f);
	TestEqual(TEXT("Fear clamped to 100"), Clamped.Fear, 100.0f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: SimTime lazy decay (Affinity -> 0 from +/-, Fear -> 0, DeveloperSettings scale)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphLazyDecayTest,
	"CoreGAS.SimGAS.SocialGraph.SimTimeLazyDecay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphLazyDecayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world valid"), WorldScope.IsValid())) return false;

	USGAS_SimulationSubsystem* SimSub = WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SimSub valid"), SimSub)) return false;
	if (!TestNotNull(TEXT("SocialSub valid"), SocialSub)) return false;

	SimSub->SetCurrentSimTime(0.0);

	// Positive affinity + high fear edge.
	FSGAS_SocialEdge PosEdge;
	PosEdge.SourceEntityId = FName(TEXT("NPC_A"));
	PosEdge.TargetEntityId = FName(TEXT("Player_1"));
	PosEdge.Affinity = 10.0f;
	PosEdge.Trust = 75.0f;
	PosEdge.Fear = 12.0f;
	PosEdge.DebtCoins = 30;
	PosEdge.AffinityDecayPerSimDay = 2.0f;
	PosEdge.FearDecayPerSimDay = 4.0f;
	PosEdge.LastUpdatedSimTime = 0.0;
	TestTrue(TEXT("Set PosEdge"), SocialSub->SetEdgeAuthoritative(PosEdge));

	// Negative affinity grudge edge.
	FSGAS_SocialEdge NegEdge;
	NegEdge.SourceEntityId = FName(TEXT("NPC_B"));
	NegEdge.TargetEntityId = FName(TEXT("Player_1"));
	NegEdge.Affinity = -5.0f;
	NegEdge.Fear = 10.0f;
	NegEdge.AffinityDecayPerSimDay = 2.0f;
	NegEdge.FearDecayPerSimDay = 4.0f;
	NegEdge.LastUpdatedSimTime = 0.0;
	TestTrue(TEXT("Set NegEdge"), SocialSub->SetEdgeAuthoritative(NegEdge));

	// Advance 2 SimDays (2 * 86400s).
	SimSub->SetCurrentSimTime(2.0 * FSGAS_SocialEdge::DefaultSecondsPerSimDay);

	const FSGAS_SocialEdge EvalPos2d = SocialSub->GetEdge(FName(TEXT("NPC_A")), FName(TEXT("Player_1")));
	TestTrue(TEXT("Positive Affinity decayed 10 -> 6"), FMath::IsNearlyEqual(EvalPos2d.Affinity, 6.0f, 0.01f));
	TestTrue(TEXT("Fear decayed 12 -> 4"), FMath::IsNearlyEqual(EvalPos2d.Fear, 4.0f, 0.01f));
	TestEqual(TEXT("Trust unaffected by decay"), EvalPos2d.Trust, 75.0f);
	TestEqual(TEXT("DebtCoins unaffected by decay"), EvalPos2d.DebtCoins, 30);

	const FSGAS_SocialEdge EvalNeg2d = SocialSub->GetEdge(FName(TEXT("NPC_B")), FName(TEXT("Player_1")));
	TestTrue(TEXT("Negative Affinity decayed -5 -> -1"), FMath::IsNearlyEqual(EvalNeg2d.Affinity, -1.0f, 0.01f));
	TestTrue(TEXT("NegEdge Fear decayed 10 -> 2"), FMath::IsNearlyEqual(EvalNeg2d.Fear, 2.0f, 0.01f));

	// Advance 10 SimDays: both positive & negative clamp exactly to 0.0f without overshooting.
	SimSub->SetCurrentSimTime(10.0 * FSGAS_SocialEdge::DefaultSecondsPerSimDay);
	const FSGAS_SocialEdge EvalPos10d = SocialSub->GetEdge(FName(TEXT("NPC_A")), FName(TEXT("Player_1")));
	const FSGAS_SocialEdge EvalNeg10d = SocialSub->GetEdge(FName(TEXT("NPC_B")), FName(TEXT("Player_1")));
	TestEqual(TEXT("Positive Affinity clamped to 0"), EvalPos10d.Affinity, 0.0f);
	TestEqual(TEXT("Positive Fear clamped to 0"), EvalPos10d.Fear, 0.0f);
	TestEqual(TEXT("Negative Affinity clamped to 0 (no overshoot)"), EvalNeg10d.Affinity, 0.0f);

	// Zero-fake-switch check: UCGAS_DeveloperSettings::GlobalSimDecayRateScale = 0 freezes decay.
	FCGAS_FeatureConfig FrozenCfg = UCGAS_DeveloperSettings::GetActiveConfig();
	FrozenCfg.bEnableSimGASSimulation = true;
	FrozenCfg.GlobalSimDecayRateScale = 0.0f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(FrozenCfg);

	const FSGAS_SocialEdge FrozenEval = SocialSub->GetEdge(FName(TEXT("NPC_A")), FName(TEXT("Player_1")));
	TestEqual(TEXT("GlobalSimDecayRateScale=0 freezes Affinity at stored 10"), FrozenEval.Affinity, 10.0f);
	TestEqual(TEXT("GlobalSimDecayRateScale=0 freezes Fear at stored 12"), FrozenEval.Fear, 12.0f);

	// Zero-fake-switch check: bEnableSimGASSimulation = false also freezes decay.
	FrozenCfg.bEnableSimGASSimulation = false;
	FrozenCfg.GlobalSimDecayRateScale = 2.0f;
	UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(FrozenCfg);

	const FSGAS_SocialEdge DisabledSimEval = SocialSub->GetEdge(FName(TEXT("NPC_A")), FName(TEXT("Player_1")));
	TestEqual(TEXT("bEnableSimGASSimulation=false freezes Affinity"), DisabledSimEval.Affinity, 10.0f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: Threshold crossing delegate firing (all 5 thresholds + edge-change delegate + no re-fire spam)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphThresholdCrossingTest,
	"CoreGAS.SimGAS.SocialGraph.ThresholdCrossings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphThresholdCrossingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world valid"), WorldScope.IsValid())) return false;

	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SocialSub valid"), SocialSub)) return false;

	int32 EdgeChangedCount = 0;
	FName LastReason = NAME_None;
	SocialSub->OnSocialEdgeChangedNative.AddLambda(
		[&](FName, FName, const FSGAS_SocialEdge&, const FSGAS_SocialEdge&, FName Reason)
		{
			++EdgeChangedCount;
			LastReason = Reason;
		});

	TArray<SGAS_SocialGraphTest::FRecordedThresholdEvent> ThresholdEvents;
	SocialSub->OnSocialThresholdCrossedNative.AddLambda(
		[&](FName SourceId, FName TargetId, ESGAS_SocialAxis Axis, float NewValue, FName ThresholdId)
		{
			SGAS_SocialGraphTest::FRecordedThresholdEvent Ev;
			Ev.SourceId = SourceId;
			Ev.TargetId = TargetId;
			Ev.Axis = Axis;
			Ev.NewValue = NewValue;
			Ev.ThresholdId = ThresholdId;
			ThresholdEvents.Add(Ev);
		});

	const FName Src(TEXT("NPC_Victim"));
	const FName Tgt(TEXT("Player_Thief"));

	// 1. Cross HostileGrudge (Affinity <= -45) & TrustBroken (Trust <= 20) & HighDebt (DebtCoins >= 40) & Intimidated (Fear >= 65).
	FSGAS_SocialEdgeDelta CrimeDelta;
	CrimeDelta.AffinityDelta = -50.0f;
	CrimeDelta.TrustDelta = -35.0f; // 50 -> 15
	CrimeDelta.FearDelta = 70.0f;
	CrimeDelta.DebtCoinsDelta = 50;
	SocialSub->ModifyEdgeAuthoritative(Src, Tgt, CrimeDelta, FName(TEXT("Robbery")));

	TestEqual(TEXT("EdgeChanged fired once"), EdgeChangedCount, 1);
	TestEqual(TEXT("EdgeChanged reason matches"), LastReason, FName(TEXT("Robbery")));
	TestEqual(TEXT("4 thresholds crossed simultaneously"), ThresholdEvents.Num(), 4);

	auto HasThreshold = [&](FName ThresholdId, ESGAS_SocialAxis Axis) -> bool
	{
		for (const SGAS_SocialGraphTest::FRecordedThresholdEvent& Ev : ThresholdEvents)
		{
			if (Ev.SourceId == Src && Ev.TargetId == Tgt && Ev.ThresholdId == ThresholdId && Ev.Axis == Axis) return true;
		}
		return false;
	};

	TestTrue(TEXT("HostileGrudge fired"), HasThreshold(USGAS_SocialGraphSubsystem::ThresholdId_HostileGrudge, ESGAS_SocialAxis::Affinity));
	TestTrue(TEXT("TrustBroken fired"), HasThreshold(USGAS_SocialGraphSubsystem::ThresholdId_TrustBroken, ESGAS_SocialAxis::Trust));
	TestTrue(TEXT("Intimidated fired"), HasThreshold(USGAS_SocialGraphSubsystem::ThresholdId_Intimidated, ESGAS_SocialAxis::Fear));
	TestTrue(TEXT("HighDebt fired"), HasThreshold(USGAS_SocialGraphSubsystem::ThresholdId_HighDebt, ESGAS_SocialAxis::DebtCoins));

	// 2. Further drop while already past threshold must NOT duplicate-fire.
	ThresholdEvents.Reset();
	FSGAS_SocialEdgeDelta DeeperGrudge;
	DeeperGrudge.AffinityDelta = -10.0f; // -50 -> -60
	DeeperGrudge.FearDelta = 5.0f;       // 70 -> 75
	DeeperGrudge.DebtCoinsDelta = 10;    // 50 -> 60
	DeeperGrudge.TrustDelta = -5.0f;     // 15 -> 10
	SocialSub->ModifyEdgeAuthoritative(Src, Tgt, DeeperGrudge, FName(TEXT("Insult")));
	TestEqual(TEXT("No duplicate threshold firing while remaining past threshold"), ThresholdEvents.Num(), 0);

	// 3. Cross CloseAlly (Affinity >= 60) on another edge.
	FSGAS_SocialEdgeDelta AllyDelta;
	AllyDelta.AffinityDelta = 65.0f;
	SocialSub->ModifyEdgeAuthoritative(FName(TEXT("NPC_Ally")), FName(TEXT("Player_Hero")), AllyDelta, FName(TEXT("SavedLife")));
	TestEqual(TEXT("CloseAlly threshold fired"), ThresholdEvents.Num(), 1);
	if (ThresholdEvents.Num() == 1)
	{
		TestEqual(TEXT("ThresholdId == CloseAlly"), ThresholdEvents[0].ThresholdId, USGAS_SocialGraphSubsystem::ThresholdId_CloseAlly);
		TestEqual(TEXT("Axis == Affinity"), ThresholdEvents[0].Axis, ESGAS_SocialAxis::Affinity);
		TestEqual(TEXT("NewValue == 65"), ThresholdEvents[0].NewValue, 65.0f);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: GetRelationsForEntity tension sorting & MaxCount truncation
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphTensionSortingTest,
	"CoreGAS.SimGAS.SocialGraph.TensionSorting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphTensionSortingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world valid"), WorldScope.IsValid())) return false;

	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SocialSub valid"), SocialSub)) return false;

	const FName Src(TEXT("NPC_Center"));

	// Edge 1: Mild acquaintance (lowest tension).
	{
		FSGAS_SocialEdge E;
		E.SourceEntityId = Src;
		E.TargetEntityId = FName(TEXT("Entity_Acquaintance"));
		E.Affinity = 10.0f;
		E.Trust = 55.0f;
		SocialSub->SetEdgeAuthoritative(E);
	}
	// Edge 2: Major debtor (medium-high tension).
	{
		FSGAS_SocialEdge E;
		E.SourceEntityId = Src;
		E.TargetEntityId = FName(TEXT("Entity_Debtor"));
		E.Affinity = -15.0f;
		E.Trust = 35.0f;
		E.DebtCoins = 80;
		E.RelationTags.AddTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());
		SocialSub->SetEdgeAuthoritative(E);
	}
	// Edge 3: Sworn enemy (highest tension).
	{
		FSGAS_SocialEdge E;
		E.SourceEntityId = Src;
		E.TargetEntityId = FName(TEXT("Entity_SwornEnemy"));
		E.Affinity = -85.0f;
		E.Trust = 5.0f;
		E.Fear = 40.0f;
		E.RelationTags.AddTag(CGAS_Tags::Sim::Relation::Enemy.GetTag());
		SocialSub->SetEdgeAuthoritative(E);
	}

	// Sorted by tension descending, truncated to top 2.
	const TArray<FSGAS_SocialEdge> Top2 = SocialSub->GetRelationsForEntity(Src, 2, /*bSortByTension=*/true);
	TestEqual(TEXT("Top2 returns 2 edges"), Top2.Num(), 2);
	if (Top2.Num() == 2)
	{
		TestEqual(TEXT("Rank #1 is SwornEnemy"), Top2[0].TargetEntityId, FName(TEXT("Entity_SwornEnemy")));
		TestEqual(TEXT("Rank #2 is Debtor"), Top2[1].TargetEntityId, FName(TEXT("Entity_Debtor")));
		TestTrue(TEXT("Rank #1 tension > Rank #2 tension"), Top2[0].ComputeTensionScore() > Top2[1].ComputeTensionScore());
	}

	// Sorted alphabetically when bSortByTension == false.
	const TArray<FSGAS_SocialEdge> AlphaAll = SocialSub->GetRelationsForEntity(Src, 8, /*bSortByTension=*/false);
	TestEqual(TEXT("AlphaAll returns 3 edges"), AlphaAll.Num(), 3);
	if (AlphaAll.Num() == 3)
	{
		TestEqual(TEXT("Alpha #1 Acquaintance"), AlphaAll[0].TargetEntityId, FName(TEXT("Entity_Acquaintance")));
		TestEqual(TEXT("Alpha #2 Debtor"), AlphaAll[1].TargetEntityId, FName(TEXT("Entity_Debtor")));
		TestEqual(TEXT("Alpha #3 SwornEnemy"), AlphaAll[2].TargetEntityId, FName(TEXT("Entity_SwornEnemy")));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: NM_Client authority rejection
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphClientAuthorityRejectionTest,
	"CoreGAS.SimGAS.SocialGraph.ClientAuthorityRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphClientAuthorityRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("Test world valid"), WorldScope.IsValid())) return false;

	USGAS_SocialGraphSubsystem* SocialSub = USGAS_SocialGraphSubsystem::Get(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("SocialSub valid"), SocialSub)) return false;

	const FName Src(TEXT("NPC_A"));
	const FName Tgt(TEXT("Player_Client"));

	// Seed one authoritative edge first.
	FSGAS_SocialEdge Seed;
	Seed.SourceEntityId = Src;
	Seed.TargetEntityId = Tgt;
	Seed.Affinity = 20.0f;
	Seed.DebtCoins = 15;
	TestTrue(TEXT("Seed edge on authority"), SocialSub->SetEdgeAuthoritative(Seed));

	int32 ChangeEventsOnClient = 0;
	int32 ThresholdEventsOnClient = 0;
	SocialSub->OnSocialEdgeChangedNative.AddLambda(
		[&](FName, FName, const FSGAS_SocialEdge&, const FSGAS_SocialEdge&, FName) { ++ChangeEventsOnClient; });
	SocialSub->OnSocialThresholdCrossedNative.AddLambda(
		[&](FName, FName, ESGAS_SocialAxis, float, FName) { ++ThresholdEventsOnClient; });

	// Simulate NM_Client (no authority).
	SocialSub->SetAuthorityOverrideForTests(false);
	TestFalse(TEXT("HasSocialGraphAuthority is false on simulated client"), SocialSub->HasSocialGraphAuthority());

	FSGAS_SocialEdge Tamper;
	Tamper.SourceEntityId = Src;
	Tamper.TargetEntityId = Tgt;
	Tamper.Affinity = -100.0f;
	TestFalse(TEXT("Client SetEdgeAuthoritative rejected"), SocialSub->SetEdgeAuthoritative(Tamper));

	FSGAS_SocialEdgeDelta TamperDelta;
	TamperDelta.AffinityDelta = -80.0f;
	TamperDelta.DebtCoinsDelta = 500;
	const FSGAS_SocialEdge AfterModify = SocialSub->ModifyEdgeAuthoritative(Src, Tgt, TamperDelta);
	TestEqual(TEXT("Affinity unchanged after client Modify"), AfterModify.Affinity, 20.0f);
	TestEqual(TEXT("DebtCoins unchanged after client Modify"), AfterModify.DebtCoins, 15);

	TestFalse(TEXT("Client RemoveEdgeAuthoritative rejected"), SocialSub->RemoveEdgeAuthoritative(Src, Tgt));

	TArray<FSGAS_SocialEdge> EmptyImport;
	SocialSub->ImportEdgesFromSave(EmptyImport);
	SocialSub->ClearAllEdges();
	TestTrue(TEXT("Existing edge untouched by client Import/Clear"), SocialSub->HasEdge(Src, Tgt));
	TestEqual(TEXT("No EdgeChanged broadcast on rejected client ops"), ChangeEventsOnClient, 0);
	TestEqual(TEXT("No ThresholdCrossed broadcast on rejected client ops"), ThresholdEventsOnClient, 0);

	// Restore authority cleanly.
	SocialSub->SetAuthorityOverrideForTests(TOptional<bool>());
	TestTrue(TEXT("Authority restored"), SocialSub->HasSocialGraphAuthority());

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: SaveGame export/import round-trip & v1 backward compatibility
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SocialGraphSaveGameRoundtripTest,
	"CoreGAS.SimGAS.SocialGraph.SaveGameRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SocialGraphSaveGameRoundtripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	SGAS_SocialGraphTest::FScopedSettingsReset SettingsGuard;

	FCGAS_TestWorldScope WorldA;
	FCGAS_TestWorldScope WorldB;
	if (!TestTrue(TEXT("WorldA valid"), WorldA.IsValid())) return false;
	if (!TestTrue(TEXT("WorldB valid"), WorldB.IsValid())) return false;

	USGAS_SocialGraphSubsystem* GraphA = USGAS_SocialGraphSubsystem::Get(WorldA.GetWorld());
	USGAS_SocialGraphSubsystem* GraphB = USGAS_SocialGraphSubsystem::Get(WorldB.GetWorld());
	if (!TestNotNull(TEXT("GraphA valid"), GraphA)) return false;
	if (!TestNotNull(TEXT("GraphB valid"), GraphB)) return false;

	FSGAS_SocialEdge Edge1;
	Edge1.SourceEntityId = FName(TEXT("NPC_Blacksmith"));
	Edge1.TargetEntityId = FName(TEXT("Player_Host"));
	Edge1.Affinity = -60.0f;
	Edge1.Trust = 12.0f;
	Edge1.Fear = 25.0f;
	Edge1.DebtCoins = 45;
	Edge1.RelationTags.AddTag(CGAS_Tags::Sim::Relation::Enemy.GetTag());
	Edge1.RelationTags.AddTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());
	TestTrue(TEXT("Set Edge1 in WorldA"), GraphA->SetEdgeAuthoritative(Edge1));

	FSGAS_SocialEdge Edge2;
	Edge2.SourceEntityId = FName(TEXT("NPC_Guard"));
	Edge2.TargetEntityId = FName(TEXT("NPC_Blacksmith"));
	Edge2.Affinity = 70.0f;
	Edge2.Trust = 88.0f;
	Edge2.RelationTags.AddTag(CGAS_Tags::Sim::Relation::TrustedAlly.GetTag());
	TestTrue(TEXT("Set Edge2 in WorldA"), GraphA->SetEdgeAuthoritative(Edge2));

	// Capture from WorldA via USGAS_SaveGame.
	USGAS_SaveGame* Save = NewObject<USGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame created"), Save)) return false;
	Save->CaptureFromWorld(WorldA.GetWorld());
	TestEqual(TEXT("SaveGame captured 2 social edges"), Save->SocialGraphEdges.Num(), 2);

	// Track thresholds on WorldB to verify ImportEdgesFromSave does NOT spuriously fire wakeups on load.
	int32 ThresholdsOnLoad = 0;
	GraphB->OnSocialThresholdCrossedNative.AddLambda(
		[&](FName, FName, ESGAS_SocialAxis, float, FName) { ++ThresholdsOnLoad; });

	// Apply to WorldB via USGAS_SaveGame.
	Save->ApplyToWorld(WorldB.GetWorld());
	TestEqual(TEXT("WorldB restored 2 social edges"), GraphB->GetTotalEdgeCount(), 2);
	TestEqual(TEXT("No spurious threshold broadcasts on save load"), ThresholdsOnLoad, 0);

	const FSGAS_SocialEdge Restored1 = GraphB->GetEdge(FName(TEXT("NPC_Blacksmith")), FName(TEXT("Player_Host")));
	TestEqual(TEXT("Restored1 Affinity"), Restored1.Affinity, -60.0f);
	TestEqual(TEXT("Restored1 Trust"), Restored1.Trust, 12.0f);
	TestEqual(TEXT("Restored1 Fear"), Restored1.Fear, 25.0f);
	TestEqual(TEXT("Restored1 DebtCoins"), Restored1.DebtCoins, 45);
	TestTrue(TEXT("Restored1 Enemy tag"), Restored1.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Enemy.GetTag()));
	TestTrue(TEXT("Restored1 Debtor tag"), Restored1.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag()));

	const FSGAS_SocialEdge Restored2 = GraphB->GetEdge(FName(TEXT("NPC_Guard")), FName(TEXT("NPC_Blacksmith")));
	TestEqual(TEXT("Restored2 Affinity"), Restored2.Affinity, 70.0f);
	TestEqual(TEXT("Restored2 Trust"), Restored2.Trust, 88.0f);
	TestTrue(TEXT("Restored2 TrustedAlly tag"), Restored2.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::TrustedAlly.GetTag()));

	// Backward compatibility: legacy v1 save with empty SocialGraphEdges loads cleanly without wiping WorldB.
	USGAS_SaveGame* LegacyV1Save = NewObject<USGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("LegacyV1Save created"), LegacyV1Save)) return false;
	LegacyV1Save->SaveVersion = 1;
	LegacyV1Save->SocialGraphEdges.Reset();
	LegacyV1Save->ApplyToWorld(WorldB.GetWorld());
	TestEqual(TEXT("Legacy v1 save preserves existing WorldB social graph"), GraphB->GetTotalEdgeCount(), 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
