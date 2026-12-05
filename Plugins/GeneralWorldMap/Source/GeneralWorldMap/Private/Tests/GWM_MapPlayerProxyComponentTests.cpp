// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/GWM_TestFixtures.h"
#include "Tests/GWM_MockQuestObjects.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Camera/CameraTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Actors/GWM_RegionUnlockVolume.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_Tags.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "SaveGame/GWM_SaveGame.h"
#include "Settings/GWM_MapSettings.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

// ============================================================
// #2 (P1-54 重写): 真实遍历 GetLifetimeReplicatedProps 断言复制条件与 RepNotify
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyReplicationTest,
	"GeneralWorldMap.PlayerProxy.UnlockedRegionsIsOwnerOnlyAndCustomMarkersIsBroadcast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UClass* ProxyClass = UGWM_MapPlayerProxyComponent::StaticClass();
	const UGWM_MapPlayerProxyComponent* DefaultProxy = GetDefault<UGWM_MapPlayerProxyComponent>();
	if (!TestNotNull(TEXT("Proxy class reflection"), ProxyClass) || !TestNotNull(TEXT("Proxy CDO"), DefaultProxy)) return false;

	ProxyClass->SetUpRuntimeReplicationData();
	TestTrue(TEXT("PlayerProxy replicates by default"), DefaultProxy->GetIsReplicated());

	TArray<FLifetimeProperty> LifetimeProps;
	DefaultProxy->GetLifetimeReplicatedProps(LifetimeProps);
	TestTrue(TEXT("GetLifetimeReplicatedProps populated entries"), LifetimeProps.Num() > 0);

	auto VerifyLifetimeProperty = [&](const TCHAR* InName, ELifetimeCondition ExpectedCondition, bool bExpectRepNotify)
	{
		const FProperty* Prop = ProxyClass->FindPropertyByName(FName(InName));
		if (!TestNotNull(*FString::Printf(TEXT("%s exists on class"), InName), Prop)) return;

		TestTrue(*FString::Printf(TEXT("%s has CPF_Net"), InName), Prop->HasAnyPropertyFlags(CPF_Net));
		if (bExpectRepNotify)
		{
			TestTrue(*FString::Printf(TEXT("%s has CPF_RepNotify"), InName), Prop->HasAnyPropertyFlags(CPF_RepNotify));
		}

		const FLifetimeProperty* FoundEntry = LifetimeProps.FindByPredicate([RepIdx = Prop->RepIndex](const FLifetimeProperty& Entry)
		{
			return Entry.RepIndex == RepIdx;
		});
		if (!TestNotNull(*FString::Printf(TEXT("%s registered in GetLifetimeReplicatedProps"), InName), FoundEntry)) return;

		TestEqual(*FString::Printf(TEXT("%s replication condition matches expected"), InName),
			static_cast<int32>(FoundEntry->Condition), static_cast<int32>(ExpectedCondition));
	};

	// 迷雾区域（旧数组与原子同步包）及主追踪/持久化身份均严格 COND_OwnerOnly
	VerifyLifetimeProperty(TEXT("UnlockedRegions"), COND_OwnerOnly, true);
	VerifyLifetimeProperty(TEXT("ReplicatedUnlockedRegionsState"), COND_OwnerOnly, true);
	VerifyLifetimeProperty(TEXT("ReplicatedPrimaryTargetId"), COND_OwnerOnly, true);
	VerifyLifetimeProperty(TEXT("PersistentPlayerId"), COND_OwnerOnly, false);

	// 自定义标记面向全服同步（COND_None）
	VerifyLifetimeProperty(TEXT("CustomMarkers"), COND_None, true);

	// 位置与朝向采用 COND_SkipOwner 避免服务端向本地拥有者冗余回传
	VerifyLifetimeProperty(TEXT("TargetLocation"), COND_SkipOwner, true);
	VerifyLifetimeProperty(TEXT("TargetYaw"), COND_SkipOwner, false);

	// 继承自 UGWM_MapPOIComponent 的 StablePOIId 正常复制（COND_None）
	VerifyLifetimeProperty(TEXT("StablePOIId"), COND_None, true);

	return true;
}

// ============================================================
// OnRep_UnlockedRegions 必须用服务端完整数组替换本地缓存，不能只增不减
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyOnRepUnlockedRegionsReplaceTest,
	"GeneralWorldMap.PlayerProxy.OnRepUnlockedRegionsReplacesLocalCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyOnRepUnlockedRegionsReplaceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	APlayerState* OwnerPS = World->SpawnActor<APlayerState>();
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerState"), OwnerPS) || !TestNotNull(TEXT("PlayerController"), PC)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("MockLocalPlayer"), LocalPlayer)) return false;

	PC->PlayerState = OwnerPS;
	OwnerPS->SetOwner(PC);
	if (!TestTrue(TEXT("Proxy owner is now local"), PC->IsLocalController())) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPS);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	const FGameplayTag KeptRegion = GWM_Tags::Map::Region::MainIsland;
	const FGameplayTag PrunedRegion = GWM_Tags::Map::Region::SnowMountain;

	Subsystem->UnlockRegion(KeptRegion);
	Subsystem->UnlockRegion(PrunedRegion);
	TestTrue(TEXT("Local cache initially contains kept region"), Subsystem->IsRegionUnlocked(KeptRegion));
	TestTrue(TEXT("Local cache initially contains stale region"), Subsystem->IsRegionUnlocked(PrunedRegion));

	Proxy->UnlockedRegions.Reset();
	Proxy->UnlockedRegions.Add(KeptRegion);
	Proxy->OnRep_UnlockedRegions();

	TestTrue(TEXT("OnRep keeps authoritative region"), Subsystem->IsRegionUnlocked(KeptRegion));
	TestFalse(TEXT("OnRep prunes stale local region"), Subsystem->IsRegionUnlocked(PrunedRegion));

	return true;
}

// ============================================================
// #4: 新加标记的 OwnerPersistentId 应来自 GetResolvedPlayerPersistentId（稳定 FName）
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyMarkerOwnershipTest,
	"GeneralWorldMap.PlayerProxy.CustomMarkerOwnerUsesPersistentId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyMarkerOwnershipTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	APlayerState* OwnerPS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState"), OwnerPS)) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPS);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	const FName ExpectedId(TEXT("UnitTestPlayer_Persistent"));
	Proxy->PersistentPlayerId = ExpectedId;
	TestEqual(TEXT("GetResolvedPlayerPersistentId returns explicit ID"),
		Proxy->GetResolvedPlayerPersistentId(), ExpectedId);

	Proxy->PersistentPlayerId = NAME_None;
	OwnerPS->SetPlayerName(TEXT("HeroWarrior"));
	OwnerPS->SetPlayerId(256);
	TestEqual(TEXT("Custom player name produces stable ID without session PlayerId"),
		Proxy->GetResolvedPlayerPersistentId(), FName(TEXT("HeroWarrior")));

	OwnerPS->SetPlayerName(TEXT("Player"));
	OwnerPS->SetPlayerId(101);
	TestEqual(TEXT("Default Player name produces PlayerId_%d format"),
		Proxy->GetResolvedPlayerPersistentId(), FName(TEXT("PlayerId_101")));

	Proxy->PersistentPlayerId = ExpectedId;

	const FGameplayTag TestTag = GWM_Tags::Map::POI::Shop;
	if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
		DataAsset->CustomMarkerOptions.Add(TestTag);
		MapSubsystem->SetMapDataAsset(DataAsset);
	}

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.25f, 0.75f), TestTag);

	if (!TestEqual(TEXT("CustomMarkers.Num()"), Proxy->CustomMarkers.Num(), 1)) return false;

	const FGWM_CustomMarker& Added = Proxy->CustomMarkers[0];
	TestEqual(TEXT("Marker.OwnerPersistentId == explicit PersistentPlayerId"), Added.OwnerPersistentId, ExpectedId);
	TestTrue(TEXT("Marker.IconTag matches"), Added.IconTag == TestTag);
	TestEqual(TEXT("Marker.Normalized2D.X"), Added.Normalized2D.X, 0.25);
	TestEqual(TEXT("Marker.Normalized2D.Y"), Added.Normalized2D.Y, 0.75);

	const FGWM_PlayerMapSaveData SaveData = Proxy->CaptureMapSaveData();
	if (TestEqual(TEXT("SaveData CustomMarkers.Num()"), SaveData.CustomMarkers.Num(), 1))
	{
		TestEqual(TEXT("SaveData marker OwnerPersistentId"), SaveData.CustomMarkers[0].OwnerPersistentId, ExpectedId);
	}
	TestEqual(TEXT("SaveData PlayerPersistentId"), SaveData.PlayerPersistentId, ExpectedId);

	Proxy->CustomMarkers.Reset();
	Proxy->ApplyMapSaveData(SaveData);
	if (TestEqual(TEXT("After ApplyMapSaveData: CustomMarkers.Num()"), Proxy->CustomMarkers.Num(), 1))
	{
		TestEqual(TEXT("After ApplyMapSaveData: OwnerPersistentId preserved"), Proxy->CustomMarkers[0].OwnerPersistentId, ExpectedId);
	}

	return true;
}

