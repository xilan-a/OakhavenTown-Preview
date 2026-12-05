// Copyright @Xilan. Showcase Level & QA Testbed UI, Stress & End-to-End Regression Automation Tests.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GWM_LevelTestFixture.h"
#include "Framework/GWM_LevelGameMode.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Actors/GWM_LevelTestActors.h"
#include "UI/GWM_LevelRuntimeWidgets.h"
#include "UI/GWM_LevelControlCenterWidget.h"
#include "UI/GWM_CompassBarWidget.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Types/GWM_Tags.h"
#include "Utils/GWM_LevelTags.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/Texture2D.h"
#include "Components/SkyAtmosphereComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Input/HittestGrid.h"
#include "Rendering/DrawElements.h"
#include "Styling/WidgetStyle.h"
#include "Widgets/SWidget.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

// ============================================================================
// 测试 1：高程差 250cm 临界阈值箭头真实渲染管线与爬塔翻转测试 (重写 P1-53 Test 12)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone1_ElevationThresholdTest,
	"GeneralWorldMap.Level.Zone1_ElevationThresholdArrows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone1_ElevationThresholdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);
	MapSub->SetMapDataAsset(DataAsset);

	AGWM_LevelCharacter* Player = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(0.0f, 0.0f, 0.0f));
	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Player);

	// 创建真实 MiniMap / Compass / ControlCenter 控件，验证高程阈值默认值与动态同步
	UGWM_LevelMiniMapWidget* MiniMap = NewObject<UGWM_LevelMiniMapWidget>(TestWorld.Get());
	UGWM_CompassBarWidget* Compass = NewObject<UGWM_CompassBarWidget>(TestWorld.Get());
	UGWM_LevelControlCenterWidget* ControlCenter = NewObject<UGWM_LevelControlCenterWidget>(PC);
	if (!TestNotNull(TEXT("MiniMap"), MiniMap) || !TestNotNull(TEXT("Compass"), Compass) || !TestNotNull(TEXT("ControlCenter"), ControlCenter)) return false;

	MiniMap->SetOwningPlayer(PC);
	MiniMap->SetDrawCameraFOVCone(false);
	MiniMap->SetEnableEdgeClamping(false);
	MiniMap->SetCameraUpMode(false);
	TestEqual(TEXT("MiniMap default ElevationThreshold is 250cm"), MiniMap->GetElevationThreshold(), 250.0f);
	TestEqual(TEXT("Compass default ElevationThreshold is 250cm"), Compass->GetElevationThreshold(), 250.0f);
	TestEqual(TEXT("ControlCenter default ElevationThreshold is 250cm"), ControlCenter->GetElevationThreshold(), 250.0f);

	// 单个受控真实 POI：紧邻玩家位于 (200, 0, TargetZ)，确保始终落在小地图可视半径内
	AGWM_LevelPOIActor* TestPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(FVector(200.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("TestPOI"), TestPOI)) return false;
	TestPOI->SetupPOI(GWM_Tags::Map::POI::Shop.GetTag(), FText::FromString(TEXT("高程测试点")), FGameplayTag(), 0, false, true);
	MapSub->RegisterPOI(TestPOI->POIComponent);

	enum class EElevationArrowDir : uint8 { None, Up, Down };
	auto PaintAndInspectArrow = [&](float TargetZ, float PlayerZ) -> EElevationArrowDir
	{
		Player->SetActorLocation(FVector(0.0f, 0.0f, PlayerZ));
		TestPOI->SetActorLocation(FVector(200.0f, 0.0f, TargetZ));
		TestPOI->POIComponent->UpdateCachedLocation();

		FHittestGrid HittestGrid;
		const FPaintArgs PaintArgs(nullptr, HittestGrid, FVector2D::ZeroVector, 1.0, 0.016f);
		const FGeometry AllottedGeometry = FGeometry::MakeRoot(FVector2D(512.0f, 512.0f), FSlateLayoutTransform());
		const FSlateRect CullingRect(0.0f, 0.0f, 512.0f, 512.0f);
		FSlateWindowElementList DrawElements(nullptr);
		const FWidgetStyle WidgetStyle;

		MiniMap->NativePaint(PaintArgs, AllottedGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);

		const auto& LineElements = DrawElements.GetUncachedDrawElements().Get<static_cast<uint8>(EElementType::ET_Line)>();
		if (LineElements.Num() == 0) return EElevationArrowDir::None;

		const TArray<FVector2f>& Pts = LineElements[0].GetPoints();
		if (Pts.Num() < 3) return EElevationArrowDir::None;

		// GWM_MiniMapWidget::DrawElevationArrow:
		// bAbove=true  -> Pts[0] 为顶角 (Y 最小), Pts[1/2] 为底边 (Y 较大)
		// bAbove=false -> Pts[0/1] 为顶边 (Y 较小), Pts[2] 为底角 (Y 最大)
		return (Pts[0].Y < Pts[1].Y) ? EElevationArrowDir::Up : EElevationArrowDir::Down;
	};

	// --- 阶段 1：玩家在地面 (Z = 0) ---
	TestEqual(TEXT("Ground: FlatTown (0cm) -> None"), PaintAndInspectArrow(0.0f, 0.0f), EElevationArrowDir::None);
	TestEqual(TEXT("Ground: ThresholdShop (+220cm <= 250cm) -> None"), PaintAndInspectArrow(220.0f, 0.0f), EElevationArrowDir::None);
	TestEqual(TEXT("Ground: Exact +250.0cm -> None"), PaintAndInspectArrow(250.0f, 0.0f), EElevationArrowDir::None);
	TestEqual(TEXT("Ground: Just above +250.1cm -> Up arrow"), PaintAndInspectArrow(250.1f, 0.0f), EElevationArrowDir::Up);
	TestEqual(TEXT("Ground: HighTower (+600cm) -> Up arrow"), PaintAndInspectArrow(600.0f, 0.0f), EElevationArrowDir::Up);
	TestEqual(TEXT("Ground: Exact -250.0cm -> None"), PaintAndInspectArrow(-250.0f, 0.0f), EElevationArrowDir::None);
	TestEqual(TEXT("Ground: Just below -250.1cm -> Down arrow"), PaintAndInspectArrow(-250.1f, 0.0f), EElevationArrowDir::Down);
	TestEqual(TEXT("Ground: DeepPit (-400cm) -> Down arrow"), PaintAndInspectArrow(-400.0f, 0.0f), EElevationArrowDir::Down);

	// --- 阶段 2：玩家登上 +600cm 高塔，验证高程翻转 ---
	TestEqual(TEXT("TowerTop: HighTower (+600cm, DeltaZ=0) -> None"), PaintAndInspectArrow(600.0f, 600.0f), EElevationArrowDir::None);
	TestEqual(TEXT("TowerTop: FlatTown (0cm, DeltaZ=-600) -> Down arrow"), PaintAndInspectArrow(0.0f, 600.0f), EElevationArrowDir::Down);
	TestEqual(TEXT("TowerTop: ThresholdShop (+220cm, DeltaZ=-380) -> Down arrow"), PaintAndInspectArrow(220.0f, 600.0f), EElevationArrowDir::Down);
	TestEqual(TEXT("TowerTop: DeepPit (-400cm, DeltaZ=-1000) -> Down arrow"), PaintAndInspectArrow(-400.0f, 600.0f), EElevationArrowDir::Down);

	// --- 阶段 3：动态修改阈值至 500cm 后，+400cm 不再绘制箭头，+600cm 仍绘制上升箭头 ---
	MiniMap->SetElevationThreshold(500.0f);
	Compass->SetElevationThreshold(500.0f);
	ControlCenter->HandleElevationThresholdChanged(500.0f);
	TestEqual(TEXT("ControlCenter updated ElevationThreshold to 500cm"), ControlCenter->GetElevationThreshold(), 500.0f);
	TestEqual(TEXT("500cm threshold suppresses +400cm arrow"), PaintAndInspectArrow(400.0f, 0.0f), EElevationArrowDir::None);
	TestEqual(TEXT("500cm threshold still renders +600cm Up arrow"), PaintAndInspectArrow(600.0f, 0.0f), EElevationArrowDir::Up);

	return true;
}

