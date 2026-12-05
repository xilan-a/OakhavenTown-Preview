// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/EI_InteractableData.h"
#include "EI_LevelInteractableActor.generated.h"

class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UTextRenderComponent;
class UPointLightComponent;
class UEI_AnimNotifyState_QTEWindow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTelemetryEvent, const FString&, Category, const FString&, Message);

UENUM(BlueprintType)
enum class EEI_DemoStationSpecialRole : uint8
{
	None,
	BulletTimeNotifyQTE,       // B3: 触发 0.25x 子弹时间 AnimNotifyState_QTEWindow
	SharedNotifyConcurrency,   // B4: 双假人共享同一个 Notify 实例并发隔离测试
	GrantClearanceTags,        // E2 旁辅助台: 授予/移除玩家 Level3 权限与工具 Tag
	ToggleStunnedBlockTag,     // E2 旁辅助台: 切换玩家眩晕阻止 Tag
	RivalBotStartOccupy,       // F1 旁辅助台: 命令假人开始长按占用 F1
	RivalBotDisconnectDestroy, // F1 旁辅助台: 命令假人在占用中途掉线销毁
	RivalBotToggleConcurrent   // F1 旁辅助台: 切换 F1 是否允许多人并发
};

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API AEI_LevelInteractableActor : public AActor
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEI_Level_ClientTelemetryRpcRoutingTest;
#endif

