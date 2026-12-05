// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/NI_HighLightStaticMesh.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "NI_ItemBaseActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UNI_ItemComponent;
struct FStreamableHandle;

UCLASS()
class NORMALINVENTORY_API ANI_ItemBaseActor : public AActor
{
	GENERATED_BODY()

public:
	/**
	 * 场景拾取物基类。
	 * 组合 `UNI_ItemComponent` 承载物品数据，组合交互盒提供拾取检测入口。
	 */
	ANI_ItemBaseActor();

	UFUNCTION(BlueprintPure, Category = "Inventory|Item")
	UNI_ItemComponent* GetItemComponent() const { return ItemComponent; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Item")
	UNI_HighLightStaticMesh* GetItemMesh() const { return ItemMesh; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Item")
	UBoxComponent* GetInteractionBox() const { return InteractionBox; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
	UActorComponent* GetPickupInteractionComponent() const { return PickupInteractionComponent; }

	UFUNCTION(BlueprintCallable, Category = "Inventory|Interaction")
	bool CanPickup(const AActor* Interactor) const;

	UFUNCTION(BlueprintCallable, Category = "Inventory|Interaction")
	void SetPickupActiveAuthority(bool bActive);

	UFUNCTION(BlueprintCallable, Category = "Inventory|Interaction")
	float GetPickupPriority(const AActor* Interactor) const;

	UFUNCTION(BlueprintPure, Category = "Inventory|Highlight")
	ENI_ItemQuality GetHighlightQuality() const { return HighlightQuality; }

	static void SetDefaultPickupInteractionComponentClass(TSubclassOf<UActorComponent> InClass);
	static TSubclassOf<UActorComponent> GetDefaultPickupInteractionComponentClass();

	/**
	 * 焦点变化扩展点。
	 * 在默认高亮之外追加蓝图表现（粒子、UI、音效）。
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnItemFocused(bool bFocused, const AActor* Interactor);

	/**
	 * 成功进入库存后的扩展点。
	 * 推荐用于播放拾取反馈或上报统计。
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnItemInteracted(AActor* Interactor);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Refreshes the generic pickup mesh from the manifest's ItemDefinition. */
	void RefreshItemVisualFromDefinition();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "拾取物根组件。用于承载世界位置和其他组件的层级。"))
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "拾取物显示网格组件。负责世界中的物品外观和高亮表现。"))
	TObjectPtr<UNI_HighLightStaticMesh> ItemMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "拾取交互碰撞盒。玩家或交互者进入范围后可触发拾取逻辑。"))
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "物品数据组件。保存该世界拾取物对应的 ItemDefinition 或运行时 Manifest。"))
	TObjectPtr<UNI_ItemComponent> ItemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components")
	TObjectPtr<UActorComponent> PickupInteractionComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Interaction",
		meta = (ToolTip = "拾取优先级。同一位置有多个可拾取物时，数值越高越优先被选择。"))
	float InteractionPriority = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Highlight",
		meta = (ToolTip = "拾取物高亮品质。用于决定世界高亮颜色或稀有度表现。"))
	ENI_ItemQuality HighlightQuality = ENI_ItemQuality::Common;

	/**
	 * Opt-in for derived pickup Blueprints that want to use
	 * ItemDefinition.WorldStaticMesh automatically. The exact native
	 * ANI_ItemBaseActor class always uses the definition mesh; derived classes
	 * default to false so existing bespoke visuals are never overwritten.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Inventory|Visual")
	bool bUseDefinitionWorldMesh = false;

private:
	void CancelPendingVisualLoad();

	TSharedPtr<FStreamableHandle> VisualLoadHandle;
	uint64 VisualGeneration = 0;
};
