// Copyright @Xilan. Showcase Level & QA Testbed Arena & Actor Automation Tests.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GWM_LevelTestFixture.h"
#include "Framework/GWM_LevelGameMode.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Actors/GWM_LevelTestActors.h"
#include "Actors/GWM_MapBakeBounds.h"
#include "Actors/GWM_RegionUnlockVolume.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Data/GWM_MapDataAsset.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "Types/GWM_Tags.h"
#include "Utils/GWM_LevelTags.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Math/NumericLimits.h"
#include "Net/UnrealNetwork.h"

// ============================================================================
// 测试 1：程序化切片纹理生成（含 PlatformData / Mips / BulkData 严格早退校验）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelProceduralTileTextureTest,
	"GeneralWorldMap.Level.ProceduralTileTexture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelProceduralTileTextureTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FColor BaseColor(50, 150, 60, 255);
	const FColor BorderColor(20, 70, 30, 255);

	UTexture2D* Tex = AGWM_LevelGameMode::CreateProceduralTileTexture(128, 128, BaseColor, BorderColor);
	if (!TestNotNull(TEXT("Generated texture is not null"), Tex)) return false;

	TestEqual(TEXT("Texture Width"), Tex->GetSizeX(), 128);
	TestEqual(TEXT("Texture Height"), Tex->GetSizeY(), 128);
	TestTrue(TEXT("Texture SRGB enabled"), Tex->SRGB);
	TestEqual(TEXT("Texture PixelFormat"), static_cast<int32>(Tex->GetPixelFormat()), static_cast<int32>(PF_B8G8R8A8));

	FTexturePlatformData* PlatformData = Tex->GetPlatformData();
	if (!TestNotNull(TEXT("Tile texture PlatformData is valid"), PlatformData)) return false;
	if (!TestTrue(TEXT("Tile texture has mip 0"), PlatformData->Mips.Num() > 0)) return false;

	FTexture2DMipMap& Mip = PlatformData->Mips[0];
	const void* Data = Mip.BulkData.Lock(LOCK_READ_ONLY);
	if (!TestNotNull(TEXT("BulkData is accessible"), Data))
	{
		Mip.BulkData.Unlock();
		return false;
	}

	const FColor* Pixels = static_cast<const FColor*>(Data);
	TestEqual(TEXT("Corner pixel is BorderColor"), Pixels[0], BorderColor);
	const FColor CenterGridColor = Pixels[64 * 128 + 64];
	TestEqual(TEXT("Center crosshair pixel color"), CenterGridColor.R, static_cast<uint8>(255 - BorderColor.R));
	Mip.BulkData.Unlock();

	return true;
}

// ============================================================================
// 测试 2：程序化图标笔刷纹理几何、只读锁与非方形安全验证 (Chevron / CircleBadge / DiamondPin)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelProceduralIconBrushesTest,
	"GeneralWorldMap.Level.ProceduralIconBrushes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelProceduralIconBrushesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Chevron (箭头)
	UTexture2D* ChevronTex = AGWM_LevelGameMode::CreateChevronTexture(64, 64);
	if (!TestNotNull(TEXT("Chevron texture created"), ChevronTex)) return false;
	TestEqual(TEXT("Chevron Width"), ChevronTex->GetSizeX(), 64);
	TestEqual(TEXT("Chevron Height"), ChevronTex->GetSizeY(), 64);
	TestEqual(TEXT("Chevron Format"), static_cast<int32>(ChevronTex->GetPixelFormat()), static_cast<int32>(PF_B8G8R8A8));

	FTexturePlatformData* ChevronData = ChevronTex->GetPlatformData();
	if (!TestNotNull(TEXT("Chevron PlatformData valid"), ChevronData)) return false;
	if (!TestTrue(TEXT("Chevron has mip 0"), ChevronData->Mips.Num() > 0)) return false;
	{
		FTexture2DMipMap& Mip = ChevronData->Mips[0];
		const void* Data = Mip.BulkData.Lock(LOCK_READ_ONLY);
		if (!TestNotNull(TEXT("Chevron BulkData"), Data))
		{
			Mip.BulkData.Unlock();
			return false;
		}
		const FColor* Pixels = static_cast<const FColor*>(Data);
		const FColor ApexPixel = Pixels[7 * 64 + 31];
		TestTrue(TEXT("Chevron Apex Alpha > 0"), ApexPixel.A > 0);
		const FColor OuterPixel = Pixels[5 * 64 + 5];
		TestEqual(TEXT("Chevron Outer Corner Alpha == 0"), OuterPixel.A, static_cast<uint8>(0));
		Mip.BulkData.Unlock();
	}

	// 2. CircleBadge (圆环徽章)
	UTexture2D* CircleTex = AGWM_LevelGameMode::CreateCircleBadgeTexture(64, 64);
	if (!TestNotNull(TEXT("CircleBadge texture created"), CircleTex)) return false;
	TestEqual(TEXT("CircleBadge Width"), CircleTex->GetSizeX(), 64);
	TestEqual(TEXT("CircleBadge Height"), CircleTex->GetSizeY(), 64);

	FTexturePlatformData* CircleData = CircleTex->GetPlatformData();
	if (!TestNotNull(TEXT("CircleBadge PlatformData valid"), CircleData)) return false;
	if (!TestTrue(TEXT("CircleBadge has mip 0"), CircleData->Mips.Num() > 0)) return false;
	{
		FTexture2DMipMap& Mip = CircleData->Mips[0];
		const void* Data = Mip.BulkData.Lock(LOCK_READ_ONLY);
		if (!TestNotNull(TEXT("CircleBadge BulkData"), Data))
		{
			Mip.BulkData.Unlock();
			return false;
		}
		const FColor* Pixels = static_cast<const FColor*>(Data);
		const FColor CenterPixel = Pixels[31 * 64 + 31];
		TestEqual(TEXT("CircleBadge Center is White"), CenterPixel, FColor(255, 255, 255, 255));
		const FColor CornerPixel = Pixels[0];
		TestEqual(TEXT("CircleBadge Corner Alpha == 0"), CornerPixel.A, static_cast<uint8>(0));
		Mip.BulkData.Unlock();
	}

	// 3. DiamondPin (菱形标记，只读锁 LOCK_READ_ONLY)
	UTexture2D* DiamondTex = AGWM_LevelGameMode::CreateDiamondPinTexture(64, 64);
	if (!TestNotNull(TEXT("DiamondPin texture created"), DiamondTex)) return false;
	TestEqual(TEXT("DiamondPin Width"), DiamondTex->GetSizeX(), 64);
	TestEqual(TEXT("DiamondPin Height"), DiamondTex->GetSizeY(), 64);

	FTexturePlatformData* DiamondData = DiamondTex->GetPlatformData();
	if (!TestNotNull(TEXT("DiamondPin PlatformData valid"), DiamondData)) return false;
	if (!TestTrue(TEXT("DiamondPin has mip 0"), DiamondData->Mips.Num() > 0)) return false;
	{
		FTexture2DMipMap& Mip = DiamondData->Mips[0];
		const void* Data = Mip.BulkData.Lock(LOCK_READ_ONLY);
		if (!TestNotNull(TEXT("DiamondPin BulkData"), Data))
		{
			Mip.BulkData.Unlock();
			return false;
		}
		const FColor* Pixels = static_cast<const FColor*>(Data);
		const FColor CenterPixel = Pixels[31 * 64 + 31];
		TestEqual(TEXT("DiamondPin Center Dot Color"), CenterPixel, FColor(20, 25, 35, 255));
		const FColor CornerPixel = Pixels[0];
		TestEqual(TEXT("DiamondPin Corner Alpha == 0"), CornerPixel.A, static_cast<uint8>(0));
		Mip.BulkData.Unlock();
	}

	// 4. 非方形尺寸安全生成回归 (P3-12)
	UTexture2D* RectChevron = AGWM_LevelGameMode::CreateChevronTexture(64, 32);
	UTexture2D* RectCircle = AGWM_LevelGameMode::CreateCircleBadgeTexture(64, 32);
	UTexture2D* RectDiamond = AGWM_LevelGameMode::CreateDiamondPinTexture(32, 64);
	if (!TestNotNull(TEXT("Non-square Chevron created"), RectChevron)) return false;
	if (!TestNotNull(TEXT("Non-square Circle created"), RectCircle)) return false;
	if (!TestNotNull(TEXT("Non-square Diamond created"), RectDiamond)) return false;
	TestEqual(TEXT("Non-square Chevron height == 32"), RectChevron->GetSizeY(), 32);
	TestEqual(TEXT("Non-square Circle width == 64"), RectCircle->GetSizeX(), 64);
	TestEqual(TEXT("Non-square Diamond height == 64"), RectDiamond->GetSizeY(), 64);

	return true;
}

