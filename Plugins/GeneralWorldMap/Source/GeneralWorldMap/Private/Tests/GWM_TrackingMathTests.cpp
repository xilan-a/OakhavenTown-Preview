// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GWM_TestFixtures.h"
#include "Tests/GWM_MockQuestObjects.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "UI/GWM_CompassBarWidget.h"
#include "UI/GWM_MiniMapWidget.h"
#include "UI/GWM_WorldMapWidget.h"
#include "UI/GWM_MapTileWidget.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Settings/GWM_MapSettings.h"
#include "Types/GWM_Tags.h"
#include "Camera/CameraTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Input/HittestGrid.h"
#include <limits>
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

// ============================================================
// 测试 1：屏幕视口边缘裁剪与角度计算
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingMathIntersectionTest,
	"GeneralWorldMap.TrackingMath.ScreenEdgeIntersectionAndAngle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingMathIntersectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	const FVector2D ViewportSize(1920.0f, 1080.0f);
	const FVector2D Center(960.0f, 540.0f);
	const FMargin Padding(40.0f, 40.0f, 40.0f, 40.0f);

	FVector2D Intersection;
	float Angle = 0.0f;

	// 1. 视口内部点：不发生裁剪
	const FVector2D InsideTarget(960.0f, 600.0f);
	const bool bClamped1 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, InsideTarget, ViewportSize, Padding, false, Intersection, Angle);
	TestFalse(TEXT("Inside target is not clamped"), bClamped1);
	TestEqual(TEXT("Inside position matches target"), Intersection, InsideTarget);
	TestEqual(TEXT("Angle points downwards (90 deg)"), Angle, 90.0f);

	// 2. 正右方越界目标
	const FVector2D RightTarget(3000.0f, 540.0f);
	const bool bClamped2 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, RightTarget, ViewportSize, Padding, false, Intersection, Angle);
	TestTrue(TEXT("Right target is clamped"), bClamped2);
	TestEqual(TEXT("Clamped to right edge"), Intersection.X, 1880.0);
	TestEqual(TEXT("Y remains centered"), Intersection.Y, 540.0);
	TestEqual(TEXT("Angle points right (0 deg)"), Angle, 0.0f);

	// 3. 正左方越界目标
	const FVector2D LeftTarget(-500.0f, 540.0f);
	const bool bClamped3 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, LeftTarget, ViewportSize, Padding, false, Intersection, Angle);
	TestTrue(TEXT("Left target is clamped"), bClamped3);
	TestEqual(TEXT("Clamped to left edge"), Intersection.X, 40.0);
	TestEqual(TEXT("Y remains centered"), Intersection.Y, 540.0);
	TestEqual(TEXT("Angle points left (180 deg)"), FMath::Abs(Angle), 180.0f);

	// 4. 正上方越界目标
	const FVector2D TopTarget(960.0f, -200.0f);
	const bool bClamped4 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, TopTarget, ViewportSize, Padding, false, Intersection, Angle);
	TestTrue(TEXT("Top target is clamped"), bClamped4);
	TestEqual(TEXT("X remains centered"), Intersection.X, 960.0);
	TestEqual(TEXT("Clamped to top edge"), Intersection.Y, 40.0);
	TestEqual(TEXT("Angle points up (-90 deg)"), Angle, -90.0f);

	// 5. 正下方越界目标
	const FVector2D BottomTarget(960.0f, 2000.0f);
	const bool bClamped5 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, BottomTarget, ViewportSize, Padding, false, Intersection, Angle);
	TestTrue(TEXT("Bottom target is clamped"), bClamped5);
	TestEqual(TEXT("X remains centered"), Intersection.X, 960.0);
	TestEqual(TEXT("Clamped to bottom edge"), Intersection.Y, 1040.0);
	TestEqual(TEXT("Angle points down (90 deg)"), Angle, 90.0f);

	// 6. 相机背后目标：方向翻转并裁剪
	const FVector2D BehindTarget(960.0f, 400.0f);
	const bool bClamped6 = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, BehindTarget, ViewportSize, Padding, true, Intersection, Angle);
	TestTrue(TEXT("Behind target is clamped"), bClamped6);
	TestEqual(TEXT("Behind target inverted towards bottom"), Intersection.Y, 1040.0);
	TestEqual(TEXT("Behind target angle is 90 deg"), Angle, 90.0f);

	return true;
}

