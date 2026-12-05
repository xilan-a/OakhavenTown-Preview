// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/EI_InteractableData.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"
#include "GameplayTagContainer.h"
#include "Components/ActorComponent.h"
#include "Engine/OverlapResult.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"
#include "EI_InteractorComponent.generated.h"

class AController;
class APawn;
class UEI_InteractableComponent;
class UEI_InteractionKey;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class ULocalPlayer;
class UUserWidget;
class UWidgetComponent;

struct FEI_InteractorDetectionPipeline;
struct FEI_InteractorPromptPresenter;
struct FEI_InteractorInputRouter;
struct FEI_InteractorLocalRunner;
struct FEI_InteractorServerValidator;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerInteract, UEI_InteractableComponent*, Interactable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractionValidated, UEI_InteractableComponent*, Interactable, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteractionValidatedWithReason, AActor*, Target, bool, bAccepted, const FString&, FailureReason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnPlayerInteractionFailed, UEI_InteractorComponent*, Interactor, AActor*, TargetActor, EEI_InteractionTriggerType, FailType);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnDetectionModeChanged, EEI_DetectionMode, NewDetectionMode);

/**
 * Used to make an AActor an interactor (player/pawn interaction initiator).
 */
UCLASS(ClassGroup=(Custom),
	meta=(BlueprintSpawnableComponent, PrioritizeCategories="Detection"),
	AutoExpandCategories = ("Detection"))
class EXAMPLEINTERACTION_API UEI_InteractorComponent : public UActorComponent
{
	GENERATED_BODY()

	friend class UEI_AnimNotifyState_QTEWindow;
	friend struct FEI_InteractorDetectionPipeline;
	friend struct FEI_InteractorPromptPresenter;
	friend struct FEI_InteractorInputRouter;
	friend struct FEI_InteractorLocalRunner;
	friend struct FEI_InteractorServerValidator;

public:
	UEI_InteractorComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

//////////////////////////////////////////// Member Variables ////////////////////////////////////////////////////

/*
 * Detection
 */

private:
	// Detection's Properties
	UPROPERTY(EditDefaultsOnly, Category = "Detection",
		meta = (ToolTip = "检测模式：Camera Proximity = 以相机方向做 Trace（第一人称/准星），Character Proximity = 以角色朝向做向前检测（第三人称）。"))
	EEI_DetectionMode DetectionMode = EEI_DetectionMode::DM_CharacterProximity;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "检测使用的碰撞通道。可交互物需要对该通道设置为 Block 才能被检测到。默认使用 Visibility 通道。"))
	TEnumAsByte<ECollisionChannel> DetectionChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "两次检测之间的间隔（秒）。0 = 每帧检测；0.1 表示每 100ms 检测一次。值越大越省性能，但响应越迟钝。"))
	float DetectionFrequency = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "检测盒体中心距离角色胶囊体中心的向前偏移量。例如 100 表示盒体在角色前方 100cm 处。"))
	float DetectionBoxForwardOffset = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "检测盒体的长宽高一半 (Half Extent)。X: 向前深度，Y: 左右宽度，Z: 上下高度。例如 (50, 100, 100) 表示一个宽 200 高 200 的交互面。"))
	FVector DetectionBoxHalfExtent = FVector(50.f, 100.f, 100.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "Character Proximity 模式下使用 SkeletalMesh 世界旋转推导前方时附加的 Yaw 修正角度。UE 默认 Character Mesh 通常需要 90 度，自定义 Mesh 可按导入朝向调整。"))
	float MeshForwardYawOffset = 90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ClampMin = "0", UIMin = "0",
			ToolTip = "服务端 Interact RPC 重新验证距离时的额外宽容量 (cm)。客户端与服务端位置存在 lag/jitter，\n允许距离 = DetectionBoxForwardOffset + DetectionBoxHalfExtent 对角线长度 + ServerValidationSlack。\n需要支持高 ping 或大幅度位移时调大；默认 200cm 能覆盖常见联机波动。"))
	float ServerValidationSlack = 200.f;

	// 3A 工业级特性：视线遮挡检测开关，开启后会向交互物发射遮挡射线，杜绝隔墙交互与透墙提示
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "是否开启视线遮挡检测，杜绝隔墙交互与透墙 UI。"))
	bool bCheckLineOfSight = true;

	// 3A 工业级特性：视线遮挡检测通道。默认为 ECC_Visibility。独立于 DetectionChannel，防止小体积交互物互相阻挡视线
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Detection",
		meta = (EditCondition = "bCheckLineOfSight", ToolTip = "视线遮挡检测通道。默认为 ECC_Visibility。独立于 DetectionChannel，防止小体积交互物互相阻挡视线。"))
	TEnumAsByte<ECollisionChannel> LineOfSightChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Example Interaction|Input",
		meta = (ToolTip = "Whether to automatically bind interaction InputActions to the owning pawn's EnhancedInputComponent. Disable when input is routed externally."))
	bool bAutoBindEnhancedInput = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction|Network",
		meta = (ClampMin = "0", UIMin = "0", ToolTip = "Per-interactor sliding-window cap for Server RPC calls per second (0 = unlimited)."))
	int32 MaxServerRpcCallsPerSecond = 60;