// ============================================================================
// 测试 3：AGWM_MapBakeBounds 网格切片与全局范围验证 (Zone 0)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone0_MapBakeBoundsTilingTest,
	"GeneralWorldMap.Level.Zone0_MapBakeBoundsTiling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone0_MapBakeBoundsTilingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_MapBakeBounds* BakeBounds = TestWorld.SpawnActor<AGWM_MapBakeBounds>();
	if (!TestNotNull(TEXT("BakeBounds spawned"), BakeBounds)) return false;

	if (!TestNotNull(TEXT("BoundsBox exists"), BakeBounds->BoundsBox.Get())) return false;
	BakeBounds->BoundsBox->SetBoxExtent(FVector(12000.0f, 12000.0f, 5000.0f));
#if WITH_EDITORONLY_DATA
	if (BakeBounds->SceneCapture) BakeBounds->SceneCapture->OrthoWidth = 24000.0f;
#endif
	BakeBounds->TileGridX = 2;
	BakeBounds->TileGridY = 2;

	const FGWM_MapBounds Bounds = BakeBounds->GetMapBounds();
	TestEqual(TEXT("Bounds Center"), Bounds.Center, FVector2D(0.0f, 0.0f));
	TestEqual(TEXT("Bounds Extent"), Bounds.Extent, FVector2D(12000.0f, 12000.0f));
	TestEqual(TEXT("World Min X (South -X)"), BakeBounds->GetWorldMinX(), -12000.0f);
	TestEqual(TEXT("World Max X (North +X)"), BakeBounds->GetWorldMaxX(), 12000.0f);
	TestEqual(TEXT("World Min Y (West -Y)"), BakeBounds->GetWorldMinY(), -12000.0f);
	TestEqual(TEXT("World Max Y (East +Y)"), BakeBounds->GetWorldMaxY(), 12000.0f);

	FVector2D TileCenterNW, TileExtentNW;
	UGWM_MapDataAsset::CalculateGridTilePlacement(Bounds, 2, 2, 0, 0, TileCenterNW, TileExtentNW);
	TestEqual(TEXT("Tile 0,0 (NW) Center"), TileCenterNW, FVector2D(6000.0f, -6000.0f));
	TestEqual(TEXT("Tile 0,0 (NW) Extent"), TileExtentNW, FVector2D(6000.0f, 6000.0f));

	FVector2D TileCenterNE, TileExtentNE;
	UGWM_MapDataAsset::CalculateGridTilePlacement(Bounds, 2, 2, 1, 0, TileCenterNE, TileExtentNE);
	TestEqual(TEXT("Tile 1,0 (NE) Center"), TileCenterNE, FVector2D(6000.0f, 6000.0f));
	TestEqual(TEXT("Tile 1,0 (NE) Extent"), TileExtentNE, FVector2D(6000.0f, 6000.0f));

	FVector2D TileCenterSW, TileExtentSW;
	UGWM_MapDataAsset::CalculateGridTilePlacement(Bounds, 2, 2, 0, 1, TileCenterSW, TileExtentSW);
	TestEqual(TEXT("Tile 0,1 (SW) Center"), TileCenterSW, FVector2D(-6000.0f, -6000.0f));
	TestEqual(TEXT("Tile 0,1 (SW) Extent"), TileExtentSW, FVector2D(6000.0f, 6000.0f));

	FVector2D TileCenterSE, TileExtentSE;
	UGWM_MapDataAsset::CalculateGridTilePlacement(Bounds, 2, 2, 1, 1, TileCenterSE, TileExtentSE);
	TestEqual(TEXT("Tile 1,1 (SE) Center"), TileCenterSE, FVector2D(-6000.0f, 6000.0f));
	TestEqual(TEXT("Tile 1,1 (SE) Extent"), TileExtentSE, FVector2D(6000.0f, 6000.0f));

	return true;
}

// ============================================================================
// 测试 4：AGWM_LevelArenaBuilder 全 8 展区程序化构建（含游戏世界不生成 BakeBounds 校验）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelArenaBuilderProceduralSpawnTest,
	"GeneralWorldMap.Level.ArenaBuilderProceduralSpawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelArenaBuilderProceduralSpawnTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelArenaBuilder* Builder = TestWorld.SpawnActor<AGWM_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;

	Builder->BuildShowcaseArena();

	TestTrue(TEXT("SpawnedArenaActors count > 50"), Builder->SpawnedArenaActors.Num() > 50);

	int32 MissingTagCount = 0;
	int32 POICount = 0;
	int32 PedestalCount = 0;
	int32 PillarCount = 0;
	int32 SignboardCount = 0;
	int32 VolumeCount = 0;
	int32 TargetDummyCount = 0;
	bool bHasBakeBounds = false;
	bool bHasBotPawn = false;
	bool bHasLatentFloor = false;

	for (AActor* Actor : Builder->SpawnedArenaActors)
	{
		if (!Actor) continue;
		if (!Actor->ActorHasTag(FName(TEXT("GWM_ArenaSpawned")))) MissingTagCount++;

		if (Actor->IsA<AGWM_LevelPOIActor>()) POICount++;
		else if (Actor->IsA<AGWM_LevelInteractPedestal>()) PedestalCount++;
		else if (Actor->IsA<AGWM_LevelTeleportPillar>()) PillarCount++;
		else if (Actor->IsA<AGWM_LevelSignboard>()) SignboardCount++;
		else if (Actor->IsA<AGWM_LevelRegionUnlockVolume>()) VolumeCount++;
		else if (Actor->IsA<AGWM_LevelTargetDummy>()) TargetDummyCount++;
		else if (Actor->IsA<AGWM_MapBakeBounds>()) bHasBakeBounds = true;
		else if (Actor->IsA<AGWM_LevelRemoteBotPawn>()) bHasBotPawn = true;
		else if (Actor->IsA<AGWM_LevelLatentFloor>()) bHasLatentFloor = true;
	}

	TestEqual(TEXT("All spawned actors have GWM_ArenaSpawned tag"), MissingTagCount, 0);
	TestFalse(TEXT("Game world does NOT spawn editor-only AGWM_MapBakeBounds"), bHasBakeBounds);
	TestTrue(TEXT("Has RemoteBotPawn"), bHasBotPawn);
	TestTrue(TEXT("Has LatentFloor"), bHasLatentFloor);
	TestTrue(TEXT("Has POI actors (>= 20)"), POICount >= 20);
	TestTrue(TEXT("Has pedestals (>= 10)"), PedestalCount >= 10);
	TestEqual(TEXT("Has 7 teleport pillars"), PillarCount, 7);
	TestTrue(TEXT("Has signboards (>= 8)"), SignboardCount >= 8);
	TestTrue(TEXT("Has unlock volumes (>= 2)"), VolumeCount >= 2);
	TestEqual(TEXT("Has 5 dynamic target dummies"), TargetDummyCount, 5);

	return true;
}

// ============================================================================
// 测试 5：AGWM_LevelArenaBuilder 幂等清理与场景无关静态网格保护测试 (P2-38)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelArenaBuilderIdempotencyTest,
	"GeneralWorldMap.Level.ArenaBuilderIdempotency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelArenaBuilderIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	// 预先放置一个不属于展区构建器的普通 AStaticMeshActor（不带 GWM_Keep），验证 ClearShowcaseArena 绝不误删
	AStaticMeshActor* UnrelatedProp = TestWorld.SpawnActor<AStaticMeshActor>(FVector(9999.0f, 9999.0f, 0.0f));
	if (!TestNotNull(TEXT("Unrelated AStaticMeshActor spawned"), UnrelatedProp)) return false;

	AGWM_LevelArenaBuilder* Builder = TestWorld.SpawnActor<AGWM_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;

	Builder->BuildShowcaseArena();
	const int32 InitialCount = Builder->SpawnedArenaActors.Num();
	TestTrue(TEXT("Initial build spawned actors"), InitialCount > 0);

	// 1. 清理全部构建器产物
	Builder->ClearShowcaseArena();
	TestEqual(TEXT("SpawnedArenaActors empty after clear"), Builder->SpawnedArenaActors.Num(), 0);
	TestTrue(TEXT("Unrelated AStaticMeshActor preserved after ClearShowcaseArena"), IsValid(UnrelatedProp) && !UnrelatedProp->IsActorBeingDestroyed());

	TArray<AActor*> RemainingTaggedActors;
	UGameplayStatics::GetAllActorsWithTag(TestWorld.Get(), FName(TEXT("GWM_ArenaSpawned")), RemainingTaggedActors);
	TestEqual(TEXT("No GWM_ArenaSpawned actors remain after clear"), RemainingTaggedActors.Num(), 0);

	// 2. 再次重建，验证数量严格一致无残留翻倍
	Builder->BuildShowcaseArena();
	TestEqual(TEXT("Rebuild matches initial actor count"), Builder->SpawnedArenaActors.Num(), InitialCount);

	return true;
}

