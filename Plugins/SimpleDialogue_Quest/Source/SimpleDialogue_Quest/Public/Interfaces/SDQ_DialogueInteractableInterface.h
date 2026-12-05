// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SDQ_DialogueInteractableInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class USDQ_DialogueInteractableInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 对话交互抽象接口。
 * 允许外部任何交互系统（ExampleInteraction、LineTrace、GAS、Overlap 等）
 * 以统一标准触发 NPC/Actor 的对话逻辑。
 */
class SIMPLEDIALOGUE_QUEST_API ISDQ_DialogueInteractableInterface
{
	GENERATED_BODY()

public:
	/** 检查是否允许与 Interactor 开始对话 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Interaction")
	bool SDQ_CanStartDialogue(AActor* Interactor) const;
	virtual bool SDQ_CanStartDialogue_Implementation(AActor* Interactor) const { return true; }

	/** 开始对话会话 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Interaction")
	void SDQ_StartDialogue(AActor* Interactor);
	virtual void SDQ_StartDialogue_Implementation(AActor* Interactor) {}

	/** 获取对话交互提示文本（例如 "交谈"、"对话"） */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Interaction")
	FText SDQ_GetDialogueInteractionHint(AActor* Interactor) const;
	virtual FText SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const { return NSLOCTEXT("SDQ_Narrative", "DefaultTalkHint", "Talk"); }
};
