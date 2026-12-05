// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GWM_TestFixtures.h"
#include "Tests/GWM_MockQuestObjects.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Settings/GWM_MapSettings.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Types/GWM_Tags.h"
#include "Engine/World.h"

namespace GWM_QuestTrackingTests
{
	static void InitializeMapBounds(UWorld* World)
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World ? World->GetSubsystem<UGWM_MapManagerSubsystem>() : nullptr)
		{
			FGWM_MapBounds Bounds;
			Bounds.Center = FVector2D::ZeroVector;
			Bounds.Extent = FVector2D(1000.0f, 1000.0f);
			MapSubsystem->SetMapBounds(Bounds);
		}
	}
}

// ============================================================
// 测试 1：Provider 注册与 POI 生成验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingProviderRegistrationTest,
	"GeneralWorldMap.QuestTracking.ProviderRegistrationAndPOIGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingProviderRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	UGWM_MockQuestProvider* MockProvider = NewObject<UGWM_MockQuestProvider>(World);
	if (!TestNotNull(TEXT("MockProvider"), MockProvider)) return false;

	const FGameplayTag TestQuestTag = GWM_Tags::Map::POI::QuestTracking;
	FGWM_QuestSourceData SourceData;
	SourceData.QuestTag = TestQuestTag;
	SourceData.StageOrdinal = 2;
	SourceData.WorldLocations.Add(FVector(100.0f, 200.0f, 0.0f));
	MockProvider->MockSources.Add(SourceData);

	QuestTracking->RegisterQuestProvider(MockProvider);

	const TArray<FGWM_QuestPOIEntry>& POIs = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("Provider generates 1 POI"), POIs.Num(), 1))
	{
		TestEqual(TEXT("POI QuestTag matches"), POIs[0].QuestTag, TestQuestTag);
		TestEqual(TEXT("POI StageOrdinal matches"), POIs[0].QuestNumber, 2);
		TestEqual(TEXT("GetQuestNumber returns correct ordinal"), QuestTracking->GetQuestNumber(TestQuestTag), 2);
		TestFalse(TEXT("POI is static location"), POIs[0].bIsDynamicNPCTarget);
		TestFalse(TEXT("POI is not search area"), POIs[0].bIsSearchArea);
	}

	QuestTracking->UnregisterQuestProvider(MockProvider);
	TestEqual(TEXT("Unregistering provider clears POIs"), QuestTracking->GetQuestPOIs().Num(), 0);

	return true;
}

// ============================================================
// 测试 2：静态坐标与区域搜索多边形测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingStaticAndSearchAreaTest,
	"GeneralWorldMap.QuestTracking.StaticAndSearchAreaPolygon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingStaticAndSearchAreaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	const FGameplayTag AreaQuestTag = GWM_Tags::Map::Region::MainIsland;
	FGWM_QuestSourceData AreaSource;
	AreaSource.QuestTag = AreaQuestTag;
	AreaSource.StageOrdinal = 1;
	AreaSource.bIsSearchArea = true;
	AreaSource.WorldLocations.Add(FVector(-200.0f, -200.0f, 0.0f));
	AreaSource.WorldLocations.Add(FVector(200.0f, -200.0f, 0.0f));
	AreaSource.WorldLocations.Add(FVector(200.0f, 200.0f, 0.0f));
	AreaSource.WorldLocations.Add(FVector(-200.0f, 200.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { AreaSource });

	const TArray<FGWM_QuestPOIEntry>& POIs = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("Search area generates 1 POI"), POIs.Num(), 1))
	{
		TestTrue(TEXT("POI is marked search area"), POIs[0].bIsSearchArea);
		TestEqual(TEXT("Search area has 4 polygon vertices"), POIs[0].AreaVertices.Num(), 4);
		TestNearlyEqual(TEXT("Search area center U is 0.5"), POIs[0].Normalized2D.X, 0.5, 0.01);
		TestNearlyEqual(TEXT("Search area center V is 0.5"), POIs[0].Normalized2D.Y, 0.5, 0.01);
	}

	QuestTracking->RemoveQuestSources(World);
	TestEqual(TEXT("Removing sources clears POIs"), QuestTracking->GetQuestPOIs().Num(), 0);

	return true;
}