// ============================================================================
// 测试 6：AGWM_LevelSignboard 几何尺寸、+X 正面法线与文字无穿模对齐
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelSignboardGeometryAndOrientationTest,
	"GeneralWorldMap.Level.SignboardGeometryAndAlignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelSignboardGeometryAndOrientationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelSignboard* Signboard = TestWorld.SpawnActor<AGWM_LevelSignboard>(FVector(100.0f, 200.0f, 50.0f));
	if (!TestNotNull(TEXT("Signboard spawned"), Signboard)) return false;

	if (!TestNotNull(TEXT("BaseMesh exists"), Signboard->BaseMesh.Get())) return false;
	TestEqual(TEXT("BaseMesh Scale is (0.8, 3.8, 0.2)"), Signboard->BaseMesh->GetRelativeScale3D(), FVector(0.8f, 3.8f, 0.2f));

	if (!TestNotNull(TEXT("PillarMeshLeft exists"), Signboard->PillarMeshLeft.Get())) return false;
	TestEqual(TEXT("PillarMeshLeft Location Y is -150"), Signboard->PillarMeshLeft->GetRelativeLocation(), FVector(0.0f, -150.0f, 110.0f));

	if (!TestNotNull(TEXT("PillarMeshRight exists"), Signboard->PillarMeshRight.Get())) return false;
	TestEqual(TEXT("PillarMeshRight Location Y is +150"), Signboard->PillarMeshRight->GetRelativeLocation(), FVector(0.0f, 150.0f, 110.0f));

	if (!TestNotNull(TEXT("BackboardMesh exists"), Signboard->BackboardMesh.Get())) return false;
	TestEqual(TEXT("BackboardMesh Scale is (0.16, 3.6, 2.2)"), Signboard->BackboardMesh->GetRelativeScale3D(), FVector(0.16f, 3.6f, 2.2f));

	if (!TestNotNull(TEXT("FrameMesh exists"), Signboard->FrameMesh.Get())) return false;
	TestEqual(TEXT("FrameMesh Scale is (0.12, 3.7, 2.3)"), Signboard->FrameMesh->GetRelativeScale3D(), FVector(0.12f, 3.7f, 2.3f));

	if (!TestNotNull(TEXT("TitleLabel exists"), Signboard->TitleLabel.Get())) return false;
	TestEqual(TEXT("TitleLabel RelativeLocation X is +12.0f"), Signboard->TitleLabel->GetRelativeLocation().X, 12.0);
	TestEqual(TEXT("TitleLabel RelativeRotation is ZeroRotator (+X normal)"), Signboard->TitleLabel->GetRelativeRotation(), FRotator::ZeroRotator);

	if (!TestNotNull(TEXT("SubtitleLabel exists"), Signboard->SubtitleLabel.Get())) return false;
	TestEqual(TEXT("SubtitleLabel RelativeLocation X is +12.0f"), Signboard->SubtitleLabel->GetRelativeLocation().X, 12.0);
	TestEqual(TEXT("SubtitleLabel RelativeRotation is ZeroRotator"), Signboard->SubtitleLabel->GetRelativeRotation(), FRotator::ZeroRotator);

	if (!TestNotNull(TEXT("StepsLabel exists"), Signboard->StepsLabel.Get())) return false;
	TestEqual(TEXT("StepsLabel RelativeLocation X is +12.0f"), Signboard->StepsLabel->GetRelativeLocation().X, 12.0);
	TestEqual(TEXT("StepsLabel RelativeRotation is ZeroRotator"), Signboard->StepsLabel->GetRelativeRotation(), FRotator::ZeroRotator);

	if (!TestNotNull(TEXT("ResultsLabel exists"), Signboard->ResultsLabel.Get())) return false;
	TestEqual(TEXT("ResultsLabel RelativeLocation X is +12.0f"), Signboard->ResultsLabel->GetRelativeLocation().X, 12.0);
	TestEqual(TEXT("ResultsLabel RelativeRotation is ZeroRotator"), Signboard->ResultsLabel->GetRelativeRotation(), FRotator::ZeroRotator);

	Signboard->SetupSignboard(
		FText::FromString(TEXT("测试标题")),
		FText::FromString(TEXT("测试副标题")),
		FText::FromString(TEXT("测试步骤")),
		FText::FromString(TEXT("测试结果")),
		FLinearColor::Green);

	TestEqual(TEXT("TitleLabel Text assigned"), Signboard->TitleLabel->Text.ToString(), FString(TEXT("测试标题")));
	TestEqual(TEXT("SubtitleLabel Text assigned"), Signboard->SubtitleLabel->Text.ToString(), FString(TEXT("测试副标题")));

	return true;
}

// ============================================================================
// 测试 7：展区 0-7 看板全部朝向中央入口 (0, 0, 0)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelArenaSignboardHubOrientationTest,
	"GeneralWorldMap.Level.ArenaSignboardHubOrientation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelArenaSignboardHubOrientationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelArenaBuilder* Builder = TestWorld.SpawnActor<AGWM_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;

	Builder->BuildShowcaseArena();

	int32 SignboardCount = 0;
	for (AActor* Spawned : Builder->SpawnedArenaActors)
	{
		AGWM_LevelSignboard* Signboard = Cast<AGWM_LevelSignboard>(Spawned);
		if (!Signboard) continue;

		SignboardCount++;
		const FVector Loc = Signboard->GetActorLocation();
		const float ActualYaw = FRotator::NormalizeAxis(Signboard->GetActorRotation().Yaw);
		const float ExpectedYaw = FRotator::NormalizeAxis((FVector::ZeroVector - Loc).Rotation().Yaw);
		const float DeltaYaw = FMath::Abs(FRotator::NormalizeAxis(ActualYaw - ExpectedYaw));
		TestTrue(FString::Printf(TEXT("Signboard at (%s) faces center (DeltaYaw=%.1f)"), *Loc.ToCompactString(), DeltaYaw), DeltaYaw < 1.0f);
	}

	TestTrue(TEXT("Found at least 8 signboards in arena"), SignboardCount >= 8);
	return true;
}

