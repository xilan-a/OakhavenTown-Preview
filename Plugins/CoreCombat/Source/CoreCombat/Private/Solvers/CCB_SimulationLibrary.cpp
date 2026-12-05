// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_SimulationLibrary.h"
#include "CoreCombat.h"
#include "Curves/CurveVector.h"
#include "Solvers/CCB_SpreadModel.h"
#include "Math/RandomStream.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Modules/CCB_BuiltinModules.h"

FCCB_TTKResult UCCB_SimulationLibrary::CalculateTTK(
	const FCCB_TTKWeaponStats& Weapon,
	const FCCB_TTKTargetScenario& Scenario)
{
	FCCB_TTKResult Result;
	Result.WeaponName = Weapon.WeaponName;

	const float SafeBaseDmg = FMath::Max(Weapon.BaseDamage, 0.0f);
	const int32 SafePellets = FMath::Max(Weapon.PelletsPerShot, 1);
	const float SafeRPM = FMath::Max(Weapon.RoundsPerMinute, 1.0f);
	const float SafeMag = FMath::Max(Weapon.MagazineCapacity, 1);
	const float SafeReload = FMath::Max(Weapon.ReloadTimeSeconds, 0.0f);

	const float HeadRatio = FMath::Clamp(Scenario.HeadshotRatio, 0.0f, 1.0f);
	const float AccRatio = FMath::Clamp(Scenario.AccuracyRatio, 0.01f, 1.0f);
	const float ArmorMitigation = (Scenario.TargetArmor >= 0.0f) ? (100.0f / (100.0f + Scenario.TargetArmor)) : 1.0f;
	const float HeadshotMult = FMath::Max(Weapon.HeadshotMultiplier, 1.0f);

	// Weighted damage per shot considering headshot probability and armor
	const float DamagePerHit = SafeBaseDmg * SafePellets * ((1.0f - HeadRatio) + (HeadRatio * HeadshotMult)) * ArmorMitigation * AccRatio;
	Result.RawDPS = (SafeBaseDmg * SafePellets) * (SafeRPM / 60.0f);

	if (DamagePerHit <= 0.001f || Scenario.TargetHealth <= 0.0f)
	{
		Result.ShotsToKill = (Scenario.TargetHealth <= 0.0f) ? 0 : -1;
		Result.TimeToKillSeconds = 0.0f;
		Result.EffectiveDPS = 0.0f;
		Result.bRequiresReload = false;
		return Result;
	}

	const int32 ShotsNeeded = FMath::CeilToInt32(Scenario.TargetHealth / DamagePerHit);
	Result.ShotsToKill = ShotsNeeded;

	const float ShotInterval = 60.0f / SafeRPM;

	if (ShotsNeeded <= SafeMag)
	{
		// First shot fires at t=0, so (N - 1) intervals
		Result.TimeToKillSeconds = (ShotsNeeded > 1) ? (float(ShotsNeeded - 1) * ShotInterval) : 0.0f;
		Result.bRequiresReload = false;
	}
	else
	{
		const int32 ReloadCount = (ShotsNeeded - 1) / SafeMag;
		Result.TimeToKillSeconds = float(ShotsNeeded - 1) * ShotInterval + float(ReloadCount) * SafeReload;
		Result.bRequiresReload = true;
	}

	Result.EffectiveDPS = (Result.TimeToKillSeconds > 0.0f) ? (Scenario.TargetHealth / Result.TimeToKillSeconds) : Result.RawDPS;
	return Result;
}

FString UCCB_SimulationLibrary::ExportTTKReportToCSV(const TArray<FCCB_TTKResult>& Results)
{
	FString CSV = TEXT("WeaponName,ShotsToKill,TimeToKillSeconds,RawDPS,EffectiveDPS,RequiresReload\r\n");
	for (const FCCB_TTKResult& Res : Results)
	{
		CSV += FString::Printf(TEXT("%s,%d,%.3f,%.1f,%.1f,%s\r\n"),
			*Res.WeaponName.ToString(),
			Res.ShotsToKill,
			Res.TimeToKillSeconds,
			Res.RawDPS,
			Res.EffectiveDPS,
			Res.bRequiresReload ? TEXT("TRUE") : TEXT("FALSE"));
	}
	return CSV;
}