protected:
	// Determine if the interaction should be enabled by default
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Detection",
		meta = (ToolTip = "BeginPlay 时是否立即开始检测交互物。关闭可以等某个条件满足（如完成教程）后再用 SetDetectionActive 打开。"))
	bool bStartWithInteractionActive = true;

	// Used Internally
	bool bDetectionActive = false;
	bool bDesiredDetectionActive = false;
	float TimeSinceLastUpdate = 0.f;

	// Reference to the interactables in the overlap range
	UPROPERTY()
	TArray<TObjectPtr<UEI_InteractableComponent>> OverlappingInteractables;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UEI_InteractableComponent>> PendingOverlappingInteractables;

	// Reference to the interactable in the overlap range
	UPROPERTY()
	TObjectPtr<UEI_InteractableComponent> HoveringInteractable;

/*
 * Interaction
 */

private:
	// The keys that are active for interaction
	UPROPERTY()
	TArray<TObjectPtr<UEI_InteractionKey>> ActiveKeys = {};

	UPROPERTY()
	TArray<TObjectPtr<UEI_InteractionKey>> TriggeredKeys = {};

	TMap<TObjectKey<UEI_InteractionKey>, double> ActiveKeyPressStartSeconds;

	UPROPERTY()
	TObjectPtr<UEI_InteractionKey> DefaultInteractionKey;

	UPROPERTY()
	TObjectPtr<UEI_InteractionKey> FallbackDummyKey;

	UPROPERTY(Transient)
	mutable TObjectPtr<UEI_InteractionKey> CachedActiveDefaultKey;

	mutable FSoftObjectPath CachedActiveDefaultKeyPath;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> ManagedFallbackIMC;

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> FallbackIMCSubsystem;

	TSet<FName> InteractionPromptSuppressionSources;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Prompt",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0",
			ToolTip = "Delay in seconds before a newly hovered interaction prompt begins fading in."))
	float InteractionPromptShowDelay = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Prompt",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0",
			ToolTip = "Duration in seconds for the shared prompt to fade from transparent to fully visible."))
	float InteractionPromptFadeInDuration = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Interaction|Prompt",
		meta = (AllowPrivateAccess = "true", ClampMin = "0.0",
			ToolTip = "Duration in seconds for the shared prompt to fade out after hover or eligibility ends."))
	float InteractionPromptFadeOutDuration = 0.15f;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> InteractionPromptPresenter;

	UPROPERTY(Transient)
	TMap<TSubclassOf<UUserWidget>, TObjectPtr<UUserWidget>> PooledPromptWidgets;

	TWeakObjectPtr<UEI_InteractableComponent> PendingInteractionPromptTarget;
	TWeakObjectPtr<UEI_InteractableComponent> PresentedInteractionPromptTarget;
	FTimerHandle InteractionPromptShowTimerHandle;
	float InteractionPromptOpacity = 0.f;
	float InteractionPromptFadeStartOpacity = 0.f;
	float InteractionPromptFadeTargetOpacity = 0.f;
	float InteractionPromptFadeElapsed = 0.f;
	float InteractionPromptFadeDuration = 0.f;
	bool bInteractionPromptFadeActive = false;
	bool bPendingPresentPromptNextTick = false;
	bool bSkipNextInteractionPromptFadeTick = false;
	bool bIsPresentingInteractionPrompt = false;

	// Reused scratch containers to avoid hot-path heap allocations
	TArray<FOverlapResult> CachedOverlapResults;
	TSet<AActor*> CachedProcessedActors;
	TArray<TObjectPtr<UEI_InteractionKey>> CachedActiveKeysSnapshot;
	mutable TArray<AActor*> CachedLoSIgnoredActors;

	// Tracked AutoBridge components created by this interactor for safe reclamation
	TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<UEI_InteractableComponent>> ManagedAutoBridges;

	// Reverse registry of interactables currently reserved by this interactor (O(1) EndPlay release)
	TSet<TWeakObjectPtr<UEI_InteractableComponent>> ReservedInteractables;

	// Server RPC sliding-window rate limiter state
	double RpcRateWindowStartTime = -1.0;
	int32 RpcRateWindowCount = 0;

	// Client Mash decay sync throttling state
	double LastMashSyncSentTimeSeconds = -1.0;
	float LastMashSyncSentNormalizedProgress = -1.f;

