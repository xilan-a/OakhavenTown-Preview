// Copyright Cooker Game. All Rights Reserved.

#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CCB_LagCompensationComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Types/CCB_CollisionChannels.h"
#include "UI/CCB_CombatStatusWidget.h"
#include "UObject/ConstructorHelpers.h"

ACCB_ShootingTargetActor::ACCB_ShootingTargetActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(false);

	RootCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("RootCapsule"));
	RootCapsule->InitCapsuleSize(40.0f, 90.0f);
	RootCapsule->ComponentTags.AddUnique(FName(TEXT("CombatHitbox")));
	RootCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	RootCapsule->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
	RootCapsule->SetCollisionResponseToAllChannels(ECR_Ignore);
	RootCapsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	RootCapsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	RootCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	RootCapsule->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	RootCapsule->SetCanEverAffectNavigation(false);
	RootComponent = RootCapsule;

	TargetMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TargetMesh"));
	TargetMesh->SetupAttachment(RootCapsule);
	TargetMesh->ComponentTags.AddUnique(FName(TEXT("CombatHitbox")));
	TargetMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	TargetMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	TargetMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	TargetMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	TargetMesh->SetCollisionResponseToChannel(CCB_Collision::GetCombatTraceChannel(), ECR_Block);
	TargetMesh->SetRelativeLocation(FVector::ZeroVector);
	TargetMesh->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.8f));

	StatusWidgetComponent = CreateDefaultSubobject<UWidgetComponent>(TEXT("StatusWidgetComponent"));
	StatusWidgetComponent->SetupAttachment(RootCapsule);
	StatusWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 155.0f));
	StatusWidgetComponent->SetWidgetSpace(EWidgetSpace::Screen);
	StatusWidgetComponent->SetDrawSize(FVector2D(150.0f, 38.0f));

	StatusTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StatusTextComponent"));
	StatusTextComponent->SetupAttachment(RootCapsule);
	StatusTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 120.0f));
	StatusTextComponent->SetHorizontalAlignment(EHTA_Center);
	StatusTextComponent->SetVerticalAlignment(EVRTA_TextCenter);
	StatusTextComponent->SetWorldSize(32.0f);
	StatusTextComponent->SetTextRenderColor(FColor(80, 255, 120));
	StatusTextComponent->SetText(FText::FromString(TEXT("HP: 100/100 | HIT: 0")));

	LagCompensationComponent = CreateDefaultSubobject<UCCB_LagCompensationComponent>(TEXT("LagCompensationComponent"));
	LagCompensationComponent->bAllowCurrentFrameFallbackHits = true;

	FeedbackWidgetClass = TSoftClassPtr<UCCB_CombatStatusWidget>(FSoftClassPath(TEXT("/CoreCombat/UI/WBP_CCB_CombatStatus.WBP_CCB_CombatStatus_C")));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMeshFinder(
		TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMeshFinder.Succeeded())
	{
		TargetMesh->SetStaticMesh(CylinderMeshFinder.Object);
	}
}

void ACCB_ShootingTargetActor::PostActorCreated()
{
	Super::PostActorCreated();
	InitialSpawnLocation = GetActorLocation();
	bInitialSpawnLocationSet = true;
}

