// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_SnapRegistry.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HomelandBuilderLog.h"

UHB_SnapRegistry* UHB_SnapRegistry::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}
	if (UWorld* World = WorldContextObject->GetWorld())
	{
		return World->GetSubsystem<UHB_SnapRegistry>();
	}
	return nullptr;
}

void UHB_SnapRegistry::Deinitialize()
{
	ProviderEntries.Reset();
	PendingOccupancies.Reset();
	Super::Deinitialize();
}

namespace
{
	bool CompareGuidLess(const FGuid& A, const FGuid& B)
	{
		if (A.A != B.A) return A.A < B.A;
		if (A.B != B.B) return A.B < B.B;
		if (A.C != B.C) return A.C < B.C;
		return A.D < B.D;
	}

	bool MatchesSocketCategoryTag(const FGameplayTag& SocketTag, const FGameplayTag& RequiredTag)
	{
		return RequiredTag.IsValid() && SocketTag.IsValid() && SocketTag.MatchesTagExact(RequiredTag);
	}

	bool MatchesRequiredDirection(
		const FVector& SocketWorldNormal,
		EHB_AttachDirection RequiredDirection,
		const FVector& ExpectedSocketNormal,
		float NormalDotThreshold = 0.95f)
	{
		if (RequiredDirection == EHB_AttachDirection::Any) return true;
		if (RequiredDirection == EHB_AttachDirection::AnyHorizontal)
		{
			return FMath::Abs(SocketWorldNormal.Z) <= 0.35f;
		}
		return FVector::DotProduct(SocketWorldNormal, ExpectedSocketNormal) >= NormalDotThreshold;
	}

	FVector ComputeSocketWorldSurfaceNormal(
		const FHB_SnapSocket& Socket,
		const FTransform& OwnerTransform,
		const FTransform& SocketWorldTransform)
	{
		if (Socket.SurfaceNormal == EHB_AttachDirection::Forward || Socket.SurfaceNormal == EHB_AttachDirection::Back)
		{
			const FVector LocalDir = HB_AttachDirectionToWorldVector(Socket.SurfaceNormal, FRotator::ZeroRotator);
			return SocketWorldTransform.TransformVectorNoScale(LocalDir).GetSafeNormal();
		}
		if (Socket.SurfaceNormal == EHB_AttachDirection::Any || Socket.SurfaceNormal == EHB_AttachDirection::AnyHorizontal)
		{
			return OwnerTransform.GetUnitAxis(EAxis::Z);
		}
		const FVector LocalNormal = HB_AttachDirectionToWorldVector(Socket.SurfaceNormal, FRotator::ZeroRotator);
		return OwnerTransform.TransformVectorNoScale(LocalNormal).GetSafeNormal();
	}

	void UpdateProviderSocketCache(FHB_SnapProviderEntry& Entry)
	{
		const int32 Num = Entry.SocketLocalDefs.Num();
		Entry.CachedSocketWorldTransforms.SetNum(Num);
		Entry.CachedSocketWorldNormals.SetNum(Num);
		float MaxRadiusSq = 0.0f;

		for (int32 i = 0; i < Num; ++i)
		{
			const FHB_SnapSocket& Socket = Entry.SocketLocalDefs[i];
			const FTransform SocketLocal(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector);
			const FTransform SocketWorld = SocketLocal * Entry.OwnerTransform;
			Entry.CachedSocketWorldTransforms[i] = SocketWorld;
			Entry.CachedSocketWorldNormals[i] = ComputeSocketWorldSurfaceNormal(Socket, Entry.OwnerTransform, SocketWorld);

			const float DistSq = FVector::DistSquared(SocketWorld.GetLocation(), Entry.OwnerTransform.GetLocation());
			if (DistSq > MaxRadiusSq)
			{
				MaxRadiusSq = DistSq;
			}
		}
		Entry.MaxSocketRadius = FMath::Sqrt(MaxRadiusSq);
	}
}

// ==================== Provider 注册 ====================