// ============================================================
// 自定义标记：DataAsset 存在但 CustomMarkerOptions 为空时，服务端也应拒绝创建
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyCustomMarkerWhitelistTest,
	"GeneralWorldMap.PlayerProxy.CustomMarkerEmptyOptionsRejectsServerRequest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyCustomMarkerWhitelistTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), MapSubsystem)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("MapDataAsset"), DataAsset)) return false;
	DataAsset->CustomMarkerOptions.Reset();
	MapSubsystem->SetMapDataAsset(DataAsset);

	APlayerState* OwnerPS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PlayerState"), OwnerPS)) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPS);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();
	Proxy->PersistentPlayerId = FName(TEXT("UnitTestPlayer_Whitelist"));
	Proxy->CustomMarkerAddCooldownSeconds = 0.0f;

	const FGameplayTag DisallowedTag = GWM_Tags::Map::POI::Town;
	const FGameplayTag AllowedTag = GWM_Tags::Map::POI::Shop;

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.10f, 0.20f), DisallowedTag);
	TestEqual(TEXT("Empty CustomMarkerOptions rejects marker"), Proxy->CustomMarkers.Num(), 0);

	DataAsset->CustomMarkerOptions.Add(AllowedTag);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.30f, 0.40f), DisallowedTag);
	TestEqual(TEXT("Configured options reject unlisted marker tag"), Proxy->CustomMarkers.Num(), 0);

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(-0.01f, 0.40f), AllowedTag);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.40f, 1.01f), AllowedTag);
	{
		FVector2D NaNUV(0.40f, 0.40f);
		NaNUV.X = FMath::Sqrt(-1.f);
		Proxy->Server_AddCustomMarker_Implementation(NaNUV, AllowedTag);
	}
	TestEqual(TEXT("Out-of-range or NaN UV rejects marker"), Proxy->CustomMarkers.Num(), 0);

	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.50f, 0.60f), AllowedTag);
	if (TestEqual(TEXT("Configured CustomMarkerOptions allows matching marker"), Proxy->CustomMarkers.Num(), 1))
	{
		TestTrue(TEXT("Allowed marker tag is preserved"), Proxy->CustomMarkers[0].IconTag == AllowedTag);
	}

	return true;
}

// ============================================================
// #5: CanFastTravel 默认实现做基础校验；子类/BP 可覆盖
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyFastTravelExtensionTest,
	"GeneralWorldMap.PlayerProxy.CanFastTravelDefaultsAndExtensionPoint",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyFastTravelExtensionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	APawn* OwnerPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("OwnerPawn"), OwnerPawn)) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPawn);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	AActor* POIActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("POIActor"), POIActor)) return false;
	UGWM_MapPOIComponent* POI = NewObject<UGWM_MapPOIComponent>(POIActor);
	if (!TestNotNull(TEXT("POI"), POI)) return false;
	POI->RegisterComponent();
	POI->bCanFastTravel = true;
	POI->RegionTag = FGameplayTag();

	const FVector_NetQuantize ValidLoc(100.f, 200.f, 50.f);

	TestTrue(TEXT("Default: travel allowed when POI valid and Pawn tracked"), Proxy->CanFastTravel(POI, ValidLoc));

	POI->bCanFastTravel = false;
	TestFalse(TEXT("Default: rejected when POI.bCanFastTravel=false"), Proxy->CanFastTravel(POI, ValidLoc));
	POI->bCanFastTravel = true;

	{
		FVector_NetQuantize NaNLoc;
		NaNLoc.X = FMath::Sqrt(-1.f);
		NaNLoc.Y = 0.f;
		NaNLoc.Z = 0.f;
		TestFalse(TEXT("Default: rejected when location is NaN"), Proxy->CanFastTravel(POI, NaNLoc));
	}

	TestFalse(TEXT("Default: rejected when POI is null"), Proxy->CanFastTravel(nullptr, ValidLoc));

	const FGameplayTag GatedRegion = GWM_Tags::Map::Region::Ruins;
	POI->RegionTag = GatedRegion;
	TestFalse(TEXT("Default: rejected when region locked"), Proxy->CanFastTravel(POI, ValidLoc));

	Proxy->UnlockedRegions.Add(GatedRegion);
	TestTrue(TEXT("Default: allowed after unlocking region"), Proxy->CanFastTravel(POI, ValidLoc));

	if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
		Subsystem->SetMapDataAsset(DataAsset);

		FGWM_BakedPOIEntry NonFastTravelBaked;
		NonFastTravelBaked.StablePOIId = FGuid::NewGuid();
		NonFastTravelBaked.POIType = GWM_Tags::Map::POI::Town;
		NonFastTravelBaked.WorldLocation = FVector(2000.0f, 2000.0f, 0.0f);
		NonFastTravelBaked.bCanFastTravel = false;
		DataAsset->BakedStaticPOIs.Add(NonFastTravelBaked);

		FGWM_BakedPOIEntry FastTravelBaked;
		FastTravelBaked.StablePOIId = FGuid::NewGuid();
		FastTravelBaked.POIType = GWM_Tags::Map::POI::Shop;
		FastTravelBaked.WorldLocation = FVector(2050.0f, 2000.0f, 0.0f);
		FastTravelBaked.bCanFastTravel = true;
		FastTravelBaked.bShowWhenUnrevealed = true;
		DataAsset->BakedStaticPOIs.Add(FastTravelBaked);

		const FVector_NetQuantize BakedTargetLoc(2050.f, 2000.f, 0.f);
		TestTrue(TEXT("Default: allowed for baked fast travel POI even with adjacent non-fast-travel entry"),
			Proxy->CanFastTravel(nullptr, BakedTargetLoc));

		FastTravelBaked.bShowWhenUnrevealed = false;
		FastTravelBaked.RegionTag = GWM_Tags::Map::Region::SnowMountain;
		DataAsset->BakedStaticPOIs[1] = FastTravelBaked;

		TestFalse(TEXT("Default: rejected for baked POI when region is locked"),
			Proxy->CanFastTravel(nullptr, BakedTargetLoc));

		Proxy->UnlockedRegions.Add(GWM_Tags::Map::Region::SnowMountain);
		TestTrue(TEXT("Default: allowed for baked POI after region unlocked"),
			Proxy->CanFastTravel(nullptr, BakedTargetLoc));
	}

	{
		UFunction* CanFastTravelFn = UGWM_MapPlayerProxyComponent::StaticClass()->FindFunctionByName(FName(TEXT("CanFastTravel")));
		if (TestNotNull(TEXT("CanFastTravel UFunction is reflected"), CanFastTravelFn))
		{
			TestTrue(TEXT("CanFastTravel is BlueprintEvent (Native)"), CanFastTravelFn->HasAnyFunctionFlags(FUNC_Event));
			TestTrue(TEXT("CanFastTravel is BlueprintCallable"), CanFastTravelFn->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestTrue(TEXT("CanFastTravel has Native implementation"), CanFastTravelFn->HasAnyFunctionFlags(FUNC_Native));
		}
	}

	{
		UFunction* ResolveArrivalFn = UGWM_MapPlayerProxyComponent::StaticClass()->FindFunctionByName(FName(TEXT("ResolveFastTravelArrivalLocation")));
		if (TestNotNull(TEXT("ResolveFastTravelArrivalLocation UFunction is reflected"), ResolveArrivalFn))
		{
			TestTrue(TEXT("ResolveFastTravelArrivalLocation is BlueprintEvent (Native)"), ResolveArrivalFn->HasAnyFunctionFlags(FUNC_Event));
			TestTrue(TEXT("ResolveFastTravelArrivalLocation is BlueprintCallable"), ResolveArrivalFn->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestTrue(TEXT("ResolveFastTravelArrivalLocation has Native implementation"), ResolveArrivalFn->HasAnyFunctionFlags(FUNC_Native));
		}
	}

	{
		UFunction* ResultFn = UGWM_MapPlayerProxyComponent::StaticClass()->FindFunctionByName(FName(TEXT("Client_OnFastTravelResult")));
		if (TestNotNull(TEXT("Client_OnFastTravelResult UFunction is reflected"), ResultFn))
		{
			TestTrue(TEXT("Client_OnFastTravelResult is client RPC"), ResultFn->HasAnyFunctionFlags(FUNC_NetClient));
			TestTrue(TEXT("Client_OnFastTravelResult is reliable"), ResultFn->HasAnyFunctionFlags(FUNC_NetReliable));

			bool bHasObjectParam = false;
			bool bHasTagParam = false;
			bool bHasLocationParam = false;
			for (TFieldIterator<FProperty> It(ResultFn); It; ++It)
			{
				FProperty* Param = *It;
				if (!Param || !Param->HasAnyPropertyFlags(CPF_Parm)) continue;

				if (Param->IsA<FObjectPropertyBase>())
				{
					bHasObjectParam = true;
				}
				else if (Param->IsA<FStructProperty>())
				{
					const FStructProperty* StructParam = CastFieldChecked<FStructProperty>(Param);
					if (StructParam->Struct == FGameplayTag::StaticStruct())
					{
						bHasTagParam = true;
					}
					else if (StructParam->Struct == FVector_NetQuantize::StaticStruct())
					{
						bHasLocationParam = true;
					}
				}
			}

			TestFalse(TEXT("Client_OnFastTravelResult has no UObject pointer param"), bHasObjectParam);
			TestTrue(TEXT("Client_OnFastTravelResult carries POI tag"), bHasTagParam);
			TestTrue(TEXT("Client_OnFastTravelResult carries destination location"), bHasLocationParam);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameCaptureClearsStalePlayerDataTest,
	"GeneralWorldMap.SaveGame.CaptureFromWorldClearsStalePlayerData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameCaptureClearsStalePlayerDataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_SaveGame* Save = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FGWM_PlayerMapSaveData StaleData;
	StaleData.PlayerPersistentId = FName(TEXT("StalePlayer"));
	StaleData.UnlockedRegions.Add(GWM_Tags::Map::Region::MainIsland);
	Save->PlayerMapData.Add(StaleData);

	const int32 CapturedCount = Save->CaptureFromWorld(World, false);
	TestEqual(TEXT("No proxies captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale player map data cleared"), Save->PlayerMapData.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameMissingEntryClearsPlayerProxyTest,
	"GeneralWorldMap.SaveGame.MissingEntryClearsPlayerProxy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameMissingEntryClearsPlayerProxyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Owner"), Owner)) return false;
	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(Owner, TEXT("MapProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;

	Owner->AddOwnedComponent(Proxy);
	Proxy->PersistentPlayerId = FName(TEXT("CurrentPlayer"));
	Proxy->RegisterComponent();
	Proxy->UnlockedRegions.Add(GWM_Tags::Map::Region::MainIsland);

	FGWM_CustomMarker Marker;
	Marker.MarkerID = FGuid::NewGuid();
	Marker.IconTag = GWM_Tags::Map::POI::Shop;
	Marker.OwnerPersistentId = Proxy->PersistentPlayerId;
	Proxy->CustomMarkers.Add(Marker);

	UGWM_SaveGame* Save = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	TestTrue(TEXT("ApplyToPlayerProxy succeeds with empty saved entry"), Save->ApplyToPlayerProxy(Proxy));
	TestEqual(TEXT("Unlocked regions cleared"), Proxy->UnlockedRegions.Num(), 0);
	TestEqual(TEXT("Custom markers cleared"), Proxy->CustomMarkers.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameCaptureStandaloneSubsystemRegionsTest,
	"GeneralWorldMap.SaveGame.CaptureFromWorldStoresStandaloneSubsystemRegions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameCaptureStandaloneSubsystemRegionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Map subsystem"), Subsystem)) return false;

	const FGameplayTag RegionTag = GWM_Tags::Map::Region::MainIsland;
	Subsystem->UnlockRegion(RegionTag);

	UGWM_SaveGame* Save = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	const int32 CapturedCount = Save->CaptureFromWorld(World, false);
	TestEqual(TEXT("Standalone subsystem region captured as one local map entry"), CapturedCount, 1);
	if (TestEqual(TEXT("One fallback player map entry"), Save->PlayerMapData.Num(), 1))
	{
		TestTrue(TEXT("Captured entry contains unlocked region"), Save->PlayerMapData[0].UnlockedRegions.Contains(RegionTag));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameApplyRestoresStandaloneSubsystemRegionsTest,
	"GeneralWorldMap.SaveGame.ApplyToWorldRestoresStandaloneSubsystemRegions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameApplyRestoresStandaloneSubsystemRegionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("Map subsystem"), Subsystem)) return false;

	const FGameplayTag RegionTag = GWM_Tags::Map::Region::SnowMountain;
	TestFalse(TEXT("Region starts locked"), Subsystem->IsRegionUnlocked(RegionTag));

	UGWM_SaveGame* Save = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FGWM_PlayerMapSaveData SavedData;
	SavedData.PlayerPersistentId = FName(TEXT("StandaloneLocalPlayer"));
	SavedData.UnlockedRegions.Add(RegionTag);
	Save->PlayerMapData.Add(SavedData);

	const int32 AppliedCount = Save->ApplyToWorld(World);
	TestEqual(TEXT("Standalone subsystem fallback applied"), AppliedCount, 1);
	TestTrue(TEXT("Region restored to map subsystem"), Subsystem->IsRegionUnlocked(RegionTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_SaveGameSingleSavedPlayerFallbackRestoresProxyTest,
	"GeneralWorldMap.SaveGame.SingleSavedPlayerFallbackRestoresProxyWhenIdChanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_SaveGameSingleSavedPlayerFallbackRestoresProxyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Owner = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Owner"), Owner)) return false;
	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(Owner, TEXT("MapProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;

	Owner->AddOwnedComponent(Proxy);
	Proxy->PersistentPlayerId = FName(TEXT("CurrentMainMenuPlayer"));
	Proxy->RegisterComponent();

	const FGameplayTag RegionTag = GWM_Tags::Map::Region::Ruins;
	UGWM_SaveGame* Save = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FGWM_PlayerMapSaveData LegacySavedData;
	LegacySavedData.PlayerPersistentId = FName(TEXT("LegacyMainMenuPlayer"));
	LegacySavedData.UnlockedRegions.Add(RegionTag);
	Save->PlayerMapData.Add(LegacySavedData);

	TestTrue(TEXT("Single saved player fallback apply succeeds"), Save->ApplyToPlayerProxy(Proxy));
	TestTrue(TEXT("Proxy receives saved region despite changed id"), Proxy->UnlockedRegions.Contains(RegionTag));

	return true;
}

// ============================================================
// #12: POI 缺失设计时 StablePOIId 时，自动基于 Owner 路径生成确定性 GUID
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_POIDeterministicFallbackGuidTest,
	"GeneralWorldMap.POI.DeterministicFallbackGuidTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_POIDeterministicFallbackGuidTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor"), TestActor)) return false;

	UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(TestActor, TEXT("TestPOIComp"));
	if (!TestNotNull(TEXT("POIComp"), POIComp)) return false;
	TestActor->AddOwnedComponent(POIComp);
	POIComp->RegisterComponent();

	const FGuid GeneratedGuid = POIComp->GetStablePOIId();
	TestTrue(TEXT("Generated fallback GUID is valid"), GeneratedGuid.IsValid());

	const FGuid ExpectedGuid = FGuid::NewDeterministicGuid(TestActor->GetPathName());
	TestEqual(TEXT("Generated fallback GUID is deterministic based on Actor path"), GeneratedGuid, ExpectedGuid);

	return true;
}

