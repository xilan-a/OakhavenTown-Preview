// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "IHB_InteractionAdapter.generated.h"

class AActor;
class APlayerController;

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_InteractableTarget : public UInterface
{
	GENERATED_BODY()
};

/**
 * 放置物 / 建造工作台可实现的交互目标接口，供项目桥接层调用。
 */
class HOMELANDBUILDER_API IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	/** 是否允许交互，并输出当前交互提示文本 */
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const = 0;

	/** 执行交互意图 */
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) = 0;

	/** 玩家悬停状态更新通知 */
	virtual void NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag) {}
};

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_InteractionAdapter : public UInterface
{
	GENERATED_BODY()
};

/**
 * 通用交互适配器接口，用于获取玩家手持物品等交互状态。
 */
class HOMELANDBUILDER_API IHB_InteractionAdapter
{
	GENERATED_BODY()

public:
	/** 获取当前交互玩家手持的物品 Tag */
	virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const = 0;

	/** 设置交互提示的压制状态（如打开 UI 面板时隐藏场景交互按键提示） */
	virtual void SetPromptSuppression(APlayerController* PC, FName SourceName, bool bSuppressed) {}

	/** 物品拾取成功后的交互通知（如由宿主/演示适配器按需切换手持物品，避免核心层反射耦合） */
	virtual void NotifyItemPickedUp(APlayerController* PC, const FGameplayTag& ItemTag) { (void)PC; (void)ItemTag; }
};
