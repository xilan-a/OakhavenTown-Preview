// Copyright Epic Games, Inc. All Rights Reserved.

#include "Types/HB_InfoMessageTags.h"

namespace HB_InfoMessageTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_Generic,
		"InfoMessage.Build.Failure.Generic", "无法建造（通用失败）")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_OutOfBounds,
		"InfoMessage.Build.Failure.OutOfBounds", "无法建造：超出地皮范围")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_CollisionBlocked,
		"InfoMessage.Build.Failure.CollisionBlocked", "无法建造：与已有物体冲突")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_SocketMismatch,
		"InfoMessage.Build.Failure.SocketMismatch", "无法建造：插槽不匹配")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_BudgetExceeded,
		"InfoMessage.Build.Failure.BudgetExceeded", "无法建造：地皮容量不足")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_OwnershipDenied,
		"InfoMessage.Build.Failure.OwnershipDenied", "无法建造：不属于你的地皮")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_RuleRejected,
		"InfoMessage.Build.Failure.RuleRejected", "无法建造：放置规则拒绝")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_AssetMissing,
		"InfoMessage.Build.Failure.AssetMissing", "无法建造：建造资产缺失")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_InvalidRevision,
		"InfoMessage.Build.Failure.InvalidRevision", "建造同步异常，请稍后重试")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_UnknownParcel,
		"InfoMessage.Build.Failure.UnknownParcel", "无法建造：未知地皮")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_NotFound,
		"InfoMessage.Build.Failure.NotFound", "目标物体不存在")

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Failure_InsufficientResources,
		"InfoMessage.Build.Failure.InsufficientResources", "建造材料不足")

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Build_Success_Placed,
		"InfoMessage.Build.Success.Placed", "建造成功！")
}
