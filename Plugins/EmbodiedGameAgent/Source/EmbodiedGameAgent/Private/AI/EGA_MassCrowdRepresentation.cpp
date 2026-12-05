// Copyright Cooker Project. All Rights Reserved.

#include "AI/EGA_MassCrowdRepresentation.h"

#include "AI/EGA_NPCAIController.h"
#include "Components/EGA_AgentComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Math/UnrealMathUtility.h"
#include "NavigationSystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"

namespace EGA_MassCrowdInternal
{
	static bool HasCrowdServerAuthority(const UEGA_AgentComponent* AgentComp)
	{
		if (!IsValid(AgentComp)) return false;

		const UWorld* World = AgentComp->GetWorld();
		if (World && World->GetNetMode() == NM_Client) return false;

		if (const AActor* OwnerActor = AgentComp->GetOwner()) return OwnerActor->HasAuthority();

		// Headless unit-test component without an owning AActor: respect explicit test override when set.
		if (World != nullptr) return AgentComp->HasAgentAuthority();
		return true;
	}

	static AEGA_NPCAIController* ResolveNPCAIController(const UEGA_AgentComponent* AgentComp)
	{
		if (!IsValid(AgentComp)) return nullptr;
		const APawn* OwnerPawn = Cast<APawn>(AgentComp->GetOwner());
		return IsValid(OwnerPawn) ? Cast<AEGA_NPCAIController>(OwnerPawn->GetController()) : nullptr;
	}

	static FVector ProjectHydrationLocationToNavMesh(UWorld* World, const FVector& DesiredLocation)
	{
		if (!World) return DesiredLocation;
		if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(DesiredLocation, Projected, FVector(250.0f, 250.0f, 600.0f)))
			{
				return FVector(DesiredLocation.X, DesiredLocation.Y, Projected.Location.Z);
			}
		}
		return DesiredLocation;
	}
}

FVector FEGA_LOD3CrowdPool::ResolveSafeNormalizedHeading(const FEGA_CrowdAgentRecord& Record)
{
	if (Record.bHasExplicitTargetWaypoint)
	{
		const FVector Delta = Record.TargetWaypoint - Record.WorldPosition;
		const FVector SafeDir = Delta.GetSafeNormal();
		if (!SafeDir.IsNearlyZero()) return SafeDir;
	}

	const FVector SafeHeading = Record.MoveDirectionNormalized.GetSafeNormal();
	if (!SafeHeading.IsNearlyZero()) return SafeHeading;

	return FVector(1.0, 0.0, 0.0);
}

void FEGA_LOD3CrowdPool::Reset()
{
	Records.Reset();
	PositionsSoA.Reset();
	DirectionsSoA.Reset();
	NPCIdToIndex.Reset();
}

void FEGA_LOD3CrowdPool::RebuildSoABuffersFromRecords()
{
	const int32 Count = Records.Num();
	PositionsSoA.SetNumUninitialized(Count);
	DirectionsSoA.SetNumUninitialized(Count);
	NPCIdToIndex.Empty(Count);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FEGA_CrowdAgentRecord& Rec = Records[Index];
		PositionsSoA[Index] = Rec.WorldPosition;
		DirectionsSoA[Index] = ResolveSafeNormalizedHeading(Rec);
		if (!Rec.NPCId.IsNone())
		{
			NPCIdToIndex.Add(Rec.NPCId, Index);
		}
	}
}

int32 FEGA_LOD3CrowdPool::UpsertRecord(const FEGA_CrowdAgentRecord& InRecord)
{
	if (InRecord.NPCId.IsNone()) return INDEX_NONE;
	if (PositionsSoA.Num() != Records.Num() || DirectionsSoA.Num() != Records.Num())
	{
		RebuildSoABuffersFromRecords();
	}

	if (const int32* ExistingIdxPtr = NPCIdToIndex.Find(InRecord.NPCId))
	{
		const int32 ExistingIdx = *ExistingIdxPtr;
		if (Records.IsValidIndex(ExistingIdx))
		{
			Records[ExistingIdx] = InRecord;
			PositionsSoA[ExistingIdx] = InRecord.WorldPosition;
			DirectionsSoA[ExistingIdx] = ResolveSafeNormalizedHeading(InRecord);
			return ExistingIdx;
		}
	}

	const int32 NewIdx = Records.Add(InRecord);
	PositionsSoA.Add(InRecord.WorldPosition);
	DirectionsSoA.Add(ResolveSafeNormalizedHeading(InRecord));
	NPCIdToIndex.Add(InRecord.NPCId, NewIdx);
	return NewIdx;
}