void ACCB_ShootingTargetActor::BeginPlay()
{
	Super::BeginPlay();

	// 强制对齐网格体与根碰撞胶囊体
	if (TargetMesh)
	{
		TargetMesh->SetRelativeLocation(FVector::ZeroVector);
		TargetMesh->SetRelativeRotation(FRotator::ZeroRotator);
	}

	if (!bInitialSpawnLocationSet)
	{
		InitialSpawnLocation = GetActorLocation();
		bInitialSpawnLocationSet = true;
	}
	AccumulatedMovementTimeSeconds = 0.0;

	if (HasAuthority())
	{
		CurrentHealth = MaxHealth;
		CurrentArmor = MaxArmor;
		bIsDead = false;
		if (GetWorld())
		{
			SpawnServerTimeSeconds = GetWorld()->GetTimeSeconds();
		}
	}

	// Dedicated Server 跳过 UMG 加载与 3D 文本视觉初始化
	if (!IsRunningDedicatedServer())
	{
		if (StatusWidgetComponent)
		{
			if (!StatusWidgetComponent->GetWidgetClass())
			{
				if (UClass* LoadedWidgetClass = FeedbackWidgetClass.LoadSynchronous())
				{
					StatusWidgetComponent->SetWidgetClass(LoadedWidgetClass);
					StatusWidgetComponent->InitWidget();
				}
			}
			StatusWidgetComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 155.0f));
			StatusWidgetComponent->SetDrawSize(FVector2D(150.0f, 38.0f));
			StatusWidget = Cast<UCCB_CombatStatusWidget>(StatusWidgetComponent->GetUserWidgetObject());
		}

		if (StatusTextComponent) UCCB_CombatStatusWidget::ApplyChinese3DText(StatusTextComponent);
		UpdateVisuals();
	}
}

void ACCB_ShootingTargetActor::SetInitialSpawnLocation(const FVector& NewLocation)
{
	if (!HasAuthority()) return;

	InitialSpawnLocation = NewLocation;
	bInitialSpawnLocationSet = true;
	AccumulatedMovementTimeSeconds = 0.0;
	SetActorLocation(NewLocation);
	ForceNetUpdate();
}

void ACCB_ShootingTargetActor::OnRep_InitialSpawnLocation()
{
	bInitialSpawnLocationSet = true;
}

void ACCB_ShootingTargetActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (GetWorld())
	{
		double CurrentTime = GetWorld()->GetTimeSeconds();
		if (!HasAuthority())
		{
			if (const AGameStateBase* GS = GetWorld()->GetGameState())
			{
				const double ServerTime = GS->GetServerWorldTimeSeconds();
				if (ServerTime > 0.0) CurrentTime = ServerTime;
			}
		}
		const double ElapsedTime = CurrentTime - SpawnServerTimeSeconds;
		SetActorLocation(EvaluatePositionAtTime(ElapsedTime));
	}

	if (!IsRunningDedicatedServer() && StatusTextComponent)
	{
		if (UWorld* World = GetWorld())
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
				{
					const FVector CamLoc = CamMgr->GetCameraLocation();
					const FVector TextLoc = StatusTextComponent->GetComponentLocation();
					StatusTextComponent->SetWorldRotation((CamLoc - TextLoc).Rotation());
				}
			}
		}
	}
}

void ACCB_ShootingTargetActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void ACCB_ShootingTargetActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_ShootingTargetActor, MovementConfig);
	DOREPLIFETIME(ACCB_ShootingTargetActor, SpawnServerTimeSeconds);
	DOREPLIFETIME(ACCB_ShootingTargetActor, InitialSpawnLocation);
	DOREPLIFETIME(ACCB_ShootingTargetActor, MaxHealth);
	DOREPLIFETIME(ACCB_ShootingTargetActor, CurrentHealth);
	DOREPLIFETIME(ACCB_ShootingTargetActor, MaxArmor);
	DOREPLIFETIME(ACCB_ShootingTargetActor, CurrentArmor);
	DOREPLIFETIME(ACCB_ShootingTargetActor, ArmorAbsorptionRate);
	DOREPLIFETIME(ACCB_ShootingTargetActor, bIsDead);
	DOREPLIFETIME(ACCB_ShootingTargetActor, TotalHitCount);
}

FVector ACCB_ShootingTargetActor::EvaluatePositionAtTime(double TimeSeconds) const
{
	const FVector BaseLocation = bInitialSpawnLocationSet ? InitialSpawnLocation : GetActorLocation();
	return EvaluatePositionAtTime(MovementConfig, BaseLocation, TimeSeconds);
}

