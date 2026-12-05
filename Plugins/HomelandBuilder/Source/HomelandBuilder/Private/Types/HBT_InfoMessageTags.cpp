// Copyright @Xilan

#include "Types/HBT_InfoMessageTags.h"

namespace HBT_InfoMessageTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Placed,
		"InfoMessage.HBT.OrderResult.Placed", "下单成功（订单已开工）")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Cancelled,
		"InfoMessage.HBT.OrderResult.Cancelled", "已取消订单（部分退款）")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Repaired,
		"InfoMessage.HBT.OrderResult.Repaired", "订单已通过应急修复完成交付")

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_InvalidParcel,
		"InfoMessage.HBT.OrderResult.Failure.InvalidParcel", "无法下单：地皮无效")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_OwnershipDenied,
		"InfoMessage.HBT.OrderResult.Failure.OwnershipDenied", "无法下单：不是你的地皮")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_AlreadyOccupied,
		"InfoMessage.HBT.OrderResult.Failure.AlreadyOccupied", "无法下单：该地皮已有进行中的订单")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_TemplateRejected,
		"InfoMessage.HBT.OrderResult.Failure.TemplateRejected", "无法下单：该地皮不支持此模板")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_InsufficientMoney,
		"InfoMessage.HBT.OrderResult.Failure.InsufficientMoney", "无法下单：金钱不足")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_InsufficientItems,
		"InfoMessage.HBT.OrderResult.Failure.InsufficientItems", "无法下单：建造材料不足")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_NoActiveOrder,
		"InfoMessage.HBT.OrderResult.Failure.NoActiveOrder", "没有可取消的订单")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Order_Failure_Generic,
		"InfoMessage.HBT.OrderResult.Failure.Generic", "订单操作失败")
}
