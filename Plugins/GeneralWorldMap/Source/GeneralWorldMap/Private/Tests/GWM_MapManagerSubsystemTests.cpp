// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GWM_TestFixtures.h"
#include "Tests/GWM_MockQuestObjects.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_Tags.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "Engine/World.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "SaveGame/GWM_SaveGame.h"
#include "Settings/GWM_MapSettings.h"
#include "Settings/GWM_ConfigDataAsset.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPtr.h"
#include "UI/GWM_WorldMapWidget.h"

// ============================================================
// #1: UGWM_MapSettings::DefaultMapDataAsset 在 Initialize 时被自动加载
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerSubsystemMapSettingsTest,
	"GeneralWorldMap.MapManager.MapSettingsSeedsDataAssetOnInitialize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerSubsystemMapSettingsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1) 准备一个内存中的 UGWM_MapDataAsset，并通过 RAII 隔离 OverrideConfigAsset 后绑定到 Settings CDO 上。
	UGWM_MapDataAsset* TestAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage(), FName(TEXT("GWM_TestMapDataAsset")));
	if (!TestNotNull(TEXT("TestAsset"), TestAsset)) return false;

	TestAsset->GlobalMapBounds.Center = FVector2D(123.0f, 456.0f);
	TestAsset->GlobalMapBounds.Extent = FVector2D(789.0f, 999.0f);

	GWM_TestFixtures::FGWM_ScopedSettingsDefaultMapAsset ScopedSettings(TestAsset);

	// 2) 创建测试 World（不额外覆写运行期配置），自动触发子系统 Initialize -> 回退到 Settings 加载。
	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld(/*bInListenServer*/ false, /*bApplyCleanConfig*/ false);
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	// 3) 验证：子系统已经从 Settings 拿到 DataAsset。
	TestEqual(TEXT("MapDataAsset from Settings"), Subsystem->GetMapDataAsset(), TestAsset);

	return true;
}

// ============================================================
// #3: 远端 Proxy（非本地 PC 拥有）在 RegisterPlayerProxy 时不应污染 UnlockedRegions
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerSubsystemSyncRegionsTest,
	"GeneralWorldMap.MapManager.SyncUnlockedRegionsRejectsForeignProxy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerSubsystemSyncRegionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	// 准备一个孤儿 Proxy：不挂在任何本地 PC 的 PlayerState/Pawn 上。
	AActor* ProxyOwner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("ProxyOwner"), ProxyOwner)) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(ProxyOwner);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	// 模拟远端 Proxy 上有不属于本地玩家的解锁区域。
	const FGameplayTag ForeignTag = GWM_Tags::Map::Region::SnowMountain;
	Proxy->UnlockedRegions.Add(ForeignTag);

	// 测试 World 里没有本地 PC，IsProxyLocalPlayer 必返回 false。
	TestFalse(TEXT("Orphan proxy is NOT local"), Subsystem->IsProxyLocalPlayer(Proxy));

	// 触发 Sync：远端代理不得污染本地缓存。
	Subsystem->SyncUnlockedRegionsFromProxy(Proxy);

	TestFalse(TEXT("Subsystem cache not polluted by foreign proxy regions"),
		Subsystem->IsRegionUnlocked(ForeignTag));

	// 即便再走一次 RegisterPlayerProxy（注册时也会触发 Sync），同样不应污染。
	Subsystem->UnregisterPlayerProxy(Proxy);
	Subsystem->RegisterPlayerProxy(Proxy);
	TestFalse(TEXT("RegisterPlayerProxy on foreign proxy doesn't pollute"),
		Subsystem->IsRegionUnlocked(ForeignTag));

	// 而本地直接 UnlockRegion 仍然要走通。
	const FGameplayTag LocalTag = GWM_Tags::Map::Region::MainIsland;
	Subsystem->UnlockRegion(LocalTag);
	TestTrue(TEXT("Direct UnlockRegion is honored"), Subsystem->IsRegionUnlocked(LocalTag));

	return true;
}

// ============================================================
// 图标配置支持从具体 POI tag 向父级 tag fallback
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapDataAssetIconParentFallbackTest,
	"GeneralWorldMap.MapDataAsset.IconConfigParentFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapDataAssetIconParentFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_MapDataAsset* TestAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage(), FName(TEXT("GWM_TestIconFallbackDataAsset")));
	if (!TestNotNull(TEXT("TestAsset"), TestAsset)) return false;

	const FGameplayTag ParentTag = GWM_Tags::Map::POI::Root.GetTag();
	const FGameplayTag ChildTag = GWM_Tags::Map::POI::Shop.GetTag();
	if (!TestTrue(TEXT("Parent tag is valid"), ParentTag.IsValid()) || !TestTrue(TEXT("Child tag is valid"), ChildTag.IsValid())) return false;

	FGWM_POIIconConfig ParentConfig;
	ParentConfig.IconSize = FVector2D(77.0f, 55.0f);
	ParentConfig.IconColor = FLinearColor(0.2f, 0.4f, 0.6f, 1.0f);
	TestAsset->POIIconConfigs.Add(ParentTag, ParentConfig);

	const FGWM_POIIconConfig& ResolvedConfig = TestAsset->GetIconConfig(ChildTag);
	TestEqual(TEXT("Child tag falls back to parent icon size"), ResolvedConfig.IconSize, ParentConfig.IconSize);
	TestEqual(TEXT("Child tag falls back to parent icon color"), ResolvedConfig.IconColor, ParentConfig.IconColor);

	return true;
}

// ============================================================
// 本地 Proxy 归属判定未就绪时，进行 pending 并重试补偿同步
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerSubsystemSyncRegionsRetryTest,
	"GeneralWorldMap.MapManager.SyncUnlockedRegionsRetryOnReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerSubsystemSyncRegionsRetryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	// 1. 创建 PlayerState
	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState"), PS)) return false;

	// 2. 创建挂在 PS 上的 UGWM_MapPlayerProxyComponent
	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	// 3. 给 Proxy 添加一个测试解锁区域
	const FGameplayTag RegionTag = GWM_Tags::Map::Region::MainIsland;
	Proxy->UnlockedRegions.Add(RegionTag);

	// 4. 创建本地 PlayerController，但先不要绑定 PlayerState
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("MockLocalPlayer"), LocalPlayer)) return false;

	// 确保 PC 确实是 Local Controller
	if (!TestTrue(TEXT("Spawned PC is local"), PC->IsLocalController())) return false;

	// 5. 触发 Register，此时因为 PC->PlayerState 为空，IsProxyLocalPlayer 判定应为 false
	Subsystem->RegisterPlayerProxy(Proxy);

	// 区域不应该被同步解锁
	TestFalse(TEXT("Subsystem regions not unlocked yet (pending)"), Subsystem->IsRegionUnlocked(RegionTag));
	// 应该被记录在 PendingSyncProxies 中
	TestTrue(TEXT("Proxy is registered as pending sync"), Subsystem->PendingSyncProxies.Contains(Proxy));

	// 注销时必须移除 pending，避免已经 EndPlay / 切换归属的 proxy 后续继续重试同步旧状态
	Subsystem->UnregisterPlayerProxy(Proxy);
	TestFalse(TEXT("Unregister removes proxy from pending sync"), Subsystem->PendingSyncProxies.Contains(Proxy));
	TestFalse(TEXT("Unregister does not unlock stale region"), Subsystem->IsRegionUnlocked(RegionTag));

	// 重新注册，继续验证归属就绪后的补偿同步
	Subsystem->RegisterPlayerProxy(Proxy);
	TestTrue(TEXT("Proxy is pending again after re-register"), Subsystem->PendingSyncProxies.Contains(Proxy));

	// 6. 绑定 PlayerState 到 PlayerController
	PC->PlayerState = PS;
	PS->SetOwner(PC);
	TestTrue(TEXT("Proxy owner is local after PlayerState binding"), Subsystem->IsProxyLocalPlayer(Proxy));

	// 7. 手动触发 RetryPendingSyncs (模拟定时器 Tick)
	Subsystem->RetryPendingSyncs();

	// 验证已经成功收敛到 Proxy 的数组
	TestTrue(TEXT("Subsystem regions unlocked after retry"), Subsystem->IsRegionUnlocked(RegionTag));
	// 应该已经从 PendingSyncProxies 中移出
	TestFalse(TEXT("Proxy removed from pending sync after success"), Subsystem->PendingSyncProxies.Contains(Proxy));

	return true;
}

// ============================================================
// 注册和 BeginPlay 初始同步必须 replace 本地缓存，不能留下旧 region
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyInitialSyncReplacesLocalCacheTest,
	"GeneralWorldMap.MapManager.InitialProxySyncReplacesStaleLocalCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyInitialSyncReplacesLocalCacheTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	APlayerState* PS = World->SpawnActor<APlayerState>();
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerState"), PS) || !TestNotNull(TEXT("PlayerController"), PC)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("MockLocalPlayer"), LocalPlayer)) return false;

	PC->PlayerState = PS;
	PS->SetOwner(PC);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	const FGameplayTag KeptRegion = GWM_Tags::Map::Region::MainIsland;
	const FGameplayTag StaleRegion = GWM_Tags::Map::Region::SnowMountain;

	Subsystem->UnlockRegion(KeptRegion);
	Subsystem->UnlockRegion(StaleRegion);
	Proxy->UnlockedRegions.Reset();
	Proxy->UnlockedRegions.Add(KeptRegion);

	Subsystem->RegisterPlayerProxy(Proxy);
	TestTrue(TEXT("Register keeps authoritative region"), Subsystem->IsRegionUnlocked(KeptRegion));
	TestFalse(TEXT("Register prunes stale local region"), Subsystem->IsRegionUnlocked(StaleRegion));

	Subsystem->UnlockRegion(StaleRegion);
	TestTrue(TEXT("Local stale region re-seeded before BeginPlay helper"), Subsystem->IsRegionUnlocked(StaleRegion));

	Proxy->SyncUnlockedRegionsToLocalSubsystem();
	TestTrue(TEXT("BeginPlay helper keeps authoritative region"), Subsystem->IsRegionUnlocked(KeptRegion));
	TestFalse(TEXT("BeginPlay helper prunes stale local region"), Subsystem->IsRegionUnlocked(StaleRegion));

	return true;
}

