// Copyright Cooker Game. All Rights Reserved.

#include "Subsystems/CCB_BallisticsSubsystem.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_BallisticsSolver.h"
#include "Types/CCB_CollisionChannels.h"
#include "Ports/CCB_PortB_Damage.h"
#include "Ports/CCB_PortResolver.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Modules/CCB_BuiltinModules.h"
#include "DrawDebugHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

void UCCB_BallisticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	BulletPool.SetNum(MaxConcurrentBullets);
	BulletDamageScales.SetNum(MaxConcurrentBullets);
	for (int32 i = 0; i < BulletPool.Num(); ++i)
	{
		BulletPool[i].bIsActive = false;
		BulletDamageScales[i] = 1.0f;
	}
	ActiveBulletCount = 0;
}

void UCCB_BallisticsSubsystem::Deinitialize()
{
	ResetPool();
	Super::Deinitialize();
}

bool UCCB_BallisticsSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UCCB_BallisticsSubsystem::IsTickable() const
{
	return IsInitialized() && ActiveBulletCount > 0;
}

void UCCB_BallisticsSubsystem::DeactivateBullet(FCCB_ActiveBallisticBullet& Bullet)
{
	if (!Bullet.bIsActive) return;
	Bullet.bIsActive = false;
	ActiveBulletCount = FMath::Max(0, ActiveBulletCount - 1);
}

bool UCCB_BallisticsSubsystem::ProcessBulletTrace(FCCB_ActiveBallisticBullet& Bullet, float& InOutDamageScale, const FVector& PrevPos, const FVector& NewPos, UWorld* World)
{
	if (!World) return false;

	FVector CurrentStart = PrevPos;
	FVector CurrentEnd = NewPos;
	const FVector TravelDir = (NewPos - PrevPos).GetSafeNormal();
	const bool bCanDrawDebug = World->GetNetMode() != NM_DedicatedServer;
	const bool bPenetrationEnabled = UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration.bEnablePenetration;

	// 同一子步内穿透后继续推进当帧剩余位移（上限防死循环）
	constexpr int32 MaxSegmentSteps = 8;
	for (int32 SegIter = 0; SegIter < MaxSegmentSteps; ++SegIter)
	{
		FHitResult HitResult;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CCBBallisticTrace), true);
		if (Bullet.ShooterActor.IsValid()) QueryParams.AddIgnoredActor(Bullet.ShooterActor.Get());
		for (const TWeakObjectPtr<AActor>& Ignored : Bullet.IgnoredActors)
		{
			if (Ignored.IsValid()) QueryParams.AddIgnoredActor(Ignored.Get());
		}

		if (!World->LineTraceSingleByChannel(HitResult, CurrentStart, CurrentEnd, CCB_Collision::GetCombatTraceChannel(), QueryParams))
		{
#if ENABLE_DRAW_DEBUG
			if (bCanDrawDebug && UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory)
			{
				DrawDebugLine(World, CurrentStart, CurrentEnd, FColor(255, 45, 45), false, 2.5f, 0, 2.8f);
			}
#endif
			Bullet.Position = CurrentEnd;
			return false;
		}

		if (AActor* HitActor = HitResult.GetActor())
		{
			Bullet.IgnoredActors.AddUnique(HitActor);

			UCCB_RulesetSubsystem* RulesetSub = World->GetSubsystem<UCCB_RulesetSubsystem>();
			const UCCB_CombatRuleSet* ActiveRules = RulesetSub ? RulesetSub->GetActiveRuleset() : nullptr;
			FText RuleFailReason;
			const bool bCanDamage = !ActiveRules || !Bullet.ShooterActor.IsValid() || ActiveRules->CanDamage(Bullet.ShooterActor.Get(), HitActor, RuleFailReason);

			if (World->GetNetMode() != NM_Client && bCanDamage)
			{
				// P1/硬编码清理：爆头骨骼与倍率来自子弹配置（默认 head/2.0x = 旧行为）
				bool bHeadshot = false;
				if (Bullet.Config.HeadshotBoneNames.Num() > 0)
				{
					const FString BoneString = HitResult.BoneName.ToString();
					for (const FName& HeadBone : Bullet.Config.HeadshotBoneNames)
					{
						if (BoneString.Contains(HeadBone.ToString(), ESearchCase::IgnoreCase))
						{
							bHeadshot = true;
							break;
						}
					}
				}
				float FinalDamage = Bullet.Config.BaseDamage
					* FMath::Max(InOutDamageScale, 0.0f)
					* (bHeadshot ? FMath::Max(Bullet.Config.HeadshotDamageMultiplier, 0.0f) : 1.0f);
				if (ActiveRules)
				{
					const FCCB_RulesetCombat& TargetRules = ActiveRules->GetCombatRulesForTarget(HitActor);
					FinalDamage *= TargetRules.DamageScale;
				}

				FCCB_DamagePacket Packet;
				Packet.Amount = FinalDamage;
				Packet.Instigator = Bullet.ShooterActor.Get();
				Packet.RepresentativeHit.Location = HitResult.Location;
				Packet.RepresentativeHit.ImpactPoint = HitResult.ImpactPoint;
				Packet.RepresentativeHit.Normal = HitResult.Normal;
				Packet.RepresentativeHit.ImpactNormal = HitResult.ImpactNormal;
				Packet.RepresentativeHit.BoneName = HitResult.BoneName;
				Packet.RepresentativeHit.Distance = HitResult.Distance;
				Packet.bHeadshotAny = bHeadshot;
				Packet.bRegionMultiplierAlreadyApplied = true;

				bool bDamageApplied = false;
				float ActualDamageDealt = FinalDamage;
				if (ICCB_DamageReceiver* Receiver = FCCB_PortResolver::ResolveDamageReceiver(HitActor))
				{
					const FCCB_DamageResult DmgResult = Receiver->ReceiveDamage(Packet);
					bDamageApplied = DmgResult.bApplied;
					ActualDamageDealt = DmgResult.ActualDamage;
				}
				else
				{
					const FVector HitFromDirection = TravelDir.IsNearlyZero() ? -HitResult.ImpactNormal : TravelDir;
					const float Applied = UGameplayStatics::ApplyPointDamage(
						HitActor, FinalDamage, HitFromDirection, HitResult,
						Bullet.ShooterActor.IsValid() ? Bullet.ShooterActor->GetInstigatorController() : nullptr,
						Bullet.ShooterActor.Get(), nullptr);
					bDamageApplied = (Applied > 0.0f || FinalDamage > 0.0f);
					ActualDamageDealt = Applied > 0.0f ? Applied : FinalDamage;
				}

				if (bDamageApplied)
				{
					if (UCCB_HitReactionComponent* ReactionComponent = HitActor->FindComponentByClass<UCCB_HitReactionComponent>())
					{
						const FVector DirectionToShooter = (CurrentStart - HitResult.ImpactPoint).GetSafeNormal2D();
						ReactionComponent->HandleDirectionalCombatImpact(HitResult, ActualDamageDealt, FinalDamage * 0.5f, DirectionToShooter);
					}
				}
			}
		}