// ============================================================
// 客户端新开局（初始 0 解锁区域）探索解锁第一个区域广播验证
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGWM_MapPlayerProxyFirstRuntimeRegionUnlocksBroadcastsAfterEmptyBeginPlayTest,
	"GeneralWorldMap.PlayerProxy.FirstRuntimeRegionUnlocksBroadcastsAfterEmptyBeginPlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyFirstRuntimeRegionUnlocksBroadcastsAfterEmptyBeginPlayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	APlayerState* OwnerPS = World->SpawnActor<APlayerState>();
	APlayerController* PC = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("PlayerState"), OwnerPS) || !TestNotNull(TEXT("PlayerController"), PC)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("MockLocalPlayer"), LocalPlayer)) return false;

	PC->PlayerState = OwnerPS;
	OwnerPS->SetOwner(PC);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPS, TEXT("EmptyProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;

	Proxy->RegisterComponent();
	OwnerPS->DispatchBeginPlay();
	TestTrue(TEXT("Proxy has begun play"), Proxy->HasBegunPlay());
	TestEqual(TEXT("Initially 0 unlocked regions"), Proxy->UnlockedRegions.Num(), 0);

	int32 BroadcastCount = 0;
	FGameplayTag LastBroadcastTag;
	Proxy->OnRegionUnlockedForOwnerNative.AddLambda([&BroadcastCount, &LastBroadcastTag](const FGameplayTag& Tag)
	{
		BroadcastCount++;
		LastBroadcastTag = Tag;
	});

	int32 SubsystemBroadcastCount = 0;
	FGameplayTag LastSubsystemBroadcastTag;
	Subsystem->OnRegionUnlockedNative.AddLambda([&SubsystemBroadcastCount, &LastSubsystemBroadcastTag](const FGameplayTag& Tag)
	{
		SubsystemBroadcastCount++;
		LastSubsystemBroadcastTag = Tag;
	});

	const FGameplayTag FirstRegion = GWM_Tags::Map::Region::MainIsland;
	Proxy->UnlockedRegions.Add(FirstRegion);
	Proxy->OnRep_UnlockedRegions();

	TestEqual(TEXT("First unlocked region triggers broadcast"), BroadcastCount, 1);
	TestEqual(TEXT("Broadcast tag matches first region"), LastBroadcastTag, FirstRegion);
	TestEqual(TEXT("Subsystem first unlocked region triggers broadcast"), SubsystemBroadcastCount, 1);
	TestEqual(TEXT("Subsystem broadcast tag matches first region"), LastSubsystemBroadcastTag, FirstRegion);
	TestTrue(TEXT("Subsystem has first region unlocked"), Subsystem->IsRegionUnlocked(FirstRegion));

	const FGameplayTag SecondRegion = GWM_Tags::Map::Region::SnowMountain;
	Proxy->UnlockedRegions.Add(SecondRegion);
	Proxy->OnRep_UnlockedRegions();

	TestEqual(TEXT("Second unlocked region triggers broadcast"), BroadcastCount, 2);
	TestEqual(TEXT("Broadcast tag matches second region"), LastBroadcastTag, SecondRegion);
	TestEqual(TEXT("Subsystem second unlocked region triggers broadcast"), SubsystemBroadcastCount, 2);
	TestEqual(TEXT("Subsystem broadcast tag matches second region"), LastSubsystemBroadcastTag, SecondRegion);
	TestTrue(TEXT("Subsystem has second region unlocked"), Subsystem->IsRegionUnlocked(SecondRegion));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_MapPlayerProxyTargetYawLocalTrackingTest,
	"GeneralWorldMap.PlayerProxy.TargetYawTracksLocalControllerRotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyTargetYawLocalTrackingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	APlayerState* OwnerPS = World->SpawnActor<APlayerState>();
	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PS"), OwnerPS) || !TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Pawn"), Pawn)) return false;

	ULocalPlayer* LocalPlayer = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(Pawn);
	Pawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();

	PC->PlayerState = OwnerPS;
	OwnerPS->SetOwner(PC);
	PC->Possess(Pawn);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerPS, TEXT("YawTestProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;

	Proxy->RegisterComponent();
	OwnerPS->DispatchBeginPlay();

	World->TimeSeconds = 1.0;
	Pawn->SetActorRotation(FRotator(0.0f, 45.0f, 0.0f));
	const FRotator ControlRot(0.0f, 135.0f, 0.0f);
	PC->SetControlRotation(ControlRot);
	if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
	{
		FMinimalViewInfo POV = CamMgr->GetCameraCacheView();
		POV.Rotation = ControlRot;
		CamMgr->FillCameraCache(POV);
	}

	Proxy->TickComponent(0.016f, ELevelTick::LEVELTICK_All, nullptr);

	TestEqual(TEXT("TargetYaw immediately tracks local controller control rotation"), Proxy->TargetYaw, 135.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_RegionUnlockVolumeSaveRestoreTest,
	"GeneralWorldMap.RegionUnlockVolume.CollisionRestoredOnSaveReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_RegionUnlockVolumeSaveRestoreTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	AGWM_RegionUnlockVolume* Volume = World->SpawnActor<AGWM_RegionUnlockVolume>();
	if (!TestNotNull(TEXT("Volume"), Volume)) return false;

	const FGameplayTag RegionTag = GWM_Tags::Map::Region::MainIsland;
	Volume->RegionToUnlock = RegionTag;
	Volume->bDestroyOnUnlock = true;

	Subsystem->UnlockRegion(RegionTag);
	Volume->DispatchBeginPlay();
	TestFalse(TEXT("Collision disabled when region is unlocked"), Volume->GetActorEnableCollision());

	Subsystem->ReplaceUnlockedRegions(TArray<FGameplayTag>());
	TestTrue(TEXT("Collision restored after save replacement without unlocking region"), Volume->GetActorEnableCollision());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_RegionUnlockVolumeListenServerCollisionTest,
	"GeneralWorldMap.RegionUnlockVolume.ListenServerMultiplayerCollisionMaintained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_RegionUnlockVolumeListenServerCollisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld(/*bInListenServer*/ true);
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	TestEqual(TEXT("World is ListenServer"), World->GetNetMode(), NM_ListenServer);

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapManagerSubsystem"), Subsystem)) return false;

	AGWM_RegionUnlockVolume* Volume = World->SpawnActor<AGWM_RegionUnlockVolume>();
	if (!TestNotNull(TEXT("Volume"), Volume)) return false;

	const FGameplayTag RegionTag = GWM_Tags::Map::Region::MainIsland;
	Volume->RegionToUnlock = RegionTag;
	Volume->bDestroyOnUnlock = true;

	Subsystem->UnlockRegion(RegionTag);
	TestTrue(TEXT("Region is unlocked on Host Subsystem"), Subsystem->IsRegionUnlocked(RegionTag));

	Volume->DispatchBeginPlay();
	TestTrue(TEXT("Collision MUST remain enabled on Listen Server even when host has unlocked region"), Volume->GetActorEnableCollision());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_GridTilesCoordinateMappingTest,
	"GeneralWorldMap.MapDataAsset.GridTilesCoordinateMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_GridTilesCoordinateMappingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FGWM_ScopedFeatureConfigOverride ScopedConfig(GWM_TestFixtures::MakeCleanTestFeatureConfig());

	UGWM_MapDataAsset* Asset = NewObject<UGWM_MapDataAsset>(GetTransientPackage());
	if (!TestNotNull(TEXT("DataAsset"), Asset)) return false;

	Asset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	Asset->GlobalMapBounds.Extent = FVector2D(100000.0f, 100000.0f);

	const int32 GridX = 2;
	const int32 GridY = 2;

	for (int32 Row = 0; Row < GridY; ++Row)
	{
		for (int32 Col = 0; Col < GridX; ++Col)
		{
			FGWM_MapTileConfig Tile;
			UGWM_MapDataAsset::CalculateGridTilePlacement(Asset->GlobalMapBounds, GridX, GridY, Col, Row, Tile.WorldCenter, Tile.WorldExtent);
			Tile.ZOrder = 0;
			Asset->MapTiles.Add(Tile);
		}
	}

	TestEqual(TEXT("Total generated tiles"), Asset->MapTiles.Num(), 4);

	const FGWM_MapTileConfig& Tile00 = Asset->MapTiles[0];
	TestEqual(TEXT("Tile 0_0 CenterX (North)"), Tile00.WorldCenter.X, 50000.0);
	TestEqual(TEXT("Tile 0_0 CenterY (West)"), Tile00.WorldCenter.Y, -50000.0);

	const FGWM_MapTileConfig& Tile10 = Asset->MapTiles[1];
	TestEqual(TEXT("Tile 1_0 CenterX (North)"), Tile10.WorldCenter.X, 50000.0);
	TestEqual(TEXT("Tile 1_0 CenterY (East)"), Tile10.WorldCenter.Y, 50000.0);

	const FGWM_MapTileConfig& Tile01 = Asset->MapTiles[2];
	TestEqual(TEXT("Tile 0_1 CenterX (South)"), Tile01.WorldCenter.X, -50000.0);
	TestEqual(TEXT("Tile 0_1 CenterY (West)"), Tile01.WorldCenter.Y, -50000.0);

	const FGWM_MapTileConfig& Tile11 = Asset->MapTiles[3];
	TestEqual(TEXT("Tile 1_1 CenterX (South)"), Tile11.WorldCenter.X, -50000.0);
	TestEqual(TEXT("Tile 1_1 CenterY (East)"), Tile11.WorldCenter.Y, 50000.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_MapPlayerProxyReloadIdenticalSaveTest,
	"GeneralWorldMap.PlayerProxy.ReloadIdenticalSaveDoesNotSuppressRuntimeUnlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyReloadIdenticalSaveTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor"), OwnerActor)) return false;

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(OwnerActor);
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Proxy->RegisterComponent();

	const FGameplayTag RegionA = GWM_Tags::Map::Region::MainIsland;
	const FGameplayTag RegionB = GWM_Tags::Map::Region::SnowMountain;

	Proxy->InitialSyncEpoch = 1;
	Proxy->InitialSyncRegionCount = 1;
	Proxy->UnlockedRegions.Add(RegionA);
	Proxy->OnRep_UnlockedRegions();

	TestEqual(TEXT("LastHandledSyncEpoch aligned to 1"), Proxy->LastHandledSyncEpoch, (uint8)1);
	TestTrue(TEXT("Initially marked as received"), Proxy->bHasReceivedInitialUnlockedRegions);

	Proxy->InitialSyncEpoch = 2;
	Proxy->OnRep_InitialSyncEpoch();

	TestEqual(TEXT("LastHandledSyncEpoch aligned to 2 after identical save reload"), Proxy->LastHandledSyncEpoch, (uint8)2);

	bool bBroadcastReceived = false;
	FGameplayTag BroadcastTag;
	Proxy->OnRegionUnlockedForOwnerNative.AddLambda([&bBroadcastReceived, &BroadcastTag](FGameplayTag NewTag)
	{
		bBroadcastReceived = true;
		BroadcastTag = NewTag;
	});

	Proxy->UnlockedRegions.Add(RegionB);
	Proxy->OnRep_UnlockedRegions();

	TestTrue(TEXT("Runtime discovery broadcast must NOT be suppressed by save reload"), bBroadcastReceived);
	TestEqual(TEXT("Broadcasted region matches newly discovered region"), BroadcastTag, RegionB);

	return true;
}

