// Copyright @Xilan. Showcase Level & QA Testbed Framework, Gameplay & RPC Security Automation Tests.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GWM_LevelTestFixture.h"
#include "Framework/GWM_LevelGameMode.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "Actors/GWM_LevelArenaBuilder.h"
#include "Actors/GWM_LevelTestActors.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Types/GWM_Tags.h"
#include "Types/GWM_TrackingData.h"
#include "Utils/GWM_LevelTags.h"
#include "Utils/GWM_LevelFontUtils.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Font.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/ReplicatedState.h"
#include "Engine/SkyLight.h"
#include "Engine/Texture2D.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerState.h"
#include "EngineUtils.h"
#include <limits>

// ============================================================================
// 测试 1：AGWM_LevelCharacter 移动速度、倍率、无硬编码 ShowcasePlayer 与控权切换回归
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelCharacterLocomotionTest,
	"GeneralWorldMap.Level.CharacterLocomotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelCharacterLocomotionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelCharacter* TestChar = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	if (!TestNotNull(TEXT("TestChar spawned"), TestChar)) return false;

	UCharacterMovementComponent* MoveComp = TestChar->GetCharacterMovement();
	if (!TestNotNull(TEXT("CharacterMovementComponent exists"), MoveComp)) return false;

	// P0-01: 构造与 BeginPlay 绝不可硬编码共享 "ShowcasePlayer"
	UGWM_MapPlayerProxyComponent* Proxy = TestChar->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("PlayerProxyComponent exists"), Proxy)) return false;
	TestNotEqual(TEXT("PersistentPlayerId is NOT hardcoded ShowcasePlayer"), Proxy->PersistentPlayerId, FName(TEXT("ShowcasePlayer")));

	// 1. 默认速度校验
	TestEqual(TEXT("Initial MaxWalkSpeed is 1200"), MoveComp->MaxWalkSpeed, 1200.0f);
	TestEqual(TEXT("MovementSpeedMultiplier is 1.0"), TestChar->GetMovementSpeedMultiplier(), 1.0f);
	TestEqual(TEXT("GetEffectiveNormalWalkSpeed is 1200"), TestChar->GetEffectiveNormalWalkSpeed(), 1200.0f);
	TestEqual(TEXT("GetEffectiveSprintWalkSpeed is 2800"), TestChar->GetEffectiveSprintWalkSpeed(), 2800.0f);

	// 2. 冲刺切换
	TestChar->StartSprint();
	TestEqual(TEXT("After StartSprint, MaxWalkSpeed is 2800"), MoveComp->MaxWalkSpeed, 2800.0f);

	TestChar->StopSprint();
	TestEqual(TEXT("After StopSprint, MaxWalkSpeed is 1200"), MoveComp->MaxWalkSpeed, 1200.0f);

	// 3. 动态倍率调节
	TestChar->SetMovementSpeedMultiplier(2.0f);
	TestEqual(TEXT("Multiplier set to 2.0"), TestChar->GetMovementSpeedMultiplier(), 2.0f);
	TestEqual(TEXT("Effective normal speed scaled to 2400"), TestChar->GetEffectiveNormalWalkSpeed(), 2400.0f);
	TestEqual(TEXT("Effective sprint speed scaled to 5600"), TestChar->GetEffectiveSprintWalkSpeed(), 5600.0f);
	TestEqual(TEXT("MaxWalkSpeed immediately updated to 2400"), MoveComp->MaxWalkSpeed, 2400.0f);

	TestChar->StartSprint();
	TestEqual(TEXT("Sprint speed scaled to 5600"), MoveComp->MaxWalkSpeed, 5600.0f);
	TestChar->StopSprint();
	TestEqual(TEXT("Normal speed restored to 2400"), MoveComp->MaxWalkSpeed, 2400.0f);

	// 4. 上下边界限制 [0.1f, 10.0f] 与 NaN 防护
	TestChar->SetMovementSpeedMultiplier(0.01f);
	TestEqual(TEXT("Multiplier clamped to min 0.1"), TestChar->GetMovementSpeedMultiplier(), 0.1f);
	TestChar->SetMovementSpeedMultiplier(25.0f);
	TestEqual(TEXT("Multiplier clamped to max 10.0"), TestChar->GetMovementSpeedMultiplier(), 10.0f);
	TestChar->SetMovementSpeedMultiplier(std::numeric_limits<float>::quiet_NaN());
	TestEqual(TEXT("NaN multiplier rejected without modifying value"), TestChar->GetMovementSpeedMultiplier(), 10.0f);

	// 5. 服务端权威 RPC
	TestChar->Server_SetMaxWalkSpeed_Implementation(3500.0f);
	TestEqual(TEXT("Server_SetMaxWalkSpeed_Implementation updates MaxWalkSpeed"), MoveComp->MaxWalkSpeed, 3500.0f);

	return true;
}

// ============================================================================
// 测试 2：AGWM_LevelCharacter 按 PC 注入轴映射且零全局 EngineDefinedAxisMappings 污染 (P2-41)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelCharacterInputMappingTest,
	"GeneralWorldMap.Level.CharacterInputMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelCharacterInputMappingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelCharacter* TestChar = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("TestChar spawned"), TestChar) || !TestNotNull(TEXT("PC spawned"), PC)) return false;

	PC->PlayerInput = NewObject<UPlayerInput>(PC);
	if (!TestNotNull(TEXT("PlayerInput created"), PC->PlayerInput.Get())) return false;
	PC->Possess(TestChar);

	const int32 EngineMappingCountBefore = UPlayerInput::GetEngineDefinedAxisMappings().Num();

	UInputComponent* InputComp = NewObject<UInputComponent>(TestChar, TEXT("TestInputComponent"));
	if (!TestNotNull(TEXT("InputComponent created"), InputComp)) return false;

	TestChar->SetupPlayerInputComponent(InputComp);

	// P2-41: 严禁污染进程级 UPlayerInput::EngineDefinedAxisMappings
	TestEqual(TEXT("EngineDefinedAxisMappings count unchanged (zero global pollution)"),
		UPlayerInput::GetEngineDefinedAxisMappings().Num(), EngineMappingCountBefore);

	auto HasAxisMappingInPCOrEngine = [PC](const FName AxisName, const FKey& Key, float ExpectedScale) -> bool
	{
		auto Predicate = [&](const FInputAxisKeyMapping& M)
		{
			return M.AxisName == AxisName && M.Key == Key && FMath::IsNearlyEqual(M.Scale, ExpectedScale);
		};
		return PC->PlayerInput->AxisMappings.ContainsByPredicate(Predicate)
			|| UPlayerInput::GetEngineDefinedAxisMappings().ContainsByPredicate(Predicate);
	};

	TestTrue(TEXT("PC PlayerInput has MoveForward W (+1)"), HasAxisMappingInPCOrEngine(TEXT("MoveForward"), EKeys::W, 1.0f));
	TestTrue(TEXT("PC PlayerInput has MoveForward S (-1)"), HasAxisMappingInPCOrEngine(TEXT("MoveForward"), EKeys::S, -1.0f));
	TestTrue(TEXT("PC PlayerInput has MoveRight A (-1)"), HasAxisMappingInPCOrEngine(TEXT("MoveRight"), EKeys::A, -1.0f));
	TestTrue(TEXT("PC PlayerInput has MoveRight D (+1)"), HasAxisMappingInPCOrEngine(TEXT("MoveRight"), EKeys::D, 1.0f));
	TestEqual(TEXT("InputComponent has 4 axis bindings (MoveForward, MoveRight, Turn, LookUp)"), InputComp->AxisBindings.Num(), 4);

	return true;
}

// ============================================================================
// 测试 3：联机客户端 MapDataAsset 静态兜底与程序化切片初始化 (P1-46 / P1-53 / P1-55)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelClientMapDataAssetFallbackTest,
	"GeneralWorldMap.Level.ClientMapDataAssetFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelClientMapDataAssetFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	MapSub->SetMapDataAsset(nullptr);
	TestNull(TEXT("Initially MapDataAsset is null"), MapSub->GetMapDataAsset());

	// 1. 生成并注入
	UGWM_MapDataAsset* Asset1 = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
	if (!TestNotNull(TEXT("EnsureRuntimeMapDataAsset created asset"), Asset1)) return false;
	TestEqual(TEXT("MapSub now holds created asset"), MapSub->GetMapDataAsset(), Asset1);
	TestEqual(TEXT("Runtime asset Outer is MapSub (world-scoped, no GI leak)"), Asset1->GetOuter(), static_cast<UObject*>(MapSub));

	// 2. 验证 4 张切片贴图与区域本地化映射表
	TestEqual(TEXT("Asset has 4 map tiles"), Asset1->MapTiles.Num(), 4);
	for (int32 i = 0; i < Asset1->MapTiles.Num(); ++i)
	{
		TestNotNull(FString::Printf(TEXT("Tile %d has valid texture"), i), Asset1->MapTiles[i].TileTexture.Get());
	}
	TestFalse(TEXT("RegionDisplayNames contains SnowMountain"), Asset1->GetRegionDisplayName(GWM_Tags::Map::Region::SnowMountain.GetTag()).IsEmpty());
	TestFalse(TEXT("RegionDisplayNames contains Ruins"), Asset1->GetRegionDisplayName(GWM_Tags::Map::Region::Ruins.GetTag()).IsEmpty());

	// 3. 验证全局笔刷资源
	TestNotNull(TEXT("PlayerArrowBrush has resource"), Asset1->PlayerArrowBrush.GetResourceObject());
	TestNotNull(TEXT("ClusterPOIBrush has resource"), Asset1->ClusterPOIBrush.GetResourceObject());
	TestNotNull(TEXT("DefaultPOIBrush has resource"), Asset1->DefaultPOIBrush.GetResourceObject());

	// 4. 幂等性与 GWM_LevelTags::Map::World::ShowcaseArena 校验
	UGWM_MapDataAsset* Asset2 = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
	TestEqual(TEXT("Idempotent check returns same asset pointer"), Asset1, Asset2);
	TestEqual(TEXT("Asset MapId is ShowcaseArena"), Asset1->MapId, GWM_LevelTags::Map::World::ShowcaseArena.GetTag());

	// 5. 替换非 Showcase 默认资产校验（使用已注册原生 Tag GWM_Tags::Map::World::DefaultFallback）
	UGWM_MapDataAsset* DummyDefaultAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DummyDefaultAsset"), DummyDefaultAsset)) return false;
	const FGameplayTag DefaultFallbackTag = GWM_Tags::Map::World::DefaultFallback.GetTag();
	TestTrue(TEXT("Native DefaultFallback tag is valid"), DefaultFallbackTag.IsValid());
	DummyDefaultAsset->MapId = DefaultFallbackTag;
	MapSub->SetMapDataAsset(DummyDefaultAsset);

	UGWM_MapDataAsset* ReplacedAsset = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
	if (!TestNotNull(TEXT("ReplacedAsset"), ReplacedAsset)) return false;
	TestEqual(TEXT("Replaced asset MapId is ShowcaseArena"), ReplacedAsset->MapId, GWM_LevelTags::Map::World::ShowcaseArena.GetTag());
	TestEqual(TEXT("MapSub now holds replaced asset"), MapSub->GetMapDataAsset(), ReplacedAsset);

	return true;
}

// ============================================================================
// 测试 4：EnsureRuntimeMapDataAsset 包含 1.5km 空天母舰与烘焙 POI 校验
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelEnsureRuntimeMapDataAssetIncludesCarrierBeaconTest,
	"GeneralWorldMap.Level.EnsureRuntimeMapDataAssetIncludesCarrierBeacon",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelEnsureRuntimeMapDataAssetIncludesCarrierBeaconTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapDataAsset* Asset = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
	if (!TestNotNull(TEXT("Asset"), Asset)) return false;

	const FGuid ExpectedCarrierId(0xFA150000, 0, 0, 1);
	const bool bHasCarrierBeacon = Asset->BakedStaticPOIs.ContainsByPredicate([&](const FGWM_BakedPOIEntry& Entry)
	{
		return Entry.StablePOIId == ExpectedCarrierId && Entry.bShowWhenUnrevealed;
	});
	TestTrue(TEXT("EnsureRuntimeMapDataAsset includes 1.5km Carrier Beacon in BakedStaticPOIs"), bHasCarrierBeacon);

	const FGuid ExpectedHiddenChestId(0xC8E50001, 0, 0, 1);
	const bool bHasHiddenChest = Asset->BakedStaticPOIs.ContainsByPredicate([&](const FGWM_BakedPOIEntry& Entry)
	{
		return Entry.StablePOIId == ExpectedHiddenChestId && !Entry.bShowWhenUnrevealed;
	});
	TestTrue(TEXT("EnsureRuntimeMapDataAsset includes Hidden Chest in BakedStaticPOIs"), bHasHiddenChest);

	const FGuid ExpectedBeacon45mId(0xBEAC0045, 0, 0, 1);
	const bool bHasBeacon45m = Asset->BakedStaticPOIs.ContainsByPredicate([&](const FGWM_BakedPOIEntry& Entry)
	{
		return Entry.StablePOIId == ExpectedBeacon45mId && Entry.bShowWhenUnrevealed;
	});
	TestTrue(TEXT("EnsureRuntimeMapDataAsset includes 45m Beacon in BakedStaticPOIs"), bHasBeacon45m);

	return true;
}

