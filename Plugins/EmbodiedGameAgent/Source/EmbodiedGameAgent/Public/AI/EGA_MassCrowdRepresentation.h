// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"
#include "EGA_MassCrowdRepresentation.generated.h"

class UEGA_AgentComponent;
class UEGA_MemorySubsystem;

/**
 * Compact zero-Actor, zero-LLM LOD 3 (`> 60m`) crowd record representing a dehydrated town citizen (Master TDD v3.0 §10.2).
 * Stored contiguously inside `FEGA_LOD3CrowdPool` so hundreds of off-screen NPCs advance schedules and gossip
 * with zero `AActor` / `UCharacterMovementComponent` tick overhead.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CrowdAgentRecord
{
	GENERATED_BODY()

	/** Canonical NPC identifier matching `UEGA_AgentComponent` and SQLite `NPC_Cognitive_Profile`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	FName NPCId = NAME_None;

	/** Authoritative world-space position evolved by `StepLOD3CrowdKinematics` while dehydrated (`> 60m`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	FVector WorldPosition = FVector::ZeroVector;

	/** Current symbolic region/building tag (`EGA.Location.*`) preserved across LOD 3 dehydration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;

	/** Autonomous daily/overnight goal tag (`EGA.Goal.*`) synced with SQLite `TomorrowAutonomousGoalTag`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd", meta = (Categories = "EGA.Goal"))
	FGameplayTag AutonomousGoalTag;

	/** Permission-masked epistemic knowledge tags (`EGA.Knowledge.*`) preserved across dehydration/hydration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer CachedKnowledgeTags;

	/** Optional explicit destination waypoint in world space when `bHasExplicitTargetWaypoint` is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	FVector TargetWaypoint = FVector::ZeroVector;

	/** Normalized kinematic travel direction used when `bHasExplicitTargetWaypoint` is false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	FVector MoveDirectionNormalized = FVector(1.0, 0.0, 0.0);

	/** True when `StepLOD3CrowdKinematics` should steer toward and clamp at `TargetWaypoint`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	bool bHasExplicitTargetWaypoint = false;
};

/**
 * Data-oriented `LOD3_MassCrowd` (`> 60m`, `0` AActor / `0` LLM) contiguous & SoA crowd representation pool (Master TDD v3.0 §10.2).
 *
 * Bridges live `UEGA_AgentComponent` actors (`< 60m`) and zero-Actor ECS/SoA data buffers (`> 60m`) while keeping
 * SQLite working memory (`TomorrowAutonomousGoalTag` & encounter gossip) 100% continuous.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_LOD3CrowdPool
{
	GENERATED_BODY()

	/** Default distance threshold (`6000cm = 60m`) above which citizens dehydrate into `LOD3_MassCrowd`. */
	static constexpr float DefaultLOD3DistanceThresholdCm = 6000.0f;

	/** Default citizen walking speed (`180 cm/s`) during off-screen LOD 3 kinematic stepping. */
	static constexpr float DefaultWalkSpeedCmPerSec = 180.0f;

	/** Contiguous record array batch-stepped with zero UObject/Actor dereferences. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Crowd")
	TArray<FEGA_CrowdAgentRecord> Records;

public:
	/**
	 * Snapshots spatial position, `NPCId`, `CurrentLocationTag`, `AuthorizedKnowledgeTags`, and SQLite `TomorrowAutonomousGoalTag`
	 * from `AgentComp` into `OutRecord`, transitions `AgentComp->CognitiveLOD` to `LOD3_MassCrowd`, and upserts into this pool.
	 */
	bool DehydrateActorToLOD3Crowd(UEGA_AgentComponent* AgentComp, FEGA_CrowdAgentRecord& OutRecord);

	/**
	 * Restores `NPCId`, `CurrentLocationTag`, `AuthorizedKnowledgeTags`, actor world position, and seamlessly reconnects
	 * SQLite `TomorrowAutonomousGoalTag` onto `TargetAgentComp` & `MemorySubsys` when the player approaches `< 60m`.
	 */
	bool HydrateActorFromLOD3Crowd(
		const FEGA_CrowdAgentRecord& InRecord,
		UEGA_AgentComponent* TargetAgentComp,
		UEGA_MemorySubsystem* MemorySubsys);

	/**
	 * Batch-updates contiguous `Records` and SoA position buffers in a single O(N) cache-friendly loop
	 * with zero `UObject` or `AActor` tick overhead. Returns the number of stepped crowd records.
	 */
	int32 StepLOD3CrowdKinematics(float DeltaSeconds, float WalkSpeedCmPerSec = 180.0f);

	/**
	 * Optional zero-LLM proximity gossip pass across dehydrated LOD 3 citizens within `EncounterRadiusCm`,
	 * delegating directly to `UEGA_MemorySubsystem::PropagateEncounterGossip`.
	 */
	int32 StepLOD3ProximityGossip(
		UEGA_MemorySubsystem* MemorySubsys,
		int32 CurrentDay,
		float EncounterRadiusCm = 300.0f) const;

	/** Inserts or updates `InRecord` by `NPCId` in O(1) amortized time while keeping SoA buffers synchronized. */
	int32 UpsertRecord(const FEGA_CrowdAgentRecord& InRecord);

	/** Removes the dehydrated record for `NPCId` (swap-removing in O(1) while maintaining index map & SoA arrays). */
	bool RemoveRecordByNPCId(FName NPCId, FEGA_CrowdAgentRecord* OutRemovedRecord = nullptr);

	/** Finds a dehydrated record by `NPCId` in O(1) (`nullptr` if not present). */
	const FEGA_CrowdAgentRecord* FindRecordByNPCId(FName NPCId) const;

	/** Rebuilds hot SoA kinematic arrays and `NPCId` lookup table from `Records`. */
	void RebuildSoABuffersFromRecords();

	/** Clears all dehydrated records and SoA buffers. */
	void Reset();

	int32 Num() const { return Records.Num(); }
	bool IsEmpty() const { return Records.IsEmpty(); }
	const TArray<FEGA_CrowdAgentRecord>& GetRecords() const { return Records; }
	TConstArrayView<FVector> GetPositionsSoA() const { return PositionsSoA; }
	TConstArrayView<FVector> GetDirectionsSoA() const { return DirectionsSoA; }

private:
	static FVector ResolveSafeNormalizedHeading(const FEGA_CrowdAgentRecord& Record);

private:
	/** Hot Structure-of-Arrays (SoA) world positions aligned 1:1 with `Records` for cache-line kinematic stepping. */
	TArray<FVector> PositionsSoA;

	/** Hot Structure-of-Arrays (SoA) unit travel directions aligned 1:1 with `Records`. */
	TArray<FVector> DirectionsSoA;

	/** O(1) `NPCId -> Records index` lookup map. */
	TMap<FName, int32> NPCIdToIndex;
};
