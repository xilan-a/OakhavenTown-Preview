// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_RicochetTestRig.h"
#include "Solvers/CCB_PenetrationSolver.h"
#include "Types/CCB_CollisionChannels.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortResolver.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/CCB_LevelFontUtils.h"

namespace
{
	thread_local int32 GRicochetRecursionDepth = 0;
	constexpr int32 GMaxRicochetRecursionDepth = 4;

	struct FCCB_ScopedRicochetDepth
	{
		FCCB_ScopedRicochetDepth() { ++GRicochetRecursionDepth; }
		~FCCB_ScopedRicochetDepth() { --GRicochetRecursionDepth; }
	};
}

ACCB_RicochetTestRig::ACCB_RicochetTestRig()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	TiltPlateMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TiltPlateMesh"));
	TiltPlateMesh->SetupAttachment(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		TiltPlateMesh->SetStaticMesh(CubeFinder.Object);
	}
	TiltPlateMesh->SetRelativeScale3D(FVector(0.1f, 2.0f, 2.0f)); // 200x200cm
	TiltPlateMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	TiltPlateMesh->SetCollisionObjectType(ECC_WorldDynamic);
	TiltPlateMesh->ComponentTags.AddUnique(FName(TEXT("StopBulletPenetration")));
	Tags.AddUnique(FName(TEXT("StopBulletPenetration")));
	TiltPlateMesh->SetCollisionResponseToAllChannels(ECR_Block);
	TiltPlateMesh->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);

	InfoText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("InfoText"));
	InfoText->SetupAttachment(RootScene);
	InfoText->SetRelativeLocation(FVector(0.0f, 0.0f, 250.0f));
	InfoText->SetWorldSize(52.0f);
	InfoText->SetTextRenderColor(FColor(60, 240, 255));
	InfoText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
}

void ACCB_RicochetTestRig::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_RicochetTestRig, CurrentAngleIndex);
}

void ACCB_RicochetTestRig::BeginPlay()
{
	Super::BeginPlay();
	UpdatePlateTransform();
	if (InfoText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(InfoText, 24.0f, EHorizTextAligment::EHTA_Center);
	}
}