// ============================================================================
// 测试 8：展区空间布局几何不重叠与隔离校验（重写 P1-53：读取真实生成 Actor 坐标）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZoneCoordinatesSeparationTest,
	"GeneralWorldMap.Level.ZoneCoordinatesSeparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZoneCoordinatesSeparationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelArenaBuilder* Builder = TestWorld.SpawnActor<AGWM_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;

	Builder->BuildShowcaseArena();

	bool bFoundGlobalPlate = false;
	bool bFoundPitBottom = false;
	bool bFoundPitApron = false;
	bool bFoundWalkways = false;

	TArray<AGWM_LevelTeleportPillar*> Pillars;
	TArray<AGWM_LevelSignboard*> Signboards;
	AGWM_LevelRemoteBotPawn* Zone7Bot = nullptr;

	for (AActor* Actor : Builder->SpawnedArenaActors)
	{
		if (!IsValid(Actor)) continue;

		if (Actor->ActorHasTag(FName(TEXT("GlobalBoundsPlate"))))
		{
			bFoundGlobalPlate = true;
			TestEqual(TEXT("GlobalBoundsPlate Location Z is -145"), Actor->GetActorLocation().Z, -145.0);
		}
		else if (Actor->ActorHasTag(FName(TEXT("PitBottom"))))
		{
			bFoundPitBottom = true;
			TestEqual(TEXT("PitBottom Location Z is -410"), Actor->GetActorLocation().Z, -410.0);
		}
		else if (Actor->ActorHasTag(FName(TEXT("PitApron"))))
		{
			bFoundPitApron = true;
			TestEqual(TEXT("PitApron Location Z is -50"), Actor->GetActorLocation().Z, -50.0);
		}
		else if (Actor->ActorHasTag(FName(TEXT("Walkway_N"))))
		{
			bFoundWalkways = true;
			TestEqual(TEXT("Walkway_N Location Z is -52"), Actor->GetActorLocation().Z, -52.0);
		}

		if (AGWM_LevelTeleportPillar* Pillar = Cast<AGWM_LevelTeleportPillar>(Actor)) Pillars.Add(Pillar);
		if (AGWM_LevelSignboard* Signboard = Cast<AGWM_LevelSignboard>(Actor)) Signboards.Add(Signboard);
		if (AGWM_LevelRemoteBotPawn* Bot = Cast<AGWM_LevelRemoteBotPawn>(Actor)) Zone7Bot = Bot;
	}

	TestTrue(TEXT("Found GlobalBoundsPlate"), bFoundGlobalPlate);
	TestTrue(TEXT("Found PitBottom at sunken elevation"), bFoundPitBottom);
	TestTrue(TEXT("Found PitApron connecting apron"), bFoundPitApron);
	TestTrue(TEXT("Found connecting Walkways"), bFoundWalkways);
	if (!TestEqual(TEXT("Spawned 7 teleport pillars"), Pillars.Num(), 7)) return false;
	if (!TestTrue(TEXT("Spawned >= 8 signboards"), Signboards.Num() >= 8)) return false;
	if (!TestNotNull(TEXT("Found real spawned Zone 7 RemoteBotPawn"), Zone7Bot)) return false;

	// 1. 校验每座传送柱的真实落点与全部展区看板不穿模（最小距离 >= 300cm），且附近必有对应展区看板（<= 800cm）
	AGWM_LevelTeleportPillar* Zone7Pillar = nullptr;
	for (AGWM_LevelTeleportPillar* Pillar : Pillars)
	{
		float NearestSignDist = TNumericLimits<float>::Max();
		for (AGWM_LevelSignboard* Signboard : Signboards)
		{
			const float Dist2D = FVector::Dist2D(Pillar->DestinationLocation, Signboard->GetActorLocation());
			NearestSignDist = FMath::Min(NearestSignDist, Dist2D);
		}
		TestTrue(FString::Printf(TEXT("Pillar dest (%s) clears all signboards by >= 300cm (actual=%.1f)"),
			*Pillar->DestinationLocation.ToCompactString(), NearestSignDist), NearestSignDist >= 300.0f);
		TestTrue(FString::Printf(TEXT("Pillar dest (%s) lands in front of zone signboard <= 800cm (actual=%.1f)"),
			*Pillar->DestinationLocation.ToCompactString(), NearestSignDist), NearestSignDist <= 800.0f);

		if (FMath::IsNearlyEqual(FRotator::ClampAxis(Pillar->DestinationYaw), 270.0f, 1.0f))
		{
			Zone7Pillar = Pillar;
		}
	}

	if (!TestNotNull(TEXT("Located real Zone 7 teleport pillar"), Zone7Pillar)) return false;

	// 2. 从真实生成的 Zone 7 看板与 Bot 实例校验距离隔离
	AGWM_LevelSignboard* Zone7Signboard = nullptr;
	for (AGWM_LevelSignboard* Signboard : Signboards)
	{
		if (Signboard->GetActorLocation().Y < -2000.0f)
		{
			Zone7Signboard = Signboard;
			break;
		}
	}
	if (!TestNotNull(TEXT("Located real Zone 7 signboard"), Zone7Signboard)) return false;

	const float RealTeleportToSignboardDist = FVector::Dist2D(Zone7Pillar->DestinationLocation, Zone7Signboard->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Real Zone 7 teleport dest separated from real signboard by >= 350cm (actual=%.1f)"),
		RealTeleportToSignboardDist), RealTeleportToSignboardDist >= 350.0f);

	const float RealTeleportToBotDist = FVector::Dist2D(Zone7Pillar->DestinationLocation, Zone7Bot->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Real Zone 7 teleport dest separated from real bot spawn by >= 2500cm (actual=%.1f)"),
		RealTeleportToBotDist), RealTeleportToBotDist >= 2500.0f);

	return true;
}

// ============================================================================
// 测试 9：5 通道动态 NPC 靶标端到端解析与 HasAll/HasAny 接口语义回归 (P1-43)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelTargetDummyMultiChannelTest,
	"GeneralWorldMap.Level.TargetDummyMultiChannelResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelTargetDummyMultiChannelTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelTargetDummy* Dummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(100.0f, 200.0f, 0.0f));
	if (!TestNotNull(TEXT("Dummy actor spawned"), Dummy)) return false;

	Dummy->TargetTag = GWM_Tags::Map::POI::Dungeon;
	Dummy->NPCTag = GWM_Tags::Map::POI::Dungeon;
	Dummy->Tags.AddUnique(Dummy->TargetTag.GetTagName());

	// Channel 1: IGWM_TrackableTargetInterface
	IGWM_TrackableTargetInterface* TrackableIface = Cast<IGWM_TrackableTargetInterface>(Dummy);
	if (!TestNotNull(TEXT("Channel 1: Implements IGWM_TrackableTargetInterface"), TrackableIface)) return false;

	TestEqual(TEXT("Channel 1: Interface returns target tag"), TrackableIface->GWM_GetTrackableTargetTag_Implementation(), Dummy->TargetTag);
	TestTrue(TEXT("Channel 1: Target initially active"), TrackableIface->GWM_IsTrackableTargetActive_Implementation());

	Dummy->ToggleActive();
	TestFalse(TEXT("Channel 1: Target toggled inactive"), TrackableIface->GWM_IsTrackableTargetActive_Implementation());
	Dummy->ToggleActive();
	TestTrue(TEXT("Channel 1: Target toggled active"), TrackableIface->GWM_IsTrackableTargetActive_Implementation());

	// Channel 2: IGameplayTagAssetInterface (含 P1-43 HasAll / HasAny 语义正反校验)
	TestTrue(TEXT("Channel 2: HasMatchingGameplayTag matches Dungeon"), Dummy->HasMatchingGameplayTag(GWM_Tags::Map::POI::Dungeon.GetTag()));
	FGameplayTagContainer SingleMatchContainer;
	SingleMatchContainer.AddTag(GWM_Tags::Map::POI::Dungeon.GetTag());
	TestTrue(TEXT("Channel 2: HasAllMatchingGameplayTags true for single owned tag"), Dummy->HasAllMatchingGameplayTags(SingleMatchContainer));
	TestTrue(TEXT("Channel 2: HasAnyMatchingGameplayTags true for single owned tag"), Dummy->HasAnyMatchingGameplayTags(SingleMatchContainer));

	FGameplayTagContainer MultiTagContainer;
	MultiTagContainer.AddTag(GWM_Tags::Map::POI::Dungeon.GetTag());
	MultiTagContainer.AddTag(GWM_Tags::Map::POI::Town.GetTag());
	TestFalse(TEXT("Channel 2 (P1-43): HasAllMatchingGameplayTags false when container has unowned tag"), Dummy->HasAllMatchingGameplayTags(MultiTagContainer));
	TestTrue(TEXT("Channel 2 (P1-43): HasAnyMatchingGameplayTags true when container contains owned tag"), Dummy->HasAnyMatchingGameplayTags(MultiTagContainer));

	FGameplayTagContainer ParentTagContainer;
	ParentTagContainer.AddTag(GWM_Tags::Map::POI::Root.GetTag());
	TestTrue(TEXT("Channel 2 (P1-43): HasAnyMatchingGameplayTags matches parent Map.POI"), Dummy->HasAnyMatchingGameplayTags(ParentTagContainer));

	// Channel 3, 4, 5 直接检查
	TestEqual(TEXT("Channel 3: GetNPCTag returns target tag"), Dummy->GetNPCTag(), Dummy->TargetTag);
	TestEqual(TEXT("Channel 4: NPCTag property equals target tag"), Dummy->NPCTag, Dummy->TargetTag);
	TestTrue(TEXT("Channel 5: ActorHasTag matches"), Dummy->ActorHasTag(Dummy->TargetTag.GetTagName()));

	// 通过 UGWM_QuestTrackingSubsystem 端到端 5 通道独立解析
	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem available"), QuestSub)) return false;

	auto ResolveTargetTag = [QuestSub](const FGameplayTag& InTag, FVector& OutLocation) -> bool
	{
		FGWM_TrackableId TrackableId;
		TrackableId.SemanticTag = InTag;
		FGWM_TrackingTarget ResolvedTarget;
		if (QuestSub->GWM_ResolveTrackableTarget_Implementation(TrackableId, ResolvedTarget))
		{
			OutLocation = ResolvedTarget.WorldLocation;
			return true;
		}
		return false;
	};

	FVector FoundLoc = FVector::ZeroVector;

	// 通道 1
	Dummy->SetActorLocation(FVector(100.0f, 200.0f, 10.0f));
	Dummy->TargetTag = GWM_Tags::Map::POI::Town.GetTag();
	Dummy->bEnableInterfaceChannel = true;
	Dummy->bEnableTagAssetChannel = false;
	Dummy->bEnableFunctionChannel = false;
	Dummy->NPCTag = FGameplayTag();
	Dummy->Tags.Empty();
	Dummy->SetTargetActive(true);
	TestTrue(TEXT("Subsystem resolves Channel 1 (Trackable Interface)"), ResolveTargetTag(GWM_Tags::Map::POI::Town.GetTag(), FoundLoc));
	TestEqual(TEXT("Subsystem Channel 1 Location"), FoundLoc, FVector(100.0f, 200.0f, 10.0f));

	Dummy->SetTargetActive(false);
	TestFalse(TEXT("Subsystem rejects inactive Channel 1 target"), ResolveTargetTag(GWM_Tags::Map::POI::Town.GetTag(), FoundLoc));

	// 通道 2
	Dummy->SetActorLocation(FVector(200.0f, 300.0f, 20.0f));
	Dummy->TargetTag = GWM_Tags::Map::POI::Dungeon.GetTag();
	Dummy->bEnableInterfaceChannel = false;
	Dummy->bEnableTagAssetChannel = true;
	Dummy->bEnableFunctionChannel = false;
	Dummy->NPCTag = FGameplayTag();
	Dummy->Tags.Empty();
	Dummy->SetTargetActive(true);
	TestTrue(TEXT("Subsystem resolves Channel 2 (GameplayTagAsset Interface)"), ResolveTargetTag(GWM_Tags::Map::POI::Dungeon.GetTag(), FoundLoc));
	TestEqual(TEXT("Subsystem Channel 2 Location"), FoundLoc, FVector(200.0f, 300.0f, 20.0f));

	// 通道 3
	Dummy->SetActorLocation(FVector(300.0f, 400.0f, 30.0f));
	Dummy->TargetTag = GWM_Tags::Map::POI::Shop.GetTag();
	Dummy->bEnableInterfaceChannel = false;
	Dummy->bEnableTagAssetChannel = false;
	Dummy->bEnableFunctionChannel = true;
	Dummy->NPCTag = FGameplayTag();
	Dummy->Tags.Empty();
	Dummy->SetTargetActive(true);

	UFunction* FuncCheck = Dummy->FindFunction(TEXT("GetNPCTag"));
	if (!TestNotNull(TEXT("FuncCheck exists"), FuncCheck)) return false;
	const FStructProperty* RetProp = CastField<FStructProperty>(FuncCheck->GetReturnProperty());
	if (!TestNotNull(TEXT("FuncCheck RetProp exists"), RetProp)) return false;
	TestEqual(TEXT("FuncCheck NumParms"), static_cast<int32>(FuncCheck->NumParms), 1);
	TestEqual(TEXT("FuncCheck ParmsSize"), static_cast<int32>(FuncCheck->ParmsSize), static_cast<int32>(sizeof(FGameplayTag)));
	TestEqual(TEXT("FuncCheck Struct"), RetProp->Struct.Get(), TBaseStructure<FGameplayTag>::Get());

	TestTrue(TEXT("Subsystem resolves Channel 3 (GetNPCTag Function)"), ResolveTargetTag(GWM_Tags::Map::POI::Shop.GetTag(), FoundLoc));
	TestEqual(TEXT("Subsystem Channel 3 Location"), FoundLoc, FVector(300.0f, 400.0f, 30.0f));

	// 通道 4
	Dummy->SetActorLocation(FVector(400.0f, 500.0f, 40.0f));
	Dummy->TargetTag = GWM_Tags::Map::POI::Chest.GetTag();
	Dummy->bEnableInterfaceChannel = false;
	Dummy->bEnableTagAssetChannel = false;
	Dummy->bEnableFunctionChannel = false;
	Dummy->NPCTag = GWM_Tags::Map::POI::Chest.GetTag();
	Dummy->Tags.Empty();
	Dummy->SetTargetActive(true);
	TestTrue(TEXT("Subsystem resolves Channel 4 (NPCTag Property)"), ResolveTargetTag(GWM_Tags::Map::POI::Chest.GetTag(), FoundLoc));
	TestEqual(TEXT("Subsystem Channel 4 Location"), FoundLoc, FVector(400.0f, 500.0f, 40.0f));

	// 通道 5
	Dummy->SetActorLocation(FVector(500.0f, 600.0f, 50.0f));
	Dummy->TargetTag = GWM_Tags::Map::POI::Merchant.GetTag();
	Dummy->bEnableInterfaceChannel = false;
	Dummy->bEnableTagAssetChannel = false;
	Dummy->bEnableFunctionChannel = false;
	Dummy->NPCTag = FGameplayTag();
	Dummy->Tags.Empty();
	Dummy->Tags.AddUnique(GWM_Tags::Map::POI::Merchant.GetTag().GetTagName());
	Dummy->SetTargetActive(true);
	TestTrue(TEXT("Subsystem resolves Channel 5 (Actor Tags)"), ResolveTargetTag(GWM_Tags::Map::POI::Merchant.GetTag(), FoundLoc));
	TestEqual(TEXT("Subsystem Channel 5 Location"), FoundLoc, FVector(500.0f, 600.0f, 50.0f));

	return true;
}