// ============================================================
// 测试 2：距离文本格式化（含 P2-17 边界与 NaN/Inf/负值防御）
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingMathDistanceFormatTest,
	"GeneralWorldMap.TrackingMath.DistanceFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingMathDistanceFormatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	TestEqual(TEXT("4500 cm formats as 45 m"), UGWM_TrackingMath::FormatDistanceText(4500.0f).ToString(), TEXT("45 m"));
	TestEqual(TEXT("150000 cm formats as 1.5 km"), UGWM_TrackingMath::FormatDistanceText(150000.0f).ToString(), TEXT("1.5 km"));
	TestEqual(TEXT("99940 cm (999.4m) stays 999 m"), UGWM_TrackingMath::FormatDistanceText(99940.0f).ToString(), TEXT("999 m"));
	TestEqual(TEXT("99960 cm (999.6m) promotes cleanly to 1.0 km"), UGWM_TrackingMath::FormatDistanceText(99960.0f).ToString(), TEXT("1.0 km"));
	TestEqual(TEXT("100000 cm (1000m) keeps 1 fractional digit as 1.0 km"), UGWM_TrackingMath::FormatDistanceText(100000.0f).ToString(), TEXT("1.0 km"));
	TestEqual(TEXT("Negative distance clamps to 0 m"), UGWM_TrackingMath::FormatDistanceText(-500.0f).ToString(), TEXT("0 m"));
	TestEqual(TEXT("NaN distance safely formats as 0 m"), UGWM_TrackingMath::FormatDistanceText(FMath::Sqrt(-1.0f)).ToString(), TEXT("0 m"));
	TestEqual(TEXT("Inf distance safely formats as 0 m"), UGWM_TrackingMath::FormatDistanceText(std::numeric_limits<float>::infinity()).ToString(), TEXT("0 m"));

	return true;
}

// ============================================================
// 测试 3：耳切法（Ear-Clipping）多边形三角剖分
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingMathEarClippingTest,
	"GeneralWorldMap.TrackingMath.EarClippingTriangulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingMathEarClippingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	TArray<int32> Indices;

	// 1. 少于 3 个顶点：拒绝剖分
	TArray<FVector2D> TwoVerts = { FVector2D(0.f, 0.f), FVector2D(10.f, 10.f) };
	TestFalse(TEXT("Cannot triangulate < 3 verts"), UGWM_TrackingMath::TriangulatePolygonEarClipping(TwoVerts, Indices));

	// 2. 三角形直接返回 {0, 1, 2}
	TArray<FVector2D> TriangleVerts = { FVector2D(0.f, 0.f), FVector2D(10.f, 0.f), FVector2D(5.f, 10.f) };
	TestTrue(TEXT("Triangulates 3 verts"), UGWM_TrackingMath::TriangulatePolygonEarClipping(TriangleVerts, Indices));
	TestEqual(TEXT("Indices count is 3"), Indices.Num(), 3);
	TestEqual(TEXT("Index 0"), Indices[0], 0);
	TestEqual(TEXT("Index 1"), Indices[1], 1);
	TestEqual(TEXT("Index 2"), Indices[2], 2);

	// 3. 凹多边形（L 形多边形，6 顶点，精确面积 = 3.0）
	TArray<FVector2D> LShapeVerts = {
		FVector2D(0.0f, 0.0f),
		FVector2D(2.0f, 0.0f),
		FVector2D(2.0f, 1.0f),
		FVector2D(1.0f, 1.0f),
		FVector2D(1.0f, 2.0f),
		FVector2D(0.0f, 2.0f)
	};
	Indices.Reset();
	TestTrue(TEXT("Triangulates concave L-shape"), UGWM_TrackingMath::TriangulatePolygonEarClipping(LShapeVerts, Indices));
	TestEqual(TEXT("Concave 6-gon has (6-2)*3 = 12 indices"), Indices.Num(), 12);

	double SumArea = 0.0;
	for (int32 i = 0; i + 2 < Indices.Num(); i += 3)
	{
		const int32 I0 = Indices[i];
		const int32 I1 = Indices[i + 1];
		const int32 I2 = Indices[i + 2];
		TestTrue(TEXT("Triangle indices within range"),
			I0 >= 0 && I0 < LShapeVerts.Num() && I1 >= 0 && I1 < LShapeVerts.Num() && I2 >= 0 && I2 < LShapeVerts.Num());
		const FVector2D& A = LShapeVerts[I0];
		const FVector2D& B = LShapeVerts[I1];
		const FVector2D& C = LShapeVerts[I2];
		const double TriArea = 0.5 * ((B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X));
		TestTrue(TEXT("Triangle has positive CCW area"), TriArea > 0.0);
		SumArea += TriArea;
	}
	TestNearlyEqual(TEXT("L-shape triangulated area equals exact polygon area 3.0"), SumArea, 3.0, 1e-6);

	return true;
}

