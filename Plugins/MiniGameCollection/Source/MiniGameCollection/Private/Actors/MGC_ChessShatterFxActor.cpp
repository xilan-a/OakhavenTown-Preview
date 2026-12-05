// Copyright @Cooker Dev

#include "Actors/MGC_ChessShatterFxActor.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

AMGC_ChessShatterFxActor::AMGC_ChessShatterFxActor()
{
	PrimaryActorTick.bCanEverTick = true;
	SetReplicates(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* ShardMesh = CubeMesh.Succeeded() ? CubeMesh.Object : nullptr;

	constexpr int32 NumShards = 14;
	for (int32 i = 0; i < NumShards; ++i)
	{
		UStaticMeshComponent* Shard = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Shard_%d"), i));
		Shard->SetupAttachment(Root);
		if (ShardMesh)
		{
			Shard->SetStaticMesh(ShardMesh);
		}
		// 仅与棋盘/世界静态几何体发生物理碰撞，忽略 Pawn 与鼠标点击射线（防阻挡后续选子）
		Shard->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
		Shard->SetCollisionObjectType(ECC_PhysicsBody);
		Shard->SetCollisionResponseToAllChannels(ECR_Ignore);
		Shard->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		Shard->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		Shards.Add(Shard);
	}
}

void AMGC_ChessShatterFxActor::InitShatter(const FVector& AttackDir, float SquareSize, UMaterialInterface* PieceMat)
{
	const float ScaleFactor = FMath::Max(SquareSize / 100.f, 0.25f);
	const FVector SafeDir = AttackDir.GetSafeNormal2D();

	InitialScales.Init(FVector::ZeroVector, Shards.Num());
	for (int32 i = 0; i < Shards.Num(); ++i)
	{
		UStaticMeshComponent* Shard = Shards[i];
		if (!Shard) continue;

		// 在棋子柱体体积内随机分布不规则石块切片
		const FVector LocalOffset(
			FMath::FRandRange(-12.f, 12.f) * ScaleFactor,
			FMath::FRandRange(-12.f, 12.f) * ScaleFactor,
			FMath::FRandRange(6.f, 48.f) * ScaleFactor);
		const FVector ShardScale(
			FMath::FRandRange(0.06f, 0.14f) * ScaleFactor,
			FMath::FRandRange(0.05f, 0.13f) * ScaleFactor,
			FMath::FRandRange(0.04f, 0.12f) * ScaleFactor);

		InitialScales[i] = ShardScale;
		Shard->SetRelativeLocationAndRotation(LocalOffset, FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f)));
		Shard->SetWorldScale3D(ShardScale);

		if (PieceMat)
		{
			Shard->SetMaterial(0, PieceMat);
		}

		Shard->SetSimulatePhysics(true);
		Shard->SetMassOverrideInKg(NAME_None, 0.4f, true);

		// 沿进攻冲锋方向 + 向上锥形散射施加爆裂冲量与旋转角冲量
		const FVector ConeDir = FMath::VRandCone(SafeDir + FVector(0.f, 0.f, 0.65f), FMath::DegreesToRadians(42.f));
		const float ImpulseMag = FMath::FRandRange(220.f, 520.f) * ScaleFactor;
		Shard->AddImpulse(ConeDir * ImpulseMag, NAME_None, true);
		Shard->AddAngularImpulseInDegrees(FMath::VRand() * 540.f, NAME_None, true);
	}
}

void AMGC_ChessShatterFxActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	Elapsed += DeltaSeconds;
	if (Elapsed >= LifeSpanSeconds)
	{
		Destroy();
		return;
	}

	// 后半段（1.2s 后）碎石块平滑缩小消散，保持棋盘整洁
	const float FadeStart = LifeSpanSeconds * 0.55f;
	if (Elapsed > FadeStart)
	{
		const float Alpha = 1.f - FMath::Clamp((Elapsed - FadeStart) / (LifeSpanSeconds - FadeStart), 0.f, 1.f);
		for (int32 i = 0; i < Shards.Num(); ++i)
		{
			if (Shards[i] && InitialScales.IsValidIndex(i))
			{
				Shards[i]->SetWorldScale3D(InitialScales[i] * Alpha);
			}
		}
	}
}