// ============================================================
// P2-18 修复：真实 APlayerState 跨玩家删除拦截 + ListenServer 清空主追踪
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_MapPlayerProxyCustomMarkerRemovalClearsTrackingIdTest,
	"GeneralWorldMap.PlayerProxy.CustomMarkerRemovalClearsTrackingId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MapPlayerProxyCustomMarkerRemovalClearsTrackingIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld(/*bInListenServer*/ true);
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->GlobalMapBounds.Center = FVector2D::ZeroVector;
	DataAsset->GlobalMapBounds.Extent = FVector2D(10000.0f, 10000.0f);
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	MapSub->SetMapDataAsset(DataAsset);

	// 1. 构建真实带 APlayerState 的房主与远端队友
	APlayerController* HostPC = World->SpawnActor<APlayerController>();
	APlayerState* HostPS = World->SpawnActor<APlayerState>();
	APlayerState* TeammatePS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("HostPC"), HostPC) || !TestNotNull(TEXT("HostPS"), HostPS) || !TestNotNull(TEXT("TeammatePS"), TeammatePS)) return false;

	ULocalPlayer* HostLP = TestWorld.AttachLocalPlayer(HostPC);
	if (!TestNotNull(TEXT("HostLP"), HostLP)) return false;

	HostPS->SetPlayerName(TEXT("HostAlice"));
	HostPS->SetPlayerId(101);
	HostPC->PlayerState = HostPS;
	HostPS->SetOwner(HostPC);

	TeammatePS->SetPlayerName(TEXT("RemoteBob"));
	TeammatePS->SetPlayerId(102);

	UGWM_MapPlayerProxyComponent* HostProxy = NewObject<UGWM_MapPlayerProxyComponent>(HostPS, TEXT("HostProxy"));
	UGWM_MapPlayerProxyComponent* TeammateProxy = NewObject<UGWM_MapPlayerProxyComponent>(TeammatePS, TEXT("TeammateProxy"));
	if (!TestNotNull(TEXT("HostProxy"), HostProxy) || !TestNotNull(TEXT("TeammateProxy"), TeammateProxy)) return false;

	HostPS->AddOwnedComponent(HostProxy);
	HostProxy->RegisterComponent();
	HostProxy->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(HostProxy);

	TeammatePS->AddOwnedComponent(TeammateProxy);
	TeammateProxy->RegisterComponent();
	TeammateProxy->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(TeammateProxy);

	const FName HostOwnerId = HostProxy->GetResolvedPlayerPersistentId();
	const FName TeammateOwnerId = TeammateProxy->GetResolvedPlayerPersistentId();
	TestEqual(TEXT("HostOwnerId is HostAlice"), HostOwnerId, FName(TEXT("HostAlice")));
	TestEqual(TEXT("TeammateOwnerId is RemoteBob"), TeammateOwnerId, FName(TEXT("RemoteBob")));
	TestNotEqual(TEXT("Two players have distinct persistent IDs"), HostOwnerId, TeammateOwnerId);

	// 2. Host 添加己方标记，并混入一条归属远端队友的标记验证服务端归属拦截
	HostProxy->Server_AddCustomMarker_Implementation(FVector2D(0.4f, 0.4f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("Host added 1 own marker"), HostProxy->CustomMarkers.Num(), 1)) return false;
	const FGuid OwnMarkerId = HostProxy->CustomMarkers[0].MarkerID;

	FGWM_CustomMarker ForeignMarker;
	ForeignMarker.MarkerID = FGuid::NewGuid();
	ForeignMarker.Normalized2D = FVector2D(0.6f, 0.6f);
	ForeignMarker.IconTag = GWM_Tags::Map::POI::Shop;
	ForeignMarker.OwnerPersistentId = TeammateOwnerId;
	HostProxy->CustomMarkers.Add(ForeignMarker);

	// 将己方标记设为当前主追踪目标（同时同步至 ListenServer 本地 TrackingSub）
	FGWM_TrackableId TrackedId;
	TrackedId.StableId = OwnMarkerId;
	TrackedId.SemanticTag = GWM_Tags::Map::POI::Shop;
	HostProxy->ReplicatedPrimaryTargetId = TrackedId;
	TestTrue(TEXT("TrackingSub tracks own marker"), TrackingSub->SetPrimaryTarget(TrackedId));

	// 3. 跨玩家删除拦截：Host 尝试删除归属 RemoteBob 的标记必须被拒绝
	HostProxy->Server_RemoveCustomMarker_Implementation(ForeignMarker.MarkerID);
	TestEqual(TEXT("Cross-player marker deletion is blocked"), HostProxy->CustomMarkers.Num(), 2);
	TestTrue(TEXT("Tracked target unaffected by blocked deletion"), HostProxy->ReplicatedPrimaryTargetId.IsValid());

	// 4. 远端代理尝试删除 Host 的 MarkerID 同样无法影响 Host 的标记
	TeammateProxy->Server_RemoveCustomMarker_Implementation(OwnMarkerId);
	TestEqual(TEXT("Remote proxy cannot remove Host marker"), HostProxy->CustomMarkers.Num(), 2);

	// 5. 合法删除己方标记：成功移除己方标记、保留他人标记、同时清除 ReplicatedPrimaryTargetId 与本地 TrackingSub
	HostProxy->Server_RemoveCustomMarker_Implementation(OwnMarkerId);
	TestEqual(TEXT("Only foreign marker remains after removing own marker"), HostProxy->CustomMarkers.Num(), 1);
	if (HostProxy->CustomMarkers.Num() == 1)
	{
		TestEqual(TEXT("Remaining marker belongs to RemoteBob"), HostProxy->CustomMarkers[0].MarkerID, ForeignMarker.MarkerID);
	}
	TestFalse(TEXT("ReplicatedPrimaryTargetId cleared after removing tracked marker"), HostProxy->ReplicatedPrimaryTargetId.IsValid());
	TestFalse(TEXT("ListenServer local TrackingSubsystem cleared without ghost tracking"), TrackingSub->GetPrimaryTargetId().IsValid());
	TestEqual(TEXT("ListenServer TrackingState returns to Invalid"), TrackingSub->GetTrackingState(), EGWM_TrackingTargetState::Invalid);

	return true;
}

