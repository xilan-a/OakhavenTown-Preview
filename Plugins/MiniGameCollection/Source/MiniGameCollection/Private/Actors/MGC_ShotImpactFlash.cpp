// Copyright @Cooker Dev

#include "Actors/MGC_ShotImpactFlash.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

AMGC_ShotImpactFlash::AMGC_ShotImpactFlash()
{
	PrimaryActorTick.bCanEverTick = true; // 短命表现体（默认 0.1s）：存活期常驻 Tick 驱动放大
	// 纯本地表现：不参与网络
	bReplicates = false;

	SphereVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SphereVisual"));
	SetRootComponent(SphereVisual);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded())
	{
		SphereVisual->SetStaticMesh(SphereMesh.Object);
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BaseMaterial.Succeeded())
	{
		SphereVisual->SetMaterial(0, BaseMaterial.Object);
	}
	// 显式无碰撞：纯视觉体不得挡 ECC_Visibility 线迹（射击命中/圈外判定）
	SphereVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AMGC_ShotImpactFlash::BeginPlay()
{
	Super::BeginPlay();

	if (SphereVisual && SphereVisual->GetStaticMesh())
	{
		if (UMaterialInstanceDynamic* Mid = SphereVisual->CreateAndSetMaterialInstanceDynamic(0))
		{
			// 弹着闪金（与攻击者 "HIT -X" 命中确认同族色）
			Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.85f, 0.3f));
		}
	}

	// 到期销毁由引擎 LifeSpan 兜底（Tick 只负责放大脉冲）
	SetLifeSpan(FMath::Max(LifeSeconds, 0.02f));
}

void AMGC_ShotImpactFlash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	LifeElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(LifeElapsed / FMath::Max(LifeSeconds, KINDA_SMALL_NUMBER), 0.f, 1.f);
	if (SphereVisual)
	{
		SphereVisual->SetWorldScale3D(FVector::OneVector * BaseScale * FMath::Lerp(0.5f, 1.4f, Alpha));
	}
}

void AMGC_ShotImpactFlash::SpawnImpactFlash(UWorld* World, const FVector& Location, float LifeSeconds, float Diameter)
{
	if (!World) return;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient; // 纯本地临时表现：不随关卡保存序列化

	AMGC_ShotImpactFlash* Flash = World->SpawnActor<AMGC_ShotImpactFlash>(
		AMGC_ShotImpactFlash::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!Flash) return;

	Flash->LifeSeconds = FMath::Max(LifeSeconds, 0.02f);
	Flash->SetLifeSpan(Flash->LifeSeconds); // BeginPlay 在 SpawnActor 内已用默认寿命起算，这里按参数覆盖
	// 引擎球体基础半径 50（枢轴居中）：直径换算世界缩放
	Flash->BaseScale = FMath::Max(Diameter, 1.f) / 100.f;
	if (Flash->SphereVisual)
	{
		Flash->SphereVisual->SetWorldScale3D(FVector::OneVector * Flash->BaseScale * 0.5f);
	}
}