// ============================================================================
// 测试 5：内存级 Transient 切片纹理异步加载直通与广播测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerTransientTileTexturesTest,
	"GeneralWorldMap.Level.TransientTileTextureBypass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerTransientTileTexturesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), MapSub)) return false;

	UGWM_MapDataAsset* TransientDataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get(), TEXT("TestTransientDataAsset"));
	UTexture2D* TransientTex = AGWM_LevelGameMode::CreateProceduralTileTexture(64, 64, FColor::Green, FColor::Black);
	if (!TestNotNull(TEXT("TransientDataAsset"), TransientDataAsset) || !TestNotNull(TEXT("TransientTex"), TransientTex)) return false;

	FGWM_MapTileConfig TileConfig;
	TileConfig.TileTexture = TransientTex;
	TileConfig.WorldExtent = FVector2D(1000.f, 1000.f);
	TransientDataAsset->MapTiles.Add(TileConfig);

	MapSub->SetMapDataAsset(TransientDataAsset);

	bool bCallbackFired = false;
	MapSub->RequestAsyncLoadTileTextures([&bCallbackFired]()
	{
		bCallbackFired = true;
	});

	TestTrue(TEXT("Completion callback fired immediately"), bCallbackFired);
	TestTrue(TEXT("IsTileTextureLoaded returns true"), MapSub->IsTileTextureLoaded(TileConfig));
	TestEqual(TEXT("GetLoadedTileTexture returns in-memory transient texture"), MapSub->GetLoadedTileTexture(TileConfig), TransientTex);

	return true;
}

// ============================================================================
// 测试 6：语义缩放显隐过滤 (FGWM_POIIconConfig / UGWM_MapPOIComponent / FGWM_BakedPOIEntry)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone1_SemanticZoomVisibilityTest,
	"GeneralWorldMap.Level.Zone1_SemanticZoomVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone1_SemanticZoomVisibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_POIIconConfig MacroConfig;
	MacroConfig.MaxVisibleZoom = 1.8f;
	MacroConfig.MinVisibleZoom = 0.0f;

	FGWM_POIIconConfig MicroConfig;
	MicroConfig.MinVisibleZoom = 2.5f;
	MicroConfig.MaxVisibleZoom = 0.0f;

	TestTrue(TEXT("Zoom 0.5x: Macro visible"), MacroConfig.IsZoomVisible(0.5f));
	TestFalse(TEXT("Zoom 0.5x: Micro hidden"), MicroConfig.IsZoomVisible(0.5f));
	TestTrue(TEXT("Zoom 1.8x: Macro visible at upper limit"), MacroConfig.IsZoomVisible(1.8f));
	TestFalse(TEXT("Zoom 2.0x: Macro hidden (>1.8)"), MacroConfig.IsZoomVisible(2.0f));
	TestFalse(TEXT("Zoom 2.0x: Micro hidden (<2.5)"), MicroConfig.IsZoomVisible(2.0f));
	TestTrue(TEXT("Zoom 2.5x: Micro visible at lower limit"), MicroConfig.IsZoomVisible(2.5f));
	TestTrue(TEXT("Zoom 5.0x: Micro visible"), MicroConfig.IsZoomVisible(5.0f));

	UGWM_MapPOIComponent* TestPOI = NewObject<UGWM_MapPOIComponent>();
	if (!TestNotNull(TEXT("TestPOI"), TestPOI)) return false;
	TestPOI->MinVisibleZoom = 2.5f;
	TestPOI->MaxVisibleZoom = 0.0f;
	TestFalse(TEXT("Component Zoom 1.0x: Micro hidden (<2.5)"), TestPOI->IsZoomVisible(1.0f));
	TestTrue(TEXT("Component Zoom 2.5x: Micro visible (>=2.5)"), TestPOI->IsZoomVisible(2.5f));

	TestPOI->MinVisibleZoom = 0.0f;
	TestPOI->MaxVisibleZoom = 1.8f;
	TestTrue(TEXT("Component Zoom 1.0x: Macro visible (<=1.8)"), TestPOI->IsZoomVisible(1.0f));
	TestFalse(TEXT("Component Zoom 2.0x: Macro hidden (>1.8)"), TestPOI->IsZoomVisible(2.0f));

	// P1-56: 离线烘焙 POI 同样支持语义缩放区间
	FGWM_BakedPOIEntry BakedMicro;
	BakedMicro.MinVisibleZoom = 2.5f;
	BakedMicro.MaxVisibleZoom = 0.0f;
	TestFalse(TEXT("BakedPOI Zoom 1.5x: Micro hidden"), BakedMicro.IsZoomVisible(1.5f));
	TestTrue(TEXT("BakedPOI Zoom 3.0x: Micro visible"), BakedMicro.IsZoomVisible(3.0f));

	return true;
}

// ============================================================================
// 测试 7：凹多边形（L 型）世界尺度与 [0,1] UV 小尺度耳切法三角剖分测试 (Zone 4 / P1-19)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone4_ConcaveEarClippingTest,
	"GeneralWorldMap.Level.Zone4_ConcaveEarClipping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone4_ConcaveEarClippingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const TArray<FVector2D> LShapeVerts = {
		FVector2D(-4000.0f, 4000.0f),
		FVector2D(-4000.0f, 7000.0f),
		FVector2D(-5500.0f, 7000.0f),
		FVector2D(-5500.0f, 5500.0f),
		FVector2D(-7000.0f, 5500.0f),
		FVector2D(-7000.0f, 4000.0f)
	};

	TArray<int32> Indices;
	TestTrue(TEXT("Ear-clipping succeeds on world-scale concave L-shape"), UGWM_TrackingMath::TriangulatePolygonEarClipping(LShapeVerts, Indices));
	TestEqual(TEXT("Generates exactly 4 triangles (12 indices)"), Indices.Num(), 12);

	for (int32 i = 0; i < Indices.Num(); i += 3)
	{
		const int32 I0 = Indices[i];
		const int32 I1 = Indices[i + 1];
		const int32 I2 = Indices[i + 2];
		TestTrue(TEXT("Triangle indices valid & non-degenerate"),
			I0 >= 0 && I0 < 6 && I1 >= 0 && I1 < 6 && I2 >= 0 && I2 < 6 && I0 != I1 && I1 != I2 && I2 != I0);
	}

	// P1-19: [0,1] 小尺度 UV 凹多边形耳切面积守恒（边长 0.002）
	const TArray<FVector2D> SmallUVLShape = {
		FVector2D(0.500, 0.500),
		FVector2D(0.500, 0.502),
		FVector2D(0.501, 0.502),
		FVector2D(0.501, 0.501),
		FVector2D(0.502, 0.501),
		FVector2D(0.502, 0.500)
	};
	TArray<int32> SmallIndices;
	TestTrue(TEXT("UV small-scale concave L-shape succeeds"), UGWM_TrackingMath::TriangulatePolygonEarClipping(SmallUVLShape, SmallIndices));
	TestEqual(TEXT("UV small-scale L-shape generates 4 triangles"), SmallIndices.Num(), 12);

	double SumArea = 0.0;
	for (int32 i = 0; i < SmallIndices.Num(); i += 3)
	{
		const FVector2D& A = SmallUVLShape[SmallIndices[i]];
		const FVector2D& B = SmallUVLShape[SmallIndices[i + 1]];
		const FVector2D& C = SmallUVLShape[SmallIndices[i + 2]];
		SumArea += 0.5 * FMath::Abs((B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X));
	}
	TestTrue(TEXT("UV concave triangulation preserves exact L-shape area (3e-6)"), FMath::IsNearlyEqual(SumArea, 3.0e-6, 1.0e-9));

	TArray<int32> FailIndices;
	TestFalse(TEXT("Empty polygon fails"), UGWM_TrackingMath::TriangulatePolygonEarClipping({}, FailIndices));
	TestFalse(TEXT("2-vertex polygon fails"), UGWM_TrackingMath::TriangulatePolygonEarClipping({ FVector2D(0, 0), FVector2D(100, 100) }, FailIndices));

	return true;
}

// ============================================================================
// 测试 8：KCD2 8 色调色盘模除循环与阶段持久性测试（P1-55：零硬编码 Quest.* Tag）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone4_QuestPaletteAndStageTest,
	"GeneralWorldMap.Level.Zone4_QuestPaletteAndStage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone4_QuestPaletteAndStageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestTrackingSubsystem"), QuestSub)) return false;

	// 使用插件自有 9 个原生 GWM_Tags::Map::POI::* 标签，完全解耦宿主项目 INI 且零硬编码
	const FGameplayTag QuestTags[9] = {
		GWM_Tags::Map::POI::Town.GetTag(),
		GWM_Tags::Map::POI::Dungeon.GetTag(),
		GWM_Tags::Map::POI::Shop.GetTag(),
		GWM_Tags::Map::POI::Chest.GetTag(),
		GWM_Tags::Map::POI::QuestGiver.GetTag(),
		GWM_Tags::Map::POI::Merchant.GetTag(),
		GWM_Tags::Map::POI::Player.GetTag(),
		GWM_Tags::Map::POI::OtherPlayer.GetTag(),
		GWM_Tags::Map::POI::QuestTracking.GetTag()
	};

	TArray<FGWM_QuestSourceData> Sources;
	for (int32 i = 0; i < 9; ++i)
	{
		if (!TestTrue(FString::Printf(TEXT("Native QuestTag %d is valid"), i), QuestTags[i].IsValid())) return false;
		FGWM_QuestSourceData S;
		S.QuestTag = QuestTags[i];
		S.StageOrdinal = 0;
		S.WorldLocations.Add(FVector(100.0f * (i + 1), 0.0f, 0.0f));
		Sources.Add(S);
	}

	QuestSub->UpdateQuestSources(TestWorld.Get(), Sources);

	for (int32 i = 0; i < 9; ++i)
	{
		TestEqual(FString::Printf(TEXT("Quest %d Number is %d"), i, i + 1), QuestSub->GetQuestNumber(QuestTags[i]), i + 1);
	}

	const FLinearColor Color0 = QuestSub->GetQuestColor(QuestTags[0]);
	const FLinearColor Color8 = QuestSub->GetQuestColor(QuestTags[8]);
	TestEqual(TEXT("Quest 9 wraps around to Palette[0] color"), Color8, Color0);

	const FLinearColor Color1 = QuestSub->GetQuestColor(QuestTags[1]);
	TestTrue(TEXT("Adjacent quests have distinct colors"), Color0 != Color1);

	Sources[0].StageOrdinal = 2;
	QuestSub->UpdateQuestSources(TestWorld.Get(), Sources);

	TestEqual(TEXT("Quest 0 Number updated to Stage 2"), QuestSub->GetQuestNumber(QuestTags[0]), 2);
	TestEqual(TEXT("Quest 0 Color remains strictly identical"), QuestSub->GetQuestColor(QuestTags[0]), Color0);

	return true;
}