void UHB_SnapRegistry::RegisterProvider(
	const FGuid& ProviderId,
	const FTransform& OwnerTransform,
	const TArray<FHB_SnapSocket>& Sockets,
	AActor* OwnerActor)
{
	if (!ProviderId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("SnapRegistry: RegisterProvider rejected invalid ProviderId."));
		return;
	}

	FHB_SnapProviderEntry& Entry = ProviderEntries.FindOrAdd(ProviderId);

	// 重新注册时尽量保留旧的 OccupiedBy（按 SocketIndex 对齐）。如果新 socket 数量与旧的不同，
	// 多出的位置初始化为空 GUID；少出的位置丢弃旧占用。
	const int32 NewNum = Sockets.Num();
	TArray<FHB_SnapSocketOccupants> NewOccupied;
	NewOccupied.SetNum(NewNum);
	for (int32 i = 0; i < NewNum; ++i)
	{
		if (Entry.OccupiedBy.IsValidIndex(i))
		{
			NewOccupied[i] = Entry.OccupiedBy[i];
		}
	}

	Entry.SocketLocalDefs = Sockets;
	Entry.OwnerTransform = OwnerTransform;
	Entry.OccupiedBy = MoveTemp(NewOccupied);
	UpdateProviderSocketCache(Entry);

	// IsValid 也接受 nullptr（弱指针在 nullptr 时也合法）；这里用直接赋值。
	if (OwnerActor)
	{
		Entry.OwnerActor = OwnerActor;
	}

	// 自动重放乱序到达的待绑定占用记录（P0-02）
	if (TArray<TPair<int32, FPlacedObjectId>>* PendingList = PendingOccupancies.Find(ProviderId))
	{
		TArray<TPair<int32, FPlacedObjectId>> Replay = MoveTemp(*PendingList);
		PendingOccupancies.Remove(ProviderId);
		for (const TPair<int32, FPlacedObjectId>& PendingItem : Replay)
		{
			OccupySocket(FHB_SnapSocketHandle{ ProviderId, PendingItem.Key }, PendingItem.Value);
		}
	}

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("SnapRegistry: registered provider %s with %d sockets."),
		*ProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces), NewNum);
}

void UHB_SnapRegistry::RefreshProviderTransform(const FGuid& ProviderId, const FTransform& NewOwnerTransform)
{
	if (FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId))
	{
		Entry->OwnerTransform = NewOwnerTransform;
		UpdateProviderSocketCache(*Entry);
	}
}

bool UHB_SnapRegistry::UnregisterProvider(const FGuid& ProviderId)
{
	PendingOccupancies.Remove(ProviderId);
	const int32 Removed = ProviderEntries.Remove(ProviderId);
	return Removed > 0;
}

void UHB_SnapRegistry::UnregisterParcelObjects(const TArray<FPlacedObjectId>& ObjectIds)
{
	for (const FPlacedObjectId& ObjId : ObjectIds)
	{
		if (!ObjId.IsValid()) continue;
		ReleaseAttachment(ObjId);
		UnregisterProvider(ObjId.Value);
	}
}

bool UHB_SnapRegistry::IsProviderRegistered(const FGuid& ProviderId) const
{
	return ProviderEntries.Contains(ProviderId);
}

// ==================== Socket 查询 ====================

bool UHB_SnapRegistry::FindCompatibleSocket(
	const FVector& WorldLocation,
	EHB_AttachDirection RequiredDirection,
	FGameplayTag RequiredCategoryTag,
	float SearchDistance,
	FHB_SnapSocketHandle& OutHandle,
	FTransform& OutSocketWorldTransform) const
{
	return FindBestCompatibleSocket(
		WorldLocation,
		RequiredDirection,
		RequiredCategoryTag,
		SearchDistance,
		/*bCheckOccupancy*/ false,
		FPlacedObjectId(),
		OutHandle,
		OutSocketWorldTransform);
}

bool UHB_SnapRegistry::FindCompatibleFreeSocket(
	const FVector& WorldLocation,
	EHB_AttachDirection RequiredDirection,
	FGameplayTag RequiredCategoryTag,
	float SearchDistance,
	const FPlacedObjectId& AllowedExistingAttacher,
	FHB_SnapSocketHandle& OutHandle,
	FTransform& OutSocketWorldTransform) const
{
	return FindBestCompatibleSocket(
		WorldLocation,
		RequiredDirection,
		RequiredCategoryTag,
		SearchDistance,
		/*bCheckOccupancy*/ true,
		AllowedExistingAttacher,
		OutHandle,
		OutSocketWorldTransform);
}

bool UHB_SnapRegistry::FindCompatibleFreeSocketOnProvider(
	const FGuid& ProviderId,
	EHB_AttachDirection RequiredDirection,
	FGameplayTag RequiredCategoryTag,
	const FPlacedObjectId& AllowedExistingAttacher,
	FHB_SnapSocketHandle& OutHandle,
	FTransform& OutSocketWorldTransform) const
{
	OutHandle = FHB_SnapSocketHandle();
	OutSocketWorldTransform = FTransform::Identity;

	if (!RequiredCategoryTag.IsValid() || !ProviderId.IsValid()) return false;

	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId);
	if (!Entry) return false;

	const FVector RequiredDirVec = HB_AttachDirectionToWorldVector(RequiredDirection, FRotator::ZeroRotator);
	const FVector ExpectedSocketNormal = -RequiredDirVec;

	for (int32 SocketIndex = 0; SocketIndex < Entry->SocketLocalDefs.Num(); ++SocketIndex)
	{
		const FHB_SnapSocket& Socket = Entry->SocketLocalDefs[SocketIndex];
		if (!MatchesSocketCategoryTag(Socket.CategoryTag, RequiredCategoryTag)) continue;

		const FTransform SocketWorld = Entry->CachedSocketWorldTransforms.IsValidIndex(SocketIndex)
			? Entry->CachedSocketWorldTransforms[SocketIndex]
			: (FTransform(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector) * Entry->OwnerTransform);

		const FVector SocketWorldNormal = Entry->CachedSocketWorldNormals.IsValidIndex(SocketIndex)
			? Entry->CachedSocketWorldNormals[SocketIndex]
			: ComputeSocketWorldSurfaceNormal(Socket, Entry->OwnerTransform, SocketWorld);
		if (!MatchesRequiredDirection(SocketWorldNormal, RequiredDirection, ExpectedSocketNormal)) continue;

		if (Socket.OccupancyPolicy != EHB_SnapOccupancyPolicy::SharedMultiple && Entry->OccupiedBy.IsValidIndex(SocketIndex))
		{
			const FHB_SnapSocketOccupants& Slot = Entry->OccupiedBy[SocketIndex];
			if (Slot.Occupants.Num() > 0 && (!AllowedExistingAttacher.IsValid() || !Slot.Occupants.Contains(AllowedExistingAttacher)))
			{
				continue;
			}
		}

		const FHB_SnapSocketHandle CandidateHandle{ ProviderId, SocketIndex };
		if (IsSocketLocked(CandidateHandle, AllowedExistingAttacher.Value)) continue;

		OutHandle = CandidateHandle;
		OutSocketWorldTransform = SocketWorld;
		return true;
	}

	return false;
}

