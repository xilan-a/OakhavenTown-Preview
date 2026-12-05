// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Solvers/CCB_LagCompensationSolver.h"
#include "Types/CCB_Tags.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

void UCCB_LagCompensationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ActiveTargets.Empty();
}

void UCCB_LagCompensationSubsystem::Deinitialize()
{
	ActiveTargets.Empty();
	Super::Deinitialize();
}

bool UCCB_LagCompensationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UCCB_LagCompensationSubsystem::IsTickable() const
{
	if (!IsInitialized() || ActiveTargets.IsEmpty()) return false;
	const UWorld* World = GetWorld();
	if (!World) return false;
	// Only sample on authoritative servers or standalone
	return World->GetNetMode() != NM_Client;
}

void UCCB_LagCompensationSubsystem::RegisterTarget(
	AActor* TargetActor,
	const UCCB_HitZoneProfile* HitZoneProfile,
	ECCB_RewindPrecision Precision)
{
	if (!IsValid(TargetActor)) return;
	if (Precision == ECCB_RewindPrecision::Off)
	{
		ActiveTargets.Remove(TargetActor);
		return;
	}

	USkeletalMeshComponent* SkelMesh = TargetActor->FindComponentByClass<USkeletalMeshComponent>();
	// 仅在专用服务器开启无渲染骨骼更新，避免在客户端/Listen Server 全局增加动画开销
	const UWorld* World = TargetActor->GetWorld();
	if (SkelMesh && World && World->GetNetMode() == NM_DedicatedServer)
	{
		SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}

	// 重复注册时保留已有历史轨迹，避免清零正在进行的历史窗口
	if (FRegisteredTargetInfo* Existing = ActiveTargets.Find(TargetActor))
	{
		Existing->Profile = HitZoneProfile;
		Existing->StateTags = TargetActor->FindComponentByClass<UCCB_StateTagsComponent>();
		Existing->CachedSkelMesh = SkelMesh;
		Existing->CachedCapsule = TargetActor->FindComponentByClass<UCapsuleComponent>();
		Existing->Precision = Precision;
		Existing->Track.Precision = Precision;
		return;
	}

	FRegisteredTargetInfo Info;
	Info.Actor = TargetActor;
	Info.Profile = HitZoneProfile;
	Info.StateTags = TargetActor->FindComponentByClass<UCCB_StateTagsComponent>();
	Info.CachedSkelMesh = SkelMesh;
	Info.CachedCapsule = TargetActor->FindComponentByClass<UCapsuleComponent>();
	Info.Precision = Precision;
	Info.Track.TrackedActor = TargetActor;
	Info.Track.Precision = Precision;
	Info.Track.HistoryDurationSeconds = 0.5f;

	if (World)
	{
		CaptureTargetSnapshot(Info, World->GetTimeSeconds());
	}

	ActiveTargets.Add(TargetActor, MoveTemp(Info));
}

void UCCB_LagCompensationSubsystem::UnregisterTarget(AActor* TargetActor)
{
	if (!TargetActor) return;
	ActiveTargets.Remove(TargetActor);
}

void UCCB_LagCompensationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	(void)DeltaTime;
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;

	const double CurrentServerTime = World->GetTimeSeconds();

	TArray<TWeakObjectPtr<AActor>> StaleActors;
	for (auto& Pair : ActiveTargets)
	{
		FRegisteredTargetInfo& Info = Pair.Value;
		AActor* Actor = Info.Actor.Get();
		if (!IsValid(Actor))
		{
			StaleActors.Add(Pair.Key);
			continue;
		}

		CaptureTargetSnapshot(Info, CurrentServerTime);
	}

	for (const auto& StaleKey : StaleActors)
	{
		ActiveTargets.Remove(StaleKey);
	}
}

