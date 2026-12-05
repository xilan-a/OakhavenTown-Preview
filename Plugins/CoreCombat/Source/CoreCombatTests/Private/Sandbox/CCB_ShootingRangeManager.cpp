// Copyright Cooker Game. All Rights Reserved.

#include "Sandbox/CCB_ShootingRangeManager.h"
#include "Actors/CCB_CombatDummy.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/SceneComponent.h"
#include "Data/CCB_CombatRuleSet.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "Types/CCB_Tags.h"

// -----------------------------------------------------------------------------------------
// FCCB_RangeStatsTracker (纯逻辑实现)
// -----------------------------------------------------------------------------------------

void FCCB_RangeStatsTracker::RecordShotFired()
{
	CachedStats.TotalShotsFired++;
	CachedStats.HitRate = CachedStats.TotalShotsFired > 0
		? static_cast<float>(CachedStats.TotalHits) / static_cast<float>(CachedStats.TotalShotsFired)
		: 0.0f;
}

void FCCB_RangeStatsTracker::RecordHit(float Damage, const FGameplayTag& Zone, bool bHeadshot, bool bFatal, float Timestamp)
{
	const float SafeDamage = (FMath::IsFinite(Damage) && Damage > 0.0f) ? Damage : 0.0f;
	const float SafeTime = FMath::IsFinite(Timestamp) ? Timestamp : 0.0f;

	CachedStats.TotalHits++;
	if (bHeadshot) CachedStats.HeadshotHits++;
	CachedStats.TotalDamageDealt += SafeDamage;

	int32& ZoneCount = CachedStats.ZoneHits.FindOrAdd(Zone);
	ZoneCount++;

	if (CachedStats.FirstHitTime < 0.0f)
	{
		CachedStats.FirstHitTime = SafeTime;
	}

	if (bFatal && !CachedStats.bTargetKilled)
	{
		CachedStats.bTargetKilled = true;
		CachedStats.KillTime = SafeTime;
		CachedStats.StopwatchTTK = FMath::Max(0.0f, CachedStats.KillTime - CachedStats.FirstHitTime);
	}

	CachedStats.HitRate = CachedStats.TotalShotsFired > 0
		? static_cast<float>(CachedStats.TotalHits) / static_cast<float>(CachedStats.TotalShotsFired)
		: 1.0f;
	CachedStats.HeadshotRate = CachedStats.TotalHits > 0
		? static_cast<float>(CachedStats.HeadshotHits) / static_cast<float>(CachedStats.TotalHits)
		: 0.0f;

	// 避免首枪命中或一击必杀时 (Elapsed == 0) 除以 0.001 导致 1000x 虚高 DPS
	const float ElapsedTime = SafeTime - CachedStats.FirstHitTime;
	CachedStats.DPS = (ElapsedTime > KINDA_SMALL_NUMBER)
		? (CachedStats.TotalDamageDealt / ElapsedTime)
		: CachedStats.TotalDamageDealt;
}

void FCCB_RangeStatsTracker::Reset()
{
	CachedStats = FCCB_RangeSessionStats();
}

FCCB_RangeSessionStats FCCB_RangeStatsTracker::GetStats(float CurrentTimestamp) const
{
	FCCB_RangeSessionStats Result = CachedStats;
	if (Result.FirstHitTime >= 0.0f && !Result.bTargetKilled)
	{
		const float Elapsed = CurrentTimestamp - Result.FirstHitTime;
		Result.DPS = (Elapsed > KINDA_SMALL_NUMBER)
			? (Result.TotalDamageDealt / Elapsed)
			: Result.TotalDamageDealt;
	}
	return Result;
}

// -----------------------------------------------------------------------------------------
// ACCB_ShootingRangeManager
// -----------------------------------------------------------------------------------------

ACCB_ShootingRangeManager::ACCB_ShootingRangeManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	USceneComponent* SceneComp = CreateDefaultSubobject<USceneComponent>(TEXT("DefaultSceneRoot"));
	RootComponent = SceneComp;
}