// ============================================================
// 测试 3：动态目标（NPC）接口解析与缺失处理测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingDynamicTargetTest,
	"GeneralWorldMap.QuestTracking.DynamicTargetInterfaceResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingDynamicTargetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	const FGameplayTag TargetTag = GWM_Tags::Map::POI::Merchant;
	const FGameplayTag QuestTag = GWM_Tags::Map::POI::QuestGiver;

	FGWM_QuestSourceData DynamicSource;
	DynamicSource.QuestTag = QuestTag;
	DynamicSource.StageOrdinal = 1;
	DynamicSource.DynamicTargetTags.Add(TargetTag);

	QuestTracking->UpdateQuestSources(World, { DynamicSource });
	TestEqual(TEXT("Missing target creates 0 POIs"), QuestTracking->GetQuestPOIs().Num(), 0);

	AGWM_MockTrackableActor* MockActor = World->SpawnActor<AGWM_MockTrackableActor>();
	if (!TestNotNull(TEXT("MockActor"), MockActor)) return false;
	MockActor->MockTargetTag = TargetTag;
	MockActor->SetActorLocation(FVector(0.0f, 0.0f, 0.0f));

	QuestTracking->ForceRefresh();
	const TArray<FGWM_QuestPOIEntry>& POIs = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("Existing target creates 1 POI"), POIs.Num(), 1))
	{
		TestTrue(TEXT("POI is dynamic NPC target"), POIs[0].bIsDynamicNPCTarget);
		TestEqual(TEXT("POI NPCTag matches"), POIs[0].NPCTag, TargetTag);
		TestNearlyEqual(TEXT("Target location projected to UV 0.5"), POIs[0].Normalized2D.X, 0.5, 0.01);
	}

	MockActor->bMockActive = false;
	QuestTracking->ForceRefresh();
	TestEqual(TEXT("Inactive target removes POI"), QuestTracking->GetQuestPOIs().Num(), 0);

	MockActor->bMockActive = true;
	QuestTracking->ForceRefresh();
	TestEqual(TEXT("Reactivated target restores POI"), QuestTracking->GetQuestPOIs().Num(), 1);

	return true;
}

// ============================================================
// 测试 4：直接数据推送与颜色调色盘稳定性测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingDirectSourcePushTest,
	"GeneralWorldMap.QuestTracking.DirectSourcePushAndUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingDirectSourcePushTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	const FGameplayTag QuestA = GWM_Tags::Map::POI::Town;
	const FGameplayTag QuestB = GWM_Tags::Map::POI::Dungeon;

	FGWM_QuestSourceData SourceA;
	SourceA.QuestTag = QuestA;
	SourceA.StageOrdinal = 1;
	SourceA.WorldLocations.Add(FVector(100.0f, 100.0f, 0.0f));

	FGWM_QuestSourceData SourceB;
	SourceB.QuestTag = QuestB;
	SourceB.StageOrdinal = 3;
	SourceB.WorldLocations.Add(FVector(200.0f, 200.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { SourceA, SourceB });

	TestEqual(TEXT("Two quests create 2 POIs"), QuestTracking->GetQuestPOIs().Num(), 2);
	TestEqual(TEXT("Quest A number is 1"), QuestTracking->GetQuestNumber(QuestA), 1);
	TestEqual(TEXT("Quest B number is 3"), QuestTracking->GetQuestNumber(QuestB), 3);

	FLinearColor ColorA = QuestTracking->GetQuestColor(QuestA);
	FLinearColor ColorB = QuestTracking->GetQuestColor(QuestB);
	TestNotEqual(TEXT("Two different quests receive distinct colors"), ColorA, ColorB);

	SourceA.StageOrdinal = 2;
	QuestTracking->UpdateQuestSources(World, { SourceA, SourceB });
	TestEqual(TEXT("Quest A number updated to 2"), QuestTracking->GetQuestNumber(QuestA), 2);
	TestEqual(TEXT("Quest A color remains stable after stage advance"), QuestTracking->GetQuestColor(QuestA), ColorA);

	return true;
}