// ============================================================
// 回归测试（P0-01 / P1-09）：多玩家持久化 ID、Save->Load->Save 闭环与离线队友保护
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_MultiplayerPersistentIdAndSaveLoopTest,
	"GeneralWorldMap.SaveGame.MultiplayerPersistentIdAndSaveLoadLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_MultiplayerPersistentIdAndSaveLoopTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld(/*bInListenServer*/ true);
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;
	TestEqual(TEXT("World is ListenServer"), World->GetNetMode(), NM_ListenServer);

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	MapSub->SetMapDataAsset(DataAsset);

	const FString UniqueSlotName = FString::Printf(TEXT("GWM_UT_MP_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	GWM_TestFixtures::FGWM_ScopedSaveSlotGuard SlotGuard(UniqueSlotName);

	// 1. 生成 Alice、Bob 与模拟 Bot
	APlayerState* PS_Alice = World->SpawnActor<APlayerState>();
	APlayerState* PS_Bob = World->SpawnActor<APlayerState>();
	APlayerState* PS_Bot = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PS_Alice"), PS_Alice) || !TestNotNull(TEXT("PS_Bob"), PS_Bob) || !TestNotNull(TEXT("PS_Bot"), PS_Bot)) return false;

	PS_Alice->SetPlayerName(TEXT("Alice"));
	PS_Alice->SetPlayerId(256);
	PS_Bob->SetPlayerName(TEXT("Bob"));
	PS_Bob->SetPlayerId(257);
	PS_Bot->SetPlayerName(TEXT("DemoBot"));
	PS_Bot->SetPlayerId(258);

	UGWM_MapPlayerProxyComponent* ProxyAlice = NewObject<UGWM_MapPlayerProxyComponent>(PS_Alice, TEXT("ProxyAlice"));
	UGWM_MapPlayerProxyComponent* ProxyBob = NewObject<UGWM_MapPlayerProxyComponent>(PS_Bob, TEXT("ProxyBob"));
	UGWM_MapPlayerProxyComponent* ProxyBot = NewObject<UGWM_MapPlayerProxyComponent>(PS_Bot, TEXT("ProxyBot"));
	if (!TestNotNull(TEXT("ProxyAlice"), ProxyAlice) || !TestNotNull(TEXT("ProxyBob"), ProxyBob) || !TestNotNull(TEXT("ProxyBot"), ProxyBot)) return false;

	PS_Alice->AddOwnedComponent(ProxyAlice);
	ProxyAlice->RegisterComponent();
	ProxyAlice->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(ProxyAlice);

	PS_Bob->AddOwnedComponent(ProxyBob);
	ProxyBob->RegisterComponent();
	ProxyBob->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(ProxyBob);

	PS_Bot->AddOwnedComponent(ProxyBot);
	ProxyBot->bIsSimulatedBotProxy = true;
	ProxyBot->RegisterComponent();
	MapSub->RegisterPlayerProxy(ProxyBot);

	// 验证多人下绝不追加瞬态 _P%d 后缀
	TestEqual(TEXT("Alice ID has no _P256 suffix in multiplayer"), ProxyAlice->GetResolvedPlayerPersistentId(), FName(TEXT("Alice")));
	TestEqual(TEXT("Bob ID has no _P257 suffix in multiplayer"), ProxyBob->GetResolvedPlayerPersistentId(), FName(TEXT("Bob")));
	TestTrue(TEXT("Bot proxy identified by IsBotProxy()"), ProxyBot->IsBotProxy());

	// 2. 各自解锁不同区域并添加自定义标记
	TestTrue(TEXT("Alice unlocks MainIsland"), ProxyAlice->UnlockRegionForOwner(GWM_Tags::Map::Region::MainIsland));
	ProxyAlice->Server_AddCustomMarker_Implementation(FVector2D(0.2f, 0.2f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("Alice has 1 marker"), ProxyAlice->CustomMarkers.Num(), 1)) return false;
	const FGuid AliceMarkerId = ProxyAlice->CustomMarkers[0].MarkerID;

	TestTrue(TEXT("Bob unlocks SnowMountain"), ProxyBob->UnlockRegionForOwner(GWM_Tags::Map::Region::SnowMountain));
	ProxyBob->Server_AddCustomMarker_Implementation(FVector2D(0.8f, 0.8f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("Bob has 1 marker"), ProxyBob->CustomMarkers.Num(), 1)) return false;
	const FGuid BobMarkerId = ProxyBob->CustomMarkers[0].MarkerID;

	ProxyBot->UnlockedRegions.Add(GWM_Tags::Map::Region::Ruins);

	// 3. Save #1 到隔离测试槽位（验证 Bot 被跳过）
	TestTrue(TEXT("SaveWorldMapToSlot #1 succeeds"), UGWM_SaveGame::SaveWorldMapToSlot(World, UniqueSlotName));
	UGWM_SaveGame* LoadedCheck1 = UGWM_SaveGame::LoadFromSlot(UniqueSlotName, 0, false);
	if (!TestNotNull(TEXT("LoadedCheck1"), LoadedCheck1)) return false;
	TestEqual(TEXT("Save #1 stores exactly 2 real players (Bot excluded)"), LoadedCheck1->PlayerMapData.Num(), 2);

	// 4. 模拟断线重连：会话 PlayerId 变更（256/257 -> 900/901），清空运行态后 Load #1
	PS_Alice->SetPlayerId(900);
	PS_Bob->SetPlayerId(901);
	ProxyAlice->UnlockedRegions.Reset();
	ProxyAlice->CustomMarkers.Reset();
	ProxyBob->UnlockedRegions.Reset();
	ProxyBob->CustomMarkers.Reset();

	const int32 AppliedCount = UGWM_SaveGame::LoadWorldMapFromSlot(World, UniqueSlotName);
	TestEqual(TEXT("Load #1 restores 2 real players"), AppliedCount, 2);
	TestTrue(TEXT("Alice restored MainIsland after reconnect"), ProxyAlice->HasUnlockedRegion(GWM_Tags::Map::Region::MainIsland));
	TestTrue(TEXT("Bob restored SnowMountain after reconnect"), ProxyBob->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain));
	TestEqual(TEXT("Alice PersistentPlayerId not mutated by ApplyMapSaveData"), ProxyAlice->PersistentPlayerId, NAME_None);
	TestEqual(TEXT("Alice resolved ID remains Alice without double suffix"), ProxyAlice->GetResolvedPlayerPersistentId(), FName(TEXT("Alice")));
	TestEqual(TEXT("Alice restored 1 marker"), ProxyAlice->CustomMarkers.Num(), 1);
	TestEqual(TEXT("Bob restored 1 marker"), ProxyBob->CustomMarkers.Num(), 1);

	// 读档后 Alice 必须能够删除自己的标记（验证无双后缀失配）
	ProxyAlice->Server_RemoveCustomMarker_Implementation(AliceMarkerId);
	TestEqual(TEXT("Alice can delete own restored marker after Save->Load"), ProxyAlice->CustomMarkers.Num(), 0);

	// 5. Save #2 -> Load #2 闭环 + 离线队友保护（Bob 离线后 Alice 存档不得抹除 Bob 进度）
	ProxyAlice->Server_AddCustomMarker_Implementation(FVector2D(0.35f, 0.35f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("Alice re-added 1 marker"), ProxyAlice->CustomMarkers.Num(), 1)) return false;
	const FGuid AliceMarkerId2 = ProxyAlice->CustomMarkers[0].MarkerID;

	TestTrue(TEXT("Alice unlocks Ruins"), ProxyAlice->UnlockRegionForOwner(GWM_Tags::Map::Region::Ruins));

	// 模拟 Bob 离线离开房间
	MapSub->UnregisterPlayerProxy(ProxyBob);
	PS_Bob->Destroy();

	TestTrue(TEXT("SaveWorldMapToSlot #2 with offline teammate succeeds"), UGWM_SaveGame::SaveWorldMapToSlot(World, UniqueSlotName));

	UGWM_SaveGame* LoadedCheck2 = UGWM_SaveGame::LoadFromSlot(UniqueSlotName, 0, false);
	if (!TestNotNull(TEXT("LoadedCheck2"), LoadedCheck2)) return false;
	TestEqual(TEXT("Offline teammate Bob entry preserved in save slot"), LoadedCheck2->PlayerMapData.Num(), 2);

	FGWM_PlayerMapSaveData SavedBob;
	TestTrue(TEXT("Saved data still contains offline Bob"), LoadedCheck2->FindPlayerData(FName(TEXT("Bob")), SavedBob));
	TestTrue(TEXT("Offline Bob retains SnowMountain"), SavedBob.UnlockedRegions.Contains(GWM_Tags::Map::Region::SnowMountain));
	TestEqual(TEXT("Offline Bob retains his custom marker"), SavedBob.CustomMarkers.Num(), 1);
	if (SavedBob.CustomMarkers.Num() == 1)
	{
		TestEqual(TEXT("Offline Bob marker ID intact"), SavedBob.CustomMarkers[0].MarkerID, BobMarkerId);
	}

	// 二次读档后 Alice 依然可删除自己的标记且无任何双后缀污染
	ProxyAlice->CustomMarkers.Reset();
	TestEqual(TEXT("Load #2 restores online Alice"), UGWM_SaveGame::LoadWorldMapFromSlot(World, UniqueSlotName), 1);
	TestEqual(TEXT("Alice marker restored on Load #2"), ProxyAlice->CustomMarkers.Num(), 1);
	ProxyAlice->Server_RemoveCustomMarker_Implementation(AliceMarkerId2);
	TestEqual(TEXT("Alice can delete own marker after Save->Load->Save->Load loop"), ProxyAlice->CustomMarkers.Num(), 0);

	// 6. ListenServer 下禁止单条存档回退张冠李戴（P1-09）
	UGWM_SaveGame* StrangerSingleSave = NewObject<UGWM_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("StrangerSingleSave"), StrangerSingleSave)) return false;
	FGWM_PlayerMapSaveData StrangerData;
	StrangerData.PlayerPersistentId = FName(TEXT("StrangerPlayer"));
	StrangerData.UnlockedRegions.Add(GWM_Tags::Map::Region::SnowMountain);
	StrangerSingleSave->PlayerMapData.Add(StrangerData);

	TestTrue(TEXT("ApplyToPlayerProxy executes cleanly for unmatched player"), StrangerSingleSave->ApplyToPlayerProxy(ProxyAlice));
	TestFalse(TEXT("ListenServer MUST NOT fallback stranger single save onto Alice"),
		ProxyAlice->HasUnlockedRegion(GWM_Tags::Map::Region::SnowMountain));

	return true;
}

