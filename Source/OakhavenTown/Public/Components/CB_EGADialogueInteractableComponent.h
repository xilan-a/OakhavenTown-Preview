// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/EI_InteractableComponent.h"
#include "GameplayTagContainer.h"
#include "CB_EGADialogueInteractableComponent.generated.h"

class AActor;

/**
 * 统一交互桥接组件（ExampleInteraction -> EmbodiedGameAgent + OmniCodex + SimpleDialogue_Quest）。
 * 按 F 与城镇 EGA 居民交互时，服务端校验存活/清醒状态，同步开启默认非阻塞“边走边聊” EGA 流式会话、解锁图鉴条目并广播任务对话事件。
 */
UCLASS(ClassGroup = (OakhavenTown), meta = (BlueprintSpawnableComponent))
class OAKHAVENTOWN_API UCB_EGADialogueInteractableComponent : public UEI_InteractableComponent
{
	GENERATED_BODY()

public:
	UCB_EGADialogueInteractableComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual bool CanInteract_Implementation(UEI_InteractorComponent* Interactor) const override;
	virtual FEI_InteractionQueryResult QueryCanInteract_Implementation(UEI_InteractorComponent* Interactor) const override;

	/** 服务端权威更新并复制对话占用状态，使远端客户端悬停交互提示即时显示忙碌反馈 */
	void SetDialogueOccupancyAuthority(bool bOccupied, AActor* InterlocutorActor);

	bool IsDialogueOccupied() const { return bDialogueOccupied; }
	AActor* GetReplicatedDialogueInterlocutor() const { return ReplicatedDialogueInterlocutor.Get(); }

	/** 可选关联的 SDQ NPC 身份标签，用于同时推进 TalkToNPC 类任务目标 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EmbodiedAgent", meta = (Categories = "NPC"))
	FGameplayTag NarrativeNPCTag;

	/** 显示在 F 交互悬停 UI 上的主提示文案 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EmbodiedAgent")
	FText InteractPromptText;

	/** 当 EGA NPC 正与他人深度对话时显示的忙碌提示 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EmbodiedAgent")
	FText BusyFeedbackText;

protected:
	UFUNCTION()
	void HandleInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void OnRep_DialogueOccupancy();

private:
	UPROPERTY(ReplicatedUsing = OnRep_DialogueOccupancy)
	bool bDialogueOccupied = false;

	UPROPERTY(ReplicatedUsing = OnRep_DialogueOccupancy)
	TObjectPtr<AActor> ReplicatedDialogueInterlocutor = nullptr;
};
