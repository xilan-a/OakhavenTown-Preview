// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HB_BuildCommandTypes.h"
#include "Containers/StringConv.h"
#include "Misc/Crc.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_LayoutTypes.generated.h"

namespace HB_PlacedObjectFlags
{
	static constexpr uint8 None = 0;
	static constexpr uint8 SystemPlaced = 1 << 0;
	static constexpr uint8 ConsumedParcelBudget = 1 << 1;
}

namespace HB_WireLimits
{
	static constexpr int32 MaxCascadeChildren = 32;
	static constexpr int32 MaxRuntimeStateBytes = 4096;
	static constexpr double MinValidScaleComponent = 0.01;
	static constexpr double MaxValidScaleComponent = 10.0;
	static constexpr double MaxValidCoordinateExtent = 1000000.0;
	static constexpr int32 MinAdvanceDays = 1;
	static constexpr int32 MaxAdvanceDays = 30;
}

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FPlacedObjectRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体所在的地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本物体的唯一 Id（在地皮内唯一，存档/网络同步以此匹配）。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="使用的资产 PrimaryAssetId（指向 UBuildingAssetDefinition）。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="放置后的世界 Transform（紧凑结构，位置/旋转/缩放）。"))
	FBuildTransform Transform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="选用的变体位掩码（按位 OR 多个变体）。"))
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="权威标志位（见 HB_PlacedObjectFlags：SystemPlaced / ConsumedParcelBudget）。"))
	uint8 Flags = HB_PlacedObjectFlags::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本物体的修订号，每次变更（如切变体、位置改）后自增。"))
	int32 Revision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="Actor 模式资产可携带的运行时自定义状态（不透明字节流）。客户端 Spawn Actor 后通过 IHB_PlacedActorInterface 注入；Actor 通过 RPC 上报回服务端，进入存档与同步。空表示无状态。"))
	TArray<uint8> RuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(ToolTip="吸附到的父插槽句柄（若未吸附则 IsValid() == false）。"))
	FHB_SnapSocketHandle AttachedSocketHandle;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);

	bool IsValid() const
	{
		return ParcelId.IsValid() && ObjectId.IsValid();
	}

	int32 GetObjectRevision() const { return Revision; }
};

