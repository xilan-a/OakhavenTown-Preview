// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_ProvingGroundsBuilder.h"
#include "Actors/CCB_ExhibitionZoneActor.h"
#include "Actors/CCB_ProvingGroundsManager.h"
#include "Actors/CCB_RecoilPatternBoard.h"
#include "Actors/CCB_ParryAttackBot.h"
#include "Actors/CCB_RicochetTestRig.h"
#include "Actors/CCB_ActionInterruptTester.h"
#include "Actors/CCB_CombatDummy.h"
#include "Actors/CCB_AttachmentModBench.h"
#include "Actors/CCB_DeployableTestActor.h"
#include "Actors/CCB_GASCombatDummy.h"
#include "Sandbox/CCB_ShootingRangeManager.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Sandbox/CCB_StressTestSwitch.h"
#include "Types/CCB_Tags.h"
#include "Types/CCB_CollisionChannels.h"
#include "Utils/CCB_LevelFontUtils.h"
#include "Utils/CCB_LevelVisualUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "TimerManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

ACCB_ProvingGroundsBuilder::ACCB_ProvingGroundsBuilder()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		BasicCubeMesh = CubeFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylFinder.Succeeded())
	{
		BasicCylinderMesh = CylFinder.Object;
	}
}

void ACCB_ProvingGroundsBuilder::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureLightingAndEnvironment(false);
}

void ACCB_ProvingGroundsBuilder::BeginPlay()
{
	Super::BeginPlay();

	EnsureLightingAndEnvironment(true);
	if (bAutoBuildOnBeginPlay)
	{
		BuildProvingGrounds();
	}
}

void ACCB_ProvingGroundsBuilder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ColorWashTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void ACCB_ProvingGroundsBuilder::TickColorWash()
{
	UWorld* World = GetWorld();
	if (!World || IsRunningDedicatedServer() || World->GetNetMode() == NM_DedicatedServer || ColorWashPassesRemaining <= 0)
	{
		if (World) World->GetTimerManager().ClearTimer(ColorWashTimer);
		return;
	}
	if (ColorWashPassesRemaining == 12) EnsureLightingAndEnvironment(false);
	--ColorWashPassesRemaining;
	FCCB_LevelVisualUtils::ColorWashWorld(World);
	for (TActorIterator<AActor> ActIt(World); ActIt; ++ActIt)
	{
		TArray<UTextRenderComponent*> TextComps;
		ActIt->GetComponents<UTextRenderComponent>(TextComps);
		for (UTextRenderComponent* TextComp : TextComps)
		{
			FCCB_LevelFontUtils::ApplyChineseFont(TextComp);
		}
	}
}

void ACCB_ProvingGroundsBuilder::TrackSpawnedActor(AActor* Actor)
{
	if (IsValid(Actor)) SpawnedActors.AddUnique(Actor);
}

void ACCB_ProvingGroundsBuilder::CleanupPreviouslySpawnedActors()
{
	for (const TWeakObjectPtr<AActor>& WeakActor : SpawnedActors)
	{
		if (AActor* Actor = WeakActor.Get(); IsValid(Actor) && Actor != this)
		{
			Actor->Destroy();
		}
	}
	SpawnedActors.Reset();
}

void ACCB_ProvingGroundsBuilder::EnsureLightingAndEnvironment(bool bSpawnIfMissing)
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. 方向光 (Sun)
	int32 DirLightCount = 0;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (IsValid(*It)) ++DirLightCount;
	}
	if (DirLightCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(), FVector(0.0f, 0.0f, 500.0f), FRotator(-45.0f, -35.0f, 0.0f), SpawnParams);
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		ADirectionalLight* DirLight = *It;
		if (!IsValid(DirLight)) continue;
		DirLight->bEnabled = true;
		DirLight->SetActorHiddenInGame(false);
		if (ULightComponent* LightComp = DirLight->GetLightComponent())
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->bAutoActivate = true;
			LightComp->SetActive(true);
			LightComp->SetVisibility(true, true);
			LightComp->SetHiddenInGame(false);
			if (LightComp->Intensity < 1.0f) LightComp->SetIntensity(10.0f);
			if (UDirectionalLightComponent* DirComp = Cast<UDirectionalLightComponent>(LightComp))
			{
				DirComp->SetAtmosphereSunLight(true);
				DirComp->SetDynamicShadowDistanceMovableLight(20000.0f);
			}
			LightComp->MarkRenderStateDirty();
		}
	}

	// 2. 天空大气 (SkyAtmosphere)
	int32 SkyAtmCount = 0;
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		if (IsValid(*It)) ++SkyAtmCount;
	}
	if (SkyAtmCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ASkyAtmosphere>(
			ASkyAtmosphere::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		ASkyAtmosphere* SkyAtm = *It;
		if (!IsValid(SkyAtm)) continue;
		SkyAtm->SetActorHiddenInGame(false);
		if (USkyAtmosphereComponent* AtmComp = SkyAtm->GetComponent())
		{
			AtmComp->SetMobility(EComponentMobility::Movable);
			AtmComp->bAutoActivate = true;
			AtmComp->SetActive(true);
			AtmComp->SetVisibility(true, true);
			AtmComp->SetHiddenInGame(false);
			AtmComp->MarkRenderStateDirty();
		}
	}

	// 3. 天光 (SkyLight)
	int32 SkyLightCount = 0;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (IsValid(*It)) ++SkyLightCount;
	}
	if (SkyLightCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ASkyLight>(
			ASkyLight::StaticClass(), FVector(0.0f, 0.0f, 500.0f), FRotator::ZeroRotator, SpawnParams);
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		ASkyLight* SkyLight = *It;
		if (!IsValid(SkyLight)) continue;
		SkyLight->bEnabled = true;
		SkyLight->SetActorHiddenInGame(false);
		if (USkyLightComponent* SkyComp = SkyLight->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->bAutoActivate = true;
			SkyComp->SetActive(true);
			SkyComp->SetVisibility(true, true);
			SkyComp->SetHiddenInGame(false);
			SkyComp->SetRealTimeCapture(true);
			if (SkyComp->Intensity < 0.5f) SkyComp->SetIntensity(1.0f);
			SkyComp->SetCaptureIsDirty();
			SkyComp->MarkRenderStateDirty();
		}
	}

	// 4. 指数高度雾 (ExponentialHeightFog)
	int32 FogCount = 0;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (IsValid(*It)) ++FogCount;
	}
	if (FogCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<AExponentialHeightFog>(
			AExponentialHeightFog::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, SpawnParams);
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		AExponentialHeightFog* HeightFog = *It;
		if (!IsValid(HeightFog)) continue;
		HeightFog->bEnabled = true;
		HeightFog->SetActorHiddenInGame(false);
		if (UExponentialHeightFogComponent* FogComp = HeightFog->GetComponent())
		{
			FogComp->SetMobility(EComponentMobility::Movable);
			FogComp->bAutoActivate = true;
			FogComp->SetActive(true);
			FogComp->SetVisibility(true, true);
			FogComp->SetHiddenInGame(false);
			FogComp->MarkRenderStateDirty();
		}
	}
}