// ============================================================
// #6: StablePOIId 校验、生命周期与重复注册防护测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerSubsystemStablePOITest,
	"GeneralWorldMap.MapManager.StablePOIRegistrationAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerSubsystemStablePOITest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	AddExpectedError(TEXT("Duplicate POI StableId"), EAutomationExpectedErrorFlags::Contains);

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	// 1. 空组件校验
	TestEqual(TEXT("Null component returns InvalidComponent"),
		Subsystem->RegisterPOI(nullptr), EGWM_POIRegisterResult::InvalidComponent);

	AActor* TestActorA = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActorA"), TestActorA)) return false;

	UGWM_MapPOIComponent* POI_A = NewObject<UGWM_MapPOIComponent>(TestActorA);
	if (!TestNotNull(TEXT("POI_A"), POI_A)) return false;
	POI_A->RegisterComponent();

	// 2. 缺少 POIType 校验
	POI_A->StablePOIId = FGuid::NewGuid();
	POI_A->POIType = FGameplayTag();
	TestEqual(TEXT("Empty POIType returns InvalidPOIType"),
		Subsystem->RegisterPOI(POI_A), EGWM_POIRegisterResult::InvalidPOIType);

	// 3. 正确注册
	POI_A->POIType = GWM_Tags::Map::POI::Shop;
	TestEqual(TEXT("Valid POI returns Success"),
		Subsystem->RegisterPOI(POI_A), EGWM_POIRegisterResult::Success);

	// 4. FindPOIByStableId 查询
	TestEqual(TEXT("FindPOIByStableId finds registered POI"),
		Subsystem->FindPOIByStableId(POI_A->StablePOIId), POI_A);

	// 5. 幂等重复注册同一组件
	TestEqual(TEXT("Re-registering same POI returns AlreadyRegistered"),
		Subsystem->RegisterPOI(POI_A), EGWM_POIRegisterResult::AlreadyRegistered);
	TestEqual(TEXT("No duplicate registered POIs"), Subsystem->GetAllRegisteredPOIs().Num(), 1);

	// 6. 另一个 Actor 使用相同 ID（冲突检测）
	AActor* TestActorB = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActorB"), TestActorB)) return false;

	UGWM_MapPOIComponent* POI_B = NewObject<UGWM_MapPOIComponent>(TestActorB);
	if (!TestNotNull(TEXT("POI_B"), POI_B)) return false;
	POI_B->RegisterComponent();
	POI_B->StablePOIId = POI_A->StablePOIId;
	POI_B->POIType = GWM_Tags::Map::POI::Merchant;
	TestEqual(TEXT("Duplicate ID on different Actor returns DuplicateId"),
		Subsystem->RegisterPOI(POI_B), EGWM_POIRegisterResult::DuplicateId);

	// 7. 正确注销
	TestTrue(TEXT("Unregister POI succeeds"), Subsystem->UnregisterPOI(POI_A));
	TestNull(TEXT("Unregistered POI cannot be found"), Subsystem->FindPOIByStableId(POI_A->StablePOIId));
	TestEqual(TEXT("Registered POI count is 0 after unregister"), Subsystem->GetAllRegisteredPOIs().Num(), 0);

	// 8. 悬挂指针清理验证：注册后直接销毁 Actor，再次查询与缓存重建不崩溃且自动清空
	POI_B->StablePOIId = FGuid::NewGuid();
	TestEqual(TEXT("Register POI_B succeeds"), Subsystem->RegisterPOI(POI_B), EGWM_POIRegisterResult::Success);
	TestEqual(TEXT("POI count is 1"), Subsystem->GetAllRegisteredPOIs().Num(), 1);

	TestActorB->Destroy();
	Subsystem->bRegisteredPOICacheDirty = true;
	TestEqual(TEXT("Destroyed actor POI purged from cache"), Subsystem->GetAllRegisteredPOIs().Num(), 0);

	TestActorA->Destroy();
	return true;
}