bool UHB_SnapRegistry::FindBestCompatibleSocket(
	const FVector& WorldLocation,
	EHB_AttachDirection RequiredDirection,
	FGameplayTag RequiredCategoryTag,
	float SearchDistance,
	bool bCheckOccupancy,
	const FPlacedObjectId& AllowedExistingAttacher,
	FHB_SnapSocketHandle& OutHandle,
	FTransform& OutSocketWorldTransform,
	const FRotator& QueryRotation) const
{
	OutHandle = FHB_SnapSocketHandle();
	OutSocketWorldTransform = FTransform::Identity;

	if (!RequiredCategoryTag.IsValid()) return false;

	const float SearchDistSq = FMath::Square(FMath::Max(SearchDistance, 1.f));

	const FVector RequiredDirVec = HB_AttachDirectionToWorldVector(RequiredDirection, QueryRotation);
	const FVector ExpectedSocketNormal = -RequiredDirVec;

	float BestDistSq = TNumericLimits<float>::Max();
	FHB_SnapSocketHandle BestHandle;
	FTransform BestSocketWorldTransform = FTransform::Identity;

	for (const TPair<FGuid, FHB_SnapProviderEntry>& Pair : ProviderEntries)
	{
		const FGuid& ProviderId = Pair.Key;
		const FHB_SnapProviderEntry& Entry = Pair.Value;

		// 快速距离剔除 (P2): 距离超过 SearchDistance + MaxSocketRadius 跳过整条基座
		const float ProviderDistSq = FVector::DistSquared(Entry.OwnerTransform.GetLocation(), WorldLocation);
		const float CombinedRadius = SearchDistance + Entry.MaxSocketRadius + 10.0f;
		if (ProviderDistSq > CombinedRadius * CombinedRadius) continue;

		for (int32 SocketIndex = 0; SocketIndex < Entry.SocketLocalDefs.Num(); ++SocketIndex)
		{
			const FHB_SnapSocket& Socket = Entry.SocketLocalDefs[SocketIndex];

			// CategoryTag 精确匹配。
			if (!MatchesSocketCategoryTag(Socket.CategoryTag, RequiredCategoryTag)) continue;

			// 占用判定（SharedMultiple 允许多挂件共存，如墙面前后挂饰或地面摆件）。
			if (bCheckOccupancy)
			{
				const FHB_SnapSocketHandle CandidateHandle{ ProviderId, SocketIndex };
				if (IsSocketLocked(CandidateHandle, AllowedExistingAttacher.Value)) continue;

				if (Socket.OccupancyPolicy != EHB_SnapOccupancyPolicy::SharedMultiple && Entry.OccupiedBy.IsValidIndex(SocketIndex))
				{
					const FHB_SnapSocketOccupants& Slot = Entry.OccupiedBy[SocketIndex];
					if (Slot.Occupants.Num() > 0 && (!AllowedExistingAttacher.IsValid() || !Slot.Occupants.Contains(AllowedExistingAttacher)))
					{
						continue;
					}
				}
			}

			// 直接使用预计算的世界变换与世界法线，消除每帧高频矩阵乘法 (P2)
			const FTransform& SocketWorld = Entry.CachedSocketWorldTransforms.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldTransforms[SocketIndex]
				: (FTransform(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector) * Entry.OwnerTransform);

			// 法线对齐判定（socket 朝附件 expected normal 同向）。
			const FVector SocketWorldNormal = Entry.CachedSocketWorldNormals.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldNormals[SocketIndex]
				: ComputeSocketWorldSurfaceNormal(Socket, Entry.OwnerTransform, SocketWorld);
			if (!MatchesRequiredDirection(SocketWorldNormal, RequiredDirection, ExpectedSocketNormal)) continue;

			// 距离判定（socket 与 query 点之间的直线距离）。
			const float DistSq = FVector::DistSquared(SocketWorld.GetLocation(), WorldLocation);
			if (DistSq > SearchDistSq) continue;

			// 选最近候选（等距时按确定性 ProviderId / SocketIndex 决胜）。
			const bool bIsBetter = (DistSq < BestDistSq) ||
				(DistSq == BestDistSq && (!BestHandle.IsValid() ||
					(ProviderId != BestHandle.ProviderId ? CompareGuidLess(ProviderId, BestHandle.ProviderId) : SocketIndex < BestHandle.SocketIndex)));
			if (bIsBetter)
			{
				BestDistSq = DistSq;
				BestHandle.ProviderId = ProviderId;
				BestHandle.SocketIndex = SocketIndex;
				BestSocketWorldTransform = SocketWorld;
			}
		}
	}

	if (BestHandle.IsValid())
	{
		OutHandle = BestHandle;
		OutSocketWorldTransform = BestSocketWorldTransform;
		return true;
	}

	return false;
}