TArray<FCCB_TTKWeaponStats> UCCB_SimulationLibrary::GetDefaultWeaponsStats()
{
	TArray<FCCB_TTKWeaponStats> List;

	// 1. LightPistol
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("LightPistol");
		W.BaseDamage = 18.0f;
		W.RoundsPerMinute = 450.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 1.75f;
		W.MagazineCapacity = 15;
		W.ReloadTimeSeconds = 1.2f;
		List.Add(W);
	}

	// 2. Pistol
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("Pistol");
		W.BaseDamage = 25.0f;
		W.RoundsPerMinute = 360.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 2.0f;
		W.MagazineCapacity = 12;
		W.ReloadTimeSeconds = 1.4f;
		List.Add(W);
	}

	// 3. SubmachineGun
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("SubmachineGun");
		W.BaseDamage = 20.0f;
		W.RoundsPerMinute = 750.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 1.5f;
		W.MagazineCapacity = 30;
		W.ReloadTimeSeconds = 1.8f;
		List.Add(W);
	}

	// 4. AssaultRifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("AssaultRifle");
		W.BaseDamage = 30.0f;
		W.RoundsPerMinute = 600.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 2.0f;
		W.MagazineCapacity = 30;
		W.ReloadTimeSeconds = 2.2f;
		List.Add(W);
	}

	// 5. Shotgun
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("Shotgun");
		W.BaseDamage = 12.0f;
		W.RoundsPerMinute = 80.0f;
		W.PelletsPerShot = 8;
		W.HeadshotMultiplier = 1.5f;
		W.MagazineCapacity = 6;
		W.ReloadTimeSeconds = 3.0f;
		List.Add(W);
	}

	// 6. SniperRifle
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("SniperRifle");
		W.BaseDamage = 110.0f;
		W.RoundsPerMinute = 45.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 2.5f;
		W.MagazineCapacity = 5;
		W.ReloadTimeSeconds = 3.2f;
		List.Add(W);
	}

	// 7. HeavyMachineGun
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("HeavyMachineGun");
		W.BaseDamage = 35.0f;
		W.RoundsPerMinute = 550.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 1.8f;
		W.MagazineCapacity = 100;
		W.ReloadTimeSeconds = 4.5f;
		List.Add(W);
	}

	// 8. RocketLauncher
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("RocketLauncher");
		W.BaseDamage = 150.0f;
		W.RoundsPerMinute = 30.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 1.0f;
		W.MagazineCapacity = 1;
		W.ReloadTimeSeconds = 2.8f;
		List.Add(W);
	}

	// 9. Melee (FryingPan / Knife)
	{
		FCCB_TTKWeaponStats W;
		W.WeaponName = TEXT("MeleeWeapon");
		W.BaseDamage = 45.0f;
		W.RoundsPerMinute = 100.0f;
		W.PelletsPerShot = 1;
		W.HeadshotMultiplier = 1.2f;
		W.MagazineCapacity = 999;
		W.ReloadTimeSeconds = 0.0f;
		List.Add(W);
	}

	return List;
}

