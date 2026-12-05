// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Interfaces/SDQ_DialogueInteractableInterface.h"
#include "SDQ_DialogueInteractionComponent.generated.h"

class USDQ_DialogueComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDQ_OnDialogueInteractedSignature, AActor*, Interactor);

/**
 * 通用对话交互组件。
 * 作为 ActorComponent / SceneComponent 挂载在 NPC 或可交谈 Actor 上，
 * 彻底解耦具体的外部交互插件（如 ExampleInteraction），
 * 并提供标准接口供任意交互触发器调用。
 */
UCLASS(ClassGroup = (Narrative), meta = (BlueprintSpawnableComponent))
class SIMPLEDIALOGUE_QUEST_API USDQ_DialogueInteractionComponent : public USceneComponent, public ISDQ_DialogueInteractableInterface
{
	GENERATED_BODY()

public:
	USDQ_DialogueInteractionComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 开始权威对话会话 */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Interaction")
	bool BeginAuthoritativeDialogueSessionForInteractor(AActor* Interactor);

	/** 触发对话（服务端权威启动并仅在成功启动时广播 OnDialogueInteracted） */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Interaction")
	void TriggerDialogue(AActor* Interactor);

	/** 是否允许交互 */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Interaction")
	bool IsInteractionActive() const { return bIsInteractionActive; }

	UFUNCTION(BlueprintCallable, Category = "Narrative|Interaction")
	void SetInteractionActive(bool bActive);

	/** 单 NPC 自定义交互提示（留空时自动回退至全局配置 DefaultInteractionHintText 与本地化默认文案） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Narrative|Interaction")
	FText DefaultInteractionText;

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Interaction")
	FSDQ_OnDialogueInteractedSignature OnDialogueInteracted;

	/** ISDQ_DialogueInteractableInterface 契约实现 */
	virtual bool SDQ_CanStartDialogue_Implementation(AActor* Interactor) const override;
	virtual void SDQ_StartDialogue_Implementation(AActor* Interactor) override;
	virtual FText SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const override;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Narrative|Interaction")
	bool bIsInteractionActive = true;

	USDQ_DialogueComponent* ResolveDialogueComponent() const;
};