#if ENABLE_DRAW_DEBUG
		if (bCanDrawDebug && UCCB_HitscanTargetingModule::bGlobalDrawDebugTrajectory)
		{
			DrawDebugLine(World, CurrentStart, HitResult.bBlockingHit ? HitResult.ImpactPoint : CurrentEnd,
				FColor(255, 45, 45), false, 2.5f, 0, 2.8f);
			if (HitResult.bBlockingHit)
			{
				DrawDebugSphere(World, HitResult.ImpactPoint, 7.0f, 8, FColor(255, 45, 45), false, 2.5f, 0, 1.5f);
			}
		}
#endif

		AActor* HitActor = HitResult.GetActor();
		const bool bHitStopSurface = (HitResult.Component.IsValid() &&
			(HitResult.Component->GetCollisionObjectType() == ECC_WorldStatic ||
			 HitResult.Component->ComponentHasTag(FName(TEXT("StopBulletPenetration"))))) ||
			(HitActor && HitActor->ActorHasTag(FName(TEXT("StopBulletPenetration"))));

		if (bPenetrationEnabled && Bullet.PenetrationsRemaining > 0 && !bHitStopSurface)
		{
			Bullet.PenetrationsRemaining--;
			const float SpeedReduction = FMath::Clamp(1.0f - Bullet.Config.VelocityLossPerPenetration, 0.0f, 1.0f);
			Bullet.Velocity *= SpeedReduction;
			InOutDamageScale *= SpeedReduction;

			// 速度降至过低（例如 VelocityLossPerPenetration >= 1.0）时立即回收，防止悬停 8 秒
			if (Bullet.Velocity.SizeSquared() < 100.0f || InOutDamageScale <= KINDA_SMALL_NUMBER || TravelDir.IsNearlyZero())
			{
				Bullet.Position = HitResult.ImpactPoint;
				DeactivateBullet(Bullet);
				return true;
			}

			const FVector RemainingVec = CurrentEnd - HitResult.ImpactPoint;
			const float RemainingDist = FVector::DotProduct(RemainingVec, TravelDir) * SpeedReduction;
			CurrentStart = HitResult.ImpactPoint + TravelDir * 2.0f;
			if (RemainingDist <= 2.0f)
			{
				Bullet.Position = CurrentStart;
				return false;
			}
			CurrentEnd = CurrentStart + TravelDir * (RemainingDist - 2.0f);
			continue;
		}

		Bullet.Position = HitResult.ImpactPoint;
		DeactivateBullet(Bullet);
		return true;
	}

	Bullet.Position = CurrentStart;
	return false;
}

