// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_BuildCommandTypes.generated.h"

/**
 * 建造命令唯一标识符 (HB-WP1.1)
 *
 * 结合玩家持久化 ID 与命令 GUID/本地序列号，实现网络重试、重传与断线恢复的幂等性。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_BuildCommandId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command", meta = (ToolTip = "发起命令的玩家持久化 ID。"))
	FGuid PlayerPersistentId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command", meta = (ToolTip = "本次命令唯一 GUID。"))
	FGuid CommandGuid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command", meta = (ToolTip = "本地递增序列号。"))
	int64 SequenceNumber = 0;

	FHB_BuildCommandId() = default;

	explicit FHB_BuildCommandId(const FGuid& InCommandGuid, const FGuid& InPlayerId = FGuid(), int64 InSeq = 0)
		: PlayerPersistentId(InPlayerId)
		, CommandGuid(InCommandGuid)
		, SequenceNumber(InSeq)
	{
	}

	static FHB_BuildCommandId NewCommandId(const FGuid& InPlayerId = FGuid(), int64 InSeq = 0)
	{
		return FHB_BuildCommandId(FGuid::NewGuid(), InPlayerId, InSeq);
	}

	bool IsValid() const
	{
		return CommandGuid.IsValid();
	}

	bool operator==(const FHB_BuildCommandId& Other) const
	{
		return CommandGuid == Other.CommandGuid && PlayerPersistentId == Other.PlayerPersistentId && SequenceNumber == Other.SequenceNumber;
	}

	bool operator!=(const FHB_BuildCommandId& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FHB_BuildCommandId& InId)
	{
		return HashCombine(GetTypeHash(InId.CommandGuid), HashCombine(GetTypeHash(InId.PlayerPersistentId), GetTypeHash(InId.SequenceNumber)));
	}
};

/**
 * 客户端临时预览对象唯一标识 (HB-WP1.1)
 *
 * 客户端预测阶段只持有 PreviewId，与服务端权威分配或确认的 FPlacedObjectId 严格分离。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_PreviewObjectId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Preview", meta = (ToolTip = "客户端临时预览对象 GUID。"))
	FGuid Value;

	FHB_PreviewObjectId() = default;
	explicit FHB_PreviewObjectId(const FGuid& InValue) : Value(InValue) {}

	static FHB_PreviewObjectId NewPreviewId()
	{
		return FHB_PreviewObjectId(FGuid::NewGuid());
	}

	bool IsValid() const
	{
		return Value.IsValid();
	}

	bool operator==(const FHB_PreviewObjectId& Other) const
	{
		return Value == Other.Value;
	}

	bool operator!=(const FHB_PreviewObjectId& Other) const
	{
		return Value != Other.Value;
	}

	friend uint32 GetTypeHash(const FHB_PreviewObjectId& InId)
	{
		return GetTypeHash(InId.Value);
	}
};

/**
 * 建造命令类型枚举 (HB-WP1.1)
 */
UENUM(BlueprintType)
enum class EHB_BuildCommandType : uint8
{
	Place,
	Remove,
	VariantChange,
	RuntimeStateUpdate,
	Undo,
	Redo,
	TemplateOrder,
	System,
	Move
};

/**
 * 建造命令上下文数据结构 (HB-WP1.1)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_BuildCommandContext
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	EHB_BuildCommandType CommandType = EHB_BuildCommandType::Place;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FHB_PreviewObjectId PreviewId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FBuildTransform RequestedTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	int32 ClientRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	int32 ClientCapabilityVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	TArray<uint8> CustomPayload;
};

/**
 * 建造命令执行结果快照 (HB-WP1.1)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_BuildCommandResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FBuildResult BuildResult;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	int32 ServerRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FPlacedObjectId FinalObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FHB_PreviewObjectId PreviewId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	FBuildTransform FinalTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command", meta = (Categories = "HomelandBuilder.Command.Failure"))
	FGameplayTag FailureTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	int32 ResourceDelta = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Command")
	bool bFromCache = false;
};

/**
 * 建造命令审计记录 (HB-WP1.1)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_CommandAuditRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	FHB_BuildCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	EHB_BuildCommandType CommandType = EHB_BuildCommandType::Place;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	FString InstigatorName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	int32 ServerRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HomelandBuilder|Audit")
	FDateTime Timestamp = FDateTime::UtcNow();
};