FCCB_DamageResult ACCB_RicochetTestRig::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;
	if (GRicochetRecursionDepth >= GMaxRicochetRecursionDepth) return Result;

	FCCB_ScopedRicochetDepth ScopedDepth;
	Result.bApplied = true;
	Result.ActualDamage = Packet.Amount;

	if (!TiltPlateMesh || !GetWorld()) return Result;

	AActor* Shooter = Cast<AActor>(Packet.Instigator.Get());
	if (AController* C = Cast<AController>(Shooter))
	{
		if (C->GetPawn()) Shooter = C->GetPawn();
	}

	FVector ShotOrigin = Shooter ? (Shooter->GetActorLocation() + FVector(0.0f, 0.0f, 64.0f)) : FVector::ZeroVector;
	if (APawn* InstigatorPawn = Cast<APawn>(Shooter))
	{
		if (AController* PC = InstigatorPawn->GetController())
		{
			FVector ViewLoc;
			FRotator ViewRot;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);
			ShotOrigin = ViewLoc;
		}
		else
		{
			ShotOrigin = InstigatorPawn->GetPawnViewLocation();
		}
	}

	const FVector HitLoc = Packet.RepresentativeHit.ImpactPoint.IsZero()
		? TiltPlateMesh->GetComponentLocation()
		: Packet.RepresentativeHit.ImpactPoint;

	const FVector IncomingDir = ShotOrigin.IsZero()
		? (Shooter ? (HitLoc - Shooter->GetActorLocation()).GetSafeNormal() : FVector(1.0f, 0.0f, 0.0f))
		: (HitLoc - ShotOrigin).GetSafeNormal();

	// 直接使用钢板真实的几何表面法线，严防未初始化或默认的 UpVector
	FVector PlateNormal = TiltPlateMesh->GetForwardVector().GetSafeNormal();
	if (!Packet.RepresentativeHit.ImpactNormal.IsNearlyZero() && Packet.RepresentativeHit.ImpactNormal != FVector::UpVector)
	{
		if (FMath::Abs(FVector::DotProduct(Packet.RepresentativeHit.ImpactNormal.GetSafeNormal(), PlateNormal)) > 0.5f)
		{
			PlateNormal = Packet.RepresentativeHit.ImpactNormal.GetSafeNormal();
		}
	}
	// 强制令法线指向入射侧 (Dot < 0)，100% 保证反射线只向钢板正面弹射，绝不穿到背面！
	if (FVector::DotProduct(IncomingDir, PlateNormal) > 0.0f) PlateNormal = -PlateNormal;

	// 计算真实几何掠射角 (Grazing Angle: 0°=擦过, 90°=正射)
	const float SinGrazing = FMath::Clamp(FMath::Abs(FVector::DotProduct(-IncomingDir, PlateNormal)), 0.0f, 1.0f);
	const float ActualGrazingAngle = FMath::RadiansToDegrees(FMath::Asin(SinGrazing));

	// 判定跳弹 (实测掠射角 <= 临界阈值)
	const bool bWillRicochet = (ActualGrazingAngle <= CriticalRicochetAngleDegrees);

	FVector DrawEnd = HitLoc + PlateNormal * 100.0f;

	if (bWillRicochet)
	{
		const FVector RicochetDir = FCCB_PenetrationSolver::CalculateRicochetDirection(
			IncomingDir, PlateNormal, Packet.RandomSeed, 0);
		// 起点沿正面法线外推 4cm，杜绝自相交
		const FVector TraceStart = HitLoc + PlateNormal * 4.0f + RicochetDir * 4.0f;
		const FVector TraceEnd = TraceStart + RicochetDir * 2500.0f;

		FHitResult RicochetHit;
		FCollisionQueryParams QueryParams(TEXT("RicochetTestTrace"), false, this);
		if (Shooter) QueryParams.AddIgnoredActor(Shooter);
		if (AActor* Causer = Cast<AActor>(Packet.Causer.Get())) QueryParams.AddIgnoredActor(Causer);

		const bool bHitTarget = GetWorld()->LineTraceSingleByChannel(
			RicochetHit, TraceStart, TraceEnd, CCB_Collision::GetCombatTraceChannel(), QueryParams);

		if (bHitTarget && RicochetHit.GetActor())
		{
			FCCB_DamagePacket RicochetPacket = Packet;
			RicochetPacket.Amount = Packet.Amount * 0.65f;
			RicochetPacket.RepresentativeHit.Location = RicochetHit.Location;
			RicochetPacket.RepresentativeHit.ImpactPoint = RicochetHit.ImpactPoint;
			RicochetPacket.RepresentativeHit.Normal = RicochetHit.Normal;
			RicochetPacket.RepresentativeHit.ImpactNormal = RicochetHit.ImpactNormal;
			RicochetPacket.RepresentativeHit.BoneName = RicochetHit.BoneName;
			RicochetPacket.RepresentativeHit.Distance = RicochetHit.Distance;

			if (ICCB_DamageReceiver* Receiver = FCCB_PortResolver::ResolveDamageReceiver(RicochetHit.GetActor()))
			{
				Receiver->ReceiveDamage(RicochetPacket);
			}
			else
			{
				AController* InstigatorCtrl = nullptr;
				if (APawn* ShooterPawn = Cast<APawn>(Shooter)) InstigatorCtrl = ShooterPawn->GetController();
				else if (Shooter) InstigatorCtrl = Shooter->GetInstigatorController();
				RicochetHit.GetActor()->TakeDamage(RicochetPacket.Amount, FDamageEvent(), InstigatorCtrl, Shooter);
			}
		}

		DrawEnd = (bHitTarget && RicochetHit.bBlockingHit) ? RicochetHit.ImpactPoint : TraceEnd;
	}

	const FVector TraceOrigin = ShotOrigin.IsZero() ? (HitLoc - IncomingDir * 200.0f) : ShotOrigin;
	MulticastDrawRicochetTrajectory(TraceOrigin, HitLoc + PlateNormal * 2.0f, DrawEnd, bWillRicochet, ActualGrazingAngle, CurrentAngleIndex);
	ForceNetUpdate();

	return Result;
}