void UHB_SnapRegistry::QueryFreeSockets(
	FGameplayTag RequiredCategoryTag,
	EHB_AttachDirection RequiredDirection,
	const FVector& Center,
	float Radius,
	TArray<FHB_SnapSocketHandle>& OutHandles) const
{
	OutHandles.Reset();

	if (!RequiredCategoryTag.IsValid())
	{
		// 与 FindBestCompatibleSocket 同样的约束：CategoryTag 必填，避免误命中所有 Provider。
		return;
	}

	const bool bUseRadius = Radius > 0.f;
	const float RadiusSq = bUseRadius ? FMath::Square(Radius) : 0.f;

	const FVector RequiredDirVec = HB_AttachDirectionToWorldVector(RequiredDirection, FRotator::ZeroRotator);
	const FVector ExpectedSocketNormal = -RequiredDirVec;
	constexpr float NormalDotThreshold = 0.95f;

	// (距离平方, 句柄) 对，最后按距离排序，调用方可直接取前 N 个或随机取。
	TArray<TPair<float, FHB_SnapSocketHandle>> Candidates;

	for (const TPair<FGuid, FHB_SnapProviderEntry>& Pair : ProviderEntries)
	{
		const FHB_SnapProviderEntry& Entry = Pair.Value;

		if (bUseRadius)
		{
			const float ProviderDistSq = FVector::DistSquared(Entry.OwnerTransform.GetLocation(), Center);
			const float CombinedRadius = Radius + Entry.MaxSocketRadius + 10.0f;
			if (ProviderDistSq > CombinedRadius * CombinedRadius)
			{
				continue;
			}
		}

		for (int32 SocketIndex = 0; SocketIndex < Entry.SocketLocalDefs.Num(); ++SocketIndex)
		{
			const FHB_SnapSocket& Socket = Entry.SocketLocalDefs[SocketIndex];
			if (!MatchesSocketCategoryTag(Socket.CategoryTag, RequiredCategoryTag)) continue;
			if (Socket.OccupancyPolicy != EHB_SnapOccupancyPolicy::SharedMultiple && Entry.OccupiedBy.IsValidIndex(SocketIndex) && Entry.OccupiedBy[SocketIndex].Occupants.Num() > 0)
			{
				continue; // 已占用
			}

			const FHB_SnapSocketHandle CandidateHandle{ Pair.Key, SocketIndex };
			if (IsSocketLocked(CandidateHandle)) continue;

			const FTransform& SocketWorld = Entry.CachedSocketWorldTransforms.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldTransforms[SocketIndex]
				: (FTransform(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector) * Entry.OwnerTransform);

			const FVector SocketWorldNormal = Entry.CachedSocketWorldNormals.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldNormals[SocketIndex]
				: ComputeSocketWorldSurfaceNormal(Socket, Entry.OwnerTransform, SocketWorld);
			if (!MatchesRequiredDirection(SocketWorldNormal, RequiredDirection, ExpectedSocketNormal, NormalDotThreshold)) continue;

			const float DistSq = static_cast<float>(FVector::DistSquared(SocketWorld.GetLocation(), Center));
			if (bUseRadius && DistSq > RadiusSq) continue;

			FHB_SnapSocketHandle Handle;
			Handle.ProviderId = Pair.Key;
			Handle.SocketIndex = SocketIndex;
			Candidates.Emplace(DistSq, Handle);
		}
	}

	Candidates.Sort([](const TPair<float, FHB_SnapSocketHandle>& A, const TPair<float, FHB_SnapSocketHandle>& B)
	{
		if (A.Key != B.Key) return A.Key < B.Key;
		if (A.Value.ProviderId != B.Value.ProviderId) return CompareGuidLess(A.Value.ProviderId, B.Value.ProviderId);
		return A.Value.SocketIndex < B.Value.SocketIndex;
	});

	OutHandles.Reserve(Candidates.Num());
	for (const TPair<float, FHB_SnapSocketHandle>& Candidate : Candidates)
	{
		OutHandles.Add(Candidate.Value);
	}
}