public:
	AEI_LevelInteractableActor();

	virtual void PostActorCreated() override;
	virtual void PostInitializeComponents() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	void BindDelegates();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BasePedestalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> VisualIndicatorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> RotorBarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UPointLightComponent> IndicatorLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> BackboardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USkeletalMeshComponent> DummySkeletalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UEI_InteractableComponent> InteractableComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> FloatingStatusText;

	UPROPERTY(BlueprintAssignable, Category = "Telemetry")
	FOnTelemetryEvent OnTelemetryBroadcast;

	// QA 指引信息与颜色配置
	UPROPERTY(ReplicatedUsing = OnRep_PedestalColor, EditAnywhere, BlueprintReadWrite, Category = "QA Guide")
	FLinearColor PedestalColor = FLinearColor(0.15f, 0.35f, 0.65f, 1.0f);

	UPROPERTY(ReplicatedUsing = OnRep_QAGuide, EditAnywhere, BlueprintReadWrite, Category = "QA Guide")
	FString QAInstructionText = TEXT("点按 1 下 [E] 键立即触发交互");

	UPROPERTY(ReplicatedUsing = OnRep_QAGuide, EditAnywhere, BlueprintReadWrite, Category = "QA Guide")
	FString QAExpectedResultText = TEXT("按下瞬间立即完成，头顶指示球变亮绿色");

	/** 是否已由 SetQAGuide 显式指定了自定义文案（防止 SetupAs* 冲掉专属文案，同时为未指定文案的实例自动生成人话说明） */
	UPROPERTY(Replicated)
	bool bHasCustomQAGuide = false;

	UPROPERTY(ReplicatedUsing = OnRep_SpecialRole, EditAnywhere, BlueprintReadWrite, Category = "QA Guide")
	EEI_DemoStationSpecialRole SpecialRole = EEI_DemoStationSpecialRole::None;

	UPROPERTY(Replicated)
	TObjectPtr<AEI_LevelInteractableActor> LinkedTargetStation;

	UPROPERTY(Replicated)
	TObjectPtr<AEI_LevelInteractableActor> LinkedPartnerStation;

	UPROPERTY(Transient)
	TWeakObjectPtr<UEI_InteractorComponent> LastReceivedHoverInteractor;

	UPROPERTY(Transient)
	TWeakObjectPtr<UEI_InteractorComponent> LastReceivedOverlapInteractor;

	// 自定义几何体与组件挂点同步（解决 D1 货架/D2 高柜客户端变形与视线判定脱节）
	UPROPERTY(ReplicatedUsing = OnRep_CustomGeometry, EditAnywhere, BlueprintReadWrite, Category = "Geometry")
	FVector CustomPedestalScale = FVector(0.75f, 0.75f, 0.90f);

	UPROPERTY(ReplicatedUsing = OnRep_CustomGeometry, EditAnywhere, BlueprintReadWrite, Category = "Geometry")
	FVector CustomInteractableOffset = FVector(0.0f, 0.0f, 115.0f);

	UPROPERTY(ReplicatedUsing = OnRep_CustomGeometry, EditAnywhere, BlueprintReadWrite, Category = "Geometry")
	bool bHideBackboard = false;

	UPROPERTY(ReplicatedUsing = OnRep_CustomGeometry, EditAnywhere, BlueprintReadWrite, Category = "Geometry")
	FVector CustomIndicatorOffset = FVector(0.0f, 0.0f, 72.0f);

	UPROPERTY(ReplicatedUsing = OnRep_CustomGeometry, EditAnywhere, BlueprintReadWrite, Category = "Geometry")
	FVector CustomIndicatorScale = FVector(0.45f, 0.45f, 0.45f);

	UFUNCTION(BlueprintCallable, Category = "Geometry")
	void SetCustomGeometry(const FVector& InPedestalScale, const FVector& InInteractableOffset, bool bInHideBackboard = false, const FVector& InIndicatorOffset = FVector(0.0f, 0.0f, 72.0f), const FVector& InIndicatorScale = FVector(0.45f, 0.45f, 0.45f));

	UFUNCTION()
	void OnRep_CustomGeometry();

	void ApplyCustomGeometry();

	UFUNCTION()
	void OnRep_LastEventSummary();

	UFUNCTION()
	void OnRep_PedestalColor();

	UFUNCTION()
	void OnRep_QAGuide();

	UFUNCTION()
	void OnRep_SpecialRole();

	UFUNCTION()
	void OnRep_VerifiedPass();

	UFUNCTION(BlueprintCallable, Category = "QA Guide")
	void SetQAGuide(const FString& InInstruction, const FString& InExpectedResult, const FLinearColor& InPedestalColor);

	/** 若发现当前文案是旧关卡残留的默认“按 [E] 键进行交互”，自动根据当前组件真实模式推导清晰的人话说明 */
	void EnsureHumanReadableGuide();

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	bool HasOrderViolation() const { return bOrderViolationDetected; }

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	int32 GetOrderViolationCount() const { return OrderViolationCount; }

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void ResetOrderViolationState() { bOrderViolationDetected = false; OrderViolationCount = 0; }

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	bool IsVerifiedPass() const { return bHasVerifiedPass; }

	UFUNCTION()
	void HandleOverlapUpdated(bool bIsOverlapping, UEI_InteractorComponent* OverlappingInteractor, UEI_InteractableComponent* Interactable);

	UFUNCTION()
	void HandleHoverUpdated(bool bIsHovering, UEI_InteractorComponent* HoveringInteractor, UEI_InteractableComponent* Interactable);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetDisplayNameAndTooltip(const FText& InName, const FText& InTooltip);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsPress(float InDelay = 0.5f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsHold(float InDuration = 1.5f, float InDelay = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsPressAndHold(float InThreshold = 0.3f, float InDuration = 1.8f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsHoldWithDecay(float InDuration = 2.5f, float InDecayRate = 0.4f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsMash(float InDuration = 3.0f, float InIncrement = 0.20f, float InDecayRate = 0.35f, float InMaxFreq = 12.0f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupAsTimedWindow(float InDuration = 2.0f, float WinStart = 0.4f, float WinEnd = 0.85f, float SweetStart = 0.6f, float SweetEnd = 0.7f, float InAbortDuration = 0.5f);

	UFUNCTION(BlueprintCallable, Category = "Configuration")
	void SetupSixPhaseLifecycle(float AlignDur = 0.8f, float StartDur = 0.7f, float LoopDur = 1.5f, float CompDur = 1.2f, float AbortDur = 1.0f, float CooldownDur = 2.0f);

	void StartSimulatedNotifyQTE(UEI_AnimNotifyState_QTEWindow* NotifyAsset, float TotalDuration);
	void BeginLocalSimulatedNotifyQTE(UEI_AnimNotifyState_QTEWindow* LocalNotify, float TotalDuration);
	void StopActiveSimulatedNotifyQTE();

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_StartSimulatedNotifyQTE(
		bool bInEnableTimeDilation,
		float InTimeDilation,
		float InTimedWindowStart,
		float InTimedWindowEnd,
		float InTimedSweetSpotStart,
		float InTimedSweetSpotEnd,
		const FText& InOverridePromptText,
		float InTotalDuration);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_StartNotifyQTE(bool bBulletTime, float Duration);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_StopSimulatedNotifyQTE();

protected:
	UFUNCTION()
	void HandlePercentageUpdated(float Percentage, UEI_InteractableComponent* Interactable);

	UFUNCTION()
	void HandleInteractWithTrigger(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag);

	UFUNCTION()
	void HandlePredictedInteractWithTrigger(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal, EEI_InteractionTriggerType TriggerType, FGameplayTag ActionOptionTag);

	UFUNCTION()
	void HandleInteractionFailed(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType FailType);

	UFUNCTION()
	void HandleInteractionDenied(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, const FText& DenyReason);

	UFUNCTION()
	void HandleInteractionPhaseChanged(UEI_InteractableComponent* Interactable, EEI_InteractionPhase NewPhase, EEI_InteractionPhase OldPhase);

	UFUNCTION()
	void HandleOccupancyChanged(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Occupier);

	UFUNCTION()
	void HandleInteractionAligningStarted(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Interactor, const FTransform& TargetSyncTransform);

	void RefreshFloatingText();
	void UpdateIndicatorColor(EEI_InteractionPhase Phase);
	void UpdateStationTickEnabled();
	void ForwardToLocalPlayerHUD(const FString& Category, const FString& Message, UEI_InteractorComponent* SourceInteractor = nullptr);
	void ExecuteSpecialStationRole(UEI_InteractorComponent* Interactor, EEI_InteractionTriggerType TriggerType);

private:
	UPROPERTY(Transient)
	TObjectPtr<UEI_AnimNotifyState_QTEWindow> ActiveNotifyState;

	float RemainingNotifyTime = 0.f;
	bool bDelegatesBound = false;
	bool bTrackedOverlap = false;
	bool bTrackedHover = false;
	bool bOrderViolationDetected = false;
	UPROPERTY(ReplicatedUsing = OnRep_VerifiedPass)
	bool bHasVerifiedPass = false;
	int32 OrderViolationCount = 0;

	float LastPercentage = 0.f;
	float DisplayedVisualPercentage = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_LastEventSummary)
	FString LastEventSummary = TEXT("等待操作...");

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEI_Challenger_OccupancyLockIsolationTest;
	friend class FEI_Challenger_HoldAngleRestrictionsTest;
	friend class FEI_Challenger_NotifyQTEReplicationTest;
#endif
};

using AEI_DemoInteractableActor = AEI_LevelInteractableActor;
