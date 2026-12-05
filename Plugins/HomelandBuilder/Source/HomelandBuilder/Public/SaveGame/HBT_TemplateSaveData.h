// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "HBT_TemplateSaveData.generated.h"

/**
 * 单地皮的模板订单存档条目。
 * 仅保存动态状态（订单本身）；ParcelDefinition 不写盘（关卡资源驱动，加载时已有）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBT_OrderSaveEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|Template|SaveGame")
	FParcelId ParcelId;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|Template|SaveGame")
	FHBT_TemplateOrder Order;
};
