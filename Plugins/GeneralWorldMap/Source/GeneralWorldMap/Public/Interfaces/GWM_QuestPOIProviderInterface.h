// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/GWM_QuestPOIData.h"
#include "GWM_QuestPOIProviderInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UGWM_QuestPOIProviderInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 任务数据提供者接口。
 * 任何外部任务系统（如 SDQ 桥接器、自定义任务组件等）实现此接口，向 GWM 提供待渲染的通用任务数据。
 */
class GENERALWORLDMAP_API IGWM_QuestPOIProviderInterface
{
	GENERATED_BODY()

public:
	/**
	 * 收集当前所有需要追踪的任务源数据
	 * @param OutQuestSources 输出的任务源数据列表
	 */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "MapSystem|QuestTracking")
	void GWM_GatherQuestTrackingSources(TArray<FGWM_QuestSourceData>& OutQuestSources);
	virtual void GWM_GatherQuestTrackingSources_Implementation(TArray<FGWM_QuestSourceData>& OutQuestSources) {}
};