template<>
struct TStructOpsTypeTraits<FPlacedObjectRecord> : public TStructOpsTypeTraitsBase2<FPlacedObjectRecord>
{
	enum
	{
		WithNetSerializer = true
	};
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildLayoutState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本布局所属的地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="布局整体修订号（任意已放置物体变更都会自增）。客户端预测/服务器权威使用。"))
	int32 Revision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本地皮上所有已放置物体的快照列表。"))
	TArray<FPlacedObjectRecord> PlacedObjects;

	uint32 CalculateLayoutCrc32(uint32 InitialCrc = 0u) const
	{
		uint32 Crc = InitialCrc;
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
		auto FeedUInt64 = [&FeedUInt32](uint64 Value)
		{
			FeedUInt32(static_cast<uint32>(Value & 0xFFFFFFFFull));
			FeedUInt32(static_cast<uint32>((Value >> 32) & 0xFFFFFFFFull));
		};
		auto FeedDouble = [&FeedUInt64](double Value)
		{
			const double Normalized = (Value == 0.0) ? 0.0 : Value;
			uint64 Bits = 0;
			FMemory::Memcpy(&Bits, &Normalized, sizeof(uint64));
			FeedUInt64(Bits);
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

		FeedGuid(ParcelId.Value);
		FeedUInt32(static_cast<uint32>(Revision));
		FeedUInt32(static_cast<uint32>(PlacedObjects.Num()));

		for (const FPlacedObjectRecord& Record : PlacedObjects)
		{
			FeedGuid(Record.ParcelId.Value);
			FeedGuid(Record.ObjectId.Value);
			FeedStringUtf8(Record.AssetId.PrimaryAssetType.GetName().ToString());
			FeedStringUtf8(Record.AssetId.PrimaryAssetName.ToString());
			FeedDouble(Record.Transform.Location.X);
			FeedDouble(Record.Transform.Location.Y);
			FeedDouble(Record.Transform.Location.Z);
			FeedDouble(Record.Transform.Rotation.Pitch);
			FeedDouble(Record.Transform.Rotation.Yaw);
			FeedDouble(Record.Transform.Rotation.Roll);
			FeedDouble(Record.Transform.Scale3D.X);
			FeedDouble(Record.Transform.Scale3D.Y);
			FeedDouble(Record.Transform.Scale3D.Z);
			FeedUInt32(static_cast<uint32>(Record.VariantBits));
			Crc = FCrc::MemCrc32(&Record.Flags, 1, Crc);
			FeedUInt32(static_cast<uint32>(Record.Revision));
			FeedUInt32(static_cast<uint32>(Record.RuntimeState.Num()));
			if (Record.RuntimeState.Num() > 0)
			{
				Crc = FCrc::MemCrc32(Record.RuntimeState.GetData(), Record.RuntimeState.Num(), Crc);
			}
			FeedGuid(Record.AttachedSocketHandle.ProviderId);
			FeedUInt32(static_cast<uint32>(Record.AttachedSocketHandle.SocketIndex));
		}

		return Crc;
	}

	int64 CalculateLayoutHash() const
	{
		const uint32 Low = CalculateLayoutCrc32(0u);
		const uint32 High = CalculateLayoutCrc32(0x9E3779B9u);
		return static_cast<int64>((static_cast<uint64>(High) << 32) | static_cast<uint64>(Low));
	}

	FPlacedObjectRecord* FindMutable(const FPlacedObjectId& ObjectId)
	{
		return PlacedObjects.FindByPredicate(
			[ObjectId](const FPlacedObjectRecord& Record)
			{
				return Record.ObjectId.Value == ObjectId.Value;
			});
	}

	const FPlacedObjectRecord* Find(const FPlacedObjectId& ObjectId) const
	{
		return PlacedObjects.FindByPredicate(
			[ObjectId](const FPlacedObjectRecord& Record)
			{
				return Record.ObjectId.Value == ObjectId.Value;
			});
	}

	bool AddPlacedObject(const FPlacedObjectRecord& Record)
	{
		if (!Record.IsValid() || Find(Record.ObjectId))
		{
			return false;
		}

		if (!ParcelId.IsValid())
		{
			ParcelId = Record.ParcelId;
		}

		if (Record.ParcelId.IsValid() && ParcelId.IsValid() && Record.ParcelId.Value != ParcelId.Value)
		{
			return false;
		}

		FPlacedObjectRecord StoredRecord = Record;
		StoredRecord.Revision = ++Revision;
		PlacedObjects.Add(StoredRecord);
		return true;
	}

	bool RemovePlacedObject(const FPlacedObjectId& ObjectId, FPlacedObjectRecord* OutRemovedRecord = nullptr)
	{
		const int32 Index = PlacedObjects.IndexOfByPredicate(
			[ObjectId](const FPlacedObjectRecord& Record)
			{
				return Record.ObjectId.Value == ObjectId.Value;
			});

		if (Index == INDEX_NONE)
		{
			return false;
		}

		if (OutRemovedRecord)
		{
			*OutRemovedRecord = PlacedObjects[Index];
		}

		PlacedObjects.RemoveAt(Index);
		++Revision;
		return true;
	}

	bool ChangeVariant(const FPlacedObjectId& ObjectId, int32 NewVariantBits, FPlacedObjectRecord* OutPreviousRecord = nullptr)
	{
		FPlacedObjectRecord* Record = FindMutable(ObjectId);
		if (!Record)
		{
			return false;
		}

		if (OutPreviousRecord)
		{
			*OutPreviousRecord = *Record;
		}

		Record->VariantBits = NewVariantBits;
		Record->Revision = ++Revision;
		return true;
	}
};

