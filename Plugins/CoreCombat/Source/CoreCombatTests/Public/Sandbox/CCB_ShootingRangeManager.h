// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "CCB_ShootingRangeManager.generated.h"

class ACCB_CombatDummy;

/**
 * 靶场统计数据
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_RangeSessionStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	int32 TotalShotsFired = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	int32 TotalHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	int32 HeadshotHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float TotalDamageDealt = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float HitRate = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float HeadshotRate = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float DPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float FirstHitTime = -1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float KillTime = -1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	float StopwatchTTK = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats")
	bool bTargetKilled = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Stats", meta = (Categories = "CCB.Zone,CoreCombat.HitRegion"))
	TMap<FGameplayTag, int32> ZoneHits;
};

/**
 * 纯逻辑靶场统计追踪器 (R10)
 */
class CORECOMBATTESTS_API FCCB_RangeStatsTracker
{
public:
	FCCB_RangeStatsTracker() = default;

	void RecordShotFired();
	void RecordHit(float Damage, const FGameplayTag& Zone, bool bHeadshot, bool bFatal, float Timestamp);
	void Reset();
	FCCB_RangeSessionStats GetStats(float CurrentTimestamp) const;

private:
	FCCB_RangeSessionStats CachedStats;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FCCB_OnRangeStatsUpdatedDelegate, const FCCB_RangeSessionStats&, Stats);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCCB_OnRangeTargetKilledDelegate, ACCB_ShootingTargetActor*, Target, float, StopwatchTTK);

/**
 * ACCB_ShootingRangeManager
 * 射击场总管：提供武器/配件/模式/规则控制面板、靶标管理及脚本驱动自动化接口
 */
UCLASS(BlueprintType, Blueprintable)
class CORECOMBATTESTS_API ACCB_ShootingRangeManager : public AActor
{
	GENERATED_BODY()

public:
	ACCB_ShootingRangeManager();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 注册靶标 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range")
	void RegisterTarget(ACCB_ShootingTargetActor* Target);

	/** 注册假人目标 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range")
	void RegisterDummy(ACCB_CombatDummy* Dummy);

	/** 重置所有靶标与统计 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range")
	void ResetRange();

	/** 重置统计数据 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range")
	void ResetStats();

	/** 控制面板：配置活动武器与模式 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetActiveWeapon(FName WeaponId, FName ArchetypeTag);

	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetActiveAttachments(const TArray<FName>& AttachmentTags);

	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetActiveAmmoType(FName AmmoTag);

	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetActiveFireMode(uint8 FireModeIndex);

	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetPvPRuleset(bool bIsPvP);

	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Control")
	void SetNetworkSimulation(bool bEnabled, float LatencyMs, float PacketLossPct);

	/** 记录击发 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Events")
	void RecordShotFired();

	/** 记录命中回流 (端口 B) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Events")
	void RecordHitResult(float Damage, FGameplayTag HitZone, bool bHeadshot, bool bFatal, float Timestamp);

	/** 获取当前统计快照 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range")
	FCCB_RangeSessionStats GetCurrentStats() const;

	/**
	 * 脚本化射击驱动（供 CI / 自动化测试执行）
	 * 模拟指定发数、射速、命中概率与命中部位的连续射击
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Range|Scripting")
	FCCB_RangeSessionStats SimulateShotSequence(ACCB_ShootingTargetActor* Target, int32 ShotCount, float RPM, float DamagePerShot, float HitRatio, FGameplayTag Zone, bool bHeadshot, float StartTimestamp = 0.0f);

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Range")
	TArray<TObjectPtr<ACCB_ShootingTargetActor>> RegisteredTargets;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Range")
	TArray<TObjectPtr<ACCB_CombatDummy>> RegisteredDummies;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	FName CurrentWeaponId = TEXT("Rifle_Default");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	FName CurrentArchetypeTag = TEXT("CCB.Archetype.Rifle");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	TArray<FName> CurrentAttachmentTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	FName CurrentAmmoTag = TEXT("CCB.Ammo.Standard");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	uint8 CurrentFireMode = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	bool bPvPRuleset = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	bool bNetworkSimulationEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	float NetworkLatencyMs = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "CCB|Range|Control")
	float NetworkPacketLossPct = 0.0f;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Range")
	FCCB_OnRangeStatsUpdatedDelegate OnStatsUpdated;

	UPROPERTY(BlueprintAssignable, Category = "CCB|Range")
	FCCB_OnRangeTargetKilledDelegate OnTargetKilled;

private:
	UFUNCTION()
	void HandleTargetHit(ACCB_ShootingTargetActor* Target, float DamageDealt, FGameplayTag HitZone, bool bWasKilled);

	UFUNCTION()
	void HandleDummyHit(ACCB_CombatDummy* Dummy, float DamageDealt, bool bHeadshot, bool bWasKilled);

	class UCCB_CombatComponent* FindLocalOrFirstCombatComponent() const;
	void ApplyNetworkSimulationCVars(bool bEnabled, float LatencyMs, float PacketLossPct);

	FCCB_RangeStatsTracker StatsTracker;
	bool bIsSimulatingSequence = false;
	bool bAppliedNetSimCVars = false;

	UPROPERTY(Transient)
	TObjectPtr<class UCCB_CombatRuleSet> RuntimeRangeRuleSet = nullptr;
};