// ============================================================
// #7: VisibilityQuery 可见性纯查询逻辑测试（含 NaN 防御）
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_VisibilityQueryTest,
	"GeneralWorldMap.Query.VisibilityQueryEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_VisibilityQueryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	const FGameplayTag UnlockedTag = GWM_Tags::Map::Region::MainIsland;
	const FGameplayTag LockedTag = GWM_Tags::Map::Region::SnowMountain;

	FGWM_POIVisibilityContext Context;
	Context.UnlockedRegions = { UnlockedTag };

	// 1. 无区域限制的 POI（默认可见）
	Context.POIRegionTag = FGameplayTag();
	TestTrue(TEXT("Empty region POI is visible by default"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	// 2. 解锁区域的 POI -> 可见
	Context.POIRegionTag = UnlockedTag;
	TestTrue(TEXT("Unlocked region POI is visible"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	// 3. 未解锁区域的 POI -> 隐藏
	Context.POIRegionTag = LockedTag;
	TestFalse(TEXT("Locked region POI is hidden"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	// 4. 未解锁但配置常显的 POI -> 可见
	Context.bShowWhenUnrevealed = true;
	TestTrue(TEXT("Locked region POI with bShowWhenUnrevealed is visible"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	// 5. 距离裁剪测试
	Context.bShowWhenUnrevealed = false;
	Context.POIRegionTag = UnlockedTag;
	Context.POILocation = FVector(0.0f, 0.0f, 0.0f);
	Context.ObserverLocation = FVector(1000.0f, 0.0f, 0.0f);
	Context.MaxVisibleDistance = 500.0f;
	TestFalse(TEXT("POI beyond MaxVisibleDistance is culled"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	Context.MaxVisibleDistance = 1500.0f;
	TestTrue(TEXT("POI within MaxVisibleDistance is visible"), UGWM_VisibilityQuery::EvaluateVisibility(Context));

	// 6. NaN 坐标防御（P2-16）：非法坐标不得被放行判为可见
	const double NaNVal = FMath::Sqrt(-1.0);
	FGWM_POIVisibilityContext NaNPOICtx = Context;
	NaNPOICtx.POILocation = FVector(NaNVal, 0.0, 0.0);
	TestFalse(TEXT("NaN POILocation is rejected as not visible"), UGWM_VisibilityQuery::EvaluateVisibility(NaNPOICtx));

	FGWM_POIVisibilityContext NaNObserverCtx = Context;
	NaNObserverCtx.ObserverLocation = FVector(0.0, NaNVal, 0.0);
	TestFalse(TEXT("NaN ObserverLocation is rejected as not visible"), UGWM_VisibilityQuery::EvaluateVisibility(NaNObserverCtx));

	return true;
}

// ============================================================
// #8: MapDataAsset 校验与 MapId / SchemaVersion 验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapDataAssetValidationTest,
	"GeneralWorldMap.MapDataAsset.ValidationAndMapId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapDataAssetValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;

	TestEqual(TEXT("Default SchemaVersion is 1"), DataAsset->SchemaVersion, 1);

	// 1. 未配置时的校验失败检查（Bounds 范围为 0）
	DataAsset->GlobalMapBounds.Extent = FVector2D::ZeroVector;
	TArray<FString> Errors;
	TestFalse(TEXT("Invalid bounds fails validation"), DataAsset->ValidateDataAsset(Errors));
	TestTrue(TEXT("Error list is not empty"), Errors.Num() > 0);

	// 2. 配置合法 Bounds 与切片
	DataAsset->GlobalMapBounds.Extent = FVector2D(50000.0f, 50000.0f);
	FGWM_MapTileConfig ValidTile;
	ValidTile.WorldExtent = FVector2D(25000.0f, 25000.0f);
	ValidTile.TileTexture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
	DataAsset->MapTiles.Add(ValidTile);

	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Merchant);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);

	TestTrue(TEXT("Valid DataAsset passes validation"), DataAsset->ValidateDataAsset(Errors));

	// 3. 重复自定义标记检测
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	TestFalse(TEXT("Duplicate custom marker fails validation"), DataAsset->ValidateDataAsset(Errors));

	return true;
}

// ============================================================
// 快速传送安全校验与落地点执行验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapManagerFastTravelTest,
	"GeneralWorldMap.MapManager.FastTravelValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapManagerFastTravelTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PC->Possess(Pawn);
	Pawn->SetActorLocation(FVector(0.0f, 0.0f, 0.0f));

	// 1. 创建不可传送的 POI
	AActor* POIActor1 = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("POIActor1"), POIActor1)) return false;
	USceneComponent* POIRoot1 = NewObject<USceneComponent>(POIActor1);
	POIActor1->SetRootComponent(POIRoot1);
	POIRoot1->RegisterComponent();
	UGWM_MapPOIComponent* POIComp1 = NewObject<UGWM_MapPOIComponent>(POIActor1);
	POIComp1->StablePOIId = FGuid::NewGuid();
	POIComp1->POIType = GWM_Tags::Map::POI::Town;
	POIComp1->bCanFastTravel = false;
	POIActor1->AddInstanceComponent(POIComp1);
	POIActor1->SetActorLocation(FVector(1000.0f, 1000.0f, 0.0f));
	Subsystem->RegisterPOI(POIComp1);

	TestFalse(TEXT("Cannot teleport to POI with bCanFastTravel=false"), Subsystem->RequestFastTravelToPOI(PC, POIComp1->GetStablePOIId()));

	// 2. 创建允许传送的 POI（处于已解锁或常显区域）
	AActor* POIActor2 = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("POIActor2"), POIActor2)) return false;
	USceneComponent* POIRoot2 = NewObject<USceneComponent>(POIActor2);
	POIActor2->SetRootComponent(POIRoot2);
	POIRoot2->RegisterComponent();
	UGWM_MapPOIComponent* POIComp2 = NewObject<UGWM_MapPOIComponent>(POIActor2);
	POIComp2->StablePOIId = FGuid::NewGuid();
	POIComp2->POIType = GWM_Tags::Map::POI::Town;
	POIComp2->bCanFastTravel = true;
	POIComp2->bShowWhenUnrevealed = true;
	POIComp2->TeleportOffset = FVector(0.0f, 0.0f, 120.0f);
	POIActor2->AddInstanceComponent(POIComp2);
	POIActor2->SetActorLocation(FVector(5000.0f, 5000.0f, 50.0f));
	Subsystem->RegisterPOI(POIComp2);

	const bool bTeleportSuccess = Subsystem->RequestFastTravelToPOI(PC, POIComp2->GetStablePOIId());
	TestTrue(TEXT("Teleport succeeds for valid POI"), bTeleportSuccess);
	TestEqual(TEXT("Pawn location updated with TeleportOffset"), Pawn->GetActorLocation(), FVector(5000.0f, 5000.0f, 170.0f));

	// 3. 验证离线烘焙 POI 的快速传送与专属 TeleportOffset 判定
	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	Subsystem->SetMapDataAsset(DataAsset);

	FGWM_BakedPOIEntry BakedPOI;
	BakedPOI.StablePOIId = FGuid::NewGuid();
	BakedPOI.POIType = GWM_Tags::Map::POI::Shop;
	BakedPOI.WorldLocation = FVector(8000.0f, 8000.0f, 100.0f);
	BakedPOI.bCanFastTravel = true;
	BakedPOI.bShowWhenUnrevealed = true;
	BakedPOI.TeleportOffset = FVector(50.0f, 0.0f, 80.0f);
	DataAsset->BakedStaticPOIs.Add(BakedPOI);

	UGWM_MapPlayerProxyComponent* ProxyComp = NewObject<UGWM_MapPlayerProxyComponent>(Pawn);
	Pawn->AddInstanceComponent(ProxyComp);
	ProxyComp->RegisterComponent();

	const bool bBakedTeleportSuccess = Subsystem->RequestFastTravelToPOI(PC, BakedPOI.StablePOIId);
	TestTrue(TEXT("Teleport succeeds for valid baked POI"), bBakedTeleportSuccess);
	TestEqual(TEXT("Pawn location updated with Baked POI TeleportOffset"), Pawn->GetActorLocation(), FVector(8050.0f, 8000.0f, 180.0f));

	return true;
}

// ============================================================
// P1-54 重写：真实测试 V1->V2 MigrateLoadedData() 与 ApplyMapSaveData() 恢复主追踪及输入清洗
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameMigrationAndTrackingTest,
	"GeneralWorldMap.SaveGame.MigrationAndTrackingTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameMigrationAndTrackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	// --- 1. V1 -> V2 迁移验证（重置遗留主目标并清洗重复/非法区域与脏标记） ---
	UGWM_SaveGame* SaveV1 = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveV1"), SaveV1)) return false;
	TestEqual(TEXT("Default SaveVersion is LatestSaveVersion (2)"), SaveV1->SaveVersion, UGWM_SaveGame::LatestSaveVersion);

	SaveV1->SaveVersion = 1;
	FGWM_PlayerMapSaveData LegacyEntry;
	LegacyEntry.PlayerPersistentId = FName(TEXT("LegacyHero"));
	LegacyEntry.UnlockedRegions.Add(GWM_Tags::Map::Region::MainIsland);
	LegacyEntry.UnlockedRegions.Add(GWM_Tags::Map::Region::MainIsland); // 重复区域
	LegacyEntry.UnlockedRegions.Add(FGameplayTag()); // 无效区域
	LegacyEntry.SavedPrimaryTargetId.SemanticTag = GWM_Tags::Map::POI::Merchant; // V1 未定义字段，迁移时应清零

	const FGuid ValidMarkerId = FGuid::NewGuid();
	FGWM_CustomMarkerSaveData ValidMarker;
	ValidMarker.MarkerID = ValidMarkerId;
	ValidMarker.Normalized2D = FVector2D(0.25, 0.75);
	ValidMarker.IconTag = GWM_Tags::Map::POI::Shop;
	ValidMarker.OwnerPersistentId = FName(TEXT("LegacyHero"));
	LegacyEntry.CustomMarkers.Add(ValidMarker);
	LegacyEntry.CustomMarkers.Add(ValidMarker); // 重复 MarkerID

	FGWM_CustomMarkerSaveData InvalidGuidMarker = ValidMarker;
	InvalidGuidMarker.MarkerID.Invalidate();
	LegacyEntry.CustomMarkers.Add(InvalidGuidMarker);

	FGWM_CustomMarkerSaveData InvalidTagMarker = ValidMarker;
	InvalidTagMarker.MarkerID = FGuid::NewGuid();
	InvalidTagMarker.IconTag = FGameplayTag();
	LegacyEntry.CustomMarkers.Add(InvalidTagMarker);

	FGWM_CustomMarkerSaveData OutOfRangeMarker = ValidMarker;
	OutOfRangeMarker.MarkerID = FGuid::NewGuid();
	OutOfRangeMarker.Normalized2D = FVector2D(1.5, 0.5);
	LegacyEntry.CustomMarkers.Add(OutOfRangeMarker);

	FGWM_CustomMarkerSaveData NaNMarker = ValidMarker;
	NaNMarker.MarkerID = FGuid::NewGuid();
	NaNMarker.Normalized2D = FVector2D(FMath::Sqrt(-1.0), 0.5);
	LegacyEntry.CustomMarkers.Add(NaNMarker);

	SaveV1->PlayerMapData.Add(LegacyEntry);

	SaveV1->MigrateLoadedData();

	TestEqual(TEXT("V1 SaveVersion migrated to LatestSaveVersion (2)"), SaveV1->SaveVersion, UGWM_SaveGame::LatestSaveVersion);
	if (TestEqual(TEXT("Migrated entry count is 1"), SaveV1->PlayerMapData.Num(), 1))
	{
		const FGWM_PlayerMapSaveData& Migrated = SaveV1->PlayerMapData[0];
		TestFalse(TEXT("V1->V2 migration resets SavedPrimaryTargetId"), Migrated.SavedPrimaryTargetId.IsValid());
		TestEqual(TEXT("V1->V2 deduplicates & removes invalid UnlockedRegions"), Migrated.UnlockedRegions.Num(), 1);
		TestTrue(TEXT("V1->V2 retains valid region"), Migrated.UnlockedRegions.Contains(GWM_Tags::Map::Region::MainIsland));
		TestEqual(TEXT("V1->V2 strips duplicate/invalid/OOB/NaN CustomMarkers"), Migrated.CustomMarkers.Num(), 1);
		if (Migrated.CustomMarkers.Num() == 1)
		{
			TestEqual(TEXT("Surviving marker ID matches ValidMarkerId"), Migrated.CustomMarkers[0].MarkerID, ValidMarkerId);
		}
	}

	// --- 2. V2 ApplyMapSaveData() 真实恢复 SavedPrimaryTargetId 并对脏数据执行运行时输入清洗 ---
	APlayerController* PC = World->SpawnActor<APlayerController>();
	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PS"), PS)) return false;
	ULocalPlayer* LP = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LP)) return false;

	PS->SetPlayerName(TEXT("MigratedHero"));
	PC->PlayerState = PS;
	PS->SetOwner(PC);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS, TEXT("SaveMigrationProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	PS->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	MapSub->RegisterPlayerProxy(Proxy);

	// 准备一个合法可追踪目标 POI（距离原点 3000cm > 到达半径 500cm -> Active）
	AActor* POIActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("POIActor"), POIActor)) return false;
	USceneComponent* POIRoot = NewObject<USceneComponent>(POIActor);
	POIActor->SetRootComponent(POIRoot);
	POIRoot->RegisterComponent();
	POIActor->SetActorLocation(FVector(3000.0f, 0.0f, 0.0f));

	UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(POIActor);
	if (!TestNotNull(TEXT("POIComp"), POIComp)) return false;
	POIComp->StablePOIId = FGuid::NewGuid();
	POIComp->POIType = GWM_Tags::Map::POI::Town;
	POIComp->bCanTrack = true;
	POIComp->bShowWhenUnrevealed = true;
	POIActor->AddInstanceComponent(POIComp);
	MapSub->RegisterPOI(POIComp);

	FGWM_TrackableId ExpectedTrackId;
	ExpectedTrackId.StableId = POIComp->GetStablePOIId();
	ExpectedTrackId.SemanticTag = POIComp->POIType;

	// 故意向 ApplyMapSaveData 直接喂入未清洗的脏数据，验证运行时入口防御
	FGWM_PlayerMapSaveData DirtyV2Data;
	DirtyV2Data.PlayerPersistentId = FName(TEXT("MigratedHero"));
	DirtyV2Data.UnlockedRegions = { GWM_Tags::Map::Region::MainIsland, FGameplayTag(), GWM_Tags::Map::Region::MainIsland };
	DirtyV2Data.SavedPrimaryTargetId = ExpectedTrackId;
	DirtyV2Data.CustomMarkers.Add(ValidMarker);
	DirtyV2Data.CustomMarkers.Add(ValidMarker);
	DirtyV2Data.CustomMarkers.Add(InvalidGuidMarker);
	DirtyV2Data.CustomMarkers.Add(InvalidTagMarker);
	DirtyV2Data.CustomMarkers.Add(OutOfRangeMarker);
	DirtyV2Data.CustomMarkers.Add(NaNMarker);

	TestTrue(TEXT("ApplyMapSaveData succeeds on V2 data"), Proxy->ApplyMapSaveData(DirtyV2Data));
	TestEqual(TEXT("ApplyMapSaveData sanitizes UnlockedRegions to 1 valid entry"), Proxy->UnlockedRegions.Num(), 1);
	TestTrue(TEXT("Subsystem received unlocked MainIsland"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::MainIsland));
	TestEqual(TEXT("ApplyMapSaveData sanitizes CustomMarkers to 1 valid entry"), Proxy->CustomMarkers.Num(), 1);
	if (Proxy->CustomMarkers.Num() == 1)
	{
		TestEqual(TEXT("Restored marker ID matches ValidMarkerId"), Proxy->CustomMarkers[0].MarkerID, ValidMarkerId);
	}
	TestEqual(TEXT("Proxy ReplicatedPrimaryTargetId restored"), Proxy->ReplicatedPrimaryTargetId, ExpectedTrackId);
	TestEqual(TEXT("TrackingSubsystem PrimaryTargetId restored from SaveData"), TrackingSub->GetPrimaryTargetId(), ExpectedTrackId);
	TestEqual(TEXT("TrackingSubsystem state becomes Active for restored POI"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Active);

	return true;
}

