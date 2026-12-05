// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

/**
 * HomelandBuilder Templates 用于 HUD InfoMessage 的 GameplayTag 字典。
 *
 * 与 HB_InfoMessageTags 同样模式：每条「可弹在 InfoMessage 上的模板订单类提示」
 * 都对应一个唯一 GameplayTag。实际显示文本由主项目的 UC_InfoMessageConfig DataAsset
 * 通过 TMap<FGameplayTag, FText> 提供，策划在编辑器里增删翻译，HBT 代码无需改动。
 *
 * 命名约定：InfoMessage.HBT.OrderResult.<原因>。
 *
 * 注意：HBT 是 HomelandBuilder 模块下的子系统，不依赖 Cooker 主模块；这里只声明 tag，
 * 由主项目的 HUDWidget 订阅 UHBT_TemplateRequestComponent::OnInfoMessageRequested
 * 后再去查 InfoMessageConfig 做本地化展示。
 */
namespace HBT_InfoMessageTags
{
	// ---- 成功 ------------------------------------------------------------
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Placed);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Cancelled);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Repaired);

	// ---- 失败原因（与 HBT_Tags::Result::* 一一对应） -----------------------
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_InvalidParcel);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_OwnershipDenied);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_AlreadyOccupied);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_TemplateRejected);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_InsufficientMoney);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_InsufficientItems);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_NoActiveOrder);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Order_Failure_Generic);
}
