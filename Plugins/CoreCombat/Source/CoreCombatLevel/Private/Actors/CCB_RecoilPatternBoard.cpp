// Copyright Cooker Game. All Rights Reserved.

#include "Actors/CCB_RecoilPatternBoard.h"
#include "Types/CCB_CollisionChannels.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/CCB_LevelFontUtils.h"

ACCB_RecoilPatternBoard::ACCB_RecoilPatternBoard()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	BoardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoardMesh"));
	BoardMesh->SetupAttachment(RootComponent);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded())
	{
		BoardMesh->SetStaticMesh(CubeFinder.Object);
	}
	BoardMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 175.0f));
	BoardMesh->SetRelativeScale3D(FVector(0.1f, 3.5f, 3.5f)); // 350cm x 350cm
	BoardMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BoardMesh->SetCollisionObjectType(ECC_WorldDynamic);
	BoardMesh->SetCollisionResponseToAllChannels(ECR_Block);
	BoardMesh->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);

	StatsText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatsText"));
	StatsText->SetupAttachment(RootComponent);
	StatsText->SetRelativeLocation(FVector(10.0f, 0.0f, 400.0f));
	StatsText->SetRelativeRotation(FRotator::ZeroRotator);
	StatsText->SetWorldSize(60.0f);
	StatsText->SetTextRenderColor(FColor(60, 230, 255));
	StatsText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);

	BoardTitle = FText::FromString(TEXT("[后坐力画布就绪: 请射击]"));
}

void ACCB_RecoilPatternBoard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACCB_RecoilPatternBoard, BoardTitle);
}

void ACCB_RecoilPatternBoard::BeginPlay()
{
	Super::BeginPlay();
	if (StatsText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatsText, 60.0f, EHorizTextAligment::EHTA_Center);
		StatsText->SetText(BoardTitle);
	}
}

void ACCB_RecoilPatternBoard::SetBoardTitle(const FText& NewTitle)
{
	if (!HasAuthority()) return;
	BoardTitle = NewTitle;
	if (HitWorldPoints.IsEmpty() && StatsText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatsText, 60.0f, EHorizTextAligment::EHTA_Center);
		StatsText->SetText(BoardTitle);
	}
}

void ACCB_RecoilPatternBoard::OnRep_BoardTitle()
{
	if (HitWorldPoints.IsEmpty() && StatsText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatsText, 60.0f, EHorizTextAligment::EHTA_Center);
		StatsText->SetText(BoardTitle);
	}
}

void ACCB_RecoilPatternBoard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HitWorldPoints.Num() > 0 && AutoResetIdleSeconds > 0.0f)
	{
		const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (LastHitTimestamp >= 0.0 && (CurrentTime - LastHitTimestamp) > AutoResetIdleSeconds)
		{
			ClearBoard();
		}
		else
		{
			RedrawTrajectory();
		}
	}
}

FCCB_DamageResult ACCB_RecoilPatternBoard::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;

	Result.bApplied = true;
	Result.ActualDamage = Packet.Amount;

	const FVector HitPoint = Packet.RepresentativeHit.ImpactPoint.IsNearlyZero()
		? Packet.RepresentativeHit.Location
		: Packet.RepresentativeHit.ImpactPoint;

	MulticastRecordHitPoint(HitPoint);

	return Result;
}

float ACCB_RecoilPatternBoard::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority()) return 0.0f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	FVector HitPoint = GetActorLocation();
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent* PointEvent = static_cast<const FPointDamageEvent*>(&DamageEvent);
		HitPoint = PointEvent->HitInfo.ImpactPoint.IsNearlyZero() ? PointEvent->HitInfo.Location : PointEvent->HitInfo.ImpactPoint;
	}
	MulticastRecordHitPoint(HitPoint);
	return Actual;
}

