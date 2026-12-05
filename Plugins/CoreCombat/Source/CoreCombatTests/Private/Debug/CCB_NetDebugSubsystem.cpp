// Copyright Cooker Game. All Rights Reserved.

#include "Debug/CCB_NetDebugTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

// -----------------------------------------------------------------------------------------
// 控制台变量与命令 (R13: 仅开发调试构建)
// -----------------------------------------------------------------------------------------

static TAutoConsoleVariable<int32> CVarShowImpacts(
	TEXT("ccb.net.showimpacts"),
	0,
	TEXT("显示网络命中点比对 (红=服务器, 蓝=客户端预测) 与回溯盒线框 (0=关闭, 1=开启)"),
	ECVF_Cheat);

// -----------------------------------------------------------------------------------------
// FCCB_ShotRingBuffer
// -----------------------------------------------------------------------------------------

FCCB_ShotRingBuffer::FCCB_ShotRingBuffer(int32 InCapacity)
	: BufferCapacity(FMath::Max(1, InCapacity))
	, HeadIndex(0)
	, StoredCount(0)
{
	Buffer.SetNum(BufferCapacity);
}

void FCCB_ShotRingBuffer::AddRecord(const FCCB_ShotDebugRecord& Record)
{
	FScopeLock Lock(&Mutex);
	Buffer[HeadIndex] = Record;
	HeadIndex = (HeadIndex + 1) % BufferCapacity;
	if (StoredCount < BufferCapacity) StoredCount++;
}

TArray<FCCB_ShotDebugRecord> FCCB_ShotRingBuffer::GetRecentRecords(int32 MaxCount) const
{
	FScopeLock Lock(&Mutex);
	TArray<FCCB_ShotDebugRecord> Result;
	const int32 CountToFetch = FMath::Clamp(MaxCount, 0, StoredCount);
	Result.Reserve(CountToFetch);

	// 从最新到最旧排列
	for (int32 i = 0; i < CountToFetch; ++i)
	{
		const int32 Index = (HeadIndex - 1 - i + BufferCapacity) % BufferCapacity;
		Result.Add(Buffer[Index]);
	}

	return Result;
}

void FCCB_ShotRingBuffer::Clear()
{
	FScopeLock Lock(&Mutex);
	HeadIndex = 0;
	StoredCount = 0;
}

FString FCCB_ShotRingBuffer::DumpToJson() const
{
	FScopeLock Lock(&Mutex);
	FString Json = TEXT("{\"TotalCount\":") + FString::FromInt(StoredCount) + TEXT(",\"Records\":[");

	for (int32 i = 0; i < StoredCount; ++i)
	{
		const int32 Index = (HeadIndex - StoredCount + i + BufferCapacity) % BufferCapacity;
		const FCCB_ShotDebugRecord& Rec = Buffer[Index];

		if (i > 0) Json += TEXT(",");
		Json += FString::Printf(
			TEXT("{\"ShotId\":%lld,\"DiscrepancyCm\":%.2f,\"RewindDeltaMs\":%.2f,\"ServerHit\":%s,\"RejectReason\":%d}"),
			Rec.ShotId,
			FMath::IsFinite(Rec.DiscrepancyCm) ? Rec.DiscrepancyCm : 0.0f,
			FMath::IsFinite(Rec.RewindDeltaMs) ? Rec.RewindDeltaMs : 0.0f,
			Rec.bServerHit ? TEXT("true") : TEXT("false"),
			static_cast<int32>(Rec.RejectionReason));
	}

	Json += TEXT("]}");
	return Json;
}

// -----------------------------------------------------------------------------------------
// FCCB_NetCombatTelemetry
// -----------------------------------------------------------------------------------------

void FCCB_NetCombatTelemetry::RecordShot(const FCCB_ShotDebugRecord& Record)
{
	TotalShots++;
	if (Record.bClientPredictedHit) ClientPredictedHits++;
	if (Record.bServerHit) ServerConfirmedHits++;

	if (Record.bClientPredictedHit && !Record.bServerHit)
	{
		MispredictionCount++;
	}

	RollingMispredictionRate = TotalShots > 0
		? static_cast<float>(MispredictionCount) / static_cast<float>(TotalShots)
		: 0.0f;

	if (Record.RejectionReason != ECCB_ValidationRejectionReason::None)
	{
		int32& Count = RejectionHistogram.FindOrAdd(Record.RejectionReason);
		Count++;
	}
}

void FCCB_NetCombatTelemetry::Reset()
{
	TotalShots = 0;
	ClientPredictedHits = 0;
	ServerConfirmedHits = 0;
	MispredictionCount = 0;
	RollingMispredictionRate = 0.0f;
	RejectionHistogram.Empty();
}

// -----------------------------------------------------------------------------------------
// FCCB_ShotReplayValidator
// -----------------------------------------------------------------------------------------

