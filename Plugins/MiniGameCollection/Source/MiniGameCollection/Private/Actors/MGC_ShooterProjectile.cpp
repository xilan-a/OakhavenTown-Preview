// Copyright @Cooker Dev

#include "Actors/MGC_ShooterProjectile.h"

#include "Actors/MGC_ShooterGameMode.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

AMGC_ShooterProjectile::AMGC_ShooterProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true);
	NetDormancy = DORM_Never;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	SetRootComponent(Collision);
	Collision->InitSphereRadius(10.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision); // 命中由服务器射线步进裁决

	Visual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Collision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded())
	{
		Visual->SetStaticMesh(SphereMesh.Object);
	}
	Visual->SetWorldScale3D(FVector(0.2f));
	Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AMGC_ShooterProjectile::InitProjectile(int32 InOwnerSeat, const FVector& InDir, const FMGC_ShooterWeaponStats& InStats, APawn* InShooterPawn)
{
	OwnerSeat = InOwnerSeat;
	WeaponId = InStats.WeaponId;
	ServerStats = InStats;
	Direction = InDir.GetSafeNormal();
	ShooterPawn = InShooterPawn;
	SpawnLocation = GetActorLocation();
	bArmed = false;
	bExploded = false;
}

void AMGC_ShooterProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMGC_ShooterProjectile, OwnerSeat);
	DOREPLIFETIME(AMGC_ShooterProjectile, WeaponId);
}

void AMGC_ShooterProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bExploded || !HasAuthority()) return;

	const float Step = ServerStats.ProjectileSpeed * DeltaSeconds;
	const FVector Start = GetActorLocation();
	const FVector End = Start + Direction * Step;

	// 射线步进：命中墙面/地面即引爆（配置了 ArmDistance 时先解除保险）
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MGC_ShooterProjectile), false);
	Params.AddIgnoredActor(this);
	Params.AddIgnoredActor(GetInstigator());
	// 忽略射手 Pawn 本体：Pawn 的 Instigator 常为空（AddIgnoredActor(nullptr) 是空操作），
	// 俯角开火出生点可能落在射手胶囊内，不忽略会未武装命中 → 静默哑火
	if (APawn* Shooter = ShooterPawn.Get())
	{
		Params.AddIgnoredActor(Shooter);
	}

	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	const bool bHit = GetWorld()->SweepSingleByObjectType(
		Hit, Start, End, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(10.f), Params);
	const float Traveled = FVector::Dist(SpawnLocation, bHit ? Hit.ImpactPoint : End);

	if (!bArmed && Traveled >= ServerStats.ArmDistance) bArmed = true;

	if (bHit)
	{
		// 未解除保险（贴脸开火）：按方案直接消失（避免穿墙），严禁继续飞行
		if (!bArmed)
		{
			bExploded = true;
			Destroy();
			return;
		}
		SetActorLocation(Hit.ImpactPoint);
		ExplodeAt(Hit.ImpactPoint);
		return;
	}

	SetActorLocation(End);

	if (Traveled >= ServerStats.MaxRange) ExplodeAt(End);
}

void AMGC_ShooterProjectile::ExplodeAt(const FVector& Center)
{
	if (bExploded || !HasAuthority()) return;
	bExploded = true;

	if (AMGC_ShooterGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_ShooterGameMode>() : nullptr)
	{
		GameMode->HandleExplosion(OwnerSeat, ServerStats, Center);
	}

	Destroy();
}