// ============================================================================
// 测试 10：延时流式地板真实 TimerManager 驱动、句柄取消、Z 窗口复位与权威守卫 (P1-45 / P1-53)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelLatentFloorAutoActivationTest,
	"GeneralWorldMap.Level.LatentFloorAutoActivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelLatentFloorAutoActivationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelLatentFloor* LatentFloor = TestWorld.SpawnActor<AGWM_LevelLatentFloor>(FVector(8000.0f, -8000.0f, 1400.0f));
	if (!TestNotNull(TEXT("LatentFloor"), LatentFloor)) return false;
	if (!TestNotNull(TEXT("FloorMesh exists"), LatentFloor->FloorMesh.Get())) return false;

	// 1. 初始关闭碰撞与手动切换
	LatentFloor->SetFloorActive(false);
	TestFalse(TEXT("LatentFloor initial active is false"), LatentFloor->bFloorCollisionActive);
	TestEqual(TEXT("FloorMesh Collision is NoCollision"), LatentFloor->FloorMesh->GetCollisionEnabled(), ECollisionEnabled::NoCollision);

	// 2. 非权威客户端调用 SetFloorActive / TriggerDelayedStreaming 被拦截 (P1-45)
	LatentFloor->SetRole(ROLE_SimulatedProxy);
	LatentFloor->SetFloorActive(true);
	TestFalse(TEXT("SimulatedProxy SetFloorActive rejected"), LatentFloor->bFloorCollisionActive);
	LatentFloor->TriggerDelayedStreaming(0.05f);
	TestFalse(TEXT("SimulatedProxy TriggerDelayedStreaming does not arm timer"), LatentFloor->DelayedActivationHandle.IsValid());
	LatentFloor->SetRole(ROLE_Authority);

	// 3. 生成悬停角色，触发自动延时流式加载并真实驱动 TimerManager::Tick
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(8000.0f, -8000.0f, 1600.0f));
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Character"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;
	UCharacterMovementComponent* CMC = Char->GetCharacterMovement();
	if (!TestNotNull(TEXT("CharacterMovementComponent"), CMC)) return false;

	PC->Possess(Char);
	CMC->SetMovementMode(MOVE_None);

	LatentFloor->AutoEnableDelay = 0.05f;
	LatentFloor->Tick(0.01f);
	TestTrue(TEXT("Delayed activation timer handle is active"), LatentFloor->DelayedActivationHandle.IsValid());
	TestFalse(TEXT("Floor still inactive before timer elapses"), LatentFloor->bFloorCollisionActive);

	// 真实驱动 World->GetTimerManager().Tick(...) 等待定时器到期自动激活
	TestWorld.AdvanceTimeAndTickTimers(0.10f, 2);
	TestTrue(TEXT("Floor auto-activated via real TimerManager::Tick"), LatentFloor->bFloorCollisionActive);
	TestFalse(TEXT("Delayed activation handle cleared after firing"), LatentFloor->DelayedActivationHandle.IsValid());
	TestEqual(TEXT("FloorMesh Collision becomes QueryAndPhysics"), LatentFloor->FloorMesh->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);

	// 4. 地面低处路过玩家 (DeltaZ = -1400 < -200) 不得阻止高台复位 (P1-45)
	AGWM_LevelCharacter* GroundPasserby = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(8000.0f, -8000.0f, 0.0f));
	if (!TestNotNull(TEXT("GroundPasserby"), GroundPasserby)) return false;
	Char->SetActorLocation(FVector(8000.0f, -5000.0f, 1600.0f)); // Dist2D = 3000 > 1500
	LatentFloor->Tick(0.01f);
	TestFalse(TEXT("Floor resets even with passerby far below on ground (Z-window guard)"), LatentFloor->bFloorCollisionActive);

	// 5. 定时中显式 SetFloorActive(false) 清除句柄后，真实推进 TimerManager 绝不再误激活
	Char->SetActorLocation(FVector(8000.0f, -8000.0f, 1600.0f));
	CMC->SetMovementMode(MOVE_None);
	LatentFloor->Tick(0.01f);
	TestTrue(TEXT("Timer re-armed for cancellation test"), LatentFloor->DelayedActivationHandle.IsValid());

	LatentFloor->SetFloorActive(false);
	TestFalse(TEXT("Handle invalidated by SetFloorActive(false)"), LatentFloor->DelayedActivationHandle.IsValid());

	TestWorld.AdvanceTimeAndTickTimers(0.20f, 3);
	TestFalse(TEXT("Cleared timer did NOT fire after TimerManager ticks"), LatentFloor->bFloorCollisionActive);

	return true;
}

