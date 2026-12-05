// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_LagCompensationTypes.h"
#include "CCB_HistoricalTargetTrack.generated.h"

/**
 * Historical ring buffer holding continuous frame snapshots for a single authoritative actor.
 * Fixed-capacity circular storage: covers the rewind window without per-frame heap
 * allocation or memmove (the old TArray::RemoveAt(0) drain pattern).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_HistoricalTargetTrack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	TWeakObjectPtr<AActor> TrackedActor;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	ECCB_RewindPrecision Precision = ECCB_RewindPrecision::Full;

	/** Fixed-capacity circular storage. Logically ordered: index 0 = oldest, count-1 = newest. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	TArray<FCCB_TargetFrameSnapshot> Snapshots;

	/** Maximum history duration in seconds to retain (informational; ring capacity governs storage). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="LagCompensation", meta=(ClampMin="0.1", Units="s"))
	float HistoryDurationSeconds = 0.5f;

	/** Ring capacity: covers 0.5s window at up to 240Hz server tick with headroom. */
	static constexpr int32 RingCapacity = 128;

	/** Adds a new authoritative snapshot; once full, overwrites the oldest slot in place. */
	void AddSnapshot(const FCCB_TargetFrameSnapshot& NewSnapshot);

	/** Samples the historical track at an arbitrary time, interpolating between surrounding frames */
	bool SampleAtTime(double RequestedServerTimeSeconds, FCCB_TargetFrameSnapshot& OutSnapshot) const;

	double GetOldestTime() const;
	double GetLatestTime() const;
	int32 GetSnapshotCount() const { return StoredCount; }

private:
	/** Physical index of the logically oldest snapshot. */
	int32 HeadIndex = 0;
	int32 StoredCount = 0;

	const FCCB_TargetFrameSnapshot& GetLogical(const int32 LogicalIndex) const
	{
		return Snapshots[(HeadIndex + LogicalIndex) % Snapshots.Num()];
	}
};
