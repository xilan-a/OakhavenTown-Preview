// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ArrowComponent.h"
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/HB_SnapTypes.h"
#include "HB_SnapSocketMarkerComponent.generated.h"

/**
 * UHB_SnapSocketMarkerComponent - designer-authored viewport marker for a snap socket.
 *
 * Add markers as children of an actor root in the Blueprint viewport, move/rotate them
 * directly, then add one UHB_SnapProviderComponent on the same actor. When at least one
 * marker exists, the provider uses markers instead of its legacy Sockets array.
 */
UCLASS(ClassGroup=(HomelandBuilder), meta=(BlueprintSpawnableComponent, DisplayName="HB Snap Socket Marker"))
class HOMELANDBUILDER_API UHB_SnapSocketMarkerComponent : public UArrowComponent
{
	GENERATED_BODY()

public:
	UHB_SnapSocketMarkerComponent();

	/** 吸附类别。支持表面类别（HomelandBuilder.Surface.*）与结构插槽类别（HomelandBuilder.Socket.*）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(Categories="HomelandBuilder.Surface,HomelandBuilder.Socket", ToolTip="吸附类别。餐桌座位请设置为 HomelandBuilder.Surface.Seat；结构拼接槽可选择 HomelandBuilder.Socket.*。"))
	FGameplayTag CategoryTag;

	/**
	 * Socket 下标排序值。运行时按此值升序，再按组件名排序。
	 * 建议座位使用 0、10、20、30，便于后续插入新座位。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="运行时 Socket 排序值。值越小下标越靠前；相同值按组件名称排序。"))
	int32 SocketOrder = 0;

	/** 槽位稳定语义标识（在地皮或 Provider 内唯一，例如 Socket_Top / Socket_Left）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="槽位稳定语义标识（在地皮或 Provider 内唯一，例如 Socket_Top / Socket_Left）。"))
	FName SocketId = NAME_None;

	/** 槽位表面的法线方向（与 LocalRotation 解耦）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="槽位表面的法线方向（与 LocalRotation 解耦）。"))
	EHB_AttachDirection SurfaceNormal = EHB_AttachDirection::Up;

	/** 吸附优先级（数值越大越优先被吸附）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="吸附优先级（数值越大越优先被吸附）。"))
	int32 Priority = 0;

	/** 占位策略（独占/共享多对象/队伍独占）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="占位策略（独占/共享多对象/队伍独占）。"))
	EHB_SnapOccupancyPolicy OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;

	/** 允许的最大链嵌套深度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="允许的最大链嵌套深度。"))
	int32 MaxChainDepth = 8;

	/** 是否限制偏航角吸附步进。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(ToolTip="是否限制偏航角吸附步进。"))
	bool bConstrainYaw = false;

	/** 将当前视口 Transform 转成 Provider 所需的局部 socket 数据。 */
	FHB_SnapSocket ToSnapSocket() const;
};