// ============================================================================
// 测试 11：动态巡逻商人往返匀速乒乓、实例唯一 GUID 与 DeltaTime 鲁棒性测试 (Zone 1)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone1_PatrolMerchantPingPongTest,
	"GeneralWorldMap.Level.Zone1_PatrolMerchantPingPong",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone1_PatrolMerchantPingPongTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelPatrolMerchant* Merchant = TestWorld.SpawnActor<AGWM_LevelPatrolMerchant>(FVector(6000.0f, -1500.0f, 0.0f));
	AGWM_LevelPatrolMerchant* Merchant2 = TestWorld.SpawnActor<AGWM_LevelPatrolMerchant>(FVector(6500.0f, -1500.0f, 0.0f));
	if (!TestNotNull(TEXT("Merchant actor spawned"), Merchant) || !TestNotNull(TEXT("Merchant2 actor spawned"), Merchant2)) return false;

	Merchant->DispatchBeginPlay();
	Merchant2->DispatchBeginPlay();

	if (!TestNotNull(TEXT("Merchant POIComponent exists"), Merchant->POIComponent.Get())) return false;
	if (!TestNotNull(TEXT("Merchant2 POIComponent exists"), Merchant2->POIComponent.Get())) return false;

	// P2-41: 两个巡逻商人实例必须拥有各自唯一 GUID（无硬编码单实例冲突）
	TestTrue(TEXT("Merchant 1 has valid StablePOIId"), Merchant->POIComponent->GetStablePOIId().IsValid());
	TestTrue(TEXT("Merchant 2 has valid StablePOIId"), Merchant2->POIComponent->GetStablePOIId().IsValid());
	TestNotEqual(TEXT("Two PatrolMerchants have distinct StablePOIIds"),
		Merchant->POIComponent->GetStablePOIId(), Merchant2->POIComponent->GetStablePOIId());

	// 1. 两点匀速往返测试
	const FVector W0(6000.0f, -1500.0f, 0.0f);
	const FVector W1(6000.0f, 1500.0f, 0.0f);
	Merchant->SetWaypoints({ W0, W1 });
	Merchant->MoveSpeed = 400.0f;

	Merchant->Tick(0.0f);
	TestEqual(TEXT("Zero DeltaTime causes no drift"), Merchant->GetActorLocation(), W0);

	Merchant->Tick(1.0f);
	TestTrue(TEXT("Step 1.0s moves 400cm towards W1"), Merchant->GetActorLocation().Equals(FVector(6000.0f, -1100.0f, 0.0f), 1.0f));

	Merchant->Tick(2.75f);
	TestTrue(TEXT("Midpoint reached at 3.75s (Y=0)"), Merchant->GetActorLocation().Equals(FVector(6000.0f, 0.0f, 0.0f), 1.0f));

	Merchant->Tick(3.75f);
	TestTrue(TEXT("Reached end W1 (Y=1500)"), Merchant->GetActorLocation().Equals(W1, 1.0f));

	Merchant->Tick(3.75f);
	TestTrue(TEXT("Reversed back to midpoint (Y=0)"), Merchant->GetActorLocation().Equals(FVector(6000.0f, 0.0f, 0.0f), 1.0f));

	Merchant->Tick(3.75f);
	TestTrue(TEXT("Returned to start W0 (Y=-1500)"), Merchant->GetActorLocation().Equals(W0, 1.0f));

	// 2. 三点多段乒乓测试
	Merchant->SetWaypoints({ FVector(0.0f, 0.0f, 0.0f), FVector(1000.0f, 0.0f, 0.0f), FVector(2000.0f, 0.0f, 0.0f) });
	Merchant->MoveSpeed = 1000.0f;
	Merchant->Tick(1.0f);
	TestEqual(TEXT("3-point PingPong: Reached Waypoint 1"), Merchant->GetActorLocation(), FVector(1000.0f, 0.0f, 0.0f));
	Merchant->Tick(1.0f);
	TestEqual(TEXT("3-point PingPong: Reached Waypoint 2"), Merchant->GetActorLocation(), FVector(2000.0f, 0.0f, 0.0f));
	Merchant->Tick(1.0f);
	TestEqual(TEXT("3-point PingPong: Reversed to Waypoint 1"), Merchant->GetActorLocation(), FVector(1000.0f, 0.0f, 0.0f));

	TestEqual(TEXT("POIComponent location matches Merchant location"), Merchant->POIComponent->GetWorldLocation(), Merchant->GetActorLocation());
	return true;
}

// ============================================================================
// 测试 12：7 座传送门柱批量执行、原点落点支持与非玩家 Overlap 过滤 (Zone 0 / P1-41)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone0_TeleportPillarsBatchTest,
	"GeneralWorldMap.Level.Zone0_TeleportPillarsBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone0_TeleportPillarsBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelCharacter* TestChar = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("TestChar"), TestChar) || !TestNotNull(TEXT("PC"), PC)) return false;
	PC->Possess(TestChar);

	struct FPillarConfig
	{
		FVector PillarLoc;
		FVector DestLoc;
		float DestYaw;
		const TCHAR* ZoneName;
	};

	const FPillarConfig Pillars[7] = {
		{ FVector(1200.0f, 0.0f, 0.0f),    FVector(3120.0f, -310.0f, 120.0f),  0.0f,   TEXT("Zone 1 Elevation") },
		{ FVector(848.5f, 848.5f, 0.0f),   FVector(5150.0f, 5150.0f, 120.0f),  45.0f,  TEXT("Zone 2 Clustering") },
		{ FVector(0.0f, 1200.0f, 0.0f),    FVector(0.0f, 3880.0f, 120.0f),     90.0f,  TEXT("Zone 3 FogOfWar") },
		{ FVector(-848.5f, 848.5f, 0.0f),  FVector(-5300.0f, 5300.0f, 120.0f), 135.0f, TEXT("Zone 4 Quest") },
		{ FVector(-1200.0f, 0.0f, 0.0f),   FVector(-3680.0f, 0.0f, 120.0f),    180.0f, TEXT("Zone 5 Tracking") },
		{ FVector(848.5f, -848.5f, 0.0f),  FVector(4400.0f, -4400.0f, 120.0f), 315.0f, TEXT("Zone 6 FastTravel") },
		{ FVector(0.0f, -1200.0f, 0.0f),   FVector(0.0f, -2880.0f, 120.0f),    270.0f, TEXT("Zone 7 Multiplayer") }
	};

	for (int32 i = 0; i < 7; ++i)
	{
		const FPillarConfig& Config = Pillars[i];
		AGWM_LevelTeleportPillar* Pillar = TestWorld.SpawnActor<AGWM_LevelTeleportPillar>(Config.PillarLoc, FRotator(0.0f, Config.DestYaw, 0.0f));
		if (!TestNotNull(FString::Printf(TEXT("Pillar %d spawned (%s)"), i, Config.ZoneName), Pillar)) return false;

		Pillar->SetupPillar(Config.DestLoc, Config.DestYaw, FText::FromString(Config.ZoneName));
		TestChar->SetActorLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		PC->SetControlRotation(FRotator::ZeroRotator);

		Pillar->PerformTeleport(TestChar);

		TestTrue(FString::Printf(TEXT("Pillar %d Location Teleported (%s)"), i, Config.ZoneName),
			TestChar->GetActorLocation().Equals(Config.DestLoc, 1.0f));
		TestTrue(FString::Printf(TEXT("Pillar %d Actor Rotation Yaw (%s)"), i, Config.ZoneName),
			FMath::IsNearlyEqual(FRotator::ClampAxis(TestChar->GetActorRotation().Yaw), FRotator::ClampAxis(Config.DestYaw), 0.1f));
		TestTrue(FString::Printf(TEXT("Pillar %d Control Rotation Yaw (%s)"), i, Config.ZoneName),
			FMath::IsNearlyEqual(FRotator::ClampAxis(PC->GetControlRotation().Yaw), FRotator::ClampAxis(Config.DestYaw), 0.1f));
	}

	// P1-41: SetupPillar 支持合法原点 (0,0,0) 传送且 Overlap 过滤非玩家 Pawn
	AGWM_LevelTeleportPillar* OriginPillar = TestWorld.SpawnActor<AGWM_LevelTeleportPillar>(FVector(500.0f, 500.0f, 0.0f));
	if (!TestNotNull(TEXT("OriginPillar"), OriginPillar)) return false;
	OriginPillar->SetupPillar(FVector::ZeroVector, 0.0f, FText::FromString(TEXT("Origin")));
	TestChar->SetActorLocation(FVector(500.0f, 500.0f, 100.0f));
	OriginPillar->PerformTeleport(TestChar);
	TestTrue(TEXT("Pillar with SetupPillar(0,0,0) teleports to world origin"), TestChar->GetActorLocation().Equals(FVector::ZeroVector, 1.0f));

	APawn* NonPlayerPawn = TestWorld.SpawnActor<APawn>(FVector(500.0f, 500.0f, 0.0f));
	if (!TestNotNull(TEXT("NonPlayerPawn"), NonPlayerPawn)) return false;
	USceneComponent* NonPlayerRoot = NewObject<USceneComponent>(NonPlayerPawn);
	if (!TestNotNull(TEXT("NonPlayerRoot"), NonPlayerRoot)) return false;
	NonPlayerPawn->SetRootComponent(NonPlayerRoot);
	NonPlayerRoot->RegisterComponent();
	NonPlayerPawn->SetActorLocation(FVector(500.0f, 500.0f, 0.0f));
	OriginPillar->HandleTriggerOverlap(nullptr, NonPlayerPawn, nullptr, 0, false, FHitResult());
	TestTrue(TEXT("Non-player pawn overlap ignored by TeleportPillar"),
		NonPlayerPawn->GetActorLocation().Equals(FVector(500.0f, 500.0f, 0.0f), 1.0f));

	return true;
}

