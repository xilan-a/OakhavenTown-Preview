// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_DialogueInteractableInterface.h"
#include "TimerManager.h"
#include "SDQ_ShowcaseActionPedestal.generated.h"

class ACharacter;
class ASDQ_ShowcaseNPC;
class UStaticMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;
class USDQ_DialogueAsset;
class USDQ_NarrativeSubsystem;
class USDQ_PlayerQuestComponent;
class ASDQ_ShowcaseCharacter;

UENUM(BlueprintType)
enum class ESDQ_PedestalMode : uint8
{
	BroadcastGameplayEvent,
	GiveOrRemovePlayerItem,
	ToggleInventoryFullLock,
	ModifyBlackboardDirect,
	SaveLoadOperation,
	StreamNPCToggle,
	DummyExclusiveLock,
	ResetAll,
	ModifyRelationship,      // 好感度调节模式 (展区 01 测试用)
	FuzzingBoundaryTest,     // 模糊测试、高频并发与防作弊边界测试 (展区 08 测试用)
	TriggerPassiveDialogue,  // 显式触发目标 NPC 被动/强制对话 (展区 09 测试用)
	ResetPassiveCooldowns    // 清空被动对话排队、冷却与已读记录 (展区 09 测试用)
};

/**
 * SDQ Proving Ground 多功能触发基座。
 * 实现 ISDQ_DialogueInteractableInterface，玩家通过常规 E 键射线即可直接交互执行权威测试指令。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseActionPedestal : public AActor, public ISDQ_DialogueInteractableInterface
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseActionPedestal();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** ISDQ_DialogueInteractableInterface 实现 */
	virtual void SDQ_StartDialogue_Implementation(AActor* Interactor) override;
	virtual bool SDQ_CanStartDialogue_Implementation(AActor* Interactor) const override;
	virtual FText SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const override;

	void ApplyVisualConfig();
	void RefreshLabel();
	void CancelPendingPassiveTrigger();
	void CancelPendingStreamRespawn();
	void ClearDummyExclusiveLock();

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	ESDQ_PedestalMode Mode = ESDQ_PedestalMode::BroadcastGameplayEvent;

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	FText Title;

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	FText Subtitle;

	/** 事件广播参数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal", meta = (Categories = "Event,Quest"))
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal", meta = (Categories = "Target,Enemy,Item,NPC,Event,Narrative"))
	FGameplayTag TargetTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int32 EventCount = 1;

	/** 物品与货币参数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int32 ItemQuantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int64 MoneyDelta = 0;

	/** 黑板修改参数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal", meta = (Categories = "Narrative"))
	FGameplayTag BlackboardKey;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	bool bSetFlagValue = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int32 BlackboardIntValue = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	bool bIsWorldScope = false;

	/** 目标 NPC 引用（用于流式卸载测试或补货） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	TObjectPtr<ASDQ_ShowcaseNPC> TargetNPC;

	/** 存档测试子类型：0=Save, 1=Load, 2=BadVersion, 3=LateJoin */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int32 SaveOpSubtype = 0;

	/** 好感度增量调节值（默认 +25，负数为扣除） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal")
	int32 RelationshipDelta = 25;

	/** 被动对话延时触发秒数（<=0 为立即触发；>0 如 3.0s 供测试忙时排队 WaitUntilFree） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue", meta = (ClampMin = "0.0", Units = "s"))
	float PassiveTriggerDelaySeconds = 0.0f;

	/** 是否使用范围检索最近玩家 TryTriggerPassiveDialogueForNearestPlayer */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue")
	bool bUseNearestPlayerSearch = false;

	/** 最近玩家检索半径（默认 800cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue", meta = (ClampMin = "100.0", Units = "cm", EditCondition = "bUseNearestPlayerSearch"))
	float PassiveSearchRadius = 800.0f;

	/** 范围检索最近玩家时是否附加视线遮挡检测 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue")
	bool bPassiveCheckLineOfSight = false;

	/** 触发被动对话时是否跳过冷却检查 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue")
	bool bBypassPassiveCooldown = false;

	/** 展区重置时额外关联清理的演示 NPC 列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pedestal|PassiveDialogue")
	TArray<TObjectPtr<ASDQ_ShowcaseNPC>> AdditionalResetNPCs;

protected:
	UFUNCTION()
	void OnRep_VisualConfig();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> PedestalMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UStaticMeshComponent> TopOrbMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> LabelText;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> LabelWidgetComp;

private:
	FVector RespawnLocation = FVector::ZeroVector;
	FRotator RespawnRotation = FRotator::ZeroRotator;
	FGameplayTag CachedStreamNPCTag;
	FText CachedStreamNPCName;
	FLinearColor CachedStreamNPCColor = FLinearColor(0.6f, 0.2f, 0.9f);
	bool bCachedStreamShowDistanceRings = false;
	UPROPERTY(Transient)
	TArray<TObjectPtr<USDQ_DialogueAsset>> CachedStreamDialogues;

	FTimerHandle StreamRespawnTimerHandle;
	FTimerHandle DummyLockTimerHandle;
	TWeakObjectPtr<ACharacter> ActiveDummyPawn;
	TMap<TWeakObjectPtr<AActor>, FTimerHandle> PassiveTriggerTimersByPlayer;

	void HandleRespawnStreamNPC();
	void ExecutePassiveDialogueTrigger(AActor* Interactor);

	void HandleBroadcastGameplayEvent(AActor* Interactor, USDQ_NarrativeSubsystem* NarrativeSub);
	void HandleGiveOrRemoveItem(AActor* Interactor, ASDQ_ShowcaseCharacter* Char);
	void HandleToggleInventoryFull(AActor* Interactor, ASDQ_ShowcaseCharacter* Char);
	void HandleModifyBlackboard(AActor* Interactor, UWorld* World, USDQ_PlayerQuestComponent* PQC);
	void HandleSaveLoadOperation(AActor* Interactor, APlayerController* PC, USDQ_NarrativeSubsystem* NarrativeSub, USDQ_PlayerQuestComponent* PQC);
	void HandleStreamNPCToggle(AActor* Interactor, UWorld* World, USDQ_PlayerQuestComponent* PQC);
	void HandleDummyExclusiveLock(AActor* Interactor, UWorld* World);
	void HandleResetAll(UWorld* World, USDQ_NarrativeSubsystem* NarrativeSub);
	void HandleModifyRelationship(AActor* Interactor, USDQ_PlayerQuestComponent* PQC);
	void HandleFuzzingBoundaryTest(AActor* Interactor, ASDQ_ShowcaseCharacter* Char, USDQ_PlayerQuestComponent* PQC);
	void HandleTriggerPassiveDialogue(AActor* Interactor, UWorld* World);
	void HandleResetPassiveCooldowns(UWorld* World);
};
