// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "NI_InventoryInteractableActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;
class UNI_InventoryBaseComponent;

UCLASS(Blueprintable)
class NORMALINVENTORY_API ANI_InventoryInteractableActor : public AActor
{
	GENERATED_BODY()

public:
	ANI_InventoryInteractableActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;

	UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
	UNI_InventoryBaseComponent* GetInventoryComponent() const
	{
		return InventoryComponent;
	}

	UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
	UBoxComponent* GetInteractionBox() const { return InteractionBox; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
	UStaticMeshComponent* GetDisplayMesh() const { return DisplayMesh; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
	UActorComponent* GetInventoryInteractionComponent() const
	{
		return InventoryInteractionComponent;
	}

	static void SetDefaultInventoryInteractionComponentClass(TSubclassOf<UActorComponent> InClass);
	static TSubclassOf<UActorComponent> GetDefaultInventoryInteractionComponentClass();

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnInventoryFocused(bool bFocused, const AActor* Interactor);

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnInventoryInteracted(AActor* Interactor);

protected:
	virtual void PostInitializeComponents() override;
	virtual bool ShouldCreateInteractionComponent() const { return true; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "交互 Actor 根组件。用于承载箱子、商店或其他库存 Actor 的组件层级。"))
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "可选显示网格。用于箱子、商店或容器的世界外观；交互检测由 InteractionBox 负责。"))
	TObjectPtr<UStaticMeshComponent> DisplayMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "交互检测碰撞盒。需要能被你的交互 Trace 命中，默认阻挡 Visibility 和 Camera。"))
	TObjectPtr<UBoxComponent> InteractionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "该 Actor 持有的库存组件。箱子和商店内容、交互锁、交易规则都配置在这里。"))
	TObjectPtr<UNI_InventoryBaseComponent> InventoryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Inventory|Components",
		meta = (ToolTip = "挂载的库存交互组件。负责 Hover 提示、按键触发等交互流程；打开/关闭由它驱动。"))
	TObjectPtr<UActorComponent> InventoryInteractionComponent;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Interaction",
		meta = (ToolTip = "交互优先级。同一 Trace 或选择范围内有多个可交互目标时，数值越高越优先。"))
	float InteractionPriority = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Interaction",
		meta = (ToolTip = "BeginPlay 时是否自动把 InventoryComponent 设置为允许外部交互。箱子和商店通常应保持开启。"))
	bool bEnableExternalInventoryInteraction = true;

};
