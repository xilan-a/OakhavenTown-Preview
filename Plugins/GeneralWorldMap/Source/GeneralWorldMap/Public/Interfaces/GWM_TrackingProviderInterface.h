// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/GWM_TrackingData.h"
#include "GWM_TrackingProviderInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UGWM_TrackingProviderInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 通用追踪目标提供者接口。
 * 外部系统（任务、POI管理器、自定义标记、动态交互物等）实现此接口，向 TrackingSubsystem 提供目标解析入口。
 */
class GENERALWORLDMAP_API IGWM_TrackingProviderInterface
{
	GENERATED_BODY()

public:
	/**
	 * 尝试解析指定 ID 的追踪目标信息
	 * @param TargetId 待解析的目标唯一标识
	 * @param OutTarget 输出的追踪目标详情
	 * @return 是否成功解析
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|Tracking")
	bool GWM_ResolveTrackableTarget(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget);
	virtual bool GWM_ResolveTrackableTarget_Implementation(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget) { return false; }

	/**
	 * 收集当前 Provider 支持的所有追踪目标
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|Tracking")
	void GWM_GetAllTrackableTargets(TArray<FGWM_TrackingTarget>& OutTargets);
	virtual void GWM_GetAllTrackableTargets_Implementation(TArray<FGWM_TrackingTarget>& OutTargets) {}
};
