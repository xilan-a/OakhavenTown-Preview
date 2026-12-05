// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "Types/GWM_MapData.h"
#include "GWM_VisibilityQuery.generated.h"

class UGWM_MapPOIComponent;
class UGWM_MapManagerSubsystem;

/**
 * POI 可见性查询输入上下文
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_POIVisibilityContext
{
	GENERATED_BODY()

	// POI 归属的区域标签（为空则默认在所有区域均可显示）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query", meta = (Categories = "Map.Region"))
	FGameplayTag POIRegionTag;

	// 是否允许在未解锁区域强制可见（常显地标）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query")
	bool bShowWhenUnrevealed = false;

	// POI 世界位置
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query")
	FVector POILocation = FVector::ZeroVector;

	// 观察者（本地玩家/相机）世界位置
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query")
	FVector ObserverLocation = FVector::ZeroVector;

	// 最大可见半径（厘米）。<= 0 表示无距离限制
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query")
	float MaxVisibleDistance = 0.0f;

	// 已解锁区域标签集合（战争迷雾快照）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Query", meta = (Categories = "Map.Region"))
	TArray<FGameplayTag> UnlockedRegions;
};

/**
 * GWM 纯 C++ 统一可见性查询函数库
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_VisibilityQuery : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 根据上下文参数评估 POI 是否应当对观察者可见 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Query")
	static bool EvaluateVisibility(const FGWM_POIVisibilityContext& Context);

	/** 便捷函数：直接根据 POI 组件与 Subsystem 状态评估可见性 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Query")
	static bool IsPOIVisible(
		const UGWM_MapPOIComponent* InPOI,
		const UGWM_MapManagerSubsystem* InMapManager,
		const FVector& ObserverLocation = FVector::ZeroVector,
		float MaxVisibleDistance = 0.0f);

	/** 评估 POI 组件在指定语义缩放层级与观察距离下是否可见（含战争迷雾与 bAllowFastTravelToUndiscovered 统一判定） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Query")
	static bool IsPOIVisibleAtZoom(
		const UGWM_MapPOIComponent* InPOI,
		const UGWM_MapManagerSubsystem* InMapManager,
		float CurrentZoom,
		bool bApplySemanticZoom,
		const FVector& ObserverLocation = FVector::ZeroVector,
		float MaxVisibleDistance = 0.0f);

	/** 评估离线烘焙静态 POI 在指定语义缩放层级与观察距离下是否可见（含战争迷雾与 bAllowFastTravelToUndiscovered 统一判定） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Query")
	static bool IsBakedPOIVisible(
		const FGWM_BakedPOIEntry& InBakedPOI,
		const UGWM_MapManagerSubsystem* InMapManager,
		float CurrentZoom = 0.0f,
		bool bApplySemanticZoom = false,
		const FVector& ObserverLocation = FVector::ZeroVector,
		float MaxVisibleDistance = 0.0f);
};