void ACCB_ProvingGroundsBuilder::EnsureFloorAndPlayerStarts()
{
	EnsureLightingAndEnvironment(true);
	if (bFloorAndStartsBuilt) return;
	bFloorAndStartsBuilt = true;

	BuildFloorAndWalls();
	if (HasAuthority())
	{
		SpawnPlayerStarts();
	}
}

void ACCB_ProvingGroundsBuilder::BuildProvingGrounds()
{
	if (bHasBuilt) return;
	bHasBuilt = true;

	UWorld* World = GetWorld();
	if (!World) return;

	// 0. 确保方向光、天光、天空大气与高度雾以及基础地面墙体和出生点已就绪
	EnsureFloorAndPlayerStarts();

	// 1. 生成 Lab 5 擂台工位 3D 指示牌（两端均在 BeginPlay 阶段生成，确保 UWidgetComponent 正常渲染）
	BuildLab5Signs();

	// 2. 复制型 Actor (出生点、展区看板、可交互测试机台、假人与总控管理器) 仅由权威服务端生成并网络复制到客户端
	if (HasAuthority())
	{
		// 清理上一次 CallInEditor 烘焙保存的残留 Actor，防止重启 PIE 后全场景重复双份生成
		CleanupPreviouslySpawnedActors();

		SpawnPlayerStarts();
		SpawnExhibitionZones();
		SpawnInteractiveTestActors();
		SpawnTestDummies();

		// 确保场景内存在总控管理器
		ACCB_ProvingGroundsManager* Manager = nullptr;
		for (TActorIterator<ACCB_ProvingGroundsManager> It(World); It; ++It)
		{
			Manager = *It;
			break;
		}
		if (!Manager)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			TrackSpawnedActor(World->SpawnActor<ACCB_ProvingGroundsManager>(ACCB_ProvingGroundsManager::StaticClass(), FVector(0.0f, 0.0f, 150.0f), FRotator::ZeroRotator, SpawnParams));
		}
	}

	// 专用服务器无需执行字体渲染替换与材质配色洗涤
	if (!IsRunningDedicatedServer() && World->GetNetMode() != NM_DedicatedServer)
	{
		// 统一为场景内所有生成的 3D 文字看板应用中文字体，彻底消除英文默认字体缺失中文渲染导致的方框豆腐块与隐形
		for (TActorIterator<AActor> ActIt(World); ActIt; ++ActIt)
		{
			TArray<UTextRenderComponent*> TextComps;
			ActIt->GetComponents<UTextRenderComponent>(TextComps);
			for (UTextRenderComponent* TextComp : TextComps)
			{
				FCCB_LevelFontUtils::ApplyChineseFont(TextComp);
			}
		}

		// 全场景配色洗涤（幂等）：立即跑一遍覆盖本地已生成内容，
		// 再以 0.5s × 12 轮延迟补染客户端后到达的复制 Actor（材质不经复制，需各端本地设置）。
		FCCB_LevelVisualUtils::ColorWashWorld(World);
		ColorWashPassesRemaining = 12;
		World->GetTimerManager().SetTimer(ColorWashTimer, this,
			&ThisClass::TickColorWash, 0.5f, true);
	}
}

UStaticMeshComponent* ACCB_ProvingGroundsBuilder::CreateFloorTile(const FVector& Location, const FVector& Scale, const FString& DebugName)
{
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, *DebugName);
	if (!Comp) return nullptr;

	Comp->RegisterComponent();
	Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Comp->SetWorldLocation(Location);
	Comp->SetWorldScale3D(Scale);
	if (BasicCubeMesh) Comp->SetStaticMesh(BasicCubeMesh);
	// 分区配色地板：五翼各自主色（保留网格线），替代默认灰
	if (UMaterialInstanceDynamic* GridMID = FCCB_LevelVisualUtils::GetGridMID(
		FCCB_LevelVisualUtils::GetWingFloorColor(DebugName)))
	{
		Comp->SetMaterial(0, GridMID);
	}
	Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Comp->SetCollisionObjectType(ECC_WorldStatic);
	Comp->SetCollisionResponseToAllChannels(ECR_Block);
	return Comp;
}

UStaticMeshComponent* ACCB_ProvingGroundsBuilder::CreateWallSegment(const FVector& Location, const FRotator& Rotation, const FVector& Scale, const FString& DebugName)
{
	UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, *DebugName);
	if (!Comp) return nullptr;

	Comp->RegisterComponent();
	Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Comp->SetWorldLocation(Location);
	Comp->SetWorldRotation(Rotation);
	Comp->SetWorldScale3D(Scale);
	if (BasicCubeMesh) Comp->SetStaticMesh(BasicCubeMesh);
	// 墙体统一中性灰网格（Lab 材质穿透墙保持中性以便观察穿透效果）
	if (UMaterialInstanceDynamic* GridMID = FCCB_LevelVisualUtils::GetGridMID(
		FLinearColor(0.32f, 0.34f, 0.37f)))
	{
		Comp->SetMaterial(0, GridMID);
	}
	Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Comp->SetCollisionObjectType(ECC_WorldStatic);
	Comp->SetCollisionResponseToAllChannels(ECR_Block);
	Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	return Comp;
}