// ============================================================
// 烘焙静态 POI 数据资产体检与去重校验
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_DataAssetBakedPOIsValidationsTest,
	"GeneralWorldMap.MapDataAsset.BakedPOIsValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_DataAssetBakedPOIsValidationsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage(), FName(TEXT("GWM_TestBakedPOIsValidAsset")));
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;

	DataAsset->GlobalMapBounds.Extent = FVector2D(50000.0f, 50000.0f);
	FGWM_MapTileConfig ValidTile;
	ValidTile.WorldExtent = FVector2D(25000.0f, 25000.0f);
	ValidTile.TileTexture = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture")));
	DataAsset->MapTiles.Add(ValidTile);

	const FGuid GuidA = FGuid::NewGuid();
	const FGuid GuidB = FGuid::NewGuid();

	FGWM_BakedPOIEntry EntryA;
	EntryA.StablePOIId = GuidA;
	EntryA.POIType = GWM_Tags::Map::POI::Town;
	EntryA.WorldLocation = FVector(100.0f, 200.0f, 0.0f);
	EntryA.Normalized2D = FVector2D(0.5f, 0.5f);
	DataAsset->BakedStaticPOIs.Add(EntryA);

	FGWM_BakedPOIEntry EntryB;
	EntryB.StablePOIId = GuidB;
	EntryB.POIType = GWM_Tags::Map::POI::Shop;
	EntryB.WorldLocation = FVector(300.0f, 400.0f, 0.0f);
	EntryB.Normalized2D = FVector2D(0.6f, 0.6f);
	DataAsset->BakedStaticPOIs.Add(EntryB);

	TArray<FString> Errors;
	TestTrue(TEXT("Valid BakedStaticPOIs passes validation"), DataAsset->ValidateDataAsset(Errors));

	FGWM_BakedPOIEntry InvalidGuidEntry;
	InvalidGuidEntry.StablePOIId = FGuid();
	InvalidGuidEntry.POIType = GWM_Tags::Map::POI::Chest;
	DataAsset->BakedStaticPOIs.Add(InvalidGuidEntry);
	Errors.Reset();
	TestFalse(TEXT("Invalid StablePOIId fails validation"), DataAsset->ValidateDataAsset(Errors));

	DataAsset->BakedStaticPOIs.RemoveAt(DataAsset->BakedStaticPOIs.Num() - 1);
	FGWM_BakedPOIEntry DuplicateEntry;
	DuplicateEntry.StablePOIId = GuidA;
	DuplicateEntry.POIType = GWM_Tags::Map::POI::Chest;
	DataAsset->BakedStaticPOIs.Add(DuplicateEntry);
	Errors.Reset();
	TestFalse(TEXT("Duplicate StablePOIId fails validation"), DataAsset->ValidateDataAsset(Errors));

	DataAsset->BakedStaticPOIs.RemoveAt(DataAsset->BakedStaticPOIs.Num() - 1);
	FGWM_BakedPOIEntry InvalidTypeEntry;
	InvalidTypeEntry.StablePOIId = FGuid::NewGuid();
	InvalidTypeEntry.POIType = FGameplayTag();
	DataAsset->BakedStaticPOIs.Add(InvalidTypeEntry);
	Errors.Reset();
	TestFalse(TEXT("Invalid POIType fails validation"), DataAsset->ValidateDataAsset(Errors));

	return true;
}

// ============================================================
// 大地图图例层级 Tag 过滤验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_WorldMapWidgetPOITypeFilterHierarchyTest,
	"GeneralWorldMap.WorldMapWidget.POITypeFilterHierarchy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_WorldMapWidgetPOITypeFilterHierarchyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_WorldMapWidget* Widget = NewObject<UGWM_WorldMapWidget>(GetTransientPackage());
	if (!TestNotNull(TEXT("Widget"), Widget)) return false;

	const FGameplayTag ParentTag = GWM_Tags::Map::POI::Root.GetTag();
	const FGameplayTag ShopTag = GWM_Tags::Map::POI::Shop.GetTag();
	const FGameplayTag TownTag = GWM_Tags::Map::POI::Town.GetTag();

	TestFalse(TEXT("No filter active initially"), Widget->IsPOITypeFiltered(ShopTag));

	Widget->SetPOITypeFiltered(ParentTag, true);
	TestTrue(TEXT("Parent tag filters child ShopTag"), Widget->IsPOITypeFiltered(ShopTag));
	TestTrue(TEXT("Parent tag filters child TownTag"), Widget->IsPOITypeFiltered(TownTag));

	Widget->ClearPOIFilters();
	TestFalse(TEXT("Cleared filter returns false"), Widget->IsPOITypeFiltered(ShopTag));

	Widget->SetPOITypeFiltered(ShopTag, true);
	TestTrue(TEXT("ShopTag is filtered"), Widget->IsPOITypeFiltered(ShopTag));
	TestFalse(TEXT("TownTag is not filtered by ShopTag"), Widget->IsPOITypeFiltered(TownTag));

	return true;
}

// ============================================================
// 读档静默同步验证：不触发 OnRegionUnlocked 动画广播
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_ApplyMapSaveDataSilentSyncTest,
	"GeneralWorldMap.PlayerProxy.ApplyMapSaveDataSilentSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_ApplyMapSaveDataSilentSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	APlayerState* PS = World->SpawnActor<APlayerState>();
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerState"), PS) || !TestNotNull(TEXT("PlayerController"), PC)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("MockLocalPlayer"), LocalPlayer)) return false;

	PC->PlayerState = PS;
	PS->SetOwner(PC);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS, TEXT("TestProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	PS->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	Subsystem->RegisterPlayerProxy(Proxy);

	int32 RegionUnlockedBroadcastCount = 0;
	FDelegateHandle Handle = Subsystem->OnRegionUnlockedNative.AddLambda([&RegionUnlockedBroadcastCount](FGameplayTag)
	{
		RegionUnlockedBroadcastCount++;
	});

	FGWM_PlayerMapSaveData SaveData;
	SaveData.PlayerPersistentId = FName(TEXT("TestSavedPlayer"));
	SaveData.UnlockedRegions.Add(GWM_Tags::Map::Region::MainIsland);
	SaveData.UnlockedRegions.Add(GWM_Tags::Map::Region::SnowMountain);

	const bool bApplied = Proxy->ApplyMapSaveData(SaveData);
	TestTrue(TEXT("ApplyMapSaveData succeeded"), bApplied);
	TestTrue(TEXT("MainIsland unlocked in Subsystem"), Subsystem->IsRegionUnlocked(GWM_Tags::Map::Region::MainIsland));
	TestTrue(TEXT("SnowMountain unlocked in Subsystem"), Subsystem->IsRegionUnlocked(GWM_Tags::Map::Region::SnowMountain));
	TestEqual(TEXT("OnRegionUnlockedNative was NOT broadcast during ApplyMapSaveData"), RegionUnlockedBroadcastCount, 0);

	const bool bUnlockedRuins = Proxy->UnlockRegionForOwner(GWM_Tags::Map::Region::Ruins);
	TestTrue(TEXT("UnlockRegionForOwner succeeded"), bUnlockedRuins);
	TestTrue(TEXT("Ruins unlocked in Subsystem"), Subsystem->IsRegionUnlocked(GWM_Tags::Map::Region::Ruins));
	TestEqual(TEXT("OnRegionUnlockedNative was broadcast during runtime unlock"), RegionUnlockedBroadcastCount, 1);

	Subsystem->OnRegionUnlockedNative.Remove(Handle);
	return true;
}

