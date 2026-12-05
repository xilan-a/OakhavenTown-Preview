// Copyright @Cooker Dev

#include "Actors/MGC_ShrinkRingVisual.h"

#include "Actors/MGC_ShooterGameState.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

AMGC_ShrinkRingVisual::AMGC_ShrinkRingVisual()
{
	PrimaryActorTick.bCanEverTick = true; // 常驻本地表现体：每帧读 GS 时钟推导半径/颜色
	// 纯本地表现：不参与网络
	bReplicates = false;

	RingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RingMesh"));
	SetRootComponent(RingMesh);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		RingMesh->SetStaticMesh(CylinderMesh.Object);
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BaseMaterial.Succeeded())
	{
		RingMesh->SetMaterial(0, BaseMaterial.Object);
	}
	// 显式无碰撞：纯视觉体不得挡 ECC_Visibility 线迹（射击命中/圈外判定）
	RingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// 初始隐藏：RingStartTime 之后由 Tick 自行点亮（配置未复制完成时同样保持隐藏）
	SetActorHiddenInGame(true);
}

void AMGC_ShrinkRingVisual::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const UWorld* World = GetWorld();
	const AMGC_ShooterGameState* GameState = World ? World->GetGameState<AMGC_ShooterGameState>() : nullptr;
	if (!GameState) return;

	// 与服务器占位判定同一推导：半径/进度全部由同步时钟自行推导，不依赖逐帧复制
	const FMGC_ShooterConfig& Config = GameState->GetConfig();
	const float PhaseTime = GameState->GetPhaseTime();
	const float Radius = Config.RingRadius(PhaseTime);

	// RingStartTime 之后才显示（新回合 PhaseTime 归零自动隐回；配置未到达时半径为 0 也保持隐藏）
	const bool bShow = PhaseTime >= Config.RingStartTime && Radius > 1.f;
	SetActorHiddenInGame(!bShow);
	if (!bShow) return;

	// 圆柱枢轴居中：抬高半高使环墙贴地；换算世界尺寸（基础半径 50 / 高 100）
	SetActorLocation(Config.RingCenter + FVector(0.f, 0.f, RingHeight * 0.5f));
	if (RingMesh)
	{
		RingMesh->SetWorldScale3D(FVector(Radius / 50.f, Radius / 50.f, RingHeight / 100.f));
	}

	// 颜色随 DPS 进度红移（Dps = Base + Ramp × 进度，与伤害梯度一致）
	if (UMaterialInstanceDynamic* Mid = EnsureRingMid())
	{
		Mid->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(RingStartColor, RingEndColor, Config.RingProgress(PhaseTime)));
	}
}

UMaterialInstanceDynamic* AMGC_ShrinkRingVisual::EnsureRingMid()
{
	if (!RingMid.IsValid() && RingMesh && RingMesh->GetStaticMesh())
	{
		RingMid = RingMesh->CreateAndSetMaterialInstanceDynamic(0);
	}
	return RingMid.Get();
}