// ============================================================
// 测试 4（P1-54 重写）：摄像机背面射线-矩形边缘相交与零射线统一下边缘回退校验
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingMathBehindCameraRayTest,
	"GeneralWorldMap.TrackingMath.BehindCameraRayIntersection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingMathBehindCameraRayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	const FVector2D ViewportSize(1920.0f, 1080.0f);
	const FVector2D Center(960.0f, 540.0f);
	const FMargin Padding(40.0f, 40.0f, 40.0f, 40.0f);

	FVector2D Intersection;
	float Angle = 0.0f;

	// 1. 射线朝正右 (+X)
	const bool bHitRight = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		Center, FVector2D(1.0f, 0.0f), ViewportSize, Padding, Intersection, Angle);
	TestTrue(TEXT("Ray hits right edge"), bHitRight);
	TestEqual(TEXT("Intersection X is right edge"), Intersection.X, 1880.0);
	TestEqual(TEXT("Intersection Y is centered"), Intersection.Y, 540.0);
	TestEqual(TEXT("Angle is 0 deg"), Angle, 0.0f);

	// 2. 射线朝正上 (-Y in screen space)
	const bool bHitTop = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		Center, FVector2D(0.0f, -1.0f), ViewportSize, Padding, Intersection, Angle);
	TestTrue(TEXT("Ray hits top edge"), bHitTop);
	TestEqual(TEXT("Intersection X is centered"), Intersection.X, 960.0);
	TestEqual(TEXT("Intersection Y is top edge"), Intersection.Y, 40.0);
	TestEqual(TEXT("Angle is -90 deg"), Angle, -90.0f);

	// 3. 零射线统一回退至正下方 (0, 1) -> 下边缘 (960, 1040) 与 90 度（消除恒真敷衍断言）
	const bool bHitZero = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		Center, FVector2D::ZeroVector, ViewportSize, Padding, Intersection, Angle);
	TestTrue(TEXT("Zero ray fallback succeeds"), bHitZero);
	TestNearlyEqual(TEXT("Zero ray fallback X is centered (960)"), Intersection.X, 960.0, 0.01);
	TestNearlyEqual(TEXT("Zero ray fallback Y hits bottom edge (1040)"), Intersection.Y, 1040.0, 0.01);
	TestNearlyEqual(TEXT("Zero ray fallback Angle matches downward direction (90 deg)"), Angle, 90.0f, 0.01f);

	// 4. 相机正后方同心投影（ScreenTarget == ScreenCenter, bBehindCamera == true）回退策略与零射线完全一致
	const bool bBehindCenterClamped = UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		Center, Center, ViewportSize, Padding, true, Intersection, Angle);
	TestTrue(TEXT("Behind-camera center target is clamped"), bBehindCenterClamped);
	TestNearlyEqual(TEXT("Behind-camera center X hits 960"), Intersection.X, 960.0, 0.01);
	TestNearlyEqual(TEXT("Behind-camera center Y hits bottom edge 1040"), Intersection.Y, 1040.0, 0.01);
	TestNearlyEqual(TEXT("Behind-camera center Angle is 90 deg"), Angle, 90.0f, 0.01f);

	return true;
}