// ============================================================================
// 测试 9：5 通道动态 NPC 解析与真实 5 秒负缓存拦截、超时恢复及显式注册突破 (P1-53 Test 20)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone4_DynamicNPCResolutionAndCooldownTest,
	"GeneralWorldMap.Level.Zone4_DynamicNPCResolutionAndCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone4_DynamicNPCResolutionAndCooldownTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestSub"), QuestSub)) return false;

	AGWM_LevelTargetDummy* Dummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(300.0f, 400.0f, 50.0f));
	if (!TestNotNull(TEXT("Dummy"), Dummy)) return false;

	auto ResolveTag = [QuestSub](const FGameplayTag& Tag, FVector& OutLoc) -> bool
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

	FVector ResolvedLoc = FVector::ZeroVector;

	// 1. Channel 1 活跃/失活切换
	Dummy->TargetTag = GWM_Tags::Map::POI::Town.GetTag();
	Dummy->bEnableInterfaceChannel = true;
	Dummy->bEnableTagAssetChannel = false;
	Dummy->bEnableFunctionChannel = false;
	Dummy->NPCTag = FGameplayTag();
	Dummy->Tags.Empty();
	Dummy->SetTargetActive(true);

	TestTrue(TEXT("Resolves via Channel 1"), ResolveTag(GWM_Tags::Map::POI::Town.GetTag(), ResolvedLoc));
	TestEqual(TEXT("Channel 1 Location"), ResolvedLoc, FVector(300.0f, 400.0f, 50.0f));

	Dummy->SetTargetActive(false);
	TestFalse(TEXT("Rejects inactive Channel 1"), ResolveTag(GWM_Tags::Map::POI::Town.GetTag(), ResolvedLoc));
	Dummy->SetTargetActive(true);

	// 2. 真实 5.0 秒负缓存冷却拦截 + 超时恢复验证
	const FGameplayTag CooldownTestTag = GWM_LevelTags::Map::POI::Error.GetTag();
	TestFalse(TEXT("Initial lookup misses and arms 5.0s negative cache"), ResolveTag(CooldownTestTag, ResolvedLoc));

	// 冷却期内悄悄生成匹配 Actor（不调用 RegisterTrackableActor 也不调 ForceRefresh）
	const FVector LateSpawnLoc(1230.0f, 4560.0f, 80.0f);
	AActor* UnregisteredLateActor = TestWorld.SpawnActor<AActor>(LateSpawnLoc);
	if (!TestNotNull(TEXT("UnregisteredLateActor"), UnregisteredLateActor)) return false;
	USceneComponent* LateActorRoot = NewObject<USceneComponent>(UnregisteredLateActor);
	if (!TestNotNull(TEXT("LateActorRoot"), LateActorRoot)) return false;
	UnregisteredLateActor->SetRootComponent(LateActorRoot);
	LateActorRoot->RegisterComponent();
	UnregisteredLateActor->SetActorLocation(LateSpawnLoc);
	UnregisteredLateActor->Tags.Add(CooldownTestTag.GetTagName());

	// 仅推进 1.0 秒（< 5.0 秒冷却窗）：必须命中负缓存拦截而跳过全图扫描
	TestWorld.AdvanceTimeAndTickTimers(1.0f, 1);
	TestFalse(TEXT("Negative cache blocks world scan within 5.0s cooldown window"), ResolveTag(CooldownTestTag, ResolvedLoc));

	// 再推进 4.2 秒（累计 5.2s > 5.0s）：冷却到期，自动恢复全图扫描并找到 Actor
	TestWorld.AdvanceTimeAndTickTimers(4.2f, 1);
	TestTrue(TEXT("Resolution recovers automatically after 5.0s negative cache expires"), ResolveTag(CooldownTestTag, ResolvedLoc));
	TestEqual(TEXT("Recovered location matches late-spawned actor"), ResolvedLoc, LateSpawnLoc);

	// 3. 显式注册 (RegisterTrackableActor) 在冷却期内立即清缓存并解除 PendingDynamicQuests
	FGWM_QuestSourceData DynSource;
	DynSource.QuestTag = GWM_Tags::Map::POI::QuestTracking.GetTag();
	DynSource.DynamicTargetTags.Add(GWM_Tags::Map::POI::Merchant.GetTag());
	DynSource.StageOrdinal = 1;
	QuestSub->UpdateQuestSources(TestWorld.Get(), { DynSource });

	// 上述 Rebuild 已尝试查找 Merchant 失败并触发 5.0s 负缓存
	int32 MerchantCount = 0;
	for (const FGWM_QuestPOIEntry& POI : QuestSub->GetQuestPOIs())
	{
		if (POI.NPCTag == GWM_Tags::Map::POI::Merchant.GetTag()) MerchantCount++;
	}
	TestEqual(TEXT("Pending dynamic quest not in active POIs"), MerchantCount, 0);

	// 生成未注册 Merchant，冷却期内 ResolveTag 仍被负缓存拦截
	const FVector MerchantLoc(700.0f, 800.0f, 100.0f);
	AActor* MerchantActor = TestWorld.SpawnActor<AActor>(MerchantLoc);
	if (!TestNotNull(TEXT("MerchantActor"), MerchantActor)) return false;
	USceneComponent* MerchantRoot = NewObject<USceneComponent>(MerchantActor);
	if (!TestNotNull(TEXT("MerchantRoot"), MerchantRoot)) return false;
	MerchantActor->SetRootComponent(MerchantRoot);
	MerchantRoot->RegisterComponent();
	MerchantActor->SetActorLocation(MerchantLoc);
	MerchantActor->Tags.Add(GWM_Tags::Map::POI::Merchant.GetTag().GetTagName());
	TestFalse(TEXT("Unregistered Merchant blocked during active negative cooldown"), ResolveTag(GWM_Tags::Map::POI::Merchant.GetTag(), ResolvedLoc));

	// 显式 RegisterTrackableActor 立即清除该 Tag 负缓存并同步解析任务 POI（0s 延迟）
	QuestSub->RegisterTrackableActor(GWM_Tags::Map::POI::Merchant.GetTag(), MerchantActor);
	TestTrue(TEXT("RegisterTrackableActor bypasses negative cache immediately"), ResolveTag(GWM_Tags::Map::POI::Merchant.GetTag(), ResolvedLoc));
	TestEqual(TEXT("Merchant resolved location matches"), ResolvedLoc, MerchantLoc);

	MerchantCount = 0;
	for (const FGWM_QuestPOIEntry& POI : QuestSub->GetQuestPOIs())
	{
		if (POI.NPCTag == GWM_Tags::Map::POI::Merchant.GetTag()) MerchantCount++;
	}
	TestEqual(TEXT("Pending dynamic quest resolved into active POIs immediately"), MerchantCount, 1);

	return true;
}

// ============================================================================
// 测试 10：展区 4 EnsureRuntimeQuestSources 任务注入与双标签调色盘测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone4_EnsureRuntimeQuestSourcesTest,
	"GeneralWorldMap.Level.Zone4_EnsureRuntimeQuestSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone4_EnsureRuntimeQuestSourcesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("QuestSub"), QuestSub)) return false;

	AGWM_LevelGameMode::EnsureRuntimeQuestSources(TestWorld.Get());

	const TArray<FGWM_QuestPOIEntry>& Entries = QuestSub->GetQuestPOIs();
	TestTrue(TEXT("Has at least one POI entry"), Entries.Num() > 0);

	const FLinearColor ConcaveColor = QuestSub->GetQuestColor(GWM_LevelTags::Map::POI::QuestConcave.GetTag());
	const FLinearColor TrackingColor = QuestSub->GetQuestColor(GWM_Tags::Map::POI::QuestTracking.GetTag());
	TestTrue(TEXT("Concave and Tracking quests have distinct colors"), ConcaveColor != TrackingColor);

	TestEqual(TEXT("Concave quest number is 1"), QuestSub->GetQuestNumber(GWM_LevelTags::Map::POI::QuestConcave.GetTag()), 1);
	TestEqual(TEXT("Tracking quest number is 1"), QuestSub->GetQuestNumber(GWM_Tags::Map::POI::QuestTracking.GetTag()), 1);

	return true;
}

// ============================================================================
// 测试 11：Ray-Box 视口安全边缘交点投影计算测试 (Zone 5)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone5_RayBoxScreenEdgeProjectionTest,
	"GeneralWorldMap.Level.Zone5_RayBoxScreenEdgeProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone5_RayBoxScreenEdgeProjectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector2D ViewportSize(1920.0f, 1080.0f);
	const FVector2D ScreenCenter(960.0f, 540.0f);
	const FMargin EdgePadding(40.0f);

	FVector2D OutIntersection = FVector2D::ZeroVector;
	float OutAngleDegrees = 0.0f;

	TestFalse(TEXT("Interior target is not clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(960.0f, 300.0f), ViewportSize, EdgePadding, false, OutIntersection, OutAngleDegrees));
	TestEqual(TEXT("Interior intersection matches target"), OutIntersection, FVector2D(960.0f, 300.0f));

	TestTrue(TEXT("Far right target is clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(2500.0f, 540.0f), ViewportSize, EdgePadding, false, OutIntersection, OutAngleDegrees));
	TestEqual(TEXT("Right edge intersection X = 1880"), OutIntersection.X, 1880.0);
	TestEqual(TEXT("Right edge intersection Y = 540"), OutIntersection.Y, 540.0);
	TestTrue(TEXT("Right angle is 0 degrees"), FMath::IsNearlyEqual(OutAngleDegrees, 0.0f, 0.1f));

	TestTrue(TEXT("Far bottom target is clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(960.0f, 1500.0f), ViewportSize, EdgePadding, false, OutIntersection, OutAngleDegrees));
	TestEqual(TEXT("Bottom edge intersection X = 960"), OutIntersection.X, 960.0);
	TestEqual(TEXT("Bottom edge intersection Y = 1040"), OutIntersection.Y, 1040.0);
	TestTrue(TEXT("Bottom angle is 90 degrees"), FMath::IsNearlyEqual(OutAngleDegrees, 90.0f, 0.1f));

	TestTrue(TEXT("Far left target is clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(-500.0f, 540.0f), ViewportSize, EdgePadding, false, OutIntersection, OutAngleDegrees));
	TestEqual(TEXT("Left edge intersection X = 40"), OutIntersection.X, 40.0);
	TestEqual(TEXT("Left edge intersection Y = 540"), OutIntersection.Y, 540.0);
	TestTrue(TEXT("Left angle is 180 degrees"), FMath::IsNearlyEqual(FMath::Abs(OutAngleDegrees), 180.0f, 0.1f));

	TestTrue(TEXT("Far top target is clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(960.0f, -200.0f), ViewportSize, EdgePadding, false, OutIntersection, OutAngleDegrees));
	TestEqual(TEXT("Top edge intersection X = 960"), OutIntersection.X, 960.0);
	TestEqual(TEXT("Top edge intersection Y = 40"), OutIntersection.Y, 40.0);
	TestTrue(TEXT("Top angle is -90 degrees"), FMath::IsNearlyEqual(OutAngleDegrees, -90.0f, 0.1f));

	return true;
}

// ============================================================================
// 测试 12：相机背面 180° 防乱跳与零射线统一下边缘兜底测试 (Zone 5 / P1-20)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone5_RearCameraFlippingPreventionTest,
	"GeneralWorldMap.Level.Zone5_RearCameraFlippingPrevention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone5_RearCameraFlippingPreventionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector2D ViewportSize(1920.0f, 1080.0f);
	const FVector2D ScreenCenter(960.0f, 540.0f);
	const FMargin EdgePadding(40.0f);

	FVector2D Intersection = FVector2D::ZeroVector;
	float AngleDegrees = 0.0f;

	// 1. 背面投影逆转至下边缘
	TestTrue(TEXT("Behind camera target is clamped"), UGWM_TrackingMath::CalculateScreenEdgeIntersection(
		ScreenCenter, FVector2D(960.0f, 300.0f), ViewportSize, EdgePadding, true, Intersection, AngleDegrees));
	TestEqual(TEXT("Behind camera inverts to bottom edge Y = 1040"), Intersection.Y, 1040.0);
	TestTrue(TEXT("Inverted angle is 90 degrees"), FMath::IsNearlyEqual(AngleDegrees, 90.0f, 0.1f));

	// 2. 180 度边界平滑贴合左侧
	UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		ScreenCenter, FVector2D(-1.0f, 0.01f), ViewportSize, EdgePadding, Intersection, AngleDegrees);
	TestEqual(TEXT("Slightly positive Y clamps to LeftBound 40"), Intersection.X, 40.0);

	UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		ScreenCenter, FVector2D(-1.0f, -0.01f), ViewportSize, EdgePadding, Intersection, AngleDegrees);
	TestEqual(TEXT("Slightly negative Y clamps to LeftBound 40"), Intersection.X, 40.0);

	// 3. 零射线统一回退正下方 (0, 1) -> 下边缘 (960, 1040), 90°
	TestTrue(TEXT("Zero ray succeeds"), UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		ScreenCenter, FVector2D::ZeroVector, ViewportSize, EdgePadding, Intersection, AngleDegrees));
	TestFalse(TEXT("Zero ray has no NaN"), Intersection.ContainsNaN());
	TestEqual(TEXT("Zero ray hits bottom edge X = 960"), Intersection.X, 960.0);
	TestEqual(TEXT("Zero ray hits bottom edge Y = 1040"), Intersection.Y, 1040.0);
	TestTrue(TEXT("Zero ray angle is 90 degrees"), FMath::IsNearlyEqual(AngleDegrees, 90.0f, 0.1f));

	// 4. NaN 输入安全拒绝
	TestFalse(TEXT("NaN ray returns false"), UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
		ScreenCenter, FVector2D(std::numeric_limits<double>::quiet_NaN(), 0.0), ViewportSize, EdgePadding, Intersection, AngleDegrees));

	return true;
}

// ============================================================================
// 测试 13：6 态追踪状态机流转与米/千米格式化边界测试 (Zone 5 / P2-17)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone5_TrackingFSMAndDistanceFormattingTest,
	"GeneralWorldMap.Level.Zone5_TrackingFSMAndDistanceFormatting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone5_TrackingFSMAndDistanceFormattingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_TrackingSubsystem* TrackingSub = TestWorld.Get()->GetSubsystem<UGWM_TrackingSubsystem>();
	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("TrackingSub"), TrackingSub) || !TestNotNull(TEXT("MapSub"), MapSub)) return false;

	// 1. Invalid
	TestEqual(TEXT("Initial State is Invalid"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Invalid));

	// 2. Unresolved
	FGWM_TrackableId NonExistentId;
	NonExistentId.StableId = FGuid::NewGuid();
	TrackingSub->SetPrimaryTarget(NonExistentId);
	TestEqual(TEXT("Set non-existent target -> Unresolved"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Unresolved));

	// 3. Hidden
	AGWM_LevelPOIActor* HiddenPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(FVector(4500.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("HiddenPOI"), HiddenPOI)) return false;
	HiddenPOI->SetupPOI(GWM_Tags::Map::POI::Chest, FText::FromString(TEXT("迷雾隐藏信标")), GWM_Tags::Map::Region::SnowMountain.GetTag(), 10, true, false, 500.0f);
	MapSub->RegisterPOI(HiddenPOI->POIComponent);

	TrackingSub->SetPrimaryTargetFromPOI(HiddenPOI->POIComponent);
	TestEqual(TEXT("Locked fog POI -> Hidden"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Hidden));

	// 4. Active
	MapSub->UnlockRegion(GWM_Tags::Map::Region::SnowMountain);
	TrackingSub->ForceUpdateSnapshot();
	TestEqual(TEXT("Unlocked fog POI (distance > 500) -> Active"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Active));

	// 5. Reached
	AGWM_LevelCharacter* Player = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(4500.0f, 0.0f, 0.0f));
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Player);

	TrackingSub->ForceUpdateSnapshot();
	TestEqual(TEXT("Player inside ArrivalRadius -> Reached"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Reached));

	// 6. Completed
	TrackingSub->CompletePrimaryTarget();
	TestEqual(TEXT("CompletePrimaryTarget -> Completed"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Completed));

	// 7. 距离文本格式化（含 P2-17 999.6m -> 1.0 km 与 NaN 防御）
	TestTrue(TEXT("45m formats as '45 m'"), UGWM_TrackingMath::FormatDistanceText(4500.0f).ToString().Contains(TEXT("45 m")));
	TestTrue(TEXT("999m formats as '999 m'"), UGWM_TrackingMath::FormatDistanceText(99900.0f).ToString().Contains(TEXT("999 m")));
	TestTrue(TEXT("999.6m formats as '1.0 km' (no '1000 m')"), UGWM_TrackingMath::FormatDistanceText(99960.0f).ToString().Contains(TEXT("1.0 km")));
	TestTrue(TEXT("1.5km formats as '1.5 km'"), UGWM_TrackingMath::FormatDistanceText(150000.0f).ToString().Contains(TEXT("1.5 km")));
	TestTrue(TEXT("NaN distance safely formats as '0 m'"), UGWM_TrackingMath::FormatDistanceText(std::numeric_limits<float>::quiet_NaN()).ToString().Contains(TEXT("0 m")));

	return true;
}