/*
 * Delegates
 */

public:
	UPROPERTY(BlueprintAssignable, Category = "Detection",
		meta = (ToolTip = "检测模式变化时触发（Camera <-> Character）。用于切换 UI 布局、准星可见性等与检测方式相关的逻辑。"))
	FOnDetectionModeChanged OnDetectionModeChanged;
	UPROPERTY(BlueprintAssignable, Category = "Interaction",
		meta = (ToolTip = "服务端确认交互成功后在 Interactor 侧触发。业务系统应监听该事件。"))
	FOnPlayerInteract OnInteract;
	UPROPERTY(BlueprintAssignable, Category = "Interaction",
		meta = (ToolTip = "本地预测交互发起时在 Interactor 侧触发。仅用于 UI、音效、动画等可回滚表现。"))
	FOnPlayerInteract OnPredictedInteract;
	UPROPERTY(BlueprintAssignable, Category = "Interaction",
		meta = (ToolTip = "在服务端收到交互请求并经过校验后在客户端触发，通报校验成功或被拒绝的结果。"))
	FOnInteractionValidated OnInteractionValidated;
	UPROPERTY(BlueprintAssignable, Category = "Interaction",
		meta = (ToolTip = "在服务端收到交互请求并经过校验后在客户端触发，通报校验成功或被拒绝的结果，包含具体拒绝原因。"))
	FOnInteractionValidatedWithReason OnInteractionValidatedWithReason;
	UPROPERTY(BlueprintAssignable, Category = "Interaction",
		meta = (ToolTip = "QTE 判定失败或交互被中止时在 Interactor 侧触发。"))
	FOnPlayerInteractionFailed OnInteractionFailed;

/*
 * Debug
 */

protected:
	// Used for debug
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug",
		meta = (ToolTip = "是否绘制检测 Trace 调试线。开启后可以在 Viewport 中看到 Hover 的 Trace 范围与命中情况，仅用于调试，发布前应关闭。"))
	bool bShowDebugTraces = false;

#if ENABLE_DRAW_DEBUG
private:
	// 每帧持续绘制 Hover 目标。
	void DrawDetectionDebug() const;
#endif