void ACCB_ShootingRangeManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ACCB_ShootingRangeManager, CurrentWeaponId);
	DOREPLIFETIME(ACCB_ShootingRangeManager, CurrentArchetypeTag);
	DOREPLIFETIME(ACCB_ShootingRangeManager, CurrentAttachmentTags);
	DOREPLIFETIME(ACCB_ShootingRangeManager, CurrentAmmoTag);
	DOREPLIFETIME(ACCB_ShootingRangeManager, CurrentFireMode);
	DOREPLIFETIME(ACCB_ShootingRangeManager, bPvPRuleset);
	DOREPLIFETIME(ACCB_ShootingRangeManager, bNetworkSimulationEnabled);
	DOREPLIFETIME(ACCB_ShootingRangeManager, NetworkLatencyMs);
	DOREPLIFETIME(ACCB_ShootingRangeManager, NetworkPacketLossPct);
}

void ACCB_ShootingRangeManager::BeginPlay()
{
	Super::BeginPlay();
	bAlwaysRelevant = true;
	ResetStats();

	// 自动查找关卡内的所有 ACCB_ShootingTargetActor 与 ACCB_CombatDummy 并注册回调
	if (UWorld* World = GetWorld())
	{
		TArray<AActor*> FoundActors;
		UGameplayStatics::GetAllActorsOfClass(World, ACCB_ShootingTargetActor::StaticClass(), FoundActors);
		for (AActor* Actor : FoundActors)
		{
			if (ACCB_ShootingTargetActor* Target = Cast<ACCB_ShootingTargetActor>(Actor))
			{
				RegisterTarget(Target);
			}
		}

		TArray<AActor*> FoundDummies;
		UGameplayStatics::GetAllActorsOfClass(World, ACCB_CombatDummy::StaticClass(), FoundDummies);
		for (AActor* Actor : FoundDummies)
		{
			if (ACCB_CombatDummy* Dummy = Cast<ACCB_CombatDummy>(Actor))
			{
				RegisterDummy(Dummy);
			}
		}
	}
}

void ACCB_ShootingRangeManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (ACCB_ShootingTargetActor* Target : RegisteredTargets)
	{
		if (IsValid(Target)) Target->OnTargetHit.RemoveDynamic(this, &ACCB_ShootingRangeManager::HandleTargetHit);
	}
	RegisteredTargets.Empty();

	for (ACCB_CombatDummy* Dummy : RegisteredDummies)
	{
		if (IsValid(Dummy)) Dummy->OnDummyHit.RemoveDynamic(this, &ACCB_ShootingRangeManager::HandleDummyHit);
	}
	RegisteredDummies.Empty();

	if (bAppliedNetSimCVars)
	{
		ApplyNetworkSimulationCVars(false, 0.0f, 0.0f);
	}

	Super::EndPlay(EndPlayReason);
}

void ACCB_ShootingRangeManager::RegisterTarget(ACCB_ShootingTargetActor* Target)
{
	if (!Target) return;

	RegisteredTargets.AddUnique(Target);
	Target->OnTargetHit.AddUniqueDynamic(this, &ACCB_ShootingRangeManager::HandleTargetHit);
}

void ACCB_ShootingRangeManager::RegisterDummy(ACCB_CombatDummy* Dummy)
{
	if (!Dummy) return;

	RegisteredDummies.AddUnique(Dummy);
	Dummy->OnDummyHit.AddUniqueDynamic(this, &ACCB_ShootingRangeManager::HandleDummyHit);
}

void ACCB_ShootingRangeManager::ResetRange()
{
	if (!HasAuthority()) return;

	ResetStats();
	for (ACCB_ShootingTargetActor* Target : RegisteredTargets)
	{
		if (IsValid(Target)) Target->ResetTarget();
	}
	for (ACCB_CombatDummy* Dummy : RegisteredDummies)
	{
		if (IsValid(Dummy)) Dummy->ResetCombatTestDummy();
	}
}

void ACCB_ShootingRangeManager::ResetStats()
{
	StatsTracker.Reset();
	OnStatsUpdated.Broadcast(StatsTracker.GetStats(0.0f));
}

UCCB_CombatComponent* ACCB_ShootingRangeManager::FindLocalOrFirstCombatComponent() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn) continue;
		if (UCCB_CombatComponent* CombatComp = Pawn->FindComponentByClass<UCCB_CombatComponent>())
		{
			return CombatComp;
		}
	}
	return nullptr;
}