// ============================================================================
// 测试 14：展区 5 Client_ExecuteTrackingAction 状态机流转测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone5_TrackingClientRPCTest,
	"GeneralWorldMap.Level.Zone5_TrackingClientRPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone5_TrackingClientRPCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_TrackingSubsystem* TrackingSub = TestWorld.Get()->GetSubsystem<UGWM_TrackingSubsystem>();
	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("TrackingSub"), TrackingSub) || !TestNotNull(TEXT("MapSub"), MapSub)) return false;

	AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());

	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>(FVector(-4500.0f, 0.0f, 100.0f));
	if (!TestNotNull(TEXT("PC"), PC)) return false;

	PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Unresolved);
	TestEqual(TEXT("FSM_Unresolved tracking state"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Unresolved));

	PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Hidden);
	TestEqual(TEXT("FSM_Hidden tracking state"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Hidden));

	PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Active45m);
	TestEqual(TEXT("FSM_Active45m tracking state"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Active));
	TestEqual(TEXT("FSM_Active45m stable id"), TrackingSub->GetPrimaryTargetId().StableId, FGuid(0xBEAC0045, 0, 0, 1));

	PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Far1500m);
	TestEqual(TEXT("FSM_Far1500m tracking state"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Active));
	TestEqual(TEXT("FSM_Far1500m stable id"), TrackingSub->GetPrimaryTargetId().StableId, FGuid(0xFA150000, 0, 0, 1));

	PC->Client_ExecuteTrackingAction(EGWM_PedestalActionType::FSM_Complete);
	TestEqual(TEXT("FSM_Complete tracking state"), static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Completed));

	return true;
}

// ============================================================================
// 测试 15：跨模块 Zone 5 FSM_Hidden 现网回归（P0-04：靶标 D 存在时绝不截胡隐藏宝箱！）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone5_FSMHiddenAntiHijackRegressionTest,
	"GeneralWorldMap.Level.Regression.Zone5_FSMHiddenAntiHijack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone5_FSMHiddenAntiHijackRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSub = TestWorld.Get()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = TestWorld.Get()->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("QuestSub"), QuestSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(TestWorld.Get());
	AGWM_LevelGameMode::EnsureRuntimeQuestSources(TestWorld.Get());

	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(-4500.0f, -800.0f, 120.0f));
	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	if (!TestNotNull(TEXT("Char"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Char);

	// 1. 生成 Zone 4 靶标 D（反射属性通道 4，SemanticTag = Map.POI.Chest）并注册到 QuestSub
	const FVector DummyDLoc(-6500.0f, 6700.0f, 0.0f);
	AGWM_LevelTargetDummy* TargetDummyD = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(DummyDLoc);
	if (!TestNotNull(TEXT("TargetDummyD"), TargetDummyD)) return false;
	TargetDummyD->SetupDummy(
		GWM_Tags::Map::POI::Chest.GetTag(),
		GWM_Tags::Map::POI::Chest.GetTag(),
		TEXT("靶标 D: 通道4 反射属性 NPCTag (Chest)"),
		false, false, false, true, false);
	TargetDummyD->DispatchBeginPlay();
	QuestSub->RegisterTrackableActor(GWM_Tags::Map::POI::Chest.GetTag(), TargetDummyD);

	// 2. 生成 Zone 3 雪山迷雾隐藏宝箱 POI（StableId = 0xC8E50001, SemanticTag = Map.POI.Chest, bShowWhenUnrevealed = false）
	const FGuid HiddenChestId(0xC8E50001, 0, 0, 1);
	const FVector HiddenChestLoc(1500.0f, 7500.0f, 0.0f);
	AGWM_LevelPOIActor* HiddenChestPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(HiddenChestLoc);
	if (!TestNotNull(TEXT("HiddenChestPOI"), HiddenChestPOI)) return false;
	HiddenChestPOI->SetupPOI(
		GWM_Tags::Map::POI::Chest.GetTag(),
		FText::FromString(TEXT("迷雾隐藏宝箱")),
		GWM_Tags::Map::Region::SnowMountain.GetTag(),
		0, true, false, 500.0f, 0.0f, 0.0f, HiddenChestId);

	// 3. 触发 Zone 5 FSM_Hidden 交互台（模拟雪山原先已解锁再重锁的复杂路径）
	if (UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent())
	{
		Proxy->UnlockRegionForOwner(GWM_Tags::Map::Region::SnowMountain.GetTag());
	}
	AGWM_LevelInteractPedestal* HiddenPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(-4500.0f, -800.0f, 0.0f));
	if (!TestNotNull(TEXT("HiddenPedestal"), HiddenPedestal)) return false;
	HiddenPedestal->SetActionType(EGWM_PedestalActionType::FSM_Hidden);
	HiddenPedestal->OnInteract(PC);

	// 核心断言：严格进入 Hidden 状态，绝不被 Zone 4 靶标 D（Map.POI.Chest）截胡为 Active/Quest
	const FGWM_TrackingSnapshot& HiddenSnapshot = TrackingSub->GetTrackingSnapshot();
	TestEqual(TEXT("P0-04: Snapshot state strictly Hidden when TargetDummyD coexists"),
		static_cast<int32>(HiddenSnapshot.State), static_cast<int32>(EGWM_TrackingTargetState::Hidden));
	TestEqual(TEXT("P0-04: PrimaryTargetId preserved as HiddenChest GUID"),
		TrackingSub->GetPrimaryTargetId().StableId, HiddenChestId);
	TestNotEqual(TEXT("P0-04: PrimaryTarget SourceType is NOT hijacked to Quest"),
		static_cast<int32>(TrackingSub->GetPrimaryTarget().SourceType), static_cast<int32>(EGWM_TrackingSourceType::Quest));

	// 4. 解锁 SnowMountain 后刷新：必须解析到隐藏宝箱坐标 (1500, 7500, 0) 而非靶标 D (-6500, 6700, 0)
	MapSub->UnlockRegion(GWM_Tags::Map::Region::SnowMountain.GetTag());
	TrackingSub->ForceUpdateSnapshot();
	TestEqual(TEXT("After unlocking SnowMountain, HiddenChest transitions to Active"),
		static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Active));
	TestTrue(TEXT("Resolved target location is HiddenChest (1500, 7500, 0), NOT TargetDummyD"),
		TrackingSub->GetPrimaryTarget().WorldLocation.Equals(HiddenChestLoc, 5.0f));

	return true;
}