// ============================================================
// 回归测试（P0-02 / P1-03 / P1-05）：快传滞留保护重入、关闭扫描不冻结与离线烘焙 POI 精确 ID 校验
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_FastTravelLatentHoldAndBakedIdTest,
	"GeneralWorldMap.PlayerProxy.FastTravelLatentGroundHoldAndBakedPOIIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_FastTravelLatentHoldAndBakedIdTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;
	World->TimeSeconds = 10.0;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	MapSub->SetMapDataAsset(DataAsset);

	// 1. 生成可受控角色与玩家代理
	APlayerController* PC = World->SpawnActor<APlayerController>();
	ACharacter* Char = World->SpawnActor<ACharacter>(FVector(0.0f, 0.0f, 200.0f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("Character"), Char)) return false;
	UCharacterMovementComponent* CMC = Char->GetCharacterMovement();
	if (!TestNotNull(TEXT("CharacterMovementComponent"), CMC)) return false;

	PC->Possess(Char);
	CMC->SetMovementMode(MOVE_Walking);

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(Char, TEXT("FTProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	Char->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	Proxy->FastTravelCooldownSeconds = 1.0f;
	MapSub->RegisterPlayerProxy(Proxy);

	// 2. 在 (10000, 10000, 0) 搭建静态地面碰撞盒（顶面 Z = 50）
	AActor* FloorActor = World->SpawnActor<AActor>(FVector(10000.0f, 10000.0f, 0.0f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("FloorActor"), FloorActor)) return false;
	UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("FloorBox"));
	FloorBox->SetBoxExtent(FVector(600.0f, 600.0f, 50.0f));
	FloorBox->SetCollisionObjectType(ECC_WorldStatic);
	FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
	FloorActor->SetRootComponent(FloorBox);
	FloorBox->RegisterComponent();
	FloorActor->SetActorLocation(FVector(10000.0f, 10000.0f, 0.0f));

	// 确认物理世界碰撞探测有效：有地面区命中，虚空区未命中
	FHitResult SanityHit;
	TestTrue(TEXT("Sanity check: grounded area hits ECC_WorldStatic floor"),
		World->LineTraceSingleByChannel(SanityHit, FVector(10000.0f, 10000.0f, 300.0f), FVector(10000.0f, 10000.0f, -200.0f), ECC_WorldStatic));
	TestFalse(TEXT("Sanity check: void area has no ground"),
		World->LineTraceSingleByChannel(SanityHit, FVector(50000.0f, 50000.0f, 5200.0f), FVector(50000.0f, 50000.0f, 4000.0f), ECC_WorldStatic));

	// 3. 创建虚空目标 POI_Void 与有地面目标 POI_Grounded
	AActor* VoidPOIActor = World->SpawnActor<AActor>(FVector(50000.0f, 50000.0f, 5000.0f), FRotator::ZeroRotator);
	AActor* GroundPOIActor = World->SpawnActor<AActor>(FVector(10000.0f, 10000.0f, 50.0f), FRotator(0.0f, 135.0f, 0.0f));
	if (!TestNotNull(TEXT("VoidPOIActor"), VoidPOIActor) || !TestNotNull(TEXT("GroundPOIActor"), GroundPOIActor)) return false;

	USceneComponent* VoidRoot = NewObject<USceneComponent>(VoidPOIActor);
	VoidPOIActor->SetRootComponent(VoidRoot);
	VoidRoot->RegisterComponent();
	VoidPOIActor->SetActorLocation(FVector(50000.0f, 50000.0f, 5000.0f));

	UGWM_MapPOIComponent* VoidPOI = NewObject<UGWM_MapPOIComponent>(VoidPOIActor);
	VoidPOI->StablePOIId = FGuid::NewGuid();
	VoidPOI->POIType = GWM_Tags::Map::POI::Town;
	VoidPOI->bCanFastTravel = true;
	VoidPOI->bShowWhenUnrevealed = true;
	VoidPOI->TeleportOffset = FVector(0.0f, 0.0f, 120.0f);
	VoidPOIActor->AddInstanceComponent(VoidPOI);
	MapSub->RegisterPOI(VoidPOI);

	USceneComponent* GroundRoot = NewObject<USceneComponent>(GroundPOIActor);
	GroundPOIActor->SetRootComponent(GroundRoot);
	GroundRoot->RegisterComponent();
	GroundPOIActor->SetActorLocationAndRotation(FVector(10000.0f, 10000.0f, 50.0f), FRotator(0.0f, 135.0f, 0.0f));

	UGWM_MapPOIComponent* GroundPOI = NewObject<UGWM_MapPOIComponent>(GroundPOIActor);
	GroundPOI->StablePOIId = FGuid::NewGuid();
	GroundPOI->POIType = GWM_Tags::Map::POI::Shop;
	GroundPOI->bCanFastTravel = true;
	GroundPOI->bShowWhenUnrevealed = true;
	GroundPOI->TeleportOffset = FVector(0.0f, 0.0f, 150.0f);
	GroundPOIActor->AddInstanceComponent(GroundPOI);
	MapSub->RegisterPOI(GroundPOI);

	// 4. 首次传送至虚空目标 -> 进入 MOVE_None 滞留地面保护
	TestTrue(TEXT("First fast travel to void succeeds"), MapSub->RequestFastTravelToPOI(PC, VoidPOI->GetStablePOIId()));
	TestEqual(TEXT("Character enters MOVE_None while awaiting latent ground"), CMC->MovementMode.GetValue(), MOVE_None);

	// 冷却内（+0.5s < 1.0s）二次传送被拒，维持挂起
	World->TimeSeconds = 10.5;
	TestFalse(TEXT("Fast travel rejected during 1.0s cooldown"), MapSub->RequestFastTravelToPOI(PC, GroundPOI->GetStablePOIId()));
	TestEqual(TEXT("Character remains MOVE_None while cooldown rejects re-entry"), CMC->MovementMode.GetValue(), MOVE_None);

	// 冷却刚过（+1.1s >= 1.0s，仍处于 4.5s 滞留等待窗内）二次传送到有地面目标 -> 必须恢复 MOVE_Walking 且对齐视角朝向
	World->TimeSeconds = 11.1;
	TestTrue(TEXT("Second fast travel to grounded target succeeds"), MapSub->RequestFastTravelToPOI(PC, GroundPOI->GetStablePOIId()));
	TestEqual(TEXT("Second fast travel to grounded target restores MOVE_Walking (P0-02)"), CMC->MovementMode.GetValue(), MOVE_Walking);
	TestNearlyEqual(TEXT("Controller rotation updated to destination POI Yaw (P1-05)"), PC->GetControlRotation().Yaw, 135.0, 0.5);

	// 5. 关闭 bEnableFastTravelGroundSweep=false 时传送至虚空绝不得冻结为 MOVE_None（P0-02）
	{
		FGWM_FeatureConfig NoSweepConfig = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		NoSweepConfig.bEnableFastTravelGroundSweep = false;
		NoSweepConfig.bEnableFastTravelLatentGroundHold = true;
		FGWM_ScopedFeatureConfigOverride ScopedNoSweep(NoSweepConfig);

		World->TimeSeconds = 13.0;
		TestTrue(TEXT("Fast travel succeeds with bEnableFastTravelGroundSweep=false"), MapSub->RequestFastTravelToPOI(PC, VoidPOI->GetStablePOIId()));
		TestNotEqual(TEXT("Character does not freeze in MOVE_None when ground sweep disabled"), CMC->MovementMode.GetValue(), MOVE_None);
	}

	// 6. 滞留保护中调用 SetFastTravelSafetyOptions(false, true) 必须立即解冻恢复 MOVE_Walking
	World->TimeSeconds = 15.0;
	TestTrue(TEXT("Fast travel re-enters MOVE_None hold when sweep re-enabled"), MapSub->RequestFastTravelToPOI(PC, VoidPOI->GetStablePOIId()));
	TestEqual(TEXT("Character is frozen in MOVE_None"), CMC->MovementMode.GetValue(), MOVE_None);
	Proxy->SetFastTravelSafetyOptions(false, true);
	TestEqual(TEXT("Disabling ground sweep via SetFastTravelSafetyOptions immediately unfreezes character"), CMC->MovementMode.GetValue(), MOVE_Walking);

	// 7. 离线相邻/同坐标烘焙 POI 按 StablePOIId 精确校验，禁止空间二次反查串目标绕过迷雾（P1-03）
	Proxy->UnlockRegionForOwner(GWM_Tags::Map::Region::MainIsland);

	FGWM_BakedPOIEntry UnlockedBaked;
	UnlockedBaked.StablePOIId = FGuid::NewGuid();
	UnlockedBaked.POIType = GWM_Tags::Map::POI::Town;
	UnlockedBaked.RegionTag = GWM_Tags::Map::Region::MainIsland;
	UnlockedBaked.WorldLocation = FVector(2000.0f, 2000.0f, 0.0f);
	UnlockedBaked.bCanFastTravel = true;
	UnlockedBaked.bShowWhenUnrevealed = false;
	UnlockedBaked.TeleportOffset = FVector(15.0f, 0.0f, 120.0f);
	DataAsset->BakedStaticPOIs.Add(UnlockedBaked);

	FGWM_BakedPOIEntry LockedBaked;
	LockedBaked.StablePOIId = FGuid::NewGuid();
	LockedBaked.POIType = GWM_Tags::Map::POI::Dungeon;
	LockedBaked.RegionTag = GWM_Tags::Map::Region::SnowMountain; // 未解锁区域
	LockedBaked.WorldLocation = FVector(2000.0f, 2000.0f, 0.0f); // 与已解锁条目同坐标
	LockedBaked.bCanFastTravel = true;
	LockedBaked.bShowWhenUnrevealed = false;
	LockedBaked.TeleportOffset = FVector(90.0f, 0.0f, 120.0f);
	DataAsset->BakedStaticPOIs.Add(LockedBaked);

	World->TimeSeconds = 17.0;
	TestFalse(TEXT("Fast travel to locked baked POI by exact ID MUST be rejected despite colocated unlocked POI"),
		MapSub->RequestFastTravelToPOI(PC, LockedBaked.StablePOIId));

	World->TimeSeconds = 19.0;
	TestTrue(TEXT("Fast travel to unlocked baked POI by exact ID succeeds"),
		MapSub->RequestFastTravelToPOI(PC, UnlockedBaked.StablePOIId));
	TestNearlyEqual(TEXT("Unlocked baked POI uses its own exact TeleportOffset.X"),
		Char->GetActorLocation().X, 2015.0, 2.0);

	return true;
}