bool UHB_SnapRegistry::GetSocketOccupant(const FHB_SnapSocketHandle& Handle, FPlacedObjectId& OutOccupant) const
{
	OutOccupant = FPlacedObjectId();
	if (!Handle.IsValid()) return false;
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->OccupiedBy.IsValidIndex(Handle.SocketIndex)) return false;
	const FHB_SnapSocketOccupants& Slot = Entry->OccupiedBy[Handle.SocketIndex];
	if (Slot.Occupants.Num() > 0)
	{
		OutOccupant = Slot.Occupants[0];
		return true;
	}
	return false;
}

bool UHB_SnapRegistry::GetSocketOccupants(const FHB_SnapSocketHandle& Handle, TArray<FPlacedObjectId>& OutOccupants) const
{
	OutOccupants.Reset();
	if (!Handle.IsValid()) return false;
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->OccupiedBy.IsValidIndex(Handle.SocketIndex)) return false;
	OutOccupants = Entry->OccupiedBy[Handle.SocketIndex].Occupants;
	return OutOccupants.Num() > 0;
}

bool UHB_SnapRegistry::GetSocketWorldTransform(const FHB_SnapSocketHandle& Handle, FTransform& OutWorldTransform) const
{
	OutWorldTransform = FTransform::Identity;
	if (!Handle.IsValid())
	{
		return false;
	}
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->SocketLocalDefs.IsValidIndex(Handle.SocketIndex))
	{
		return false;
	}
	const FHB_SnapSocket& Socket = Entry->SocketLocalDefs[Handle.SocketIndex];
	const FTransform SocketLocal(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector);
	OutWorldTransform = SocketLocal * Entry->OwnerTransform;
	return true;
}

bool UHB_SnapRegistry::GetSocketDefinition(const FHB_SnapSocketHandle& Handle, FHB_SnapSocket& OutSocket) const
{
	OutSocket = FHB_SnapSocket();
	if (!Handle.IsValid()) return false;
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->SocketLocalDefs.IsValidIndex(Handle.SocketIndex)) return false;
	OutSocket = Entry->SocketLocalDefs[Handle.SocketIndex];
	return true;
}

// ==================== 占位 ====================

bool UHB_SnapRegistry::IsSocketOccupied(const FHB_SnapSocketHandle& Handle) const
{
	if (!Handle.IsValid()) return false;
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->OccupiedBy.IsValidIndex(Handle.SocketIndex)) return false;
	return Entry->OccupiedBy[Handle.SocketIndex].Occupants.Num() > 0;
}

bool UHB_SnapRegistry::OccupySocket(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId)
{
	if (!Handle.IsValid() || !AttachedObjectId.IsValid()) return false;
	FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->OccupiedBy.IsValidIndex(Handle.SocketIndex)) return false;

	const bool bIsShared = Entry->SocketLocalDefs.IsValidIndex(Handle.SocketIndex) &&
		Entry->SocketLocalDefs[Handle.SocketIndex].OccupancyPolicy == EHB_SnapOccupancyPolicy::SharedMultiple;

	FHB_SnapSocketOccupants& Slot = Entry->OccupiedBy[Handle.SocketIndex];
	if (!bIsShared && Slot.Occupants.Num() > 0)
	{
		if (Slot.Occupants.Num() == 1 && Slot.Occupants[0].Value == AttachedObjectId.Value)
		{
			return true;
		}
		return false;
	}

	if (!Slot.Occupants.Contains(AttachedObjectId))
	{
		Slot.Occupants.Add(AttachedObjectId);
	}
	return true;
}

void UHB_SnapRegistry::RegisterPendingOccupancy(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId)
{
	if (!Handle.IsValid() || !AttachedObjectId.IsValid()) return;

	// 若 Provider 已在注册表中，直接尝试占用（无需排队）
	if (ProviderEntries.Contains(Handle.ProviderId))
	{
		OccupySocket(Handle, AttachedObjectId);
		return;
	}

	TArray<TPair<int32, FPlacedObjectId>>& PendingList = PendingOccupancies.FindOrAdd(Handle.ProviderId);
	const bool bAlreadyQueued = PendingList.ContainsByPredicate([&](const TPair<int32, FPlacedObjectId>& Item)
	{
		return Item.Key == Handle.SocketIndex && Item.Value == AttachedObjectId;
	});
	if (!bAlreadyQueued)
	{
		PendingList.Emplace(Handle.SocketIndex, AttachedObjectId);
	}
}