FVector ACCB_ShootingTargetActor::EvaluatePositionAtTime(
	const FCCB_TargetMovementConfig& InConfig,
	const FVector& InInitialLocation,
	double TimeSeconds)
{
	if (!FMath::IsFinite(TimeSeconds)) return InInitialLocation;
	if (InConfig.Mode == ECCB_TargetMovementMode::Static) return InInitialLocation;

	switch (InConfig.Mode)
	{
	case ECCB_TargetMovementMode::Linear:
	{
		const float AbsSpeed = FMath::Abs(InConfig.Speed);
		const float AbsDistance = FMath::Abs(InConfig.Distance);
		if (AbsSpeed <= KINDA_SMALL_NUMBER || AbsDistance <= KINDA_SMALL_NUMBER) return InInitialLocation;

		const FVector Axis = InConfig.AxisDirection.GetSafeNormal();
		if (Axis.IsNearlyZero()) return InInitialLocation;

		// 周期为 4 * Distance / Speed (从 0 -> +D -> -D -> 0)
		const double HalfTrip = static_cast<double>(AbsDistance) / static_cast<double>(AbsSpeed);
		const double CyclePeriod = 4.0 * HalfTrip;
		if (CyclePeriod <= KINDA_SMALL_NUMBER) return InInitialLocation;

		double ModTime = FMath::Fmod(TimeSeconds, CyclePeriod);
		if (ModTime < 0.0) ModTime += CyclePeriod;

		double Progress = 0.0;
		if (ModTime < HalfTrip)
		{
			Progress = static_cast<double>(AbsSpeed) * ModTime;
		}
		else if (ModTime < 3.0 * HalfTrip)
		{
			Progress = 2.0 * static_cast<double>(AbsDistance) - static_cast<double>(AbsSpeed) * ModTime;
		}
		else
		{
			Progress = static_cast<double>(AbsSpeed) * ModTime - 4.0 * static_cast<double>(AbsDistance);
		}

		return InInitialLocation + Axis * static_cast<float>(Progress);
	}

	case ECCB_TargetMovementMode::Circular:
	{
		const float AbsSpeed = FMath::Abs(InConfig.Speed);
		const float Radius = FMath::Abs(InConfig.Distance);
		if (AbsSpeed <= KINDA_SMALL_NUMBER || Radius <= KINDA_SMALL_NUMBER) return InInitialLocation;

		const double AngularSpeed = static_cast<double>(AbsSpeed) / static_cast<double>(Radius);
		const double Angle = TimeSeconds * AngularSpeed;

		FVector AxisU = InConfig.AxisDirection.GetSafeNormal();
		if (AxisU.IsNearlyZero()) AxisU = FVector::ForwardVector;

		const FVector UpRef = FMath::Abs(AxisU.Z) < 0.99f ? FVector::UpVector : FVector::RightVector;
		const FVector AxisV = (AxisU ^ UpRef).GetSafeNormal();

		const double CosTheta = FMath::Cos(Angle);
		const double SinTheta = FMath::Sin(Angle);
		const FVector Offset = (AxisU * static_cast<float>(CosTheta) + AxisV * static_cast<float>(SinTheta)) * Radius;

		return InInitialLocation + Offset;
	}

	case ECCB_TargetMovementMode::RandomPatrol:
	{
		const float AbsSpeed = FMath::Abs(InConfig.Speed);
		const float AbsDistance = FMath::Abs(InConfig.Distance);
		if (AbsSpeed <= KINDA_SMALL_NUMBER || AbsDistance <= KINDA_SMALL_NUMBER) return InInitialLocation;

		const FVector Axis = InConfig.AxisDirection.GetSafeNormal();
		if (Axis.IsNearlyZero()) return InInitialLocation;

		const double StepInterval = static_cast<double>(FMath::Max(0.1f, InConfig.TurnInterval));
		constexpr int32 NumWaypoints = 8;

		// 确定性闭环路径点，并按真实 Speed 限制相邻路点间的移动步速
		auto GetWaypointProgress = [&](int32 Index) -> double
		{
			if (Index <= 0 || Index >= NumWaypoints) return 0.0;
			const uint32 HashVal = HashCombine(GetTypeHash(InConfig.RandomSeed), GetTypeHash(Index));
			const double Normalized = static_cast<double>(HashVal & 0xFFFF) / 65535.0;
			return (Normalized * 2.0 - 1.0) * static_cast<double>(AbsDistance);
		};

		double SegmentDurations[NumWaypoints];
		double LoopDuration = 0.0;
		for (int32 i = 0; i < NumWaypoints; ++i)
		{
			const double P0 = GetWaypointProgress(i);
			const double P1 = GetWaypointProgress((i + 1) % NumWaypoints);
			const double TravelTime = FMath::Abs(P1 - P0) / static_cast<double>(AbsSpeed);
			SegmentDurations[i] = FMath::Max(StepInterval, TravelTime);
			LoopDuration += SegmentDurations[i];
		}
		if (LoopDuration <= KINDA_SMALL_NUMBER) return InInitialLocation;

		double ModTime = FMath::Fmod(TimeSeconds, LoopDuration);
		if (ModTime < 0.0) ModTime += LoopDuration;

		double Elapsed = 0.0;
		for (int32 i = 0; i < NumWaypoints; ++i)
		{
			const double SegDur = SegmentDurations[i];
			if (ModTime <= Elapsed + SegDur || i == NumWaypoints - 1)
			{
				const double Alpha = FMath::Clamp((ModTime - Elapsed) / FMath::Max(KINDA_SMALL_NUMBER, SegDur), 0.0, 1.0);
				const double P0 = GetWaypointProgress(i);
				const double P1 = GetWaypointProgress((i + 1) % NumWaypoints);
				const double Progress = FMath::Lerp(P0, P1, Alpha);
				return InInitialLocation + Axis * static_cast<float>(Progress);
			}
			Elapsed += SegDur;
		}
		return InInitialLocation;
	}

	case ECCB_TargetMovementMode::CrouchJump:
	{
		const double Cycle = static_cast<double>(FMath::Max(0.1f, InConfig.CycleDuration));
		double ModTime = FMath::Fmod(TimeSeconds, Cycle);
		if (ModTime < 0.0) ModTime += Cycle;

		const double Phase = ModTime / Cycle;
		double ZOffset = 0.0;

		if (Phase < 0.4)
		{
			ZOffset = -40.0 * FMath::Sin((Phase / 0.4) * UE_DOUBLE_PI);
		}
		else if (Phase > 0.5 && Phase < 0.9)
		{
			const double JumpPhase = (Phase - 0.5) / 0.4;
			ZOffset = 60.0 * FMath::Sin(JumpPhase * UE_DOUBLE_PI);
		}

		return InInitialLocation + FVector(0.0f, 0.0f, static_cast<float>(ZOffset));
	}

	default:
		break;
	}

	return InInitialLocation;
}