UTextRenderComponent* ACCB_ProvingGroundsBuilder::CreateTextSign(
	const FVector& Location, const FRotator& Rotation, const FText& Text,
	float WorldSize, const FColor& TextColor, const FString& DebugName)
{
	UTextRenderComponent* Comp = NewObject<UTextRenderComponent>(this, *DebugName);
	if (!Comp) return nullptr;

	Comp->RegisterComponent();
	Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	Comp->SetWorldLocation(Location);
	Comp->SetWorldRotation(Rotation);
	Comp->SetWorldSize(WorldSize);
	Comp->SetText(Text);
	Comp->SetTextRenderColor(TextColor);
	Comp->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	Comp->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FCCB_LevelFontUtils::ApplyChineseFont(Comp, WorldSize, EHorizTextAligment::EHTA_Center);
	return Comp;
}

void ACCB_ProvingGroundsBuilder::BuildFloorAndWalls()
{
	// 1. 中央总控大厅地板 (30m x 30m)
	CreateFloorTile(FVector(0.0f, 0.0f, -25.0f), FVector(30.0f, 30.0f, 0.5f), TEXT("CentralHubFloor"));

	// 2. 北翼 100m 弹道走廊地板 (深 100m, 宽 50m)
	CreateFloorTile(FVector(6500.0f, 0.0f, -25.0f), FVector(100.0f, 50.0f, 0.5f), TEXT("NorthWingFloor"));

	// 3. 东翼开火模式与动作状态机走廊地板 (深 50m, 宽 40m)
	CreateFloorTile(FVector(0.0f, 4000.0f, -25.0f), FVector(30.0f, 50.0f, 0.5f), TEXT("EastWingFloor"));

	// 4. 南翼近战道场与投掷物沙盒地板 (深 50m, 宽 50m)
	CreateFloorTile(FVector(-4000.0f, 0.0f, -25.0f), FVector(50.0f, 50.0f, 0.5f), TEXT("SouthWingFloor"));

	// 5. 西翼网络回溯与 PvP 对战区地板 (深 50m, 宽 40m)
	CreateFloorTile(FVector(0.0f, -4000.0f, -25.0f), FVector(30.0f, 50.0f, 0.5f), TEXT("WestWingFloor"));

	// 6. 北翼中央隔墙 (分隔 Lab 1 与 Lab 2)
	CreateWallSegment(FVector(6500.0f, 0.0f, 150.0f), FRotator::ZeroRotator, FVector(100.0f, 0.4f, 3.0f), TEXT("NorthCentralDivider"));

	// 7. 外围防护矮墙
	CreateWallSegment(FVector(11500.0f, 0.0f, 150.0f), FRotator::ZeroRotator, FVector(0.4f, 50.0f, 3.0f), TEXT("NorthEndWall"));
	CreateWallSegment(FVector(-6500.0f, 0.0f, 150.0f), FRotator::ZeroRotator, FVector(0.4f, 50.0f, 3.0f), TEXT("SouthEndWall"));
	CreateWallSegment(FVector(0.0f, 6500.0f, 150.0f), FRotator::ZeroRotator, FVector(30.0f, 0.4f, 3.0f), TEXT("EastEndWall"));
	CreateWallSegment(FVector(0.0f, -6500.0f, 150.0f), FRotator::ZeroRotator, FVector(30.0f, 0.4f, 3.0f), TEXT("WestEndWall"));

	// 8. Lab 2 物理材质穿透掩体墙 (石膏5cm, 木板15cm, 混凝土25cm, 钢板10cm) 沿 Y 轴并排展开
	auto ConfigureShelterWall = [](UStaticMeshComponent* Wall, bool bIgnoreVisibility)
	{
		if (!Wall) return;
		Wall->SetCollisionResponseToChannel(ECC_Visibility, bIgnoreVisibility ? ECR_Ignore : ECR_Block);
		Wall->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	};
	ConfigureShelterWall(CreateWallSegment(FVector(2700.0f, 300.0f, 100.0f), FRotator::ZeroRotator, FVector(0.05f, 2.0f, 2.0f), TEXT("Shelter_Plaster_5cm")), true);
	ConfigureShelterWall(CreateWallSegment(FVector(2700.0f, 600.0f, 100.0f), FRotator::ZeroRotator, FVector(0.15f, 2.0f, 2.0f), TEXT("Shelter_Wood_15cm")), true);
	ConfigureShelterWall(CreateWallSegment(FVector(2700.0f, 900.0f, 100.0f), FRotator::ZeroRotator, FVector(0.25f, 2.0f, 2.0f), TEXT("Shelter_Concrete_25cm")), false);
	ConfigureShelterWall(CreateWallSegment(FVector(2700.0f, 1200.0f, 100.0f), FRotator::ZeroRotator, FVector(0.10f, 2.0f, 2.0f), TEXT("Shelter_Steel_10cm")), false);

	// 9. Lab 3 两脚架架枪几何高度测试掩体墙 (90cm 矮墙通过 vs 150cm 高墙拒绝，垂直切向横亘于东翼廊道)
	CreateWallSegment(FVector(500.0f, 3500.0f, 45.0f), FRotator::ZeroRotator, FVector(3.0f, 0.3f, 0.9f), TEXT("Lab3_LowWall_90cm"));
	CreateWallSegment(FVector(500.0f, 4500.0f, 75.0f), FRotator::ZeroRotator, FVector(3.0f, 0.3f, 1.5f), TEXT("Lab3_HighWall_150cm"));

	// 10. Lab 5 近战格斗道场比武擂台 (Dojo Ring: 18m x 22m, 抬升 20cm 金棕色榻榻米地板)
	if (UStaticMeshComponent* RingPlatform = CreateFloorTile(FVector(-2600.0f, 1250.0f, 10.0f), FVector(18.0f, 22.0f, 0.2f), TEXT("Lab5_DojoRing_Platform")))
	{
		if (UMaterialInstanceDynamic* TatamiMID = FCCB_LevelVisualUtils::GetGridMID(FLinearColor(0.42f, 0.32f, 0.14f)))
		{
			RingPlatform->SetMaterial(0, TatamiMID);
		}
	}

	// 擂台深木质边界包边 (北侧入口踏步 + 南、西、东三侧外沿)
	CreateWallSegment(FVector(-1700.0f, 1250.0f, 20.0f), FRotator::ZeroRotator, FVector(0.3f, 22.4f, 0.3f), TEXT("Lab5_RingBorder_North"));
	CreateWallSegment(FVector(-3500.0f, 1250.0f, 20.0f), FRotator::ZeroRotator, FVector(0.3f, 22.4f, 0.3f), TEXT("Lab5_RingBorder_South"));
	CreateWallSegment(FVector(-2600.0f, 130.0f, 20.0f), FRotator::ZeroRotator, FVector(18.0f, 0.3f, 0.3f), TEXT("Lab5_RingBorder_West"));
	CreateWallSegment(FVector(-2600.0f, 2370.0f, 20.0f), FRotator::ZeroRotator, FVector(18.0f, 0.3f, 0.3f), TEXT("Lab5_RingBorder_East"));

	// 擂台四角赤红立柱 (角柱 r=15cm, 高 140cm)
	const FVector CornerLocs[] = {
		FVector(-1700.0f, 130.0f, 80.0f),
		FVector(-1700.0f, 2370.0f, 80.0f),
		FVector(-3500.0f, 130.0f, 80.0f),
		FVector(-3500.0f, 2370.0f, 80.0f)
	};
	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* CornerPost = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Lab5_DojoCornerPost_%d"), i));
		if (!CornerPost) continue;
		CornerPost->RegisterComponent();
		CornerPost->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		CornerPost->SetWorldLocation(CornerLocs[i]);
		CornerPost->SetWorldScale3D(FVector(0.3f, 0.3f, 1.4f));
		if (BasicCylinderMesh) CornerPost->SetStaticMesh(BasicCylinderMesh);
		FCCB_LevelVisualUtils::ApplyMeshColor(CornerPost, FLinearColor(0.85f, 0.15f, 0.15f));
		CornerPost->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		CornerPost->SetCollisionObjectType(ECC_WorldStatic);
		CornerPost->SetCollisionResponseToAllChannels(ECR_Block);
	}

	// 擂台三侧双层赤红围栏绳索 (西、南、东三侧双层绳索高度 60cm/100cm，北侧敞开作为入场口)
	const float RopeZLevels[] = { 60.0f, 100.0f };
	for (int32 Tier = 0; Tier < 2; ++Tier)
	{
		const float RZ = RopeZLevels[Tier];
		if (UStaticMeshComponent* WestRope = CreateWallSegment(FVector(-2600.0f, 130.0f, RZ), FRotator::ZeroRotator, FVector(18.0f, 0.08f, 0.08f), *FString::Printf(TEXT("Lab5_RingRope_West_T%d"), Tier)))
		{
			FCCB_LevelVisualUtils::ApplyMeshColor(WestRope, FLinearColor(0.85f, 0.15f, 0.15f));
		}
		if (UStaticMeshComponent* SouthRope = CreateWallSegment(FVector(-3500.0f, 1250.0f, RZ), FRotator::ZeroRotator, FVector(0.08f, 22.0f, 0.08f), *FString::Printf(TEXT("Lab5_RingRope_South_T%d"), Tier)))
		{
			FCCB_LevelVisualUtils::ApplyMeshColor(SouthRope, FLinearColor(0.85f, 0.15f, 0.15f));
		}
		if (UStaticMeshComponent* EastRope = CreateWallSegment(FVector(-2600.0f, 2370.0f, RZ), FRotator::ZeroRotator, FVector(18.0f, 0.08f, 0.08f), *FString::Printf(TEXT("Lab5_RingRope_East_T%d"), Tier)))
		{
			FCCB_LevelVisualUtils::ApplyMeshColor(EastRope, FLinearColor(0.85f, 0.15f, 0.15f));
		}
	}

	// 近战道场武备台置于入场前廊步道 (X=-1650, 位于擂台北入口踏步前，完全不遮挡擂台视野)
	if (UStaticMeshComponent* MeleeBench = CreateFloorTile(FVector(-1650.0f, 1250.0f, 30.0f), FVector(0.8f, 2.5f, 0.6f), TEXT("Lab5_MeleeWeaponBench")))
	{
		FCCB_LevelVisualUtils::ApplyMeshColor(MeleeBench, FLinearColor(0.25f, 0.20f, 0.35f));
	}

	// 工位 5-1 背刺 60° 绿色判定扇区地面标记 (位于假人后方 X=-2720)
	if (UStaticMeshComponent* BackstabMat = CreateFloorTile(FVector(-2720.0f, 450.0f, 22.0f), FVector(1.4f, 1.4f, 0.04f), TEXT("Lab5_BackstabSectorMat")))
	{
		FCCB_LevelVisualUtils::ApplyMeshColor(BackstabMat, FLinearColor(0.10f, 0.85f, 0.30f));
	}

	// 工位 5-3 弧形排列 6 根极细立柱靶 (半径 8cm) 与薄隔墙及墙后立柱靶 (阻挡 CombatTraceChannel)
	for (int32 i = 0; i < 6; ++i)
	{
		UStaticMeshComponent* Pole = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Lab5_FinePole_%d"), i));
		if (!Pole) continue;
		Pole->RegisterComponent();
		Pole->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		const float ArcY = 1750.0f + i * 80.0f;
		const float NormY = (i - 2.5f) / 2.5f;
		const float ArcX = -2850.0f - (1.0f - NormY * NormY) * 60.0f;
		Pole->SetWorldLocation(FVector(ArcX, ArcY, 110.0f));
		Pole->SetWorldScale3D(FVector(0.16f, 0.16f, 2.0f));
		if (BasicCylinderMesh) Pole->SetStaticMesh(BasicCylinderMesh);
		FCCB_LevelVisualUtils::ApplyMeshColor(Pole, FLinearColor(0.55f, 0.60f, 0.66f));
		Pole->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Pole->SetCollisionObjectType(ECC_WorldDynamic);
		Pole->SetCollisionResponseToAllChannels(ECR_Block);
		Pole->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Pole->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}
	if (UStaticMeshComponent* ThinWall = CreateWallSegment(FVector(-2850.0f, 2300.0f, 110.0f), FRotator::ZeroRotator, FVector(0.04f, 1.5f, 2.0f), TEXT("Lab5_ThinWall_AntiTunneling")))
	{
		ThinWall->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}
	UStaticMeshComponent* BehindWallPole = NewObject<UStaticMeshComponent>(this, TEXT("Lab5_FinePole_BehindWall"));
	if (BehindWallPole)
	{
		BehindWallPole->RegisterComponent();
		BehindWallPole->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		BehindWallPole->SetWorldLocation(FVector(-2950.0f, 2300.0f, 110.0f));
		BehindWallPole->SetWorldScale3D(FVector(0.16f, 0.16f, 2.0f));
		if (BasicCylinderMesh) BehindWallPole->SetStaticMesh(BasicCylinderMesh);
		FCCB_LevelVisualUtils::ApplyMeshColor(BehindWallPole, FLinearColor(0.45f, 0.48f, 0.52f));
		BehindWallPole->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		BehindWallPole->SetCollisionObjectType(ECC_WorldDynamic);
		BehindWallPole->SetCollisionResponseToAllChannels(ECR_Block);
		BehindWallPole->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		BehindWallPole->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	}

	// 11. Lab 6 遮挡坑防护矮墙 (0/3 全遮挡墙, 1/3 半遮挡矮墙)
	CreateWallSegment(FVector(-3750.0f, -1100.0f, 40.0f), FRotator::ZeroRotator, FVector(0.3f, 1.5f, 0.8f), TEXT("Lab6_HalfWall_1_3"));
	CreateWallSegment(FVector(-3750.0f, -1400.0f, 100.0f), FRotator::ZeroRotator, FVector(0.3f, 1.5f, 2.0f), TEXT("Lab6_FullWall_0_3"));
}

