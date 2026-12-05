// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_DialogueInteractableInterface.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Interfaces/SDQ_NarrativeShopInterface.h"
#include "TimerManager.h"
#include "Types/SDQ_ShowcaseTypes.h"
#include "SDQ_ShowcaseNPC.generated.h"

class USDQ_DialogueComponent;
class USDQ_DialogueInteractionComponent;
class USDQ_PassiveDialogueComponent;
class UTextRenderComponent;
class UWidgetComponent;
class STextBlock;

/**
 * 轻量网络复制状态摘要：让远端客户端头顶看板真实反映服务端独占锁、被动对话队列与冷却状态。
 */
USTRUCT()
struct FSDQ_ShowcaseNPCNetStatus
{
	GENERATED_BODY()

	UPROPERTY()
	FString ExclusiveLockHolderName;

	UPROPERTY()
	int32 PassiveDialogueCount = 0;

	UPROPERTY()
	bool bAnyPlayerQueued = false;

	UPROPERTY()
	bool bAnyPlayerOnCooldown = false;

	bool operator==(const FSDQ_ShowcaseNPCNetStatus& Other) const
	{
		return ExclusiveLockHolderName == Other.ExclusiveLockHolderName
			&& PassiveDialogueCount == Other.PassiveDialogueCount
			&& bAnyPlayerQueued == Other.bAnyPlayerQueued
			&& bAnyPlayerOnCooldown == Other.bAnyPlayerOnCooldown;
	}

	bool operator!=(const FSDQ_ShowcaseNPCNetStatus& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * SDQ Proving Ground 全能演示 NPC。
 * 纯 C++ 实现，包含增量缓存头顶状态看板、非阻塞双层距离环、完整 NPC 库存、商店接口与多端状态同步。
 */
UCLASS()
class SIMPLEDIALOGUE_QUESTLEVEL_API ASDQ_ShowcaseNPC : public ACharacter,
	public ISDQ_DialogueInteractableInterface,
	public ISDQ_NarrativeInventoryInterface,
	public ISDQ_NarrativeShopInterface
{
	GENERATED_BODY()

public:
	ASDQ_ShowcaseNPC();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** ISDQ_DialogueInteractableInterface 实现 */
	virtual void SDQ_StartDialogue_Implementation(AActor* Interactor) override;
	virtual bool SDQ_CanStartDialogue_Implementation(AActor* Interactor) const override;
	virtual FText SDQ_GetDialogueInteractionHint_Implementation(AActor* Interactor) const override;

	/** ISDQ_NarrativeInventoryInterface 实现 (NPC自身库存) */
	virtual bool SDQ_HasItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;
	virtual void SDQ_AddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual void SDQ_RemoveItem_Implementation(FGameplayTag ItemTag, int32 Quantity) override;
	virtual int32 SDQ_GetItemCount_Implementation(FGameplayTag ItemTag) const override;
	virtual int64 SDQ_GetMoney_Implementation() const override;
	virtual bool SDQ_HasMoney_Implementation(int64 Amount) const override;
	virtual bool SDQ_ModifyMoney_Implementation(int64 Delta) override;
	virtual bool SDQ_CanAddItem_Implementation(FGameplayTag ItemTag, int32 Quantity) const override;

	/** ISDQ_NarrativeShopInterface 实现 */
	virtual bool SDQ_OpenShop_Implementation(AActor* Customer, FName ShopComponentName) override;

	void ApplyVisualConfig();
	void SetShowDistanceRings(bool bShow);
	void SetNPCColor(const FLinearColor& NewColor);
	void RefreshStatusText();
	void UpdateReplicatedStatusSummary();
	void ResetShowcaseDialogueState();

	USDQ_DialogueComponent* GetDialogueComponent() const { return DialogueComponent; }
	USDQ_PassiveDialogueComponent* GetPassiveDialogueComponent() const { return PassiveDialogueComponent; }
	TArray<FSDQ_ShowcaseItemEntry>& GetNPCInventory() { return NPCInventory; }
	bool GetShowDistanceRings() const { return bShowDistanceRings; }

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "SDQ|NPC", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "SDQ|NPC")
	FText DisplayName;

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "SDQ|NPC")
	FLinearColor NPCColor = FLinearColor(0.2f, 0.6f, 1.0f);

protected:
	UFUNCTION()
	void OnRep_VisualConfig();

	UFUNCTION()
	void OnRep_ReplicatedStatus();

	void SyncNPCTagWithDialogueComponent();
	void UpdateBillboardOrientation();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> VisualBody;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> VisualHead;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SDQ")
	TObjectPtr<USDQ_DialogueComponent> DialogueComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SDQ")
	TObjectPtr<USDQ_DialogueInteractionComponent> DialogueInteractionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Showcase|Dialogue")
	TObjectPtr<USDQ_PassiveDialogueComponent> PassiveDialogueComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UI")
	TObjectPtr<UTextRenderComponent> OverheadStatusText;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetComponent> OverheadWidgetComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "DistanceRings")
	TObjectPtr<UStaticMeshComponent> DistanceRingInner;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "DistanceRings")
	TObjectPtr<UStaticMeshComponent> DistanceRingOuter;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	TArray<FSDQ_ShowcaseItemEntry> NPCInventory;

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int64 NPCMoney = 1000;

	UPROPERTY(ReplicatedUsing = OnRep_VisualConfig, EditAnywhere, BlueprintReadWrite, Category = "DistanceRings")
	bool bShowDistanceRings = false;

	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedStatus)
	FSDQ_ShowcaseNPCNetStatus ReplicatedStatus;

private:
	float StatusUpdateTimer = 0.f;
	FString LastStatusStr;
	TSharedPtr<STextBlock> CachedStatusTextBlock;
	FTimerHandle ServerStatusSyncTimerHandle;
};