// ============================================================================
// 测试 2：空间哈希聚类、优先级选举与豁免压力测试（P2-45：消除 UB Accessor，使用标准 friend）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone2_SpatialClusteringStressTest,
	"GeneralWorldMap.Level.Zone2_SpatialClusteringStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone2_SpatialClusteringStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* Subsystem = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D(0.0f, 0.0f);
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);

	FGWM_POIIconConfig BeaconConfig;
	BeaconConfig.bNeverCluster = true;
	DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::QuestTracking, BeaconConfig);
	Subsystem->SetMapDataAsset(DataAsset);

	UGWM_LevelWorldMapWidget* Widget = NewObject<UGWM_LevelWorldMapWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("LevelWorldMapWidget"), Widget)) return false;

	Widget->ClusterDistanceThreshold = 50.0f;
	Widget->CurrentZoom = 1.0f;
	Widget->MaxZoom = 5.0f;
	Widget->CurrentPan = FVector2D(0.5f, 0.5f);
	Widget->BaseMapSize = FVector2D(2048.0f, 2048.0f);

	const float StepsX[4] = { 6200.0f, 6400.0f, 6600.0f, 6800.0f };
	const float StepsY[4] = { 6200.0f, 6400.0f, 6600.0f, 6800.0f };

	for (int32 i = 0; i < 4; ++i)
	{
		for (int32 j = 0; j < 4; ++j)
		{
			FGWM_BakedPOIEntry Entry;
			Entry.StablePOIId = FGuid::NewGuid();
			Entry.WorldLocation = FVector(StepsX[i], StepsY[j], 0.0f);
			Entry.Normalized2D = Subsystem->ConvertWorldToNormalized2D(Entry.WorldLocation);
			Entry.bShowWhenUnrevealed = true;

			if (i == 2 && j == 2)
			{
				Entry.POIType = GWM_Tags::Map::POI::Dungeon;
				Entry.DisplayPriority = 100;
				Entry.LocationName = FText::FromString(TEXT("首领地牢 (Priority 100)"));
				Entry.bCanFastTravel = true;
			}
			else
			{
				Entry.POIType = GWM_Tags::Map::POI::Chest;
				Entry.DisplayPriority = 1;
				Entry.LocationName = FText::FromString(TEXT("普通物资箱"));
				Entry.bCanFastTravel = false;
			}
			DataAsset->BakedStaticPOIs.Add(Entry);
		}
	}

	FGWM_BakedPOIEntry BeaconEntry;
	BeaconEntry.StablePOIId = FGuid::NewGuid();
	BeaconEntry.POIType = GWM_Tags::Map::POI::QuestTracking;
	BeaconEntry.DisplayPriority = 50;
	BeaconEntry.WorldLocation = FVector(6500.0f, 6500.0f, 0.0f);
	BeaconEntry.Normalized2D = Subsystem->ConvertWorldToNormalized2D(BeaconEntry.WorldLocation);
	BeaconEntry.LocationName = FText::FromString(TEXT("聚类豁免信标"));
	BeaconEntry.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(BeaconEntry);

	const FGeometry TestGeometry;
	const FSlateRect BigCullingRect(-500000.0f, -500000.0f, 500000.0f, 500000.0f);

	Widget->CurrentZoom = 1.0f;
	Widget->RebuildClusters(TestGeometry, BigCullingRect);

	TestEqual(TEXT("Zoom 1.0x: Total clusters created"), Widget->CachedClusters.Num(), 2);

	int32 MergedClusterIndex = INDEX_NONE;
	int32 BeaconIndex = INDEX_NONE;
	for (int32 idx = 0; idx < Widget->CachedClusters.Num(); ++idx)
	{
		if (Widget->CachedClusters[idx].Count == 16) MergedClusterIndex = idx;
		else if (Widget->CachedClusters[idx].bNeverCluster) BeaconIndex = idx;
	}

	if (!TestTrue(TEXT("Found Merged Cluster with Count 16"), MergedClusterIndex != INDEX_NONE)) return false;
	if (!TestTrue(TEXT("Found Beacon with bNeverCluster"), BeaconIndex != INDEX_NONE)) return false;

	const auto& Cluster = Widget->CachedClusters[MergedClusterIndex];
	TestEqual(TEXT("Priority election selects Priority 100"), Cluster.MaxPriority, 100);
	TestEqual(TEXT("Representative POI is Dungeon"), Cluster.FirstPOITag, GWM_Tags::Map::POI::Dungeon.GetTag());
	TestTrue(TEXT("Cluster inherits FastTravel from Dungeon"), Cluster.bCanFastTravel);

	const auto& Beacon = Widget->CachedClusters[BeaconIndex];
	TestEqual(TEXT("Beacon has Count 1"), Beacon.Count, 1);
	TestEqual(TEXT("Beacon POIType is QuestTracking"), Beacon.FirstPOITag, GWM_Tags::Map::POI::QuestTracking.GetTag());
	TestTrue(TEXT("Beacon bNeverCluster is true"), Beacon.bNeverCluster);

	Widget->CurrentZoom = 5.0f;
	Widget->RebuildClusters(TestGeometry, BigCullingRect);

	TestEqual(TEXT("MaxZoom 5.0x: All 17 POIs unclustered"), Widget->CachedClusters.Num(), 17);
	for (const auto& Node : Widget->CachedClusters)
	{
		TestEqual(TEXT("Each unclustered node has Count 1"), Node.Count, 1);
	}

	return true;
}

// ============================================================================
// 测试 3：战争迷雾平滑消散动画与状态重置测试（P2-45：消除 UB Accessor，使用标准 friend）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone3_FogFadeAnimationTest,
	"GeneralWorldMap.Level.Zone3_FogFadeAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone3_FogFadeAnimationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_LevelMapTileWidget* TileWidget = NewObject<UGWM_LevelMapTileWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("TileWidget"), TileWidget)) return false;

	const FGameplayTag SnowMountainTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
	TileWidget->RegionTag = SnowMountainTag;
	TileWidget->SetLockedFog(1.0f);
	TileWidget->SetFadeSpeed(2.0f);
	TileWidget->CurrentFogAmount = 1.0f;
	TileWidget->TargetFogAmount = 1.0f;
	TileWidget->bFogAnimationActive = false;

	// 1. 触发区域解锁事件
	TileWidget->HandleRegionUnlocked(SnowMountainTag);
	TestEqual(TEXT("TargetFogAmount becomes 0.0f upon unlock"), TileWidget->TargetFogAmount, 0.0f);
	TestTrue(TEXT("bFogAnimationActive is true"), TileWidget->IsFogAnimating());

	const FGeometry TestGeometry;

	// 2. 步进单帧 DeltaTime = 0.1s，平滑插值中态
	TileWidget->NativeTick(TestGeometry, 0.1f);
	TestTrue(TEXT("CurrentFogAmount smoothly interpolates (< 1.0f)"), TileWidget->GetCurrentFogAmount() < 1.0f);
	TestTrue(TEXT("CurrentFogAmount smoothly interpolates (> 0.0f)"), TileWidget->GetCurrentFogAmount() > 0.0f);
	TestTrue(TEXT("bFogAnimationActive remains true during fade"), TileWidget->IsFogAnimating());

	// 3. 步进长周期 (5.0s)，动画收敛至精确 0.0f 并自动停止
	TileWidget->NativeTick(TestGeometry, 5.0f);
	TestEqual(TEXT("CurrentFogAmount fully fades to 0.0f"), TileWidget->GetCurrentFogAmount(), 0.0f);
	TestFalse(TEXT("bFogAnimationActive becomes false when converged"), TileWidget->IsFogAnimating());

	// 4. 重置迷雾状态
	TileWidget->RefreshFogState(true);
	TestEqual(TEXT("Instant refresh restores LockedFogAmount (1.0f)"), TileWidget->GetCurrentFogAmount(), 1.0f);
	TestEqual(TEXT("TargetFogAmount reset to 1.0f"), TileWidget->TargetFogAmount, 1.0f);
	TestFalse(TEXT("Animation active flag is false after instant reset"), TileWidget->IsFogAnimating());

	return true;
}

// ============================================================================
// 测试 4：UGWM_LevelControlCenterWidget 移动速度倍率滑块与回调
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelControlCenterSpeedSliderTest,
	"GeneralWorldMap.Level.ControlCenterSpeedSlider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelControlCenterSpeedSliderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_LevelControlCenterWidget* Widget = NewObject<UGWM_LevelControlCenterWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("ControlCenterWidget"), Widget)) return false;

	TestEqual(TEXT("Initial WalkSpeedMultiplier is 1.0"), Widget->GetWalkSpeedMultiplier(), 1.0f);

	Widget->HandleWalkSpeedMultiplierChanged(2.5f);
	TestEqual(TEXT("WalkSpeedMultiplier updated to 2.5"), Widget->GetWalkSpeedMultiplier(), 2.5f);

	Widget->HandleWalkSpeedMultiplierChanged(0.05f);
	TestEqual(TEXT("WalkSpeedMultiplier clamped to min 0.2"), Widget->GetWalkSpeedMultiplier(), 0.2f);

	Widget->HandleWalkSpeedMultiplierChanged(8.0f);
	TestEqual(TEXT("WalkSpeedMultiplier clamped to max 5.0"), Widget->GetWalkSpeedMultiplier(), 5.0f);

	Widget->HandleWalkSpeedMultiplierChanged(1.0f);
	TestEqual(TEXT("WalkSpeedMultiplier reset to 1.0"), Widget->GetWalkSpeedMultiplier(), 1.0f);

	return true;
}

// ============================================================================
// 测试 5：HUD ActionToast 常规显示与隐藏测试 (含早退守卫)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelHUDActionToastTest,
	"GeneralWorldMap.Level.HUDActionToast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelHUDActionToastTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("World is valid"), TestWorld.Get())) return false;

	UGWM_LevelHUDWidget* HUDWidget = CreateWidget<UGWM_LevelHUDWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("HUDWidget created"), HUDWidget)) return false;

	HUDWidget->TakeWidget();
	if (!TestNotNull(TEXT("ActionToastBorder created"), HUDWidget->ActionToastBorder.Get())) return false;
	if (!TestNotNull(TEXT("ActionToastText created"), HUDWidget->ActionToastText.Get())) return false;
	TestEqual(TEXT("Initial visibility is Collapsed"), HUDWidget->ActionToastBorder->GetVisibility(), ESlateVisibility::Collapsed);

	const FString TestMsg = TEXT("Test Toast Message 123");
	HUDWidget->ShowActionToast(TestMsg);
	TestEqual(TEXT("Toast text updated"), HUDWidget->ActionToastText->GetText().ToString(), TestMsg);
	TestEqual(TEXT("Visibility is SelfHitTestInvisible after ShowActionToast"), HUDWidget->ActionToastBorder->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	HUDWidget->HideActionToast();
	TestEqual(TEXT("Visibility is Collapsed after HideActionToast"), HUDWidget->ActionToastBorder->GetVisibility(), ESlateVisibility::Collapsed);

	return true;
}