void ACCB_ShootingRangeManager::ApplyNetworkSimulationCVars(bool bEnabled, float LatencyMs, float PacketLossPct)
{
	if (IConsoleVariable* PktLagVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Net.PktLag")))
	{
		PktLagVar->Set(bEnabled ? FMath::RoundToInt(FMath::Max(0.0f, LatencyMs)) : 0, ECVF_SetByCode);
	}
	if (IConsoleVariable* PktLossVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Net.PktLoss")))
	{
		PktLossVar->Set(bEnabled ? FMath::RoundToInt(FMath::Clamp(PacketLossPct, 0.0f, 100.0f)) : 0, ECVF_SetByCode);
	}
	bAppliedNetSimCVars = bEnabled;
}

void ACCB_ShootingRangeManager::SetActiveWeapon(FName WeaponId, FName ArchetypeTag)
{
	if (!HasAuthority()) return;

	CurrentWeaponId = WeaponId;
	CurrentArchetypeTag = ArchetypeTag;

	if (UCCB_CombatComponent* CombatComp = FindLocalOrFirstCombatComponent())
	{
		CombatComp->InvalidateResolvedHandling();
	}
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::SetActiveAttachments(const TArray<FName>& AttachmentTags)
{
	if (!HasAuthority()) return;

	CurrentAttachmentTags = AttachmentTags;

	if (UCCB_CombatComponent* CombatComp = FindLocalOrFirstCombatComponent())
	{
		CombatComp->InvalidateResolvedHandling();
	}
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::SetActiveAmmoType(FName AmmoTag)
{
	if (!HasAuthority()) return;

	CurrentAmmoTag = AmmoTag;
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::SetActiveFireMode(uint8 FireModeIndex)
{
	if (!HasAuthority()) return;

	CurrentFireMode = FireModeIndex;

	if (UCCB_CombatComponent* CombatComp = FindLocalOrFirstCombatComponent())
	{
		static const FGameplayTag FireModeTags[] = {
			CCB_Tags::FireMode_Semi.GetTag(),
			CCB_Tags::FireMode_Burst.GetTag(),
			CCB_Tags::FireMode_Auto.GetTag(),
			CCB_Tags::FireMode_Charge.GetTag(),
			CCB_Tags::FireMode_SpinUp.GetTag()
		};
		const int32 ModeIdx = static_cast<int32>(FireModeIndex);
		if (ModeIdx >= 0 && ModeIdx < UE_ARRAY_COUNT(FireModeTags))
		{
			CombatComp->RequestSwitchFireMode(FireModeTags[ModeIdx]);
		}
	}
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::SetPvPRuleset(bool bIsPvP)
{
	if (!HasAuthority()) return;

	bPvPRuleset = bIsPvP;

	if (UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(this))
	{
		if (!RuntimeRangeRuleSet)
		{
			const UCCB_CombatRuleSet* Existing = RulesetSub->GetActiveRuleset();
			RuntimeRangeRuleSet = Existing
				? DuplicateObject<UCCB_CombatRuleSet>(Existing, this)
				: NewObject<UCCB_CombatRuleSet>(this);
		}
		if (RuntimeRangeRuleSet)
		{
			RuntimeRangeRuleSet->bEnablePvP = bIsPvP;
			RuntimeRangeRuleSet->bAllowFriendlyFire = bIsPvP;
			RuntimeRangeRuleSet->VsPlayer.bFriendlyFire = bIsPvP;
			RulesetSub->SetRuleset(RuntimeRangeRuleSet);
		}
	}
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::SetNetworkSimulation(bool bEnabled, float LatencyMs, float PacketLossPct)
{
	if (!HasAuthority()) return;

	bNetworkSimulationEnabled = bEnabled;
	NetworkLatencyMs = FMath::IsFinite(LatencyMs) ? FMath::Max(0.0f, LatencyMs) : 0.0f;
	NetworkPacketLossPct = FMath::IsFinite(PacketLossPct) ? FMath::Clamp(PacketLossPct, 0.0f, 100.0f) : 0.0f;

	ApplyNetworkSimulationCVars(bNetworkSimulationEnabled, NetworkLatencyMs, NetworkPacketLossPct);
	ForceNetUpdate();
}

void ACCB_ShootingRangeManager::RecordShotFired()
{
	StatsTracker.RecordShotFired();
	OnStatsUpdated.Broadcast(GetCurrentStats());
}

void ACCB_ShootingRangeManager::RecordHitResult(float Damage, FGameplayTag HitZone, bool bHeadshot, bool bFatal, float Timestamp)
{
	StatsTracker.RecordHit(Damage, HitZone, bHeadshot, bFatal, Timestamp);
	const FCCB_RangeSessionStats Stats = GetCurrentStats();
	OnStatsUpdated.Broadcast(Stats);

	if (bFatal)
	{
		OnTargetKilled.Broadcast(nullptr, Stats.StopwatchTTK);
	}
}

FCCB_RangeSessionStats ACCB_ShootingRangeManager::GetCurrentStats() const
{
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	return StatsTracker.GetStats(Now);
}

void ACCB_ShootingRangeManager::HandleTargetHit(ACCB_ShootingTargetActor* Target, float DamageDealt, FGameplayTag HitZone, bool bWasKilled)
{
	// 重入保护：SimulateShotSequence 内部使用精确模拟时间戳记账，避免回调二次重复记账
	if (bIsSimulatingSequence) return;

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const bool bHeadshot = HitZone.MatchesTag(CCB_CoreTags::Zone_Head) || HitZone.MatchesTag(CCB_Tags::HitRegion_Head);

	StatsTracker.RecordHit(DamageDealt, HitZone, bHeadshot, bWasKilled, Now);
	const FCCB_RangeSessionStats Stats = GetCurrentStats();
	OnStatsUpdated.Broadcast(Stats);

	if (bWasKilled)
	{
		OnTargetKilled.Broadcast(Target, Stats.StopwatchTTK);
	}
}

void ACCB_ShootingRangeManager::HandleDummyHit(ACCB_CombatDummy* Dummy, float DamageDealt, bool bHeadshot, bool bWasKilled)
{
	if (bIsSimulatingSequence) return;

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const FGameplayTag Zone = bHeadshot ? CCB_CoreTags::Zone_Head.GetTag() : CCB_CoreTags::Zone_Torso.GetTag();

	StatsTracker.RecordHit(DamageDealt, Zone, bHeadshot, bWasKilled, Now);
	const FCCB_RangeSessionStats Stats = GetCurrentStats();
	OnStatsUpdated.Broadcast(Stats);

	if (bWasKilled)
	{
		OnTargetKilled.Broadcast(nullptr, Stats.StopwatchTTK);
	}
}

FCCB_RangeSessionStats ACCB_ShootingRangeManager::SimulateShotSequence(ACCB_ShootingTargetActor* Target, int32 ShotCount, float RPM, float DamagePerShot, float HitRatio, FGameplayTag Zone, bool bHeadshot, float StartTimestamp)
{
	if (!Target || ShotCount <= 0) return GetCurrentStats();

	TGuardValue<bool> SimGuard(bIsSimulatingSequence, true);

	const float ShotInterval = 60.0f / FMath::Max(1.0f, RPM);
	float LastShotTimestamp = StartTimestamp;

	for (int32 i = 0; i < ShotCount; ++i)
	{
		const float ShotTime = StartTimestamp + static_cast<float>(i) * ShotInterval;
		LastShotTimestamp = ShotTime;
		RecordShotFired();

		const bool bHit = (static_cast<float>(i) / static_cast<float>(ShotCount)) < HitRatio || HitRatio >= 1.0f;
		if (bHit)
		{
			const float Dealt = Target->ApplyHit(DamagePerShot, Zone, bHeadshot);
			StatsTracker.RecordHit(Dealt, Zone, bHeadshot, Target->bIsDead, ShotTime);
			const FCCB_RangeSessionStats Snapshot = StatsTracker.GetStats(ShotTime);
			OnStatsUpdated.Broadcast(Snapshot);
			if (Target->bIsDead)
			{
				OnTargetKilled.Broadcast(Target, Snapshot.StopwatchTTK);
				break;
			}
		}
	}

	return StatsTracker.GetStats(LastShotTimestamp);
}