void UCCB_LagCompensationSubsystem::CaptureTargetSnapshot(FRegisteredTargetInfo& TargetInfo, double CurrentServerTime)
{
	AActor* Actor = TargetInfo.Actor.Get();
	if (!IsValid(Actor)) return;

	FCCB_TargetFrameSnapshot Snapshot;
	Snapshot.ServerTimeSeconds = CurrentServerTime;
	Snapshot.ActorTransform = Actor->GetActorTransform();
	// P0：从 StateTagsComponent 读取真实存活/出生保护状态，死亡的战斗者身体
	// 不再可被回溯命中挡弹，出生保护期内同样对回溯射线透明。
	if (const UCCB_StateTagsComponent* StateTags = TargetInfo.StateTags.Get())
	{
		Snapshot.bIsAlive = !StateTags->HasTag(CCB_Tags::State_Dead);
		Snapshot.bHasSpawnProtection = StateTags->HasTag(CCB_Tags::State_SpawnProtected);
	}
	else
	{
		Snapshot.bIsAlive = true;
		Snapshot.bHasSpawnProtection = false;
	}

	// Calculate coarse bounds
	FVector Origin, Extents;
	Actor->GetActorBounds(true, Origin, Extents);
	Snapshot.BoundsCenter = Origin;
	Snapshot.BoundsRadius = FMath::Max(static_cast<float>(Extents.Size()), 100.0f);

	USkeletalMeshComponent* SkelMesh = TargetInfo.CachedSkelMesh.Get();
	if (!SkelMesh)
	{
		SkelMesh = Actor->FindComponentByClass<USkeletalMeshComponent>();
		TargetInfo.CachedSkelMesh = SkelMesh;
	}
	const UCCB_HitZoneProfile* Profile = TargetInfo.Profile.Get();

	if (SkelMesh && Profile)
	{
		for (const FCCB_HitZoneEntry& Entry : Profile->ZoneEntries)
		{
			if (TargetInfo.Precision == ECCB_RewindPrecision::Simplified)
			{
				const bool bIsHeadOrChest = (Entry.ZoneTag == CCB_CoreTags::Zone_Head.GetTag()
					|| Entry.ZoneTag == CCB_CoreTags::Zone_Chest.GetTag()
					|| Entry.ZoneTag == CCB_Tags::HitRegion_Head.GetTag());
				if (!bIsHeadOrChest) continue;
			}

			bool bFoundFromPhysicsAsset = false;
			if (const UPhysicsAsset* PhysAsset = SkelMesh->GetPhysicsAsset())
			{
				const int32 BodyIndex = PhysAsset->FindBodyIndex(Entry.BoneOrBodyName);
				if (BodyIndex != INDEX_NONE && PhysAsset->SkeletalBodySetups.IsValidIndex(BodyIndex))
				{
					const USkeletalBodySetup* BodySetup = PhysAsset->SkeletalBodySetups[BodyIndex];
					const int32 MeshBoneIndex = SkelMesh->GetBoneIndex(Entry.BoneOrBodyName);
					if (BodySetup && MeshBoneIndex != INDEX_NONE)
					{
						const FTransform BoneWorldTM = SkelMesh->GetBoneTransform(MeshBoneIndex);
						for (const FKSphylElem& CapsuleElem : BodySetup->AggGeom.SphylElems)
						{
							FCCB_RigidBodySnapshot Body;
							Body.BoneOrBodyName = Entry.BoneOrBodyName;
							Body.ZoneTag = Entry.ZoneTag;
							Body.Priority = Entry.Priority;
							Body.ShapeType = ECCB_ShapeType::Capsule;
							Body.ShapeTransform = CapsuleElem.GetTransform() * BoneWorldTM;
							Body.Dimensions = FVector(CapsuleElem.Radius, CapsuleElem.Length * 0.5f + CapsuleElem.Radius, 0.0f);
							Snapshot.RigidBodies.Add(Body);
							bFoundFromPhysicsAsset = true;
						}
						for (const FKSphereElem& SphereElem : BodySetup->AggGeom.SphereElems)
						{
							FCCB_RigidBodySnapshot Body;
							Body.BoneOrBodyName = Entry.BoneOrBodyName;
							Body.ZoneTag = Entry.ZoneTag;
							Body.Priority = Entry.Priority;
							Body.ShapeType = ECCB_ShapeType::Sphere;
							Body.ShapeTransform = SphereElem.GetTransform() * BoneWorldTM;
							Body.Dimensions = FVector(SphereElem.Radius, 0.0f, 0.0f);
							Snapshot.RigidBodies.Add(Body);
							bFoundFromPhysicsAsset = true;
						}
						for (const FKBoxElem& BoxElem : BodySetup->AggGeom.BoxElems)
						{
							FCCB_RigidBodySnapshot Body;
							Body.BoneOrBodyName = Entry.BoneOrBodyName;
							Body.ZoneTag = Entry.ZoneTag;
							Body.Priority = Entry.Priority;
							Body.ShapeType = ECCB_ShapeType::Box;
							Body.ShapeTransform = BoxElem.GetTransform() * BoneWorldTM;
							Body.Dimensions = FVector(BoxElem.X * 0.5f, BoxElem.Y * 0.5f, BoxElem.Z * 0.5f);
							Snapshot.RigidBodies.Add(Body);
							bFoundFromPhysicsAsset = true;
						}
					}
				}
			}

			if (!bFoundFromPhysicsAsset)
			{
				FCCB_RigidBodySnapshot Body;
				Body.BoneOrBodyName = Entry.BoneOrBodyName;
				Body.ZoneTag = Entry.ZoneTag;
				Body.Priority = Entry.Priority;
				Body.ShapeType = ECCB_ShapeType::Capsule;
				const int32 BoneIndex = SkelMesh->GetBoneIndex(Entry.BoneOrBodyName);
				Body.ShapeTransform = (BoneIndex != INDEX_NONE) ? SkelMesh->GetBoneTransform(BoneIndex) : Snapshot.ActorTransform;
				if (Entry.ZoneTag == CCB_CoreTags::Zone_Head.GetTag() || Entry.ZoneTag == CCB_Tags::HitRegion_Head.GetTag())
				{
					Body.ShapeType = ECCB_ShapeType::Sphere;
					Body.Dimensions = FVector(16.0f, 0.0f, 0.0f);
				}
				else
				{
					Body.Dimensions = FVector(14.0f, 24.0f, 0.0f);
				}
				Snapshot.RigidBodies.Add(Body);
			}
		}
	}
	else
	{
		// Fallback to cached capsule component if no skeletal mesh or profile
		const UCapsuleComponent* Capsule = TargetInfo.CachedCapsule.Get();
		if (!Capsule)
		{
			Capsule = Actor->FindComponentByClass<UCapsuleComponent>();
			TargetInfo.CachedCapsule = const_cast<UCapsuleComponent*>(Capsule);
		}
		if (Capsule)
		{
			FCCB_RigidBodySnapshot Body;
			Body.BoneOrBodyName = FName(TEXT("RootCapsule"));
			Body.ZoneTag = CCB_CoreTags::Zone_Default.GetTag();
			Body.Priority = 0;
			Body.ShapeType = ECCB_ShapeType::Capsule;
			Body.ShapeTransform = Capsule->GetComponentTransform();
			Body.Dimensions = FVector(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight(), 0.0f);
			Snapshot.RigidBodies.Add(Body);
		}
		else
		{
			FCCB_RigidBodySnapshot Body;
			Body.BoneOrBodyName = FName(TEXT("CoarseBounds"));
			Body.ZoneTag = CCB_CoreTags::Zone_Default.GetTag();
			Body.Priority = 0;
			Body.ShapeType = ECCB_ShapeType::Box;
			Body.ShapeTransform = FTransform(Actor->GetActorRotation(), Origin, FVector::OneVector);
			Body.Dimensions = FVector::Max(Extents, FVector(20.0f, 20.0f, 20.0f));
			Snapshot.RigidBodies.Add(Body);
		}
	}

	TargetInfo.Track.AddSnapshot(Snapshot);
}