// ============================================================================
// 测试 6：HUD 先弹 Toast 后 TakeWidget/RebuildWidget 时序与 WorldMap Toast 自动隐藏回归 (P1-47 / P1-48)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelHUDToastBeforeViewportRegressionTest,
	"GeneralWorldMap.Level.Regression.HUDToastBeforeViewport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelHUDToastBeforeViewportRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	// 1. P1-48: 模拟 Client_NotifyStatusMessage 早于 AddToViewport/TakeWidget 到达，先调 ShowActionToast 再 TakeWidget()
	UGWM_LevelHUDWidget* HUDWidget = CreateWidget<UGWM_LevelHUDWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("HUDWidget"), HUDWidget)) return false;

	const FString EarlyRpcMsg = TEXT("Early Status Message Before AddToViewport");
	HUDWidget->ShowActionToast(EarlyRpcMsg);
	TSharedRef<SWidget> HUDRootSlate = HUDWidget->TakeWidget();

	TestNotNull(TEXT("P1-48: RootCanvas valid after early ShowActionToast + TakeWidget"), HUDWidget->RootCanvas.Get());
	TestNotNull(TEXT("P1-48: CompassOverlay valid"), HUDWidget->CompassOverlay.Get());
	TestNotNull(TEXT("P1-48: CompassBarWidget non-null"), HUDWidget->CompassBarWidget.Get());
	TestNotNull(TEXT("P1-48: MiniMapWidget non-null"), HUDWidget->MiniMapWidget.Get());
	TestNotNull(TEXT("P1-48: TrackingIndicatorWidget non-null"), HUDWidget->TrackingIndicatorWidget.Get());
	TestNotNull(TEXT("P1-48: HotkeyTipBorder non-null"), HUDWidget->HotkeyTipBorder.Get());
	if (!TestNotNull(TEXT("P1-48: ActionToastBorder non-null"), HUDWidget->ActionToastBorder.Get())) return false;
	if (!TestNotNull(TEXT("P1-48: ActionToastText non-null"), HUDWidget->ActionToastText.Get())) return false;
	TestNotNull(TEXT("P1-48: InteractionPromptBorder non-null"), HUDWidget->InteractionPromptBorder.Get());
	TestNotNull(TEXT("P1-48: InteractionPromptText non-null"), HUDWidget->InteractionPromptText.Get());
	TestNotNull(TEXT("P1-48: CenterReticleText non-null"), HUDWidget->CenterReticleText.Get());

	TestEqual(TEXT("Early Toast text preserved after TakeWidget"), HUDWidget->ActionToastText->GetText().ToString(), EarlyRpcMsg);
	TestEqual(TEXT("Early Toast remains visible"), HUDWidget->ActionToastBorder->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	// 4.0s 自动隐藏定时器到期
	TestWorld.AdvanceTimeAndTickTimers(4.2f, 2);
	TestEqual(TEXT("HUD ActionToast auto-collapses after 4.0s"), HUDWidget->ActionToastBorder->GetVisibility(), ESlateVisibility::Collapsed);

	// 2. P1-47: UGWM_LevelWorldMapWidget::ShowMapToast 自动隐藏回归与 UPROPERTY(Transient) 存在性校验
	UGWM_LevelWorldMapWidget* WorldMapWidget = CreateWidget<UGWM_LevelWorldMapWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("WorldMapWidget"), WorldMapWidget)) return false;
	TSharedRef<SWidget> WorldMapSlate = WorldMapWidget->TakeWidget();
	if (!TestNotNull(TEXT("MapToastBorder created"), WorldMapWidget->MapToastBorder.Get())) return false;
	if (!TestNotNull(TEXT("MapToastText created"), WorldMapWidget->MapToastText.Get())) return false;

	WorldMapWidget->ShowMapToast(TEXT("Fast Travel Succeeded"), true);
	TestEqual(TEXT("MapToast visible after ShowMapToast"), WorldMapWidget->MapToastBorder->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestWorld.AdvanceTimeAndTickTimers(4.2f, 2);
	TestEqual(TEXT("P1-47: MapToast auto-collapses after 4.0s"), WorldMapWidget->MapToastBorder->GetVisibility(), ESlateVisibility::Collapsed);

	return true;
}

// ============================================================================
// 测试 7：控制中心任务调色盘与 Core 动态同步回归 (P2-46 / P2-44)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelControlCenterPaletteSyncTest,
	"GeneralWorldMap.Level.Regression.ControlCenterPaletteSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelControlCenterPaletteSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestSub"), QuestSub)) return false;

	UGWM_LevelControlCenterWidget* ControlWidget = CreateWidget<UGWM_LevelControlCenterWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("ControlWidget"), ControlWidget)) return false;
	ControlWidget->TakeWidget();

	if (!TestNotNull(TEXT("TextQuestPaletteVal created"), ControlWidget->TextQuestPaletteVal.Get())) return false;
	if (!TestNotNull(TEXT("TextQuestStageVal created"), ControlWidget->TextQuestStageVal.Get())) return false;

	// P2-44: 默认阶段覆盖必须为 0 (Auto)
	TestEqual(TEXT("Default QuestStageOverride is 0 (Auto)"), ControlWidget->GetQuestStageOverride(), 0);
	TestTrue(TEXT("Default QuestStage label shows Auto (0)"), ControlWidget->TextQuestStageVal->GetText().ToString().Contains(TEXT("0")));

	// P2-46: 逐槽校验控制中心文案与文本颜色严格同步自 Core UGWM_QuestTrackingSubsystem
	const int32 PaletteCount = UGWM_QuestTrackingSubsystem::GetQuestPaletteCount();
	if (!TestTrue(TEXT("Core Quest palette count >= 8"), PaletteCount >= 8)) return false;

	for (int32 SlotIdx = 0; SlotIdx < PaletteCount; ++SlotIdx)
	{
		ControlWidget->HandleQuestPaletteIndexChanged(static_cast<float>(SlotIdx));
		TestEqual(FString::Printf(TEXT("Slot %d index applied"), SlotIdx), ControlWidget->GetQuestPaletteIndex(), SlotIdx);

		const FText CoreName = UGWM_QuestTrackingSubsystem::GetQuestPaletteColorName(SlotIdx);
		const FLinearColor CoreColor = UGWM_QuestTrackingSubsystem::GetQuestPaletteColor(SlotIdx);
		const FString DisplayStr = ControlWidget->TextQuestPaletteVal->GetText().ToString();
		const FLinearColor DisplayColor = ControlWidget->TextQuestPaletteVal->GetColorAndOpacity().GetSpecifiedColor();

		TestTrue(FString::Printf(TEXT("Slot %d display text '%s' contains Core color name '%s'"),
			SlotIdx, *DisplayStr, *CoreName.ToString()), DisplayStr.Contains(CoreName.ToString()));
		TestTrue(FString::Printf(TEXT("Slot %d display RGB matches Core palette color"), SlotIdx),
			DisplayColor.Equals(CoreColor, 0.01f));
	}

	// 验证阶段覆盖同步到 QuestTrackingSubsystem
	FGWM_QuestSourceData TestQuest;
	TestQuest.QuestTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
	TestQuest.StageOrdinal = 1;
	TestQuest.WorldLocations.Add(FVector(500.0f, 500.0f, 0.0f));
	QuestSub->UpdateQuestSources(TestWorld.Get(), { TestQuest });

	ControlWidget->HandleQuestStageOverrideChanged(4.0f);
	TestEqual(TEXT("QuestStageOverride updated to 4"), ControlWidget->GetQuestStageOverride(), 4);
	TestEqual(TEXT("QuestSub reflects StageOverride 4"), QuestSub->GetQuestNumber(GWM_Tags::Map::POI::QuestTracking.GetTag()), 4);

	return true;
}