// ============================================================================
// 测试 16：1.0s 服务端传送冷却与真实地面+矮屋顶碰撞体 Sweep 安全落点测试 (P1-53 Test 24)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone6_FastTravelCooldownAndRoofSweepTest,
	"GeneralWorldMap.Level.Zone6_FastTravelCooldownAndRoofSweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone6_FastTravelCooldownAndRoofSweepTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->bAllowFastTravelToUndiscovered = true;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);
	DataAsset->UpdateBakedPOIsNormalized2D();
	MapSub->SetMapDataAsset(DataAsset);

	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(0.0f, 0.0f, 100.0f));
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Char"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;
	PC->Possess(Char);

	UGWM_MapPlayerProxyComponent* Proxy = Char->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("Proxy exists"), Proxy)) return false;
	UCharacterMovementComponent* CMC = Char->GetCharacterMovement();
	if (!TestNotNull(TEXT("CMC exists"), CMC)) return false;
	Proxy->FastTravelCooldownSeconds = 1.0f;

	// 1. 冷却拦截与恢复测试
	AGWM_LevelPOIActor* DestPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(FVector(5000.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("DestPOI"), DestPOI)) return false;
	DestPOI->SetupPOI(GWM_Tags::Map::POI::Town, FText::FromString(TEXT("传送小镇")), FGameplayTag(), 0, true, true);
	MapSub->RegisterPOI(DestPOI->POIComponent);

	Proxy->Server_RequestFastTravel_Implementation(FVector(5000.0f, 0.0f, 0.0f));
	TestTrue(TEXT("Initial fast travel teleported character"), Char->GetActorLocation().Equals(FVector(5000.0f, 0.0f, 100.0f), 200.0f));

	const FVector LocBeforeSpam = Char->GetActorLocation();
	DestPOI->SetActorLocation(FVector(6000.0f, 0.0f, 0.0f));
	DestPOI->POIComponent->UpdateCachedLocation();

	Proxy->Server_RequestFastTravel_Implementation(FVector(6000.0f, 0.0f, 0.0f));
	TestEqual(TEXT("Spam fast travel rejected by 1.0s cooldown"), Char->GetActorLocation(), LocBeforeSpam);

	// 推进世界时间 > 1.0s 解除冷却
	TestWorld.AdvanceTimeAndTickTimers(1.2f, 1);
	Proxy->Server_RequestFastTravel_Implementation(FVector(6000.0f, 0.0f, 0.0f));
	TestTrue(TEXT("Fast travel succeeds after cooldown elapses"), Char->GetActorLocation().Equals(FVector(6000.0f, 0.0f, 100.0f), 200.0f));

	// 2. 真实地面 + 矮屋顶碰撞体 Sweep 防穿透验证（完全对齐展区 6 实景几何）
	const FVector UnderRoofXY(6500.0f, -5000.0f, 0.0f);
	AGWM_LevelBlockActor* FloorBlock = TestWorld.SpawnActor<AGWM_LevelBlockActor>(FVector(6500.0f, -5000.0f, -50.0f));
	AGWM_LevelBlockActor* RoofBlock = TestWorld.SpawnActor<AGWM_LevelBlockActor>(FVector(6500.0f, -5000.0f, 400.0f));
	if (!TestNotNull(TEXT("FloorBlock"), FloorBlock) || !TestNotNull(TEXT("RoofBlock"), RoofBlock)) return false;

	FloorBlock->SetupBlock(FVector(10.0f, 10.0f, 1.0f), FLinearColor::Gray, false, true);  // Z in [-100, 0]
	RoofBlock->SetupBlock(FVector(10.0f, 10.0f, 0.4f), FLinearColor::Gray, false, true);   // Z in [380, 420]

	// 确认物理场景中两块碰撞体真实可命中
	FHitResult FloorVerifyHit;
	FHitResult RoofVerifyHit;
	TestTrue(TEXT("Real FloorBlock collider active in physics scene"),
		TestWorld.Get()->LineTraceSingleByChannel(FloorVerifyHit, UnderRoofXY + FVector(0.0f, 0.0f, 200.0f), UnderRoofXY - FVector(0.0f, 0.0f, 200.0f), ECC_WorldStatic));
	TestTrue(TEXT("Real RoofBlock collider active in physics scene"),
		TestWorld.Get()->LineTraceSingleByChannel(RoofVerifyHit, UnderRoofXY + FVector(0.0f, 0.0f, 600.0f), UnderRoofXY + FVector(0.0f, 0.0f, 200.0f), ECC_WorldStatic));

	AGWM_LevelPOIActor* UnderRoofPOI = TestWorld.SpawnActor<AGWM_LevelPOIActor>(UnderRoofXY);
	if (!TestNotNull(TEXT("UnderRoofPOI"), UnderRoofPOI)) return false;
	UnderRoofPOI->SetupPOI(GWM_Tags::Map::POI::Shop, FText::FromString(TEXT("矮屋顶传送点")), FGameplayTag(), 0, true, true);
	MapSub->RegisterPOI(UnderRoofPOI->POIComponent);

	TestWorld.AdvanceTimeAndTickTimers(1.2f, 1);
	Proxy->Server_RequestFastTravelById_Implementation(UnderRoofPOI->POIComponent->GetStablePOIId());

	const FVector LandedLoc = Char->GetActorLocation();
	const float CapHalfHeight = Char->GetCapsuleComponent() ? Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 96.0f;
	TestTrue(TEXT("Landed XY matches UnderRoofPOI"), FVector::Dist2D(LandedLoc, UnderRoofXY) < 50.0f);
	TestTrue(FString::Printf(TEXT("Landed strictly BELOW low roof (Z=%.1f < 300)"), LandedLoc.Z), LandedLoc.Z < 300.0f);
	TestTrue(FString::Printf(TEXT("Landed safely ON floor (Z=%.1f near CapHalfHeight=%.1f)"), LandedLoc.Z, CapHalfHeight),
		LandedLoc.Z >= CapHalfHeight - 5.0f && LandedLoc.Z <= CapHalfHeight + 40.0f);
	TestNotEqual(TEXT("Ground sweep detected floor and did NOT freeze in MOVE_None"),
		CMC->MovementMode.GetValue(), MOVE_None);

	return true;
}

// ============================================================================
// 测试 17：World Partition 离线烘焙 POI 传送与未加载高台悬停冻结/落地恢复测试 (P1-53 Test 25)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone6_OfflineBakedPOIsAndWPHoverFreezeTest,
	"GeneralWorldMap.Level.Zone6_OfflineBakedPOIsAndWPHoverFreeze",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone6_OfflineBakedPOIsAndWPHoverFreezeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->bAllowFastTravelToUndiscovered = true;

	// 1. 离线烘焙圣殿（下方放置真实地板）
	FGWM_BakedPOIEntry BakedShrine;
	BakedShrine.StablePOIId = FGuid::NewGuid();
	BakedShrine.WorldLocation = FVector(8000.0f, -5000.0f, 0.0f);
	BakedShrine.bCanFastTravel = true;
	BakedShrine.bShowWhenUnrevealed = true;
	BakedShrine.LocationName = FText::FromString(TEXT("远古圣殿 (离线烘焙)"));
	DataAsset->BakedStaticPOIs.Add(BakedShrine);

	// 2. 离线高台传送点（下方为未激活延时地板，无地面碰撞）
	FGWM_BakedPOIEntry BakedLatentPlatform;
	BakedLatentPlatform.StablePOIId = FGuid::NewGuid();
	BakedLatentPlatform.WorldLocation = FVector(8000.0f, -8000.0f, 1500.0f);
	BakedLatentPlatform.bCanFastTravel = true;
	BakedLatentPlatform.bShowWhenUnrevealed = true;
	BakedLatentPlatform.LocationName = FText::FromString(TEXT("延时高台 (+15m)"));
	DataAsset->BakedStaticPOIs.Add(BakedLatentPlatform);

	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);
	DataAsset->UpdateBakedPOIsNormalized2D();
	MapSub->SetMapDataAsset(DataAsset);

	AGWM_LevelBlockActor* ShrineFloor = TestWorld.SpawnActor<AGWM_LevelBlockActor>(FVector(8000.0f, -5000.0f, -50.0f));
	AGWM_LevelLatentFloor* LatentFloor = TestWorld.SpawnActor<AGWM_LevelLatentFloor>(FVector(8000.0f, -8000.0f, 1400.0f));
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	APlayerController* PC = TestWorld.SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("ShrineFloor"), ShrineFloor) || !TestNotNull(TEXT("LatentFloor"), LatentFloor) ||
		!TestNotNull(TEXT("Char"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;

	ShrineFloor->SetupBlock(FVector(10.0f, 10.0f, 1.0f), FLinearColor::Gray, false, true);
	LatentFloor->SetFloorActive(false);
	PC->Possess(Char);

	UGWM_MapPlayerProxyComponent* Proxy = Char->GetPlayerProxyComponent();
	UCharacterMovementComponent* CMC = Char->GetCharacterMovement();
	if (!TestNotNull(TEXT("Proxy"), Proxy) || !TestNotNull(TEXT("CMC"), CMC)) return false;
	Proxy->FastTravelCooldownSeconds = 0.0f;

	// 传送至有真实地面的离线烘焙圣殿
	Proxy->Server_RequestFastTravelById_Implementation(BakedShrine.StablePOIId);
	TestTrue(TEXT("Teleported to offline baked POI without runtime actor"),
		FVector::Dist2D(Char->GetActorLocation(), BakedShrine.WorldLocation) < 50.0f);
	TestNotEqual(TEXT("Grounded offline baked POI does not freeze"), CMC->MovementMode.GetValue(), MOVE_None);

	// 传送至无地面的延时高台 -> 触发 MOVE_None 悬停保护
	Proxy->Server_RequestFastTravelById_Implementation(BakedLatentPlatform.StablePOIId);
	TestEqual(TEXT("Missing ground triggers MOVE_None hover freeze"), CMC->MovementMode.GetValue(), MOVE_None);

	// 激活延时地板碰撞并驱动 TimerManager -> 自动贴地并恢复 MOVE_Walking
	LatentFloor->SetFloorActive(true);
	TestWorld.AdvanceTimeAndTickTimers(0.4f, 2);
	TestEqual(TEXT("Streamed ground restores MOVE_Walking"), CMC->MovementMode.GetValue(), MOVE_Walking);

	return true;
}

// ============================================================================
// 测试 18：60FPS 联机队友真实 Proxy 与 RemoteBot 插值/瞬移防过冲测试 (P1-53 Test 26 / P1-42)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone7_MultiplayerTeammateSmoothingTest,
	"GeneralWorldMap.Level.Zone7_MultiplayerTeammateSmoothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone7_MultiplayerTeammateSmoothingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	FGWM_MapBounds Bounds;
	Bounds.Center = FVector2D::ZeroVector;
	Bounds.Extent = FVector2D(10000.0f, 10000.0f);
	MapSub->SetMapBounds(Bounds);

	// 1. 真实 UGWM_MapPlayerProxyComponent 客户端远端平滑插值（ROLE_SimulatedProxy 且无本地 Pawn 相关性）
	AActor* RemoteStateActor = TestWorld.SpawnActor<AActor>();
	if (!TestNotNull(TEXT("RemoteStateActor"), RemoteStateActor)) return false;
	RemoteStateActor->SetRole(ROLE_SimulatedProxy);

	UGWM_MapPlayerProxyComponent* RemoteProxy = NewObject<UGWM_MapPlayerProxyComponent>(RemoteStateActor);
	if (!TestNotNull(TEXT("RemoteProxy"), RemoteProxy)) return false;
	RemoteProxy->PersistentPlayerId = FName(TEXT("RemoteTeammate_A"));
	RemoteStateActor->AddInstanceComponent(RemoteProxy);
	RemoteProxy->RegisterComponent();

	const FVector PosA(-6000.0f, -6000.0f, 0.0f);
	const FVector PosB(2000.0f, 2000.0f, 0.0f);
	const FVector2D UVA = MapSub->ConvertWorldToNormalized2D(PosA);
	const FVector2D UVB = MapSub->ConvertWorldToNormalized2D(PosB);

	RemoteProxy->TargetLocation = PosA;
	RemoteProxy->TargetYaw = 0.0f;
	RemoteProxy->OnRep_TargetLocation();
	RemoteProxy->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Initial display UV snaps to UVA"), RemoteProxy->GetDisplayNormalized2D().Equals(UVA, 0.001f));

	// 收到远端更新包 -> Tick 一步必须平滑过渡（严格介于 UVA 与 UVB 之间）
	RemoteProxy->TargetLocation = PosB;
	RemoteProxy->TargetYaw = 90.0f;
	RemoteProxy->OnRep_TargetLocation();
	RemoteProxy->TickComponent(0.05f, LEVELTICK_All, nullptr);

	const FVector2D MidUV = RemoteProxy->GetDisplayNormalized2D();
	const float MidYaw = RemoteProxy->GetDisplayYaw();
	TestTrue(TEXT("Proxy DisplayUV advances strictly towards UVB (X)"),
		FMath::IsWithin(MidUV.X, FMath::Min(UVA.X, UVB.X) + 0.001, FMath::Max(UVA.X, UVB.X) - 0.001));
	TestTrue(TEXT("Proxy DisplayUV advances strictly towards UVB (Y)"),
		FMath::IsWithin(MidUV.Y, FMath::Min(UVA.Y, UVB.Y) + 0.001, FMath::Max(UVA.Y, UVB.Y) - 0.001));
	TestTrue(TEXT("Proxy DisplayYaw advances strictly between 0 and 90"), MidYaw > 1.0f && MidYaw < 89.0f);

	// 持续步进收敛至目标
	for (int32 i = 0; i < 40; ++i) RemoteProxy->TickComponent(0.05f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Proxy DisplayUV converges to UVB"), RemoteProxy->GetDisplayNormalized2D().Equals(UVB, 0.01f));
	TestTrue(TEXT("Proxy DisplayYaw converges to 90"), FMath::IsNearlyEqual(RemoteProxy->GetDisplayYaw(), 90.0f, 1.0f));

	// 关闭远程插值开关 -> 立即跳变对齐无延迟
	{
		FGWM_FeatureConfig InstantCfg = UGWM_MapSettings::GetActiveConfig();
		InstantCfg.bEnableRemotePlayerInterpolation = false;
		FGWM_ScopedFeatureConfigOverride InstantOverride(InstantCfg);

		RemoteProxy->TargetLocation = PosA;
		RemoteProxy->TargetYaw = 180.0f;
		RemoteProxy->OnRep_TargetLocation();
		RemoteProxy->TickComponent(0.016f, LEVELTICK_All, nullptr);
		TestTrue(TEXT("Instant mode snaps DisplayUV immediately"), RemoteProxy->GetDisplayNormalized2D().Equals(UVA, 0.001f));
		TestTrue(TEXT("Instant mode snaps DisplayYaw immediately"), FMath::IsNearlyEqual(RemoteProxy->GetDisplayYaw(), 180.0f, 0.5f));
	}

	// 2. 真实 AGWM_LevelRemoteBotPawn 客户端 PostNetReceiveLocationAndRotation + 瞬移拉回零速度防过冲 (P1-42)
	AGWM_LevelRemoteBotPawn* ClientBot = TestWorld.SpawnActor<AGWM_LevelRemoteBotPawn>(FVector(0.0f, -6500.0f, 100.0f));
	if (!TestNotNull(TEXT("ClientBot"), ClientBot)) return false;
	ClientBot->SetRole(ROLE_SimulatedProxy);

	auto SimulateNetLocationPacket = [ClientBot](const FVector& TargetLoc)
	{
		FRepMovement RepMove = ClientBot->GetReplicatedMovement();
		RepMove.Location = TargetLoc;
		ClientBot->SetReplicatedMovement(RepMove);
		ClientBot->PostNetReceiveLocationAndRotation();
	};

	TestWorld.AdvanceTimeAndTickTimers(0.05f, 1);
	const FVector NetLoc0(0.0f, -6500.0f, 100.0f);
	SimulateNetLocationPacket(NetLoc0);
	TestTrue(TEXT("ClientBot snaps on first net packet"), ClientBot->GetActorLocation().Equals(NetLoc0, 1.0f));

	// 常规 50ms 小步位移 (150cm < 350cm 瞬移阈值)：平滑插值（且建立非零 NetEstimatedVelocity）
	TestWorld.AdvanceTimeAndTickTimers(0.05f, 1);
	const FVector NetLoc1(150.0f, -6500.0f, 100.0f);
	SimulateNetLocationPacket(NetLoc1);
	TestTrue(TEXT("PostNetReceive keeps previous smoothed location before Tick"), ClientBot->GetActorLocation().Equals(NetLoc0, 1.0f));

	ClientBot->Tick(0.02f);
	const float SmoothedX = ClientBot->GetActorLocation().X;
	TestTrue(TEXT("ClientBot smoothly interpolates between 0 and 150"), SmoothedX > 1.0f && SmoothedX < 150.0f);

	// 读档大距离瞬移 (> 350cm)：必须直接贴合且清零 NetEstimatedVelocity，后续 Tick 绝不发生过冲
	TestWorld.AdvanceTimeAndTickTimers(0.05f, 1);
	const FVector SnapLoc(2500.0f, -6500.0f, 100.0f);
	SimulateNetLocationPacket(SnapLoc);
	TestTrue(TEXT("ClientBot immediately snaps on >350cm teleport"), ClientBot->GetActorLocation().Equals(SnapLoc, 1.0f));

	TestWorld.AdvanceTimeAndTickTimers(0.05f, 1);
	ClientBot->Tick(0.05f);
	TestTrue(TEXT("P1-42: No velocity overshoot after teleport snap"), ClientBot->GetActorLocation().Equals(SnapLoc, 1.0f));

	return true;
}

// ============================================================================
// 测试 19：自定义标记 5 项防作弊守卫与本地隐藏 vs 服务端删除测试 (Zone 7)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone7_CustomMarkerAntiCheatAndOwnershipTest,
	"GeneralWorldMap.Level.Zone7_CustomMarkerAntiCheatAndOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone7_CustomMarkerAntiCheatAndOwnershipTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(TestWorld.Get());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->CustomMarkerOptions.Reset();
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Chest);
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(12000.0f, 12000.0f);
	DataAsset->UpdateBakedPOIsNormalized2D();
	MapSub->SetMapDataAsset(DataAsset);

	AActor* OwnerActor = TestWorld.SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor"), OwnerActor)) return false;
	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerActor);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->PersistentPlayerId = FName(TEXT("LocalPlayer_Alice"));
	OwnerActor->AddInstanceComponent(Proxy);
	Proxy->RegisterComponent();

	Proxy->CustomMarkers.Reset();
	Proxy->CustomMarkerAddCooldownSeconds = 0.25f;
	Proxy->CustomMarkerDuplicateDistanceUV = 0.005f;
	Proxy->MaxCustomMarkersPerPlayer = 64;

	// Check 1: 冷却拦截
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.2f, 0.2f), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("Marker 1 added"), Proxy->CustomMarkers.Num(), 1);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.4f, 0.4f), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("Marker 2 rejected by 0.25s cooldown"), Proxy->CustomMarkers.Num(), 1);

	// Check 2: 重复距离拦截
	Proxy->CustomMarkerAddCooldownSeconds = 0.0f;
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.2001f, 0.2001f), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("Marker within 0.005 UV rejected as duplicate"), Proxy->CustomMarkers.Num(), 1);

	// Check 3: 越界与 NaN 拦截
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(-0.1f, 0.5f), GWM_Tags::Map::POI::Shop);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.5f, 1.2f), GWM_Tags::Map::POI::Shop);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(std::numeric_limits<double>::quiet_NaN(), 0.5), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("Out-of-bounds and NaN markers rejected"), Proxy->CustomMarkers.Num(), 1);

	// Check 4: 白名单拦截
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.8f, 0.8f), GWM_Tags::Map::POI::Town);
	TestEqual(TEXT("Non-whitelisted marker tag rejected"), Proxy->CustomMarkers.Num(), 1);

	// Check 5: 64 上限拦截
	Proxy->CustomMarkers.Reset();
	for (int32 i = 0; i < 64; ++i)
	{
		FGWM_CustomMarker Marker;
		Marker.MarkerID = FGuid::NewGuid();
		Marker.Normalized2D = FVector2D(0.01f * (i % 10), 0.01f * (i / 10));
		Marker.IconTag = GWM_Tags::Map::POI::Shop;
		Marker.OwnerPersistentId = Proxy->GetResolvedPlayerPersistentId();
		Proxy->CustomMarkers.Add(Marker);
	}
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.9f, 0.9f), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("65th marker rejected by 64-marker cap"), Proxy->CustomMarkers.Num(), 64);

	// Check 6: 归属删除 vs 他人本地隐藏
	const FGuid OwnedMarkerId = Proxy->CustomMarkers[0].MarkerID;
	Proxy->Server_RemoveCustomMarker_Implementation(OwnedMarkerId);
	TestEqual(TEXT("Owned marker removed by server"), Proxy->CustomMarkers.Num(), 63);

	FGWM_CustomMarker TeammateMarker;
	TeammateMarker.MarkerID = FGuid::NewGuid();
	TeammateMarker.OwnerPersistentId = FName(TEXT("RemoteTeammate_Bob"));
	TeammateMarker.Normalized2D = FVector2D(0.5f, 0.5f);
	TeammateMarker.IconTag = GWM_Tags::Map::POI::Shop;
	Proxy->CustomMarkers.Add(TeammateMarker);

	Proxy->Server_RemoveCustomMarker_Implementation(TeammateMarker.MarkerID);
	TestTrue(TEXT("Teammate marker NOT deleted by foreign player"),
		Proxy->CustomMarkers.ContainsByPredicate([TeammateMarker](const FGWM_CustomMarker& M) { return M.MarkerID == TeammateMarker.MarkerID; }));

	MapSub->RegisterPlayerProxy(Proxy);
	TestTrue(TEXT("Teammate marker initially visible in MapSub"),
		MapSub->GetAllVisibleCustomMarkers().ContainsByPredicate([TeammateMarker](const FGWM_CustomMarker& M) { return M.MarkerID == TeammateMarker.MarkerID; }));

	MapSub->HideCustomMarkerLocally(TeammateMarker.MarkerID);
	TestFalse(TEXT("Teammate marker hidden locally from MapSub"),
		MapSub->GetAllVisibleCustomMarkers().ContainsByPredicate([TeammateMarker](const FGWM_CustomMarker& M) { return M.MarkerID == TeammateMarker.MarkerID; }));

	return true;
}