/**
 * 布局变更差分记录 (HB-WP2.2)
 * 用于撤销（Undo）、重做（Redo）与差分状态更新。
 * 遵循严格保持 FPlacedObjectId 恒定契约，禁止通过“删除后重建”破坏对象标识与领域状态绑定。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_LayoutDelta
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	int32 BeforeRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	int32 AfterRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> AddedObjects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> RemovedObjects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> ModifiedPreviousObjects;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	TArray<FPlacedObjectRecord> ModifiedCurrentObjects;

	bool IsEmpty() const
	{
		return AddedObjects.IsEmpty() && RemovedObjects.IsEmpty() && ModifiedPreviousObjects.IsEmpty();
	}

	static FHB_LayoutDelta ComputeDelta(const FBuildLayoutState& Before, const FBuildLayoutState& After, const FHB_BuildCommandId& InCommandId = FHB_BuildCommandId())
	{
		FHB_LayoutDelta Delta;
		Delta.CommandId = InCommandId;
		Delta.ParcelId = Before.ParcelId.IsValid() ? Before.ParcelId : After.ParcelId;
		Delta.BeforeRevision = Before.Revision;
		Delta.AfterRevision = After.Revision;

		for (const FPlacedObjectRecord& AfterRec : After.PlacedObjects)
		{
			const FPlacedObjectRecord* BeforeRec = Before.Find(AfterRec.ObjectId);
			if (!BeforeRec)
			{
				Delta.AddedObjects.Add(AfterRec);
			}
			else if (BeforeRec->VariantBits != AfterRec.VariantBits ||
				BeforeRec->Flags != AfterRec.Flags ||
				BeforeRec->Transform.Location != AfterRec.Transform.Location ||
				BeforeRec->Transform.Rotation != AfterRec.Transform.Rotation ||
				BeforeRec->Transform.Scale3D != AfterRec.Transform.Scale3D ||
				BeforeRec->RuntimeState != AfterRec.RuntimeState ||
				BeforeRec->AttachedSocketHandle != AfterRec.AttachedSocketHandle)
			{
				Delta.ModifiedPreviousObjects.Add(*BeforeRec);
				Delta.ModifiedCurrentObjects.Add(AfterRec);
			}
		}

		for (const FPlacedObjectRecord& BeforeRec : Before.PlacedObjects)
		{
			if (!After.Find(BeforeRec.ObjectId)) Delta.RemovedObjects.Add(BeforeRec);
		}

		return Delta;
	}

	bool ApplyUndo(FBuildLayoutState& OutState) const
	{
		for (const FPlacedObjectRecord& Added : AddedObjects)
		{
			OutState.RemovePlacedObject(Added.ObjectId);
		}
		for (const FPlacedObjectRecord& Removed : RemovedObjects)
		{
			if (!OutState.Find(Removed.ObjectId)) OutState.PlacedObjects.Add(Removed);
		}
		for (const FPlacedObjectRecord& Prev : ModifiedPreviousObjects)
		{
			if (FPlacedObjectRecord* Found = OutState.FindMutable(Prev.ObjectId)) *Found = Prev;
		}
		OutState.Revision = BeforeRevision;
		return true;
	}

	bool ApplyRedo(FBuildLayoutState& OutState) const
	{
		for (const FPlacedObjectRecord& Added : AddedObjects)
		{
			if (!OutState.Find(Added.ObjectId)) OutState.PlacedObjects.Add(Added);
		}
		for (const FPlacedObjectRecord& Removed : RemovedObjects)
		{
			OutState.RemovePlacedObject(Removed.ObjectId);
		}
		for (const FPlacedObjectRecord& Curr : ModifiedCurrentObjects)
		{
			if (FPlacedObjectRecord* Found = OutState.FindMutable(Curr.ObjectId)) *Found = Curr;
		}
		OutState.Revision = AfterRevision;
		return true;
	}
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildAuthorityPlacementRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="命令唯一标识符，用于幂等执行与去重。"))
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="客户端临时预览 Id，与最终权威 ObjectId 区分。"))
	FHB_PreviewObjectId PreviewId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="新放置物体的唯一 Id（一般客户端预先生成）。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所要放置资产的 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="期望放置的世界 Transform。"))
	FBuildTransform RequestedTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="选用的变体位掩码。"))
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="客户端发起请求时本地的布局 Revision，作为乐观锁。服务器若发现版本已过期会拒绝并返回最新状态。"))
	int32 ClientRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="级联恢复或放置的附着子物体记录。"))
	TArray<FPlacedObjectRecord> CascadeChildren;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(ToolTip="期望吸附的父插槽句柄。"))
	FHB_SnapSocketHandle AttachedSocketHandle;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FBuildAuthorityPlacementRequest> : public TStructOpsTypeTraitsBase2<FBuildAuthorityPlacementRequest>
{
	enum
	{
		WithNetSerializer = true
	};
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildAuthorityRemovalRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="命令唯一标识符，用于幂等执行与去重。"))
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要移除的已放置物体 Id。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体使用的资产 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的 Transform（供 Undo / 客户端回滚使用）。"))
	FBuildTransform PreviousTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体被移除前的变体位掩码（供 Undo / 客户端回滚使用）。"))
	int32 PreviousVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="客户端发起请求时本地的布局 Revision，作为乐观锁。"))
	int32 ClientRevision = 0;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildAuthorityVariantRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="命令唯一标识符，用于幂等执行与去重。"))
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要切变体的已放置物体 Id。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="该物体使用的资产 PrimaryAssetId。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物体当前的世界 Transform（位置不动，只切变体）。"))
	FBuildTransform ObjectTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="切换前的变体位掩码（供 Undo / 回滚使用）。"))
	int32 PreviousVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标变体位掩码。"))
	int32 NewVariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="客户端发起请求时本地的布局 Revision，作为乐观锁。"))
	int32 ClientRevision = 0;
};

/**
 * 权威端移动请求数据结构 (P1-1 原子化拾起与移动)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildAuthorityMoveRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="命令唯一标识符，用于幂等执行与去重。"))
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="要移动的已放置物体 Id（严格保持原 ObjectId 恒定）。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="移动前的世界 Transform（供 Undo / 回滚使用）。"))
	FBuildTransform PreviousTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标世界 Transform。"))
	FBuildTransform NewTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="客户端发起请求时本地的布局 Revision，作为乐观锁。"))
	int32 ClientRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="级联移动的附着子物体列表。"))
	TArray<FPlacedObjectRecord> CascadeMovedChildren;

	bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess);
};

template<>
struct TStructOpsTypeTraits<FBuildAuthorityMoveRequest> : public TStructOpsTypeTraitsBase2<FBuildAuthorityMoveRequest>
{
	enum
	{
		WithNetSerializer = true
	};
};
