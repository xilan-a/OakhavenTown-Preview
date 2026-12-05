// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "Types/EI_InteractableData.h"
#include "Ports/EI_InteractableInterface.h"
#include "EI_InteractableComponent.generated.h"

class UEI_InteractorComponent;
class UUserWidget;
class USkeletalMeshComponent;
class UAnimMontage;
class UAnimInstance;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnUpdateWidgetInfo, UEI_InteractableComponent*, Interactable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnOverlapUpdated, bool, bIsOverlapping, UEI_InteractorComponent*, OverlappingInteractor, UEI_InteractableComponent*, Interactable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnHoverUpdated, bool, bIsHovering, UEI_InteractorComponent*, HoveringInteractor, UEI_InteractableComponent*, Interactable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInteractionPercentageUpdated, float, Percentage, UEI_InteractableComponent*, Interactable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteract, UEI_InteractorComponent*, Interactor, UEI_InteractableComponent*, Interactable, bool, bIsLocal);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FOnInteractWithTrigger, UEI_InteractorComponent*, Interactor, UEI_InteractableComponent*, Interactable, bool, bIsLocal, EEI_InteractionTriggerType, TriggerType, FGameplayTag, ActionOptionTag);
DECLARE_MULTICAST_DELEGATE_FiveParams(FOnInteractWithTriggerNative, UEI_InteractorComponent*, UEI_InteractableComponent*, bool, EEI_InteractionTriggerType, FGameplayTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteractionFailed, UEI_InteractorComponent*, Interactor, UEI_InteractableComponent*, Interactable, EEI_InteractionTriggerType, FailType);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteractionDenied, UEI_InteractorComponent*, Interactor, UEI_InteractableComponent*, Interactable, const FText&, DenyReason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteractionPhaseChanged, UEI_InteractableComponent*, Interactable, EEI_InteractionPhase, NewPhase, EEI_InteractionPhase, OldPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnOccupancyChanged, UEI_InteractableComponent*, Interactable, UEI_InteractorComponent*, Occupier);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnInteractionAligningStarted, UEI_InteractableComponent*, Interactable, UEI_InteractorComponent*, Interactor, const FTransform&, TargetSyncTransform);

UCLASS(ClassGroup=(Custom),
	meta=(BlueprintSpawnableComponent, PrioritizeCategories="Behaviour"),
	AutoExpandCategories=("Behaviour"))
// 3A 工业级优化：基类降级为轻量级 USceneComponent，移除每一个世界交互物组件上沉重的
// UPrimitiveComponent 物理 BodyInstance 与渲染状态代理开销，提示 UI 由本地 Interactor 的单例 Presenter 统一呈现。
class EXAMPLEINTERACTION_API UEI_InteractableComponent : public USceneComponent, public IEI_InteractableInterface
{
	GENERATED_BODY()


public:
	UEI_InteractableComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	int32 GetInteractionPriority() const { return InteractionPriority; }
	void SetInteractionPriority(int32 InPriority);

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void BeginDestroy() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Behaviour",
		meta = (ToolTip = "Priority used when multiple interactable components are hit. Higher values win."))
	int32 InteractionPriority = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Behaviour",
		meta = (ToolTip = "Whether this interactable starts active at BeginPlay."))
	bool bStartWithInteractionActive = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Widget|Socket",
		meta = (ToolTip = "If enabled, this widget component snaps to the first owner component socket named InteractionWidgetSocketName at BeginPlay."))
	bool bAutoAttachToInteractionWidgetSocket = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Widget|Socket",
		meta = (EditCondition = "bAutoAttachToInteractionWidgetSocket", ToolTip = "Socket searched on the owner's scene components for automatic prompt placement. Default: InteractionPrompt."))
	FName InteractionWidgetSocketName = TEXT("InteractionPrompt");

	// 3A 工业级演进：交互方位角限制 (MaxInteractionAngle)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnReplicated_InteractableData, Category = "Detection",
		meta = (ClampMin = "0.0", ClampMax = "180.0", ToolTip = "交互方位角限制 (度)。180度代表全方位可交互；设为75度则仅允许从物体正前方±75度扇区内交互。"))
	float MaxInteractionAngle = 180.f;

	// 3A 工业级演进：提示可见方位角限制 (MaxPromptVisibleAngle)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnReplicated_InteractableData, Category = "Detection",
		meta = (ClampMin = "0.0", ClampMax = "180.0", ToolTip = "提示可见方位角限制 (度)。默认 180 度。当开启 bShowPromptWhenLocked 时，玩家在此角度内可看到带锁提示，即使未进入 MaxInteractionAngle。"))
	float MaxPromptVisibleAngle = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnReplicated_InteractableData, Category = "Detection",
		meta = (ToolTip = "当开启时，即使未进入交互扇区，只要处于提示扇区且被锁定时也显示带锁提示。"))
	bool bShowPromptWhenLocked = false;

	// 3A 工业级演进：服务端并发占用互斥锁 (Server Occupancy Lock)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnReplicated_InteractableData, Category = "Interaction",
		meta = (ToolTip = "是否允许多人同时并发交互。false 表示独占锁。"))
	bool bAllowConcurrentInteractors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnReplicated_InteractableData, Category = "Interaction",
		meta = (ToolTip = "交互提交完成后是否继续保持该交互者的独占锁，直至显式释放或交互者掉线销毁。"))
	bool bPersistOccupancyAfterCommit = false;

