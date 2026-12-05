// Copyright Epic Games, Inc. All Rights Reserved.

#include "SaveGame/HB_SaveRecovery.h"

#include "HomelandBuilderLog.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Containers/StringConv.h"
#include "Misc/Crc.h"

namespace
{
	bool ValidateHBS1RuntimeState(const TArray<uint8>& Bytes)
	{
		constexpr int32 HeaderSize = 4 + 1 + sizeof(int32) + sizeof(uint16);
		if (Bytes.Num() < HeaderSize) return false;

		int32 FertDays = 0;
		FMemory::Memcpy(&FertDays, Bytes.GetData() + 5, sizeof(int32));
		if (FertDays < 0 || FertDays > 100000) return false;

		uint16 TagLen = 0;
		FMemory::Memcpy(&TagLen, Bytes.GetData() + 5 + sizeof(int32), sizeof(uint16));
		if (TagLen > 512) return false;
		if (HeaderSize + static_cast<int32>(TagLen) != Bytes.Num()) return false;

		return true;
	}
}

uint32 FHB_SaveRecovery::ComputeParcelEntryChecksum(const FHB_ParcelSaveEntry& Entry)
{
	uint32 Crc = 0u;
	auto FeedUInt32 = [&Crc](uint32 Value)
	{
		const uint8 Bytes[4] = {
			static_cast<uint8>(Value & 0xFFu),
			static_cast<uint8>((Value >> 8) & 0xFFu),
			static_cast<uint8>((Value >> 16) & 0xFFu),
			static_cast<uint8>((Value >> 24) & 0xFFu)
		};
		Crc = FCrc::MemCrc32(Bytes, 4, Crc);
	};
	auto FeedGuid = [&FeedUInt32](const FGuid& Guid)
	{
		FeedUInt32(Guid.A);
		FeedUInt32(Guid.B);
		FeedUInt32(Guid.C);
		FeedUInt32(Guid.D);
	};
	auto FeedStringUtf8 = [&Crc, &FeedUInt32](const FString& Str)
	{
		const FString Lower = Str.ToLower();
		FTCHARToUTF8 Utf8(*Lower);
		const int32 Len = Utf8.Length();
		FeedUInt32(static_cast<uint32>(Len));
		if (Len > 0) Crc = FCrc::MemCrc32(Utf8.Get(), Len, Crc);
	};

	FeedGuid(Entry.ParcelId.Value);
	FeedUInt32(static_cast<uint32>(Entry.BudgetTotal));
	FeedUInt32(static_cast<uint32>(Entry.BudgetRemaining));
	FeedUInt32(static_cast<uint32>(Entry.LayoutRevision));

	TArray<FString> SortedTagStrings;
	SortedTagStrings.Reserve(Entry.RuntimeTags.Num());
	for (const FGameplayTag& Tag : Entry.RuntimeTags)
	{
		if (Tag.IsValid()) SortedTagStrings.Add(Tag.ToString().ToLower());
	}
	SortedTagStrings.Sort();
	FeedUInt32(static_cast<uint32>(SortedTagStrings.Num()));
	for (const FString& TagStr : SortedTagStrings)
	{
		FeedStringUtf8(TagStr);
	}

	FBuildLayoutState TempLayout;
	TempLayout.ParcelId = Entry.ParcelId;
	TempLayout.Revision = Entry.LayoutRevision;
	TempLayout.PlacedObjects = Entry.PlacedObjects;
	Crc = TempLayout.CalculateLayoutCrc32(Crc);

	// 0 is reserved to indicate a legacy save without checksum.
	return Crc == 0u ? 1u : Crc;
}