void ACCB_ShootingTargetActor::UpdateMovement(float DeltaSeconds)
{
	if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f || MovementConfig.Mode == ECCB_TargetMovementMode::Static) return;

	if (!bInitialSpawnLocationSet)
	{
		InitialSpawnLocation = GetActorLocation();
		bInitialSpawnLocationSet = true;
	}

	AccumulatedMovementTimeSeconds += static_cast<double>(DeltaSeconds);
	const FVector BaseLocation = bInitialSpawnLocationSet ? InitialSpawnLocation : GetActorLocation();
	SetActorLocation(EvaluatePositionAtTime(MovementConfig, BaseLocation, AccumulatedMovementTimeSeconds));
}

float ACCB_ShootingTargetActor::ApplyHit(float RawDamage, FGameplayTag HitZone, bool bHeadshot)
{
	if (!HasAuthority()) return 0.0f;
	if (!FMath::IsFinite(RawDamage) || RawDamage <= 0.0f) return 0.0f;
	if (bIsDead) return 0.0f;

	float ActualArmorAbsorb = 0.0f;
	if (CurrentArmor > 0.0f && ArmorAbsorptionRate > 0.0f)
	{
		const float DesiredAbsorb = RawDamage * FMath::Clamp(ArmorAbsorptionRate, 0.0f, 1.0f);
		ActualArmorAbsorb = FMath::Min(CurrentArmor, DesiredAbsorb);
		CurrentArmor -= ActualArmorAbsorb;
	}

	const float HealthDamage = FMath::Max(0.0f, RawDamage - ActualArmorAbsorb);
	CurrentHealth = FMath::Max(0.0f, CurrentHealth - HealthDamage);

	if (CurrentHealth <= 0.0f) bIsDead = true;

	const float TotalDealt = ActualArmorAbsorb + HealthDamage;
	OnTargetHit.Broadcast(this, TotalDealt, HitZone, bIsDead);
	return TotalDealt;
}