// ============================================================================
// 测试 20：SaveGame InitialSyncEpoch 静默同步与新区域广播测试 (Zone 7)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelZone7_SaveGameEpochSilentSyncTest,
	"GeneralWorldMap.Level.Zone7_SaveGameEpochSilentSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelZone7_SaveGameEpochSilentSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AActor* OwnerActor = TestWorld.SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor"), OwnerActor)) return false;
	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerActor);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	OwnerActor->AddInstanceComponent(Proxy);
	Proxy->RegisterComponent();

	int32 BroadcastCount = 0;
	Proxy->OnRegionUnlockedForOwnerNative.AddLambda([&BroadcastCount](FGameplayTag)
	{
		BroadcastCount++;
	});

	// 1. 模拟读档静默同步
	Proxy->ReplaceUnlockedRegionsAuthority({ GWM_Tags::Map::Region::MainIsland.GetTag(), GWM_Tags::Map::Region::SnowMountain.GetTag() }, true);
	TestEqual(TEXT("Silent sync suppresses discovery broadcasts on load"), BroadcastCount, 0);

	// 2. 运行时新区域解锁正常广播
	Proxy->UnlockRegionForOwner(GWM_Tags::Map::Region::Ruins.GetTag());
	TestEqual(TEXT("Runtime new region discovery triggers broadcast"), BroadcastCount, 1);

	return true;
}

// ============================================================================
// 测试 21：交互台动作类型覆盖、Save/Load 零磁盘残留与有效 PC 状态机验证 (P1-51 / P1-53 Test 31)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelPedestalActionExecutionTest,
	"GeneralWorldMap.Level.PedestalActionExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelPedestalActionExecutionTest::RunTest(const FString& Parameters)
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

	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(100.0f, 100.0f, 100.0f));
	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	if (!TestNotNull(TEXT("Char"), Char) || !TestNotNull(TEXT("PC"), PC)) return false;
	TestWorld.AttachLocalPlayer(PC);
	PC->Possess(Char);

	UGWM_MapPlayerProxyComponent* Proxy = Char->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->PersistentPlayerId = FName(TEXT("PedestalTestPlayer"));
	MapSub->RegisterPlayerProxy(Proxy);

	AGWM_LevelInteractPedestal* Pedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(100.0f, 100.0f, 0.0f));
	if (!TestNotNull(TEXT("Pedestal"), Pedestal)) return false;

	// 1. 默认动作类型
	TestEqual(TEXT("Default ActionType is OpenControlCenter"), Pedestal->ActionType, EGWM_PedestalActionType::OpenControlCenter);

	// 2. TriggerLateBossSpawn（Wave 1 已迁移至独立 GWM_LevelTags::Map::POI::LateBossStage）
	Pedestal->SetActionType(EGWM_PedestalActionType::TriggerLateBossSpawn);
	Pedestal->OnInteract(PC);
	TestTrue(TEXT("bLateBossQuestActive set true"), Pedestal->bLateBossQuestActive);
	TestEqual(TEXT("LateBossStage quest registered in QuestSub"),
		QuestSub->GetQuestNumber(GWM_LevelTags::Map::POI::LateBossStage.GetTag()), 1);

	// 3. SaveSlot -> DirtyState -> LoadSlot 完整闭环断言
	Proxy->ReplaceUnlockedRegionsAuthority({ GWM_Tags::Map::Region::MainIsland.GetTag() }, true);
	MapSub->ReplaceUnlockedRegions({ GWM_Tags::Map::Region::MainIsland.GetTag() });

	Pedestal->SetActionType(EGWM_PedestalActionType::SaveSlot);
	Pedestal->OnInteract(PC);
	TestTrue(TEXT("GWM_QASlot saved to disk during test"), UGameplayStatics::DoesSaveGameExist(TEXT("GWM_QASlot"), 0));

	Pedestal->SetActionType(EGWM_PedestalActionType::DirtyState);
	Pedestal->OnInteract(PC);
	TestTrue(TEXT("SnowMountain unlocked on Proxy after DirtyState"), Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));
	TestTrue(TEXT("SnowMountain unlocked in MapSub after DirtyState"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain.GetTag()));

	Pedestal->SetActionType(EGWM_PedestalActionType::LoadSlot);
	Pedestal->OnInteract(PC);
	TestFalse(TEXT("SnowMountain removed from Proxy after LoadSlot"), Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain.GetTag()));
	TestFalse(TEXT("SnowMountain removed from MapSub after LoadSlot"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain.GetTag()));
	TestTrue(TEXT("MainIsland preserved on Proxy after LoadSlot"), Proxy->HasUnlockedRegion(GWM_Tags::Map::Region::MainIsland.GetTag()));

	// 4. FSM_Active45m 传入有效 PC 并严格断言追踪状态与目标 ID
	Pedestal->SetActionType(EGWM_PedestalActionType::FSM_Active45m);
	Pedestal->OnInteract(PC);
	TestEqual(TEXT("FSM_Active45m transitions TrackingSub to Active"),
		static_cast<int32>(TrackingSub->GetTrackingState()), static_cast<int32>(EGWM_TrackingTargetState::Active));
	TestEqual(TEXT("FSM_Active45m binds 45m beacon StableId"),
		TrackingSub->GetPrimaryTargetId().StableId, FGuid(0xBEAC0045, 0, 0, 1));

	return true;
}