void UCCB_BallisticsSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (DeltaTime <= 0.0f || ActiveBulletCount <= 0) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration.bEnableBallisticSimulation) return;

	// 微步长保护: 单步不超过 1/60s，防低帧率穿透
	const float MaxSubstep = 0.0166667f;
	const int32 NumSteps = FMath::Clamp(FMath::CeilToInt32(DeltaTime / MaxSubstep), 1, 8);
	const float SubstepDt = DeltaTime / static_cast<float>(NumSteps);

	UWorld* World = GetWorld();

	for (int32 StepIdx = 0; StepIdx < NumSteps; ++StepIdx)
	{
		for (int32 i = 0; i < BulletPool.Num(); ++i)
		{
			FCCB_ActiveBallisticBullet& Bullet = BulletPool[i];
			if (!Bullet.bIsActive) continue;

			const FVector PrevPos = Bullet.Position;
			UCCB_BallisticsSolver::StepBullet(Bullet.Position, Bullet.Velocity, Bullet.Config, SubstepDt);
			Bullet.AgeSeconds += SubstepDt;

			if (Bullet.AgeSeconds >= Bullet.Config.MaxLifetimeSeconds
				|| Bullet.Position.ContainsNaN()
				|| Bullet.Velocity.ContainsNaN()
				|| Bullet.Velocity.SizeSquared() < 100.0f)
			{
				DeactivateBullet(Bullet);
				continue;
			}

			if (World)
			{
				ProcessBulletTrace(Bullet, BulletDamageScales[i], PrevPos, Bullet.Position, World);
			}
		}
	}
}

TStatId UCCB_BallisticsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCCB_BallisticsSubsystem, STATGROUP_Tickables);
}