float ACCB_RicochetTestRig::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority()) return 0.0f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	FCCB_DamagePacket Packet;
	Packet.Amount = DamageAmount;
	Packet.Instigator = EventInstigator ? EventInstigator->GetPawn() : DamageCauser;
	Packet.Causer = DamageCauser;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent* PointEvent = static_cast<const FPointDamageEvent*>(&DamageEvent);
		Packet.RepresentativeHit.Location = PointEvent->HitInfo.Location;
		Packet.RepresentativeHit.ImpactPoint = PointEvent->HitInfo.ImpactPoint;
		Packet.RepresentativeHit.Normal = PointEvent->HitInfo.Normal;
		Packet.RepresentativeHit.ImpactNormal = PointEvent->HitInfo.ImpactNormal;
		Packet.RepresentativeHit.BoneName = PointEvent->HitInfo.BoneName;
		Packet.RepresentativeHit.Distance = PointEvent->HitInfo.Distance;
	}
	ReceiveDamage(Packet);
	return Actual;
}

void ACCB_RicochetTestRig::MulticastDrawRicochetTrajectory_Implementation(
	FVector Start, FVector Impact, FVector End, bool bRicocheted, float MeasuredGrazingAngle, int32 SyncedAngleIndex)
{
	if (CurrentAngleIndex != SyncedAngleIndex)
	{
		CurrentAngleIndex = SyncedAngleIndex;
		UpdatePlateTransform();
	}

	const float PresetAngle = PresetAngles.IsValidIndex(CurrentAngleIndex) ? PresetAngles[CurrentAngleIndex] : 20.0f;
	const FString VerdictStr = bRicocheted ? TEXT("触发跳弹反射") : TEXT("超出临界角/吸收");
	const FString Status = FString::Printf(
		TEXT("【跳弹实验仪】钢板倾角: %.0f° | 实测掠射角: %.1f° (阈值≤%.1f°)\n判定: [%s] | 按 [F] 切换钢板倾角"),
		PresetAngle, MeasuredGrazingAngle, CriticalRicochetAngleDegrees, *VerdictStr);

	if (InfoText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(InfoText, 24.0f, EHorizTextAligment::EHTA_Center);
		InfoText->SetText(FText::FromString(Status));
		InfoText->SetTextRenderColor(bRicocheted ? FColor::Yellow : FColor::Red);
	}

	if (UWorld* World = GetWorld())
	{
		if (World->GetNetMode() != NM_DedicatedServer)
		{
			DrawDebugLine(World, Start, Impact, FColor::Cyan, false, 4.0f, 0, 2.0f);
			DrawDebugLine(World, Impact, End, bRicocheted ? FColor::Yellow : FColor::Red, false, 4.0f, 0, 3.0f);
			DrawDebugSphere(World, End, 8.0f, 12, bRicocheted ? FColor::Yellow : FColor::Red, false, 4.0f, 0, 2.0f);
		}
	}
}

void ACCB_RicochetTestRig::CycleAngle()
{
	if (!HasAuthority()) return;
	if (PresetAngles.Num() > 0) CurrentAngleIndex = (CurrentAngleIndex + 1) % PresetAngles.Num();
	UpdatePlateTransform();
}

void ACCB_RicochetTestRig::OnRep_CurrentAngleIndex()
{
	UpdatePlateTransform();
}

void ACCB_RicochetTestRig::UpdatePlateTransform()
{
	const float Angle = PresetAngles.IsValidIndex(CurrentAngleIndex) ? PresetAngles[CurrentAngleIndex] : 20.0f;
	TiltPlateMesh->SetRelativeRotation(FRotator(0.0f, -45.0f + (Angle - 20.0f), 0.0f));

	const bool bWillRicochet = (Angle <= CriticalRicochetAngleDegrees);
	const FString Status = FString::Printf(
		TEXT("【跳弹实验仪】钢板倾角: %.0f° (阈值≤%.1f°)\n按 [F] 切换倾角 | 等待射击测试掠射角..."),
		Angle, CriticalRicochetAngleDegrees);

	if (InfoText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(InfoText, 24.0f, EHorizTextAligment::EHTA_Center);
		InfoText->SetText(FText::FromString(Status));
		InfoText->SetTextRenderColor(bWillRicochet ? FColor::Yellow : FColor(60, 240, 255));
	}
}