// ============================================================================
// 测试 22：离线烘焙 POI 切换销毁与重建生命周期测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelToggleBakedPOIActorLifecycleTest,
	"GeneralWorldMap.Level.ToggleBakedPOIActorLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelToggleBakedPOIActorLifecycleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	UGWM_MapManagerSubsystem* MapSub = TestWorld.Get()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	const FGuid ShrineStableId(0xBA5E0001, 0, 0, 1);
	const FVector ShrineLoc(8000.0f, -5500.0f, 0.0f);

	AGWM_LevelPOIActor* InitialShrine = TestWorld.SpawnActor<AGWM_LevelPOIActor>(ShrineLoc);
	if (!TestNotNull(TEXT("InitialShrine"), InitialShrine)) return false;

	InitialShrine->SetupPOI(
		GWM_Tags::Map::POI::Town,
		FText::FromString(TEXT("远古圣殿 (Ancient Shrine)")),
		GWM_Tags::Map::Region::MainIsland,
		0, true, true, 500.0f, 0.0f, 0.0f, ShrineStableId);

	TestNotNull(TEXT("POI found in MapSub initially"), MapSub->FindPOIByStableId(ShrineStableId));

	AGWM_LevelInteractPedestal* Pedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(8000.0f, -5000.0f, 0.0f));
	if (!TestNotNull(TEXT("Pedestal"), Pedestal)) return false;
	Pedestal->SetActionType(EGWM_PedestalActionType::ToggleBakedPOIActor);

	Pedestal->OnInteract(nullptr);
	TestNull(TEXT("POI unregistered from MapSub after destroy"), MapSub->FindPOIByStableId(ShrineStableId));

	Pedestal->OnInteract(nullptr);
	TestNotNull(TEXT("POI re-registered in MapSub after respawn"), MapSub->FindPOIByStableId(ShrineStableId));

	return true;
}

// ============================================================================
// 测试 23：AGWM_LevelPlayerController Server RPC 路由执行验证 (P1-55 零硬编码 Tag)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelPlayerControllerServerRPCTest,
	"GeneralWorldMap.Level.PlayerControllerServerRPCs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelPlayerControllerServerRPCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld created"), TestWorld.Get())) return false;

	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector(0.0f, 0.0f, 100.0f));
	if (!TestNotNull(TEXT("PlayerController spawned"), PC) || !TestNotNull(TEXT("Character spawned"), Char)) return false;

	PC->Possess(Char);
	TestTrue(TEXT("Pawn possessed by PC"), PC->GetPawn() == Char);

	UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("PlayerController resolves PlayerProxyComponent"), Proxy)) return false;

	// 1. Server_TeleportPlayerTo
	const FVector TargetLoc(1234.0f, 5678.0f, 200.0f);
	PC->Server_TeleportPlayerTo(TargetLoc, FRotator(0.0f, 45.0f, 0.0f));
	TestTrue(TEXT("Teleport location matches"), Char->GetActorLocation().Equals(TargetLoc, 1.0f));

	// 2. Server_SetFastTravelCooldown
	PC->Server_SetFastTravelCooldown(18.5f);
	TestEqual(TEXT("Proxy cooldown updated to 18.5s"), Proxy->FastTravelCooldownSeconds, 18.5f);

	// 3. Server_SpawnTeammateBot
	PC->Server_SpawnTeammateBot();
	bool bFoundSpawnedBot = false;
	for (TActorIterator<AGWM_LevelRemoteBotPawn> It(TestWorld.Get()); It; ++It)
	{
		bFoundSpawnedBot = true;
		TestTrue(TEXT("Spawned Bot has bReplicates"), It->GetIsReplicated());
		TestTrue(TEXT("Spawned Bot has bAlwaysRelevant"), It->bAlwaysRelevant);
		break;
	}
	TestTrue(TEXT("Server_SpawnTeammateBot spawned replicated bot"), bFoundSpawnedBot);

	// 4. Server_TriggerDynamicNPCSpawn（使用 GWM_LevelTags::Map::POI::BossLate）
	PC->Server_TriggerDynamicNPCSpawn();
	bool bFoundBoss = false;
	for (TActorIterator<AGWM_LevelTargetDummy> It(TestWorld.Get()); It; ++It)
	{
		if (It->TargetTag == GWM_LevelTags::Map::POI::BossLate.GetTag())
		{
			bFoundBoss = true;
			TestTrue(TEXT("Boss has bReplicates"), It->GetIsReplicated());
			break;
		}
	}
	TestTrue(TEXT("Server_TriggerDynamicNPCSpawn spawned late boss"), bFoundBoss);

	// 5. Server_Spawn50ClusterDummies
	PC->Server_Spawn50ClusterDummies();
	int32 ClusterDummyCount = 0;
	for (TActorIterator<AGWM_LevelPOIActor> It(TestWorld.Get()); It; ++It) ClusterDummyCount++;
	TestEqual(TEXT("Spawned exactly 50 cluster dummies"), ClusterDummyCount, 50);

	return true;
}

// ============================================================================
// 测试 24：AGWM_LevelPlayerController 迷雾解锁与重置 RPC 及 Epoch 同步测试
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelPlayerControllerRegionUnlockEpochTest,
	"GeneralWorldMap.Level.PlayerControllerRegionUnlockAndEpochSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelPlayerControllerRegionUnlockEpochTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld created"), TestWorld.Get())) return false;

	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>();
	if (!TestNotNull(TEXT("PlayerController"), PC) || !TestNotNull(TEXT("Character"), Char)) return false;

	PC->Possess(Char);
	UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("Proxy exists"), Proxy)) return false;

	int32 NativeBroadcastCount = 0;
	Proxy->OnRegionUnlockedForOwnerNative.AddLambda([&NativeBroadcastCount](FGameplayTag)
	{
		NativeBroadcastCount++;
	});

	const FGameplayTag SnowTag = GWM_Tags::Map::Region::SnowMountain.GetTag();
	const FGameplayTag RuinsTag = GWM_Tags::Map::Region::Ruins.GetTag();

	PC->Server_UnlockRegion(SnowTag);
	TestTrue(TEXT("Proxy has SnowMountain unlocked"), Proxy->HasUnlockedRegion(SnowTag));
	TestEqual(TEXT("Native broadcast fired once for SnowMountain"), NativeBroadcastCount, 1);

	PC->Server_UnlockRegion(RuinsTag);
	TestTrue(TEXT("Proxy has Ruins unlocked"), Proxy->HasUnlockedRegion(RuinsTag));
	TestEqual(TEXT("Native broadcast fired twice"), NativeBroadcastCount, 2);

	PC->Server_UnlockRegion(SnowTag);
	TestEqual(TEXT("Duplicate unlock does not re-broadcast"), NativeBroadcastCount, 2);

	const int32 PreviousEpoch = Proxy->InitialSyncEpoch;
	PC->Server_ResetAllRegions();

	TestTrue(TEXT("UnlockedRegions is empty after Reset"), Proxy->UnlockedRegions.IsEmpty());
	TestFalse(TEXT("SnowMountain is no longer unlocked"), Proxy->HasUnlockedRegion(SnowTag));
	TestFalse(TEXT("Ruins is no longer unlocked"), Proxy->HasUnlockedRegion(RuinsTag));
	TestEqual(TEXT("InitialSyncRegionCount reset to 0"), Proxy->InitialSyncRegionCount, 0);
	TestEqual(TEXT("InitialSyncEpoch incremented"), static_cast<int32>(Proxy->InitialSyncEpoch), PreviousEpoch + 1);

	PC->Server_UnlockRegion(SnowTag);
	TestTrue(TEXT("SnowMountain can be re-unlocked after reset"), Proxy->HasUnlockedRegion(SnowTag));
	TestEqual(TEXT("Re-unlock fires broadcast after reset"), NativeBroadcastCount, 3);

	return true;
}