void ACCB_ProvingGroundsBuilder::BuildLab5Signs()
{
	CreateTextSign(FVector(-1650.0f, 1250.0f, 95.0f), FRotator::ZeroRotator,
		FText::FromString(TEXT("【近战道场武备台】\n[按 K 打开军械库选取平底锅/火把/徒手 · 按 L 规则面板一键切换近战格斗模式]")),
		36.0f, FColor(140, 240, 255), TEXT("Lab5_Text_WeaponBench"));

	CreateTextSign(FVector(-2450.0f, 450.0f, 240.0f), FRotator::ZeroRotator,
		FText::FromString(TEXT("【工位 5-1: 背刺判定与弱点受击】\n[绕至假人背后 60° 绿色扇区攻击触发背刺暴击 · 验证连段转移与武器磨损]")),
		34.0f, FColor(255, 220, 40), TEXT("Lab5_Text_Station5_1"));

	CreateTextSign(FVector(-2450.0f, 1250.0f, 240.0f), FRotator::ZeroRotator,
		FText::FromString(TEXT("【工位 5-2: 近战轻重连段与削韧受击】\n[高韧性假人 · 测试轻击 3 连段与蓄力重击削韧 · 耗尽韧性触发踉跄破防]")),
		34.0f, FColor(255, 170, 40), TEXT("Lab5_Text_Station5_2"));

	CreateTextSign(FVector(-2450.0f, 1950.0f, 240.0f), FRotator::ZeroRotator,
		FText::FromString(TEXT("【工位 5-3: 招架对抗机器人与微步桩阵】\n拿平底锅横扫 6 根 r=8cm 极细铁柱：验证低帧率下微步长插值不会漏判任何细柱，且薄墙后的细柱受墙体阻挡不会被穿墙误伤\n按住 Q 格挡：机器人挥砍前摇黄光闪烁，出招瞬间 0.20s 内按 Q 完美招架反震 Stagger")),
		34.0f, FColor(255, 90, 90), TEXT("Lab5_Text_Station5_3"));
}