// ============================================================================
// 测试 8：Milestone 1 逆向对抗与极限边界压力测试（重写 P1-52 / P1-53 Test 31）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_Milestone1AdversarialStressTest,
	"GeneralWorldMap.Level.M1AdversarialStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_Milestone1AdversarialStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), MapSub)) return false;

	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);

	// 维度 1: Tile Widget 反复 reparent/remove 50 次内存与 Slot 安全
	{
		UCanvasPanel* TestCanvas = NewObject<UCanvasPanel>(TestWorld.Get());
		UGWM_LevelMapTileWidget* TileWidget = CreateWidget<UGWM_LevelMapTileWidget>(PC);
		if (!TestNotNull(TEXT("TestCanvas created"), TestCanvas) || !TestNotNull(TEXT("TileWidget created"), TileWidget)) return false;

		UCanvasPanelSlot* Slot1 = TestCanvas->AddChildToCanvas(TileWidget);
		if (!TestNotNull(TEXT("CanvasSlot non-null upon AddChildToCanvas"), Slot1)) return false;

		for (int32 ReparentIdx = 0; ReparentIdx < 50; ++ReparentIdx)
		{
			TileWidget->RemoveFromParent();
			TestNull(TEXT("TileWidget has no parent after RemoveFromParent"), TileWidget->GetParent());
			UCanvasPanelSlot* ReparentSlot = TestCanvas->AddChildToCanvas(TileWidget);
			if (!TestNotNull(TEXT("CanvasSlot valid after re-adding"), ReparentSlot)) return false;
		}
		TileWidget->RemoveFromParent();
	}

	// 维度 2: UGWM_MapTileWidget 极限边界与 100 次高频刷新真实状态断言（移除恒真断言）
	{
		UGWM_LevelMapTileWidget* TileWidget = CreateWidget<UGWM_LevelMapTileWidget>(PC);
		if (!TestNotNull(TEXT("TileWidget for Extent Stress"), TileWidget)) return false;

		FGWM_MapTileConfig ZeroConfig;
		ZeroConfig.WorldExtent = FVector2D::ZeroVector;
		TileWidget->InitializeTile(ZeroConfig);
		TileWidget->RefreshTileTexture();
		TileWidget->RefreshFogState(true);
		TestEqual(TEXT("Zero-extent unregioned tile has 0 fog"), TileWidget->GetCurrentFogAmount(), 0.0f);

		FGWM_MapTileConfig NegativeConfig;
		NegativeConfig.WorldExtent = FVector2D(-1000.f, -500.f);
		TileWidget->InitializeTile(NegativeConfig);
		TileWidget->RefreshTileTexture();
		TileWidget->RefreshFogState(false);

		FGWM_MapTileConfig RegionConfig;
		RegionConfig.WorldExtent = FVector2D(1e12f, 1e12f);
		RegionConfig.RegionTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
		TileWidget->InitializeTile(RegionConfig);
		TileWidget->RefreshTileTexture();
		TileWidget->RefreshFogState(true);
		TestEqual(TEXT("Locked SnowMountain tile restores LockedFogAmount"), TileWidget->GetCurrentFogAmount(), TileWidget->GetLockedFog());

		UGWM_LevelMapTileWidget* BareTileWidget = NewObject<UGWM_LevelMapTileWidget>(TestWorld.Get());
		if (!TestNotNull(TEXT("BareTileWidget"), BareTileWidget)) return false;
		BareTileWidget->InitializeTile(ZeroConfig);
		BareTileWidget->RefreshTileTexture();
		BareTileWidget->RefreshFogState(true);
		TestEqual(TEXT("BareTileWidget fog converges to 0 without TileImage"), BareTileWidget->GetCurrentFogAmount(), 0.0f);

		for (int32 Iter = 0; Iter < 100; ++Iter)
		{
			TileWidget->RefreshTileTexture();
			TileWidget->RefreshFogState(Iter % 2 == 0);
		}
		TestFalse(TEXT("TileWidget fog amount finite after 100 rapid cycles"), FMath::IsNaN(TileWidget->GetCurrentFogAmount()));
		TestEqual(TEXT("TileWidget retains locked SnowMountain fog state after 100 refresh cycles"),
			TileWidget->GetCurrentFogAmount(), TileWidget->GetLockedFog());
		TestFalse(TEXT("TileWidget not stuck animating after locked instant refresh"), TileWidget->IsFogAnimating());
	}

	// 维度 3: RequestAsyncLoadTileTextures 边界与 30 次并发回调真实计数断言（移除恒真 >= 0）
	{
		// 3A: Null MapDataAsset
		MapSub->SetMapDataAsset(nullptr);
		int32 NullAssetCbCount = 0;
		MapSub->RequestAsyncLoadTileTextures([&NullAssetCbCount]() { ++NullAssetCbCount; });
		TestEqual(TEXT("Callback fires once when MapDataAsset is null"), NullAssetCbCount, 1);

		// 3B: 空 MapTiles
		UGWM_MapDataAsset* EmptyAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
		if (!TestNotNull(TEXT("EmptyAsset"), EmptyAsset)) return false;
		MapSub->SetMapDataAsset(EmptyAsset);
		int32 EmptyTilesCbCount = 0;
		MapSub->RequestAsyncLoadTileTextures([&EmptyTilesCbCount]() { ++EmptyTilesCbCount; });
		TestEqual(TEXT("Callback fires once when MapTiles is empty"), EmptyTilesCbCount, 1);
		TestTrue(TEXT("AreAllTilesLoaded returns true for empty asset"), MapSub->AreAllTilesLoaded());

		// 3C: Null 纹理切片
		UGWM_MapDataAsset* NullTexAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
		if (!TestNotNull(TEXT("NullTexAsset"), NullTexAsset)) return false;
		FGWM_MapTileConfig NullTexTile;
		NullTexTile.TileTexture = nullptr;
		NullTexAsset->MapTiles.Add(NullTexTile);
		MapSub->SetMapDataAsset(NullTexAsset);

		int32 NullTexCbCount = 0;
		MapSub->RequestAsyncLoadTileTextures([&NullTexCbCount]() { ++NullTexCbCount; });
		TestEqual(TEXT("Callback fires once when TileTexture is null"), NullTexCbCount, 1);
		TestNull(TEXT("GetLoadedTileTexture returns null for null texture config"), MapSub->GetLoadedTileTexture(NullTexTile));

		// 3D: 纯内存瞬态资产 30 次突发并发 -> 必须精确触发 30 次回调
		UGWM_MapDataAsset* TransientBurstAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
		UTexture2D* TransientTex = AGWM_LevelGameMode::CreateProceduralTileTexture(32, 32, FColor::Blue, FColor::White);
		if (!TestNotNull(TEXT("TransientBurstAsset"), TransientBurstAsset) || !TestNotNull(TEXT("TransientTex"), TransientTex)) return false;

		FGWM_MapTileConfig TransientTile;
		TransientTile.TileTexture = TransientTex;
		TransientBurstAsset->MapTiles.Add(TransientTile);
		MapSub->SetMapDataAsset(TransientBurstAsset);

		int32 TransientBurstCallbacks = 0;
		for (int32 BurstIdx = 0; BurstIdx < 30; ++BurstIdx)
		{
			MapSub->RequestAsyncLoadTileTextures([&TransientBurstCallbacks]() { ++TransientBurstCallbacks; });
		}
		TestEqual(TEXT("All 30 burst callbacks fired on in-memory transient asset"), TransientBurstCallbacks, 30);
		TestTrue(TEXT("Transient texture remains loaded in MapManagerSubsystem"), MapSub->IsTileTextureLoaded(TransientTile));

		// 3E: 混合内存与磁盘资产 30 次突发 + 切空资产冲刷 -> 全部 30 个合并回调均不得丢失 (P2-03)
		UGWM_MapDataAsset* MixedAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
		if (!TestNotNull(TEXT("MixedAsset"), MixedAsset)) return false;
		MixedAsset->MapTiles.Add(TransientTile);

		FGWM_MapTileConfig DiskTile;
		DiskTile.TileTexture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
		MixedAsset->MapTiles.Add(DiskTile);

		MapSub->SetMapDataAsset(MixedAsset);
		TestTrue(TEXT("Transient tile immediately registered in MixedAsset"), MapSub->IsTileTextureLoaded(TransientTile));

		int32 MixedBurstCallbacks = 0;
		for (int32 BurstIdx = 0; BurstIdx < 30; ++BurstIdx)
		{
			MapSub->RequestAsyncLoadTileTextures([&MixedBurstCallbacks]() { ++MixedBurstCallbacks; });
		}
		// 若仍在途异步加载，SetMapDataAsset(nullptr) 会按 P2-03 契约冲刷并交付所有合并队列回调
		MapSub->SetMapDataAsset(nullptr);
		TestEqual(TEXT("P2-03: All 30 coalesced callbacks delivered without silent drop"), MixedBurstCallbacks, 30);
	}

	return true;
}