bool UHB_SnapRegistry::ReleaseSocket(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId)
{
	if (!Handle.IsValid()) return false;

	bool bRemovedPending = false;
	if (TArray<TPair<int32, FPlacedObjectId>>* PendingList = PendingOccupancies.Find(Handle.ProviderId))
	{
		const int32 Removed = PendingList->RemoveAll([&](const TPair<int32, FPlacedObjectId>& Item)
		{
			return Item.Key == Handle.SocketIndex && (!AttachedObjectId.IsValid() || Item.Value == AttachedObjectId);
		});
		if (Removed > 0) bRemovedPending = true;
		if (PendingList->IsEmpty()) PendingOccupancies.Remove(Handle.ProviderId);
	}

	FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->OccupiedBy.IsValidIndex(Handle.SocketIndex)) return bRemovedPending;

	FHB_SnapSocketOccupants& Slot = Entry->OccupiedBy[Handle.SocketIndex];
	if (Slot.Occupants.Num() == 0) return bRemovedPending;

	if (AttachedObjectId.IsValid())
	{
		return Slot.Occupants.Remove(AttachedObjectId) > 0 || bRemovedPending;
	}
	Slot.Occupants.Reset();
	return true;
}

void UHB_SnapRegistry::GetDirectAttachmentsByCategoryTags(
	const FGuid& ProviderId,
	const FGameplayTagContainer& AllowedCategoryTags,
	TArray<FPlacedObjectId>& OutAttached) const
{
	OutAttached.Reset();
	if (!ProviderId.IsValid()) return;

	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId);
	if (!Entry) return;

	for (int32 SocketIndex = 0; SocketIndex < Entry->SocketLocalDefs.Num(); ++SocketIndex)
	{
		const FHB_SnapSocket& Socket = Entry->SocketLocalDefs[SocketIndex];
		if (!AllowedCategoryTags.IsEmpty() && !AllowedCategoryTags.HasTagExact(Socket.CategoryTag)) continue;
		if (!Entry->OccupiedBy.IsValidIndex(SocketIndex)) continue;

		for (const FPlacedObjectId& Occupier : Entry->OccupiedBy[SocketIndex].Occupants)
		{
			if (Occupier.IsValid()) OutAttached.AddUnique(Occupier);
		}
	}
}

void UHB_SnapRegistry::GetAttachmentsOfProvider(const FGuid& ProviderId, TArray<FPlacedObjectId>& OutAttached) const
{
	OutAttached.Reset();
	if (!ProviderId.IsValid()) return;

	TSet<FGuid> Visited;
	TArray<FGuid> Queue;
	Visited.Add(ProviderId);
	Queue.Add(ProviderId);

	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Queue[Head]);
		if (!Entry) continue;
		for (const FHB_SnapSocketOccupants& Slot : Entry->OccupiedBy)
		{
			for (const FPlacedObjectId& Occupier : Slot.Occupants)
			{
				if (Occupier.IsValid() && !Visited.Contains(Occupier.Value))
				{
					Visited.Add(Occupier.Value);
					OutAttached.Add(Occupier);
					Queue.Add(Occupier.Value);
				}
			}
		}
	}
}

AActor* UHB_SnapRegistry::GetProviderOwnerActor(const FGuid& ProviderId) const
{
	if (const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId))
	{
		return Entry->OwnerActor.Get();
	}
	return nullptr;
}

bool UHB_SnapRegistry::TryGetProviderTransform(const FGuid& ProviderId, FTransform& OutTransform) const
{
	if (const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId))
	{
		OutTransform = Entry->OwnerTransform;
		return true;
	}
	return false;
}

bool UHB_SnapRegistry::ReleaseSocketByAttachment(const FGuid& ProviderId, const FPlacedObjectId& AttachedObjectId)
{
	if (!AttachedObjectId.IsValid()) return false;
	FHB_SnapProviderEntry* Entry = ProviderEntries.Find(ProviderId);
	if (!Entry) return false;

	bool bAnyReleased = false;
	for (FHB_SnapSocketOccupants& Slot : Entry->OccupiedBy)
	{
		if (Slot.Occupants.Remove(AttachedObjectId) > 0)
		{
			bAnyReleased = true;
		}
	}
	return bAnyReleased;
}

bool UHB_SnapRegistry::ReleaseAttachment(const FPlacedObjectId& AttachedObjectId)
{
	if (!AttachedObjectId.IsValid()) return false;
	bool bAnyReleased = false;
	for (auto& Pair : ProviderEntries)
	{
		for (FHB_SnapSocketOccupants& Slot : Pair.Value.OccupiedBy)
		{
			if (Slot.Occupants.Remove(AttachedObjectId) > 0)
			{
				bAnyReleased = true;
			}
		}
	}
	for (auto It = PendingOccupancies.CreateIterator(); It; ++It)
	{
		const int32 Removed = It.Value().RemoveAll([&](const TPair<int32, FPlacedObjectId>& Item)
		{
			return Item.Value == AttachedObjectId;
		});
		if (Removed > 0) bAnyReleased = true;
		if (It.Value().IsEmpty()) It.RemoveCurrent();
	}
	return bAnyReleased;
}

