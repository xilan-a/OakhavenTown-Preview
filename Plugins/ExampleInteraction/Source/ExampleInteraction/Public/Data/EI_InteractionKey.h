// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "EI_InteractionKey.generated.h"

class UInputAction;

/**
 * Used to define info about the interaction input.
 * 3A 工业级标准：继承自 UPrimaryDataAsset，支持 AssetManager 管理与在编辑器原生快速创建。
 */
UCLASS(BlueprintType, meta=(PrioritizeCategories="Interaction Key"))
class EXAMPLEINTERACTION_API UEI_InteractionKey : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UEI_InteractionKey();
	
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction Key",
		meta = (ToolTip = "成功触发交互后是否“消耗”本次按键（阻止其他逻辑响应）。开启：按一次 E 只做一次交互；关闭：按键继续冒泡给其它系统（例如同时触发拾取和某个通用“使用”功能）。"))
	bool bConsumeInputAfterInteraction = false;
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction Key",
		meta = (ToolTip = "在长按 Hold 模式下，当交互完成后，如果玩家没有松开按键，是否在冷却结束后自动再次开始下一次交互。默认关闭。"))
	bool bRepeatWhileHeld = false;
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Interaction Key",
		meta = (ToolTip = "When enabled, keeping this key held will automatically continue interacting with newly hovered targets. Press completes immediately. Hold and PressAndHold wait for the full hold duration, and PressAndHold is treated as Hold."))
	bool bAutoInteractNewTargetsWhileHeld = true;
	UPROPERTY(BlueprintReadWrite, EditAnywhere, BlueprintGetter = GetInputAction, Category = "Interaction Key",
		meta = (ToolTip = "与本交互键绑定的 Enhanced Input Action 资产（如 IA_Interact）。由 PlayerController 或 InteractorComponent 自动绑定，玩家按键时通过它触发交互输入。"))
	TObjectPtr<UInputAction> InputAction;

	UFUNCTION(BlueprintGetter, Category = "Interaction Key")
	UInputAction* GetInputAction() const { return InputAction; }
};
