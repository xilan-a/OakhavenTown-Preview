// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "GameplayTagContainer.h"
#include "HB_SnapTypes.generated.h"

/**
 * Direction along which an attached object expects its base provider.
 *
 * Down/Up/N/S/E/W : world-space directions, ignoring owner rotation
 * Forward/Back    : owner local-space ±X (rotated by RequestedTransform.Rotation)
 *
 * 注意：本枚举不暴露 SurfaceNormal 模式（按设计选项 2=a 决定）。需要任意斜面挂附时，
 * 由设计师在 BP 里通过 8 个枚举的组合 + 多 socket 表达。
 */
UENUM(BlueprintType)
enum class EHB_AttachDirection : uint8
{
	Down    UMETA(DisplayName="Down (World -Z)"),
	Up      UMETA(DisplayName="Up (World +Z)"),
	North   UMETA(DisplayName="North (World +X)"),
	South   UMETA(DisplayName="South (World -X)"),
	East    UMETA(DisplayName="East (World +Y)"),
	West    UMETA(DisplayName="West (World -Y)"),
	Forward       UMETA(DisplayName="Forward (Local +X)"),
	Back          UMETA(DisplayName="Back (Local -X)"),
	Any           UMETA(DisplayName="Any (No Direction Check)"),
	AnyHorizontal UMETA(DisplayName="Any Horizontal (XY Plane)")
};

UENUM(BlueprintType)
enum class EHB_SnapOccupancyPolicy : uint8
{
	SingleExclusive,
	SharedMultiple,
	TeamExclusive
};

/**
 * 描述基座 Provider 上的一个吸附槽位。
 *
 * 数组形式存放在 UHB_SnapProviderComponent::Sockets 中，由设计师在 Actor BP 上配置。
 * 每个 socket 用 LocalOffset/LocalRotation 表达相对 Provider 的局部 transform，
 * CategoryTag 用于过滤哪些 RequireSnap 资产能占用本 socket（如 Surface.Soil / Surface.Table）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SnapSocket
{
	GENERATED_BODY()

	/** 槽位稳定语义标识（在地皮或 Provider 内唯一，例如 Socket_Top / Socket_Left）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FName SocketId = NAME_None;

	/** 槽位相对 Provider 的局部偏移（cm）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FVector LocalOffset = FVector::ZeroVector;

	/** 槽位相对 Provider 的局部朝向（用于附件资产 Forward/Back 方向语义）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FRotator LocalRotation = FRotator::ZeroRotator;

	/** 槽位表面的法线方向（与 LocalRotation 解耦，避免挂墙/天花板时强行污染挂载物世界朝向） (P1-2) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	EHB_AttachDirection SurfaceNormal = EHB_AttachDirection::Up;

	/**
	 * 槽位类别 Tag。RequireSnap 规则用其匹配 ProvideSnap：
	 * 例如 HomelandBuilder.Surface.Soil / HomelandBuilder.Surface.Table / HomelandBuilder.Surface.Wall。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(Categories="HomelandBuilder.Surface,HomelandBuilder.Socket"))
	FGameplayTag CategoryTag;

	/** 吸附优先级（数值越大越优先被吸附）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	int32 Priority = 0;

	/** 占位策略（独占/共享多对象/队伍独占）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	EHB_SnapOccupancyPolicy OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;

	/** 允许的最大链嵌套深度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	int32 MaxChainDepth = 8;

	/** 是否限制偏航角吸附步进。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	bool bConstrainYaw = false;
};

/**
 * 把 EHB_AttachDirection 转成世界坐标系单位向量。
 *
 * Down/Up/N/S/E/W 不依赖 OwnerRotation；Forward/Back 用 OwnerRotation.Vector() 与其取反。
 *
 * 设计：附件资产「期望基座在 Direction 所指方向上」。例如 Plant 的 Direction=Down 表示
 * Plant 期望基座（Soil）在 Plant 自身下方。SnapRegistry 据此把放置点向 Direction 方向
 * 略微平移再去查 socket（或者反过来：从 Direction 反方向找已注册 socket）。
 */
FORCEINLINE FVector HB_AttachDirectionToWorldVector(EHB_AttachDirection Direction, const FRotator& OwnerRotation)
{
	switch (Direction)
	{
		case EHB_AttachDirection::Down:    return FVector(0.f, 0.f, -1.f);
		case EHB_AttachDirection::Up:      return FVector(0.f, 0.f,  1.f);
		case EHB_AttachDirection::North:   return FVector( 1.f, 0.f, 0.f);
		case EHB_AttachDirection::South:   return FVector(-1.f, 0.f, 0.f);
		case EHB_AttachDirection::East:    return FVector(0.f,  1.f, 0.f);
		case EHB_AttachDirection::West:    return FVector(0.f, -1.f, 0.f);
		case EHB_AttachDirection::Forward:       return OwnerRotation.Vector();
		case EHB_AttachDirection::Back:          return -OwnerRotation.Vector();
		case EHB_AttachDirection::Any:
		case EHB_AttachDirection::AnyHorizontal: return FVector::ZeroVector;
		default:                                 return FVector::ZeroVector;
	}
}

/**
 * 吸附查询参数结构体 (HB-WP2.1)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SnapQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FVector QueryLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FRotator QueryRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	EHB_AttachDirection RequiredDirection = EHB_AttachDirection::Down;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(Categories="HomelandBuilder.Surface,HomelandBuilder.Socket"))
	FGameplayTag RequiredCategoryTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FGuid IgnoredProviderId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	float MaxSearchDistance = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	float MaxAngleDeviationDegrees = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	bool bRequireFree = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FPlacedObjectId AllowedAttacherId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	int32 CurrentChainDepth = 0;
};

/**
 * 吸附候选结果描述体 (HB-WP2.1)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SnapCandidate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FHB_SnapSocketHandle Handle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FName SocketId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	float Distance = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	float AngleDeviation = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FTransform WorldTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	EHB_SnapOccupancyPolicy OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	bool bIsOccupied = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	bool bIsLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	bool bIsValid = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FText RejectionReason;
};