//////////////////////////////////////////// Member Functions ////////////////////////////////////////////////////

/*
 * Detection
 */

public:
	// Toggle's the interaction on/off
	UFUNCTION(BlueprintCallable, Category = "Detection")
	void SetDetectionActive(const bool bNewActive);

	UFUNCTION(BlueprintCallable, Category = "Example Interaction|Debug")
	void SetShowDebugTraces(bool bEnable);

	UFUNCTION(BlueprintCallable, Category = "Interaction|Prompt")
	void SetInteractionPromptSuppressed(bool bSuppressed);

	UFUNCTION(BlueprintCallable, Category = "Interaction|Prompt")
	void SetInteractionPromptSuppressionSource(FName Source, bool bSuppressed);

public:
	// Used to update the whole interaction
	UFUNCTION()
	void UpdateDetection(float DeltaTime);

	// Used to get the interactable available to be hovered
	UFUNCTION()
	UEI_InteractableComponent* SelectHoveringInteractable();

	void HandleHoveringInteractableChanged(UEI_InteractableComponent* PreviousHoveringInteractable);

	void ApplyInteractionPromptSuppressionToCurrentHover();
	void HandleInteractionPromptTargetChanged(UEI_InteractableComponent* PreviousHoveringInteractable);

	UFUNCTION()
	void HandleInteractionPromptSourceUpdated(UEI_InteractableComponent* Interactable);

	bool ShouldPresentInteractionPrompt(const UEI_InteractableComponent* Interactable) const;
	bool EnsureInteractionPromptPresenter(ULocalPlayer* LocalPlayer);
	void DestroyInteractionPromptPresenter();
	void RequestInteractionPrompt(UEI_InteractableComponent* Interactable);
	void HideInteractionPrompt();
	void CancelPendingInteractionPrompt();
	void HandleInteractionPromptShowDelayElapsed();
	void PresentInteractionPrompt(UEI_InteractableComponent* Interactable);
	void ConfigureInteractionPromptPresenter(UEI_InteractableComponent* Interactable);
	void UnbindInteractionPromptWidget(UEI_InteractableComponent* Interactable, UUserWidget* UserWidget);
	void StartInteractionPromptFade(float TargetOpacity, float Duration);
	void UpdateInteractionPromptFade(float DeltaTime);
	void ApplyInteractionPromptOpacity(float Opacity);
	void FinalizeHiddenInteractionPrompt();
	static float EvaluateInteractionPromptFade(float StartOpacity, float TargetOpacity, float Elapsed, float Duration);

/*
 * Cross-Slice Contracts
 */

public:
	void RegisterReservedInteractable(UEI_InteractableComponent* Interactable);
	void UnregisterReservedInteractable(UEI_InteractableComponent* Interactable);
	bool IsActiveHoldTarget(const UEI_InteractableComponent* Interactable) const;
	void EnsureFallbackInputMappingForAction(const UInputAction* Action);

/*
 * Interaction
 */

public:
	// Used to update the inputs
	UFUNCTION(BlueprintCallable, Category = "Input")
	void InteractionInput(UEI_InteractionKey* Key, bool bPressed = false);

	UFUNCTION(BlueprintCallable, Category = "Input")
	void ResetInteractionInputState();

	/** 无参交互入口：以 DefaultInteractionKey 触发一次按压与释放 */
	UFUNCTION(BlueprintCallable, Category = "Input")
	void TryInteract();

	/** 懒绑定：把交互 InputAction 绑到本地 Pawn 的 EnhancedInput 上 */
	void TryBindInteractionInput();
	void UnbindInteractionInput();

	UFUNCTION()
	void HandleDefaultKeyInputPressed();
	UFUNCTION()
	void HandleDefaultKeyInputReleased();

	// 兼容旧蓝图/C++绑定入口
	UFUNCTION()
	void HandleKeyInputPressed(UEI_InteractionKey* Key);
	UFUNCTION()
	void HandleKeyInputReleased(UEI_InteractionKey* Key);

	/** 懒绑定完成标志 */
	bool bInteractionInputBound = false;