bool UCCB_LagCompensationSubsystem::QueryRewindHit(
	double RequestedServerTimeSeconds,
	const FVector& RayStart,
	const FVector& RayEnd,
	float MaxRewindSeconds,
	FCCB_RewindHitResult& OutHitResult,
	AActor*& OutHitActor,
	const AActor* IgnoreActor,
	uint8 ClientInterpDelayMs,
	TSet<AActor*>* OutUnavailableActors) const
{
	if (OutUnavailableActors) OutUnavailableActors->Reset();
	const FCCB_NetworkAndLagCompFeatureConfig& NetCfg = UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp;
	if (!NetCfg.bEnableLagCompensation) return false;
	if (!FMath::IsFinite(RequestedServerTimeSeconds) || RayStart.ContainsNaN() || RayEnd.ContainsNaN()) return false;

	const UWorld* World = GetWorld();
	if (!World) return false;

	const double CurrentServerTime = World->GetTimeSeconds();
	const float EffectiveMaxRewind = FMath::Min(MaxRewindSeconds, FMath::Max(NetCfg.GlobalMaxRewindSeconds, 0.0f));
	const float SafeMaxRewind = FMath::Clamp(EffectiveMaxRewind, 0.0f, 0.5f);
	// 防伪造插值回溯外挂：服务端将客户端上报插值延迟严格钳制在允许上限内
	const uint8 SafeInterpDelayMs = FMath::Min(ClientInterpDelayMs, MaxAllowedClientInterpDelayMs);
	const double TargetRewindTime = RequestedServerTimeSeconds - static_cast<double>(SafeInterpDelayMs) * 0.001;
	const double ClampedTime = FMath::Clamp(TargetRewindTime, CurrentServerTime - static_cast<double>(SafeMaxRewind), CurrentServerTime);

	const FVector RayDir = (RayEnd - RayStart).GetSafeNormal();
	const float MaxRange = FVector::Distance(RayStart, RayEnd);
	if (RayDir.IsNearlyZero() || MaxRange <= KINDA_SMALL_NUMBER) return false;

	bool bFoundAny = false;
	float ClosestDist = MaxRange;

	for (const auto& Pair : ActiveTargets)
	{
		AActor* Actor = Pair.Key.Get();
		if (!IsValid(Actor) || Actor == IgnoreActor) continue;

		FCCB_TargetFrameSnapshot HistoricalSnapshot;
		if (!Pair.Value.Track.SampleAtTime(ClampedTime, HistoricalSnapshot))
		{
			if (OutUnavailableActors) OutUnavailableActors->Add(Actor);
			continue;
		}

		FCCB_RewindHitResult HitCand;
		if (FCCB_LagCompensationSolver::EvaluateSnapshotHit(HistoricalSnapshot, RayStart, RayDir, MaxRange, HitCand))
		{
			if (!HitCand.HitZoneTag.IsValid()) HitCand.HitZoneTag = CCB_CoreTags::Zone_Default.GetTag();
			// BUG-06: 跨不同 Actor 严格按物理空间距离排序，最近的目标先被命中，防止隔人爆头
			if (!bFoundAny || HitCand.HitDistance < ClosestDist)
			{
				bFoundAny = true;
				ClosestDist = HitCand.HitDistance;
				OutHitResult = HitCand;
				OutHitActor = Actor;
			}
		}
	}

	return bFoundAny;
}

