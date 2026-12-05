// Copyright @Cooker Dev

#include "Actors/MGC_FloorTile.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Actors/MGC_FloorGameState.h"
#include "Materials/MaterialInstanceDynamic.h"

AMGC_FloorTile::AMGC_FloorTile()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // 静止态不 Tick，节省 89 块砖每帧开销

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeMesh.Succeeded())
	{
		Mesh->SetStaticMesh(CubeMesh.Object);
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BaseMaterial.Succeeded())
	{
		Mesh->SetMaterial(0, BaseMaterial.Object);
	}
}

void AMGC_FloorTile::BeginPlay()
{
	Super::BeginPlay();

	// Bug#3：本 Actor 未复制（RemoteRole=ROLE_None），BeginPlay 在 SpawnActor 内同步执行，
	// 早于 Arena 随后的 InitTile(Id, Config) —— 几何设置曾在这里读到类默认 Config（TileSize 恒 230），
	// 已整体挪入 InitTile。本函数仅保留事件绑定类逻辑（当前无）。
}

void AMGC_FloorTile::InitTile(int32 InTileId, const FMGC_FloorConfig& InConfig)
{
	TileId = InTileId;
	Config = InConfig;

	// 地砖几何：顶面在 Z=0，厚 30cm，水平留 8% 缝隙（Bug#3：从 BeginPlay 挪入，确保读到真实 Config；
	// Arena 两端 BuildArena 路径同构，本地生成后均走这里）
	BaseLocation = GetActorLocation();
	if (Mesh)
	{
		const float S = Config.TileSize * 0.92f / 100.f; // 引擎 Cube 基础尺寸 100cm
		Mesh->SetWorldScale3D(FVector(S, S, 0.3f));
		SetActorLocation(BaseLocation + FVector(0.f, 0.f, -15.f));
		BaseLocation = GetActorLocation();

		if (UMaterialInterface* Mat = Mesh->GetMaterial(0))
		{
			DynamicMaterial = Mesh->CreateDynamicMaterialInstance(0, Mat);
		}
	}
}

void AMGC_FloorTile::ApplyTrigger(float InTriggerTime, float InDelay)
{
	if (Timeline.IsTriggered()) return;
	Timeline.TriggerTime = InTriggerTime;
	Timeline.Delay = InDelay;
	SetActorTickEnabled(true); // 触发后才开启 Tick 驱动警告抖动与坠落
}

EMGC_TileState AMGC_FloorTile::EvaluateState(float SyncedMatchTime) const
{
	return Timeline.Evaluate(SyncedMatchTime, Config.WarnRatio, Config.FallDuration);
}

void AMGC_FloorTile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UWorld* World = GetWorld();
	const AMGC_FloorGameState* GameState = World ? World->GetGameState<AMGC_FloorGameState>() : nullptr;
	if (!GameState) return;

	const float Now = GameState->GetSyncedMatchTime();
	const EMGC_TileState State = EvaluateState(Now);
	const float t = Now - Timeline.TriggerTime;

	switch (State)
	{
	case EMGC_TileState::Idle:
		// 性能：静止态只在状态切换时写一次材质（89 块地砖 × 60fps 的无谓开销）
		if (State != LastVisualState && DynamicMaterial)
		{
			DynamicMaterial->SetVectorParameterValue(TEXT("Color"), IdleColor);
		}
		break;

	case EMGC_TileState::Triggered:
	{
		// 预警渐变（本地表现）：Triggered 阶段按已流逝时间把砖色向警示色插值
		// （等价于按剩余时间递减），到 Warning 边界恰好混到 TriggeredGlowMax，与 Warning 段连续
		const float P = FMath::Clamp(
			t / FMath::Max(Timeline.Delay * Config.WarnRatio, KINDA_SMALL_NUMBER),
			0.f, 1.f);
		if (DynamicMaterial)
		{
			DynamicMaterial->SetVectorParameterValue(TEXT("Color"),
				FMath::Lerp(IdleColor, WarnColor, P * TriggeredGlowMax));
		}
		break;
	}

	case EMGC_TileState::Warning:
	{
		const float W = FMath::Clamp(
			(t - Timeline.Delay * Config.WarnRatio) / FMath::Max(Timeline.Delay * (1.f - Config.WarnRatio), KINDA_SMALL_NUMBER),
			0.f, 1.f);
		if (DynamicMaterial)
		{
			// 混合比例自 TriggeredGlowMax 续升到 1（与 Triggered 渐变无缝衔接；TriggeredGlowMax=0 时退化为旧行为）
			DynamicMaterial->SetVectorParameterValue(TEXT("Color"),
				FMath::Lerp(IdleColor, WarnColor, TriggeredGlowMax + (1.f - TriggeredGlowMax) * W));
		}
		// 高频抖动（表现层本地计算，轻微时钟差无碍）
		const float Shake = FMath::Sin(Now * 60.f) * ShakeAmplitude * W;
		SetActorLocation(BaseLocation + FVector(0.f, 0.f, Shake));
		break;
	}

	case EMGC_TileState::Falling:
	{
		if (!bCollisionDisabled)
		{
			bCollisionDisabled = true;
			SetActorEnableCollision(false);
		}
		const float F = (t - Timeline.Delay) / FMath::Max(Config.FallDuration, KINDA_SMALL_NUMBER);
		SetActorLocation(BaseLocation + FVector(0.f, 0.f, -F * F * FallDepth));
		break;
	}

	case EMGC_TileState::Removed:
		if (!bCollisionDisabled)
		{
			bCollisionDisabled = true;
			SetActorEnableCollision(false);
		}
		if (!bHiddenAsRemoved)
		{
			bHiddenAsRemoved = true;
			SetActorHiddenInGame(true);
		}
		SetActorTickEnabled(false);
		break;
	}

	LastVisualState = State;
}