FCCB_SimTTKResult UCCB_SimulationLibrary::Sim_TTK(
	const FCCB_TTKWeaponStats& Weapon,
	const FCCB_TargetScenario& Scenario,
	float DistanceMeters,
	float AdsTimeSeconds,
	float SprintToFireSeconds,
	float EquipTimeSeconds,
	int32 MonteCarloIterations,
	int32 RandomSeed)
{
	FCCB_SimTTKResult Result;
	if (Weapon.BaseDamage <= 0.0f || Weapon.RoundsPerMinute <= 0.0f) return Result;
	if (Scenario.Health <= 0.0f) return Result;

	const float LimbMultiplier = 0.75f;
	const float BaseHeadshotMult = FMath::Max(1.0f, Weapon.HeadshotMultiplier);
	const int32 SafePellets = FMath::Max(Weapon.PelletsPerShot, 1);

	// 1. 理论单发期望伤害（加权部位分布 + 弹丸数 + 与 FCCB_DamageCalculator 对齐的护甲减伤公式）
	const float TorsoWeight = FMath::Max(0.0f, Scenario.TorsoRatio);
	const float HeadScale = (Scenario.HeadRadiusCm > 0.0f) ? FMath::Clamp(Scenario.HeadRadiusCm / 12.0f, 0.25f, 3.0f) : 1.0f;
	const float HeadWeight = FMath::Max(0.0f, Scenario.HeadRatio) * HeadScale;
	const float LimbWeight = FMath::Max(0.0f, Scenario.LimbsRatio);
	const float TotalWeight = TorsoWeight + HeadWeight + LimbWeight;
	const float SafeTotalWeight = (TotalWeight > 0.0f) ? TotalWeight : 1.0f;

	const float WeightedDamagePerPellet = (Weapon.BaseDamage * TorsoWeight * 1.0f +
		Weapon.BaseDamage * HeadWeight * BaseHeadshotMult +
		Weapon.BaseDamage * LimbWeight * LimbMultiplier) / SafeTotalWeight;

	// 与 CalculateTTK / FCCB_DamageCalculator 一致的非线性护甲减伤模型: 100 / (100 + Armor)
	const float ArmorMitigation = (Scenario.Armor > 0.0f) ? (100.0f / (100.0f + Scenario.Armor)) : 1.0f;
	const float EffectiveDamagePerShot = FMath::Max(0.001f, WeightedDamagePerPellet * static_cast<float>(SafePellets) * ArmorMitigation);

	// 2. 理论致死所需发数
	const int32 ShotsNeeded = FMath::Max(1, FMath::CeilToInt(Scenario.Health / EffectiveDamagePerShot));
	Result.ShotsToKill = ShotsNeeded;

	// 3. 计算理论发射时间序列
	TArray<float> Timeline = Sim_ShotTimeline(Weapon.RoundsPerMinute, ShotsNeeded, ECCB_FireModeType::Auto);
	float PureFiringTime = 0.0f;
	if (Timeline.Num() > 1) PureFiringTime = Timeline.Last() - Timeline[0];

	// 换弹延迟
	int32 ReloadCount = 0;
	if (Weapon.MagazineCapacity > 0 && ShotsNeeded > Weapon.MagazineCapacity)
	{
		ReloadCount = (ShotsNeeded - 1) / Weapon.MagazineCapacity;
		Result.bRequiresReload = true;
	}
	const float ReloadDelayTotal = ReloadCount * FMath::Max(0.0f, Weapon.ReloadTimeSeconds);

	Result.TheoreticalTTK = PureFiringTime + ReloadDelayTotal;
	Result.PreAttackTTK = Result.TheoreticalTTK + FMath::Max(0.0f, AdsTimeSeconds) +
		FMath::Max(0.0f, SprintToFireSeconds) + FMath::Max(0.0f, EquipTimeSeconds);

	// 4. 蒙特卡洛抽样（调用真实 FCCB_SpreadModel 求解散布，计入多弹丸、移动惩罚与精准换弹时机）
	const int32 Iterations = FMath::Clamp(MonteCarloIterations, 10, 5000);
	FRandomStream Rng(RandomSeed);

	FCCB_SpreadModelConfiguration SpreadCfg;
	SpreadCfg.BaseHipSpreadDegrees = 2.0f;
	SpreadCfg.BaseAimedSpreadDegrees = 0.8f;
	SpreadCfg.MovementMultiplier = Scenario.bIsMoving
		? FMath::Clamp(1.0f + FMath::Max(Scenario.MovementSpeed, 0.0f) / 600.0f, 1.0f, 3.0f)
		: 1.0f;

	FCCB_SpreadState SpreadState;
	SpreadState.AimProgress = 0.65f;
	SpreadState.bIsMoving = Scenario.bIsMoving;

	const float EstimatedSpreadRadiusCm = Sim_SpreadCone(SpreadCfg, SpreadState, FMath::Max(DistanceMeters, 0.0f));
	const float EffectiveWidthCm = Scenario.bIsAI ? Scenario.TargetWidthCm * 1.05f : Scenario.TargetWidthCm;
	const float HitProbability = Sim_HitProbability(EstimatedSpreadRadiusCm, EffectiveWidthCm, Scenario.TargetHeightCm);

	TArray<float> SimulatedTTKs;
	SimulatedTTKs.Reserve(Iterations);

	for (int32 Iter = 0; Iter < Iterations; ++Iter)
	{
		float RemainingHealth = Scenario.Health;
		int32 CurrentShotsFired = 0;
		int32 CurrentReloads = 0;

		while (RemainingHealth > 0.0f && CurrentShotsFired < 200)
		{
			CurrentShotsFired++;

			// 逐弹丸抽样是否命中及部位倍率
			for (int32 Pellet = 0; Pellet < SafePellets && RemainingHealth > 0.0f; ++Pellet)
			{
				if (Rng.FRand() <= HitProbability)
				{
					const float Roll = Rng.FRand();
					float HitDmg = Weapon.BaseDamage;
					if (Roll < (HeadWeight / SafeTotalWeight))
					{
						HitDmg *= BaseHeadshotMult;
					}
					else if (Roll > 1.0f - (LimbWeight / SafeTotalWeight))
					{
						HitDmg *= LimbMultiplier;
					}

					HitDmg *= ArmorMitigation;
					RemainingHealth -= HitDmg;
				}
			}

			// 仅当目标尚未被本发击杀且弹匣耗尽时才计入一次换弹耗时 (消除幽灵换弹)
			if (RemainingHealth > 0.0f && Weapon.MagazineCapacity > 0 && (CurrentShotsFired % Weapon.MagazineCapacity == 0))
			{
				CurrentReloads++;
			}
		}

		TArray<float> IterTimeline = Sim_ShotTimeline(Weapon.RoundsPerMinute, CurrentShotsFired, ECCB_FireModeType::Auto);
		float IterTime = (IterTimeline.Num() > 1) ? (IterTimeline.Last() - IterTimeline[0]) : 0.0f;
		IterTime += CurrentReloads * FMath::Max(0.0f, Weapon.ReloadTimeSeconds);
		SimulatedTTKs.Add(IterTime);
	}

	SimulatedTTKs.Sort();
	const int32 MedianIndex = FMath::Clamp(FMath::RoundToInt(Iterations * 0.5f), 0, Iterations - 1);
	const int32 P90Index = FMath::Clamp(FMath::RoundToInt(Iterations * 0.9f), 0, Iterations - 1);

	Result.ExpectedTTK_Median = SimulatedTTKs[MedianIndex];
	Result.ExpectedTTK_P90 = SimulatedTTKs[P90Index];

	// 5. DPS
	Result.RawDPS = (Weapon.RoundsPerMinute / 60.0f) * EffectiveDamagePerShot;
	Result.EffectiveDPS = (Result.TheoreticalTTK > 0.001f) ? (Scenario.Health / Result.TheoreticalTTK) : Result.RawDPS;

	return Result;
}

