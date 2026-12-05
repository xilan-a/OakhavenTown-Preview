// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GWM_TestFixtures.h"
#include "Tests/GWM_MockQuestObjects.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/SceneComponent.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

// ============================================================
// 测试 1：追踪目标生命周期与状态机转换
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingTargetLifecycleTest,
	"GeneralWorldMap.Tracking.TargetLifecycleAndStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingTargetLifecycleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("TrackingSubsystem"), TrackingSub)) return false;

	TestEqual(TEXT("Initial state is Invalid"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Invalid);
	TestFalse(TEXT("Initial TargetId is invalid"), TrackingSub->GetPrimaryTargetId().IsValid());

	FGWM_TrackableId InvalidId;
	TestFalse(TEXT("SetPrimaryTarget with invalid ID returns false"), TrackingSub->SetPrimaryTarget(InvalidId));
	TestEqual(TEXT("State remains Invalid after invalid ID"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Invalid);

	FGWM_TrackableId UnresolvedId;
	UnresolvedId.SemanticTag = GWM_Tags::Map::POI::QuestTracking;
	const bool bSetResult = TrackingSub->SetPrimaryTarget(UnresolvedId);
	TestFalse(TEXT("SetPrimaryTarget for unresolved ID returns false"), bSetResult);
	TestEqual(TEXT("Target ID matches unresolved ID"), TrackingSub->GetPrimaryTargetId(), UnresolvedId);
	TestEqual(TEXT("State is Unresolved"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Unresolved);

	TrackingSub->CompletePrimaryTarget();
	TestEqual(TEXT("State transitions to Completed"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Completed);
	TrackingSub->ForceUpdateSnapshot();
	TestEqual(TEXT("State remains Completed after update tick"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Completed);

	TrackingSub->ClearPrimaryTarget();
	TestEqual(TEXT("State returns to Invalid after Clear"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Invalid);
	TestFalse(TEXT("TargetId is cleared"), TrackingSub->GetPrimaryTargetId().IsValid());

	return true;
}

// ============================================================
// 测试 2：POI 目标解析与配置映射
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingPOITargetResolutionTest,
	"GeneralWorldMap.Tracking.POITargetResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingPOITargetResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), MapSub) || !TestNotNull(TEXT("TrackingSubsystem"), TrackingSub)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor"), TestActor)) return false;
	USceneComponent* SceneRoot = NewObject<USceneComponent>(TestActor);
	TestActor->SetRootComponent(SceneRoot);
	SceneRoot->RegisterComponent();
	TestActor->SetActorLocation(FVector(2000.0f, 2000.0f, 0.0f));

	UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(TestActor);
	if (!TestNotNull(TEXT("POIComp"), POIComp)) return false;
	POIComp->StablePOIId = FGuid::NewGuid();
	POIComp->LocationName = FText::FromString(TEXT("Blacksmith"));
	POIComp->POIType = GWM_Tags::Map::POI::Merchant;
	POIComp->ArrivalRadius = 450.0f;
	POIComp->DisplayPriority = 5;
	POIComp->bCanTrack = true;
	TestActor->AddInstanceComponent(POIComp);

	const EGWM_POIRegisterResult RegRes = MapSub->RegisterPOI(POIComp);
	TestEqual(TEXT("POI registered successfully"), RegRes, EGWM_POIRegisterResult::Success);

	const bool bTrackResult = TrackingSub->SetPrimaryTargetFromPOI(POIComp);
	TestTrue(TEXT("SetPrimaryTargetFromPOI returns true"), bTrackResult);
	TestEqual(TEXT("State transitions to Active"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Active);

	const FGWM_TrackingTarget& Target = TrackingSub->GetPrimaryTarget();
	TestEqual(TEXT("Target StableId matches"), Target.TrackableId.StableId, POIComp->GetStablePOIId());
	TestEqual(TEXT("Target DisplayName matches"), Target.DisplayName.ToString(), TEXT("Blacksmith"));
	TestEqual(TEXT("Target ArrivalRadius matches"), Target.ArrivalRadius, 450.0f);
	TestEqual(TEXT("Target SourceType is POI"), Target.SourceType, EGWM_TrackingSourceType::POI);

	return true;
}

// ============================================================
// 测试 3：QuestTracking 作为 Provider 接入与目标解析联动
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingQuestProviderResolutionTest,
	"GeneralWorldMap.Tracking.QuestProviderResolutionAndIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingQuestProviderResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("TrackingSubsystem"), TrackingSub) || !TestNotNull(TEXT("QuestTrackingSubsystem"), QuestSub)) return false;

	TrackingSub->RegisterTrackingProvider(QuestSub);

	FGWM_TrackableId QuestTargetId;
	QuestTargetId.SemanticTag = GWM_Tags::Map::POI::QuestTracking;

	TrackingSub->SetPrimaryTarget(QuestTargetId);
	TestEqual(TEXT("Initially Unresolved when quest data absent"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Unresolved);

	FGWM_QuestSourceData SourceData;
	SourceData.QuestTag = GWM_Tags::Map::POI::QuestTracking;
	SourceData.StageOrdinal = 1;
	SourceData.WorldLocations.Add(FVector(1500.0f, 2500.0f, 50.0f));

	QuestSub->UpdateQuestSources(World, { SourceData });

	const bool bResolved = TrackingSub->SetPrimaryTarget(QuestTargetId);
	TestTrue(TEXT("SetPrimaryTarget resolved via QuestSub Provider"), bResolved);
	TestEqual(TEXT("State transitions to Active"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Active);

	const FGWM_TrackingTarget& Target = TrackingSub->GetPrimaryTarget();
	TestEqual(TEXT("Target SourceType is Quest"), Target.SourceType, EGWM_TrackingSourceType::Quest);
	TestEqual(TEXT("Target WorldLocation matches quest point"), Target.WorldLocation, FVector(1500.0f, 2500.0f, 50.0f));

	return true;
}

// ============================================================
// 测试 4：FGWM_TrackableId 判等性与哈希一致性测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackableIdEquivalenceAndHashTest,
	"GeneralWorldMap.Tracking.TrackableIdEquivalenceAndHash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackableIdEquivalenceAndHashTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	const FGuid GuidA = FGuid::NewGuid();
	const FGuid GuidB = FGuid::NewGuid();

	FGWM_TrackableId IdA1;
	IdA1.StableId = GuidA;
	IdA1.SemanticTag = GWM_Tags::Map::POI::Merchant;

	FGWM_TrackableId IdA2;
	IdA2.StableId = GuidA;
	IdA2.SemanticTag = GWM_Tags::Map::POI::Town;

	TestTrue(TEXT("IDs with same StableId are equal"), IdA1 == IdA2);
	TestEqual(TEXT("Hashes of equal StableId IDs are identical"), GetTypeHash(IdA1), GetTypeHash(IdA2));

	FGWM_TrackableId IdB;
	IdB.StableId = GuidB;
	TestFalse(TEXT("IDs with different StableId are NOT equal"), IdA1 == IdB);

	FGWM_TrackableId IdNoStable;
	IdNoStable.SemanticTag = GWM_Tags::Map::POI::Merchant;
	TestFalse(TEXT("ID with StableId vs without StableId are NOT equal"), IdA1 == IdNoStable);
	TestFalse(TEXT("Reverse comparison also NOT equal"), IdNoStable == IdA1);

	FGWM_TrackableId IdQuestStep1;
	IdQuestStep1.SemanticTag = GWM_Tags::Map::POI::QuestTracking;
	IdQuestStep1.ExternalId = FName(TEXT("Step1"));

	FGWM_TrackableId IdQuestStep2;
	IdQuestStep2.SemanticTag = GWM_Tags::Map::POI::QuestTracking;
	IdQuestStep2.ExternalId = FName(TEXT("Step2"));

	TestFalse(TEXT("Same tag with different ExternalId are NOT equal"), IdQuestStep1 == IdQuestStep2);

	FGWM_TrackableId IdQuestStep1Copy;
	IdQuestStep1Copy.SemanticTag = GWM_Tags::Map::POI::QuestTracking;
	IdQuestStep1Copy.ExternalId = FName(TEXT("Step1"));

	TestTrue(TEXT("Identical SemanticTag and ExternalId are equal"), IdQuestStep1 == IdQuestStep1Copy);
	TestEqual(TEXT("Hashes of identical semantic IDs are identical"), GetTypeHash(IdQuestStep1), GetTypeHash(IdQuestStep1Copy));

	FGWM_TrackableId Invalid1;
	FGWM_TrackableId Invalid2;
	TestTrue(TEXT("Two invalid IDs are equal"), Invalid1 == Invalid2);
	TestEqual(TEXT("Invalid ID hash is 0"), GetTypeHash(Invalid1), 0u);
	TestFalse(TEXT("Valid ID vs Invalid ID are NOT equal"), IdA1 == Invalid1);

	TSet<FGWM_TrackableId> IdSet;
	IdSet.Add(IdA1);
	IdSet.Add(IdQuestStep1);
	TestTrue(TEXT("TSet finds IdA2 via StableId"), IdSet.Contains(IdA2));
	TestTrue(TEXT("TSet finds IdQuestStep1Copy"), IdSet.Contains(IdQuestStep1Copy));
	TestFalse(TEXT("TSet does not false-positive on IdQuestStep2"), IdSet.Contains(IdQuestStep2));
	TestFalse(TEXT("TSet does not false-positive on IdNoStable"), IdSet.Contains(IdNoStable));

	return true;
}

// ============================================================
// 测试 5：CustomMarker 2D 水平距离与观察者高程追踪测试（P2-18：移除重复 AddController 与裸 LP 泄漏）
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingCustomMarker2DDistanceTest,
	"GeneralWorldMap.Tracking.CustomMarker2DDistanceAndObserverZ",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingCustomMarker2DDistanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), MapSub) || !TestNotNull(TEXT("TrackingSubsystem"), TrackingSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(10000.0f, 10000.0f);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	MapSub->SetMapDataAsset(DataAsset);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PC->Possess(Pawn);
	Pawn->SetActorLocation(FVector(0.0f, 0.0f, 5000.0f));

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(Pawn);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();
	MapSub->RegisterPlayerProxy(Proxy);

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.5f, 0.5f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("CustomMarker added"), Proxy->CustomMarkers.Num(), 1)) return false;

	const FGWM_CustomMarker& Marker = Proxy->CustomMarkers[0];
	FGWM_TrackableId MarkerId;
	MarkerId.StableId = Marker.MarkerID;
	MarkerId.SemanticTag = Marker.IconTag;

	const bool bTrackResult = TrackingSub->SetPrimaryTarget(MarkerId);
	TestTrue(TEXT("SetPrimaryTarget for CustomMarker succeeds"), bTrackResult);

	const FGWM_TrackingTarget& Target = TrackingSub->GetPrimaryTarget();
	TestEqual(TEXT("Target SourceType is CustomMarker"), Target.SourceType, EGWM_TrackingSourceType::CustomMarker);
	TestEqual(TEXT("Target WorldLocation Z aligns with observer Z"), Target.WorldLocation.Z, 5000.0);
	TestEqual(TEXT("Tracking state is Reached via 2D horizontal distance"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Reached);

	return true;
}