// ============================================================
// 本地玩家代理联机隔离验证：多 Proxy 下准确解析本地 PC 代理，隔离远端代理
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_GetLocalPlayerProxyMultiplayerIsolationTest,
	"GeneralWorldMap.PlayerProxy.GetLocalPlayerProxyMultiplayerIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_GetLocalPlayerProxyMultiplayerIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	// 1. 模拟远端玩家代理（由非本地 Controller 拥有，或尚未就绪的 PlayerState）
	APlayerState* RemotePS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("RemotePS"), RemotePS)) return false;
	UGWM_MapPlayerProxyComponent* RemoteProxy = NewObject<UGWM_MapPlayerProxyComponent>(RemotePS, TEXT("RemoteProxy"));
	if (!TestNotNull(TEXT("RemoteProxy"), RemoteProxy)) return false;
	RemotePS->AddOwnedComponent(RemoteProxy);
	RemoteProxy->RegisterComponent();
	Subsystem->RegisterPlayerProxy(RemoteProxy);

	// 2. 创建本地玩家（挂接 ULocalPlayer 的本地 PlayerController）
	APlayerController* LocalPC = World->SpawnActor<APlayerController>();
	APlayerState* LocalPS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("LocalPC"), LocalPC) || !TestNotNull(TEXT("LocalPS"), LocalPS)) return false;
	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(LocalPC);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer)) return false;

	LocalPC->PlayerState = LocalPS;
	LocalPS->SetOwner(LocalPC);

	UGWM_MapPlayerProxyComponent* LocalProxy = NewObject<UGWM_MapPlayerProxyComponent>(LocalPS, TEXT("LocalProxy"));
	if (!TestNotNull(TEXT("LocalProxy"), LocalProxy)) return false;
	LocalPS->AddOwnedComponent(LocalProxy);
	LocalProxy->RegisterComponent();
	Subsystem->RegisterPlayerProxy(LocalProxy);

	TestTrue(TEXT("LocalPC is local controller"), LocalPC->IsLocalController());
	TestTrue(TEXT("LocalProxy is verified local player"), Subsystem->IsProxyLocalPlayer(LocalProxy));
	TestFalse(TEXT("RemoteProxy is not local player"), Subsystem->IsProxyLocalPlayer(RemoteProxy));

	UGWM_MapPlayerProxyComponent* ResolvedLocal = Subsystem->GetLocalPlayerProxy();
	TestNotNull(TEXT("ResolvedLocalProxy"), ResolvedLocal);
	TestEqual(TEXT("Resolved proxy must be LocalProxy"), ResolvedLocal, LocalProxy);

	return true;
}

// ============================================================
// 大地图 NativeDestruct 委托注销生命周期验证（强断言：解绑且回调次数为 0）
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_WorldMapWidgetDestructDelegateCleanupTest,
	"GeneralWorldMap.WorldMapWidget.DestructDelegateCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_WorldMapWidgetDestructDelegateCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PS"), PS)) return false;
	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer)) return false;

	PC->PlayerState = PS;
	PS->SetOwner(PC);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS, TEXT("TestProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	PS->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	Subsystem->RegisterPlayerProxy(Proxy);

	UGWM_WorldMapWidget* Widget = NewObject<UGWM_WorldMapWidget>(PC);
	if (!TestNotNull(TEXT("WorldMapWidget"), Widget)) return false;

	// 1. NativeConstruct 后验证全部委托真实绑定且可触发
	Widget->NativeConstruct();
	TestEqual(TEXT("BoundFastTravelProxy is initialized to LocalProxy"), Widget->BoundFastTravelProxy.Get(), Proxy);
	TestTrue(TEXT("OnRegionUnlocked bound after NativeConstruct"),
		Subsystem->OnRegionUnlocked.Contains(Widget, FName(TEXT("OnRegionUnlockedHandler"))));
	TestTrue(TEXT("OnUnlockedRegionsReplaced bound after NativeConstruct"),
		Subsystem->OnUnlockedRegionsReplaced.Contains(Widget, FName(TEXT("OnUnlockedRegionsReplacedHandler"))));
	TestTrue(TEXT("OnFastTravelResultDelegate bound after NativeConstruct"),
		Proxy->OnFastTravelResultDelegate.Contains(Widget, FName(TEXT("HandleFastTravelResult"))));

	Widget->bClustersDirty = false;
	Subsystem->OnRegionUnlocked.Broadcast(GWM_Tags::Map::Region::MainIsland);
	TestTrue(TEXT("Active widget responds to OnRegionUnlocked before NativeDestruct"), Widget->bClustersDirty);

	// 2. 执行 NativeDestruct 注销所有委托
	Widget->NativeDestruct();
	TestNull(TEXT("BoundFastTravelProxy is cleared after NativeDestruct"), Widget->BoundFastTravelProxy.Get());
	TestFalse(TEXT("OnRegionUnlocked unbound after NativeDestruct"),
		Subsystem->OnRegionUnlocked.Contains(Widget, FName(TEXT("OnRegionUnlockedHandler"))));
	TestFalse(TEXT("OnUnlockedRegionsReplaced unbound after NativeDestruct"),
		Subsystem->OnUnlockedRegionsReplaced.Contains(Widget, FName(TEXT("OnUnlockedRegionsReplacedHandler"))));
	TestFalse(TEXT("OnPOIRegistered unbound after NativeDestruct"),
		Subsystem->OnPOIRegistered.Contains(Widget, FName(TEXT("OnPOICacheChanged"))));
	TestFalse(TEXT("OnFastTravelResultDelegate unbound after NativeDestruct"),
		Proxy->OnFastTravelResultDelegate.Contains(Widget, FName(TEXT("HandleFastTravelResult"))));

	// 3. 验证 NativeDestruct 后广播全部事件对已析构控件触发回调次数严格为 0
	int32 WidgetDirtyTriggerCount = 0;
	auto BroadcastAndCountDirtyTrigger = [&Widget, &WidgetDirtyTriggerCount](TFunctionRef<void()> BroadcastFn)
	{
		Widget->bClustersDirty = false;
		BroadcastFn();
		if (Widget->bClustersDirty) ++WidgetDirtyTriggerCount;
	};

	BroadcastAndCountDirtyTrigger([Subsystem]() { Subsystem->OnRegionUnlocked.Broadcast(GWM_Tags::Map::Region::SnowMountain); });
	BroadcastAndCountDirtyTrigger([Subsystem]() { Subsystem->OnUnlockedRegionsReplaced.Broadcast(); });
	BroadcastAndCountDirtyTrigger([Subsystem]() { Subsystem->OnPOIRegistered.Broadcast(nullptr); });
	BroadcastAndCountDirtyTrigger([Subsystem]() { Subsystem->OnMapBoundsChanged.Broadcast(); });
	BroadcastAndCountDirtyTrigger([]() { UGWM_MapSettings::RefreshActiveConfigCache(); });

	TestEqual(TEXT("Destructed widget receives 0 callbacks across all broadcasts"), WidgetDirtyTriggerCount, 0);

	return true;
}

// ============================================================
// 数据资产 BakedStaticPOIs Normalized2D 自动重算与更新验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_DataAssetUpdateBakedPOIsNormalized2DTest,
	"GeneralWorldMap.DataAsset.UpdateBakedPOIsNormalized2D",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_DataAssetUpdateBakedPOIsNormalized2DTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;

	DataAsset->GlobalMapBounds.Center = FVector2D(10000.0f, 10000.0f);
	DataAsset->GlobalMapBounds.Extent = FVector2D(10000.0f, 10000.0f);

	FGWM_BakedPOIEntry CenterEntry;
	CenterEntry.StablePOIId = FGuid::NewGuid();
	CenterEntry.POIType = GWM_Tags::Map::POI::Town;
	CenterEntry.WorldLocation = FVector(10000.0f, 10000.0f, 0.0f);
	CenterEntry.Normalized2D = FVector2D::ZeroVector;
	DataAsset->BakedStaticPOIs.Add(CenterEntry);

	FGWM_BakedPOIEntry CornerEntry;
	CornerEntry.StablePOIId = FGuid::NewGuid();
	CornerEntry.POIType = GWM_Tags::Map::POI::Shop;
	CornerEntry.WorldLocation = FVector(20000.0f, 0.0f, 0.0f);
	CornerEntry.Normalized2D = FVector2D::ZeroVector;
	DataAsset->BakedStaticPOIs.Add(CornerEntry);

	DataAsset->UpdateBakedPOIsNormalized2D();

	TestEqual(TEXT("Center entry Normalized2D.X (U)"), DataAsset->BakedStaticPOIs[0].Normalized2D.X, 0.5);
	TestEqual(TEXT("Center entry Normalized2D.Y (V)"), DataAsset->BakedStaticPOIs[0].Normalized2D.Y, 0.5);
	TestEqual(TEXT("Corner entry Normalized2D.X (U)"), DataAsset->BakedStaticPOIs[1].Normalized2D.X, 0.0);
	TestEqual(TEXT("Corner entry Normalized2D.Y (V)"), DataAsset->BakedStaticPOIs[1].Normalized2D.Y, 0.0);

	DataAsset->GlobalMapBounds.Center = FVector2D(5000.0f, 5000.0f);
	DataAsset->GlobalMapBounds.Extent = FVector2D(5000.0f, 5000.0f);
	DataAsset->UpdateBakedPOIsNormalized2D();

	TestEqual(TEXT("Updated bounds Center entry Normalized2D.X (U)"), DataAsset->BakedStaticPOIs[0].Normalized2D.X, 1.0);
	TestEqual(TEXT("Updated bounds Center entry Normalized2D.Y (V)"), DataAsset->BakedStaticPOIs[0].Normalized2D.Y, 0.0);