TArray<float> UCCB_SimulationLibrary::Sim_ShotTimeline(
	float RoundsPerMinute,
	int32 ShotCount,
	ECCB_FireModeType Mode,
	int32 BurstCount,
	float BurstInterval,
	float SpinUpTime,
	float ChargeHoldTime)
{
	TArray<float> Timeline;
	if (ShotCount <= 0) return Timeline;

	Timeline.Reserve(ShotCount);
	const float BaseCycle = (RoundsPerMinute > 0.0f) ? (60.0f / RoundsPerMinute) : 0.1f;
	const float StartTime = FMath::Max(0.0f, SpinUpTime) + FMath::Max(0.0f, ChargeHoldTime);

	float CurrentTime = StartTime;
	int32 ShotsInBurst = 0;

	for (int32 i = 0; i < ShotCount; ++i)
	{
		Timeline.Add(CurrentTime);
		if (i == ShotCount - 1) break;

		if (Mode == ECCB_FireModeType::Burst)
		{
			ShotsInBurst++;
			if (ShotsInBurst >= BurstCount)
			{
				CurrentTime += BaseCycle;
				ShotsInBurst = 0;
			}
			else
			{
				CurrentTime += FMath::Max(0.001f, BurstInterval);
			}
		}
		else if (Mode == ECCB_FireModeType::Charge)
		{
			CurrentTime += BaseCycle + FMath::Max(0.0f, ChargeHoldTime);
		}
		else
		{
			CurrentTime += BaseCycle;
		}
	}

	return Timeline;
}

