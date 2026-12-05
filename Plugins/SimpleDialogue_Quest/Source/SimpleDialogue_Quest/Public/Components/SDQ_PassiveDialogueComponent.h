// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "TimerManager.h"
#include "SDQ_PassiveDialogueComponent.generated.h"

class APawn;
class USDQ_DialogueAsset;
class USDQ_DialogueComponent;
class USDQ_PlayerQuestComponent;

UENUM(BlueprintType)
enum class ESDQ_PassiveBusyPolicy : uint8
{
	WaitUntilFree,
	Skip,
	ForceInterrupt
};

UENUM(BlueprintType)
enum class ESDQ_PassiveTriggerResult : uint8
{
	Triggered,
	QueuedWaitingForFree,
	RejectedDisabled,
	RejectedNoAuthority,
	RejectedInvalidTarget,
	RejectedBusySkipped,
	RejectedOnCooldown,
	RejectedOutOfRange,
	RejectedLineOfSightBlocked,
	RejectedNPCLocked,
	RejectedNoValidDialogue,
	RejectedSessionStartFailed
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDQ_OnPassiveDialogueTriggered, AActor*, TargetPlayer, class USDQ_DialogueAsset*, DialogueAsset, ESDQ_PassiveTriggerResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSDQ_OnPassiveDialogueRejected, AActor*, TargetPlayer, ESDQ_PassiveTriggerResult, Reason);
DECLARE_DELEGATE_RetVal_OneParam(bool, FSDQ_CanPassiveTriggerNativeDelegate, AActor* /*TargetPlayer*/);

USTRUCT()
struct FSDQ_PendingPassiveRequest
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TWeakObjectPtr<USDQ_PlayerQuestComponent> PlayerQuestComp;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> OriginalTargetActor;

	UPROPERTY(Transient)
	TObjectPtr<USDQ_DialogueAsset> ExplicitDialogueAsset = nullptr;

	bool bUseExplicitAsset = false;
	bool bEvaluateConditions = true;
	bool bBypassCooldown = false;
	bool bForceCheckLineOfSight = false;
	double EnqueueWorldTimeSeconds = 0.0;
	double AccumulatedPollSeconds = 0.0;
};

/**
 * Server-authoritative component for NPC-initiated passive or forced dialogues.
 * Keeps passive dialogue assets isolated from USDQ_DialogueComponent::AvailableDialogues,
 * enforces per-player/global cooldowns, Non-Blocking resume distance safety, optional LOS,
 * and WaitUntilFree / Skip / ForceInterrupt busy policies without built-in collision volumes.
 */
