// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/Submodules/CCB_HistoricalTargetTrack.h"

void FCCB_HistoricalTargetTrack::AddSnapshot(const FCCB_TargetFrameSnapshot& NewSnapshot)
{
	if (Snapshots.Num() != RingCapacity)
	{
		Snapshots.SetNum(RingCapacity);
		HeadIndex = 0;
		StoredCount = 0;
	}

	// 若时间戳发生非单调回退（例如测试世界重置），清空旧历史以维护二分搜索不变量
	if (StoredCount > 0 && NewSnapshot.ServerTimeSeconds < GetLogical(StoredCount - 1).ServerTimeSeconds)
	{
		HeadIndex = 0;
		StoredCount = 0;
	}

	if (StoredCount < RingCapacity)
	{
		const int32 WriteIndex = (HeadIndex + StoredCount) % RingCapacity;
		Snapshots[WriteIndex] = NewSnapshot;
		++StoredCount;
	}
	else
	{
		Snapshots[HeadIndex] = NewSnapshot;
		HeadIndex = (HeadIndex + 1) % RingCapacity;
	}

	// 按 HistoryDurationSeconds 裁剪过期快照（始终至少保留 1 条最新快照）
	const double CutoffTime = NewSnapshot.ServerTimeSeconds - static_cast<double>(FMath::Max(HistoryDurationSeconds, 0.1f));
	while (StoredCount > 1 && Snapshots[HeadIndex].ServerTimeSeconds < CutoffTime)
	{
		HeadIndex = (HeadIndex + 1) % RingCapacity;
		--StoredCount;
	}
}

bool FCCB_HistoricalTargetTrack::SampleAtTime(double RequestedServerTimeSeconds, FCCB_TargetFrameSnapshot& OutSnapshot) const
{
	if (StoredCount == 0 || Snapshots.IsEmpty()) return false;
	if (!FMath::IsFinite(RequestedServerTimeSeconds)) return false;

	const double OldestTime = GetLogical(0).ServerTimeSeconds;
	// 拒绝早于最早历史记录（目标尚未生成/注册）的回溯请求，防止击中未出生目标
	if (RequestedServerTimeSeconds < OldestTime - UE_KINDA_SMALL_NUMBER) return false;

	if (StoredCount == 1)
	{
		OutSnapshot = GetLogical(0);
		return true;
	}

	if (RequestedServerTimeSeconds <= OldestTime)
	{
		OutSnapshot = GetLogical(0);
		return true;
	}
	if (RequestedServerTimeSeconds >= GetLogical(StoredCount - 1).ServerTimeSeconds)
	{
		OutSnapshot = GetLogical(StoredCount - 1);
		return true;
	}

	// Binary search for adjacent frames over the logical ordering
	int32 Low = 0;
	int32 High = StoredCount - 1;

	while (Low <= High)
	{
		const int32 Mid = Low + (High - Low) / 2;
		if (GetLogical(Mid).ServerTimeSeconds <= RequestedServerTimeSeconds)
		{
			if (Mid + 1 < StoredCount && GetLogical(Mid + 1).ServerTimeSeconds >= RequestedServerTimeSeconds)
			{
				OutSnapshot = FCCB_TargetFrameSnapshot::Interpolate(
					GetLogical(Mid), GetLogical(Mid + 1), RequestedServerTimeSeconds);
				return true;
			}
			Low = Mid + 1;
		}
		else
		{
			High = Mid - 1;
		}
	}

	OutSnapshot = GetLogical(StoredCount - 1);
	return true;
}

double FCCB_HistoricalTargetTrack::GetOldestTime() const
{
	if (StoredCount == 0) return 0.0;
	return GetLogical(0).ServerTimeSeconds;
}

double FCCB_HistoricalTargetTrack::GetLatestTime() const
{
	if (StoredCount == 0) return 0.0;
	return GetLogical(StoredCount - 1).ServerTimeSeconds;
}