void ACCB_RecoilPatternBoard::MulticastRecordHitPoint_Implementation(FVector HitPoint)
{
	const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (LastHitTimestamp >= 0.0 && (CurrentTime - LastHitTimestamp) > AutoResetIdleSeconds)
	{
		ClearBoard();
	}
	LastHitTimestamp = CurrentTime;

	if (HitWorldPoints.Num() >= MaxRecordedHits)
	{
		HitWorldPoints.RemoveAt(0);
		if (LocalHitOffsetsCm.Num() > 0) LocalHitOffsetsCm.RemoveAt(0);
	}

	const FVector LocalPoint = GetActorTransform().InverseTransformPosition(HitPoint);
	LocalHitOffsetsCm.Add(FVector2D(LocalPoint.Y, LocalPoint.Z));
	HitWorldPoints.Add(HitPoint);

	UpdateStatsDisplay();
	RedrawTrajectory();
}

void ACCB_RecoilPatternBoard::ClearBoard()
{
	HitWorldPoints.Reset();
	LocalHitOffsetsCm.Reset();
	LastHitTimestamp = -1.0;

	if (StatsText)
	{
		FCCB_LevelFontUtils::ApplyChineseFont(StatsText, 60.0f, EHorizTextAligment::EHTA_Center);
		StatsText->SetText(BoardTitle.IsEmpty() ? FText::FromString(TEXT("[后坐力画布已重置: 请射击]")) : BoardTitle);
	}
}

void ACCB_RecoilPatternBoard::UpdateStatsDisplay()
{
	if (!StatsText || LocalHitOffsetsCm.IsEmpty()) return;

	float MinY = LocalHitOffsetsCm[0].X;
	float MaxY = LocalHitOffsetsCm[0].X;
	float MinZ = LocalHitOffsetsCm[0].Y;
	float MaxZ = LocalHitOffsetsCm[0].Y;

	for (const FVector2D& Pt : LocalHitOffsetsCm)
	{
		MinY = FMath::Min(MinY, Pt.X);
		MaxY = FMath::Max(MaxY, Pt.X);
		MinZ = FMath::Min(MinZ, Pt.Y);
		MaxZ = FMath::Max(MaxZ, Pt.Y);
	}

	const float ClimbZ = FMath::Max(0.0f, MaxZ - MinZ);
	const float HorizSpreadY = FMath::Max(0.0f, MaxY - MinY);
	const FVector2D BasePoint = LocalHitOffsetsCm[0];

	TArray<float> Distances;
	Distances.Reserve(LocalHitOffsetsCm.Num());
	for (const FVector2D& Pt : LocalHitOffsetsCm)
	{
		Distances.Add(FVector2D::Distance(Pt, BasePoint));
	}
	Distances.Sort();
	const int32 P90Idx = FMath::Clamp(FMath::FloorToInt(Distances.Num() * 0.9f), 0, Distances.Num() - 1);
	const float Radius90 = Distances[P90Idx];

	const FString StatsString = FString::Printf(
		TEXT("连击弹孔: %d 发\n垂直爬升: %.1f cm\n水平散布: %.1f cm\nR90包络径: %.1f cm"),
		HitWorldPoints.Num(), ClimbZ, HorizSpreadY, Radius90);

	FCCB_LevelFontUtils::ApplyChineseFont(StatsText, 60.0f, EHorizTextAligment::EHTA_Center);
	StatsText->SetText(FText::FromString(StatsString));
}

void ACCB_RecoilPatternBoard::RedrawTrajectory()
{
	UWorld* World = GetWorld();
	if (!World || IsRunningDedicatedServer() || World->GetNetMode() == NM_DedicatedServer) return;

	for (int32 i = 0; i < HitWorldPoints.Num(); ++i)
	{
		const FColor DotColor = (i == 0) ? FColor::Green : FColor::Yellow;
		DrawDebugSphere(World, HitWorldPoints[i], 3.0f, 8, DotColor, false, -1.0f, 0, 1.5f);

		if (i > 0)
		{
			DrawDebugLine(World, HitWorldPoints[i - 1], HitWorldPoints[i], FColor::Orange, false, -1.0f, 0, 1.0f);
		}
	}
}
