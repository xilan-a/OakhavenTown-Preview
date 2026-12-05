// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "GWM_TrackableTargetInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UGWM_TrackableTargetInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 通用可追踪目标接口。
 * 场景中的 NPC、怪物、载具或任意 Actor 实现此接口后，可被地图任务追踪子系统动态识别与更新坐标。
 */
class GENERALWORLDMAP_API IGWM_TrackableTargetInterface
{
	GENERATED_BODY()

public:
	/** 获取该目标的识别 Tag（如 NPC.Blacksmith） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|Trackable")
	FGameplayTag GWM_GetTrackableTargetTag() const;
	virtual FGameplayTag GWM_GetTrackableTargetTag_Implementation() const { return FGameplayTag(); }

	/** 获取该目标的 3D 世界坐标（默认返回 Actor 实际世界坐标） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|Trackable")
	FVector GWM_GetTrackableTargetLocation() const;
	virtual FVector GWM_GetTrackableTargetLocation_Implementation() const { return FVector::ZeroVector; }

	/** 该目标当前是否处于可追踪状态（例如未死亡、未隐藏） */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|Trackable")
	bool GWM_IsTrackableTargetActive() const;
	virtual bool GWM_IsTrackableTargetActive_Implementation() const { return true; }
};