void ACCB_ProvingGroundsBuilder::SpawnPlayerStarts()
{
	UWorld* World = GetWorld();
	if (!World) return;

	int32 ExistingStarts = 0;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (IsValid(*It)) ++ExistingStarts;
	}
	if (ExistingStarts >= 4) return;

	const struct FStartSpawn
	{
		FVector Loc;
		FRotator Rot;
	} Starts[] = {
		{ FVector(-500.0f, -450.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },
		{ FVector(-500.0f, -150.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },
		{ FVector(-500.0f, 150.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },
		{ FVector(-500.0f, 450.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) }
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const FStartSpawn& S : Starts)
	{
		World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), S.Loc, S.Rot, Params);
	}
}

void ACCB_ProvingGroundsBuilder::SpawnExhibitionZones()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. Central Hub
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(0.0f, 0.0f, 50.0f), FRotator(0.0f, 180.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("CentralHub"),
				FText::FromString(TEXT("中央军械与枪匠总控大厅 (Central Hub)")),
				FText::FromString(TEXT("出生大厅：拿武器、改配件、切规则、全场训练开关都在这里")),
				{
					TEXT("按 [K] 军械库自由选枪，[J] 随时呼出枪匠台改装配件，[1-4] 切枪"),
					TEXT("枪匠台 [F] 循环配件：扩容弹匣换弹更快、握把开镜更快"),
					TEXT("按 [L] 随时呼出规则控制面板：自由切换 PvP/友伤/网络延迟/弹道绘制/无限弹药"),
					TEXT("按 [Tab] 查看当前展区完整测试清单与遥测"),
				},
				FVector(1500.0f, 1500.0f, 300.0f));
		}
	}

	// 2. Lab 1
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(6500.0f, -1250.0f, 50.0f), FRotator(0.0f, 180.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab1_Ballistics"),
				FText::FromString(TEXT("【Lab 1】100m 弹道、散布与 TTK 对账道")),
				FText::FromString(TEXT("北翼四条靶道：后坐 · 散布 · 有限弹速 · TTK")),
				{
					TEXT("Lane1 对靶板 30 发连射：观察后坐包络并下拉压枪"),
					TEXT("Lane2 边移动边射击：弹孔应全部落在准星扩散圆内"),
					TEXT("Lane3 换弹道步枪：打 25m/50m 假人看弹道下坠与延迟"),
					TEXT("Lane4 朝假人点射：与右下 HUD 弹药/伤害对账"),
				},
				FVector(5000.0f, 1250.0f, 300.0f));
		}
	}

	// 3. Lab 2
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(3500.0f, 1250.0f, 50.0f), FRotator(0.0f, 180.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab2_Penetration"),
				FText::FromString(TEXT("【Lab 2】物理材质穿透、测厚与跳弹实验室")),
				FText::FromString(TEXT("东北：材质穿透 · 厚度衰减 · 临界角跳弹")),
				{
					TEXT("打穿石膏板与木板：比较板后假人掉血差异"),
					TEXT("混凝土与钢板应挡住步枪弹（高穿透狙击可穿透）"),
					TEXT("[F] 旋转跳弹仪角度：小于 25 度子弹弹开并打中侧方假人"),
					TEXT("工位 2-5 [多假人贯穿列阵]：拿狙击枪一枪穿透 4 具假人，伤害逐级衰减"),
				},
				FVector(2000.0f, 1250.0f, 300.0f));
		}
	}

	// 4. Lab 3
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(500.0f, 4000.0f, 50.0f), FRotator(0.0f, -90.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab3_FireModes"),
				FText::FromString(TEXT("【Lab 3】开火模式、过热锁死与特殊机制室")),
				FText::FromString(TEXT("正东：射击模式 · 过热 · 屏息 · 架枪")),
				{
					TEXT("手枪/步枪/冲锋枪无过热（仅重机枪积热），[B] 切换开火模式"),
					TEXT("重机枪连射约 20 发过热：立即停火、倒计时归零恢复；切枪立即冷却"),
					TEXT("狙击开镜时按住 [左Alt] 屏息：镜头晃动大幅减小"),
					TEXT("90cm 矮墙后按 [T] 架枪成功；150cm 高墙被拒绝"),
				},
				FVector(1000.0f, 2500.0f, 300.0f));
		}
	}

	// 5. Lab 4
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(-500.0f, 4000.0f, 50.0f), FRotator(0.0f, -90.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab4_ActionState"),
				FText::FromString(TEXT("【Lab 4】动作状态机与使用动作实验室")),
				FText::FromString(TEXT("东翼内侧：动作打断 · 打绷带/插板")),
				{
					TEXT("[F] 开关电击地板：每 1.5 秒扣 6 点 HP"),
					TEXT("电击中按 [G] 打绷带会被打断；[H] 插护甲板不受影响"),
					TEXT("换弹途中按 [1-4] 切枪：提交点前取消不加弹，之后加弹"),
				},
				FVector(1000.0f, 2500.0f, 300.0f));
		}
	}

	// 6. Lab 5
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(-4000.0f, 1250.0f, 50.0f), FRotator::ZeroRotator, Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab5_MeleeParry"),
				FText::FromString(TEXT("【Lab 5】Action-RPG 近战连招、完美招架与防穿透道场")),
				FText::FromString(TEXT("南翼近战格斗区：连招图 · 蓄力重击 · 60°背刺 · 格挡削韧 · 完美招架 · 微步长防穿透")),
				{
					TEXT("工位 5-1 [背刺判定台]：绕至背后 60° 绿色扇区攻击触发背刺；验证轻重连招转移与磨损"),
					TEXT("工位 5-2 [连招削韧台]：高韧性假人，测试连击削韧与破防硬直反应"),
					TEXT("工位 5-3 [招架对抗机器人]：按住 [Q] 格挡，挥砍瞬间 0.20s 内按下触发完美招架使机器人 Stagger"),
					TEXT("擂台 5-3 [微步桩阵]：以 20 FPS 横扫 6 根 r=8cm 细柱靶，验证微步长防穿透扫掠 100% 命中"),
				},
				FVector(2500.0f, 1250.0f, 300.0f));
		}
	}

	// 7. Lab 6
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(-4000.0f, -1250.0f, 50.0f), FRotator::ZeroRotator, Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab6_Throwables"),
				FText::FromString(TEXT("【Lab 6】战术投掷物与部署物试验场")),
				FText::FromString(TEXT("南翼内侧：投掷物 · 爆炸遮挡 · 部署物")),
				{
					TEXT("按 [K] 军械库选取飞刀/餐盘/火箭筒"),
					TEXT("飞刀钉墙后可走近回收；火箭筒轰三级遮挡坑对比伤害"),
					TEXT("对地雷/可拆掩体部署物按 [F] 拆除"),
				},
				FVector(2500.0f, 1250.0f, 300.0f));
		}
	}

	// 8. Lab 7
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(500.0f, -4000.0f, 50.0f), FRotator(0.0f, 90.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab7_NetRewind"),
				FText::FromString(TEXT("【Lab 7】网络延迟补偿与反作弊实验室")),
				FText::FromString(TEXT("正西：延迟补偿 · 回溯命中 · 反作弊注入")),
				{
					TEXT("按 [L] 规则面板切 150ms 延迟档，再测试 500cm/s 横移靶回溯判定"),
					TEXT("瞄准横移靶两腿之间的缝隙开枪：子弹应穿过而非误命中"),
					TEXT("按 [L] 规则面板一键注入作弊流量（穿墙/自瞄/超速）：验证服务端权威拦截"),
				},
				FVector(1000.0f, 2500.0f, 300.0f));
		}
	}

	// 9. Lab 8
	{
		ACCB_ExhibitionZoneActor* Zone = World->SpawnActor<ACCB_ExhibitionZoneActor>(
			ACCB_ExhibitionZoneActor::StaticClass(), FVector(-500.0f, -4000.0f, 50.0f), FRotator(0.0f, 90.0f, 0.0f), Params);
		TrackSpawnedActor(Zone);
		if (Zone)
		{
			Zone->SetupZoneInfo(
				FName("Lab8_PvP_GAS"),
				FText::FromString(TEXT("【Lab 8】PvP、GAS 双轨对账与 32-AI 压测场")),
				FText::FromString(TEXT("西翼内侧：PvP 规则 · 双轨对账 · 性能压测")),
				{
					TEXT("多人互射：同队免疫或受伤随 [L] 规则面板切换而变"),
					TEXT("并排两假人（纯 C++ 与 GAS）同一武器伤害应完全一致"),
					TEXT("[F] 开启 32-AI 压测场：观察帧率与遥测面板"),
				},
				FVector(1000.0f, 2500.0f, 300.0f));
		}
	}
}