bool FEGA_LOD3CrowdPool::RemoveRecordByNPCId(FName NPCId, FEGA_CrowdAgentRecord* OutRemovedRecord)
{
	if (NPCId.IsNone()) return false;
	if (PositionsSoA.Num() != Records.Num() || DirectionsSoA.Num() != Records.Num())
	{
		RebuildSoABuffersFromRecords();
	}

	int32 RemoveIdx = INDEX_NONE;
	if (!NPCIdToIndex.RemoveAndCopyValue(NPCId, RemoveIdx)) return false;
	if (!Records.IsValidIndex(RemoveIdx)) return false;

	if (OutRemovedRecord)
	{
		*OutRemovedRecord = Records[RemoveIdx];
	}

	const int32 LastIdx = Records.Num() - 1;
	if (RemoveIdx != LastIdx)
	{
		const FName SwappedNPCId = Records[LastIdx].NPCId;
		Records[RemoveIdx] = MoveTemp(Records[LastIdx]);
		PositionsSoA[RemoveIdx] = PositionsSoA[LastIdx];
		DirectionsSoA[RemoveIdx] = DirectionsSoA[LastIdx];
		if (!SwappedNPCId.IsNone())
		{
			NPCIdToIndex.Add(SwappedNPCId, RemoveIdx);
		}
	}

	Records.RemoveAt(LastIdx, EAllowShrinking::No);
	PositionsSoA.RemoveAt(LastIdx, EAllowShrinking::No);
	DirectionsSoA.RemoveAt(LastIdx, EAllowShrinking::No);
	return true;
}

const FEGA_CrowdAgentRecord* FEGA_LOD3CrowdPool::FindRecordByNPCId(FName NPCId) const
{
	if (NPCId.IsNone()) return nullptr;
	if (const int32* FoundIdx = NPCIdToIndex.Find(NPCId))
	{
		if (Records.IsValidIndex(*FoundIdx) && Records[*FoundIdx].NPCId == NPCId) return &Records[*FoundIdx];
	}

	for (const FEGA_CrowdAgentRecord& Rec : Records)
	{
		if (Rec.NPCId == NPCId) return &Rec;
	}
	return nullptr;
}

bool FEGA_LOD3CrowdPool::DehydrateActorToLOD3Crowd(UEGA_AgentComponent* AgentComp, FEGA_CrowdAgentRecord& OutRecord)
{
	if (!EGA_MassCrowdInternal::HasCrowdServerAuthority(AgentComp)) return false;

	const FName EffectiveNPCId = AgentComp->ResolveEffectiveNPCId();
	if (EffectiveNPCId.IsNone()) return false;

	OutRecord = FEGA_CrowdAgentRecord();
	OutRecord.NPCId = EffectiveNPCId;
	if (const AActor* OwnerActor = AgentComp->GetOwner())
	{
		OutRecord.WorldPosition = OwnerActor->GetActorLocation();
		const FVector Forward = OwnerActor->GetActorForwardVector().GetSafeNormal2D();
		if (!Forward.IsNearlyZero())
		{
			OutRecord.MoveDirectionNormalized = Forward;
		}
	}
	OutRecord.CurrentLocationTag = AgentComp->CurrentLocationTag;
	OutRecord.CachedKnowledgeTags = AgentComp->AuthorizedKnowledgeTags;

	if (const UEGA_MemorySubsystem* MemSubsys = UEGA_MemorySubsystem::Get(AgentComp))
	{
		FEGA_NPCCognitiveProfileRow Profile;
		if (MemSubsys->GetCognitiveProfile(EffectiveNPCId, Profile) && Profile.TomorrowAutonomousGoalTag.IsValid())
		{
			OutRecord.AutonomousGoalTag = Profile.TomorrowAutonomousGoalTag;
		}
	}

	AgentComp->CognitiveLOD = EEGA_CognitiveLOD::LOD3_MassCrowd;
	if (AEGA_NPCAIController* NPCAIC = EGA_MassCrowdInternal::ResolveNPCAIController(AgentComp))
	{
		NPCAIC->StopStateTreeForLOD3(TEXT("LOD3_Dehydrate"));
	}
	return UpsertRecord(OutRecord) != INDEX_NONE;
}