// ============================================================
// 回归测试（P0-03 / P1-13 / P2-08）：动态复制 POI StablePOIId 复制属性与 RefreshRegistration 旧 Key 注销
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_DynamicPOIReplicationAndRefreshRegistrationTest,
	"GeneralWorldMap.POI.DynamicReplicationAndRefreshRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_DynamicPOIReplicationAndRefreshRegistrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld;
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub)) return false;

	// 1. 验证 UGWM_MapPOIComponent 复制契约（P0-03）
	UClass* POIClass = UGWM_MapPOIComponent::StaticClass();
	const UGWM_MapPOIComponent* DefaultPOI = GetDefault<UGWM_MapPOIComponent>();
	if (!TestNotNull(TEXT("POIClass"), POIClass) || !TestNotNull(TEXT("DefaultPOI"), DefaultPOI)) return false;
	POIClass->SetUpRuntimeReplicationData();
	TestTrue(TEXT("MapPOIComponent replicates by default"), DefaultPOI->GetIsReplicated());

	const FProperty* StableIdProp = POIClass->FindPropertyByName(TEXT("StablePOIId"));
	if (!TestNotNull(TEXT("StablePOIId property exists"), StableIdProp)) return false;
	TestTrue(TEXT("StablePOIId has CPF_Net"), StableIdProp->HasAnyPropertyFlags(CPF_Net));
	TestTrue(TEXT("StablePOIId has CPF_RepNotify"), StableIdProp->HasAnyPropertyFlags(CPF_RepNotify));

	TArray<FLifetimeProperty> LifetimeProps;
	DefaultPOI->GetLifetimeReplicatedProps(LifetimeProps);
	const FLifetimeProperty* FoundStableId = LifetimeProps.FindByPredicate([RepIdx = StableIdProp->RepIndex](const FLifetimeProperty& Entry)
	{
		return Entry.RepIndex == RepIdx;
	});
	if (TestNotNull(TEXT("StablePOIId registered in GetLifetimeReplicatedProps"), FoundStableId))
	{
		TestEqual(TEXT("StablePOIId condition is COND_None"), static_cast<int32>(FoundStableId->Condition), static_cast<int32>(COND_None));
	}

	// 2. 验证 RefreshRegistration 在 StablePOIId 变更后注销旧 Key 并注册权威 GUID
	AActor* DynamicActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DynamicActor"), DynamicActor)) return false;
	UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(DynamicActor, TEXT("DynamicPOI"));
	if (!TestNotNull(TEXT("POIComp"), POIComp)) return false;

	const FGuid OldGuid = FGuid::NewGuid();
	const FGuid AuthoritativeGuid = FGuid::NewGuid();
	POIComp->StablePOIId = OldGuid;
	POIComp->POIType = GWM_Tags::Map::POI::Merchant;
	DynamicActor->AddOwnedComponent(POIComp);
	POIComp->RegisterComponent();
	DynamicActor->DispatchBeginPlay();

	TestEqual(TEXT("Initial registration indexed under OldGuid"), MapSub->FindPOIByStableId(OldGuid), POIComp);
	TestEqual(TEXT("Total registered POIs is 1"), MapSub->GetAllRegisteredPOIs().Num(), 1);

	POIComp->StablePOIId = AuthoritativeGuid;
	POIComp->RefreshRegistration();

	TestNull(TEXT("OldGuid purged after RefreshRegistration (no zombie entry)"), MapSub->FindPOIByStableId(OldGuid));
	TestEqual(TEXT("AuthoritativeGuid resolves to POIComp"), MapSub->FindPOIByStableId(AuthoritativeGuid), POIComp);
	TestEqual(TEXT("Total registered POIs remains 1"), MapSub->GetAllRegisteredPOIs().Num(), 1);

	// 3. 编辑器 PostDuplicate 回归验证（P1-13）
#if WITH_EDITOR
	UObject* POIAsObject = POIComp;
	POIAsObject->PostDuplicate(/*bDuplicateForPIE*/ true);
	TestEqual(TEXT("PostDuplicate for PIE preserves StablePOIId"), POIComp->StablePOIId, AuthoritativeGuid);

	POIAsObject->PostDuplicate(/*bDuplicateForPIE*/ false);
	TestTrue(TEXT("PostDuplicate in Editor produces valid GUID"), POIComp->StablePOIId.IsValid());
	TestNotEqual(TEXT("PostDuplicate in Editor generates distinct new GUID"), POIComp->StablePOIId, AuthoritativeGuid);