void ACCB_ProvingGroundsBuilder::SpawnInteractiveTestActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Central Hub: 枪匠配件改装工作台（物理控制台已全部收敛至全屏 Hub [L] 规则设置面板，中央大厅保持整洁开阔）
	TrackSpawnedActor(World->SpawnActor<ACCB_AttachmentModBench>(ACCB_AttachmentModBench::StaticClass(), FVector(250.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), Params));

	// Lane 1: 后坐力画布靶板 (10m 处: X=+2700, Y=-2100, Z=0)
	TrackSpawnedActor(World->SpawnActor<ACCB_RecoilPatternBoard>(ACCB_RecoilPatternBoard::StaticClass(), FVector(2700.0f, -2100.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), Params));

	// Lane 2: Bloom 散布与移动惩罚投影靶板
	ACCB_RecoilPatternBoard* SpreadBoard = World->SpawnActor<ACCB_RecoilPatternBoard>(ACCB_RecoilPatternBoard::StaticClass(), FVector(2700.0f, -1500.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), Params);
	TrackSpawnedActor(SpreadBoard);
	if (SpreadBoard)
	{
		SpreadBoard->SetBoardTitle(FText::FromString(TEXT("【Lane 2: Bloom 散布投影靶板】")));
	}

	// Lane 4: 射击场总管 ACCB_ShootingRangeManager (提供 25m 秒表 TTK 对账与假人统计)
	TrackSpawnedActor(World->SpawnActor<ACCB_ShootingRangeManager>(ACCB_ShootingRangeManager::StaticClass(), FVector(2000.0f, -300.0f, 50.0f), FRotator(0.0f, 180.0f, 0.0f), Params));

	// Station 2-4: 临界角跳弹实验仪 (X=+2700, Y=+2000, Z=100) - 朝向南侧射手与西侧假人之间
	if (ACCB_RicochetTestRig* Rig = World->SpawnActor<ACCB_RicochetTestRig>(ACCB_RicochetTestRig::StaticClass(), FVector(2700.0f, 2000.0f, 100.0f), FRotator(0.0f, -90.0f, 0.0f), Params))
	{
		TrackSpawnedActor(Rig);
		if (Rig->InfoText) Rig->InfoText->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	}

	// Station 4-2: 动作打断与定时电击地板 (X=-800, Y=+2000, Z=50) - 朝西正对大厅东翼入口
	TrackSpawnedActor(World->SpawnActor<ACCB_ActionInterruptTester>(ACCB_ActionInterruptTester::StaticClass(), FVector(-800.0f, 2000.0f, 50.0f), FRotator(0.0f, -90.0f, 0.0f), Params));

	// Ring 5-3: 招架节奏对抗机器人 (X=-2600, Y=+1950, Z=100) - 朝北正对进入南翼道场的玩家
	TrackSpawnedActor(World->SpawnActor<ACCB_ParryAttackBot>(ACCB_ParryAttackBot::StaticClass(), FVector(-2600.0f, 1950.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f), Params));

	// Lab 6: 战术部署物测试 Actor (阔剑地雷 / 可拆除掩体) - 朝北正对大厅南翼入口
	TrackSpawnedActor(World->SpawnActor<ACCB_DeployableTestActor>(ACCB_DeployableTestActor::StaticClass(), FVector(-4000.0f, -1500.0f, 0.0f), FRotator(0.0f, 0.0f, 0.0f), Params));

	// Lab 7: 500cm/s 匀速横移靶标 (ACCB_ShootingTargetActor) - 朝东正对来向射手
	{
		ACCB_ShootingTargetActor* Target = World->SpawnActor<ACCB_ShootingTargetActor>(
			ACCB_ShootingTargetActor::StaticClass(), FVector(200.0f, -3500.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), Params);
		TrackSpawnedActor(Target);
		if (Target)
		{
			if (Target->StatusTextComponent) FCCB_LevelFontUtils::ApplyChineseFont(Target->StatusTextComponent, 32.0f, EHorizTextAligment::EHTA_Center);
			FCCB_TargetMovementConfig MoveCfg;
			MoveCfg.Mode = ECCB_TargetMovementMode::Linear;
			MoveCfg.Speed = 500.0f;
			MoveCfg.Distance = 600.0f;
			MoveCfg.AxisDirection = FVector(1.0f, 0.0f, 0.0f);
			Target->SetMovementConfig(MoveCfg);
		}
	}

	// Lab 8 工位 8-3: 32-AI 性能压测开关 (ACCB_StressTestSwitch) - 朝东正对大厅西翼入口，重置内部反向文字组件
	if (ACCB_StressTestSwitch* StressSwitch = World->SpawnActor<ACCB_StressTestSwitch>(
		ACCB_StressTestSwitch::StaticClass(), FVector(-1000.0f, -3800.0f, 50.0f), FRotator(0.0f, 90.0f, 0.0f), Params))
	{
		TrackSpawnedActor(StressSwitch);
		if (StressSwitch->TitleTextComponent)
		{
			StressSwitch->TitleTextComponent->SetRelativeRotation(FRotator::ZeroRotator);
			StressSwitch->TitleTextComponent->SetWorldSize(92.0f);
			StressSwitch->TitleTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 265.0f));
		}
		if (StressSwitch->StatusTextComponent)
		{
			StressSwitch->StatusTextComponent->SetRelativeRotation(FRotator::ZeroRotator);
			StressSwitch->StatusTextComponent->SetWorldSize(52.0f);
			StressSwitch->StatusTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 175.0f));
		}
	}
}