// ============================================================
// 测试 5（P1-54 重写）：真实调用 UGWM_CompassBarWidget::NativeTick 校验指数平滑与零平滑吸附
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_CompassBarWidgetTest,
	"GeneralWorldMap.Compass.CompassBarWidgetPropertiesAndTrackingRing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_CompassBarWidgetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;
	ULocalPlayer* LP = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LP)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PC->Possess(Pawn);

	UGWM_CompassBarWidget* Widget = NewObject<UGWM_CompassBarWidget>(World);
	if (!TestNotNull(TEXT("CompassWidget"), Widget)) return false;
	Widget->SetOwningPlayer(PC);
	TestEqual(TEXT("CompassWidget owning player bound to PC"), Widget->GetOwningPlayer(), PC);

	// 1. 验证默认配置与视野
	TestTrue(TEXT("Default CompassFOV is within valid range"), Widget->CompassFOV >= 60.0f && Widget->CompassFOV <= 360.0f);
	TestTrue(TEXT("Default TickIntervalDegrees is valid"), Widget->TickIntervalDegrees >= 5.0f && Widget->TickIntervalDegrees <= 45.0f);
	TestTrue(TEXT("PrimaryTrackingRingColor is valid with positive alpha"), Widget->PrimaryTrackingRingColor.A > 0.0f);
	TestTrue(TEXT("MaxPOIDistance is positive"), Widget->MaxPOIDistance > 0.0f);
	TestTrue(TEXT("POIIconSize is positive"), Widget->POIIconSize.X > 0.0f && Widget->POIIconSize.Y > 0.0f);
	TestTrue(TEXT("QuestPOIIconSize is positive"), Widget->QuestPOIIconSize.X > 0.0f && Widget->QuestPOIIconSize.Y > 0.0f);

	// 2. 验证文本尺寸测量缓存
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const FVector2D Size1 = Widget->MeasureCachedText(TEXT("N"), Font);
	const FVector2D Size2 = Widget->MeasureCachedText(TEXT("N"), Font);
	TestEqual(TEXT("Text size measurement cache consistency"), Size1, Size2);
	TestTrue(TEXT("Measured text size has non-zero area"), Size1.X > 0.0f && Size1.Y > 0.0f);

	// 3. 真实驱动 NativeTick 验证帧率无关指数平滑插值
	// NativeTick 优先读取 PC->PlayerCameraManager->GetCameraRotation().Yaw，单元测试世界未运行完整世界 Tick，需同步更新相机缓存 POV
	auto SyncCameraYaw = [&](float InYaw)
	{
		const FRotator TargetRot(0.0f, InYaw, 0.0f);
		PC->SetControlRotation(TargetRot);
		Pawn->SetActorRotation(TargetRot);
		if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			FMinimalViewInfo POV = CamMgr->GetCameraCacheView();
			POV.Rotation = TargetRot;
			CamMgr->FillCameraCache(POV);
		}
	};

	TestTrue(TEXT("Default YawInterpSpeed is positive"), Widget->YawInterpSpeed > 0.0f);
	const FGeometry TickGeometry = FGeometry::MakeRoot(FVector2D(600.0f, 48.0f), FSlateLayoutTransform());

	Widget->YawInterpSpeed = 10.0f;
	Widget->SmoothedYaw = 0.0f;
	SyncCameraYaw(90.0f);
	Widget->NativeTick(TickGeometry, 0.1f);

	const float ExpectedSmoothed = 90.0f * (1.0f - FMath::Exp(-10.0f * 0.1f));
	TestNearlyEqual(TEXT("NativeTick reads CurrentCameraYaw from owning controller/camera"), Widget->CurrentCameraYaw, 90.0f, 0.01f);
	TestNearlyEqual(TEXT("NativeTick applies exponential yaw smoothing"), Widget->SmoothedYaw, ExpectedSmoothed, 0.05f);

	// 4. 真实驱动 NativeTick 验证跨越 +-180 度边界的最短路径平滑
	Widget->SmoothedYaw = 170.0f;
	SyncCameraYaw(-170.0f);
	Widget->NativeTick(TickGeometry, 0.1f);
	const float ShortestStep = 20.0f * (1.0f - FMath::Exp(-10.0f * 0.1f));
	const float ExpectedWrappedYaw = FRotator::NormalizeAxis(170.0f + ShortestStep);
	TestNearlyEqual(TEXT("NativeTick wraps shortest arc across +-180 deg"), Widget->SmoothedYaw, ExpectedWrappedYaw, 0.1f);

	// 5. 真实驱动 NativeTick 验证 YawInterpSpeed == 0 时立即吸附
	Widget->YawInterpSpeed = 0.0f;
	Widget->SmoothedYaw = 0.0f;
	SyncCameraYaw(90.0f);
	Widget->NativeTick(TickGeometry, 0.016f);
	TestNearlyEqual(TEXT("NativeTick snaps SmoothedYaw immediately when YawInterpSpeed is 0"), Widget->SmoothedYaw, 90.0f, 0.01f);

	return true;
}