// ============================================================================
// 测试 13：区域解锁触发盒配置、非玩家 AI 过滤与迷雾显隐（无 UB Accessor，含 Box 早退校验）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone3_RegionUnlockAndAIFilterTest,
	"GeneralWorldMap.Level.Zone3_RegionUnlockAndAIFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone3_RegionUnlockAndAIFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld(/*bCreateWorldContext*/ true);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* Subsystem = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	const FGameplayTag SnowMountainTag = GWM_Tags::Map::Region::SnowMountain.GetTag();

	AGWM_LevelRegionUnlockVolume* Volume = TestWorld.SpawnActor<AGWM_LevelRegionUnlockVolume>(FVector(0.0f, 4500.0f, 100.0f));
	if (!TestNotNull(TEXT("UnlockVolume"), Volume)) return false;

	Volume->SetupRegionConfig(SnowMountainTag, true, true);
	Volume->SetVolumeExtent(FVector(400.0f, 400.0f, 200.0f));
	Volume->SetBorderColor(FLinearColor(0.2f, 0.7f, 1.0f, 1.0f));

	TestTrue(TEXT("Volume replicates"), Volume->GetIsReplicated());
	UBoxComponent* Box = Cast<UBoxComponent>(Volume->GetCollisionComponent());
	if (!TestNotNull(TEXT("Volume Collision BoxComponent exists"), Box)) return false;
	TestEqual(TEXT("BoxExtent matches configured extent"), Box->GetUnscaledBoxExtent(), FVector(400.0f, 400.0f, 200.0f));

	TestFalse(TEXT("Initial: SnowMountain is locked"), Subsystem->IsRegionUnlocked(SnowMountainTag));

	// 非玩家 AI Pawn 触发重叠（合法上转型至 AActor* 调用 public virtual NotifyActorBeginOverlap，零 UB）
	APawn* AIPawn = TestWorld.SpawnActor<APawn>(FVector(0.0f, 4500.0f, 100.0f));
	if (!TestNotNull(TEXT("AIPawn spawned"), AIPawn)) return false;
	TestFalse(TEXT("AIPawn is NOT player controlled"), AIPawn->IsPlayerControlled());

	static_cast<AActor*>(Volume)->NotifyActorBeginOverlap(AIPawn);

	TestFalse(TEXT("AI overlap does NOT unlock region"), Subsystem->IsRegionUnlocked(SnowMountainTag));
	TestTrue(TEXT("Volume collision remains active after AI overlap"), Volume->GetActorEnableCollision());

	// 迷雾锁定状态下的 POI 显隐对照
	AGWM_LevelPOIActor* HiddenPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(FVector(1500.0f, 7500.0f, 0.0f));
	AGWM_LevelPOIActor* RevealedPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(FVector(2000.0f, 7500.0f, 0.0f));
	if (!TestNotNull(TEXT("HiddenPOI"), HiddenPOI) || !TestNotNull(TEXT("RevealedPOI"), RevealedPOI)) return false;

	HiddenPOI->SetupPOI(GWM_Tags::Map::POI::Chest, FText::FromString(TEXT("迷雾隐藏宝箱")), SnowMountainTag, 0, true, false);
	RevealedPOI->SetupPOI(GWM_Tags::Map::POI::Town, FText::FromString(TEXT("迷雾常显主城")), SnowMountainTag, 0, true, true);

	TestTrue(TEXT("Fog Locked: Revealed POI is visible"), UGWM_VisibilityQuery::IsPOIVisible(RevealedPOI->POIComponent, Subsystem));
	TestFalse(TEXT("Fog Locked: Hidden POI is NOT visible"), UGWM_VisibilityQuery::IsPOIVisible(HiddenPOI->POIComponent, Subsystem));

	// 玩家角色触发解锁
	ACharacter* PlayerChar = TestWorld.SpawnActor<ACharacter>(FVector(0.0f, 4500.0f, 100.0f));
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	APlayerState* PS = TestWorld.SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerChar"), PlayerChar) || !TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PS"), PS)) return false;

	PC->SetPlayerState(PS);
	PS->SetOwner(PC);
	PC->Possess(PlayerChar);
	TestTrue(TEXT("PlayerChar is player controlled"), PlayerChar->IsPlayerControlled());

	static_cast<AActor*>(Volume)->NotifyActorBeginOverlap(PlayerChar);

	TestTrue(TEXT("Player overlap successfully unlocks SnowMountain"), Subsystem->IsRegionUnlocked(SnowMountainTag));
	TestFalse(TEXT("Volume collision disabled after player unlock"), Volume->GetActorEnableCollision());
	TestTrue(TEXT("Fog Unlocked: Revealed POI remains visible"), UGWM_VisibilityQuery::IsPOIVisible(RevealedPOI->POIComponent, Subsystem));
	TestTrue(TEXT("Fog Unlocked: Hidden POI is now revealed"), UGWM_VisibilityQuery::IsPOIVisible(HiddenPOI->POIComponent, Subsystem));

	return true;
}

// ============================================================================
// 测试 14：AGWM_LevelRemoteBotPawn 8 字巡航、bIsSimulatedBotProxy 标识与客户端权限隔离 (P1-42 / P2-01)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelRemoteBotNetworkReplicationTest,
	"GeneralWorldMap.Level.RemoteBotNetworkReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelRemoteBotNetworkReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	// 1. 服务端权威实例验证
	AGWM_LevelRemoteBotPawn* ServerBot = TestWorld.SpawnActor<AGWM_LevelRemoteBotPawn>(FVector(0.0f, -6500.0f, 100.0f));
	if (!TestNotNull(TEXT("ServerBot spawned"), ServerBot)) return false;

	TestTrue(TEXT("ServerBot has authority"), ServerBot->HasAuthority());
	TestTrue(TEXT("ServerBot bAlwaysRelevant"), ServerBot->bAlwaysRelevant);
	TestTrue(TEXT("ServerBot bReplicates"), ServerBot->GetIsReplicated());
	TestTrue(TEXT("ServerBot replicates movement"), ServerBot->IsReplicatingMovement());

	// 构造期即声明为模拟 Bot 代理（先于 BeginPlay）
	if (!TestNotNull(TEXT("ServerBot PlayerProxy exists"), ServerBot->PlayerProxyComponent.Get())) return false;
	TestTrue(TEXT("Bot Proxy bIsSimulatedBotProxy is true in constructor"), ServerBot->PlayerProxyComponent->bIsSimulatedBotProxy);
	TestTrue(TEXT("Bot Proxy IsBotProxy() returns true"), ServerBot->PlayerProxyComponent->IsBotProxy());
	TestEqual(TEXT("Bot Proxy POIType is OtherPlayer"), ServerBot->PlayerProxyComponent->POIType, GWM_Tags::Map::POI::OtherPlayer.GetTag());

	ServerBot->DispatchBeginPlay();
	const FName BotResolvedId = ServerBot->PlayerProxyComponent->GetResolvedPlayerPersistentId();
	TestFalse(TEXT("Bot resolved PersistentId is non-None"), BotResolvedId.IsNone());
	TestEqual(TEXT("ServerBot CustomMarkers count is 2"), ServerBot->PlayerProxyComponent->CustomMarkers.Num(), 2);
	if (ServerBot->PlayerProxyComponent->CustomMarkers.Num() >= 2)
	{
		TestEqual(TEXT("ServerBot Marker 0 ID"), ServerBot->PlayerProxyComponent->CustomMarkers[0].MarkerID, FGuid(0xBEA70001, 0, 0, 1));
		TestEqual(TEXT("ServerBot Marker 1 ID"), ServerBot->PlayerProxyComponent->CustomMarkers[1].MarkerID, FGuid(0xBEA70002, 0, 0, 2));
		TestEqual(TEXT("Marker 0 OwnerPersistentId matches Bot resolved ID"),
			ServerBot->PlayerProxyComponent->CustomMarkers[0].OwnerPersistentId, BotResolvedId);
	}

	const FVector ServerInitialLoc = ServerBot->GetActorLocation();
	ServerBot->Tick(1.0f);
	const FVector ServerMovedLoc = ServerBot->GetActorLocation();
	TestTrue(TEXT("ServerBot moved under authority"), !ServerMovedLoc.Equals(ServerInitialLoc, 1.0f));

	ServerBot->PlayerProxyComponent->TickComponent(1.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("PlayerProxy TargetLocation sampled by authority TickComponent"),
		static_cast<FVector>(ServerBot->PlayerProxyComponent->TargetLocation), ServerMovedLoc);

	// 2. 客户端模拟代理实例验证 (ROLE_SimulatedProxy)
	AGWM_LevelRemoteBotPawn* ClientBot = TestWorld.SpawnActor<AGWM_LevelRemoteBotPawn>(FVector(0.0f, -6500.0f, 100.0f));
	if (!TestNotNull(TEXT("ClientBot spawned"), ClientBot)) return false;

	ClientBot->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("ClientBot does not have authority"), ClientBot->HasAuthority());
	if (!TestNotNull(TEXT("ClientBot PlayerProxy exists"), ClientBot->PlayerProxyComponent.Get())) return false;
	ClientBot->PlayerProxyComponent->CustomMarkers.Reset();

	ClientBot->DispatchBeginPlay();
	TestEqual(TEXT("ClientBot does not populate CustomMarkers on client BeginPlay"), ClientBot->PlayerProxyComponent->CustomMarkers.Num(), 0);

	const FVector ClientInitialLoc = ClientBot->GetActorLocation();
	ClientBot->Tick(1.0f);
	TestEqual(TEXT("ClientBot does not move in Tick without net transform"), ClientBot->GetActorLocation(), ClientInitialLoc);

	return true;
}