#if WITH_EDITOR
	DataAsset->GlobalMapBounds.Center = FVector2D(10000.0f, 10000.0f);
	DataAsset->GlobalMapBounds.Extent = FVector2D(10000.0f, 10000.0f);
	FPropertyChangedEvent PropertyEvent(nullptr);
	DataAsset->PostEditChangeProperty(PropertyEvent);
	TestEqual(TEXT("PostEditChangeProperty Center entry Normalized2D.X (U)"), DataAsset->BakedStaticPOIs[0].Normalized2D.X, 0.5);
	TestEqual(TEXT("PostEditChangeProperty Center entry Normalized2D.Y (V)"), DataAsset->BakedStaticPOIs[0].Normalized2D.Y, 0.5);
#endif

	DataAsset->GlobalMapBounds.Extent = FVector2D::ZeroVector;
	DataAsset->UpdateBakedPOIsNormalized2D();
	TestEqual(TEXT("Zero bounds keeps previous Normalized2D.X"), DataAsset->BakedStaticPOIs[0].Normalized2D.X, 0.5);

	DataAsset->GlobalMapBounds.Extent = FVector2D(FMath::Sqrt(-1.f), 10000.0f);
	DataAsset->UpdateBakedPOIsNormalized2D();
	TestEqual(TEXT("NaN bounds keeps previous Normalized2D.X"), DataAsset->BakedStaticPOIs[0].Normalized2D.X, 0.5);

	return true;
}

// ============================================================
// FindBakedPOINearLocation: 验证在静态烘焙数据中基于坐标与半径检索就近 POI
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_FindBakedPOINearLocationTest,
	"GeneralWorldMap.MapManager.FindBakedPOINearLocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_FindBakedPOINearLocationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	Subsystem->SetMapDataAsset(DataAsset);

	FGWM_BakedPOIEntry POI1;
	POI1.StablePOIId = FGuid::NewGuid();
	POI1.POIType = GWM_Tags::Map::POI::Town;
	POI1.WorldLocation = FVector(1000.0f, 1000.0f, 0.0f);
	DataAsset->BakedStaticPOIs.Add(POI1);

	FGWM_BakedPOIEntry POI2;
	POI2.StablePOIId = FGuid::NewGuid();
	POI2.POIType = GWM_Tags::Map::POI::Shop;
	POI2.WorldLocation = FVector(1200.0f, 1000.0f, 0.0f);
	DataAsset->BakedStaticPOIs.Add(POI2);

	FGWM_BakedPOIEntry OutEntry;
	TestTrue(TEXT("Finds POI1 within radius 100"), Subsystem->FindBakedPOINearLocation(FVector(1050.0f, 1000.0f, 0.0f), 100.0f, OutEntry));
	TestEqual(TEXT("Matched POI1 StablePOIId"), OutEntry.StablePOIId, POI1.StablePOIId);

	TestTrue(TEXT("Finds closest POI2"), Subsystem->FindBakedPOINearLocation(FVector(1120.0f, 1000.0f, 0.0f), 200.0f, OutEntry));
	TestEqual(TEXT("Matched POI2 StablePOIId"), OutEntry.StablePOIId, POI2.StablePOIId);

	TestFalse(TEXT("Fails when beyond radius"), Subsystem->FindBakedPOINearLocation(FVector(5000.0f, 5000.0f, 0.0f), 100.0f, OutEntry));
	TestFalse(TEXT("Fails on non-positive radius"), Subsystem->FindBakedPOINearLocation(FVector(1000.0f, 1000.0f, 0.0f), -50.0f, OutEntry));

	return true;
}

// ============================================================
// POI Semantic Zoom Visibility Test: 验证图标配置与 BakedPOIEntry 语义缩放可见性
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_POISemanticZoomVisibilityTest,
	"GeneralWorldMap.DataAsset.SemanticZoomVisibilityLogic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_POISemanticZoomVisibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	FGWM_POIIconConfig DefaultConfig;
	TestEqual(TEXT("Default MaxVisibleZoom is 0.0f"), DefaultConfig.MaxVisibleZoom, 0.0f);
	TestEqual(TEXT("Default MinVisibleZoom is 0.0f"), DefaultConfig.MinVisibleZoom, 0.0f);

	const float TestZoom = 2.0f;

	TestTrue(TEXT("Default config is visible at zoom 2.0"), DefaultConfig.IsZoomVisible(TestZoom));

	FGWM_POIIconConfig MaxCappedConfig = DefaultConfig;
	MaxCappedConfig.MaxVisibleZoom = 1.5f;
	TestFalse(TEXT("Zoom 2.0 exceeds MaxVisibleZoom 1.5"), MaxCappedConfig.IsZoomVisible(TestZoom));

	FGWM_POIIconConfig MinCappedConfig = DefaultConfig;
	MinCappedConfig.MinVisibleZoom = 3.0f;
	TestFalse(TEXT("Zoom 2.0 is below MinVisibleZoom 3.0"), MinCappedConfig.IsZoomVisible(TestZoom));

	FGWM_POIIconConfig InRangeConfig = DefaultConfig;
	InRangeConfig.MinVisibleZoom = 1.0f;
	InRangeConfig.MaxVisibleZoom = 3.0f;
	TestTrue(TEXT("Zoom 2.0 is within [1.0, 3.0]"), InRangeConfig.IsZoomVisible(TestZoom));

	// P1-56: FGWM_BakedPOIEntry 语义缩放区间契约验证
	FGWM_BakedPOIEntry BakedEntry;
	TestEqual(TEXT("Baked default MinVisibleZoom is 0.0f"), BakedEntry.MinVisibleZoom, 0.0f);
	TestEqual(TEXT("Baked default MaxVisibleZoom is 0.0f"), BakedEntry.MaxVisibleZoom, 0.0f);
	TestTrue(TEXT("Default baked POI is visible at any zoom"), BakedEntry.IsZoomVisible(0.5f) && BakedEntry.IsZoomVisible(4.0f));

	BakedEntry.MinVisibleZoom = 1.5f;
	BakedEntry.MaxVisibleZoom = 3.5f;
	TestFalse(TEXT("Baked POI hidden below MinVisibleZoom"), BakedEntry.IsZoomVisible(1.2f));
	TestTrue(TEXT("Baked POI visible at MinVisibleZoom boundary"), BakedEntry.IsZoomVisible(1.5f));
	TestTrue(TEXT("Baked POI visible within [1.5, 3.5]"), BakedEntry.IsZoomVisible(2.5f));
	TestFalse(TEXT("Baked POI hidden above MaxVisibleZoom"), BakedEntry.IsZoomVisible(4.0f));

	return true;
}

// ============================================================
// POI 空间哈希网格聚类与多重映射碰撞安全测试
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_POIClusteringMultiMapTest,
	"GeneralWorldMap.WorldMapWidget.POIClusteringMultiMapSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_POIClusteringMultiMapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(100000.0f, 100000.0f);
	Subsystem->SetMapDataAsset(DataAsset);

	UGWM_WorldMapWidget* Widget = NewObject<UGWM_WorldMapWidget>(World);
	if (!TestNotNull(TEXT("WorldMapWidget"), Widget)) return false;

	Widget->ClusterDistanceThreshold = 50.0f;
	Widget->CurrentZoom = 1.0f;
	Widget->MaxZoom = 5.0f;
	Widget->CurrentPan = FVector2D(0.5f, 0.5f);
	Widget->BaseMapSize = FVector2D(1000.0f, 1000.0f);

	FGWM_BakedPOIEntry POI1;
	POI1.StablePOIId = FGuid::NewGuid();
	POI1.POIType = GWM_Tags::Map::POI::Town;
	POI1.Normalized2D = FVector2D(0.5f, 0.5f);
	POI1.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(POI1);

	FGWM_BakedPOIEntry POI2;
	POI2.StablePOIId = FGuid::NewGuid();
	POI2.POIType = GWM_Tags::Map::POI::Shop;
	POI2.Normalized2D = FVector2D(0.51f, 0.5f);
	POI2.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(POI2);

	FGWM_BakedPOIEntry POI3;
	POI3.StablePOIId = FGuid::NewGuid();
	POI3.POIType = GWM_Tags::Map::POI::Dungeon;
	POI3.Normalized2D = FVector2D(0.8f, 0.5f);
	POI3.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(POI3);

	FGWM_POIIconConfig NeverClusterConfig;
	NeverClusterConfig.bNeverCluster = true;
	DataAsset->POIIconConfigs.Add(GWM_Tags::Map::POI::QuestTracking, NeverClusterConfig);

	FGWM_BakedPOIEntry POI_NeverCluster;
	POI_NeverCluster.StablePOIId = FGuid::NewGuid();
	POI_NeverCluster.POIType = GWM_Tags::Map::POI::QuestTracking;
	POI_NeverCluster.Normalized2D = FVector2D(0.505f, 0.5f);
	POI_NeverCluster.bShowWhenUnrevealed = true;
	DataAsset->BakedStaticPOIs.Add(POI_NeverCluster);

	FGeometry TestGeometry;
	const FSlateRect BigCullingRect(-50000.0f, -50000.0f, 50000.0f, 50000.0f);
	Widget->RebuildClusters(TestGeometry, BigCullingRect);

	TestEqual(TEXT("Total clusters created with NeverCluster separation"), Widget->CachedClusters.Num(), 3);
	if (Widget->CachedClusters.Num() == 3)
	{
		TestEqual(TEXT("Merged cluster Count"), Widget->CachedClusters[0].Count, 2);
		TestEqual(TEXT("Distant cluster Count"), Widget->CachedClusters[1].Count, 1);
		TestEqual(TEXT("NeverCluster node Count"), Widget->CachedClusters[2].Count, 1);
		TestTrue(TEXT("NeverCluster node flag set"), Widget->CachedClusters[2].bNeverCluster);
	}

	return true;
}