void ACCB_ProvingGroundsBuilder::SpawnTestDummies()
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 获取场景内的射击场总管，用于注册 Lane 4 的 TTK 假人
	ACCB_ShootingRangeManager* RangeMgr = nullptr;
	for (TActorIterator<ACCB_ShootingRangeManager> It(World); It; ++It)
	{
		RangeMgr = *It;
		break;
	}

	struct FDummySpawnDef
	{
		FVector Loc;
		FRotator Rot;
	};

	const FDummySpawnDef DummySpawns[] = {
		// Lab 1 Lane 3 (有限弹速道 5m, 25m, 50m, 100m) - Y 轴阶梯错开 (-1050, -950, -850, -750)，避免直列遮挡
		{ FVector(2200.0f, -1050.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(4200.0f, -950.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(6700.0f, -850.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(11200.0f, -750.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },

		// Lab 1 Lane 4 (TTK 对账道 10m, 25m, 50m) - Y 轴阶梯错开 (-420, -300, -180)，避免直列遮挡
		{ FVector(2700.0f, -420.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(4200.0f, -300.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(6700.0f, -180.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },

		// Lab 2 材质穿透板后纵向假人 (石膏板/木板/混凝土/钢板并排对应) - 朝南正对来向射手
		{ FVector(2850.0f, 300.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(2850.0f, 600.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(2850.0f, 900.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(2850.0f, 1200.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },

		// Lab 2 跳弹反射侧方假人 - 朝东正对跳弹仪
		{ FVector(2700.0f, 1500.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f) },

		// Lab 2 工位 2-5: 4 名纵向贯穿测试假人队列 (Y = 1600, X = 2700 / 2850 / 3000 / 3150)
		{ FVector(2700.0f, 1600.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(2850.0f, 1600.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(3000.0f, 1600.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },
		{ FVector(3150.0f, 1600.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f) },

		// Lab 3 喷火器 30° 锥形 3 目标判定假人 - 朝西正对东翼廊道来向射手
		{ FVector(900.0f, 3850.0f, 100.0f), FRotator(0.0f, -90.0f, 0.0f) },
		{ FVector(1000.0f, 4000.0f, 100.0f), FRotator(0.0f, -90.0f, 0.0f) },
		{ FVector(900.0f, 4150.0f, 100.0f), FRotator(0.0f, -90.0f, 0.0f) },

		// Lab 5 工位 5-1 背刺假人 - 朝北正对进入南翼的玩家 (玩家绕至背后触发背刺)
		{ FVector(-2600.0f, 450.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },

		// Lab 5 工位 5-2 连招与削韧持盾假人 - 朝北正对进入南翼的玩家 (测试连段转移与削韧硬直)
		{ FVector(-2600.0f, 1250.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },

		// Lab 6 遮挡坑分级暴露假人 (3/3 全暴露, 1/3 半身, 0/3 全遮挡) - 朝北正对投掷区
		{ FVector(-3800.0f, -800.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },
		{ FVector(-3800.0f, -1100.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },
		{ FVector(-3800.0f, -1400.0f, 100.0f), FRotator(0.0f, 0.0f, 0.0f) },

		// Lab 7 身体重叠遮挡穿透假人对 (前假人与后假人) - 朝东正对西翼射手
		{ FVector(200.0f, -4200.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f) },
		{ FVector(200.0f, -4500.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f) },

		// Lab 8 工位 8-1 纯 C++ 基础假人 - 朝东正对西翼射手
		{ FVector(-800.0f, -2200.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f) }
	};

	for (const FDummySpawnDef& Def : DummySpawns)
	{
		ACCB_CombatDummy* Dummy = World->SpawnActor<ACCB_CombatDummy>(ACCB_CombatDummy::StaticClass(), Def.Loc, Def.Rot, Params);
		TrackSpawnedActor(Dummy);
		if (Dummy && Dummy->GetHeadupStatusText())
		{
			FCCB_LevelFontUtils::ApplyChineseFont(Dummy->GetHeadupStatusText(), 26.0f, EHorizTextAligment::EHTA_Center, EVerticalTextAligment::EVRTA_TextCenter);
		}
		if (Dummy && RangeMgr && (FMath::IsNearlyEqual(Def.Loc.Y, -300.0f, 10.0f) || FMath::IsNearlyEqual(Def.Loc.Y, -420.0f, 10.0f) || FMath::IsNearlyEqual(Def.Loc.Y, -180.0f, 10.0f))) RangeMgr->RegisterDummy(Dummy);
		if (Dummy && FMath::IsNearlyEqual(Def.Loc.X, -2600.0f, 50.0f) && FMath::IsNearlyEqual(Def.Loc.Y, 1250.0f, 50.0f))
		{
			if (FFloatProperty* Prop = CastField<FFloatProperty>(ACCB_CombatDummy::StaticClass()->FindPropertyByName(TEXT("MaxHealth")))) Prop->SetPropertyValue_InContainer(Dummy, 500.0f);
			if (FFloatProperty* Prop = CastField<FFloatProperty>(ACCB_CombatDummy::StaticClass()->FindPropertyByName(TEXT("CurrentHealth")))) Prop->SetPropertyValue_InContainer(Dummy, 500.0f);
			Dummy->ResetCombatTestDummy();
		}
	}

	// Lab 8 工位 8-1: 生成真 GAS 双轨对账假人 - 朝东正对西翼射手
	TrackSpawnedActor(World->SpawnActor<ACCB_GASCombatDummy>(
		ACCB_GASCombatDummy::StaticClass(), FVector(-800.0f, -2500.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), Params));
}