// ============================================================================
// 测试 15：展区 Actor 网络复制属性与单结构体 COND_InitialOnly 校验 (P1-38)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelActorReplicationSetupTest,
	"GeneralWorldMap.Level.ActorReplicationSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelActorReplicationSetupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	auto VerifyReplicatedStructProp = [this](const AActor* Actor, const TCHAR* PropName, ELifetimeCondition ExpectedCondition)
	{
		if (!Actor) return;
		UClass* ActorClass = Actor->GetClass();
		if (!ActorClass) return;
		ActorClass->SetUpRuntimeReplicationData();

		const FProperty* Prop = ActorClass->FindPropertyByName(FName(PropName));
		if (!TestNotNull(FString::Printf(TEXT("%s::%s exists"), *ActorClass->GetName(), PropName), Prop)) return;
		TestTrue(FString::Printf(TEXT("%s::%s has CPF_Net"), *ActorClass->GetName(), PropName), (Prop->PropertyFlags & CPF_Net) != 0);

		TArray<FLifetimeProperty> LifetimeProps;
		Actor->GetLifetimeReplicatedProps(LifetimeProps);
		const FLifetimeProperty* FoundLifetime = LifetimeProps.FindByPredicate([Prop](const FLifetimeProperty& Entry)
		{
			return Entry.RepIndex == Prop->RepIndex;
		});
		if (TestNotNull(FString::Printf(TEXT("%s::%s registered in LifetimeReplicatedProps"), *ActorClass->GetName(), PropName), FoundLifetime))
		{
			TestEqual(FString::Printf(TEXT("%s::%s lifetime condition matches"), *ActorClass->GetName(), PropName),
				static_cast<int32>(FoundLifetime->Condition), static_cast<int32>(ExpectedCondition));
		}
	};

	AGWM_LevelInteractPedestal* Pedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>();
	if (!TestNotNull(TEXT("Pedestal"), Pedestal)) return false;
	TestTrue(TEXT("Pedestal bReplicates"), Pedestal->GetIsReplicated());
	TestTrue(TEXT("Pedestal bAlwaysRelevant"), Pedestal->bAlwaysRelevant);
	VerifyReplicatedStructProp(Pedestal, TEXT("RepSetup"), COND_InitialOnly);
	VerifyReplicatedStructProp(Pedestal, TEXT("bLateBossQuestActive"), COND_None);

	AGWM_LevelTeleportPillar* Pillar = TestWorld.SpawnActor<AGWM_LevelTeleportPillar>();
	if (!TestNotNull(TEXT("Pillar"), Pillar)) return false;
	TestTrue(TEXT("Pillar bReplicates"), Pillar->GetIsReplicated());
	TestTrue(TEXT("Pillar bAlwaysRelevant"), Pillar->bAlwaysRelevant);
	VerifyReplicatedStructProp(Pillar, TEXT("RepSetup"), COND_InitialOnly);

	AGWM_LevelPatrolMerchant* Merchant = TestWorld.SpawnActor<AGWM_LevelPatrolMerchant>();
	if (!TestNotNull(TEXT("Merchant"), Merchant)) return false;
	TestTrue(TEXT("Merchant bReplicates"), Merchant->GetIsReplicated());
	TestTrue(TEXT("Merchant bAlwaysRelevant"), Merchant->bAlwaysRelevant);
	TestTrue(TEXT("Merchant replicates movement"), Merchant->IsReplicatingMovement());

	AGWM_LevelTargetDummy* Dummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>();
	if (!TestNotNull(TEXT("Dummy"), Dummy)) return false;
	TestTrue(TEXT("Dummy bReplicates"), Dummy->GetIsReplicated());
	TestTrue(TEXT("Dummy bAlwaysRelevant"), Dummy->bAlwaysRelevant);
	VerifyReplicatedStructProp(Dummy, TEXT("RepConfig"), COND_InitialOnly);
	VerifyReplicatedStructProp(Dummy, TEXT("bTargetActive"), COND_None);

	AGWM_LevelLatentFloor* LatentFloor = TestWorld.SpawnActor<AGWM_LevelLatentFloor>();
	if (!TestNotNull(TEXT("LatentFloor"), LatentFloor)) return false;
	TestTrue(TEXT("LatentFloor bReplicates"), LatentFloor->GetIsReplicated());
	TestTrue(TEXT("LatentFloor bAlwaysRelevant"), LatentFloor->bAlwaysRelevant);
	VerifyReplicatedStructProp(LatentFloor, TEXT("bFloorCollisionActive"), COND_None);

	AGWM_LevelPOIActor* POIActor = TestWorld.SpawnActor<AGWM_LevelPOIActor>();
	if (!TestNotNull(TEXT("POIActor"), POIActor)) return false;
	TestTrue(TEXT("POIActor bReplicates"), POIActor->GetIsReplicated());
	TestTrue(TEXT("POIActor bAlwaysRelevant"), POIActor->bAlwaysRelevant);
	VerifyReplicatedStructProp(POIActor, TEXT("RepSetup"), COND_InitialOnly);

	AGWM_LevelSignboard* Signboard = TestWorld.SpawnActor<AGWM_LevelSignboard>();
	if (!TestNotNull(TEXT("Signboard"), Signboard)) return false;
	TestTrue(TEXT("Signboard bReplicates"), Signboard->GetIsReplicated());
	TestTrue(TEXT("Signboard bAlwaysRelevant"), Signboard->bAlwaysRelevant);
	VerifyReplicatedStructProp(Signboard, TEXT("RepSetup"), COND_InitialOnly);

	AGWM_LevelBlockActor* BlockActor = TestWorld.SpawnActor<AGWM_LevelBlockActor>();
	if (!TestNotNull(TEXT("BlockActor"), BlockActor)) return false;
	TestTrue(TEXT("BlockActor bReplicates"), BlockActor->GetIsReplicated());
	TestTrue(TEXT("BlockActor bAlwaysRelevant"), BlockActor->bAlwaysRelevant);
	VerifyReplicatedStructProp(BlockActor, TEXT("RepSetup"), COND_InitialOnly);

	AGWM_LevelRemoteBotPawn* BotPawn = TestWorld.SpawnActor<AGWM_LevelRemoteBotPawn>();
	if (!TestNotNull(TEXT("BotPawn"), BotPawn)) return false;
	TestTrue(TEXT("BotPawn bReplicates"), BotPawn->GetIsReplicated());
	TestTrue(TEXT("BotPawn bAlwaysRelevant"), BotPawn->bAlwaysRelevant);
	TestTrue(TEXT("BotPawn replicates movement"), BotPawn->IsReplicatingMovement());
	VerifyReplicatedStructProp(BotPawn, TEXT("RepVisuals"), COND_None);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