int32 UCCB_BallisticsSubsystem::FireBallisticBullet(
	const FVector& Origin,
	const FVector& Direction,
	const FCCB_BallisticBulletConfig& Config,
	int32 ShooterId,
	float ClientPingSeconds,
	AActor* ShooterActor)
{
	const FCCB_BallisticsAndPenetrationFeatureConfig& BalCfg = UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration;
	if (!BalCfg.bEnableBallisticSimulation) return INDEX_NONE;

	// 入口数值合法性防御：阻断 NaN/Inf/零向量/非法初速
	const FVector SafeDir = Direction.GetSafeNormal();
	if (Origin.ContainsNaN() || Direction.ContainsNaN() || SafeDir.IsNearlyZero()
		|| !FMath::IsFinite(Config.MuzzleVelocity) || Config.MuzzleVelocity <= 0.0f
		|| !FMath::IsFinite(Config.MaxLifetimeSeconds) || Config.MaxLifetimeSeconds <= 0.0f
		|| !FMath::IsFinite(ClientPingSeconds))
	{
		return INDEX_NONE;
	}

	const int32 MaxBulletsLimit = FMath::Clamp(BalCfg.MaxConcurrentBallisticBullets, 1, 2048);
	if (BulletPool.Num() < MaxBulletsLimit)
	{
		const int32 OldNum = BulletPool.Num();
		BulletPool.SetNum(MaxBulletsLimit);
		BulletDamageScales.SetNum(MaxBulletsLimit);
		for (int32 i = OldNum; i < MaxBulletsLimit; ++i)
		{
			BulletPool[i].bIsActive = false;
			BulletDamageScales[i] = 1.0f;
		}
	}
	if (ActiveBulletCount >= MaxBulletsLimit) return INDEX_NONE;

	// 1. 在池中寻找可用槽位
	int32 SlotIdx = INDEX_NONE;
	for (int32 Idx = 0; Idx < FMath::Min(BulletPool.Num(), MaxBulletsLimit); ++Idx)
	{
		if (!BulletPool[Idx].bIsActive)
		{
			SlotIdx = Idx;
			break;
		}
	}

	if (SlotIdx == INDEX_NONE) return INDEX_NONE;
	FCCB_ActiveBallisticBullet* Slot = &BulletPool[SlotIdx];

	// 2. 初始化子弹参数（安全自增，永不回绕为 <= 0 / INDEX_NONE）
	if (NextBulletIdCounter <= 0 || NextBulletIdCounter >= TNumericLimits<int32>::Max() - 1) NextBulletIdCounter = 1;
	const float SpeedScale = FMath::Max(BalCfg.GlobalBulletSpeedScale, 0.1f);
	Slot->BulletId = NextBulletIdCounter++;
	Slot->ShooterId = ShooterId;
	Slot->ShooterActor = ShooterActor;
	Slot->IgnoredActors.Reset();
	if (ShooterActor) Slot->IgnoredActors.Add(ShooterActor);
	Slot->Config = Config;
	Slot->Position = Origin;
	Slot->Velocity = SafeDir * (Config.MuzzleVelocity * SpeedScale);
	Slot->AgeSeconds = 0.0f;
	Slot->PenetrationsRemaining = BalCfg.bEnablePenetration ? FMath::Max(Config.MaxPenetrationCount, 0) : 0;
	Slot->bIsActive = true;
	BulletDamageScales[SlotIdx] = 1.0f;
	++ActiveBulletCount;

	// 3. 执行客户端延迟追赶补偿 (微步长模拟、寿命截断与物理碰撞检测)
	const float SafePingSeconds = FMath::Max(ClientPingSeconds, 0.0f);
	UWorld* World = GetWorld();
	if (SafePingSeconds > 0.0f && World)
	{
		const float EffectiveCatchUp = FMath::Min(SafePingSeconds, FMath::Max(Config.ProjectileCatchUpMaxSeconds, 0.0f));
		constexpr float CatchUpSubstep = 0.005f;
		float RemainingTime = EffectiveCatchUp;
		while (RemainingTime > KINDA_SMALL_NUMBER && Slot->bIsActive)
		{
			const float StepDt = FMath::Min(RemainingTime, CatchUpSubstep);
			const FVector StepPrevPos = Slot->Position;
			UCCB_BallisticsSolver::StepBullet(Slot->Position, Slot->Velocity, Config, StepDt);
			Slot->AgeSeconds += StepDt;
			RemainingTime -= StepDt;

			if (Slot->AgeSeconds >= Config.MaxLifetimeSeconds)
			{
				DeactivateBullet(*Slot);
				break;
			}

			if (ProcessBulletTrace(*Slot, BulletDamageScales[SlotIdx], StepPrevPos, Slot->Position, World))
			{
				break;
			}
		}
	}
	else if (SafePingSeconds > 0.0f)
	{
		UCCB_BallisticsSolver::SimulateCatchUp(
			Slot->Position,
			Slot->Velocity,
			Slot->AgeSeconds,
			Config,
			SafePingSeconds);
		if (Slot->AgeSeconds >= Config.MaxLifetimeSeconds)
		{
			DeactivateBullet(*Slot);
		}
	}

	return Slot->BulletId;
}

int32 UCCB_BallisticsSubsystem::GetActiveBulletCount() const
{
	return ActiveBulletCount;
}

void UCCB_BallisticsSubsystem::ResetPool()
{
	for (int32 i = 0; i < BulletPool.Num(); ++i)
	{
		BulletPool[i].bIsActive = false;
		if (BulletDamageScales.IsValidIndex(i)) BulletDamageScales[i] = 1.0f;
	}
	ActiveBulletCount = 0;
}

bool UCCB_BallisticsSubsystem::GetBulletSnapshot(int32 BulletId, FCCB_ActiveBallisticBullet& OutBullet) const
{
	for (const FCCB_ActiveBallisticBullet& Bullet : BulletPool)
	{
		if (Bullet.bIsActive && Bullet.BulletId == BulletId)
		{
			OutBullet = Bullet;
			return true;
		}
	}
	return false;
}