UCLASS(ClassGroup=(Narrative), meta=(BlueprintSpawnableComponent, DisplayName="SDQ Passive Dialogue Component"))
class SIMPLEDIALOGUE_QUEST_API USDQ_PassiveDialogueComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USDQ_PassiveDialogueComponent();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	bool bEnablePassiveDialogue = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	TArray<TObjectPtr<class USDQ_DialogueAsset>> PassiveDialogues;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	bool bFallbackToAvailableDialogues = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	ESDQ_PassiveBusyPolicy BusyPolicy = ESDQ_PassiveBusyPolicy::WaitUntilFree;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	float MaxQueueWaitSeconds = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	float PerPlayerCooldownSeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	float GlobalCooldownSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	float MaxTriggerDistance = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	bool bRequireLineOfSight = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue|LineOfSight")
	TEnumAsByte<ECollisionChannel> LineOfSightTraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue|LineOfSight", meta = (ClampMin = "0.0", Units = "cm"))
	float NonPawnEyeHeightOffset = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	bool bStopTargetMovementOnTrigger = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue")
	bool bSoftFocusSpeakerOnTrigger = true;

	/** 强打断优先级（仅在 BusyPolicy == ForceInterrupt 且目标处于抗打断保护窗口内时比较；更高优先级可覆盖） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue|Interrupt")
	int32 InterruptPriority = 0;

	/** 被动对话成功启动后为玩家提供的抗打断保护窗口时长（秒），防止多 NPC 同时 ForceInterrupt 互相抢夺 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Passive Dialogue|Interrupt", meta = (ClampMin = "0.0", Units = "s"))
	float InterruptProtectionSeconds = 1.5f;

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Passive Dialogue|Events")
	FSDQ_OnPassiveDialogueTriggered OnPassiveDialogueTriggered;

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Passive Dialogue|Events")
	FSDQ_OnPassiveDialogueRejected OnPassiveDialogueRejected;

	FSDQ_CanPassiveTriggerNativeDelegate OnCanTriggerTargetFilter;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	ESDQ_PassiveTriggerResult TryTriggerPassiveDialogue(AActor* TargetPlayer, bool bBypassCooldown = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	ESDQ_PassiveTriggerResult TryTriggerSpecificDialogue(AActor* TargetPlayer, class USDQ_DialogueAsset* DialogueAsset, bool bEvaluateConditions = true, bool bBypassCooldown = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	ESDQ_PassiveTriggerResult TryTriggerPassiveDialogueForNearestPlayer(float MaxSearchRadius = 600.0f, bool bCheckLineOfSight = false, bool bBypassCooldown = false);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	void CancelPendingRequestsForPlayer(AActor* TargetPlayer);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	void CancelAllPendingRequests();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Passive Dialogue")
	void ResetCooldowns();

	UFUNCTION(BlueprintPure, Category = "Narrative|Passive Dialogue")
	bool CanTriggerPassiveDialogue(AActor* TargetPlayer, bool bIgnoreCooldown = false) const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Passive Dialogue")
	bool HasPendingRequestForPlayer(AActor* TargetPlayer) const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Passive Dialogue")
	bool IsPlayerOnCooldown(AActor* TargetPlayer) const;

	class USDQ_DialogueAsset* SelectBestPassiveDialogue(AActor* Interactor) const;

private:
	UPROPERTY(Transient)
	TArray<FSDQ_PendingPassiveRequest> PendingRequests;

	TMap<TWeakObjectPtr<const USDQ_PlayerQuestComponent>, double> LastPlayerTriggerTimes;
	double LastGlobalTriggerTime = 0.0;
	bool bHasGlobalTriggerTime = false;
	bool bIsProcessingPendingQueue = false;
	FTimerHandle QueuePollTimerHandle;

	USDQ_DialogueComponent* ResolveDialogueComponent() const;
	bool ResolveTargetContext(
		AActor* TargetPlayer,
		USDQ_PlayerQuestComponent*& OutPQC,
		AActor*& OutInteractor,
		APawn*& OutPawn) const;
	bool IsOnGlobalCooldownInternal() const;
	bool IsPlayerOnCooldownInternal(const USDQ_PlayerQuestComponent* PQC) const;
	bool IsDialogueWithinAllowedRange(
		const USDQ_DialogueAsset* SelectedAsset,
		const AActor* Interactor,
		const APawn* TargetPawn) const;
	bool HasLineOfSightToTarget(const AActor* Interactor, const APawn* TargetPawn) const;
	bool IsNPCLockedByOther(
		const USDQ_DialogueComponent* DialogueComp,
		const USDQ_PlayerQuestComponent* TargetPQC,
		const AActor* TargetInteractor) const;
	bool PassesTargetEligibilityFilter(AActor* TargetPlayer) const;
	bool IsTargetPlayerBusy(const USDQ_PlayerQuestComponent* TargetPQC) const;
	bool IsBlockedByInterruptProtection(const USDQ_PlayerQuestComponent* TargetPQC) const;
	void RecordInterruptProtectionNow(const USDQ_PlayerQuestComponent* TargetPQC);
	void ClearInterruptProtectionOwnedBySelf();
	USDQ_DialogueAsset* SelectBestPassiveDialogueForTarget(
		const USDQ_DialogueComponent* DialogueComp,
		AActor* Interactor,
		const APawn* TargetPawn,
		bool bRequireRangeAndStartNode,
		ESDQ_PassiveTriggerResult* OutRejectReason = nullptr) const;

	ESDQ_PassiveTriggerResult TryTriggerInternal(
		AActor* TargetPlayer,
		USDQ_DialogueAsset* ExplicitDialogueAsset,
		bool bUseExplicitAsset,
		bool bEvaluateConditions,
		bool bBypassCooldown,
		bool bForceCheckLineOfSight,
		bool bBroadcastEvents,
		USDQ_DialogueAsset** OutSelectedAsset = nullptr);

	void EnqueuePendingRequest(
		USDQ_PlayerQuestComponent* PQC,
		AActor* OriginalTargetActor,
		USDQ_DialogueAsset* ExplicitDialogueAsset,
		bool bUseExplicitAsset,
		bool bEvaluateConditions,
		bool bBypassCooldown,
		bool bForceCheckLineOfSight);
	void RemovePendingRequestForPQC(const USDQ_PlayerQuestComponent* PQC);
	void StartQueuePollTimerIfNeeded();
	void StopQueuePollTimerIfIdle();
	void ProcessPendingQueue();
	void RecordTriggerCooldownNow(const USDQ_PlayerQuestComponent* PQC);
};