// ============================================================
// Multi-SubTarget Quest POI: 验证每个子目标均生成唯一定位的 SubTargetId 并可通过 SubTargetId 精准解析
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingSubTargetIdResolutionTest,
	"GeneralWorldMap.QuestTracking.SubTargetIdResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingSubTargetIdResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	const FGameplayTag QuestTag = GWM_Tags::Map::POI::Town;
	FGWM_QuestSourceData MultiTargetSource;
	MultiTargetSource.QuestTag = QuestTag;
	MultiTargetSource.StageOrdinal = 1;
	MultiTargetSource.WorldLocations.Add(FVector(100.0f, 100.0f, 0.0f));
	MultiTargetSource.WorldLocations.Add(FVector(500.0f, 500.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { MultiTargetSource });

	const TArray<FGWM_QuestPOIEntry>& POIs = QuestTracking->GetQuestPOIs();
	TestEqual(TEXT("Two sub-targets create 2 POI entries"), POIs.Num(), 2);

	if (POIs.Num() == 2)
	{
		TestTrue(TEXT("SubTargetId 0 is valid"), POIs[0].SubTargetId.IsValid());
		TestTrue(TEXT("SubTargetId 1 is valid"), POIs[1].SubTargetId.IsValid());
		TestNotEqual(TEXT("SubTargetIds are distinct"), POIs[0].SubTargetId, POIs[1].SubTargetId);

		FGWM_TrackableId TrackableId0;
		TrackableId0.SemanticTag = QuestTag;
		TrackableId0.StableId = POIs[0].SubTargetId;

		FGWM_TrackingTarget Target0;
		TestTrue(TEXT("Resolves Target 0 by SubTargetId"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId0, Target0));
		TestEqual(TEXT("Location 0 matches"), Target0.WorldLocation, FVector(100.0f, 100.0f, 0.0f));

		FGWM_TrackableId TrackableId1;
		TrackableId1.SemanticTag = QuestTag;
		TrackableId1.StableId = POIs[1].SubTargetId;

		FGWM_TrackingTarget Target1;
		TestTrue(TEXT("Resolves Target 1 by SubTargetId"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId1, Target1));
		TestEqual(TEXT("Location 1 matches"), Target1.WorldLocation, FVector(500.0f, 500.0f, 0.0f));

		const FGuid SubId0 = POIs[0].SubTargetId;
		const FGuid SubId1 = POIs[1].SubTargetId;

		QuestTracking->UpdateQuestSources(World, { MultiTargetSource });
		const TArray<FGWM_QuestPOIEntry>& RebuiltPOIs = QuestTracking->GetQuestPOIs();
		TestEqual(TEXT("Rebuilt POIs count matches"), RebuiltPOIs.Num(), 2);
		if (RebuiltPOIs.Num() == 2)
		{
			TestEqual(TEXT("SubTargetId 0 remains deterministic across cache rebuilds"), RebuiltPOIs[0].SubTargetId, SubId0);
			TestEqual(TEXT("SubTargetId 1 remains deterministic across cache rebuilds"), RebuiltPOIs[1].SubTargetId, SubId1);
			FGWM_TrackingTarget RebuiltTarget0;
			TestTrue(TEXT("Resolves Target 0 after cache rebuild"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId0, RebuiltTarget0));
			TestEqual(TEXT("Location 0 matches after rebuild"), RebuiltTarget0.WorldLocation, FVector(100.0f, 100.0f, 0.0f));
		}
	}

	return true;
}