void ACCB_ShootingTargetActor::UpdateVisuals(float LastDamageAmount, int32 HitCount)
{
	if (IsRunningDedicatedServer()) return;

	if (LastDamageAmount > 0.0f)
	{
		CachedLastDamage = LastDamageAmount;
	}
	if (HitCount >= 0)
	{
		TotalHitCount = HitCount;
	}

	if (!StatusWidget && StatusWidgetComponent)
	{
		StatusWidget = Cast<UCCB_CombatStatusWidget>(StatusWidgetComponent->GetUserWidgetObject());
	}
	if (StatusWidget)
	{
		StatusWidget->SetHealth(CurrentHealth, MaxHealth);
		if (CachedLastDamage > 0.0f)
		{
			StatusWidget->ShowDamage(CachedLastDamage);
		}
		else
		{
			StatusWidget->HideDamage();
		}
	}

	if (StatusTextComponent)
	{
		StatusTextComponent->SetTextRenderColor(bIsDead ? FColor::Red : (CurrentHealth < MaxHealth ? FColor::Yellow : FColor(80, 255, 120)));
		if (CachedLastDamage > 0.0f)
		{
			StatusTextComponent->SetText(FText::FromString(FString::Printf(
				TEXT("HP: %d/%d | HIT: %d (-%.0f)%s"),
				FMath::RoundToInt(CurrentHealth),
				FMath::RoundToInt(MaxHealth),
				TotalHitCount,
				CachedLastDamage,
				bIsDead ? TEXT(" [DEAD]") : TEXT(""))));
		}
		else
		{
			StatusTextComponent->SetText(FText::FromString(FString::Printf(
				TEXT("HP: %d/%d | HIT: %d%s"),
				FMath::RoundToInt(CurrentHealth),
				FMath::RoundToInt(MaxHealth),
				TotalHitCount,
				bIsDead ? TEXT(" [DEAD]") : TEXT(""))));
		}
		UCCB_CombatStatusWidget::ApplyChinese3DText(StatusTextComponent);
	}
}

void ACCB_ShootingTargetActor::HideDamageNumber()
{
	if (IsRunningDedicatedServer()) return;

	CachedLastDamage = 0.0f;
	if (StatusWidget) StatusWidget->HideDamage();
	UpdateVisuals();
}

void ACCB_ShootingTargetActor::MulticastOnTargetHit_Implementation(
	float Damage, float AuthoritativeHealth, float AuthoritativeMaxHealth, int32 AuthoritativeHitCount, FGameplayTag HitRegionTag)
{
	(void)HitRegionTag;
	if (IsRunningDedicatedServer()) return;

	if (!HasAuthority())
	{
		if (AuthoritativeMaxHealth > 0.0f) MaxHealth = AuthoritativeMaxHealth;
		if (AuthoritativeHealth >= 0.0f) CurrentHealth = AuthoritativeHealth;
		bIsDead = (CurrentHealth <= 0.0f);
	}

	TotalHitCount = AuthoritativeHitCount;
	CachedLastDamage = Damage;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
		World->GetTimerManager().SetTimer(DamageNumberTimerHandle, this, &ACCB_ShootingTargetActor::HideDamageNumber, 1.5f, false);
	}

	UpdateVisuals(Damage, AuthoritativeHitCount);
}