bool FHB_SaveRecovery::SanitizeParcelSaveEntry(
	FHB_ParcelSaveEntry& InOutEntry,
	FHB_CorruptionReport& OutReport)
{
	OutReport.ParcelId = InOutEntry.ParcelId;
	OutReport.TotalRecordsInspected = InOutEntry.PlacedObjects.Num();

	// 0. 钳位地皮级非负预算与修订号
	if (InOutEntry.BudgetTotal < 0)
	{
		InOutEntry.BudgetTotal = 0;
		OutReport.IssuesLog.Add(TEXT("Clamped negative BudgetTotal to 0"));
	}
	if (InOutEntry.BudgetRemaining < 0)
	{
		InOutEntry.BudgetRemaining = 0;
		OutReport.IssuesLog.Add(TEXT("Clamped negative BudgetRemaining to 0"));
	}
	if (InOutEntry.BudgetTotal > 0 && InOutEntry.BudgetRemaining > InOutEntry.BudgetTotal)
	{
		InOutEntry.BudgetRemaining = InOutEntry.BudgetTotal;
		OutReport.IssuesLog.Add(TEXT("Clamped BudgetRemaining to BudgetTotal"));
	}
	if (InOutEntry.LayoutRevision < 0)
	{
		InOutEntry.LayoutRevision = 0;
		OutReport.IssuesLog.Add(TEXT("Clamped negative LayoutRevision to 0"));
	}

	TSet<FGuid> SeenObjectIds;
	TMap<FGuid, TArray<FGuid>> DuplicateIdCandidates;
	TArray<FPlacedObjectRecord> CleanedRecords;
	CleanedRecords.Reserve(InOutEntry.PlacedObjects.Num());

	for (FPlacedObjectRecord& Record : InOutEntry.PlacedObjects)
	{
		// 1. 检查 AssetId
		if (!Record.AssetId.IsValid())
		{
			OutReport.UnresolvedAssetIdsDropped++;
			OutReport.CorruptedRecordsSkipped++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Dropped record with invalid AssetId on Parcel %s"), *InOutEntry.ParcelId.Value.ToString()));
			continue;
		}

		// 2. 检查并修复 Transform (NaN/Inf 与极端越界坐标/缩放)
		if (Record.Transform.Location.ContainsNaN() ||
			!FMath::IsFinite(Record.Transform.Location.X) ||
			!FMath::IsFinite(Record.Transform.Location.Y) ||
			!FMath::IsFinite(Record.Transform.Location.Z))
		{
			Record.Transform.Location = FVector::ZeroVector;
			OutReport.InvalidTransformsRepaired++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Repaired NaN/Inf Location for Object %s"), *Record.ObjectId.Value.ToString()));
		}

		const FVector& Loc = Record.Transform.Location;
		if (FMath::Abs(Loc.X) > HB_WireLimits::MaxValidCoordinateExtent ||
			FMath::Abs(Loc.Y) > HB_WireLimits::MaxValidCoordinateExtent ||
			FMath::Abs(Loc.Z) > HB_WireLimits::MaxValidCoordinateExtent)
		{
			OutReport.CorruptedRecordsSkipped++;
			OutReport.IssuesLog.Add(FString::Printf(
				TEXT("Dropped out-of-bounds Location (%.1f, %.1f, %.1f) for Object %s"),
				Loc.X, Loc.Y, Loc.Z, *Record.ObjectId.Value.ToString()));
			continue;
		}

		if (Record.Transform.Rotation.ContainsNaN() ||
			!FMath::IsFinite(Record.Transform.Rotation.Pitch) ||
			!FMath::IsFinite(Record.Transform.Rotation.Yaw) ||
			!FMath::IsFinite(Record.Transform.Rotation.Roll))
		{
			Record.Transform.Rotation = FRotator::ZeroRotator;
			OutReport.InvalidTransformsRepaired++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Repaired NaN Rotation for Object %s"), *Record.ObjectId.Value.ToString()));
		}
		else
		{
			Record.Transform.Rotation.Normalize();
		}

		const FVector& Scale = Record.Transform.Scale3D;
		const bool bScaleInvalid = Scale.ContainsNaN() ||
			!FMath::IsFinite(Scale.X) || !FMath::IsFinite(Scale.Y) || !FMath::IsFinite(Scale.Z) ||
			Scale.X <= 0.0 || Scale.Y <= 0.0 || Scale.Z <= 0.0 ||
			Scale.IsNearlyZero();
		if (bScaleInvalid)
		{
			Record.Transform.Scale3D = FVector::OneVector;
			OutReport.InvalidTransformsRepaired++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Repaired invalid Scale3D for Object %s"), *Record.ObjectId.Value.ToString()));
		}
		else if (Scale.X < HB_WireLimits::MinValidScaleComponent || Scale.X > 100.0 ||
			Scale.Y < HB_WireLimits::MinValidScaleComponent || Scale.Y > 100.0 ||
			Scale.Z < HB_WireLimits::MinValidScaleComponent || Scale.Z > 100.0)
		{
			Record.Transform.Scale3D.X = FMath::Clamp(Scale.X, HB_WireLimits::MinValidScaleComponent, 100.0);
			Record.Transform.Scale3D.Y = FMath::Clamp(Scale.Y, HB_WireLimits::MinValidScaleComponent, 100.0);
			Record.Transform.Scale3D.Z = FMath::Clamp(Scale.Z, HB_WireLimits::MinValidScaleComponent, 100.0);
			OutReport.InvalidTransformsRepaired++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Clamped extreme Scale3D for Object %s"), *Record.ObjectId.Value.ToString()));
		}

		// 3. 校验并清理损坏/超长 RuntimeState
		if (Record.RuntimeState.Num() > HB_WireLimits::MaxRuntimeStateBytes)
		{
			OutReport.IssuesLog.Add(FString::Printf(
				TEXT("Cleared oversized RuntimeState (%d bytes) for Object %s"),
				Record.RuntimeState.Num(), *Record.ObjectId.Value.ToString()));
			Record.RuntimeState.Reset();
		}
		else if (Record.RuntimeState.Num() >= 4 &&
			Record.RuntimeState[0] == static_cast<uint8>('H') &&
			Record.RuntimeState[1] == static_cast<uint8>('B') &&
			Record.RuntimeState[2] == static_cast<uint8>('S') &&
			Record.RuntimeState[3] == static_cast<uint8>('1'))
		{
			if (!ValidateHBS1RuntimeState(Record.RuntimeState))
			{
				OutReport.IssuesLog.Add(FString::Printf(
					TEXT("Cleared malformed HBS1 RuntimeState (%d bytes) for Object %s"),
					Record.RuntimeState.Num(), *Record.ObjectId.Value.ToString()));
				Record.RuntimeState.Reset();
			}
		}

		// 4. 校正 ParcelId 与非负 Revision
		if (InOutEntry.ParcelId.IsValid() && (!Record.ParcelId.IsValid() || Record.ParcelId.Value != InOutEntry.ParcelId.Value))
		{
			Record.ParcelId = InOutEntry.ParcelId;
		}
		if (Record.Revision < 0)
		{
			Record.Revision = 0;
		}

		// 5. 检查 ObjectId 唯一性并记录重复重映射候选
		if (!Record.ObjectId.IsValid())
		{
			Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			OutReport.DuplicateObjectIdsRepaired++;
			OutReport.IssuesLog.Add(TEXT("Generated new ObjectId for invalid empty GUID record"));
		}
		else if (SeenObjectIds.Contains(Record.ObjectId.Value))
		{
			const FGuid OldId = Record.ObjectId.Value;
			Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			TArray<FGuid>& Candidates = DuplicateIdCandidates.FindOrAdd(OldId);
			if (Candidates.Num() == 0) Candidates.Add(OldId);
			Candidates.Add(Record.ObjectId.Value);
			OutReport.DuplicateObjectIdsRepaired++;
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Repaired duplicate ObjectId %s -> new %s"), *OldId.ToString(), *Record.ObjectId.Value.ToString()));
		}

		SeenObjectIds.Add(Record.ObjectId.Value);
		CleanedRecords.Add(Record);
	}

	// 6. 建立索引、传播重复 ObjectId 重映射到子物体并清理悬空 ProviderId
	TMap<FGuid, int32> IdToIndex;
	IdToIndex.Reserve(CleanedRecords.Num());
	for (int32 Index = 0; Index < CleanedRecords.Num(); ++Index)
	{
		IdToIndex.Add(CleanedRecords[Index].ObjectId.Value, Index);
	}

	for (FPlacedObjectRecord& Record : CleanedRecords)
	{
		FHB_SnapSocketHandle& Handle = Record.AttachedSocketHandle;
		if (!Handle.ProviderId.IsValid() && Handle.SocketIndex == INDEX_NONE) continue;

		if (!Handle.ProviderId.IsValid() || Handle.SocketIndex < 0)
		{
			Handle = FHB_SnapSocketHandle();
			OutReport.IssuesLog.Add(FString::Printf(TEXT("Cleared malformed AttachedSocketHandle on Object %s"), *Record.ObjectId.Value.ToString()));
			continue;
		}

		if (const TArray<FGuid>* RemapCandidates = DuplicateIdCandidates.Find(Handle.ProviderId))
		{
			FGuid BestCandidateId;
			double BestDistSq = TNumericLimits<double>::Max();
			for (const FGuid& CandidateId : *RemapCandidates)
			{
				if (CandidateId == Record.ObjectId.Value) continue;
				if (const int32* CandIndex = IdToIndex.Find(CandidateId))
				{
					const double DistSq = FVector::DistSquared(Record.Transform.Location, CleanedRecords[*CandIndex].Transform.Location);
					if (DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						BestCandidateId = CandidateId;
					}
				}
			}
			if (BestCandidateId.IsValid() && BestCandidateId != Handle.ProviderId)
			{
				OutReport.IssuesLog.Add(FString::Printf(
					TEXT("Remapped child Object %s AttachedSocketHandle.ProviderId %s -> %s"),
					*Record.ObjectId.Value.ToString(), *Handle.ProviderId.ToString(), *BestCandidateId.ToString()));
				Handle.ProviderId = BestCandidateId;
			}
		}

		if (Handle.ProviderId == Record.ObjectId.Value || !IdToIndex.Contains(Handle.ProviderId))
		{
			OutReport.IssuesLog.Add(FString::Printf(
				TEXT("Cleared dangling/self AttachedSocketHandle.ProviderId %s on Object %s"),
				*Handle.ProviderId.ToString(), *Record.ObjectId.Value.ToString()));
			Handle = FHB_SnapSocketHandle();
		}
	}

	// 7. 检测并打破任意长度吸附依赖环
	for (int32 StartIdx = 0; StartIdx < CleanedRecords.Num(); ++StartIdx)
	{
		if (!CleanedRecords[StartIdx].AttachedSocketHandle.IsValid()) continue;

		TSet<int32> PathVisited;
		int32 CurIdx = StartIdx;
		while (CurIdx != INDEX_NONE && CleanedRecords[CurIdx].AttachedSocketHandle.IsValid())
		{
			PathVisited.Add(CurIdx);
			const int32* NextIdxPtr = IdToIndex.Find(CleanedRecords[CurIdx].AttachedSocketHandle.ProviderId);
			if (!NextIdxPtr)
			{
				CleanedRecords[CurIdx].AttachedSocketHandle = FHB_SnapSocketHandle();
				break;
			}
			const int32 NextIdx = *NextIdxPtr;
			if (PathVisited.Contains(NextIdx))
			{
				OutReport.IssuesLog.Add(FString::Printf(
					TEXT("Broke attachment cycle at Object %s -> Provider %s"),
					*CleanedRecords[CurIdx].ObjectId.Value.ToString(),
					*CleanedRecords[CurIdx].AttachedSocketHandle.ProviderId.ToString()));
				CleanedRecords[CurIdx].AttachedSocketHandle = FHB_SnapSocketHandle();
				break;
			}
			CurIdx = NextIdx;
		}
	}

	InOutEntry.PlacedObjects = MoveTemp(CleanedRecords);
	if (InOutEntry.LayoutChecksum != 0u)
	{
		InOutEntry.LayoutChecksum = ComputeParcelEntryChecksum(InOutEntry);
	}
	return true;
}

bool FHB_SaveRecovery::RebuildPresentationForParcel(
	AParcelRuntimeActor* ParcelActor,
	UHB_LayoutPresentationSubsystem* PresentationSubsystem)
{
	if (!ParcelActor || !PresentationSubsystem) return false;

	const FParcelDefinition Def = ParcelActor->GetParcelDefinition();
	if (!Def.ParcelId.IsValid()) return false;

	const FBuildLayoutState LayoutState = ParcelActor->GetLayoutState();
	PresentationSubsystem->RebuildLayoutPresentation(Def.ParcelId, LayoutState);
	return true;
}