bool FCCB_ShotReplayValidator::ReplayShot(const FCCB_ShotDebugRecord& InRecord, FCCB_ShotDebugRecord& OutReplayedRecord)
{
	// 从空白输出重建衍生字段，绝不盲目复制计算结果形成自比自同义反复
	OutReplayedRecord = FCCB_ShotDebugRecord();
	OutReplayedRecord.ShotId = InRecord.ShotId;
	OutReplayedRecord.ClientRequestTime = InRecord.ClientRequestTime;
	OutReplayedRecord.ServerReceiveTime = InRecord.ServerReceiveTime;
	OutReplayedRecord.RewindTime = InRecord.RewindTime;
	OutReplayedRecord.InterpolationAlpha = FMath::Clamp(InRecord.InterpolationAlpha, 0.0f, 1.0f);
	OutReplayedRecord.ClientHitPoint = InRecord.ClientHitPoint;
	OutReplayedRecord.ServerHitPoint = InRecord.ServerHitPoint;
	OutReplayedRecord.ServerRewindBox = InRecord.ServerRewindBox;
	OutReplayedRecord.bClientPredictedHit = InRecord.bClientPredictedHit;
	OutReplayedRecord.HitZone = InRecord.HitZone;
	OutReplayedRecord.RttMs = InRecord.RttMs;

	if (!FMath::IsFinite(InRecord.ClientRequestTime) || !FMath::IsFinite(InRecord.ServerReceiveTime)
		|| !FMath::IsFinite(InRecord.RewindTime) || InRecord.ClientHitPoint.ContainsNaN()
		|| InRecord.ServerHitPoint.ContainsNaN())
	{
		OutReplayedRecord.RejectionReason = ECCB_ValidationRejectionReason::OriginError;
		OutReplayedRecord.bServerHit = false;
		return false;
	}

	// 独立重算几何偏差与回溯时间差
	OutReplayedRecord.DiscrepancyCm = static_cast<float>(FVector::Dist(InRecord.ClientHitPoint, InRecord.ServerHitPoint));
	OutReplayedRecord.RewindDeltaMs = (InRecord.ServerReceiveTime - InRecord.RewindTime) * 1000.0f;

	// 独立重算时间窗口合法性与包围盒命中状态
	if (OutReplayedRecord.RewindDeltaMs < -50.0f || OutReplayedRecord.RewindDeltaMs > 500.0f)
	{
		OutReplayedRecord.RejectionReason = ECCB_ValidationRejectionReason::TimeError;
		OutReplayedRecord.bServerHit = false;
	}
	else
	{
		OutReplayedRecord.RejectionReason = InRecord.RejectionReason;
		if (InRecord.ServerRewindBox.IsValid)
		{
			const FBox ExpandedBox = InRecord.ServerRewindBox.ExpandBy(1.0);
			OutReplayedRecord.bServerHit = (OutReplayedRecord.RejectionReason == ECCB_ValidationRejectionReason::None)
				&& ExpandedBox.IsInsideOrOn(InRecord.ServerHitPoint);
		}
		else
		{
			OutReplayedRecord.bServerHit = (OutReplayedRecord.RejectionReason == ECCB_ValidationRejectionReason::None)
				&& InRecord.bServerHit;
		}
	}

	const bool bDiscrepancyParity = FMath::IsNearlyEqual(OutReplayedRecord.DiscrepancyCm, InRecord.DiscrepancyCm, 1e-3f);
	const bool bRewindDeltaParity = FMath::IsNearlyEqual(OutReplayedRecord.RewindDeltaMs, InRecord.RewindDeltaMs, 1e-2f);
	const bool bRejectParity = (OutReplayedRecord.RejectionReason == InRecord.RejectionReason);
	const bool bHitParity = (OutReplayedRecord.bServerHit == InRecord.bServerHit);

	return bDiscrepancyParity && bRewindDeltaParity && bRejectParity && bHitParity;
}

bool FCCB_ShotReplayValidator::DetectClockDrift(const FCCB_ShotDebugRecord& Record, float ThresholdMs, float& OutDetectedDriftMs)
{
	const float ExpectedOneWayMs = FMath::Max(0.0f, Record.RttMs * 0.5f);
	const float ActualElapsedMs = (Record.ServerReceiveTime - Record.ClientRequestTime) * 1000.0f;

	OutDetectedDriftMs = FMath::Abs(ActualElapsedMs - ExpectedOneWayMs);
	return OutDetectedDriftMs > ThresholdMs;
}

// -----------------------------------------------------------------------------------------
// UCCB_NetDebugSubsystem
// -----------------------------------------------------------------------------------------

void UCCB_NetDebugSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RingBuffer.Clear();
	Telemetry.Reset();
}

void UCCB_NetDebugSubsystem::Deinitialize()
{
	RingBuffer.Clear();
	Telemetry.Reset();
	Super::Deinitialize();
}

bool UCCB_NetDebugSubsystem::IsShowImpactsEnabled()
{
	return CVarShowImpacts.GetValueOnAnyThread() > 0;
}

void UCCB_NetDebugSubsystem::RecordShot(const FCCB_ShotDebugRecord& Record)
{
	RingBuffer.AddRecord(Record);
	Telemetry.RecordShot(Record);

	if (!IsShowImpactsEnabled() || IsRunningDedicatedServer()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	constexpr float DebugLifetime = 3.0f;
	if (Record.bClientPredictedHit)
	{
		DrawDebugSphere(World, Record.ClientHitPoint, 6.0f, 8, FColor::Blue, false, DebugLifetime, 0, 1.5f);
	}
	if (Record.bServerHit)
	{
		DrawDebugSphere(World, Record.ServerHitPoint, 7.0f, 8, FColor::Red, false, DebugLifetime, 0, 1.5f);
	}
	if (Record.ServerRewindBox.IsValid)
	{
		DrawDebugBox(World, Record.ServerRewindBox.GetCenter(), Record.ServerRewindBox.GetExtent(), FColor::Yellow, false, DebugLifetime, 0, 1.0f);
	}
}

void UCCB_NetDebugSubsystem::ClearHistory()
{
	RingBuffer.Clear();
	Telemetry.Reset();
}
