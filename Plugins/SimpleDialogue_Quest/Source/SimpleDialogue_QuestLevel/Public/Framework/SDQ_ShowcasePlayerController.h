// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/SDQ_DialogueInputInterface.h"
#include "UI/SDQ_QuestTrackerWidget.h"
#include "SDQ_ShowcasePlayerController.generated.h"

class USDQ_DialogueComponent;
class UUserWidget;

/**
 * SDQ Proving Ground 纯 C++ 原生构建的任务追踪控件。
 * 锚定于左侧操作指南下方，彻底避免与右上角 Telemetry 面板重叠遮挡。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API USDQ_ShowcaseQuestTrackerWidget : public USDQ_QuestTrackerWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;
	virtual void NativeConstruct() override;

protected:
	void EnsureNativeLayout();
	void ApplyShowcaseTrackerAnchors();
};

/**
 * SDQ Proving Ground 控制器。
 * 纯 C++ 绑定按键（E, G, 1-4, J, F5, F9, Tab），
 * 实现多端权威存读档 RPC、软聚焦平滑转向、Shipping 兼容消息下发与输入焦点栈保护。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcasePlayerController : public APlayerController, public ISDQ_DialogueInputInterface
{
	GENERATED_BODY()

public:
	ASDQ_ShowcasePlayerController();

	virtual void SetupInputComponent() override;
	virtual void PlayerTick(float DeltaTime) override;

	/** ISDQ_DialogueInputInterface 契约实现 */
	virtual void SDQ_SetDialogueInputMode_Implementation(bool bUIOnly, UUserWidget* DialogueWidget) override;
	virtual void SDQ_SetNonBlockingDialogueInputActive_Implementation(USDQ_DialogueComponent* DialogueComponent, UUserWidget* DialogueWidget, bool bOptionsVisible) override;
	virtual void SDQ_ClearNonBlockingDialogueInput_Implementation(USDQ_DialogueComponent* DialogueComponent) override;
	virtual void SDQ_RequestDialogueSoftFocus_Implementation(AActor* SpeakerActor) override;
	virtual void SDQ_SetInteractionPromptSuppressed_Implementation(bool bSuppressed) override;

	/** 切换任务日志界面显示 */
	UFUNCTION(BlueprintCallable, Category = "SDQ|UI")
	void ToggleQuestJournal();

	/** 快捷保存与读档（路由至服务端权威 RPC） */
	UFUNCTION(BlueprintCallable, Category = "SDQ|Save")
	void QuickSave();

	UFUNCTION(BlueprintCallable, Category = "SDQ|Save")
	void QuickLoad();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_QuickSave();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_QuickLoad();

	/** 服务端向指定客户端发送演示反馈消息（由 HUD 浮层渲染，Shipping/DS/远端全兼容） */
	UFUNCTION(Client, Reliable)
	void Client_ShowShowcaseMessage(const FString& Message, FColor Color = FColor::White, float Duration = 3.5f);

	/** 便捷静态工具：向指定交互者或全服在线玩家推送演示消息 */
	static void SendShowcaseMessage(AActor* TargetActor, const FString& Message, FColor Color = FColor::White, float Duration = 3.5f);
	static void BroadcastShowcaseMessage(UWorld* World, const FString& Message, FColor Color = FColor::White, float Duration = 3.5f);

	/** 检查是否抑制交互提示 */
	bool IsInteractionPromptSuppressed() const { return bInteractionPromptSuppressed; }

	/** 获取当前本地活跃的非阻塞对话组件 */
	USDQ_DialogueComponent* GetActiveNonBlockingDialogueComponent() const { return ActiveNonBlockingDialogueComp.Get(); }

	/** 切换 HUD 遥测面板 */
	void ToggleTelemetryHUD();

	/** Cook 阶段可追踪的任务日志控件类引用 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SDQ|UI")
	TSoftClassPtr<UUserWidget> QuestJournalWidgetClass;

	/** ListenServer 下是否允许非房主远端客户端使用 F5/F9 快捷存读档（默认仅房主/独立服务端允许） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "SDQ|Save")
	bool bAllowRemoteClientQuickSaveLoad = false;

protected:
	virtual void BeginPlay() override;

	void SelectOption1() { SelectNonBlockingOption(0); }
	void SelectOption2() { SelectNonBlockingOption(1); }
	void SelectOption3() { SelectNonBlockingOption(2); }
	void SelectOption4() { SelectNonBlockingOption(3); }
	void SelectNonBlockingOption(int32 OptionIndex);

	void UpdateCombinedUIInputMode();
	bool CanExecuteAuthoritativeSaveLoad(FString& OutDenyReason) const;
	TSubclassOf<UUserWidget> ResolveQuestJournalWidgetClass() const;

	bool bInteractionPromptSuppressed = false;
	bool bBlockingDialogueInputActive = false;
	bool bNonBlockingOptionsVisible = false;

	TWeakObjectPtr<USDQ_DialogueComponent> ActiveNonBlockingDialogueComp;
	TWeakObjectPtr<UUserWidget> ActiveBlockingDialogueWidget;

	UPROPERTY(Transient)
	TObjectPtr<USDQ_QuestTrackerWidget> QuestTrackerWidget;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> QuestJournalWidget;

	/** 软聚焦平滑转向状态 */
	TWeakObjectPtr<AActor> SoftFocusTargetActor;
	float SoftFocusRemainingTime = 0.0f;
	float SoftFocusInterpSpeed = 6.0f;

	/** 服务端快捷存读档防抖时间戳 */
	double LastServerSaveLoadTime = 0.0;
};