// ============================================================================
// 测试 25：Server RPC 安全、数值边界、命名空间、距离校验与防 DoS 冷却回收回归 (P0-05)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelServerRPCSecurityAndRateLimitTest,
	"GeneralWorldMap.Level.Regression.ServerRPCSecurityAndRateLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelServerRPCSecurityAndRateLimitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_LevelTest::FScopedLevelTestWorld TestWorld;
	if (!TestNotNull(TEXT("TestWorld"), TestWorld.Get())) return false;

	AGWM_LevelPlayerController* PC = TestWorld.SpawnActor<AGWM_LevelPlayerController>();
	AGWM_LevelCharacter* Char = TestWorld.SpawnActor<AGWM_LevelCharacter>(FVector::ZeroVector);
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Char"), Char)) return false;
	PC->Possess(Char);

	UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent();
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;

	// 1. Server_Interact 校验与超距 (>500cm) 拒绝
	AGWM_LevelTargetDummy* FarDummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(1200.0f, 0.0f, 0.0f));
	AGWM_LevelTargetDummy* NearDummy = TestWorld.SpawnActor<AGWM_LevelTargetDummy>(FVector(250.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("FarDummy"), FarDummy) || !TestNotNull(TEXT("NearDummy"), NearDummy)) return false;

	TestTrue(TEXT("Server_Interact_Validate accepts actor pointer"), PC->Server_Interact_Validate(FarDummy));
	FarDummy->bTargetActive = true;
	PC->Server_Interact_Implementation(FarDummy);
	TestTrue(TEXT("P0-05: Server_Interact rejects dummy beyond 500cm"), FarDummy->bTargetActive);

	NearDummy->bTargetActive = true;
	PC->Server_Interact_Implementation(NearDummy);
	TestFalse(TEXT("Server_Interact toggles dummy within 500cm"), NearDummy->bTargetActive);

	// 2. Server_ExecutePedestalAction 拒绝越界枚举、超距与篡改基座类型
	AGWM_LevelInteractPedestal* NearPedestal = TestWorld.SpawnActor<AGWM_LevelInteractPedestal>(FVector(200.0f, 0.0f, 0.0f));
	if (!TestNotNull(TEXT("NearPedestal"), NearPedestal)) return false;
	NearPedestal->SetActionType(EGWM_PedestalActionType::DirtyState);

	TestFalse(TEXT("Server_ExecutePedestalAction_Validate rejects invalid enum"),
		PC->Server_ExecutePedestalAction_Validate(NearPedestal, static_cast<EGWM_PedestalActionType>(255)));

	// 尝试用不匹配 ActionType 远程篡改 DirtyState 基座为 SaveSlot -> 必须拒绝且不修改 ActionType
	PC->Server_ExecutePedestalAction_Implementation(NearPedestal, EGWM_PedestalActionType::SaveSlot);
	TestEqual(TEXT("Pedestal ActionType NOT tampered by mismatched RPC"),
		NearPedestal->GetActionType(), EGWM_PedestalActionType::DirtyState);

	// 3. Server_SetMovementSpeedMultiplier & Server_SetMaxWalkSpeed 拦截负值/超大值/NaN/Inf
	const float QuietNaN = std::numeric_limits<float>::quiet_NaN();
	const float PosInf = std::numeric_limits<float>::infinity();

	TestFalse(TEXT("SpeedMultiplier Validate rejects negative (-1.0)"), Char->Server_SetMovementSpeedMultiplier_Validate(-1.0f));
	TestFalse(TEXT("SpeedMultiplier Validate rejects zero (0.0)"), Char->Server_SetMovementSpeedMultiplier_Validate(0.0f));
	TestFalse(TEXT("SpeedMultiplier Validate rejects huge (1000.0)"), Char->Server_SetMovementSpeedMultiplier_Validate(1000.0f));
	TestFalse(TEXT("SpeedMultiplier Validate rejects NaN"), Char->Server_SetMovementSpeedMultiplier_Validate(QuietNaN));
	TestFalse(TEXT("SpeedMultiplier Validate rejects +Inf"), Char->Server_SetMovementSpeedMultiplier_Validate(PosInf));
	TestTrue(TEXT("SpeedMultiplier Validate accepts valid 2.5x"), Char->Server_SetMovementSpeedMultiplier_Validate(2.5f));

	TestFalse(TEXT("MaxWalkSpeed Validate rejects negative (-500.0)"), Char->Server_SetMaxWalkSpeed_Validate(-500.0f));
	TestFalse(TEXT("MaxWalkSpeed Validate rejects huge (999999.0)"), Char->Server_SetMaxWalkSpeed_Validate(999999.0f));
	TestFalse(TEXT("MaxWalkSpeed Validate rejects NaN"), Char->Server_SetMaxWalkSpeed_Validate(QuietNaN));
	TestFalse(TEXT("MaxWalkSpeed Validate rejects +Inf"), Char->Server_SetMaxWalkSpeed_Validate(PosInf));
	TestTrue(TEXT("MaxWalkSpeed Validate accepts valid 2800.0"), Char->Server_SetMaxWalkSpeed_Validate(2800.0f));

	// 4. Server_UnlockRegion 拒绝非 Map.Region Tag 与空 Tag
	TestFalse(TEXT("UnlockRegion Validate rejects empty tag"), PC->Server_UnlockRegion_Validate(FGameplayTag()));
	TestFalse(TEXT("UnlockRegion Validate rejects non-Region POI tag"), PC->Server_UnlockRegion_Validate(GWM_Tags::Map::POI::Town.GetTag()));
	TestTrue(TEXT("UnlockRegion Validate accepts Map.Region.SnowMountain"), PC->Server_UnlockRegion_Validate(GWM_Tags::Map::Region::SnowMountain.GetTag()));

	PC->Server_UnlockRegion_Implementation(GWM_Tags::Map::POI::Town.GetTag());
	TestFalse(TEXT("UnlockRegion Implementation ignores non-Region POI tag"), Proxy->HasUnlockedRegion(GWM_Tags::Map::POI::Town.GetTag()));

	// 5. Server_SetFastTravelCooldown & Server_TeleportPlayerTo 数值范围校验
	TestFalse(TEXT("Cooldown Validate rejects negative"), PC->Server_SetFastTravelCooldown_Validate(-1.0f));
	TestFalse(TEXT("Cooldown Validate rejects > 60s"), PC->Server_SetFastTravelCooldown_Validate(120.0f));
	TestFalse(TEXT("Cooldown Validate rejects NaN"), PC->Server_SetFastTravelCooldown_Validate(QuietNaN));
	TestFalse(TEXT("Teleport Validate rejects NaN"), PC->Server_TeleportPlayerTo_Validate(FVector(QuietNaN, 0.0, 0.0), FRotator::ZeroRotator));
	TestFalse(TEXT("Teleport Validate rejects out-of-world coords"), PC->Server_TeleportPlayerTo_Validate(FVector(500000.0, 0.0, 0.0), FRotator::ZeroRotator));

	// 6. Server_Spawn50ClusterDummies 1.0s 冷却拦截与旧批次回收防 DoS
	auto CountActiveClusterBatch = [&TestWorld](TArray<AGWM_LevelPOIActor*>& OutActors)
	{
		OutActors.Reset();
		for (TActorIterator<AGWM_LevelPOIActor> It(TestWorld.Get()); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->ActorHasTag(FName(TEXT("GWM_ClusterDummyBatch"))))
			{
				OutActors.Add(*It);
			}
		}
	};

	PC->Server_Spawn50ClusterDummies_Implementation();
	TArray<AGWM_LevelPOIActor*> Batch1;
	CountActiveClusterBatch(Batch1);
	if (!TestEqual(TEXT("First spawn creates exactly 50 cluster dummies"), Batch1.Num(), 50)) return false;
	AGWM_LevelPOIActor* FirstBatchSample = Batch1[0];

	// 冷却期内 (< 1.0s) 连发：被拦截，不销毁也不翻倍
	PC->Server_Spawn50ClusterDummies_Implementation();
	TArray<AGWM_LevelPOIActor*> BatchDuringCooldown;
	CountActiveClusterBatch(BatchDuringCooldown);
	TestEqual(TEXT("Spam within 1.0s cooldown keeps exact count 50"), BatchDuringCooldown.Num(), 50);
	TestTrue(TEXT("Spam within 1.0s cooldown did not replace first batch"), BatchDuringCooldown.Contains(FirstBatchSample));

	// 冷却期后 (> 1.0s) 再次调用：回收旧 50 批次并重新生成 50 个（绝不堆积至 100）
	TestWorld.AdvanceTimeAndTickTimers(1.2f, 1);
	PC->Server_Spawn50ClusterDummies_Implementation();
	TArray<AGWM_LevelPOIActor*> Batch2;
	CountActiveClusterBatch(Batch2);
	TestEqual(TEXT("Post-cooldown respawn recycles old batch (total strictly 50, not 100)"), Batch2.Num(), 50);
	TestFalse(TEXT("Old batch sample was destroyed and replaced"), Batch2.Contains(FirstBatchSample));

	return true;
}

// ============================================================================
// 测试 26：DedicatedServer 零渲染路径守卫与字体工具拆分离线/运行时校验 (P1-46 / P1-49)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_LevelDedicatedServerGuardAndFontUtilsTest,
	"GeneralWorldMap.Level.Regression.DedicatedServerGuardAndFontUtils",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_LevelDedicatedServerGuardAndFontUtilsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. DedicatedServer 路径守卫（PIE 进程内 DedicatedServer 世界）
#if WITH_EDITOR
	{
		GWM_LevelTest::FScopedLevelTestWorld DSWorld(/*bCreateWorldContext*/ false, EWorldType::PIE, /*bInitActorsForPlay*/ false);
		if (!TestNotNull(TEXT("DSWorld"), DSWorld.Get())) return false;

		DSWorld.Get()->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
		DSWorld.Get()->InitializeActorsForPlay(FURL());
		DSWorld.Get()->BeginPlay();

		TestTrue(TEXT("DSWorld reports IsNetMode(NM_DedicatedServer)"), DSWorld.Get()->IsNetMode(NM_DedicatedServer));

		// P1-46: EnsureRuntimeMapDataAsset 在 DS 跳过全部程序化切片与笔刷纹理创建
		UGWM_MapDataAsset* DSAsset = AGWM_LevelGameMode::EnsureRuntimeMapDataAsset(DSWorld.Get());
		if (!TestNotNull(TEXT("DSAsset created on DedicatedServer"), DSAsset)) return false;
		TestEqual(TEXT("DSAsset still defines 4 tile logical configs"), DSAsset->MapTiles.Num(), 4);
		for (int32 i = 0; i < DSAsset->MapTiles.Num(); ++i)
		{
			TestNull(FString::Printf(TEXT("DS Tile %d skips texture creation"), i), DSAsset->MapTiles[i].TileTexture.Get());
		}
		TestNull(TEXT("DS skips PlayerArrowBrush texture"), DSAsset->PlayerArrowBrush.GetResourceObject());
		TestNull(TEXT("DS skips ClusterPOIBrush texture"), DSAsset->ClusterPOIBrush.GetResourceObject());
		TestNull(TEXT("DS skips DefaultPOIBrush texture"), DSAsset->DefaultPOIBrush.GetResourceObject());

		// P1-46: EnsureArenaLighting 在 DS 自动跳过，不创建任何光照/后处理 Actor
		AGWM_LevelArenaBuilder* DSBuilder = DSWorld.SpawnActor<AGWM_LevelArenaBuilder>();
		if (!TestNotNull(TEXT("DSBuilder"), DSBuilder)) return false;
		DSBuilder->EnsureArenaLighting();

		int32 DSLightActorCount = 0;
		for (TActorIterator<ADirectionalLight> It(DSWorld.Get()); It; ++It) ++DSLightActorCount;
		for (TActorIterator<ASkyLight> It(DSWorld.Get()); It; ++It) ++DSLightActorCount;
		for (TActorIterator<ASkyAtmosphere> It(DSWorld.Get()); It; ++It) ++DSLightActorCount;
		for (TActorIterator<AExponentialHeightFog> It(DSWorld.Get()); It; ++It) ++DSLightActorCount;
		for (TActorIterator<APostProcessVolume> It(DSWorld.Get()); It; ++It) ++DSLightActorCount;
		TestEqual(TEXT("DedicatedServer EnsureArenaLighting spawns 0 lighting/PPV actors"), DSLightActorCount, 0);

		// P1-49: FGWM_LevelFontUtils::ApplyChineseFont 在 DS 绝不创建 3D UWidgetComponent / RT
		AActor* DSLabelOwner = DSWorld.SpawnActor<AActor>();
		if (!TestNotNull(TEXT("DSLabelOwner"), DSLabelOwner)) return false;
		UTextRenderComponent* DSTextComp = NewObject<UTextRenderComponent>(DSLabelOwner);
		if (!TestNotNull(TEXT("DSTextComp"), DSTextComp)) return false;
		DSLabelOwner->SetRootComponent(DSTextComp);
		DSTextComp->RegisterComponent();
		DSTextComp->SetText(FText::FromString(TEXT("DS 测试文本")));

		FGWM_LevelFontUtils::ApplyChineseFont(DSTextComp, 24.0f, EHTA_Center, FColor::White);
		TestNull(TEXT("DedicatedServer ApplyChineseFont creates 0 UWidgetComponent"),
			DSLabelOwner->FindComponentByClass<UWidgetComponent>());
	}
#endif

	// 2. 非 DS 客户端字体拆分与手动重绘 3D WidgetComponent 配置校验 (P1-49)
	{
		GWM_LevelTest::FScopedLevelTestWorld ClientWorld;
		if (!TestNotNull(TEXT("ClientWorld"), ClientWorld.Get())) return false;

		// 严格校验 Offline SDF 字体与 Runtime Slate 字体隔离（绝不将 Offline 字体喂给 Slate）
		if (UFont* OfflineFont = FGWM_LevelFontUtils::GetOfflineTextRenderFont())
		{
			TestEqual(TEXT("OfflineTextRenderFont has EFontCacheType::Offline"),
				static_cast<int32>(OfflineFont->FontCacheType), static_cast<int32>(EFontCacheType::Offline));
		}
		if (UFont* RuntimeFont = FGWM_LevelFontUtils::GetRuntimeSlateChineseFont())
		{
			TestEqual(TEXT("RuntimeSlateChineseFont strictly has EFontCacheType::Runtime"),
				static_cast<int32>(RuntimeFont->FontCacheType), static_cast<int32>(EFontCacheType::Runtime));
		}

		AActor* ClientLabelOwner = ClientWorld.SpawnActor<AActor>();
		if (!TestNotNull(TEXT("ClientLabelOwner"), ClientLabelOwner)) return false;
		UTextRenderComponent* ClientTextComp = NewObject<UTextRenderComponent>(ClientLabelOwner);
		if (!TestNotNull(TEXT("ClientTextComp"), ClientTextComp)) return false;
		ClientLabelOwner->SetRootComponent(ClientTextComp);
		ClientTextComp->RegisterComponent();
		ClientTextComp->SetText(FText::FromString(TEXT("中文 3D 标签测试")));

		FGWM_LevelFontUtils::ApplyChineseFont(ClientTextComp, 24.0f, EHTA_Center, FColor::White);

		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
		{
			UWidgetComponent* CreatedWidgetComp = ClientLabelOwner->FindComponentByClass<UWidgetComponent>();
			if (!TestNotNull(TEXT("Client ApplyChineseFont attaches 3D UWidgetComponent"), CreatedWidgetComp)) return false;
			TestTrue(TEXT("3D WidgetComponent enables ManuallyRedraw (no per-frame RT redraw)"), CreatedWidgetComp->GetManuallyRedraw());
			TestFalse(TEXT("3D WidgetComponent disables TickWhenOffscreen"), CreatedWidgetComp->GetTickWhenOffscreen());
			TestTrue(TEXT("3D WidgetComponent enables DrawAtDesiredSize"), CreatedWidgetComp->GetDrawAtDesiredSize());
			TestTrue(TEXT("3D WidgetComponent DrawSize shrunk from 1800x600"),
				CreatedWidgetComp->GetDrawSize().X <= 1200.0f && CreatedWidgetComp->GetDrawSize().Y <= 256.0f);
		}

		FGWM_LevelFontUtils::SetChineseText(ClientTextComp, FText::FromString(TEXT("已更新文本")));
		TestEqual(TEXT("SetChineseText updates underlying TextRenderComponent"),
			ClientTextComp->Text.ToString(), FString(TEXT("已更新文本")));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