private:
	void HandleInputActionPressed(TWeakObjectPtr<const UInputAction> WeakAction);
	void HandleInputActionReleased(TWeakObjectPtr<const UInputAction> WeakAction);
	void RemoveFallbackInputMapping();

	UFUNCTION()
	void HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	UFUNCTION()
	void HandleOwnerPawnRestarted(APawn* Pawn);

	void DeactivateLocalControlRuntime();
	void ApplyAutoBridgeSnapshot(UEI_InteractableComponent* AutoBridge, const FEI_InteractableData& Data, int32 Priority, bool bActive, bool bDataChanged);

	TSet<TObjectKey<const UInputAction>> BoundInputActions;

	// 3A 工业级特性：服务端长按起始校验防作弊状态（支持组件与纯接口 Actor）
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> ServerHoldTarget;
	double ServerHoldStartTime = 0.0;
	double ServerCumulativeHoldSeconds = 0.0;
	double ServerLastReleaseTime = 0.0;

	// 3A 工业级修复：客户端长按目标跟踪，防止预按住走近目标导致客户端与服务端撕裂
	UPROPERTY(Transient)
	TWeakObjectPtr<UEI_InteractableComponent> ActiveHoldTarget;

	// 3A 工业级特性：跟踪当前按住或进行中的多动作选项标签
	UPROPERTY(Transient, meta = (Categories = "Interaction.Action"))
	FGameplayTag ActiveHoldActionOptionTag;

	// 3A 工业级特性：纯接口 Actor 服务端独立冷却记录表
	TMap<TObjectKey<AActor>, double> ServerActorLastInteractionTimes;

	// 3A 工业级特性：QTE Mash 连打本地高频防作弊记录
	double LastMashInputTimeSeconds = -1.0;

	UPROPERTY(Transient)
	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;

public:
	// Called every frame to update the interaction progress
	UFUNCTION()
	void UpdateInteraction(float DeltaTime);

	// 3A 工业级特性：服务端长按状态机 RPC
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BeginInteract(UEI_InteractableComponent* Interactable);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_CancelInteract(UEI_InteractableComponent* Interactable);

	// Make's sure the interaction is allowed and perform the interaction. Called on the server
	UFUNCTION(Server, Reliable, WithValidation)
	void Interact(UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag = FGameplayTag());

	// 3A 工业级特性：支持纯 Actor 接口目标与组件混合调用的服务端交互 RPC 族
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_InteractTarget(AActor* TargetActor, UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag = FGameplayTag());

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_BeginInteractTarget(AActor* TargetActor, UEI_InteractableComponent* Interactable, FGameplayTag ActionOptionTag = FGameplayTag());

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_CancelInteractTarget(AActor* TargetActor, UEI_InteractableComponent* Interactable, FGameplayTag ActionOptionTag = FGameplayTag());

	UFUNCTION(Server, Unreliable, WithValidation)
	void Server_SyncInteractionProgress(UEI_InteractableComponent* Interactable, float NewInteractionTime);

	UFUNCTION(Client, Reliable)
	void Client_OnInteractionValidated(UEI_InteractableComponent* Interactable, bool bSuccess);

	UFUNCTION(Client, Reliable)
	void Client_InteractionValidated(AActor* Target, bool bAccepted, const FString& FailureReason);

	UFUNCTION(Client, Reliable)
	void Client_OnInteractionValidationResult(AActor* Target, UEI_InteractableComponent* Interactable, bool bAccepted, const FString& FailureReason);

	void DispatchOnInteractionValidated(UEI_InteractableComponent* Interactable, bool bSuccess);
	void DispatchInteractionValidated(AActor* Target, bool bAccepted, const FString& FailureReason);
	void DispatchValidationResult(AActor* Target, UEI_InteractableComponent* Interactable, bool bAccepted, const FString& FailureReason);

	// 服务端重新校验客户端传入的 Interactable 是否在可达距离内，避免远程/伪造拾取或开箱。
	bool IsInteractableReachableByServer(const UEI_InteractableComponent* Interactable) const;