public:
	UPROPERTY(ReplicatedUsing = OnRep_OccupyingInteractor)
	TWeakObjectPtr<UEI_InteractorComponent> OccupyingInteractor;

	UPROPERTY(ReplicatedUsing = OnRep_OccupancyState)
	bool bIsExclusivelyOccupied = false;

	UPROPERTY(ReplicatedUsing = OnRep_OccupyingInteractor)
	bool bHasPersistedCommitOccupancy = false;

	UFUNCTION()
	void OnRep_OccupyingInteractor();

	UFUNCTION()
	void OnRep_OccupancyState();

	// 3A 工业级演进：多阶段交互生命周期
	UPROPERTY(ReplicatedUsing = OnRep_CurrentPhase, BlueprintReadOnly, Category = "Interaction|Phase")
	EEI_InteractionPhase CurrentPhase = EEI_InteractionPhase::Idle;

	UFUNCTION()
	void OnRep_CurrentPhase(EEI_InteractionPhase OldPhase);

	UPROPERTY(ReplicatedUsing = OnRep_ServerCooldownEndTime)
	double ServerCooldownEndTime = 0.0;

	UFUNCTION()
	void OnRep_ServerCooldownEndTime();

	// 3A 工业级演进：多人联机动画擦除量化进度同步 (Replicated Quantized Scrubbing Progress)
	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedInteractionPercentage)
	uint8 ReplicatedInteractionPercentage = 0;

	UFUNCTION()
	void OnRep_ReplicatedInteractionPercentage();

	// 3A 工业级演进：单目标多动作专属标识标签 (Contextual Action Option)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction|Option",
		meta = (Categories = "Interaction.Action", ToolTip = "GameplayTag identifying this component's specific action option (e.g. Interaction.Action.Open, Interaction.Action.Lockpick)."))
	FGameplayTag ActionTag;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Interaction|Option",
		meta = (Categories = "Interaction.Action", ToolTip = "GameplayTag of the currently active child interaction option, if any."))
	FGameplayTag ActiveInteractionOptionTag;

	// 3A 工业级演进：交互对位点 (Motion Warping / Alignment Socket)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction|Alignment",
		meta = (ToolTip = "可选的对齐 Socket 名称。存在时可供 Interactor 或角色对齐吸附。默认: InteractionSyncPoint"))
	FName InteractionSyncSocketName = TEXT("InteractionSyncPoint");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction|Alignment",
		meta = (ClampMin = "0.0", ToolTip = "无对齐 Socket 且开启 Aligning 阶段时的默认站位前向偏移距离 (cm)。默认: 110.0"))
	float InteractionSyncApproachDistance = 110.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = "OnReplicated_InteractableData", Category = "Behaviour",
		meta = (ToolTip = "Text, key and interaction mode data replicated to clients."))
	FEI_InteractableData InteractableData{};

	// 3A 工业级优化：轻量化提示 Widget 配置项，默认采用 Screen 空间保证准星与提示文字清晰无残影
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Widget")
	EWidgetSpace WidgetSpace = EWidgetSpace::Screen;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Widget")
	FVector2D DrawSize = FVector2D(500.f, 500.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Widget")
	bool bDrawAtDesiredSize = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Widget")
	FVector2D Pivot = FVector2D(0.5f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Widget")
	bool bTwoSided = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Widget")
	TSubclassOf<UUserWidget> WidgetClass;

private:
	UPROPERTY(Transient)
	mutable TObjectPtr<UEI_InteractionKey> CachedInteractionKey = nullptr;
	float CurrentInteractionTime = 0.f;
	double LastInteractionTimeSeconds = -1.0;
	double LastServerProgressUpdateTimeSeconds = -1.0;
	FTimerHandle CooldownTimerHandle;
	FTimerHandle CompletionTimerHandle;
	FTimerHandle AbortTimerHandle;
	FTimerHandle AligningTimerHandle;
	FTimerHandle StartingTimerHandle;
	FTimerHandle ServerProgressTimerHandle;
	FTimerHandle LocalPredictedAbortTimerHandle;
	float SmoothedScrubPercentage = 0.f;
	float TargetScrubPercentage = 0.f;
	bool bHasPendingScrubTarget = false;
	TWeakObjectPtr<UAnimInstance> ActiveInteractorScrubAnimInstance;
	TWeakObjectPtr<UAnimMontage> ActiveInteractorScrubMontage;
	TWeakObjectPtr<UAnimInstance> ActiveInteractableScrubAnimInstance;
	TWeakObjectPtr<UAnimMontage> ActiveInteractableScrubMontage;
	TWeakObjectPtr<UAnimInstance> ActiveInteractorLoopAnimInstance;
	TWeakObjectPtr<UAnimMontage> ActiveInteractorLoopMontage;
	bool bActiveLoopMontageTriggered = false;

	EEI_InteractionPhase LocalPredictedPhase = EEI_InteractionPhase::Idle;
	bool bHasLocalPredictedPhase = false;

	TSharedPtr<FStreamableHandle> PreloadStreamableHandle;
	TArray<FSoftObjectPath> LastPreloadedSoftAssetPaths;

	void ApplyAnimationScrubbing(float Percentage, UEI_InteractorComponent* Interactor);
	void StartActiveLoopMontageIfNeeded(AActor* InteractorOwner);
	void StopLoopInteractionMontage(float BlendOutTime = 0.25f);
	void NotifyReplicatedStateChanged();
	void CancelAllPhaseTimers();
	void ReleasePreloadStreamableHandle();
	void ResetInteractionProgressInternal(UEI_InteractorComponent* ScrubInteractor = nullptr);
	void UpdateReplicatedInteractionPercentage(float Percent, bool bForceFlush = false);
	void RefreshIndicatorInterfaceState(UUserWidget* UserWidget) const;
	bool IsLocallyActivelyHoldingThis() const;
	double GetCurrentServerWorldTimeSeconds() const;
	float GetEffectivePressInteractionThreshold(float EffectiveDuration) const;

	UPROPERTY(Transient)
	mutable TSubclassOf<UUserWidget> InteractionPromptWidgetClass;

	UPROPERTY(ReplicatedUsing = OnReplicated_bInteractionActive)
	bool bInteractionActive = true;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Behaviour", meta = (AllowPrivateAccess = "true"))
	bool bLocalVisualActive = true;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Behaviour", meta = (AllowPrivateAccess = "true"))
	bool bLocalPromptSuppressed = false;

	bool bIsBeingOverlapped = false;
	bool bIsBeingHovered = false;
	TWeakObjectPtr<UEI_InteractorComponent> CurrentHoveringInteractor;
	TWeakObjectPtr<UEI_InteractorComponent> CurrentOverlappingInteractor;
	TSet<TWeakObjectPtr<UEI_InteractorComponent>> ActiveOverlappingInteractors;
	TSet<TWeakObjectPtr<UEI_InteractorComponent>> ActiveHoveringInteractors;
	bool bIsAutoBridgeComponent = false;
	bool bIsNotifyDrivenQTE = false;
	bool bNotifyQTECompleted = false;
	bool bNotifyQTESectionJumped = false;
	double NotifyQTEStartTimeSeconds = 0.0;
	TWeakObjectPtr<USkeletalMeshComponent> NotifyMeshComp;
	TWeakObjectPtr<UAnimMontage> NotifyMontage;
	FName NotifySuccessSectionName = NAME_None;

	UPROPERTY(Transient)
	FEI_RuntimeQTEParams ActiveNotifyQTEParams;

public:
	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnUpdateWidgetInfo OnUpdateWidgetInfo;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnOverlapUpdated OnOverlapUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnHoverUpdated OnHoverUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnInteractionPercentageUpdated OnInteractionPercentageUpdated;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnInteract OnInteract;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnInteractWithTrigger OnInteractWithTrigger;

	FOnInteractWithTriggerNative OnInteractWithTriggerNative;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnInteract OnPredictedInteract;

	UPROPERTY(BlueprintAssignable, Category = "Behaviour")
	FOnInteractWithTrigger OnPredictedInteractWithTrigger;

	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnInteractionFailed OnInteractionFailed;

	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnInteractionDenied OnInteractionDenied;

	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnInteractionPhaseChanged OnInteractionPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Interaction")
	FOnOccupancyChanged OnOccupancyChanged;

	UPROPERTY(BlueprintAssignable, Category = "Interaction|Alignment")
	FOnInteractionAligningStarted OnInteractionAligningStarted;

public:
	void RefreshInteractableData();
	void CacheInteractionPromptWidgetClass(bool bAllowSynchronousFallback = true) const;
	void ApplyInteractionModeToWidget(UUserWidget* UserWidget) const;
	void RefreshKeyPanelWidget(UUserWidget* UserWidget) const;
	void AttachToInteractionWidgetSocket();

	UFUNCTION()
	void OnReplicated_InteractableData();

public:
	UFUNCTION()
	void UpdateOverlap(const bool bIsOverlapping, UEI_InteractorComponent* OverlappingInteractorComponent);

	UFUNCTION()
	void UpdateHover(const bool bIsHovering, UEI_InteractorComponent* HoveringInteractorComponent);

	UFUNCTION()
	void Interact(
		UEI_InteractorComponent* Interactor,
		bool bIsLocal,
		EEI_InteractionTriggerType TriggerType = EEI_InteractionTriggerType::EITT_Press,
		FGameplayTag ActionOptionTag = FGameplayTag());

	UFUNCTION()
	void PredictInteract(
		UEI_InteractorComponent* Interactor,
		EEI_InteractionTriggerType TriggerType = EEI_InteractionTriggerType::EITT_Press,
		FGameplayTag ActionOptionTag = FGameplayTag());

	UFUNCTION()
	void OnReplicated_bInteractionActive();

	UFUNCTION(BlueprintPure, Category = "Data")
	const FEI_InteractableData& GetInteractableData() const;

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	FORCEINLINE bool IsInteractionActive() const { return bInteractionActive; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	FORCEINLINE bool IsInteractionPromptLocallyEnabled() const
	{
		return bInteractionActive && bLocalVisualActive && !bLocalPromptSuppressed;
	}

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	FORCEINLINE bool IsInteractionPromptLocalVisualActive() const
	{
		return bLocalVisualActive && !bLocalPromptSuppressed;
	}

	UFUNCTION(BlueprintPure, Category = "Interaction|Prompt")
	FORCEINLINE TSubclassOf<UUserWidget> GetInteractionPromptWidgetClass() const
	{
		if (!InteractionPromptWidgetClass) CacheInteractionPromptWidgetClass(true);
		return InteractionPromptWidgetClass;
	}

	void InitializeInteractionPromptWidget(UUserWidget* UserWidget, UEI_InteractorComponent* Interactor = nullptr);
	void RefreshInteractionPromptWidget(UUserWidget* UserWidget) const;

	UFUNCTION(BlueprintPure, Category = "Detection")
	FORCEINLINE bool GetIsBeingOverlapped() const { return bIsBeingOverlapped; }

	UFUNCTION(BlueprintPure, Category = "Detection")
	FORCEINLINE bool GetIsBeingHovered() const { return bIsBeingHovered; }

	UFUNCTION()
	FORCEINLINE float GetInteractionTime() const { return CurrentInteractionTime; }

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	float GetNormalizedProgress() const;

	UFUNCTION()
	float SetCurrentInteractionTime(const float NewInteractionTime, UEI_InteractorComponent* Interactor, float OverrideDuration = -1.f);

	UE_DEPRECATED(5.7, "Please use SetInteractionActiveAuthority or SetInteractionActiveLocalVisual instead.")
	UFUNCTION(BlueprintCallable, Category = "Interaction", meta = (DeprecatedFunction, DeprecationMessage = "Please use SetInteractionActiveAuthority or SetInteractionActiveLocalVisual instead."))
	void SetInteractionActive(bool bNewActive, bool bIsLocal);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetInteractionActiveAuthority(bool bNewActive);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetInteractionActiveLocalVisual(bool bNewActive);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetInteractionType(EEI_InteractionType NewInteractionType);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetInteractionDuration(float NewDuration = 1.f);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetPressInteractionThreshold(float NewThreshold = 0.2f);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	bool CanInteract(UEI_InteractorComponent* Interactor) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Interaction")
	FEI_InteractionQueryResult QueryCanInteract(UEI_InteractorComponent* Interactor) const;

	UFUNCTION(BlueprintPure, Category = "Detection")
	bool IsLocationWithinInteractionCone(const FVector& InteractorLocation) const;

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	bool ReserveInteractable(UEI_InteractorComponent* Interactor);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void ReleaseReservation(UEI_InteractorComponent* Interactor);

	UFUNCTION(BlueprintPure, Category = "Interaction")
	bool IsOccupiedByOther(const UEI_InteractorComponent* Interactor) const;

	UFUNCTION(BlueprintPure, Category = "Interaction")
	UEI_InteractorComponent* GetOccupyingInteractor() const { return OccupyingInteractor.Get(); }

	UFUNCTION(BlueprintPure, Category = "Interaction")
	bool IsReserved() const;

	UFUNCTION(BlueprintCallable, Category = "Interaction|Phase")
	void SetCurrentPhase(EEI_InteractionPhase NewPhase);

	UFUNCTION(BlueprintPure, Category = "Interaction|Phase")
	EEI_InteractionPhase GetCurrentPhase() const { return CurrentPhase; }

	UFUNCTION(BlueprintCallable, Category = "Interaction|Phase")
	void SetLocalPredictedPhase(EEI_InteractionPhase NewPhase);

	UFUNCTION(BlueprintCallable, Category = "Interaction|Phase")
	void ClearLocalPredictedPhase();

	UFUNCTION(BlueprintPure, Category = "Interaction|Phase")
	EEI_InteractionPhase GetVisualPhase() const { return bHasLocalPredictedPhase ? LocalPredictedPhase : CurrentPhase; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Phase")
	bool HasLocalPredictedPhase() const { return bHasLocalPredictedPhase; }

	UFUNCTION(BlueprintPure, Category = "Interaction")
	float GetRemainingCooldown() const;

	UFUNCTION(BlueprintCallable, Category = "Interaction|Phase")
	void BeginInteractionPhase(UEI_InteractorComponent* Interactor);

	void AdvanceToStartingPhase(UEI_InteractorComponent* Interactor);
	void AdvanceToActiveLoopPhase(UEI_InteractorComponent* Interactor);

	void UpdateAnimationScrubbing(float Percentage, UEI_InteractorComponent* Interactor);

	UFUNCTION(BlueprintCallable, Category = "Animation")
	void StopAnimationScrubbing(float BlendOutTime = 0.25f, UEI_InteractorComponent* Interactor = nullptr);

	UFUNCTION(BlueprintPure, Category = "ExampleInteraction|Animation")
	USkeletalMeshComponent* ResolveInteractorVisualMesh(AActor* InteractorOwner) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "ExampleInteraction|Animation")
	void TriggerOneShotInteractionMontage(AActor* InteractorActor, TSoftObjectPtr<UAnimMontage> OverrideMontage, FName SectionName = NAME_None, float PlayRate = 1.0f);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PlayInteractionMontage(AActor* InteractorActor, const TSoftObjectPtr<UAnimMontage>& MontageToPlay, FName SectionName, float PlayRate);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_StopInteractionMontage(AActor* InteractorActor, const TSoftObjectPtr<UAnimMontage>& MontageToStop, float BlendOutTime);

	UFUNCTION(BlueprintPure, Category = "Interaction|Alignment")
	FTransform GetInteractionSyncTransform() const;

	bool IsAutoBridgeComponent() const { return bIsAutoBridgeComponent; }
	void SetIsAutoBridgeComponent(bool bInAutoBridge) { bIsAutoBridgeComponent = bInAutoBridge; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Option")
	FGameplayTag GetActionTag() const { return ActionTag; }

	UFUNCTION(BlueprintCallable, Category = "Interaction|Option")
	void SetActionTag(const FGameplayTag& InTag) { ActionTag = InTag; }

	UFUNCTION(BlueprintPure, Category = "Interaction|Option")
	FGameplayTag GetActiveInteractionOptionTag() const { return ActiveInteractionOptionTag; }

	UFUNCTION(BlueprintCallable, Category = "Interaction|Option")
	void SetActiveInteractionOptionTag(const FGameplayTag& InTag) { ActiveInteractionOptionTag = InTag; }

	void GetEffectiveInteractionDetails(EEI_InteractionType& OutType, float& OutDuration, float& OutDecayRate) const;

	UFUNCTION(BlueprintPure, Category = "Interaction")
	EEI_InteractionType GetInteractionType() const;

	UFUNCTION(BlueprintPure, Category = "Interaction")
	float GetInteractionDuration() const;

	UFUNCTION(BlueprintPure, Category = "Interaction|QTE")
	void GetTimedWindowBounds(float& OutWindowStart, float& OutWindowEnd, float& OutSweetSpotStart, float& OutSweetSpotEnd) const;

	UFUNCTION(BlueprintPure, Category = "Data")
	FText GetEffectiveDisplayText() const;

	UFUNCTION(BlueprintPure, Category = "Data")
	FEI_InteractableData GetEffectiveInteractableData() const;

	UFUNCTION(BlueprintPure, Category = "Interaction|QTE")
	const FEI_RuntimeQTEParams& GetActiveNotifyQTEParams() const { return ActiveNotifyQTEParams; }

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	bool CommitInteraction(UEI_InteractorComponent* Interactor);

	bool FinalizeCommitInteraction(UEI_InteractorComponent* Interactor);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void ResetInteractionCooldown();

	// 3A 工业级特性：AnimNotifyState_QTEWindow 驱动状态
	UFUNCTION(BlueprintPure, Category = "Interaction|QTE")
	bool IsNotifyDrivenQTE() const { return bIsNotifyDrivenQTE; }
	void SetNotifyDrivenQTEActive(bool bActive) { bIsNotifyDrivenQTE = bActive; }

	UFUNCTION(BlueprintPure, Category = "Interaction|QTE")
	bool IsNotifyQTECompleted() const { return bNotifyQTECompleted; }
	void SetNotifyQTECompleted(bool bCompleted) { bNotifyQTECompleted = bCompleted; }

	double GetNotifyQTEStartTime() const { return NotifyQTEStartTimeSeconds; }
	void SetNotifyQTEStartTime(double InTime) { NotifyQTEStartTimeSeconds = InTime; }
	void RegisterNotifyQTE(USkeletalMeshComponent* InMeshComp, UAnimMontage* InMontage, FName InSuccessSection);
	void UnregisterNotifyQTE();
	bool TryJumpNotifyQTESuccessSection();

	UFUNCTION(BlueprintCallable, Category = "Interaction|QTE")
	void BeginNotifyQTEWindow(const FEI_RuntimeQTEParams& InParams);

	UFUNCTION(BlueprintCallable, Category = "Interaction|QTE")
	void EndNotifyQTEWindow();

	void PreloadAssetsAsync();

	UFUNCTION(BlueprintCallable, Category = "Data")
	void SetInteractableDataBasedOnDataTable(UDataTable* DataTable, FName RowName);

	// 3A 工业级优化：优先使用本地化 FText，同时提供 FString/TCHAR* 兼容重载，杜绝多语言信息丢失
	UFUNCTION(BlueprintCallable, Category = "Data")
	void SetDisplayText(const FText& NewText);
	void SetDisplayText(const FString& NewString);
	void SetDisplayText(const TCHAR* NewString);

	UFUNCTION(BlueprintCallable, Category = "Data")
	void SetTooltipText(const FText& NewText);
	void SetTooltipText(const FString& NewString);
	void SetTooltipText(const TCHAR* NewString);

	// 3A 工业级优化：轻量化组件提供原 WidgetComponent 兼容接口
	UFUNCTION(BlueprintPure, Category = "Widget")
	EWidgetSpace GetWidgetSpace() const { return WidgetSpace; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetWidgetSpace(EWidgetSpace InSpace);

	UFUNCTION(BlueprintPure, Category = "Widget")
	FVector2D GetDrawSize() const { return DrawSize; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetDrawSize(FVector2D InDrawSize) { DrawSize = InDrawSize; }

	UFUNCTION(BlueprintPure, Category = "Widget")
	bool GetDrawAtDesiredSize() const { return bDrawAtDesiredSize; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetDrawAtDesiredSize(bool bInDrawAtDesiredSize) { bDrawAtDesiredSize = bInDrawAtDesiredSize; }

	UFUNCTION(BlueprintPure, Category = "Widget")
	FVector2D GetPivot() const { return Pivot; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetPivot(FVector2D InPivot) { Pivot = InPivot; }

	UFUNCTION(BlueprintPure, Category = "Widget")
	bool GetTwoSided() const { return bTwoSided; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetTwoSided(bool bInTwoSided) { bTwoSided = bInTwoSided; }

	UFUNCTION(BlueprintPure, Category = "Widget")
	TSubclassOf<UUserWidget> GetWidgetClass() const { return WidgetClass; }
	UFUNCTION(BlueprintCallable, Category = "Widget")
	void SetWidgetClass(TSubclassOf<UUserWidget> InWidgetClass);

	UE_DEPRECATED(5.9, "UEI_InteractableComponent no longer owns a UUserWidget instance; prompts are presented by UEI_InteractorComponent.")
	UUserWidget* GetWidget() const { return nullptr; }

	UE_DEPRECATED(5.9, "UEI_InteractableComponent no longer owns a UUserWidget instance; prompts are presented by UEI_InteractorComponent.")
	void SetWidget(UUserWidget* InWidget) { (void)InWidget; }

	UFUNCTION(BlueprintCallable, Category = "Detection")
	void SetMaxInteractionAngle(float InAngle);

	UFUNCTION(BlueprintPure, Category = "Detection")
	float GetMaxInteractionAngle() const { return MaxInteractionAngle; }

	UFUNCTION(BlueprintCallable, Category = "Detection")
	void SetMaxPromptVisibleAngle(float InAngle);

	UFUNCTION(BlueprintPure, Category = "Detection")
	float GetMaxPromptVisibleAngle() const { return MaxPromptVisibleAngle; }

	UFUNCTION(BlueprintPure, Category = "Detection")
	bool IsLocationWithinPromptCone(const FVector& InteractorLocation) const;

	UFUNCTION(BlueprintPure, Category = "Detection")
	bool GetShowPromptWhenLocked() const { return bShowPromptWhenLocked; }

	UFUNCTION(BlueprintCallable, Category = "Detection")
	void SetShowPromptWhenLocked(bool bInShow);

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetAllowConcurrentInteractors(bool bInAllow);

	UFUNCTION(BlueprintPure, Category = "Interaction")
	bool GetAllowConcurrentInteractors() const { return bAllowConcurrentInteractors; }

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void SetPersistOccupancyAfterCommit(bool bInPersist);

	UFUNCTION(BlueprintPure, Category = "Interaction")
	bool GetPersistOccupancyAfterCommit() const { return bPersistOccupancyAfterCommit; }

	UFUNCTION(BlueprintCallable, Category = "Interaction")
	void ClearPersistedOccupancy();

	UFUNCTION(BlueprintCallable, Category = "Data")
	void SetInteractableData(const FEI_InteractableData& NewData);

	// 高频路径免 LoadSynchronous 缓存获取
	UEI_InteractionKey* GetResolvedInteractionKey() const;
	void CacheInteractionKey(bool bAllowSynchronousFallback = true) const;
	void UpdateServerInteractionProgress();

	//~ Begin IEI_InteractableInterface
	virtual FEI_InteractableData EI_GetInteractionData_Implementation() const override { return InteractableData; }
	virtual bool EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const override { return CanInteract(Interactor); }
	virtual FEI_InteractionQueryResult EI_QueryInteractable_Implementation(UEI_InteractorComponent* Interactor) const override { return QueryCanInteract(Interactor); }
	virtual void EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType) override { Interact(Interactor, bIsLocal, TriggerType); }
	virtual void EI_ExecutePredictedInteraction_Implementation(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType) override { PredictInteract(Interactor, TriggerType); }
	virtual int32 EI_GetInteractablePriority_Implementation() const override { return InteractionPriority; }
	virtual bool EI_IsInteractableActive_Implementation() const override { return bInteractionActive; }
	//~ End IEI_InteractableInterface

	friend class UEI_InteractorComponent;

#if WITH_DEV_AUTOMATION_TESTS
	friend struct FEI_InteractionTestHelper;
#endif
};
