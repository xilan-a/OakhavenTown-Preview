// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/ScopeLock.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_NetDebugTypes.generated.h"

/**
 * 单发网络击发调试记录 (R13: 仅在非 Shipping 构建或测试环境使用)
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_ShotDebugRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	int64 ShotId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float ClientRequestTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float ServerReceiveTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float RewindTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float RewindDeltaMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float InterpolationAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	FVector ClientHitPoint = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	FVector ServerHitPoint = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float DiscrepancyCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	FBox ServerRewindBox = FBox(ForceInit);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	ECCB_ValidationRejectionReason RejectionReason = ECCB_ValidationRejectionReason::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	bool bClientPredictedHit = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	bool bServerHit = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug", meta = (Categories = "CCB.Zone,CoreCombat.HitRegion"))
	FGameplayTag HitZone;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float RttMs = 0.0f;
};

/**
 * 固定容量环形发射记录缓冲 (保持固定内存，满载自动环绕，全方法受互斥锁保护)
 */
class CORECOMBATTESTS_API FCCB_ShotRingBuffer
{
public:
	explicit FCCB_ShotRingBuffer(int32 InCapacity = 64);

	void AddRecord(const FCCB_ShotDebugRecord& Record);
	TArray<FCCB_ShotDebugRecord> GetRecentRecords(int32 MaxCount = 64) const;
	void Clear();
	int32 Num() const { FScopeLock Lock(&Mutex); return StoredCount; }
	int32 Capacity() const { return BufferCapacity; }
	FString DumpToJson() const;

private:
	TArray<FCCB_ShotDebugRecord> Buffer;
	int32 BufferCapacity = 64;
	int32 HeadIndex = 0;
	int32 StoredCount = 0;
	mutable FCriticalSection Mutex;
};

/**
 * 网络战斗统计叠层与滚动误判率追踪
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_NetCombatTelemetry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	int32 TotalShots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	int32 ClientPredictedHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	int32 ServerConfirmedHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	int32 MispredictionCount = 0;

	/** 滚动误判率 [0.0, 1.0] (客户端判定命中但服务器判定未命中的比例) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	float RollingMispredictionRate = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "NetDebug")
	TMap<ECCB_ValidationRejectionReason, int32> RejectionHistogram;

	void RecordShot(const FCCB_ShotDebugRecord& Record);
	void Reset();
};

/**
 * 确定性重放校验与时钟偏差诊断器 (R10)
 */
class CORECOMBATTESTS_API FCCB_ShotReplayValidator
{
public:
	/**
	 * 独立重新解算偏差、回溯耗时、包围盒命中与时间合法性，并与原始记录逐项比对
	 */
	static bool ReplayShot(const FCCB_ShotDebugRecord& InRecord, FCCB_ShotDebugRecord& OutReplayedRecord);

	/**
	 * 检测并定位人为注入或网络引起的时钟偏差
	 * @param Record 单发调试记录
	 * @param ThresholdMs 最大允许时钟不确定度 (毫秒)
	 * @param OutDetectedDriftMs 检测到的时钟偏差 (毫秒)
	 * @return 是否超出时钟偏差阈值
	 */
	static bool DetectClockDrift(const FCCB_ShotDebugRecord& Record, float ThresholdMs, float& OutDetectedDriftMs);
};

/**
 * 网络战斗调试世界子系统：接入 ccb.net.showimpacts 控制台变量，记录环形日志并绘制客户端/服务端命中点比对
 */
UCLASS()
class CORECOMBATTESTS_API UCCB_NetDebugSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 查询 ccb.net.showimpacts 控制台变量是否开启 */
	UFUNCTION(BlueprintPure, Category = "CCB|NetDebug")
	static bool IsShowImpactsEnabled();

	/** 记录单发网络调试快照；若 ccb.net.showimpacts 开启则在非专用服务器绘制命中点与回溯盒 */
	UFUNCTION(BlueprintCallable, Category = "CCB|NetDebug")
	void RecordShot(const FCCB_ShotDebugRecord& Record);

	UFUNCTION(BlueprintCallable, Category = "CCB|NetDebug")
	void ClearHistory();

	UFUNCTION(BlueprintPure, Category = "CCB|NetDebug")
	const FCCB_NetCombatTelemetry& GetTelemetry() const { return Telemetry; }

	const FCCB_ShotRingBuffer& GetRingBuffer() const { return RingBuffer; }

private:
	FCCB_ShotRingBuffer RingBuffer{128};
	FCCB_NetCombatTelemetry Telemetry;
};