// ============================================================
// 回归测试（P1-14 / P1-18）：
//   1. 等距切目标重置节流缓存并派发快照更新
//   2. 不可追踪目标拒绝且不破坏原有有效目标
//   3. 退化态（Hidden / Unresolved / ClearPrimaryTarget）清零脏快照字段
//   4. 直达 Reached 终态无虚假 Active 中间态
//   5. 多人模式下观察者绝不抓取远端队友坐标
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingThrottleResetAndDegenerateSnapshotTest,
	"GeneralWorldMap.Tracking.EquidistantSwitchThrottleAndDegenerateCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingThrottleResetAndDegenerateSnapshotTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// --- Part A: 等距切换节流重置、不可追踪保护、退化态清零快照与无虚假中间态 ---
	{
		GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
		UWorld* World = TestWorld.Get();
		if (!TestNotNull(TEXT("TestWorld"), World)) return false;

		UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
		UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
		if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

		APlayerController* PC = World->SpawnActor<APlayerController>();
		APawn* Pawn = World->SpawnActor<APawn>();
		if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;
		ULocalPlayer* LP = TestWorld.AttachLocalPlayer(PC);
		if (!TestNotNull(TEXT("LocalPlayer"), LP)) return false;

		USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
		Pawn->SetRootComponent(PawnRoot);
		PawnRoot->RegisterComponent();
		PC->Possess(Pawn);
		Pawn->SetActorLocation(FVector::ZeroVector);

		auto SpawnPOI = [World, MapSub](const FVector& Loc, bool bCanTrack, bool bShowWhenUnrevealed, FGameplayTag RegionTag, float ArrivalRadius) -> UGWM_MapPOIComponent*
		{
			AActor* Actor = World->SpawnActor<AActor>();
			if (!Actor) return nullptr;
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			Actor->SetActorLocation(Loc);

			UGWM_MapPOIComponent* POI = NewObject<UGWM_MapPOIComponent>(Actor);
			POI->StablePOIId = FGuid::NewGuid();
			POI->POIType = GWM_Tags::Map::POI::Town;
			POI->RegionTag = RegionTag;
			POI->bCanTrack = bCanTrack;
			POI->bShowWhenUnrevealed = bShowWhenUnrevealed;
			POI->ArrivalRadius = ArrivalRadius;
			Actor->AddInstanceComponent(POI);
			MapSub->RegisterPOI(POI);
			return POI;
		};

		UGWM_MapPOIComponent* POI_East = SpawnPOI(FVector(2000.0f, 0.0f, 0.0f), true, true, FGameplayTag(), 300.0f);
		UGWM_MapPOIComponent* POI_West = SpawnPOI(FVector(-2000.0f, 0.0f, 0.0f), true, true, FGameplayTag(), 300.0f);
		UGWM_MapPOIComponent* POI_Untrackable = SpawnPOI(FVector(0.0f, 2000.0f, 0.0f), false, true, FGameplayTag(), 300.0f);
		UGWM_MapPOIComponent* POI_Hidden = SpawnPOI(FVector(0.0f, -2000.0f, 0.0f), true, false, GWM_Tags::Map::Region::SnowMountain, 300.0f);
		UGWM_MapPOIComponent* POI_ImmediateReached = SpawnPOI(FVector(100.0f, 0.0f, 0.0f), true, true, FGameplayTag(), 500.0f);
		if (!TestNotNull(TEXT("POI_East"), POI_East) || !TestNotNull(TEXT("POI_West"), POI_West)
			|| !TestNotNull(TEXT("POI_Untrackable"), POI_Untrackable) || !TestNotNull(TEXT("POI_Hidden"), POI_Hidden)
			|| !TestNotNull(TEXT("POI_ImmediateReached"), POI_ImmediateReached)) return false;

		UGWM_TestDelegateSpy* Spy = NewObject<UGWM_TestDelegateSpy>(World);
		if (!TestNotNull(TEXT("DelegateSpy"), Spy)) return false;
		TrackingSub->OnTrackingSnapshotUpdated.AddUniqueDynamic(Spy, &UGWM_TestDelegateSpy::HandleTrackingSnapshot);
		TrackingSub->OnTrackingStateChanged.AddUniqueDynamic(Spy, &UGWM_TestDelegateSpy::HandleTrackingStateChanged);

		// 1. 等距切目标（均为 2000cm，差值 0 <= 10cm 阈值）必须重置节流并再次广播快照
		TestTrue(TEXT("Track POI_East succeeds"), TrackingSub->SetPrimaryTargetFromPOI(POI_East));
		TestEqual(TEXT("Snapshot broadcast count is 1 after POI_East"), Spy->TrackingSnapshotCount, 1);
		TestEqual(TEXT("Snapshot 1 targets POI_East"), Spy->LastTrackingSnapshot.TargetId.StableId, POI_East->GetStablePOIId());

		TestTrue(TEXT("Switch to equidistant POI_West succeeds"), TrackingSub->SetPrimaryTargetFromPOI(POI_West));
		TestEqual(TEXT("Equidistant switch resets throttle and increments snapshot broadcast to 2"), Spy->TrackingSnapshotCount, 2);
		TestEqual(TEXT("Snapshot 2 targets POI_West"), Spy->LastTrackingSnapshot.TargetId.StableId, POI_West->GetStablePOIId());
		TestEqual(TEXT("Snapshot 2 location matches POI_West"), Spy->LastTrackingSnapshot.TargetLocation, FVector(-2000.0f, 0.0f, 0.0f));

		// 2. 拒绝 bCanTrack=false 目标且不得破坏当前有效的 POI_West 追踪
		TestFalse(TEXT("Untrackable POI rejected"), TrackingSub->SetPrimaryTargetFromPOI(POI_Untrackable));
		TestEqual(TEXT("Existing valid primary target POI_West preserved"),
			TrackingSub->GetPrimaryTargetId().StableId, POI_West->GetStablePOIId());
		TestEqual(TEXT("State remains Active after rejecting untrackable target"),
			TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Active);

		// 3. 退化至 Hidden 状态时清零坐标、方向、距离与视口标记
		TestTrue(TEXT("Switch to fog-locked POI_Hidden"), TrackingSub->SetPrimaryTargetFromPOI(POI_Hidden));
		TestEqual(TEXT("State transitions to Hidden"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Hidden);
		const FGWM_TrackingSnapshot& HiddenSnap = TrackingSub->GetTrackingSnapshot();
		TestTrue(TEXT("Hidden snapshot zeros TargetLocation"), HiddenSnap.TargetLocation.IsZero());
		TestTrue(TEXT("Hidden snapshot zeros PlayerLocation"), HiddenSnap.PlayerLocation.IsZero());
		TestTrue(TEXT("Hidden snapshot zeros Direction2D"), HiddenSnap.Direction2D.IsZero());
		TestEqual(TEXT("Hidden snapshot zeros Distance"), HiddenSnap.Distance, 0.0f);
		TestFalse(TEXT("Hidden snapshot clears bIsInViewport"), HiddenSnap.bIsInViewport);
		TestFalse(TEXT("Hidden snapshot clears bIsClampedToScreenEdge"), HiddenSnap.bIsClampedToScreenEdge);

		// 4. 恢复活跃后再 ClearPrimaryTarget()，校验快照彻底归零
		TestTrue(TEXT("Re-track POI_East"), TrackingSub->SetPrimaryTargetFromPOI(POI_East));
		TestTrue(TEXT("Active POI_East has non-zero distance"), TrackingSub->GetTrackingSnapshot().Distance > 1000.0f);
		TrackingSub->ClearPrimaryTarget();
		const FGWM_TrackingSnapshot& ClearedSnap = TrackingSub->GetTrackingSnapshot();
		TestEqual(TEXT("Cleared state is Invalid"), ClearedSnap.State, EGWM_TrackingTargetState::Invalid);
		TestFalse(TEXT("Cleared TargetId is invalid"), ClearedSnap.TargetId.IsValid());
		TestTrue(TEXT("Cleared TargetLocation is zero"), ClearedSnap.TargetLocation.IsZero());
		TestEqual(TEXT("Cleared Distance is zero"), ClearedSnap.Distance, 0.0f);

		// 5. 直接追踪已位于到达半径内的 POI：状态应直达 Invalid -> Reached（禁止虚假 Active 中间态）
		Spy->ResetCounters();
		TestTrue(TEXT("Direct track reached POI succeeds"), TrackingSub->SetPrimaryTargetFromPOI(POI_ImmediateReached));
		TestEqual(TEXT("Final state is Reached"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Reached);
		TestEqual(TEXT("Exactly 1 state transition (no spurious Active intermediate state)"), Spy->StateTransitions.Num(), 1);
		if (Spy->StateTransitions.Num() == 1)
		{
			TestEqual(TEXT("Transition OldState is Invalid"), Spy->StateTransitions[0].Key, EGWM_TrackingTargetState::Invalid);
			TestEqual(TEXT("Transition NewState is Reached"), Spy->StateTransitions[0].Value, EGWM_TrackingTargetState::Reached);
		}

		TrackingSub->OnTrackingSnapshotUpdated.RemoveDynamic(Spy, &UGWM_TestDelegateSpy::HandleTrackingSnapshot);
		TrackingSub->OnTrackingStateChanged.RemoveDynamic(Spy, &UGWM_TestDelegateSpy::HandleTrackingStateChanged);
	}

	// --- Part B (P1-14): 多人模式下（无本地 PC 时）观察者绝不抓取远端队友坐标 ---
	{
		GWM_TestFixtures::FGWM_ScopedTestWorld MPWorld(/*bInListenServer*/ true);
		UWorld* World = MPWorld.Get();
		if (!TestNotNull(TEXT("MPWorld"), World)) return false;

		UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
		UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
		if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

		// 仅放置一名位于 (99999, 99999, 0) 的远端队友（非本地控制）
		APawn* RemotePawn = World->SpawnActor<APawn>();
		if (!TestNotNull(TEXT("RemotePawn"), RemotePawn)) return false;
		USceneComponent* RemoteRoot = NewObject<USceneComponent>(RemotePawn);
		RemotePawn->SetRootComponent(RemoteRoot);
		RemoteRoot->RegisterComponent();
		RemotePawn->SetActorLocation(FVector(99999.0f, 99999.0f, 0.0f));

		UGWM_MapPlayerProxyComponent* RemoteProxy = NewObject<UGWM_MapPlayerProxyComponent>(RemotePawn, TEXT("RemoteTeammateProxy"));
		RemotePawn->AddOwnedComponent(RemoteProxy);
		RemoteProxy->RegisterComponent();
		MapSub->RegisterPlayerProxy(RemoteProxy);

		AActor* TargetActor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
		USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
		TargetActor->SetRootComponent(TargetRoot);
		TargetRoot->RegisterComponent();
		TargetActor->SetActorLocation(FVector(200.0f, 0.0f, 0.0f));

		UGWM_MapPOIComponent* TargetPOI = NewObject<UGWM_MapPOIComponent>(TargetActor);
		TargetPOI->StablePOIId = FGuid::NewGuid();
		TargetPOI->POIType = GWM_Tags::Map::POI::Shop;
		TargetPOI->bCanTrack = true;
		TargetPOI->bShowWhenUnrevealed = true;
		TargetPOI->ArrivalRadius = 500.0f;
		TargetActor->AddInstanceComponent(TargetPOI);
		MapSub->RegisterPOI(TargetPOI);

		TestTrue(TEXT("Track POI in multiplayer world without local PC"), TrackingSub->SetPrimaryTargetFromPOI(TargetPOI));
		const FGWM_TrackingSnapshot& Snap = TrackingSub->GetTrackingSnapshot();
		TestNotEqual(TEXT("Multiplayer observer MUST NOT steal remote teammate coordinates"),
			Snap.PlayerLocation, FVector(99999.0f, 99999.0f, 0.0f));
		TestTrue(TEXT("Observer falls back cleanly to origin rather than remote teammate"), Snap.PlayerLocation.IsNearlyZero());
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