bool UHB_SnapRegistry::TryAcquireSocketLock(const FHB_SnapSocketHandle& Handle, const FGuid& LockOwnerId, float LockDurationSeconds)
{
	if (!Handle.IsValid() || !LockOwnerId.IsValid()) return false;
	FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry || !Entry->SocketLocalDefs.IsValidIndex(Handle.SocketIndex)) return false;

	const FDateTime Now = FDateTime::UtcNow();
	if (const FDateTime* LockExp = Entry->SocketLocks.Find(Handle.SocketIndex))
	{
		if (*LockExp > Now)
		{
			const FGuid* Owner = Entry->SocketLockOwners.Find(Handle.SocketIndex);
			if (Owner && *Owner != LockOwnerId) return false;
		}
	}

	Entry->SocketLocks.Add(Handle.SocketIndex, Now + FTimespan::FromSeconds(FMath::Max(0.1f, LockDurationSeconds)));
	Entry->SocketLockOwners.Add(Handle.SocketIndex, LockOwnerId);
	return true;
}

bool UHB_SnapRegistry::ReleaseSocketLock(const FHB_SnapSocketHandle& Handle, const FGuid& LockOwnerId)
{
	if (!Handle.IsValid()) return false;
	FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry) return false;

	if (LockOwnerId.IsValid())
	{
		const FGuid* Owner = Entry->SocketLockOwners.Find(Handle.SocketIndex);
		if (Owner && *Owner != LockOwnerId) return false;
	}

	Entry->SocketLocks.Remove(Handle.SocketIndex);
	Entry->SocketLockOwners.Remove(Handle.SocketIndex);
	return true;
}

bool UHB_SnapRegistry::IsSocketLocked(const FHB_SnapSocketHandle& Handle, const FGuid& IgnoredOwnerId) const
{
	if (!Handle.IsValid()) return false;
	const FHB_SnapProviderEntry* Entry = ProviderEntries.Find(Handle.ProviderId);
	if (!Entry) return false;

	if (const FDateTime* LockExp = Entry->SocketLocks.Find(Handle.SocketIndex))
	{
		if (*LockExp > FDateTime::UtcNow())
		{
			if (IgnoredOwnerId.IsValid())
			{
				const FGuid* Owner = Entry->SocketLockOwners.Find(Handle.SocketIndex);
				if (Owner && *Owner == IgnoredOwnerId) return false;
			}
			return true;
		}
	}
	return false;
}

void UHB_SnapRegistry::QuerySnapCandidates(const FHB_SnapQuery& Query, TArray<FHB_SnapCandidate>& OutCandidates) const
{
	QuerySnapCandidatesPure(Query, ProviderEntries, OutCandidates);
}

