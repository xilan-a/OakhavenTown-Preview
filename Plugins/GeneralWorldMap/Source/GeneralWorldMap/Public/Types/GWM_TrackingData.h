// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GWM_TrackingData.generated.h"

/**
 * 追踪目标稳定全局标识符
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_TrackableId
{
	GENERATED_BODY()

	// 稳定 GUID（优先用于静态 POI 或具备固定 GUID 的对象）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FGuid StableId;

	// 语义化标签（如 Map.POI.Merchant 或任务阶段标签）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking", meta = (Categories = "Map,Quest"))
	FGameplayTag SemanticTag;

	// 外部系统标识符（可选，如第三方 NPC 名字或任务目标名）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FName ExternalId = NAME_None;

	FGWM_TrackableId()
		: StableId()
		, SemanticTag()
		, ExternalId(NAME_None)
	{}

	bool IsValid() const
	{
		return StableId.IsValid() || SemanticTag.IsValid() || !ExternalId.IsNone();
	}

	bool operator==(const FGWM_TrackableId& Other) const
	{
		if (!IsValid() && !Other.IsValid()) return true;
		if (IsValid() != Other.IsValid()) return false;

		// 若双方均提供有效 StableId，以 StableId 为唯一权威标识
		if (StableId.IsValid() && Other.StableId.IsValid()) return StableId == Other.StableId;
		// 若仅一方有 StableId，则不是同一类型目标
		if (StableId.IsValid() != Other.StableId.IsValid()) return false;

		return SemanticTag.MatchesTagExact(Other.SemanticTag) && ExternalId == Other.ExternalId;
	}

	bool operator!=(const FGWM_TrackableId& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FGWM_TrackableId& InId)
	{
		if (InId.StableId.IsValid()) return GetTypeHash(InId.StableId);

		uint32 Hash = 0;
		if (InId.SemanticTag.IsValid())
		{
			Hash = HashCombine(Hash, GetTypeHash(InId.SemanticTag));
		}
		if (!InId.ExternalId.IsNone())
		{
			Hash = HashCombine(Hash, GetTypeHash(InId.ExternalId));
		}
		return Hash;
	}
};

/**
 * 追踪状态机枚举
 */
UENUM(BlueprintType)
enum class EGWM_TrackingTargetState : uint8
{
	Invalid UMETA(DisplayName = "Invalid"),         // 空目标或未初始化
	Unresolved UMETA(DisplayName = "Unresolved"),   // 目标丢失、尚未生成或所在关卡未加载
	Hidden UMETA(DisplayName = "Hidden"),           // 处于迷雾锁定或被显式隐藏
	Active UMETA(DisplayName = "Active"),           // 正常活跃可追踪
	Reached UMETA(DisplayName = "Reached"),         // 玩家已进入到达半径
	Completed UMETA(DisplayName = "Completed")      // 目标已由外部系统确认完成
};

/**
 * 追踪来源类型
 */
UENUM(BlueprintType)
enum class EGWM_TrackingSourceType : uint8
{
	POI UMETA(DisplayName = "Map POI"),
	Quest UMETA(DisplayName = "Quest"),
	CustomMarker UMETA(DisplayName = "Custom Marker"),
	Actor UMETA(DisplayName = "Dynamic Actor"),
	External UMETA(DisplayName = "External")
};

/**
 * 追踪目标静态/动态完整信息
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_TrackingTarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FGWM_TrackableId TrackableId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking", meta = (Categories = "Map.POI"))
	FGameplayTag IconTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FLinearColor DisplayColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	EGWM_TrackingSourceType SourceType = EGWM_TrackingSourceType::POI;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking", meta = (Categories = "Map.POI"))
	FGameplayTag POIType;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking", meta = (Categories = "Map.Region"))
	FGameplayTag RegionTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	bool bCanTrack = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	bool bShowWhenUnrevealed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	float ArrivalRadius = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Tracking")
	int32 Priority = 0;
};

/**
 * 实时追踪数据快照（供 HUD / 箭头指示器每帧消费，带版本号节流）
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_TrackingSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	EGWM_TrackingTargetState State = EGWM_TrackingTargetState::Invalid;

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	FGWM_TrackableId TargetId;

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	FVector TargetLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	FVector PlayerLocation = FVector::ZeroVector;

	// 水平二维航向向量 (归一化)
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	FVector2D Direction2D = FVector2D::ZeroVector;

	// 空间三维欧氏距离 (厘米)
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	float Distance = 0.0f;

	// 目标是否处于当前屏幕视口内
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	bool bIsInViewport = false;

	// 箭头是否被钳制在屏幕边缘
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	bool bIsClampedToScreenEdge = false;

	// 快照递增版本号，用于消费端节流对比
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	int32 SnapshotVersion = 0;
};

/**
 * 屏幕边缘箭头布局计算结果
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_ArrowLayout
{
	GENERATED_BODY()

	// 屏幕像素绝对/相对位置
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	FVector2D ScreenPosition = FVector2D::ZeroVector;

	// 箭头旋转角度 (度, 0 度指向右/X正方向，90 度指向下/Y正方向)
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	float AngleDegrees = 0.0f;

	// 渲染透明度 (0.0 - 1.0)
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	float Opacity = 1.0f;

	// 是否显示距离文本
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	bool bShowDistance = true;

	// 是否显示目标名称
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|Tracking")
	bool bShowName = true;
};