// ============================================================================
// 测试 9：Milestone 3 对抗性压测与联机边界验证（重写 P1-53 Test 43-5 + Wave 1 对齐）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_Milestone3AdversarialStressTest,
	"GeneralWorldMap.Level.M3AdversarialStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_Milestone3AdversarialStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = TestWorld.Get()->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("QuestSub"), QuestSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	// 维度 1: Quest 幂等性、双 Tag 调色盘隔离与 LateBossStage SourceOwner 隔离
	{
		AGWM_LevelGameMode::EnsureRuntimeQuestSources(TestWorld.Get());
		AGWM_LevelGameMode::EnsureRuntimeQuestSources(TestWorld.Get());

		const FGameplayTag ConcaveTag = GWM_LevelTags::Map::POI::QuestConcave.GetTag();
		const FGameplayTag TrackingTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
		const FGameplayTag LateBossStageTag = GWM_LevelTags::Map::POI::LateBossStage.GetTag();

		TestEqual(TEXT("Concave quest number is 1"), QuestSub->GetQuestNumber(ConcaveTag), 1);
		TestEqual(TEXT("Tracking quest number is 1"), QuestSub->GetQuestNumber(TrackingTag), 1);
		TestTrue(TEXT("Concave and Tracking have different colors"), QuestSub->GetQuestColor(ConcaveTag) != QuestSub->GetQuestColor(TrackingTag));

		AGWM_LevelInteractPedestal* BossPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(-6000.0f, 8500.0f, 0.0f));
		if (!TestNotNull(TEXT("BossPedestal"), BossPedestal)) return false;
		BossPedestal->SetActionType(EGWM_PedestalActionType::TriggerLateBossSpawn);
		BossPedestal->Multicast_OnLateBossTriggered();

		TestEqual(TEXT("LateBossStage quest registered independently"), QuestSub->GetQuestNumber(LateBossStageTag), 1);
		TestTrue(TEXT("Baseline quest POI exists"), QuestSub->GetQuestPOIs().Num() >= 1);

		AGWM_LevelTargetDummy* LateBossActor = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(-6000.0f, 9000.0f, 50.0f));
		if (!TestNotNull(TEXT("LateBossActor"), LateBossActor)) return false;
		LateBossActor->TargetTag = GWM_Tags::Map::POI::QuestGiver.GetTag();
		LateBossActor->SetTargetActive(true);
		QuestSub->RegisterTrackableActor(GWM_Tags::Map::POI::QuestGiver.GetTag(), LateBossActor);
		QuestSub->ForceRefresh();

		TestTrue(TEXT("QuestSub resolves baseline and late boss POIs"), QuestSub->GetQuestPOIs().Num() >= 2);
		LateBossActor->Destroy();

		QuestSub->RemoveQuestSources(BossPedestal);
		TestTrue(TEXT("Baseline quests survive removal of LateBoss pedestal source"), QuestSub->GetQuestPOIs().Num() > 0);
		TestEqual(TEXT("Concave quest intact after pedestal removal"), QuestSub->GetQuestNumber(ConcaveTag), 1);
		BossPedestal->Destroy();
	}

	// 维度 2: TargetDummy 动态注册、生死切换与 SimulatedProxy OnRep_TargetActive
	{
		const FGameplayTag DummyTag = GWM_Tags::Map::POI::Town.GetTag();
		AGWM_LevelTargetDummy* Dummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(-8500.0f, 4000.0f, 0.0f));
		if (!TestNotNull(TEXT("Dummy"), Dummy)) return false;

		Dummy->SetupDummy(DummyTag, FGameplayTag(), TEXT("M3Dummy"), true, false, false, false, false);
		Dummy->DispatchBeginPlay();

		auto ResolveDummy = [QuestSub](const FGameplayTag& Tag, FVector& OutLoc) -> bool
		{
			FGWM_TrackableId Id;
			Id.SemanticTag = Tag;
			FGWM_TrackingTarget Target;
			if (QuestSub->GWM_ResolveTrackableTarget_Implementation(Id, Target))
			{
				OutLoc = Target.WorldLocation;
				return true;
			}
			return false;
		};

		FVector FoundLoc = FVector::ZeroVector;
		TestTrue(TEXT("Active dummy location resolved"), ResolveDummy(DummyTag, FoundLoc));

		Dummy->SetTargetActive(false);
		TestFalse(TEXT("Deactivated dummy immediately returns false"), ResolveDummy(DummyTag, FoundLoc));

		Dummy->SetTargetActive(true);
		TestTrue(TEXT("Reactivated dummy immediately resolves"), ResolveDummy(DummyTag, FoundLoc));

		Dummy->SetRole(ROLE_SimulatedProxy);
		Dummy->OnRep_TargetActive();
		TestTrue(TEXT("Proxy dummy registered via OnRep_TargetActive"), ResolveDummy(DummyTag, FoundLoc));
		Dummy->SetRole(ROLE_Authority);

		Dummy->Destroy();
		TestFalse(TEXT("Destroyed dummy unregisters immediately"), ResolveDummy(DummyTag, FoundLoc));
	}

	// 维度 3: EnsureRuntimeMapDataAsset 烘焙信标与 AGWM_LevelPOIActor 单包 RepSetup 同步
	{
		UGWM_MapDataAsset* DataAsset = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
		if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;

		const FGuid CarrierId(0xFA150000, 0, 0, 1);
		const FGuid ChestId(0xC8E50001, 0, 0, 1);
		const FGuid Beacon45Id(0xBEAC0045, 0, 0, 1);
		const FGuid ShrineId(0xBA5E0001, 0, 0, 1);

		const FGWM_BakedPOIEntry* CarrierEntry = DataAsset->BakedStaticPOIs.FindByPredicate([&](const FGWM_BakedPOIEntry& E) { return E.StablePOIId == CarrierId; });
		if (TestNotNull(TEXT("CarrierEntry in BakedStaticPOIs"), CarrierEntry))
		{
			TestTrue(TEXT("Carrier is visible unrevealed"), CarrierEntry->bShowWhenUnrevealed);
			TestEqual(TEXT("Carrier location is (-150000, 0, 15000)"), CarrierEntry->WorldLocation, FVector(-150000.0f, 0.0f, 15000.0f));
		}

		const FGWM_BakedPOIEntry* ChestEntry = DataAsset->BakedStaticPOIs.FindByPredicate([&](const FGWM_BakedPOIEntry& E) { return E.StablePOIId == ChestId; });
		if (TestNotNull(TEXT("ChestEntry in BakedStaticPOIs"), ChestEntry))
		{
			TestFalse(TEXT("Chest is hidden when unrevealed"), ChestEntry->bShowWhenUnrevealed);
			TestEqual(TEXT("Chest region is SnowMountain"), ChestEntry->RegionTag, GWM_Tags::Map::Region::SnowMountain.GetTag());
		}

		TestNotNull(TEXT("Beacon45Entry in BakedStaticPOIs"),
			DataAsset->BakedStaticPOIs.FindByPredicate([&](const FGWM_BakedPOIEntry& E) { return E.StablePOIId == Beacon45Id; }));

		const FGWM_BakedPOIEntry* ShrineEntry = DataAsset->BakedStaticPOIs.FindByPredicate([&](const FGWM_BakedPOIEntry& E) { return E.StablePOIId == ShrineId; });
		if (TestNotNull(TEXT("ShrineEntry in BakedStaticPOIs"), ShrineEntry))
		{
			TestEqual(TEXT("Shrine location aligned to (8000, -5500, 0)"), ShrineEntry->WorldLocation, FVector(8000.0f, -5500.0f, 0.0f));
		}

		// 验证单包 RepSetup 在 SimulatedProxy 客户端同步 StablePOIId
		AGWM_LevelPOIActor* ProxyPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>();
		if (!TestNotNull(TEXT("ProxyPOI"), ProxyPOI)) return false;
		ProxyPOI->SetRole(ROLE_SimulatedProxy);
		ProxyPOI->RepSetup.StablePOIId = CarrierId;
		ProxyPOI->RepSetup.POIType = GWM_Tags::Map::POI::QuestTracking.GetTag();
		ProxyPOI->RepSetup.POIName = FText::FromString(TEXT("TestCarrierReplication"));
		ProxyPOI->RepSetup.bHasRepSetup = true;
		ProxyPOI->OnRep_Setup();

		if (TestNotNull(TEXT("POIComponent valid"), ProxyPOI->POIComponent.Get()))
		{
			TestEqual(TEXT("StablePOIId synced from RepSetup to POIComponent"), ProxyPOI->POIComponent->GetStablePOIId(), CarrierId);
		}
		ProxyPOI->SetRole(ROLE_Authority);
		ProxyPOI->Destroy();
	}

	// 维度 4: Client_ExecuteTrackingAction 距离格式化与状态流转
	{
		AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>(FVector(-4500.0f, 0.0f, 100.0f));
		if (!TestNotNull(TEXT("PC"), PC)) return false;

		PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Far1500m);
		TestEqual(TEXT("Far1500m sets carrier target"), TrackingSub->GetPrimaryTargetId().StableId, FGuid(0xFA150000, 0, 0, 1));
		TestTrue(TEXT("150000cm formats to 1.5 km"), UGWM_TrackingMath::FormatDistanceText(150000.0f).ToString().Contains(TEXT("1.5 km")));

		PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Active45m);
		TestEqual(TEXT("Active45m sets 45m beacon"), TrackingSub->GetPrimaryTargetId().StableId, FGuid(0xBEAC0045, 0, 0, 1));
		TestTrue(TEXT("4500cm formats to 45 m"), UGWM_TrackingMath::FormatDistanceText(4500.0f).ToString().Contains(TEXT("45 m")));

		PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Complete);
		TestEqual(TEXT("Target completed"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Completed));
		PC->Destroy();
	}

	// 维度 5: 多玩家 LatentFloor 真实 TimerManager 驱动自动激活、滞留维持与取消句柄验证 (P1-53 Test 43-5)
	{
		AGWM_LevelLatentFloor* Floor = TestWorld.SpawnActor<AGWM_LevelLatentFloor>(FVector(8000.0f, -8000.0f, 1400.0f));
		if (!TestNotNull(TEXT("Floor"), Floor)) return false;

		Floor->AutoEnableDelay = 0.05f;
		Floor->SetFloorActive(false);

		// 5A: 非权威客户端 Tick 绝不改写状态
		Floor->SetRole(ROLE_SimulatedProxy);
		Floor->Tick(0.1f);
		TestFalse(TEXT("SimulatedProxy Tick has no effect on floor active"), Floor->bFloorCollisionActive);
		Floor->SetRole(ROLE_Authority);

		// 5B: 双角色协作验证：Char2 悬停触发真实定时器自动激活，Char1 驻留阻止提前复位
		AGWM_LevelCharacter* Char1 = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(0.0f, 0.0f, 100.0f));
		AGWM_LevelCharacter* Char2 = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(8000.0f, -8000.0f, 1600.0f));
		if (!TestNotNull(TEXT("Char1"), Char1) || !TestNotNull(TEXT("Char2"), Char2)) return false;

		UCharacterMovementComponent* CMC1 = Char1->GetCharacterMovement();
		UCharacterMovementComponent* CMC2 = Char2->GetCharacterMovement();
		if (!TestNotNull(TEXT("CMC1"), CMC1) || !TestNotNull(TEXT("CMC2"), CMC2)) return false;

		CMC1->SetMovementMode(MOVE_Walking);
		CMC2->SetMovementMode(MOVE_None);

		Floor->Tick(0.01f);
		TestFalse(TEXT("Floor not yet active before timer fires"), Floor->bFloorCollisionActive);

		// 真实驱动 World->GetTimerManager().Tick(...) 触发延迟激活
		TestWorld.AdvanceTimeAndTickTimers(0.10f, 2);
		TestTrue(TEXT("Floor auto-activated via TimerManager for hovering Char2"), Floor->bFloorCollisionActive);

		// Char1 上台、Char2 离开 -> Char1 仍在范围内，必须保持激活
		Char1->SetActorLocation(FVector(8000.0f, -8000.0f, 1450.0f));
		Char2->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
		Floor->Tick(0.01f);
		TestTrue(TEXT("Floor stays active because Char1 is still present"), Floor->bFloorCollisionActive);

		// 所有角色均离开 -> 自动复位关闭
		Char1->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));
		Floor->Tick(0.01f);
		TestFalse(TEXT("Floor deactivates when all characters leave"), Floor->bFloorCollisionActive);

		// 5C: 触发延时后立即 SetFloorActive(false) 清除句柄，再推进 TimerManager 验证绝不误触发
		Char2->SetActorLocation(FVector(8000.0f, -8000.0f, 1600.0f));
		CMC2->SetMovementMode(MOVE_None);
		Floor->Tick(0.01f);
		Floor->SetFloorActive(false);

		TestWorld.AdvanceTimeAndTickTimers(0.20f, 3);
		TestFalse(TEXT("Cleared timer handle never fires after TimerManager ticks"), Floor->bFloorCollisionActive);

		Char1->Destroy();
		Char2->Destroy();
		Floor->Destroy();
	}

	// 维度 6: Baked POI 切换台连续 6 次 Toggle 压测
	{
		const FGuid ShrineId(0xBA5E0001, 0, 0, 1);
		const FVector ShrineLoc(8000.0f, -5500.0f, 0.0f);

		AGWM_LevelPOIActor* InitialShrine = TestWorld.SpawnActor<AGWM_LevelPOIActor>(ShrineLoc);
		if (!TestNotNull(TEXT("InitialShrine"), InitialShrine)) return false;
		InitialShrine->SetupPOI(
			GWM_Tags::Map::POI::Town,
			FText::FromString(TEXT("远古圣殿 (Ancient Shrine)")),
			GWM_Tags::Map::Region::MainIsland,
			0, true, true, 500.0f, 0.0f, 0.0f, ShrineId);

		AGWM_LevelInteractPedestal* TogglePedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(8000.0f, -5000.0f, 0.0f));
		if (!TestNotNull(TEXT("TogglePedestal"), TogglePedestal)) return false;
		TogglePedestal->SetActionType(EGWM_PedestalActionType::ToggleBakedPOIActor);

		for (int32 Cycle = 1; Cycle <= 6; ++Cycle)
		{
			TogglePedestal->OnInteract(nullptr);
			const bool bShouldExist = (Cycle % 2 == 0);
			const UGWM_MapPOIComponent* FoundPOI = MapSub->FindPOIByStableId(ShrineId);
			if (bShouldExist) TestNotNull(TEXT("Shrine POI found after even toggle (Respawn)"), FoundPOI);
			else TestNull(TEXT("Shrine POI null after odd toggle (Destroy)"), FoundPOI);
		}
		TogglePedestal->Destroy();
	}

	return true;
}