// ============================================================
// DisplayName Hierarchy: 验证追踪目标 DisplayName 优先级 (QuestTitle -> ObjectiveText -> TagName)
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingDisplayNameResolutionTest,
	"GeneralWorldMap.QuestTracking.DisplayNameResolutionHierarchy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingDisplayNameResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestTracking)) return false;

	const FGameplayTag QuestTag = GWM_Tags::Map::POI::Town;

	// Case 1: QuestTitle 优先
	FGWM_QuestSourceData SourceWithTitle;
	SourceWithTitle.QuestTag = QuestTag;
	SourceWithTitle.QuestTitle = FText::FromString(TEXT("救赎之地"));
	SourceWithTitle.ObjectiveText = FText::FromString(TEXT("消灭入侵者"));
	SourceWithTitle.WorldLocations.Add(FVector(100.0f, 100.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { SourceWithTitle });
	const TArray<FGWM_QuestPOIEntry>& POIsWithTitle = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("1 POI created"), POIsWithTitle.Num(), 1))
	{
		FGWM_TrackableId TrackableId;
		TrackableId.SemanticTag = QuestTag;
		TrackableId.StableId = POIsWithTitle[0].SubTargetId;

		FGWM_TrackingTarget Target;
		TestTrue(TEXT("Resolved target with title"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId, Target));
		TestEqual(TEXT("DisplayName matches QuestTitle"), Target.DisplayName.ToString(), TEXT("救赎之地"));
	}

	// Case 2: 无 QuestTitle 时回退到 ObjectiveText
	FGWM_QuestSourceData SourceWithObjectiveOnly;
	SourceWithObjectiveOnly.QuestTag = QuestTag;
	SourceWithObjectiveOnly.ObjectiveText = FText::FromString(TEXT("采集草药"));
	SourceWithObjectiveOnly.WorldLocations.Add(FVector(200.0f, 200.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { SourceWithObjectiveOnly });
	const TArray<FGWM_QuestPOIEntry>& POIsWithObj = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("1 POI created for objective"), POIsWithObj.Num(), 1))
	{
		FGWM_TrackableId TrackableId;
		TrackableId.SemanticTag = QuestTag;
		TrackableId.StableId = POIsWithObj[0].SubTargetId;

		FGWM_TrackingTarget Target;
		TestTrue(TEXT("Resolved target with objective"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId, Target));
		TestEqual(TEXT("DisplayName falls back to ObjectiveText"), Target.DisplayName.ToString(), TEXT("采集草药"));
	}

	// Case 3: 两者皆空时回退到 TagName
	FGWM_QuestSourceData SourceEmpty;
	SourceEmpty.QuestTag = QuestTag;
	SourceEmpty.WorldLocations.Add(FVector(300.0f, 300.0f, 0.0f));

	QuestTracking->UpdateQuestSources(World, { SourceEmpty });
	const TArray<FGWM_QuestPOIEntry>& POIsEmpty = QuestTracking->GetQuestPOIs();
	if (TestEqual(TEXT("1 POI created for empty"), POIsEmpty.Num(), 1))
	{
		FGWM_TrackableId TrackableId;
		TrackableId.SemanticTag = QuestTag;
		TrackableId.StableId = POIsEmpty[0].SubTargetId;

		FGWM_TrackingTarget Target;
		TestTrue(TEXT("Resolved target with empty text"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(TrackableId, Target));
		TestEqual(TEXT("DisplayName falls back to TagName"), Target.DisplayName.ToString(), QuestTag.ToString());
	}

	// Case 4: 动态目标直接以纯 SemanticTag 解析时从 Pending/源数据回退匹配标题
	const FGameplayTag DynamicNPCTag = GWM_Tags::Map::POI::Merchant;
	FGWM_QuestSourceData DynamicSource;
	DynamicSource.QuestTag = GWM_Tags::Map::POI::Dungeon;
	DynamicSource.QuestTitle = FText::FromString(TEXT("寻找流浪商人"));
	DynamicSource.ObjectiveText = FText::FromString(TEXT("与黑市商人交谈"));
	DynamicSource.DynamicTargetTags.Add(DynamicNPCTag);

	QuestTracking->UpdateQuestSources(World, { DynamicSource });

	AActor* MockNPCActor = World->SpawnActor<AActor>();
	if (TestNotNull(TEXT("MockNPCActor"), MockNPCActor))
	{
		MockNPCActor->SetActorLocation(FVector(500.0f, 500.0f, 0.0f));
		QuestTracking->RegisterTrackableActor(DynamicNPCTag, MockNPCActor);

		FGWM_TrackableId DynamicTrackableId;
		DynamicTrackableId.SemanticTag = DynamicNPCTag;

		FGWM_TrackingTarget DynamicTarget;
		TestTrue(TEXT("Resolved dynamic target via fallback branch"), QuestTracking->GWM_ResolveTrackableTarget_Implementation(DynamicTrackableId, DynamicTarget));
		TestEqual(TEXT("Dynamic target DisplayName matches QuestTitle"), DynamicTarget.DisplayName.ToString(), TEXT("寻找流浪商人"));

		MockNPCActor->Destroy();
	}

	return true;
}