#endif

	// 4. 同 Actor 双 POI 组件自动派生不同确定性 GUID 且互不覆盖（P2-08）
	AActor* DualPOIActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DualPOIActor"), DualPOIActor)) return false;

	UGWM_MapPOIComponent* FirstComp = NewObject<UGWM_MapPOIComponent>(DualPOIActor, TEXT("FirstPOIComp"));
	UGWM_MapPOIComponent* SecondComp = NewObject<UGWM_MapPOIComponent>(DualPOIActor, TEXT("SecondPOIComp"));
	if (!TestNotNull(TEXT("FirstComp"), FirstComp) || !TestNotNull(TEXT("SecondComp"), SecondComp)) return false;

	FirstComp->POIType = GWM_Tags::Map::POI::Shop;
	SecondComp->POIType = GWM_Tags::Map::POI::Town;
	DualPOIActor->AddOwnedComponent(FirstComp);
	DualPOIActor->AddOwnedComponent(SecondComp);
	FirstComp->RegisterComponent();
	SecondComp->RegisterComponent();

	TestNotEqual(TEXT("Dual POI components on same actor derive distinct fallback GUIDs"),
		FirstComp->GetStablePOIId(), SecondComp->GetStablePOIId());
	TestEqual(TEXT("FirstComp registers cleanly"), MapSub->RegisterPOI(FirstComp), EGWM_POIRegisterResult::Success);
	TestEqual(TEXT("SecondComp registers cleanly without DuplicateId"), MapSub->RegisterPOI(SecondComp), EGWM_POIRegisterResult::Success);

	return true;
}

// ============================================================
// 回归测试（P1-02）：Server_SetPrimaryTargetId 频控 + 防回环 RPC + ListenServer 删标记清主追踪
// ============================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGWM_PrimaryTargetRateLimitAndAntiLoopbackTest,
	"GeneralWorldMap.PlayerProxy.PrimaryTargetRateLimitAndAntiLoopback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGWM_PrimaryTargetRateLimitAndAntiLoopbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	GWM_TestFixtures::FGWM_ScopedTestWorld TestWorld(/*bInListenServer*/ true);
	UWorld* World = TestWorld.Get();
	if (!TestNotNull(TEXT("TestWorld"), World)) return false;
	World->TimeSeconds = 10.0;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();
	if (!TestNotNull(TEXT("MapSub"), MapSub) || !TestNotNull(TEXT("TrackingSub"), TrackingSub)) return false;

	UGWM_MapDataAsset* DataAsset = NewObject<UGWM_MapDataAsset>(World);
	if (!TestNotNull(TEXT("DataAsset"), DataAsset)) return false;
	DataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	MapSub->SetMapDataAsset(DataAsset);

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APlayerState* PS = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PS"), PS)) return false;
	ULocalPlayer* LP = TestWorld.AttachLocalPlayer(PC);
	if (!TestNotNull(TEXT("LocalPlayer"), LP)) return false;

	PS->SetPlayerName(TEXT("RateLimitTester"));
	PC->PlayerState = PS;
	PS->SetOwner(PC);

	UGWM_TestPlayerProxyComponent* Proxy = NewObject<UGWM_TestPlayerProxyComponent>(PS, TEXT("RateLimitProxy"));
	if (!TestNotNull(TEXT("Proxy"), Proxy)) return false;
	PS->AddOwnedComponent(Proxy);
	Proxy->RegisterComponent();
	Proxy->PrimaryTargetSetCooldownSeconds = 0.5f;
	Proxy->CustomMarkerAddCooldownSeconds = 0.0f;
	MapSub->RegisterPlayerProxy(Proxy);
	Proxy->BindLocalTrackingDelegates();

	// 1. 校验超长 ExternalId (>128) 被拦截
	FGWM_TrackableId OverlongId;
	OverlongId.ExternalId = FName(*FString::ChrN(140, TEXT('A')));
	Proxy->Server_SetPrimaryTargetId_Implementation(OverlongId);
	TestFalse(TEXT("ExternalId longer than 128 chars is rejected"), Proxy->ReplicatedPrimaryTargetId.IsValid());

	// 2. 校验令牌桶频控：初始 8 令牌突发通过，第 9~12 次被限流，时间推进后恢复
	FGWM_TrackableId EighthId;
	for (int32 i = 1; i <= 12; ++i)
	{
		FGWM_TrackableId Candidate;
		Candidate.StableId = FGuid::NewGuid();
		Candidate.SemanticTag = GWM_Tags::Map::POI::Town;
		Proxy->Server_SetPrimaryTargetId_Implementation(Candidate);
		if (i == 8) EighthId = Candidate;
	}
	TestEqual(TEXT("Burst of 8 accepted and 9th..12th rate-limited"), Proxy->ReplicatedPrimaryTargetId, EighthId);

	World->TimeSeconds = 11.0; // 1.0s / 0.5s = 2 令牌补充
	FGWM_TrackableId RefilledId;
	RefilledId.StableId = FGuid::NewGuid();
	RefilledId.SemanticTag = GWM_Tags::Map::POI::Shop;
	Proxy->Server_SetPrimaryTargetId_Implementation(RefilledId);
	TestEqual(TEXT("Request succeeds after token bucket refills"), Proxy->ReplicatedPrimaryTargetId, RefilledId);

	// 3. 校验防回环 RPC（bApplyingReplicatedPrimaryTarget 守卫）
	// 场景：本地先存在活跃目标 TargetA，随后关闭 bEnablePrimaryTargetTracking 并模拟服务端下发 TargetB；
	// TrackingSub->SetPrimaryTarget(TargetB) 会触发 ClearPrimaryTarget() 广播空目标 (!= TargetB)，
	// 若无防回环守卫将立刻回发 Server_SetPrimaryTargetId(Invalid) 抹除服务端状态。
	AActor* POIActorA = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("POIActorA"), POIActorA)) return false;
	UGWM_MapPOIComponent* POIA = NewObject<UGWM_MapPOIComponent>(POIActorA);
	POIA->StablePOIId = FGuid::NewGuid();
	POIA->POIType = GWM_Tags::Map::POI::Town;
	POIA->bCanTrack = true;
	POIA->bShowWhenUnrevealed = true;
	POIActorA->AddInstanceComponent(POIA);
	MapSub->RegisterPOI(POIA);

	World->TimeSeconds = 20.0;
	TestTrue(TEXT("TrackingSub sets active TargetA"), TrackingSub->SetPrimaryTargetFromPOI(POIA));

	FGWM_TrackableId ServerSavedTargetB;
	ServerSavedTargetB.StableId = FGuid::NewGuid();
	ServerSavedTargetB.SemanticTag = GWM_Tags::Map::POI::Dungeon;

	{
		FGWM_FeatureConfig DisabledTrackingConfig = GWM_TestFixtures::MakeCleanTestFeatureConfig();
		DisabledTrackingConfig.bEnablePrimaryTargetTracking = false;
		FGWM_ScopedFeatureConfigOverride ScopedDisabled(DisabledTrackingConfig);

		Proxy->SetPrimaryTargetRpcCount = 0;
		Proxy->ReplicatedPrimaryTargetId = ServerSavedTargetB;
		Proxy->OnRep_PrimaryTargetId();

		TestEqual(TEXT("Anti-loopback guard blocks redundant Server_SetPrimaryTargetId RPC during OnRep"),
			Proxy->SetPrimaryTargetRpcCount, 0);
		TestEqual(TEXT("Server ReplicatedPrimaryTargetId is NOT wiped by local OnRep side effect"),
			Proxy->ReplicatedPrimaryTargetId, ServerSavedTargetB);
	}

	// 对照验证：正常本地主动变更主目标仍会发送 1 次 Server RPC
	World->TimeSeconds = 30.0;
	Proxy->SetPrimaryTargetRpcCount = 0;
	TestTrue(TEXT("Local primary target change succeeds"), TrackingSub->SetPrimaryTargetFromPOI(POIA));
	TestEqual(TEXT("Normal local change dispatches exactly 1 Server_SetPrimaryTargetId RPC"),
		Proxy->SetPrimaryTargetRpcCount, 1);

	// 4. ListenServer 删标记同步清空服务端主追踪与本地 TrackingSubsystem
	World->TimeSeconds = 40.0;
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.5f, 0.5f), GWM_Tags::Map::POI::Shop);
	if (!TestEqual(TEXT("Custom marker created on ListenServer"), Proxy->CustomMarkers.Num(), 1)) return false;

	const FGuid MarkerId = Proxy->CustomMarkers[0].MarkerID;
	FGWM_TrackableId MarkerTrackId;
	MarkerTrackId.StableId = MarkerId;
	MarkerTrackId.SemanticTag = GWM_Tags::Map::POI::Shop;
	TestTrue(TEXT("Track custom marker on ListenServer"), TrackingSub->SetPrimaryTarget(MarkerTrackId));
	TestEqual(TEXT("Proxy ReplicatedPrimaryTargetId tracks marker"), Proxy->ReplicatedPrimaryTargetId, MarkerTrackId);

	Proxy->Server_RemoveCustomMarker_Implementation(MarkerId);
	TestEqual(TEXT("Custom marker deleted"), Proxy->CustomMarkers.Num(), 0);
	TestFalse(TEXT("Proxy ReplicatedPrimaryTargetId cleared"), Proxy->ReplicatedPrimaryTargetId.IsValid());
	TestFalse(TEXT("ListenServer TrackingSubsystem PrimaryTargetId cleared"), TrackingSub->GetPrimaryTargetId().IsValid());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