// ============================================================
// Settings Hub: UDeveloperSettings 注册契约与 UPrimaryDataAsset 预设覆盖
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SettingsHubContractAndPresetOverrideTest,
	"GeneralWorldMap.Settings.HubContractAndPresetOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SettingsHubContractAndPresetOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// RAII 隔离项目 OverrideConfigAsset 与可能存在的运行期覆盖，防止 Hardcore 预设泄漏或受项目配置干扰
	GWM_TestFixtures::FGWM_ScopedSettingsDefaultMapAsset IsolateProjectSettings{ TSoftObjectPtr<UGWM_MapDataAsset>() };
	FGWM_ScopedFeatureConfigOverride OuterSafetyGuard(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	const UGWM_MapSettings* Settings = UGWM_MapSettings::Get();
	if (!TestNotNull(TEXT("UGWM_MapSettings CDO is valid"), Settings)) return false;

	TestEqual(TEXT("ContainerName is Project"), Settings->GetContainerName(), FName("Project"));
	TestEqual(TEXT("CategoryName is Plugins"), Settings->GetCategoryName(), FName("Plugins"));
	TestEqual(TEXT("SectionName is GeneralWorldMap"), Settings->GetSectionName(), FName("GeneralWorldMap"));

	UGWM_ConfigDataAsset* PresetAsset = NewObject<UGWM_ConfigDataAsset>(GetTransientPackage(), FName(TEXT("DA_GWM_TestPresetConfig")));
	if (!TestNotNull(TEXT("UGWM_ConfigDataAsset instance created"), PresetAsset)) return false;

	TestEqual(TEXT("PrimaryAssetType is GWM_ConfigDataAsset"), PresetAsset->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("GWM_ConfigDataAsset")));

	PresetAsset->Config = UGWM_ConfigDataAsset::MakeHardcoreExplorationPreset();
	TestFalse(TEXT("Hardcore preset disables FastTravel"), PresetAsset->Config.bEnableFastTravel);
	TestTrue(TEXT("Hardcore preset enables FogOfWar"), PresetAsset->Config.bEnableFogOfWar);

	{
		FGWM_ScopedFeatureConfigOverride HardcoreScope(PresetAsset);
		TestTrue(TEXT("HasRuntimeConfigOverride is true during asset override"), UGWM_MapSettings::HasRuntimeConfigOverride());
		TestFalse(TEXT("ActiveConfig reflects preset override bEnableFastTravel=false"), UGWM_MapSettings::GetActiveConfig().bEnableFastTravel);
		TestEqual(TEXT("ActiveConfig reflects preset GlobalPOIVisibleDistanceScale"), UGWM_MapSettings::GetActiveConfig().GlobalPOIVisibleDistanceScale, 0.6f);
	}

	const FGWM_FeatureConfig LowOverhead = UGWM_ConfigDataAsset::MakeLowOverheadPreset();
	TestFalse(TEXT("LowOverhead preset disables RemotePlayerInterpolation"), LowOverhead.bEnableRemotePlayerInterpolation);
	TestFalse(TEXT("LowOverhead preset disables MiniMapFOVCone"), LowOverhead.bEnableMiniMapFOVCone);

	UGWM_MapSettings::ClearRuntimeConfigOverride();
	TestFalse(TEXT("HasRuntimeConfigOverride is false after clear"), UGWM_MapSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("ClearRuntimeConfigOverride restores DefaultConfig bEnableFastTravel"),
		UGWM_MapSettings::GetActiveConfig().bEnableFastTravel, Settings->DefaultConfig.bEnableFastTravel);

	return true;
}

// ============================================================
// Settings Hub: 全链路功能开关与全局倍率真实生效验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SettingsFeatureTogglesFullChainTest,
	"GeneralWorldMap.Settings.FeatureTogglesAndScalesFullChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SettingsFeatureTogglesFullChainTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub) || !TestNotNull(TEXT("QuestSub"), QuestSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(100000.0f, 100000.0f);
	MapSub->SetMapDataAsset(DataAsset);

	// 1. 验证战争迷雾总开关 bEnableFogOfWar 与可见距离倍率 GlobalPOIVisibleDistanceScale
	{
		FGWM_FeatureConfig Config = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		Config.bEnableFogOfWar = true;
		Config.GlobalPOIVisibleDistanceScale = 1.0f;
		FGWM_ScopedFeatureConfigOverride ScopedConfig(Config);

		TestFalse(TEXT("Unrevealed region is locked when FogOfWar enabled"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::Ruins));

		FGWM_POIVisibilityContext VisCtx;
		VisCtx.POIRegionTag = GWM_Tags::Map::Region::Ruins;
		VisCtx.bShowWhenUnrevealed = false;
		VisCtx.POILocation = FVector(600.0f, 0.0f, 0.0f);
		VisCtx.ObserverLocation = FVector::ZeroVector;
		VisCtx.MaxVisibleDistance = 1000.0f;
		TestFalse(TEXT("VisibilityQuery hides unrevealed POI when FogOfWar enabled"), UGWM_VisibilityQuery::EvaluateVisibility(VisCtx));

		Config.bEnableFogOfWar = false;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		TestTrue(TEXT("Unrevealed region treated as unlocked when FogOfWar disabled"), MapSub->IsRegionUnlocked(GWM_Tags::Map::Region::Ruins));
		TestTrue(TEXT("VisibilityQuery shows unrevealed POI when FogOfWar disabled"), UGWM_VisibilityQuery::EvaluateVisibility(VisCtx));

		Config.GlobalPOIVisibleDistanceScale = 0.5f;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		TestFalse(TEXT("GlobalPOIVisibleDistanceScale=0.5 culls POI at distance 600"), UGWM_VisibilityQuery::EvaluateVisibility(VisCtx));
	}

	// 2. 验证 POI 注册开关 bEnablePOIRegistration
	{
		AActor* POIActor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("POIActor"), POIActor)) return false;
		UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(POIActor);
		POIComp->POIType = GWM_Tags::Map::POI::Town;
		POIComp->StablePOIId = FGuid::NewGuid();

		FGWM_FeatureConfig Config = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		Config.bEnablePOIRegistration = false;
		FGWM_ScopedFeatureConfigOverride ScopedConfig(Config);

		TestEqual(TEXT("RegisterPOI rejected when bEnablePOIRegistration=false"),
			MapSub->RegisterPOI(POIComp), EGWM_POIRegisterResult::InvalidComponent);

		Config.bEnablePOIRegistration = true;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		TestEqual(TEXT("RegisterPOI succeeds when bEnablePOIRegistration=true"),
			MapSub->RegisterPOI(POIComp), EGWM_POIRegisterResult::Success);
		MapSub->UnregisterPOI(POIComp);
	}

	// 3. 验证世界地图聚合开关 bEnablePOIClustering
	{
		UGWM_WorldMapWidget* Widget = NewObject<UGWM_WorldMapWidget>(World);
		if (!TestNotNull(TEXT("WorldMapWidget"), Widget)) return false;
		Widget->ClusterDistanceThreshold = 50.0f;
		Widget->CurrentZoom = 1.0f;
		Widget->MaxZoom = 5.0f;
		Widget->CurrentPan = FVector2D(0.5f, 0.5f);
		Widget->BaseMapSize = FVector2D(1000.0f, 1000.0f);

		DataAsset->BakedStaticPOIs.Reset();
		FGWM_BakedPOIEntry B1;
		B1.StablePOIId = FGuid::NewGuid();
		B1.POIType = GWM_Tags::Map::POI::Town;
		B1.Normalized2D = FVector2D(0.5f, 0.5f);
		B1.bShowWhenUnrevealed = true;
		DataAsset->BakedStaticPOIs.Add(B1);

		FGWM_BakedPOIEntry B2;
		B2.StablePOIId = FGuid::NewGuid();
		B2.POIType = GWM_Tags::Map::POI::Shop;
		B2.Normalized2D = FVector2D(0.51f, 0.5f);
		B2.bShowWhenUnrevealed = true;
		DataAsset->BakedStaticPOIs.Add(B2);

		FGeometry TestGeometry;
		const FSlateRect BigCullingRect(-50000.0f, -50000.0f, 50000.0f, 50000.0f);

		FGWM_FeatureConfig Config = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		Config.bEnablePOIClustering = false;
		FGWM_ScopedFeatureConfigOverride ScopedConfig(Config);

		Widget->RebuildClusters(TestGeometry, BigCullingRect);
		TestEqual(TEXT("Adjacent POIs stay separate (2 nodes) when bEnablePOIClustering=false"), Widget->CachedClusters.Num(), 2);

		Config.bEnablePOIClustering = true;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		Widget->RebuildClusters(TestGeometry, BigCullingRect);
		TestEqual(TEXT("Adjacent POIs merge into 1 cluster when bEnablePOIClustering=true"), Widget->CachedClusters.Num(), 1);
	}

	// 4. 验证主目标追踪开关 bEnablePrimaryTargetTracking 与任务追踪开关 bEnableQuestTracking
	{
		FGWM_BakedPOIEntry TargetBaked;
		TargetBaked.StablePOIId = FGuid::NewGuid();
		TargetBaked.POIType = GWM_Tags::Map::POI::Town;
		TargetBaked.WorldLocation = FVector(400.0f, 0.0f, 0.0f);
		TargetBaked.bCanTrack = true;
		TargetBaked.bShowWhenUnrevealed = true;
		TargetBaked.ArrivalRadius = 300.0f;
		DataAsset->BakedStaticPOIs.Reset();
		DataAsset->BakedStaticPOIs.Add(TargetBaked);

		FGWM_TrackableId Tid;
		Tid.StableId = TargetBaked.StablePOIId;
		Tid.SemanticTag = TargetBaked.POIType;

		FGWM_FeatureConfig Config = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		Config.bEnablePrimaryTargetTracking = false;
		FGWM_ScopedFeatureConfigOverride ScopedConfig(Config);

		TestFalse(TEXT("SetPrimaryTarget rejected when bEnablePrimaryTargetTracking=false"), TrackingSub->SetPrimaryTarget(Tid));

		Config.bEnablePrimaryTargetTracking = true;
		Config.GlobalArrivalRadiusScale = 2.0f;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		TestTrue(TEXT("SetPrimaryTarget succeeds when bEnablePrimaryTargetTracking=true"), TrackingSub->SetPrimaryTarget(Tid));
		TestEqual(TEXT("GlobalArrivalRadiusScale=2.0 promotes target at 400cm to Reached"),
			TrackingSub->GetTrackingSnapshot().State, EGWM_TrackingTargetState::Reached);

		FGWM_QuestSourceData QuestSource;
		QuestSource.QuestTag = GWM_Tags::Map::POI::QuestTracking;
		QuestSource.WorldLocations.Add(FVector(1000.0f, 2000.0f, 0.0f));
		QuestSub->UpdateQuestSources(DataAsset, { QuestSource });
		TestEqual(TEXT("QuestPOIs populated when bEnableQuestTracking=true"), QuestSub->GetQuestPOIs().Num(), 1);

		Config.bEnableQuestTracking = false;
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(Config);
		QuestSub->ForceRefresh();
		TestEqual(TEXT("QuestPOIs emptied when bEnableQuestTracking=false"), QuestSub->GetQuestPOIs().Num(), 0);
	}

	return true;
}