void UHB_SnapRegistry::QuerySnapCandidatesPure(
	const FHB_SnapQuery& Query,
	const TMap<FGuid, FHB_SnapProviderEntry>& InProviders,
	TArray<FHB_SnapCandidate>& OutCandidates)
{
	OutCandidates.Reset();
	const FVector RequiredDirVec = HB_AttachDirectionToWorldVector(Query.RequiredDirection, Query.QueryRotation);
	const FVector ExpectedSocketNormal = -RequiredDirVec;
	const FDateTime Now = FDateTime::UtcNow();

	for (const TPair<FGuid, FHB_SnapProviderEntry>& Pair : InProviders)
	{
		if (Query.IgnoredProviderId.IsValid() && Pair.Key == Query.IgnoredProviderId) continue;
		const FHB_SnapProviderEntry& Entry = Pair.Value;

		// MaxSocketRadius 粗裁剪（仅对已建立缓存的 Provider 生效，兼容单测手工构造未缓存 Entry）
		if (Query.MaxSearchDistance > 0.f && Entry.CachedSocketWorldTransforms.Num() == Entry.SocketLocalDefs.Num())
		{
			const double ProviderDistSq = FVector::DistSquared(Entry.OwnerTransform.GetLocation(), Query.QueryLocation);
			const double CombinedRadius = static_cast<double>(Query.MaxSearchDistance) + static_cast<double>(Entry.MaxSocketRadius) + 10.0;
			if (ProviderDistSq > CombinedRadius * CombinedRadius) continue;
		}

		for (int32 SocketIndex = 0; SocketIndex < Entry.SocketLocalDefs.Num(); ++SocketIndex)
		{
			const FHB_SnapSocket& Socket = Entry.SocketLocalDefs[SocketIndex];

			FHB_SnapCandidate Candidate;
			Candidate.Handle.ProviderId = Pair.Key;
			Candidate.Handle.SocketIndex = SocketIndex;
			Candidate.SocketId = Socket.SocketId.IsNone() ? FName(*FString::Printf(TEXT("Socket_%d"), SocketIndex)) : Socket.SocketId;
			Candidate.Priority = Socket.Priority;
			Candidate.OccupancyPolicy = Socket.OccupancyPolicy;

			const FTransform& SocketWorld = Entry.CachedSocketWorldTransforms.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldTransforms[SocketIndex]
				: (FTransform(Socket.LocalRotation, Socket.LocalOffset, FVector::OneVector) * Entry.OwnerTransform);
			Candidate.WorldTransform = SocketWorld;

			if (Socket.OccupancyPolicy != EHB_SnapOccupancyPolicy::SharedMultiple
				&& Entry.OccupiedBy.IsValidIndex(SocketIndex)
				&& Entry.OccupiedBy[SocketIndex].Occupants.Num() > 0)
			{
				Candidate.bIsOccupied = true;
				if (Query.AllowedAttacherId.IsValid() && Entry.OccupiedBy[SocketIndex].Occupants.Contains(Query.AllowedAttacherId))
				{
					Candidate.bIsOccupied = false;
				}
			}

			if (const FDateTime* LockExp = Entry.SocketLocks.Find(SocketIndex))
			{
				if (*LockExp > Now)
				{
					const FGuid* LockOwner = Entry.SocketLockOwners.Find(SocketIndex);
					const bool bOwnedBySelf = Query.AllowedAttacherId.IsValid() && LockOwner && (*LockOwner == Query.AllowedAttacherId.Value);
					if (!bOwnedBySelf)
					{
						Candidate.bIsLocked = true;
					}
				}
			}

			Candidate.Distance = FVector::Dist(Candidate.WorldTransform.GetLocation(), Query.QueryLocation);
			const FVector SocketWorldNormal = Entry.CachedSocketWorldNormals.IsValidIndex(SocketIndex)
				? Entry.CachedSocketWorldNormals[SocketIndex]
				: ComputeSocketWorldSurfaceNormal(Socket, Entry.OwnerTransform, Candidate.WorldTransform);
			if (Query.RequiredDirection == EHB_AttachDirection::Any)
			{
				Candidate.AngleDeviation = 0.f;
			}
			else if (Query.RequiredDirection == EHB_AttachDirection::AnyHorizontal)
			{
				Candidate.AngleDeviation = FMath::Abs(SocketWorldNormal.Z) <= 0.35f ? 0.f : 90.f;
			}
			else
			{
				const float Dot = FMath::Clamp(FVector::DotProduct(SocketWorldNormal, ExpectedSocketNormal), -1.f, 1.f);
				Candidate.AngleDeviation = FMath::RadiansToDegrees(FMath::Acos(Dot));
			}

			bool bValid = true;
			if (!Query.RequiredCategoryTag.IsValid())
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "TagMissing", "Required category tag is empty");
			}
			else if (!MatchesSocketCategoryTag(Socket.CategoryTag, Query.RequiredCategoryTag))
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "TagMismatch", "Category tag mismatch");
			}
			else if (Query.bRequireFree && (Candidate.bIsOccupied || Candidate.bIsLocked))
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "OccupiedOrLocked", "Socket is occupied or locked");
			}
			else if (Query.MaxSearchDistance > 0.f && Candidate.Distance > Query.MaxSearchDistance)
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "DistanceExceeded", "Distance exceeds search threshold");
			}
			else if (Candidate.AngleDeviation > Query.MaxAngleDeviationDegrees)
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "AngleDeviation", "Angle deviation exceeds threshold");
			}
			else if (Socket.MaxChainDepth > 0 && Query.CurrentChainDepth >= Socket.MaxChainDepth)
			{
				bValid = false;
				Candidate.RejectionReason = NSLOCTEXT("HB_SnapRegistry", "ChainDepthExceeded", "Max attachment chain depth exceeded");
			}

			Candidate.bIsValid = bValid;
			OutCandidates.Add(Candidate);
		}
	}

	// 量化角度 (0.5 deg 桶) 与距离 (1 cm 桶) 以满足严格弱序，避免 Algo::IntroSort UB；
	// 末尾使用 LexicalLess / ProviderId / SocketIndex 实现跨端确定性决胜 (P1-10)。
	OutCandidates.Sort([](const FHB_SnapCandidate& A, const FHB_SnapCandidate& B)
	{
		if (A.bIsValid != B.bIsValid) return A.bIsValid > B.bIsValid;
		if (A.bIsOccupied != B.bIsOccupied) return !A.bIsOccupied;
		if (A.bIsLocked != B.bIsLocked) return !A.bIsLocked;
		if (A.Priority != B.Priority) return A.Priority > B.Priority;

		const int32 AngleBucketA = FMath::RoundToInt(A.AngleDeviation * 2.0f);
		const int32 AngleBucketB = FMath::RoundToInt(B.AngleDeviation * 2.0f);
		if (AngleBucketA != AngleBucketB) return AngleBucketA < AngleBucketB;

		const int32 DistBucketA = FMath::RoundToInt(A.Distance);
		const int32 DistBucketB = FMath::RoundToInt(B.Distance);
		if (DistBucketA != DistBucketB) return DistBucketA < DistBucketB;

		if (A.SocketId != B.SocketId) return A.SocketId.LexicalLess(B.SocketId);
		if (A.Handle.ProviderId != B.Handle.ProviderId) return CompareGuidLess(A.Handle.ProviderId, B.Handle.ProviderId);
		return A.Handle.SocketIndex < B.Handle.SocketIndex;
	});
}
