// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "HB_CoreTypes.generated.h"

UENUM(BlueprintType)
enum class EBuildState : uint8
{
	Idle,
	Previewing,
	Committing,
	Placed,
	Removing
};

UENUM(BlueprintType)
enum class EBuildValidationResult : uint8
{
	Valid,
	Invalid,
	AssetMissing,
	OutOfBounds,
	CollisionBlocked,
	SocketMismatch,
	BudgetExceeded,
	OwnershipDenied,
	RuleRejected,
	InvalidRevision,
	UnknownParcel,
	NotFound,
	HeightOutOfBounds
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮唯一标识 GUID。每个 Parcel 在创建时分配一次，用于关联布局、存档与权威请求。"))
	FGuid Value;

	FParcelId() = default;
	explicit FParcelId(const FGuid& InValue)
		: Value(InValue)
	{
	}

	bool IsValid() const
	{
		return Value.IsValid();
	}

	bool operator==(const FParcelId& Other) const { return Value == Other.Value; }
	bool operator!=(const FParcelId& Other) const { return Value != Other.Value; }
	friend uint32 GetTypeHash(const FParcelId& InId) { return GetTypeHash(InId.Value); }
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FPlacedObjectId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="已放置物体的唯一标识 GUID。在地皮内唯一，存档/网络同步均以此匹配。"))
	FGuid Value;

	FPlacedObjectId() = default;
	explicit FPlacedObjectId(const FGuid& InValue)
		: Value(InValue)
	{
	}

	bool IsValid() const
	{
		return Value.IsValid();
	}

	bool operator==(const FPlacedObjectId& Other) const { return Value == Other.Value; }
	bool operator!=(const FPlacedObjectId& Other) const { return Value != Other.Value; }
	friend uint32 GetTypeHash(const FPlacedObjectId& InId) { return GetTypeHash(InId.Value); }
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildTransform
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="放置位置（世界坐标，单位：厘米）。"))
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="放置朝向。常见为只用 Yaw（绕 Z 轴）。"))
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="放置缩放（默认 1,1,1）。规则可限制是否允许非均匀缩放。"))
	FVector Scale3D = FVector::OneVector;
};

/**
 * 规则执行失败参数化诊断数据 (HB-WP2.2)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_RuleFailureDetails
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	float SlopeAngleDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	float MaxAllowedSlopeDegrees = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	float CurrentSpacingDistance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	float MinRequiredSpacing = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	int32 RequiredBudget = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	int32 AvailableBudget = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule", meta=(Categories="GameItems"))
	FGameplayTag MissingItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rule")
	FPlacedObjectId ConflictingObjectId;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SnapSocketHandle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FGuid ProviderId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	int32 SocketIndex = INDEX_NONE;

	bool IsValid() const { return ProviderId.IsValid() && SocketIndex >= 0; }

	bool operator==(const FHB_SnapSocketHandle& Other) const
	{
		return ProviderId == Other.ProviderId && SocketIndex == Other.SocketIndex;
	}
	bool operator!=(const FHB_SnapSocketHandle& Other) const { return !(*this == Other); }
};

FORCEINLINE uint32 GetTypeHash(const FHB_SnapSocketHandle& Handle)
{
	return HashCombine(GetTypeHash(Handle.ProviderId), ::GetTypeHash(Handle.SocketIndex));
}

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次操作是否成功。"))
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="校验结果枚举（Valid 或具体失败原因，如 OutOfBounds、BudgetExceeded）。"))
	EBuildValidationResult ValidationResult = EBuildValidationResult::Valid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Rule.Result", ToolTip="结构化结果 Tag，供 UI、本地化系统或音效/动效精准映射。"))
	FGameplayTag ResultTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="UI 可直接显示的本地化结果文案（成功提示或失败原因）。"))
	FText Message;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="参数化拒绝详情数据（超限数值、缺少物品标签等）。"))
	FHB_RuleFailureDetails FailureDetails;

	/**
	 * Snap 类规则（如 UHB_Rule_RequireSnap）命中后输出的「应当应用的最终 transform」。
	 * 用例：Plant 放置点是玩家鼠标位置，但实际应吸附到 Soil 顶面 socket → Rule 把 socket
	 * 世界 transform 写到 ResolvedSnapTransform，BuildAuthorityService / BuildModeSubsystem
	 * 在通过验证后用其替换 RequestedTransform。
	 *
	 * 仅当 bResolvedSnapTransformValid=true 时该字段才有意义；普通 Rule 不需要填。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	bool bResolvedSnapTransformValid = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FTransform ResolvedSnapTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FHB_SnapSocketHandle ResolvedSnapHandle;
};