// ============================================================
// 回归测试（P0-04 / P1-15 / P1-17 / P2-13）：
//   1. 带有效 StableId 普通 POI 不被同 Tag NPC 截胡（保留迷雾 Hidden 状态）
//   2. 5s 负缓存冷却拦截与超时恢复
//   3. GWM_GetAllTrackableTargets 多子目标完整输出与开关门控
//   4. StageNumberOverride 下多任务独立色槽不撞色 + const Getter 禁止广播
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_QuestTrackingNoHijackAndNegativeCacheTest,
	"GeneralWorldMap.QuestTracking.NoStableIdHijackAndNegativeCacheCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_QuestTrackingNoHijackAndNegativeCacheTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;
	World->TimeSeconds = 10.0;

	GWM_QuestTrackingTests::InitializeMapBounds(World);

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestTracking = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub) || !TestNotNull(TEXT("QuestTracking"), QuestTracking)) return false;

	// --- 1. P0-04：迷雾中带有效 StableId 的普通宝箱 POI 与同 Tag 动态 NPC 共存时绝不可被截胡 ---
	AActor* HiddenChestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("HiddenChestActor"), HiddenChestActor)) return false;
	USceneComponent* ChestRoot = NewObject<USceneComponent>(HiddenChestActor);
	HiddenChestActor->SetRootComponent(ChestRoot);
	ChestRoot->RegisterComponent();
	HiddenChestActor->SetActorLocation(FVector(5000.0f, 5000.0f, 0.0f));

	UGWM_MapPOIComponent* HiddenChestPOI = NewObject<UGWM_MapPOIComponent>(HiddenChestActor);
	HiddenChestPOI->StablePOIId = FGuid::NewGuid();
	HiddenChestPOI->POIType = GWM_Tags::Map::POI::Chest;
	HiddenChestPOI->RegionTag = GWM_Tags::Map::Region::SnowMountain; // 未解锁迷雾
	HiddenChestPOI->bShowWhenUnrevealed = false;
	HiddenChestPOI->bCanTrack = true;
	HiddenChestActor->AddInstanceComponent(HiddenChestPOI);
	TestEqual(TEXT("Hidden chest POI registered"), MapSub->RegisterPOI(HiddenChestPOI), EGWM_POIRegisterResult::Success);

	// 场景中同时存在同语义标签 Map.POI.Chest 的动态可追踪目标 NPC
	AGWM_MockTrackableActor* SameTagNPC = World->SpawnActor<AGWM_MockTrackableActor>();
	if (!TestNotNull(TEXT("SameTagNPC"), SameTagNPC)) return false;
	USceneComponent* NPCRoot = NewObject<USceneComponent>(SameTagNPC);
	SameTagNPC->SetRootComponent(NPCRoot);
	NPCRoot->RegisterComponent();
	SameTagNPC->MockTargetTag = GWM_Tags::Map::POI::Chest;
	SameTagNPC->bMockActive = true;
	SameTagNPC->SetActorLocation(FVector(100.0f, 100.0f, 0.0f));

	FGWM_TrackableId HiddenChestTrackId;
	HiddenChestTrackId.StableId = HiddenChestPOI->GetStablePOIId();
	HiddenChestTrackId.SemanticTag = GWM_Tags::Map::POI::Chest;

	FGWM_TrackingTarget QuestResolvedTarget;
	TestFalse(TEXT("QuestTracking MUST NOT hijack regular POI carrying valid StableId"),
		QuestTracking->GWM_ResolveTrackableTarget_Implementation(HiddenChestTrackId, QuestResolvedTarget));

	TestTrue(TEXT("TrackingSub resolves hidden chest through MapManager"), TrackingSub->SetPrimaryTarget(HiddenChestTrackId));
	TestEqual(TEXT("Hidden chest enters Hidden state (not hijacked as Active Quest)"),
		TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Hidden);
	TestEqual(TEXT("Resolved source type stays POI"),
		TrackingSub->GetPrimaryTarget().SourceType, EGWM_TrackingSourceType::POI);

	// 对照验证：纯语义 Tag（无 StableId）仍可命中同 Tag 动态 NPC
	FGWM_TrackableId PureSemanticId;
	PureSemanticId.SemanticTag = GWM_Tags::Map::POI::Chest;
	FGWM_TrackingTarget DynamicResolved;
	TestTrue(TEXT("Pure semantic Tag without StableId resolves dynamic NPC"),
		QuestTracking->GWM_ResolveTrackableTarget_Implementation(PureSemanticId, DynamicResolved));
	TestEqual(TEXT("Pure semantic resolution matches NPC location"), DynamicResolved.WorldLocation, FVector(100.0f, 100.0f, 0.0f));

	// --- 2. 5s 负缓存冷却命中与超时恢复 ---
	const FGameplayTag MissingNPCTag = GWM_Tags::Map::POI::Merchant;
	FGWM_QuestSourceData PendingNPCQuest;
	PendingNPCQuest.QuestTag = GWM_Tags::Map::POI::QuestGiver;
	PendingNPCQuest.StageOrdinal = 1;
	PendingNPCQuest.DynamicTargetTags.Add(MissingNPCTag);

	// T = 10.0s：目标缺失，写入负缓存冷却至 15.0s
	World->TimeSeconds = 10.0;
	QuestTracking->UpdateQuestSources(World, { PendingNPCQuest });
	TestEqual(TEXT("Missing dynamic NPC creates 0 POIs and enters negative cache"), QuestTracking->GetQuestPOIs().Num(), 0);

	// 场景刷出该 NPC，但不调用 RegisterTrackableActor / ForceRefresh
	AGWM_MockTrackableActor* LateMerchant = World->SpawnActor<AGWM_MockTrackableActor>();
	if (!TestNotNull(TEXT("LateMerchant"), LateMerchant)) return false;
	USceneComponent* MerchantRoot = NewObject<USceneComponent>(LateMerchant);
	LateMerchant->SetRootComponent(MerchantRoot);
	MerchantRoot->RegisterComponent();
	LateMerchant->MockTargetTag = MissingNPCTag;
	LateMerchant->bMockActive = true;
	LateMerchant->SetActorLocation(FVector(800.0f, 900.0f, 0.0f));

	FGWM_TrackableId MerchantSemanticId;
	MerchantSemanticId.SemanticTag = MissingNPCTag;

	// T = 12.0s (< 15.0s)：负缓存冷却期内必须跳过全图扫描
	World->TimeSeconds = 12.0;
	FGWM_TrackingTarget CooldownTarget;
	TestFalse(TEXT("Lookup within 5s negative cache cooldown returns false"),
		QuestTracking->GWM_ResolveTrackableTarget_Implementation(MerchantSemanticId, CooldownTarget));

	// T = 15.5s (>= 15.0s)：冷却期满后自动恢复扫描并命中
	World->TimeSeconds = 15.5;
	FGWM_TrackingTarget RecoveredTarget;
	TestTrue(TEXT("Lookup after 5s negative cache cooldown recovers and finds actor"),
		QuestTracking->GWM_ResolveTrackableTarget_Implementation(MerchantSemanticId, RecoveredTarget));
	TestEqual(TEXT("Recovered actor location matches LateMerchant"), RecoveredTarget.WorldLocation, FVector(800.0f, 900.0f, 0.0f));

	// --- 3. P1-17：GWM_GetAllTrackableTargets 返回完整多子目标且受 bEnableQuestTracking 门控 ---
	FGWM_QuestSourceData MultiSubTargetQuest;
	MultiSubTargetQuest.QuestTag = GWM_Tags::Map::POI::QuestTracking;
	MultiSubTargetQuest.QuestTitle = FText::FromString(TEXT("Multi Objective"));
	MultiSubTargetQuest.StageOrdinal = 1;
	MultiSubTargetQuest.WorldLocations.Add(FVector(100.0f, 0.0f, 0.0f));
	MultiSubTargetQuest.WorldLocations.Add(FVector(200.0f, 0.0f, 0.0f));
	MultiSubTargetQuest.WorldLocations.Add(FVector(300.0f, 0.0f, 0.0f));
	QuestTracking->UpdateQuestSources(World, { MultiSubTargetQuest });

	TArray<FGWM_TrackingTarget> AllTargets;
	QuestTracking->GWM_GetAllTrackableTargets_Implementation(AllTargets);
	TestEqual(TEXT("GWM_GetAllTrackableTargets exposes all 3 sub-targets"), AllTargets.Num(), 3);
	if (AllTargets.Num() == 3)
	{
		TSet<FGuid> UniqueSubIds;
		for (const FGWM_TrackingTarget& T : AllTargets)
		{
			TestTrue(TEXT("SubTarget StableId is valid"), T.TrackableId.StableId.IsValid());
			UniqueSubIds.Add(T.TrackableId.StableId);
		}
		TestEqual(TEXT("All 3 sub-targets carry distinct SubTargetIds"), UniqueSubIds.Num(), 3);
		TestEqual(TEXT("Sub-target 0 location"), AllTargets[0].WorldLocation, FVector(100.0f, 0.0f, 0.0f));
		TestEqual(TEXT("Sub-target 1 location"), AllTargets[1].WorldLocation, FVector(200.0f, 0.0f, 0.0f));
		TestEqual(TEXT("Sub-target 2 location"), AllTargets[2].WorldLocation, FVector(300.0f, 0.0f, 0.0f));
	}

	{
		FGWM_FeatureConfig DisabledQuestConfig = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		DisabledQuestConfig.bEnableQuestTracking = false;
		FGWM_ScopedFeatureConfigOverride DisabledScope(DisabledQuestConfig);

		TArray<FGWM_TrackingTarget> DisabledTargets;
		QuestTracking->GWM_GetAllTrackableTargets_Implementation(DisabledTargets);
		TestEqual(TEXT("GWM_GetAllTrackableTargets returns 0 when bEnableQuestTracking=false"), DisabledTargets.Num(), 0);
	}

	// --- 4. P1-15 & P2-13：const 查询不广播委托 + StageNumberOverride 不导致多任务撞色 ---
	UGWM_TestDelegateSpy* Spy = NewObject<UGWM_TestDelegateSpy>(World);
	if (!TestNotNull(TEXT("DelegateSpy"), Spy)) return false;
	QuestTracking->OnQuestPOIDataUpdated.AddUniqueDynamic(Spy, &UGWM_TestDelegateSpy::HandleQuestPOIDataUpdated);

	FGWM_QuestSourceData Q1;
	Q1.QuestTag = GWM_Tags::Map::POI::Town;
	Q1.StageOrdinal = 1;
	Q1.WorldLocations.Add(FVector(10.0f, 10.0f, 0.0f));

	FGWM_QuestSourceData Q2;
	Q2.QuestTag = GWM_Tags::Map::POI::Dungeon;
	Q2.StageOrdinal = 1;
	Q2.WorldLocations.Add(FVector(20.0f, 20.0f, 0.0f));

	QuestTracking->SetQuestVisualOverride(0, 1);
	QuestTracking->UpdateQuestSources(World, { Q1, Q2 });

	Spy->ResetCounters();
	const TArray<FGWM_QuestPOIEntry>& ReadPOIs = QuestTracking->GetQuestPOIs();
	const FLinearColor Color1 = QuestTracking->GetQuestColor(Q1.QuestTag);
	const FLinearColor Color2 = QuestTracking->GetQuestColor(Q2.QuestTag);
	const int32 Num1 = QuestTracking->GetQuestNumber(Q1.QuestTag);
	const int32 Num2 = QuestTracking->GetQuestNumber(Q2.QuestTag);

	TestEqual(TEXT("const getters never broadcast OnQuestPOIDataUpdated"), Spy->QuestPOIDataUpdatedCount, 0);
	TestEqual(TEXT("Two quests cached under StageNumberOverride=1"), ReadPOIs.Num(), 2);
	TestEqual(TEXT("Quest 1 stage number is 1"), Num1, 1);
	TestEqual(TEXT("Quest 2 stage number is 1"), Num2, 1);
	TestNotEqual(TEXT("StageNumberOverride=1 keeps distinct color slots for two quests"), Color1, Color2);

	QuestTracking->OnQuestPOIDataUpdated.RemoveDynamic(Spy, &UGWM_TestDelegateSpy::HandleQuestPOIDataUpdated);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
