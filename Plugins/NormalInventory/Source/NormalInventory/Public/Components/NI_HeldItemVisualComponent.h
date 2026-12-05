// Copyright @Xilan

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NI_HeldItemVisualComponent.generated.h"

class UMeshComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UChildActorComponent;
class UNI_InventoryBaseComponent;
struct FStreamableHandle;
struct FNI_ItemManifest;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FNI_OnHeldItemTagChanged,
	FGameplayTag, OldHeldItemTag,
	FGameplayTag, NewHeldItemTag);

DECLARE_MULTICAST_DELEGATE(FNI_OnHeldItemVisualApplied);

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class NORMALINVENTORY_API UNI_HeldItemVisualComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UNI_HeldItemVisualComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(
		TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void SetHeldItemTag(FGameplayTag NewHeldItemTag);

	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void ClearHeldItem();

	UFUNCTION(BlueprintPure, Category = "Inventory|Held Item")
	FGameplayTag GetHeldItemTag() const { return HeldItemTag; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Held Item")
	bool GetHeldItemManifest(FNI_ItemManifest& OutManifest) const;

	/**
	 * Marks an item as externally presented. The held tag still replicates, but this
	 * component will not create a second mesh or child actor for that item.
	 */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void AddExternallyPresentedItemTag(FGameplayTag ItemTag);

	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void RemoveExternallyPresentedItemTag(FGameplayTag ItemTag);

	UFUNCTION(BlueprintPure, Category = "Inventory|Held Item")
	bool IsHeldItemVisualExternallyManaged(FGameplayTag ItemTag) const;

	UFUNCTION(BlueprintPure, Category = "Inventory|Held Item")
	UMeshComponent* GetActiveVisualMeshComponent() const;

	/** 临时隐藏/恢复手持视觉网格（如入座、睡觉、徒手采摘/收获期间防止武器或道具穿模，按 Reason 引用计数） */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void SetHeldItemVisualSuppressed(FName Reason, bool bSuppressed);

	/** 权威端多播临时隐藏/恢复手持视觉网格，确保多人联机远端客户端同步隐藏 */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Held Item")
	void SetHeldItemVisualSuppressedAuthoritative(FName Reason, bool bSuppressed);

	UFUNCTION(BlueprintPure, Category = "Inventory|Held Item")
	bool IsHeldItemVisualSuppressed() const { return !VisualSuppressionReasons.IsEmpty(); }

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_SetHeldItemVisualSuppressed(FName Reason, bool bSuppressed);

	UPROPERTY(BlueprintAssignable, Category = "Inventory|Held Item")
	FNI_OnHeldItemTagChanged OnHeldItemTagChanged;

	FNI_OnHeldItemVisualApplied OnHeldItemVisualApplied;

protected:
	UFUNCTION()
	void OnRep_HeldItemTag(FGameplayTag PreviousHeldItemTag);

	UFUNCTION()
	void OnRep_ExternallyPresentedItemTags();

	UFUNCTION(Server, Reliable)
	void Server_SetHeldItemTag(FGameplayTag NewHeldItemTag);

	/**
	 * Server 端校验：传入的 Tag 必须实际存在于拥有者（Pawn/PC）可解析出的主背包里。
	 * 清空 Tag 不走这条检查（允许放下手中物品）。
	 */
	bool DoesOwnerHoldInventoryItemWithTag(const FGameplayTag& Tag) const;

private:
	void RefreshHeldItemVisual();
	void ApplyVisualSuppressionState();
	void ClearVisualComponents();
	void EnsureVisualComponents();
	void EnsureStaticMeshComponent();
	void EnsureSkeletalMeshComponent();
	void EnsureEquippedActorComponent();
	void CancelPendingVisualLoad();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FNI_DeepReviewHardeningTestAccess;
	friend class FNI_HardeningHeldItemVisualTest;
	friend class FNI_HardeningHeldItemHotbarSwitchTest;
	friend class FNI_DemoLevelMilestone3ChallengerTest;
	friend class FNI_DeepReviewFixTestAccess;
#endif
	void BindInventoryValidationEvents();
	USceneComponent* ResolveAttachParent(FName TargetSocket = NAME_None) const;
	void AttachVisualComponents(FName TargetSocket = NAME_None, const FTransform& ItemRelativeTransform = FTransform::Identity);

	UFUNCTION()
	void HandleOwnerInventoryViewChanged();

	UFUNCTION()
	void HandleOwnerHotbarSelectionChanged(int32 SelectedIndex, class UNI_InventoryItem* Item);

	UFUNCTION()
	void HandlePawnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	UPROPERTY(ReplicatedUsing = OnRep_HeldItemTag, VisibleInstanceOnly,
		BlueprintReadOnly, Category = "Inventory|Held Item",
		meta = (AllowPrivateAccess = "true",
			Categories = "GameItems",
			ToolTip = "当前手持物品标签。服务器修改后复制到客户端，并根据 ItemDefinition 加载手持显示网格。"))
	FGameplayTag HeldItemTag;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_ExternallyPresentedItemTags, Category = "Inventory|Held Item",
		meta = (AllowPrivateAccess = "true",
			Categories = "GameItems",
			ToolTip = "这些物品的模型由外部角色系统表现；组件仍复制 HeldItemTag，但不会再生成手持 Mesh 或 EquippedActor。"))
	FGameplayTagContainer ExternallyPresentedItemTags;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Held Item",
		meta = (ToolTip = "是否在切换快捷栏选中槽位时自动切换手持物。"))
	bool bAutoSyncHeldItemWithHotbar = false;

private:

	UPROPERTY(EditAnywhere, Category = "Inventory|Held Item",
		meta = (ToolTip = "手持物附着 Socket 名称。组件会优先查找 Owner 的角色 Mesh 或任意带该 Socket 的 SkeletalMeshComponent。"))
	FName HandSocketName = TEXT("hand_rSocket");

	UPROPERTY(EditAnywhere, Category = "Inventory|Held Item",
		meta = (ToolTip = "手持物附着后的相对位置偏移。用于微调物品在手上的位置。"))
	FVector RelativeLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Inventory|Held Item",
		meta = (ToolTip = "手持物附着后的相对旋转偏移。用于调整物品握持朝向。"))
	FRotator RelativeRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, Category = "Inventory|Held Item",
		meta = (ToolTip = "手持物附着后的相对缩放。用于适配不同角色 Mesh 或物品模型比例。"))
	FVector RelativeScale = FVector::OneVector;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> StaticMeshComponent;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> SkeletalMeshComponent;

	UPROPERTY(Transient)
	TObjectPtr<UChildActorComponent> EquippedActorComponent;

	TWeakObjectPtr<UNI_InventoryBaseComponent> BoundValidationInventory;
	TSharedPtr<FStreamableHandle> HeldItemLoadHandle;
	uint64 HeldItemVisualGeneration = 0;
	bool bLastHeldItemExternallyManaged = false;
	TSet<FName> VisualSuppressionReasons;
};