TArray<FVector2D> UCCB_SimulationLibrary::Sim_RecoilPattern(
	const FCCB_RecoilModelConfiguration& RecoilConfig,
	int32 ShotCount,
	int32 RandomSeed,
	float UserCompensationPitch)
{
	TArray<FVector2D> Pattern;
	if (ShotCount <= 0) return Pattern;

	Pattern.Reserve(ShotCount);
	FVector2D Accumulated(0.0f, 0.0f);

	for (int32 ShotIndex = 0; ShotIndex < ShotCount; ++ShotIndex)
	{
		FCCB_RecoilState DummyState;
		float DeltaPitch = 0.0f;
		float DeltaYaw = 0.0f;
		// CCB_ComputeRecoilStep already handles RecoilPatternCurve, FirstShotScale, and bounded jitter (DATA-13)
		CCB_ComputeRecoilStep(ShotIndex, static_cast<uint32>(RandomSeed) + static_cast<uint32>(ShotIndex) * 17u,
			RecoilConfig, DummyState, DeltaPitch, DeltaYaw);

		// 压枪补偿扣除并统一输出约定 (X=Yaw, Y=Pitch)
		const float EffectivePitch = FMath::Max(0.0f, DeltaPitch - UserCompensationPitch);
		Accumulated.X += DeltaYaw;
		Accumulated.Y += EffectivePitch;

		Pattern.Add(Accumulated);
	}

	return Pattern;
}

float UCCB_SimulationLibrary::Sim_SpreadCone(
	const FCCB_SpreadModelConfiguration& SpreadConfig,
	const FCCB_SpreadState& SpreadState,
	float DistanceMeters)
{
	if (DistanceMeters <= 0.0f) return 0.0f;

	const float EffectiveHalfAngleDeg = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(SpreadConfig, SpreadState);
	const float DistCm = DistanceMeters * 100.0f;
	const float HalfAngleRad = FMath::DegreesToRadians(EffectiveHalfAngleDeg);
	return FMath::Max(0.0f, DistCm * FMath::Tan(HalfAngleRad));
}

float UCCB_SimulationLibrary::Sim_HitProbability(
	float SpreadRadiusCm,
	float TargetWidthCm,
	float TargetHeightCm)
{
	if (TargetWidthCm <= 0.0f || TargetHeightCm <= 0.0f) return 0.0f;
	if (SpreadRadiusCm <= 1.0f) return 1.0f;

	// 目标在截面上的等效投影圆半径
	const float TargetArea = TargetWidthCm * TargetHeightCm;
	const float EquivalentTargetRadius = FMath::Sqrt(TargetArea / UE_PI);

	if (SpreadRadiusCm <= EquivalentTargetRadius) return 1.0f;

	// 基于圆锥投影与面积比的高斯偏心近似
	const float SpreadArea = UE_PI * SpreadRadiusCm * SpreadRadiusCm;
	const float AreaRatio = (SpreadArea > 0.0f) ? (TargetArea / SpreadArea) : 1.0f;

	// 散布落点偏向中心，乘 1.25 中心加权系数
	return FMath::Clamp(AreaRatio * 1.25f, 0.0f, 1.0f);
}