// ============================================================================
// 测试 10：Reviewer 终审自检回归测试（重写 P1-51 / P1-52 / P1-53 Test 44-7 / Wave 1）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelReviewerSelfCheckTest,
	"GeneralWorldMap.Level.ReviewerSelfCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelReviewerSelfCheckTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedGWMQASaveSlotGuard SaveSlotGuard;
	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = TestWorld.Get()->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("QuestSub"), QuestSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());

	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	if (!TestNotNull(TEXT("Char"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Char);

	UGWM_MapPlayerProxyComponent* Proxy = Char->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->PersistentPlayerId = FName(TEXT("ReviewerCheckPlayer"));
	MapSub->RegisterPlayerProxy(Proxy);

	// 1. Zone 7 SaveSlot -> DirtyState -> LoadSlot 闭环（零磁盘残留由 SaveSlotGuard 保障）
	{
		Proxy->ReplaceUnlockedRegionsAuthority({ GWM_Tags::Map::Region::MainIsland.GetTag() }, true);
		MapSub->ReplaceUnlockedRegions(Proxy->GetUnlockedRegions());

		AGWM_LevelInteractPedestal* SavePedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>();
		AGWM_LevelInteractPedestal* DirtyPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>();
		AGWM_LevelInteractPedestal* LoadPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>();
		if (!TestNotNull(TEXT("SavePedestal"), SavePedestal) || !TestNotNull(TEXT("DirtyPedestal"), DirtyPedestal) || !TestNotNull(TEXT("LoadPedestal"), LoadPedestal)) return false;

		SavePedestal->SetActionType(EGWM_PedestalActionType::SaveSlot);
		DirtyPedestal->SetActionType(EGWM_PedestalActionType::DirtyState);
		LoadPedestal->SetActionType(EGWM_PedestalActionType::LoadSlot);

		SavePedestal->OnInteract(PC);
		TestFalse(TEXT("Before DirtyState, SnowMountain not in Proxy->UnlockedRegions"),
			Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));

		DirtyPedestal->OnInteract(PC);
		TestTrue(TEXT("After DirtyState, SnowMountain added to Proxy->UnlockedRegions"),
			Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));

		LoadPedestal->OnInteract(PC);
		TestFalse(TEXT("After LoadSlot, SnowMountain removed from Proxy->UnlockedRegions"),
			Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));
		TestTrue(TEXT("After LoadSlot, MainIsland preserved in Proxy->UnlockedRegions"),
			Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::MainIsland.GetTag()));

		SavePedestal->Destroy();
		DirtyPedestal->Destroy();
		LoadPedestal->Destroy();
	}

	// 2. Zone 5 FSM_Hidden 同时清理服务端 Proxy 与本地 MapSub
	{
		Proxy->UnlockRegionForOwner(GWM_Tags::Map::Region::SnowMountain.GetTag());
		MapSub->UnlockRegion(GWM_Tags::Map::Region::SnowMountain.GetTag());

		AGWM_LevelInteractPedestal* HiddenPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>();
		if (!TestNotNull(TEXT("HiddenPedestal"), HiddenPedestal)) return false;
		HiddenPedestal->SetActionType(EGWM_PedestalActionType::FSM_Hidden);
		HiddenPedestal->OnInteract(PC);

		TestFalse(TEXT("FSM_Hidden removes SnowMountain from Proxy->UnlockedRegions"),
			Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));
		TestEqual(TEXT("FSM_Hidden sets TrackingState to Hidden"),
			static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Hidden));
		HiddenPedestal->Destroy();
	}

	// 3. Control Center 默认值（bInstanceCameraUpMode 默认 false 与小地图对齐）、ActiveInstance 已消除、多世界隔离与 Proxy 隔离 (P1-50 / P1-06 / P2-44 / P1-53 Test 44-7)
	{
		// 验证静态单例 GetActiveInstance 已被彻底移除
		TestNull(TEXT("P1-50: Static GetActiveInstance UFUNCTION eliminated"),
			UGWM_LevelControlCenterWidget::StaticClass()->FindFunctionByName(TEXT("GetActiveInstance")));

		UGWM_LevelControlCenterWidget* ControlWidget = NewObject<UGWM_LevelControlCenterWidget>(PC);
		if (!TestNotNull(TEXT("ControlWidget"), ControlWidget)) return false;

		TestFalse(TEXT("P2-44: Default CameraUpMode is false (aligned with MiniMap)"), ControlWidget->GetCameraUpMode());
		TestTrue(TEXT("Default WPHoverFreeze is true (matching Proxy)"), ControlWidget->GetWPHoverFreeze());

		ControlWidget->HandleCameraUpModeChanged(true);
		TestTrue(TEXT("HandleCameraUpModeChanged updates CameraUpMode to true"), ControlWidget->GetCameraUpMode());
		ControlWidget->HandleCameraUpModeChanged(false);
		TestFalse(TEXT("HandleCameraUpModeChanged restores CameraUpMode to false"), ControlWidget->GetCameraUpMode());

		// 同世界另一名玩家 Proxy + 另一独立 PIE 世界 WorldB 的隔离验证
		AGWM_LevelCharacter* PeerCharSameWorld = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(500.0f, 0.0f, 100.0f));
		if (!TestNotNull(TEXT("PeerCharSameWorld"), PeerCharSameWorld)) return false;
		UGWM_MapPlayerProxyComponent* PeerProxySameWorld = PeerCharSameWorld->GetPlayerProxyComponent();
		if (!TestNotNull(TEXT("PeerProxySameWorld"), PeerProxySameWorld)) return false;

		GWM_LevelTest::FScopedLevelTestWorld WorldB;
		if (!TestNotNull(TEXT("WorldB"), WorldB.Get())) return false;
		AGWM_LevelCharacter* CharB = WorldB.SpawnActor<AGWM_LevelCharacter>();
		AGWM_LevelPlayerController* PCB = WorldB.SpawnActor<AGWM_LevelPlayerController>();
		if (!TestNotNull(TEXT("CharB"), CharB) || !TestNotNull(TEXT("PCB"), PCB)) return false;
		WorldB.AttachLocalPlayer(PCB);
		PCB->Possess(CharB);
		UGWM_MapPlayerProxyComponent* ProxyB = CharB->GetPlayerProxyComponent();
		if (!TestNotNull(TEXT("ProxyB"), ProxyB)) return false;

		// 验证 FindForLocalPlayer 按世界严格隔离
		PC->ToggleControlCenter();
		PCB->ToggleControlCenter();
		UGWM_LevelControlCenterWidget* FoundInWorldA = UGWM_LevelControlCenterWidget::FindForLocalPlayer(TestWorld.Get());
		UGWM_LevelControlCenterWidget* FoundInWorldB = UGWM_LevelControlCenterWidget::FindForLocalPlayer(WorldB.Get());
		if (!TestNotNull(TEXT("P1-50: FindForLocalPlayer(WorldA) non-null"), FoundInWorldA)) return false;
		if (!TestNotNull(TEXT("P1-50: FindForLocalPlayer(WorldB) non-null"), FoundInWorldB)) return false;
		TestEqual(TEXT("FindForLocalPlayer(WorldA) matches PC's widget"), FoundInWorldA, PC->GetControlCenterWidget());
		TestEqual(TEXT("FindForLocalPlayer(WorldB) matches PCB's widget"), FoundInWorldB, PCB->GetControlCenterWidget());
		TestNotEqual(TEXT("Two worlds hold strictly isolated ControlCenter instances"), FoundInWorldA, FoundInWorldB);

		// 验证实例参数隔离
		FoundInWorldA->HandleZoomSpeedChanged(18.5f);
		FoundInWorldA->HandlePanSpeedChanged(22.0f);
		FoundInWorldB->HandleZoomSpeedChanged(6.0f);
		FoundInWorldB->HandlePanSpeedChanged(8.0f);
		TestEqual(TEXT("WorldA retains isolated ZoomSpeed 18.5"), FoundInWorldA->GetZoomSpeed(), 18.5f);
		TestEqual(TEXT("WorldB retains isolated ZoomSpeed 6.0"), FoundInWorldB->GetZoomSpeed(), 6.0f);
		TestEqual(TEXT("WorldA retains isolated PanSpeed 22.0"), FoundInWorldA->GetPanSpeed(), 22.0f);
		TestEqual(TEXT("WorldB retains isolated PanSpeed 8.0"), FoundInWorldB->GetPanSpeed(), 8.0f);

		// 验证 P1-06: SetFastTravelSafetyOptions 仅修改当前 Proxy，绝不污染同世界其他玩家或跨世界 PIE Proxy
		PC->Server_SetFastTravelSafetyOptions_Implementation(false, false);
		TestFalse(TEXT("Owner Proxy disables ground sweep"), Proxy->bEnableFastTravelGroundSweep);
		TestFalse(TEXT("Owner Proxy disables WP hover freeze"), Proxy->bHoldPlayerUntilGroundValid);
		TestTrue(TEXT("P1-06: Same-world peer Proxy NOT polluted (ground sweep)"), PeerProxySameWorld->bEnableFastTravelGroundSweep);
		TestTrue(TEXT("P1-06: Same-world peer Proxy NOT polluted (hover freeze)"), PeerProxySameWorld->bHoldPlayerUntilGroundValid);
		TestTrue(TEXT("P1-06: Cross-world WorldB Proxy NOT polluted (ground sweep)"), ProxyB->bEnableFastTravelGroundSweep);
		TestTrue(TEXT("P1-06: Cross-world WorldB Proxy NOT polluted (hover freeze)"), ProxyB->bHoldPlayerUntilGroundValid);

		PC->Server_SetFastTravelSafetyOptions_Implementation(true, true);
		TestTrue(TEXT("Owner Proxy re-enables ground sweep"), Proxy->bEnableFastTravelGroundSweep);
		TestTrue(TEXT("Owner Proxy re-enables WP hover freeze"), Proxy->bHoldPlayerUntilGroundValid);
		PeerCharSameWorld->Destroy();
	}

	// 4. Server_Spawn50ClusterDummies 延迟生成无警告且带有效网格与 StablePOIId
	{
		const int32 POIsBefore = MapSub->GetAllRegisteredPOIs().Num();
		PC->Server_Spawn50ClusterDummies_Implementation();
		const int32 POIsAfter = MapSub->GetAllRegisteredPOIs().Num();
		TestEqual(TEXT("Server_Spawn50ClusterDummies registers 50 POIs"), POIsAfter - POIsBefore, 50);

		for (UGWM_MapPOIComponent* Comp : MapSub->GetAllRegisteredPOIs())
		{
			if (AGWM_LevelPOIActor* POIActor = Cast<AGWM_LevelPOIActor>(Comp ? Comp->GetOwner() : nullptr))
			{
				TestTrue(TEXT("Spawned cluster dummy has valid StablePOIId"), Comp->GetStablePOIId().IsValid());
				TestNotNull(TEXT("Spawned cluster dummy has valid StaticMesh"), POIActor->MeshComp ? POIActor->MeshComp->GetStaticMesh().Get() : nullptr);
			}
		}
	}

	// 5. Server_TriggerDynamicNPCSpawn 使用 GWM_LevelTags::Map::POI::BossLate，冷却后重复触发替换旧 Boss
	{
		if (AWorldSettings* WS = TestWorld.Get()->GetWorldSettings()) WS->NotifyBeginPlay();
		const FGameplayTag BossLateTag = GWM_LevelTags::Map::POI::BossLate.GetTag();
		PC->Server_TriggerDynamicNPCSpawn_Implementation();
		TestWorld.AdvanceTimeAndTickTimers(1.2f, 1);
		PC->Server_TriggerDynamicNPCSpawn_Implementation();

		TestTrue(TEXT("BossLate quest assigned a valid quest number > 0"), QuestSub->GetQuestNumber(BossLateTag) > 0);

		int32 BossDummyCount = 0;
		for (TActorIterator<AGWM_LevelTargetDummy> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->TargetTag == BossLateTag)
			{
				BossDummyCount++;
				if (TestNotNull(TEXT("DynamicBossPOIComponent on BossLate dummy"), It->DynamicBossPOIComponent.Get()))
				{
					TestTrue(TEXT("DynamicBossPOIComponent uses valid authority StablePOIId"),
						It->DynamicBossPOIComponent->GetStablePOIId().IsValid());
				}
			}
		}
		TestEqual(TEXT("Repeated Server_TriggerDynamicNPCSpawn cleans up previous BossLate dummy (count == 1)"), BossDummyCount, 1);

		const bool bHasBossLatePOI = QuestSub->GetQuestPOIs().ContainsByPredicate([&](const FGWM_QuestPOIEntry& Entry)
		{
			return Entry.QuestTag == BossLateTag || Entry.NPCTag == BossLateTag;
		});
		TestTrue(TEXT("BossLate resolved into active QuestPOI entry"), bHasBossLatePOI);
	}

	// 6. 单结构体 RepConfig 复制属性与客户端 SimulatedProxy BossLate 同步验证 (P1-38 / P0-03)
	{
		UClass* DummyClass = AGWM_LevelTargetDummy::StaticClass();
		const FProperty* RepConfigProp = DummyClass->FindPropertyByName(FName(TEXT("RepConfig")));
		const FProperty* ActiveProp = DummyClass->FindPropertyByName(FName(TEXT("bTargetActive")));
		if (!TestNotNull(TEXT("AGWM_LevelTargetDummy::RepConfig exists"), RepConfigProp)) return false;
		if (!TestNotNull(TEXT("AGWM_LevelTargetDummy::bTargetActive exists"), ActiveProp)) return false;
		TestTrue(TEXT("RepConfig has CPF_Net"), (RepConfigProp->PropertyFlags & CPF_Net) != 0);
		TestTrue(TEXT("bTargetActive has CPF_Net"), (ActiveProp->PropertyFlags & CPF_Net) != 0);

		// 验证 FGWM_LevelTargetDummyRepConfig 包含全部 5 通道配置字段与权威 DynamicBossPOIId
		const UScriptStruct* RepConfigStruct = FGWM_LevelTargetDummyRepConfig::StaticStruct();
		const TCHAR* ExpectedStructFields[] = {
			TEXT("NPCTag"), TEXT("TargetTag"), TEXT("CustomTitle"),
			TEXT("bEnableInterfaceChannel"), TEXT("bEnableTagAssetChannel"),
			TEXT("bEnableFunctionChannel"), TEXT("bEnablePropertyChannel"),
			TEXT("bEnableActorTagChannel"), TEXT("DynamicBossPOIId")
		};
		for (const TCHAR* FieldName : ExpectedStructFields)
		{
			TestNotNull(FString::Printf(TEXT("FGWM_LevelTargetDummyRepConfig::%s exists"), FieldName),
				RepConfigStruct->FindPropertyByName(FName(FieldName)));
		}

		// 客户端 SimulatedProxy 收到单包 RepConfig 后同步权威 GUID 并注册预置 DynamicBossPOIComponent
		const FGameplayTag BossLateTag = GWM_LevelTags::Map::POI::BossLate.GetTag();
		const FGuid AuthorityBossGuid = FGuid::NewGuid();
		AGWM_LevelTargetDummy* ClientRepDummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(-6200.0f, 8800.0f, 100.0f));
		if (!TestNotNull(TEXT("ClientRepDummy"), ClientRepDummy)) return false;

		ClientRepDummy->SetRole(ROLE_SimulatedProxy);
		ClientRepDummy->RepConfig.TargetTag = BossLateTag;
		ClientRepDummy->RepConfig.NPCTag = BossLateTag;
		ClientRepDummy->RepConfig.DynamicBossPOIId = AuthorityBossGuid;
		ClientRepDummy->RepConfig.bHasRepConfig = true;
		ClientRepDummy->bTargetActive = true;
		ClientRepDummy->OnRep_Config();

		if (TestNotNull(TEXT("Prebuilt DynamicBossPOIComponent valid"), ClientRepDummy->DynamicBossPOIComponent.Get()))
		{
			TestEqual(TEXT("P0-03: Client DynamicBossPOIComponent matches authority DynamicBossPOIId"),
				ClientRepDummy->DynamicBossPOIComponent->GetStablePOIId(), AuthorityBossGuid);
			TestTrue(TEXT("SimulatedProxy DynamicBossPOIComponent registered in MapManagerSubsystem"),
				MapSub->FindPOIByStableId(AuthorityBossGuid) == ClientRepDummy->DynamicBossPOIComponent.Get());
		}
		ClientRepDummy->SetRole(ROLE_Authority);
		ClientRepDummy->Destroy();
	}

	// 7. HUD 实时交互提示与准星变化测试
	{
		UGWM_LevelHUDWidget* TestHUD = NewObject<UGWM_LevelHUDWidget>(PC);
		if (!TestNotNull(TEXT("TestHUD"), TestHUD)) return false;

		TestHUD->ShowInteractionPrompt(TEXT(""));
		if (!TestNotNull(TEXT("InteractionPromptBorder created"), TestHUD->InteractionPromptBorder.Get())) return false;
		if (!TestNotNull(TEXT("InteractionPromptText created"), TestHUD->InteractionPromptText.Get())) return false;
		if (!TestNotNull(TEXT("CenterReticleText created"), TestHUD->CenterReticleText.Get())) return false;
		TestEqual(TEXT("Empty prompt collapses InteractionPromptBorder"),
			static_cast<int32>(TestHUD->InteractionPromptBorder->GetVisibility()), static_cast<int32>(ESlateVisibility::Collapsed));

		AGWM_LevelInteractPedestal* PromptPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(150.0f, 0.0f, 0.0f));
		if (!TestNotNull(TEXT("PromptPedestal"), PromptPedestal)) return false;
		PromptPedestal->SetPedestalTitle(FText::FromString(TEXT("全屏控制中心")));
		PromptPedestal->SetInstructionText(FText::FromString(TEXT("[打开 QA 面板]")));

		const FString PedestalPrompt = PromptPedestal->GetInteractionPrompt();
		TestTrue(TEXT("Pedestal prompt contains [F] and title"),
			PedestalPrompt.Contains(TEXT("[F]")) && PedestalPrompt.Contains(TEXT("全屏控制中心")));

		Char->SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		PC->SetControlRotation(FRotator::ZeroRotator);
		TestEqual(TEXT("TraceForInteractableActor finds nearby aimed pedestal"),
			PC->TraceForInteractableActor(), static_cast<AActor*>(PromptPedestal));

		TestHUD->ShowInteractionPrompt(PedestalPrompt);
		TestEqual(TEXT("Non-empty prompt makes InteractionPromptBorder visible"),
			static_cast<int32>(TestHUD->InteractionPromptBorder->GetVisibility()), static_cast<int32>(ESlateVisibility::SelfHitTestInvisible));
		TestEqual(TEXT("Active prompt changes CenterReticleText to diamond"),
			TestHUD->CenterReticleText->GetText().ToString(), FString(TEXT("◈")));

		TestHUD->HideInteractionPrompt();
		TestEqual(TEXT("HideInteractionPrompt collapses InteractionPromptBorder"),
			static_cast<int32>(TestHUD->InteractionPromptBorder->GetVisibility()), static_cast<int32>(ESlateVisibility::Collapsed));
		PromptPedestal->Destroy();
	}

	// 8. EnsureArenaLighting 在非 DS 世界正常补齐全部光照 Actor
	{
		const FTransform BuilderTransform(FRotator::ZeroRotator, FVector::ZeroVector);
		AGWM_LevelArenaBuilder* ArenaBuilder = TestWorld.Get()->SpawnActorDeferred<AGWM_LevelArenaBuilder>(
			AGWM_LevelArenaBuilder::StaticClass(), BuilderTransform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!TestNotNull(TEXT("ArenaBuilder spawned"), ArenaBuilder)) return false;
		ArenaBuilder->bAutoBuildOnBeginPlay = false;
		ArenaBuilder->FinishSpawning(BuilderTransform);
		ArenaBuilder->EnsureArenaLighting();

		int32 DirLightCount = 0;
		for (TActorIterator<ADirectionalLight> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It)) ++DirLightCount;
		}
		int32 SkyAtmosCount = 0;
		for (TActorIterator<ASkyAtmosphere> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It)) ++SkyAtmosCount;
		}
		int32 SkyLightCount = 0;
		for (TActorIterator<ASkyLight> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It)) ++SkyLightCount;
		}
		int32 FogCount = 0;
		for (TActorIterator<AExponentialHeightFog> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It)) ++FogCount;
		}

		TestTrue(TEXT("EnsureArenaLighting spawns ADirectionalLight"), DirLightCount >= 1);
		TestTrue(TEXT("EnsureArenaLighting spawns ASkyAtmosphere"), SkyAtmosCount >= 1);
		TestTrue(TEXT("EnsureArenaLighting spawns ASkyLight"), SkyLightCount >= 1);
		TestTrue(TEXT("EnsureArenaLighting spawns AExponentialHeightFog"), FogCount >= 1);
	}

	return true;
}