// ============================================================
// 测试 6：MiniMap / WorldMap / CompassBar 真实 NativePaint 渲染批次与多边形闭合回归验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_WidgetNativePaintSafetyTest,
	"GeneralWorldMap.Widgets.NativePaintPolygonAndFontSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_WidgetNativePaintSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSubsystem = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	UGWM_TrackingSubsystem* TrackingSubsystem = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSubsystem"), MapSubsystem) ||
		!TestNotNull(TEXT("QuestSubsystem"), QuestSubsystem) ||
		!TestNotNull(TEXT("TrackingSubsystem"), TrackingSubsystem)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(10000.0f, 10000.0f);

	FGWM_BakedPOIEntry BakedHigh;
	BakedHigh.StablePOIId = FGuid::NewGuid();
	BakedHigh.POIType = GWM_Tags::Map::POI::Town;
	BakedHigh.WorldLocation = FVector(1000.0f, 1000.0f, 800.0f);
	BakedHigh.Normalized2D = FVector2D(0.55f, 0.45f);
	BakedHigh.LocationName = FText::FromString(TEXT("High Tower"));
	BakedHigh.bShowOnMiniMap = true;
	BakedHigh.bShowWhenUnrevealed = true;
	BakedHigh.bCanFastTravel = true;
	DataAsset->BakedStaticPOIs.Add(BakedHigh);

	FGWM_BakedPOIEntry BakedLow;
	BakedLow.StablePOIId = FGuid::NewGuid();
	BakedLow.POIType = GWM_Tags::Map::POI::Dungeon;
	BakedLow.WorldLocation = FVector(-1000.0f, -1000.0f, -800.0f);
	BakedLow.Normalized2D = FVector2D(0.45f, 0.55f);
	BakedLow.LocationName = FText::FromString(TEXT("Deep Crypt"));
	BakedLow.bShowOnMiniMap = true;
	BakedLow.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(BakedLow);

	MapSubsystem->SetMapDataAsset(DataAsset);

	// 推送 6 顶点凹多边形搜索区域任务（使用 Core 原生 Tag GWM_Tags::Map::POI::QuestTracking）
	TArray<FGWM_QuestSourceData> QuestSources;
	FGWM_QuestSourceData ConcaveAreaQuest;
	ConcaveAreaQuest.QuestTag = GWM_Tags::Map::POI::QuestTracking;
	ConcaveAreaQuest.QuestTitle = FText::FromString(TEXT("Concave Search Area"));
	ConcaveAreaQuest.ObjectiveText = FText::FromString(TEXT("Search the L-shaped ruins"));
	ConcaveAreaQuest.StageOrdinal = 1;
	ConcaveAreaQuest.bIsSearchArea = true;
	ConcaveAreaQuest.WorldLocations = {
		FVector(-800.0f, -800.0f, 0.0f),
		FVector(800.0f, -800.0f, 0.0f),
		FVector(800.0f, 0.0f, 0.0f),
		FVector(0.0f, 0.0f, 0.0f),
		FVector(0.0f, 800.0f, 0.0f),
		FVector(-800.0f, 800.0f, 0.0f)
	};
	QuestSources.Add(ConcaveAreaQuest);
	QuestSubsystem->UpdateQuestSources(World, QuestSources);

	FGWM_TrackableId PrimaryId;
	PrimaryId.StableId = BakedHigh.StablePOIId;
	PrimaryId.SemanticTag = BakedHigh.POIType;
	TrackingSubsystem->SetPrimaryTarget(PrimaryId);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("TestPC"), PC) || !TestNotNull(TEXT("TestPawn"), Pawn)) return false;
	ULocalPlayer* LP = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("TestLP"), LP)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PC->Possess(Pawn);

	UGWM_MiniMapWidget* MiniMap = NewObject<UGWM_MiniMapWidget>(World);
	UGWM_WorldMapWidget* WorldMap = NewObject<UGWM_WorldMapWidget>(World);
	UGWM_CompassBarWidget* Compass = NewObject<UGWM_CompassBarWidget>(World);
	if (!TestNotNull(TEXT("MiniMap"), MiniMap) || !TestNotNull(TEXT("WorldMap"), WorldMap) || !TestNotNull(TEXT("Compass"), Compass)) return false;

	MiniMap->SetOwningPlayer(PC);
	WorldMap->SetOwningPlayer(PC);
	Compass->SetOwningPlayer(PC);
	TestNotNull(TEXT("MiniMap OwningPlayerPawn is valid"), MiniMap->GetOwningPlayerPawn());
	TestNotNull(TEXT("Compass OwningPlayerPawn is valid"), Compass->GetOwningPlayerPawn());

	TestTrue(TEXT("MiniMap QuestNumberFont is initialized in constructor"), MiniMap->QuestNumberFont.HasValidFont() && MiniMap->QuestNumberFont.Size > 0);
	TestTrue(TEXT("WorldMap QuestNumberFont is initialized in constructor"), WorldMap->QuestNumberFont.HasValidFont() && WorldMap->QuestNumberFont.Size > 0);
	TestTrue(TEXT("Compass QuestNumberFont is initialized in constructor"), Compass->QuestNumberFont.HasValidFont() && Compass->QuestNumberFont.Size > 0);

	FHittestGrid HittestGrid;
	const FPaintArgs PaintArgs(nullptr, HittestGrid, FVector2D::ZeroVector, 1.0, 0.016f);
	const FGeometry AllottedGeometry = FGeometry::MakeRoot(FVector2D(512.0f, 512.0f), FSlateLayoutTransform());
	const FSlateRect CullingRect(0.0f, 0.0f, 512.0f, 512.0f);
	FSlateWindowElementList DrawElements(nullptr);
	const FWidgetStyle WidgetStyle;

	const int32 MiniMapLayer1 = MiniMap->NativePaint(PaintArgs, AllottedGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);
	TestTrue(TEXT("MiniMap NativePaint advances LayerId"), MiniMapLayer1 > 0);

	MiniMap->SetCameraUpMode(true);
	MiniMap->QuestNumberFont = FSlateFontInfo();
	const int32 MiniMapLayer2 = MiniMap->NativePaint(PaintArgs, AllottedGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);
	TestTrue(TEXT("MiniMap NativePaint succeeds with empty font in Camera-Up mode"), MiniMapLayer2 > 0);

	WorldMap->HoveredSinglePOIStableId = BakedHigh.StablePOIId;
	WorldMap->HoveredSinglePOIName = BakedHigh.LocationName;
	WorldMap->HoveredSinglePOIScreenPos = FVector2D(256.0f, 256.0f);
	WorldMap->QuestNumberFont = FSlateFontInfo();
	const int32 WorldMapLayer = WorldMap->NativePaint(PaintArgs, AllottedGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);
	TestTrue(TEXT("WorldMap NativePaint advances LayerId without crash"), WorldMapLayer > 0);

	Compass->QuestNumberFont = FSlateFontInfo();
	const int32 CompassLayer = Compass->NativePaint(PaintArgs, AllottedGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);
	TestTrue(TEXT("CompassBar NativePaint advances LayerId without crash"), CompassLayer > 0);

	return true;
}