// ============================================================
// 回归测试（P1-56 / P1-57）：SetRuntimeConfigOverride 热切换立即标脏缓存/聚类 + BakedPOI 语义缩放
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_ConfigHotSwapAndBakedSemanticZoomTest,
	"GeneralWorldMap.Settings.RuntimeConfigHotSwapAndBakedSemanticZoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_ConfigHotSwapAndBakedSemanticZoomTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(50000.0f, 50000.0f);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	MapSub->SetMapDataAsset(DataAsset);

	// 1. 准备玩家代理与 1 个可见自定义标记（预热可见缓存）
	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PS"), PS)) return false;
	PS->SetPlayerName(TEXT("HotSwapTester"));

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(PS, TEXT("HotSwapProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	PS->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	Proxy->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(Proxy);

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.5f, 0.5f), GWM_Tags::Map::POI::Shop);
	TestEqual(TEXT("Visible custom marker cache warmed with 1 marker"), MapSub->GetAllVisibleCustomMarkers().Num(), 1);

	// 2. 构造并初始化世界地图控件以订阅 OnActiveConfigChanged
	UGWM_TestWorldMapWidget* Widget = NewObject<UGWM_TestWorldMapWidget>(World);
	if (!TestNotNull(TEXT("TestWorldMapWidget"), Widget)) return false;
	Widget->InvokeNativeConstructForTest();
	Widget->bClustersDirty = false;

	int32 ConfigChangedBroadcasts = 0;
	FDelegateHandle ConfigHandle = UGWM_MapSettings::OnActiveConfigChanged.AddLambda([&ConfigChangedBroadcasts]()
	{
		++ConfigChangedBroadcasts;
	});

	// 3. 热切换预设资产（关闭 CustomMarkers 与 SemanticZoom），校验不手调 MarkDirty 即刻生效
	UGWM_ConfigDataAsset* DisabledMarkersPreset = NewObject<UGWM_ConfigDataAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DisabledMarkersPreset"), DisabledMarkersPreset))
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ConfigHandle);
		Widget->InvokeNativeDestructForTest();
		return false;
	}
	DisabledMarkersPreset->Config = GWM_TestFixtures::MakeCleanTestFeatureConfig();
	DisabledMarkersPreset->Config.bEnableCustomMarkers = false;
	DisabledMarkersPreset->Config.bEnableSemanticZoomFiltering = false;

	{
		FGWM_ScopedFeatureConfigOverride PresetScope(DisabledMarkersPreset);

		TestTrue(TEXT("OnActiveConfigChanged broadcast fired on SetRuntimeConfigOverride"), ConfigChangedBroadcasts >= 1);
		TestEqual(TEXT("CustomMarker cache immediately invalidated & returns 0"), MapSub->GetAllVisibleCustomMarkers().Num(), 0);
		TestTrue(TEXT("WorldMapWidget bClustersDirty immediately set true on hot swap"), Widget->bClustersDirty);

		// 准备带语义缩放区间 [2.0, 3.5] 的离线烘焙 POI
		FGWM_BakedPOIEntry ZoomGatedBaked;
		ZoomGatedBaked.StablePOIId = FGuid::NewGuid();
		ZoomGatedBaked.POIType = GWM_Tags::Map::POI::Dungeon;
		ZoomGatedBaked.WorldLocation = FVector::ZeroVector;
		ZoomGatedBaked.Normalized2D = FVector2D(0.5f, 0.5f);
		ZoomGatedBaked.bShowWhenUnrevealed = true;
		ZoomGatedBaked.MinVisibleZoom = 2.0f;
		ZoomGatedBaked.MaxVisibleZoom = 3.5f;
		DataAsset->BakedStaticPOIs.Reset();
		DataAsset->BakedStaticPOIs.Add(ZoomGatedBaked);

		// 当 bEnableSemanticZoomFiltering=false 时，低缩放 1.0f 仍可见
		const FGeometry TestGeometry;
		const FSlateRect BigCullingRect(-50000.0f, -50000.0f, 50000.0f, 50000.0f);
		Widget->SetZoom(1.0f, true);
		Widget->FocusOnLocation(FVector2D(0.5f, 0.5f), true);
		Widget->RebuildClusters(TestGeometry, BigCullingRect);
		TestEqual(TEXT("Baked POI visible at zoom 1.0 when semantic zoom disabled"), Widget->CachedClusters.Num(), 1);
	}

	// 退出 PresetScope 后自动还原配置并再次标脏
	TestEqual(TEXT("CustomMarker cache restored to 1 after scope exit"), MapSub->GetAllVisibleCustomMarkers().Num(), 1);
	TestTrue(TEXT("WorldMapWidget bClustersDirty set true on config restore"), Widget->bClustersDirty);

	// 4. 开启语义缩放后验证 IsBakedPOIVisible 与 RebuildClusters 严格消费 MinVisibleZoom / MaxVisibleZoom
	const FGWM_BakedPOIEntry& BakedRef = DataAsset->BakedStaticPOIs[0];
	TestFalse(TEXT("IsBakedPOIVisible rejects zoom 1.0 (< MinVisibleZoom 2.0)"),
		UGWM_VisibilityQuery::IsBakedPOIVisible(BakedRef, MapSub, 1.0f, true));
	TestTrue(TEXT("IsBakedPOIVisible accepts zoom 2.5 (in [2.0, 3.5])"),
		UGWM_VisibilityQuery::IsBakedPOIVisible(BakedRef, MapSub, 2.5f, true));
	TestFalse(TEXT("IsBakedPOIVisible rejects zoom 4.0 (> MaxVisibleZoom 3.5)"),
		UGWM_VisibilityQuery::IsBakedPOIVisible(BakedRef, MapSub, 4.0f, true));

	const FGeometry TestGeometry;
	const FSlateRect BigCullingRect(-50000.0f, -50000.0f, 50000.0f, 50000.0f);
	Widget->SetZoom(1.0f, true);
	Widget->RebuildClusters(TestGeometry, BigCullingRect);
	TestEqual(TEXT("RebuildClusters hides baked POI at zoom 1.0 (< 2.0)"), Widget->CachedClusters.Num(), 0);

	Widget->SetZoom(2.5f, true);
	Widget->RebuildClusters(TestGeometry, BigCullingRect);
	TestEqual(TEXT("RebuildClusters shows baked POI at zoom 2.5"), Widget->CachedClusters.Num(), 1);

	Widget->SetZoom(4.0f, true);
	Widget->RebuildClusters(TestGeometry, BigCullingRect);
	TestEqual(TEXT("RebuildClusters hides baked POI at zoom 4.0 (> 3.5)"), Widget->CachedClusters.Num(), 0);

	UGWM_MapSettings::OnActiveConfigChanged.Remove(ConfigHandle);
	Widget->InvokeNativeDestructForTest();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