void ACCB_ShootingTargetActor::ResetTarget()
{
	if (!HasAuthority()) return;

	CurrentHealth = MaxHealth;
	CurrentArmor = MaxArmor;
	bIsDead = false;
	TotalHitCount = 0;
	CachedLastDamage = 0.0f;
	AccumulatedMovementTimeSeconds = 0.0;

	if (!IsRunningDedicatedServer())
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
		UpdateVisuals();
	}

	SpawnServerTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	const FVector ResetLocation = bInitialSpawnLocationSet ? InitialSpawnLocation : GetActorLocation();
	SetActorLocation(ResetLocation);
	ForceNetUpdate();
	OnTargetReset.Broadcast(this);
}

void ACCB_ShootingTargetActor::SetMovementConfig(const FCCB_TargetMovementConfig& NewConfig)
{
	if (!HasAuthority()) return;

	MovementConfig = NewConfig;
	AccumulatedMovementTimeSeconds = 0.0;
	ForceNetUpdate();
}

void ACCB_ShootingTargetActor::SetVitals(float InMaxHealth, float InMaxArmor, float InArmorAbsorption)
{
	if (!HasAuthority()) return;

	MaxHealth = FMath::IsFinite(InMaxHealth) ? FMath::Max(1.0f, InMaxHealth) : 100.0f;
	MaxArmor = FMath::IsFinite(InMaxArmor) ? FMath::Max(0.0f, InMaxArmor) : 0.0f;
	ArmorAbsorptionRate = FMath::IsFinite(InArmorAbsorption) ? FMath::Clamp(InArmorAbsorption, 0.0f, 1.0f) : 0.0f;

	CurrentHealth = MaxHealth;
	CurrentArmor = MaxArmor;
	bIsDead = false;
	CachedLastDamage = 0.0f;
	if (!IsRunningDedicatedServer()) UpdateVisuals();
	ForceNetUpdate();
}

FCCB_DamageResult ACCB_ShootingTargetActor::ReceiveDamage(const FCCB_DamagePacket& Packet)
{
	FCCB_DamageResult Result;
	if (!HasAuthority()) return Result;

	if (bIsDead)
	{
		CurrentHealth = MaxHealth;
		CurrentArmor = MaxArmor;
		bIsDead = false;
	}

	const float PrevArmor = CurrentArmor;
	const FGameplayTag HitZone = Packet.ZoneTag.IsValid() ? Packet.ZoneTag : Packet.PayloadTags.First();
	const float Dealt = ApplyHit(Packet.Amount, HitZone, Packet.bHeadshotAny);

	++TotalHitCount;
	MulticastOnTargetHit(Dealt, CurrentHealth, MaxHealth, TotalHitCount, HitZone);
	ForceNetUpdate();

	Result.bApplied = (Dealt > 0.0f);
	Result.ActualDamage = Dealt;
	Result.bKilled = bIsDead;
	Result.bArmorHit = (PrevArmor > 0.0f && ArmorAbsorptionRate > 0.0f);
	Result.bShieldBroken = (PrevArmor > 0.0f && CurrentArmor <= 0.0f);
	Result.bCritical = Packet.bHeadshotAny;
	Result.ResultTags = Packet.PayloadTags;
	return Result;
}

void ACCB_ShootingTargetActor::OnRep_TargetVitals()
{
	if (IsRunningDedicatedServer()) return;

	if (!bIsDead && CurrentHealth >= MaxHealth && TotalHitCount == 0)
	{
		CachedLastDamage = 0.0f;
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DamageNumberTimerHandle);
	}
	UpdateVisuals();
}

float ACCB_ShootingTargetActor::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	if (!HasAuthority()) return 0.0f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (bIsDead)
	{
		CurrentHealth = MaxHealth;
		CurrentArmor = MaxArmor;
		bIsDead = false;
	}
	const float Dealt = ApplyHit(DamageAmount, FGameplayTag::EmptyTag, false);
	++TotalHitCount;
	MulticastOnTargetHit(Dealt, CurrentHealth, MaxHealth, TotalHitCount, FGameplayTag::EmptyTag);
	ForceNetUpdate();
	return Dealt > 0.0f ? Dealt : Actual;
}