// ============================================================
// 回归测试（P1-19 / P1-20 / P2-16 / P2-17）：
//   1. UV 小尺度 (0.001) 凹多边形耳切面积守恒且凹口不越界
//   2. 首尾闭合重复点、连续重复点与共线点预处理
//   3. 小视口与非对称 Padding 射线求交保证 t >= 0（不反向投射）
//   4. NaN / Inf 全入口防御与 999.6m -> 1.0 km 格式化
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_TrackingMathEdgeGeometryAndRobustnessTest,
	"GeneralWorldMap.TrackingMath.EdgeGeometryUVScaleAndNaNRobustness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_TrackingMathEdgeGeometryAndRobustnessTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	auto Cross2D = [](const FVector2D& A, const FVector2D& B, const FVector2D& C) -> double
	{
		return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
	};

	auto IsStrictlyInsideTriangle = [&Cross2D](const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C) -> bool
	{
		const double C1 = Cross2D(A, B, P);
		const double C2 = Cross2D(B, C, P);
		const double C3 = Cross2D(C, A, P);
		return (C1 > 1e-15 && C2 > 1e-15 && C3 > 1e-15) || (C1 < -1e-15 && C2 < -1e-15 && C3 < -1e-15);
	};

	auto VerifyConcaveUVPolygon = [&](const TCHAR* CaseLabel, const TArray<FVector2D>& Verts, double ExpectedArea, const FVector2D& NotchPoint)
	{
		TArray<int32> Indices;
		if (!TestTrue(*FString::Printf(TEXT("%s: ear clipping succeeds"), CaseLabel),
			UGWM_TrackingMath::TriangulatePolygonEarClipping(Verts, Indices))) return;

		TestTrue(*FString::Printf(TEXT("%s: produces valid triangle list"), CaseLabel), Indices.Num() >= 3 && (Indices.Num() % 3) == 0);

		double TotalArea = 0.0;
		bool bAnyTriangleCoversNotch = false;
		for (int32 i = 0; i + 2 < Indices.Num(); i += 3)
		{
			const FVector2D& A = Verts[Indices[i]];
			const FVector2D& B = Verts[Indices[i + 1]];
			const FVector2D& C = Verts[Indices[i + 2]];
			const double TriArea = 0.5 * Cross2D(A, B, C);
			TestTrue(*FString::Printf(TEXT("%s: triangle %d has positive CCW area"), CaseLabel, i / 3), TriArea > 0.0);
			TotalArea += TriArea;

			if (IsStrictlyInsideTriangle(NotchPoint, A, B, C))
			{
				bAnyTriangleCoversNotch = true;
			}
		}

		TestNearlyEqual(*FString::Printf(TEXT("%s: triangulated area conserves exact polygon area"), CaseLabel),
			TotalArea, ExpectedArea, 1e-10);
		TestFalse(*FString::Printf(TEXT("%s: no triangle bridges across concave notch"), CaseLabel), bAnyTriangleCoversNotch);
	};

	// 1. [0,1] UV 小尺度 (0.001 边长) L 形凹多边形：精确面积 = 3e-6，凹口内测试点 (0.5015, 0.5015)
	const TArray<FVector2D> SmallUVConcave = {
		FVector2D(0.500, 0.500),
		FVector2D(0.502, 0.500),
		FVector2D(0.502, 0.501),
		FVector2D(0.501, 0.501),
		FVector2D(0.501, 0.502),
		FVector2D(0.500, 0.502)
	};
	VerifyConcaveUVPolygon(TEXT("UVScale_0.001_LShape"), SmallUVConcave, 3.0e-6, FVector2D(0.5015, 0.5015));

	// 2. 含共线中点、连续重复点与首尾闭合重复点的凹多边形
	const TArray<FVector2D> DirtyClosedConcave = {
		FVector2D(0.500, 0.500),
		FVector2D(0.501, 0.500), // 共线中点
		FVector2D(0.502, 0.500),
		FVector2D(0.502, 0.501),
		FVector2D(0.502, 0.501), // 连续重复点
		FVector2D(0.501, 0.501),
		FVector2D(0.501, 0.502),
		FVector2D(0.500, 0.502),
		FVector2D(0.500, 0.500)  // 首尾闭合重复点
	};
	VerifyConcaveUVPolygon(TEXT("UVScale_ClosedDuplicateCollinear"), DirtyClosedConcave, 3.0e-6, FVector2D(0.5015, 0.5015));

	// 3. 小视口（100x100 配 Padding 60）安全矩形收敛不反向投射
	FVector2D Intersection = FVector2D::ZeroVector;
	float Angle = 0.0f;
	const bool bSmallHit = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		FVector2D(50.0, 50.0), FVector2D(1.0, 0.0), FVector2D(100.0, 100.0), FMargin(60.0f), Intersection, Angle);
	TestTrue(TEXT("Small viewport with oversized padding succeeds"), bSmallHit);
	TestNearlyEqual(TEXT("Small viewport collapses X cleanly to center 50"), Intersection.X, 50.0, 0.01);
	TestNearlyEqual(TEXT("Small viewport collapses Y cleanly to center 50"), Intersection.Y, 50.0, 0.01);
	TestNearlyEqual(TEXT("Small viewport angle preserved at 0 deg"), Angle, 0.0f, 0.01f);

	// 4. 非对称 Padding（ScreenCenter=(500,300) 落于安全框 [700, 950] 左侧外）：射线必须 t >= 0 不反向投射
	const FVector2D AsymViewport(1000.0, 600.0);
	const FVector2D AsymCenter(500.0, 300.0);
	const FMargin AsymPadding(700.0f, 50.0f, 50.0f, 50.0f);

	const bool bAsymRight = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		AsymCenter, FVector2D(1.0, 0.0), AsymViewport, AsymPadding, Intersection, Angle);
	TestTrue(TEXT("Asymmetric padding right ray succeeds"), bAsymRight);
	TestNearlyEqual(TEXT("Asymmetric padding right ray hits RIGHT bound 950 (t >= 0, no flip)"), Intersection.X, 950.0, 0.01);
	TestNearlyEqual(TEXT("Asymmetric padding right ray Y stays 300"), Intersection.Y, 300.0, 0.01);
	TestNearlyEqual(TEXT("Asymmetric padding right ray angle is 0 deg"), Angle, 0.0f, 0.01f);

	const bool bAsymLeft = UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		AsymCenter, FVector2D(-1.0, 0.0), AsymViewport, AsymPadding, Intersection, Angle);
	TestTrue(TEXT("Asymmetric padding left ray succeeds"), bAsymLeft);
	TestNearlyEqual(TEXT("Asymmetric padding left ray hits LEFT bound 700 (t >= 0)"), Intersection.X, 700.0, 0.01);
	TestNearlyEqual(TEXT("Asymmetric padding left ray angle is 180 deg"), FMath::Abs(Angle), 180.0f, 0.01f);

	// 5. NaN / Inf 全入口防御（P1-20 / P1-19 / P2-16）
	const double NaNVal = FMath::Sqrt(-1.0);
	const double InfVal = std::numeric_limits<double>::infinity();

	TestFalse(TEXT("NaN RayDir rejected"),
		UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(AsymCenter, FVector2D(NaNVal, 0.0), AsymViewport, FMargin(20.0f), Intersection, Angle));
	TestFalse(TEXT("Inf ScreenCenter rejected"),
		UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(FVector2D(InfVal, 0.0), FVector2D(1.0, 0.0), AsymViewport, FMargin(20.0f), Intersection, Angle));
	TestFalse(TEXT("NaN ViewportSize rejected"),
		UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(AsymCenter, FVector2D(1.0, 0.0), FVector2D(NaNVal, 600.0), FMargin(20.0f), Intersection, Angle));
	TestFalse(TEXT("NaN ScreenTarget rejected"),
		UGWM_TrackingMath::CalculateScreenEdgeIntersection(AsymCenter, FVector2D(NaNVal, 100.0), AsymViewport, FMargin(20.0f), false, Intersection, Angle));

	TArray<FVector2D> NaNPoly = { FVector2D(0.0, 0.0), FVector2D(NaNVal, 0.0), FVector2D(1.0, 1.0) };
	TArray<int32> NaNIndices;
	TestFalse(TEXT("Polygon with NaN vertex rejected"), UGWM_TrackingMath::TriangulatePolygonEarClipping(NaNPoly, NaNIndices));
	TestEqual(TEXT("Rejected NaN polygon emits 0 indices"), NaNIndices.Num(), 0);

	// 6. 999.6m -> 1.0 km 格式化回归（P2-17）
	TestEqual(TEXT("999.6m formats as 1.0 km"), UGWM_TrackingMath::FormatDistanceText(99960.0f).ToString(), TEXT("1.0 km"));

	return true;
}