bool FEGA_LOD3CrowdPool::HydrateActorFromLOD3Crowd(
	const FEGA_CrowdAgentRecord& InRecord,
	UEGA_AgentComponent* TargetAgentComp,
	UEGA_MemorySubsystem* MemorySubsys)
{
	if (!EGA_MassCrowdInternal::HasCrowdServerAuthority(TargetAgentComp)) return false;
	if (InRecord.NPCId.IsNone()) return false;

	TargetAgentComp->NPCId = InRecord.NPCId;
	TargetAgentComp->CurrentLocationTag = InRecord.CurrentLocationTag;
	TargetAgentComp->AuthorizedKnowledgeTags = InRecord.CachedKnowledgeTags;
	TargetAgentComp->CognitiveLOD = EEGA_CognitiveLOD::LOD2_SymbolicBackground;

	if (AActor* OwnerActor = TargetAgentComp->GetOwner())
	{
		const FVector SafeHydrateLocation = EGA_MassCrowdInternal::ProjectHydrationLocationToNavMesh(
			OwnerActor->GetWorld(),
			InRecord.WorldPosition);
		OwnerActor->SetActorLocation(SafeHydrateLocation, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
	}

	UEGA_MemorySubsystem* EffectiveMemorySubsys = IsValid(MemorySubsys)
		? MemorySubsys
		: UEGA_MemorySubsystem::Get(TargetAgentComp);

	if (IsValid(EffectiveMemorySubsys))
	{
		FEGA_NPCCognitiveProfileRow Profile;
		const bool bHasStoredProfile = EffectiveMemorySubsys->GetCognitiveProfile(InRecord.NPCId, Profile);
		if ((!bHasStoredProfile || !Profile.TomorrowAutonomousGoalTag.IsValid()) && InRecord.AutonomousGoalTag.IsValid())
		{
			Profile.NPCId = InRecord.NPCId;
			Profile.TomorrowAutonomousGoalTag = InRecord.AutonomousGoalTag;
			EffectiveMemorySubsys->UpsertCognitiveProfile(Profile);
		}
	}

	if (AEGA_NPCAIController* NPCAIC = EGA_MassCrowdInternal::ResolveNPCAIController(TargetAgentComp))
	{
		NPCAIC->StartOrResumeStateTree();
	}

	RemoveRecordByNPCId(InRecord.NPCId);
	return true;
}

int32 FEGA_LOD3CrowdPool::StepLOD3CrowdKinematics(float DeltaSeconds, float WalkSpeedCmPerSec)
{
	const int32 Count = Records.Num();
	if (Count <= 0 || DeltaSeconds <= 0.0f || WalkSpeedCmPerSec <= 0.0f) return 0;

	if (PositionsSoA.Num() != Count || DirectionsSoA.Num() != Count)
	{
		RebuildSoABuffersFromRecords();
	}

	const double StepDistanceCm = static_cast<double>(WalkSpeedCmPerSec) * static_cast<double>(DeltaSeconds);
	const double StepDistanceSq = StepDistanceCm * StepDistanceCm;

	FEGA_CrowdAgentRecord* RESTRICT RecordPtr = Records.GetData();
	FVector* RESTRICT PosPtr = PositionsSoA.GetData();
	FVector* RESTRICT DirPtr = DirectionsSoA.GetData();

	for (int32 Index = 0; Index < Count; ++Index)
	{
		FEGA_CrowdAgentRecord& Rec = RecordPtr[Index];
		FVector CurrentPos = Rec.WorldPosition;

		if (Rec.bHasExplicitTargetWaypoint)
		{
			const FVector ToTarget = Rec.TargetWaypoint - CurrentPos;
			const double DistSq = ToTarget.SizeSquared();
			if (DistSq <= StepDistanceSq)
			{
				CurrentPos = Rec.TargetWaypoint;
			}
			else
			{
				const FVector UnitDir = ToTarget * FMath::InvSqrt(DistSq);
				DirPtr[Index] = UnitDir;
				CurrentPos += UnitDir * StepDistanceCm;
			}
		}
		else
		{
			const FVector UnitDir = ResolveSafeNormalizedHeading(Rec);
			DirPtr[Index] = UnitDir;
			CurrentPos += UnitDir * StepDistanceCm;
		}

		PosPtr[Index] = CurrentPos;
		Rec.WorldPosition = CurrentPos;
	}

	return Count;
}

int32 FEGA_LOD3CrowdPool::StepLOD3ProximityGossip(
	UEGA_MemorySubsystem* MemorySubsys,
	int32 CurrentDay,
	float EncounterRadiusCm) const
{
	if (!IsValid(MemorySubsys) || Records.Num() < 2 || EncounterRadiusCm <= 0.0f) return 0;

	const double RadiusSq = FMath::Square(static_cast<double>(EncounterRadiusCm));
	const int32 Count = Records.Num();
	int32 TotalTransfers = 0;

	for (int32 IdxA = 0; IdxA < Count; ++IdxA)
	{
		const FEGA_CrowdAgentRecord& RecA = Records[IdxA];
		if (RecA.NPCId.IsNone()) continue;

		for (int32 IdxB = IdxA + 1; IdxB < Count; ++IdxB)
		{
			const FEGA_CrowdAgentRecord& RecB = Records[IdxB];
			if (RecB.NPCId.IsNone()) continue;
			if (FVector::DistSquared(RecA.WorldPosition, RecB.WorldPosition) > RadiusSq) continue;

			int32 ForwardTransfers = 0;
			int32 ReverseTransfers = 0;
			MemorySubsys->PropagateEncounterGossip(RecA.NPCId, RecB.NPCId, CurrentDay, &ForwardTransfers);
			MemorySubsys->PropagateEncounterGossip(RecB.NPCId, RecA.NPCId, CurrentDay, &ReverseTransfers);
			TotalTransfers += (ForwardTransfers + ReverseTransfers);
		}
	}

	return TotalTransfers;
}