void UCCB_SimulationLibrary::ResolveCharacterAimParameters(
	AActor* OwnerActor,
	UCameraComponent* Camera,
	FVector& OutOrigin,
	FVector& OutDirection)
{
	OutOrigin = FVector::ZeroVector;
	OutDirection = FVector::ForwardVector;
	if (!OwnerActor) return;

	ACharacter* Character = Cast<ACharacter>(OwnerActor);
	USceneComponent* WeaponMeshComp = nullptr;

	// 1. 优先查找角色身上装备的武器网格体组件 (EquippedWeaponMesh / EquippedStaticWeapon)
	if (Character)
	{
		TInlineComponentArray<USceneComponent*> Components(Character);
		for (USceneComponent* Comp : Components)
		{
			if (!Comp || !Comp->IsVisible()) continue;
			const FString CompName = Comp->GetName();
			if (CompName.Contains(TEXT("EquippedWeaponMesh")) || CompName.Contains(TEXT("EquippedStaticWeapon")))
			{
				if (const USkeletalMeshComponent* SkelComp = Cast<USkeletalMeshComponent>(Comp))
				{
					if (SkelComp->GetSkeletalMeshAsset())
					{
						WeaponMeshComp = Comp;
						break;
					}
				}
				else if (const UStaticMeshComponent* StaticComp = Cast<UStaticMeshComponent>(Comp))
				{
					if (StaticComp->GetStaticMesh())
					{
						WeaponMeshComp = Comp;
						break;
					}
				}
			}
		}

		// 优先检查带 CookerVisualMesh 标签的可见表现网格体（支持双骨骼 retarget 架构）的附着武器
		if (!WeaponMeshComp)
		{
			for (USceneComponent* Comp : Components)
			{
				USkeletalMeshComponent* VisualSkel = Cast<USkeletalMeshComponent>(Comp);
				if (!IsValid(VisualSkel) || !VisualSkel->ComponentHasTag(TEXT("CookerVisualMesh"))) continue;
				for (USceneComponent* Child : VisualSkel->GetAttachChildren())
				{
					if (Child && Child->IsVisible() && Child->IsA<UMeshComponent>())
					{
						WeaponMeshComp = Child;
						break;
					}
				}
				if (WeaponMeshComp) break;
			}
		}

		// 若未按命名找到，检查附加在 hand_rSocket 上的可见 Mesh 组件
		if (!WeaponMeshComp && Character->GetMesh())
		{
			for (USceneComponent* Child : Character->GetMesh()->GetAttachChildren())
			{
				if (Child && Child->IsVisible() && Child->IsA<UMeshComponent>())
				{
					WeaponMeshComp = Child;
					break;
				}
			}
		}
	}

	// 2. 检测武器上的枪口 Socket (Muzzle, Muzzle_01, b_gun_muzzle 等)
	static const FName MuzzleSocketNames[] = {
		FName("Muzzle"),
		FName("Muzzle_01"),
		FName("b_gun_muzzle"),
		FName("muzzle"),
		FName("Gun_Muzzle"),
		FName("WeaponSocket")
	};

	bool bFoundMuzzle = false;
	if (WeaponMeshComp)
	{
		for (const FName& SocketName : MuzzleSocketNames)
		{
			if (WeaponMeshComp->DoesSocketExist(SocketName))
			{
				OutOrigin = WeaponMeshComp->GetSocketLocation(SocketName);
				bFoundMuzzle = true;
				break;
			}
		}

		if (!bFoundMuzzle)
		{
			// 若武器 Mesh 未配 Socket，沿武器自身朝向向前延伸 50cm 作为枪口发射点
			OutOrigin = WeaponMeshComp->GetComponentLocation() + WeaponMeshComp->GetForwardVector() * 50.0f;
			bFoundMuzzle = true;
		}
	}

	// 3. 若无武器模型，尝试使用角色右手骨骼位置向身体前方延伸，绝不取头部眼部
	if (!bFoundMuzzle)
	{
		if (Character && Character->GetMesh())
		{
			if (Character->GetMesh()->DoesSocketExist(FName("hand_rSocket")))
			{
				OutOrigin = Character->GetMesh()->GetSocketLocation(FName("hand_rSocket")) + Character->GetActorForwardVector() * 25.0f;
				bFoundMuzzle = true;
			}
			else if (Character->GetMesh()->DoesSocketExist(FName("hand_r")))
			{
				OutOrigin = Character->GetMesh()->GetSocketLocation(FName("hand_r")) + Character->GetActorForwardVector() * 25.0f;
				bFoundMuzzle = true;
			}
		}
	}

	// 4. 安全保底：胸口位置前推 40cm (高度 Z 约 115cm)
	if (!bFoundMuzzle)
	{
		OutOrigin = OwnerActor->GetActorLocation() + FVector(0.0f, 0.0f, 25.0f) + OwnerActor->GetActorForwardVector() * 40.0f;
	}

	// 4b. 防止异常网格导致发射原点超出服务端 160cm 校验容差
	FVector EyesLoc = FVector::ZeroVector;
	FRotator EyesRot = FRotator::ZeroRotator;
	OwnerActor->GetActorEyesViewPoint(EyesLoc, EyesRot);
	if (FVector::DistSquared(OutOrigin, EyesLoc) > FMath::Square(130.0f))
	{
		OutOrigin = EyesLoc;
	}

	// 5. 第三人称准星汇聚计算 (Crosshair Convergence LineTrace；兼容 UCameraComponent 与 GameplayCamera/Controller ViewPoint)
	FVector CamLoc = FVector::ZeroVector;
	FVector CamFwd = FVector::ZeroVector;
	bool bHasCameraView = false;
	if (Camera)
	{
		CamLoc = Camera->GetComponentLocation();
		CamFwd = Camera->GetForwardVector();
		bHasCameraView = true;
	}
	else if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		if (const AController* OwnerCtrl = OwnerPawn->GetController())
		{
			FRotator CamRot = FRotator::ZeroRotator;
			OwnerCtrl->GetPlayerViewPoint(CamLoc, CamRot);
			CamFwd = CamRot.Vector();
			bHasCameraView = true;
		}
	}

	if (!bHasCameraView)
	{
		OutDirection = EyesRot.Vector();
		return;
	}

	UWorld* World = OwnerActor->GetWorld();
	if (!World)
	{
		OutDirection = CamFwd;
		return;
	}

	const float MaxTraceDistance = 20000.0f; // 200米准星探测射程
	const FVector CamEnd = CamLoc + CamFwd * MaxTraceDistance;

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CCB_AimConvergenceTrace), true, OwnerActor);
	TraceParams.AddIgnoredActor(OwnerActor);
	TArray<AActor*> AttachedActors;
	OwnerActor->GetAttachedActors(AttachedActors);
	TraceParams.AddIgnoredActors(AttachedActors);

	FHitResult CamHit;
	const bool bHit = World->LineTraceSingleByChannel(
		CamHit,
		CamLoc,
		CamEnd,
		ECC_Visibility,
		TraceParams
	);

	FVector TargetPoint = bHit ? CamHit.ImpactPoint : CamEnd;

	// 视差防穿帮保护：如果准星命中的障碍物在枪口之后或距离枪口过近，则直接沿摄像机朝向外推目标点
	FVector ToTarget = TargetPoint - OutOrigin;
	if (FVector::DotProduct(CamFwd, ToTarget) <= 0.0f || ToTarget.SizeSquared() < 400.0f)
	{
		TargetPoint = CamLoc + CamFwd * MaxTraceDistance;
		ToTarget = TargetPoint - OutOrigin;
	}

	OutDirection = ToTarget.GetSafeNormal();

	CCB_FIRE_LOG(LogCoreCombat, TEXT("[CCB_AIM_LOG] Origin=%s, Dir=%s, bHit=%d, TargetPoint=%s, CamLoc=%s"),
		*OutOrigin.ToString(), *OutDirection.ToString(), bHit, *TargetPoint.ToString(), *CamLoc.ToString());
}
