// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

/**
 * HomelandBuilder 用于 HUD InfoMessage 的 GameplayTag 字典。
 *
 * 设计：和主项目 InfoMessageTags 保持同样模式 —— 每条"可弹在 InfoMessage 上的建造类提示"
 * 都对应一个唯一 GameplayTag。实际显示文本由主项目的 UC_InfoMessageConfig DataAsset
 * 通过 TMap<FGameplayTag, FText> 提供，策划在编辑器里增删翻译，HB 代码无需改动。
 *
 * 命名约定：Build.Failure.<原因>
 *
 * 注意：HB 是插件不依赖 Cooker 主模块；这里只声明 tag，由主项目的 HUDWidget 订阅
 * UHB_BuildModeSubsystem::OnInfoMessageRequested 后再去查 InfoMessageConfig 做本地化展示。
 */
namespace HB_InfoMessageTags
{
	// ---- 权威端 / 客户端预测的放置失败 ----
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_Generic);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_OutOfBounds);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_CollisionBlocked);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_SocketMismatch);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_BudgetExceeded);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_OwnershipDenied);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_RuleRejected);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_AssetMissing);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_InvalidRevision);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_UnknownParcel);
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_NotFound);

	// ---- UI 交互层失败 ----
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Failure_InsufficientResources);

	// ---- 建造成功反馈 ----
	HOMELANDBUILDER_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Build_Success_Placed);
}