// ============================================================================
// 测试 11：联机 6 大体验缺陷回归验证（含 RAII SaveSlotGuard 与 ULocalPlayer 自动解绑）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelMultiplayerSixBugFixesRegressionTest,
	"GeneralWorldMap.Level.MultiplayerSixBugFixesRegression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelMultiplayerSixBugFixesRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedGWMQASaveSlotGuard SaveSlotGuard;
	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld created"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem valid"), MapSub)) return false;

	AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());

	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(0.0f, 0.0f, 120.0f));
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Char"), Char)) return false;

	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Char);
	if (UGWM_MapPlayerProxyComponent* PlayerProxy = Char->GetPlayerProxyComponent())
	{
		PlayerProxy->PersistentPlayerId = FName(TEXT("SixBugFixesPlayer"));
	}

	AGWM_LevelArenaBuilder* ArenaBuilder = TestWorld.SpawnActor<AGWM_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder spawned"), ArenaBuilder)) return false;
	ArenaBuilder->BuildShowcaseArena();
	TestWorld.Get()->BeginPlay();

	// 1. 地板与几何体均使用 AGWM_LevelBlockActor，Movable 且开启网络复制
	int32 BlockCount = 0;
	for (TActorIterator<AGWM_LevelBlockActor> It(TestWorld.Get()); It; ++It)
	{
		AGWM_LevelBlockActor* Block = *It;
		if (!IsValid(Block)) continue;
		++BlockCount;
		TestTrue(TEXT("BlockActor replicates to clients"), Block->GetIsReplicated());
		TestTrue(TEXT("BlockActor is always relevant"), Block->bAlwaysRelevant);
		if (UStaticMeshComponent* MeshComp = Block->GetStaticMeshComponent())
		{
			TestEqual(TEXT("BlockActor StaticMeshComponent0 is Movable"), static_cast<int32>(MeshComp->Mobility.GetValue()), static_cast<int32>(EComponentMobility::Movable));
			TestNotNull(TEXT("BlockActor StaticMesh assigned"), MeshComp->GetStaticMesh().Get());
		}
	}
	TestTrue(TEXT("Arena spawned >= 20 replicated AGWM_LevelBlockActors"), BlockCount >= 20);

	// 2. 展区 3 光圈与非玩家 AI 假人验证
	int32 UnlockVolCount = 0;
	for (TActorIterator<AGWM_LevelRegionUnlockVolume> It(TestWorld.Get()); It; ++It)
	{
		AGWM_LevelRegionUnlockVolume* Vol = *It;
		if (!IsValid(Vol)) continue;
		++UnlockVolCount;
		TestFalse(TEXT("UnlockVolume actor is NOT hidden in game"), Vol->IsHidden());
		TestTrue(TEXT("UnlockVolume replicates"), Vol->GetIsReplicated());
		TestTrue(TEXT("UnlockVolume is always relevant"), Vol->bAlwaysRelevant);
		if (UStaticMeshComponent* RingMesh = Vol->FindComponentByClass<UStaticMeshComponent>())
		{
			TestFalse(TEXT("UnlockVolume ring mesh is visible in game"), RingMesh->bHiddenInGame);
			TestTrue(TEXT("UnlockVolume ring mesh sits above Z=0 floor"), RingMesh->GetComponentLocation().Z > 0.0f);
		}
	}
	TestTrue(TEXT("Zone 3 spawned 2 visible RegionUnlockVolumes"), UnlockVolCount >= 2);

	int32 Zone3DummyCount = 0;
	for (TActorIterator<AGWM_LevelZone3DummyPawn> It(TestWorld.Get()); It; ++It)
	{
		AGWM_LevelZone3DummyPawn* Dummy = *It;
		if (!IsValid(Dummy)) continue;
		++Zone3DummyCount;
		TestTrue(TEXT("Zone3DummyPawn replicates"), Dummy->GetIsReplicated());
		TestTrue(TEXT("Zone3DummyPawn is always relevant"), Dummy->bAlwaysRelevant);
		TestTrue(TEXT("Zone3DummyPawn spawned at (0, 5000)"), FVector::Dist2D(Dummy->GetActorLocation(), FVector(0.0f, 5000.0f, 90.0f)) < 5.0f);
	}
	TestEqual(TEXT("Zone 3 spawned replicated AGWM_LevelZone3DummyPawn"), Zone3DummyCount, 1);
	TestFalse(TEXT("Zone 3 AI Dummy did NOT unlock SnowMountain"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain.GetTag()));

	UGWM_LevelMapTileWidget* SampleTile = NewObject<UGWM_LevelMapTileWidget>(TestWorld.Get());
	if (!TestNotNull(TEXT("SampleTile created"), SampleTile)) return false;
	TestTrue(TEXT("Default LockedFogAmount strengthened >= 0.85"), SampleTile->GetLockedFog() >= 0.85f);

	// 3. 动态 POI 巡逻商人与远端队友假人的高频网络同步配置
	AGWM_LevelRemoteBotPawn* FoundBot = nullptr;
	for (TActorIterator<AGWM_LevelRemoteBotPawn> It(TestWorld.Get()); It; ++It)
	{
		FoundBot = *It;
		break;
	}
	if (!TestNotNull(TEXT("Found Zone 7 AGWM_LevelRemoteBotPawn"), FoundBot)) return false;
	TestTrue(TEXT("BotPawn NetUpdateFrequency >= 60Hz"), FoundBot->GetNetUpdateFrequency() >= 60.0f);
	if (TestNotNull(TEXT("BotPawn PlayerProxyComponent"), FoundBot->PlayerProxyComponent.Get()))
	{
		TestTrue(TEXT("BotPawn PositionUpdateInterval <= 0.055s"), FoundBot->PlayerProxyComponent->PositionUpdateInterval <= 0.055f);
	}

	for (TActorIterator<AGWM_LevelPatrolMerchant> It(TestWorld.Get()); It; ++It)
	{
		AGWM_LevelPatrolMerchant* Merchant = *It;
		if (!IsValid(Merchant)) continue;
		TestTrue(TEXT("Merchant NetUpdateFrequency >= 60Hz"), Merchant->GetNetUpdateFrequency() >= 60.0f);
		if (Merchant->POIComponent)
		{
			TestTrue(TEXT("Merchant TrackingUpdateRate <= 0.025s"), Merchant->POIComponent->TrackingUpdateRate <= 0.025f);
		}
	}

	// 4. 右键他人自定义标记本地半透明弱化与恢复
	const FGuid TeammateMarkerId(0xBEA70001, 0, 0, 1);
	TestFalse(TEXT("Marker initially not dimmed"), MapSub->IsCustomMarkerDimmedLocally(TeammateMarkerId));
	TestTrue(TEXT("First toggle dims marker locally"), MapSub->ToggleCustomMarkerDimmedLocally(TeammateMarkerId));
	TestTrue(TEXT("Marker is now dimmed locally"), MapSub->IsCustomMarkerDimmedLocally(TeammateMarkerId));
	TestFalse(TEXT("Second toggle restores marker visibility"), MapSub->ToggleCustomMarkerDimmedLocally(TeammateMarkerId));
	TestFalse(TEXT("Marker is no longer dimmed"), MapSub->IsCustomMarkerDimmedLocally(TeammateMarkerId));

	// 5. 展区 7 存档台 A -> B -> C 闭环（含假人金色信标快照与迷雾静默还原）
	AGWM_LevelInteractPedestal* SavePedestal = nullptr;
	AGWM_LevelInteractPedestal* DirtyPedestal = nullptr;
	AGWM_LevelInteractPedestal* LoadPedestal = nullptr;
	for (TActorIterator<AGWM_LevelInteractPedestal> It(TestWorld.Get()); It; ++It)
	{
		if (!IsValid(*It)) continue;
		if (It->GetActionType() == EGWM_PedestalActionType::SaveSlot) SavePedestal = *It;
		else if (It->GetActionType() == EGWM_PedestalActionType::DirtyState) DirtyPedestal = *It;
		else if (It->GetActionType() == EGWM_PedestalActionType::LoadSlot) LoadPedestal = *It;
	}

	if (!TestNotNull(TEXT("SavePedestal found"), SavePedestal) ||
		!TestNotNull(TEXT("DirtyPedestal found"), DirtyPedestal) ||
		!TestNotNull(TEXT("LoadPedestal found"), LoadPedestal)) return false;

	FoundBot->Tick(0.8f);
	const FVector SavedBotSpot = FoundBot->GetActorLocation();

	SavePedestal->OnInteract(PC);
	TestTrue(TEXT("Bot recorded saved snapshot"), FoundBot->HasSavedSnapshot());
	TestTrue(TEXT("Saved snapshot matches bot spot"), FVector::Dist(FoundBot->GetSavedSnapshotLocation(), SavedBotSpot) < 1.0f);

	bool bFoundBeacon = false;
	for (TActorIterator<AGWM_LevelBlockActor> It(TestWorld.Get()); It; ++It)
	{
		if (IsValid(*It) && It->ActorHasTag(FName(TEXT("GWM_BotSnapshotBeacon"))))
		{
			bFoundBeacon = true;
			break;
		}
	}
	TestTrue(TEXT("SaveSlot spawned golden 3D snapshot beacon"), bFoundBeacon);

	DirtyPedestal->OnInteract(PC);
	TestTrue(TEXT("DirtyState unlocked SnowMountain"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain.GetTag()));
	TestTrue(TEXT("DirtyState visibly displaced moving bot > 200cm"), FVector::Dist2D(FoundBot->GetActorLocation(), SavedBotSpot) > 200.0f);

	LoadPedestal->OnInteract(PC);
	TestFalse(TEXT("LoadSlot restored SnowMountain fog"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain.GetTag()));
	TestTrue(TEXT("LoadSlot snapped moving bot back to exact saved beacon spot"), FVector::Dist(FoundBot->GetActorLocation(), SavedBotSpot) < 1.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