public:
	void RequestBeginInteractTarget(UEI_InteractableComponent* Interactable);
	void RequestCancelInteractTarget(UEI_InteractableComponent* Interactable);
	void RequestInteractTarget(UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag = FGameplayTag());

public:
	UFUNCTION()
	void Local_Interact(UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag = FGameplayTag());

	bool TryTriggerInteraction(
		UEI_InteractableComponent* Interactable,
		UEI_InteractionKey* Key,
		EEI_InteractionTriggerType TriggerType,
		FGameplayTag ActionOptionTag = FGameplayTag());

/*
 * Setter's
 */

public:
	UFUNCTION(BlueprintCallable, Category = "Detection")
	void SetDetectionMode(EEI_DetectionMode NewDetectionMode);

/*
 * Getter's
 */

public:
	// Used for Debug
	UFUNCTION()
	EDrawDebugTrace::Type GetDrawDebugType() const;

	UFUNCTION()
	FORCEINLINE float GetDetectionFrequency() const { return DetectionFrequency; }

	UFUNCTION(BlueprintCallable, Category = "Detection")
	FORCEINLINE EEI_DetectionMode GetDetectionMode() const { return DetectionMode; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	bool IsInteractionPromptSuppressed() const { return InteractionPromptSuppressionSources.Num() > 0; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	UWidgetComponent* GetInteractionPromptWidgetComponent() const { return InteractionPromptPresenter; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	float GetInteractionPromptShowDelay() const;

	// Get a reference to all the interactables that are currently being hovered
	UFUNCTION(BlueprintCallable, Category = "Detection")
	TArray<UEI_InteractableComponent*> GetOverlappingInteractables() const { return OverlappingInteractables; }

	// Get a reference to the interactable in the overlap range
	UFUNCTION(BlueprintCallable, Category = "Detection")
	UEI_InteractableComponent* GetHoveringInteractable() const { return HoveringInteractable; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Option")
	FGameplayTag GetActiveHoldActionOptionTag() const { return ActiveHoldActionOptionTag; }

	// 3A 工业级对齐点辅助：获取当前悬停目标的对齐变换（支持 Motion Warping 对位）
	UFUNCTION(BlueprintPure, Category = "Interaction|Alignment")
	FTransform GetCurrentInteractionSyncTransform() const;

	// 3A 工业级多动作子选项索引与切换
	UPROPERTY(BlueprintReadOnly, Category = "Interaction|Option")
	int32 SelectedOptionIndex = 0;

	UFUNCTION(BlueprintCallable, Category = "Interaction|Option")
	void SetSelectedOptionIndex(int32 InIndex);

	UFUNCTION(BlueprintCallable, Category = "Interaction|Option")
	void CycleInteractionOption(bool bForward = true);

	UFUNCTION(BlueprintPure, Category = "Interaction|Option")
	int32 GetSelectedOptionIndex() const { return SelectedOptionIndex; }

	// 统一视线遮挡检测 (Line of Sight)
	UFUNCTION(BlueprintPure, Category = "Detection")
	bool PerformLineOfSightTrace(const AActor* TargetActor, const UEI_InteractableComponent* Interactable) const;

private:
	bool IsKeyMatching(const UEI_InteractionKey* InputKey, const UEI_InteractionKey* InteractableKey) const;
	bool CanAutoInteractHeldKeyOnHover(const UEI_InteractionKey* Key, const UEI_InteractableComponent* Interactable) const;

#if WITH_DEV_AUTOMATION_TESTS
	friend struct FEI_InteractionTestHelper;
	friend class FNI_DemoLevelMultiplayerAndControlFixesTest;
#endif
};