bool UCCB_LagCompensationSubsystem::QueryRewindHitsMulti(
	double RequestedServerTimeSeconds,
	const FVector& RayStart,
	const FVector& RayEnd,
	float MaxRewindSeconds,
	TArray<FCCB_RewindHitResult>& OutHitResults,
	TArray<AActor*>& OutHitActors,
	const AActor* IgnoreActor,
	uint8 ClientInterpDelayMs,
	TSet<AActor*>* OutUnavailableActors) const
{
	OutHitResults.Reset();
	OutHitActors.Reset();
	if (OutUnavailableActors) OutUnavailableActors->Reset();

	const FCCB_NetworkAndLagCompFeatureConfig& NetCfg = UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp;
	if (!NetCfg.bEnableLagCompensation) return false;
	if (!FMath::IsFinite(RequestedServerTimeSeconds) || RayStart.ContainsNaN() || RayEnd.ContainsNaN()) return false;

	const UWorld* World = GetWorld();
	if (!World) return false;

	const double CurrentServerTime = World->GetTimeSeconds();
	const float EffectiveMaxRewind = FMath::Min(MaxRewindSeconds, FMath::Max(NetCfg.GlobalMaxRewindSeconds, 0.0f));
	const float SafeMaxRewind = FMath::Clamp(EffectiveMaxRewind, 0.0f, 0.5f);
	const uint8 SafeInterpDelayMs = FMath::Min(ClientInterpDelayMs, MaxAllowedClientInterpDelayMs);
	const double TargetRewindTime = RequestedServerTimeSeconds - static_cast<double>(SafeInterpDelayMs) * 0.001;
	const double ClampedTime = FMath::Clamp(TargetRewindTime, CurrentServerTime - static_cast<double>(SafeMaxRewind), CurrentServerTime);

	const FVector RayDir = (RayEnd - RayStart).GetSafeNormal();
	const float MaxRange = FVector::Distance(RayStart, RayEnd);
	if (RayDir.IsNearlyZero() || MaxRange <= KINDA_SMALL_NUMBER) return false;

	struct FHitEntry
	{
		FCCB_RewindHitResult HitResult;
		AActor* Actor = nullptr;
	};
	TArray<FHitEntry> Hits;

	for (const auto& Pair : ActiveTargets)
	{
		AActor* Actor = Pair.Key.Get();
		if (!IsValid(Actor) || Actor == IgnoreActor) continue;

		FCCB_TargetFrameSnapshot HistoricalSnapshot;
		if (!Pair.Value.Track.SampleAtTime(ClampedTime, HistoricalSnapshot))
		{
			if (OutUnavailableActors) OutUnavailableActors->Add(Actor);
			continue;
		}

		FCCB_RewindHitResult HitCand;
		if (FCCB_LagCompensationSolver::EvaluateSnapshotHit(HistoricalSnapshot, RayStart, RayDir, MaxRange, HitCand))
		{
			if (!HitCand.HitZoneTag.IsValid()) HitCand.HitZoneTag = CCB_CoreTags::Zone_Default.GetTag();
			Hits.Add({HitCand, Actor});
		}
	}

	Hits.Sort([](const FHitEntry& A, const FHitEntry& B)
	{
		return A.HitResult.HitDistance < B.HitResult.HitDistance;
	});

	for (const FHitEntry& Entry : Hits)
	{
		OutHitResults.Add(Entry.HitResult);
		OutHitActors.Add(Entry.Actor);
	}

	return OutHitResults.Num() > 0;
}

bool UCCB_LagCompensationSubsystem::SampleActorHistory(
	AActor* TargetActor,
	double RequestedServerTimeSeconds,
	FCCB_TargetFrameSnapshot& OutSnapshot) const
{
	if (!TargetActor) return false;
	const FRegisteredTargetInfo* Found = ActiveTargets.Find(TargetActor);
	if (!Found) return false;

	return Found->Track.SampleAtTime(RequestedServerTimeSeconds, OutSnapshot);
}
