// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SDQ_DialogueInputInterface.generated.h"

class AActor;
class USDQ_DialogueComponent;
class UUserWidget;

UINTERFACE(MinimalAPI, BlueprintType)
class USDQ_DialogueInputInterface : public UInterface
{
	GENERATED_BODY()
};

class SIMPLEDIALOGUE_QUEST_API ISDQ_DialogueInputInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Dialogue")
	void SDQ_SetDialogueInputMode(bool bUIOnly, UUserWidget* DialogueWidget);
	virtual void SDQ_SetDialogueInputMode_Implementation(bool bUIOnly, UUserWidget* DialogueWidget) {}

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Dialogue")
	void SDQ_SetNonBlockingDialogueInputActive(USDQ_DialogueComponent* DialogueComponent, UUserWidget* DialogueWidget, bool bOptionsVisible);
	virtual void SDQ_SetNonBlockingDialogueInputActive_Implementation(USDQ_DialogueComponent* DialogueComponent, UUserWidget* DialogueWidget, bool bOptionsVisible) {}

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Dialogue")
	void SDQ_ClearNonBlockingDialogueInput(USDQ_DialogueComponent* DialogueComponent);
	virtual void SDQ_ClearNonBlockingDialogueInput_Implementation(USDQ_DialogueComponent* DialogueComponent) {}

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Dialogue")
	void SDQ_RequestDialogueSoftFocus(AActor* SpeakerActor);
	virtual void SDQ_RequestDialogueSoftFocus_Implementation(AActor* SpeakerActor) {}

	/** 通知控制器或输入持有者抑制/恢复外部交互提示（例如对话过程中隐藏场景中的按键提示） */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Dialogue")
	void SDQ_SetInteractionPromptSuppressed(bool bSuppressed);
	virtual void SDQ_SetInteractionPromptSuppressed_Implementation(bool bSuppressed) {}
};