// ============================================================
// 回归测试（P1-21 / P1-57）：MapTileWidget::NativePaint 空渲染器安全与配置热切换迷雾响应
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapTileWidgetNativePaintNullSafetyTest,
	"GeneralWorldMap.Widgets.MapTileNativePaintAndConfigHotSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapTileWidgetNativePaintNullSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->RegionDisplayNames.Add(GWM_Tags::Map::Region::SnowMountain, FText::FromString(TEXT("Frozen Peaks")));
	MapSub->SetMapDataAsset(DataAsset);

	UGWM_TestMapTileWidget* TileWidget = NewObject<UGWM_TestMapTileWidget>(World);
	if (!TestNotNull(TEXT("TestMapTileWidget"), TileWidget)) return false;

	FGWM_MapTileConfig TileConfig;
	TileConfig.RegionTag = GWM_Tags::Map::Region::SnowMountain;
	TileConfig.WorldExtent = FVector2D(5000.0f, 5000.0f);
	TileWidget->InitializeTile(TileConfig);

	TestNearlyEqual(TEXT("Locked region tile starts at full fog 1.0"), TileWidget->GetCurrentFogAmount(), 1.0f, 0.001f);

	// 在 >=180x180 几何与满迷雾状态下执行真实 NativePaint（覆盖黑幕、FVector2f 边线与无渲染器安全文本测宽分支）
	FHittestGrid HittestGrid;
	const FPaintArgs PaintArgs(nullptr, HittestGrid, FVector2D::ZeroVector, 1.0, 0.016f);
	const FGeometry LargeGeometry = FGeometry::MakeRoot(FVector2D(256.0f, 256.0f), FSlateLayoutTransform());
	const FSlateRect CullingRect(0.0f, 0.0f, 256.0f, 256.0f);
	FSlateWindowElementList DrawElements(nullptr);
	const FWidgetStyle WidgetStyle;

	const int32 OutLayerId = TileWidget->InvokeNativePaintForTest(PaintArgs, LargeGeometry, CullingRect, DrawElements, 0, WidgetStyle, true);
	TestTrue(TEXT("MapTileWidget NativePaint advances LayerId safely"), OutLayerId > 0);

	// P1-57 配置热切换：关闭全局迷雾开关 bEnableFogOfWar=false，切片立即启动消散并收敛至 0
	{
		FGWM_FeatureConfig NoFogConfig = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		NoFogConfig.bEnableFogOfWar = false;
		NoFogConfig.GlobalFogFadeSpeedScale = 10.0f;
		FGWM_ScopedFeatureConfigOverride ScopedNoFog(NoFogConfig);

		TestTrue(TEXT("MapTileWidget starts fog fade animation immediately on config hot swap"), TileWidget->IsFogAnimating());
		for (int32 Step = 0; Step < 20; ++Step)
		{
			TileWidget->InvokeNativeTickForTest(LargeGeometry, 0.25f);
		}
		TestNearlyEqual(TEXT("MapTileWidget converges to 0.0 fog when FogOfWar disabled"), TileWidget->GetCurrentFogAmount(), 0.0f, 0.001f);
		TestFalse(TEXT("MapTileWidget clears bFogAnimationActive after convergence"), TileWidget->IsFogAnimating());
	}

	TileWidget->InvokeNativeDestructForTest();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
