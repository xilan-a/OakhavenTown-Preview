// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/EI_InteractableComponent.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "NI_InventoryInteractionComponent.generated.h"

class UNI_InventoryBaseComponent;
class UEI_InteractorComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_ShopOpened, AActor*, Customer);

UCLASS(ClassGroup = (Inventory), meta = (BlueprintSpawnableComponent))
class NORMALINVENTORYLEVEL_API UNI_InventoryInteractionComponent : public UEI_InteractableComponent, public INI_InventoryInteractionAdapter
{
	GENERATED_BODY()

public:
	UNI_InventoryInteractionComponent();

	virtual void BeginPlay() override;

	//~ Begin INI_InventoryInteractionAdapter Interface
	virtual bool IsInteractionActive() const override { return UEI_InteractableComponent::IsInteractionActive(); }
	virtual void SetInteractionActiveAuthority(bool bActive) override { UEI_InteractableComponent::SetInteractionActiveAuthority(bActive); }
	virtual float GetInteractionPriority() const override { return static_cast<float>(UEI_InteractableComponent::GetInteractionPriority()); }
	//~ End INI_InventoryInteractionAdapter Interface

	UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
	UNI_InventoryBaseComponent* GetShopInventory() const;

	UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
	UNI_InventoryBaseComponent* ResolveCustomerInventory(AActor* Customer) const;

	UFUNCTION(BlueprintCallable, Category = "Inventory|Shop")
	bool CanOpenShop(AActor* Customer) const;

	UFUNCTION(BlueprintCallable, Category = "Inventory|Shop")
	bool OpenShop(AActor* Customer);

	UPROPERTY(BlueprintAssignable, Category = "Inventory|Shop",
		meta = (ToolTip = "商店被打开时触发（仅服务器/权威端责任域内有意义）。参数 Customer 是当前发起交互的玩家。用于打开 UI、播放特效、或启动新手引导。"))
	FNI_ShopOpened OnShopOpened;

protected:
	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnInventoryFocused(bool bFocused, AActor* Interactor);
	virtual void OnInventoryFocused_Implementation(bool bFocused, AActor* Interactor);

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnInventoryInteracted(AActor* Interactor);
	virtual void OnInventoryInteracted_Implementation(AActor* Interactor);

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Shop")
	void OnShopOpenedEvent(AActor* Customer);
	virtual void OnShopOpenedEvent_Implementation(AActor* Customer);

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Shop")
	void OnShopFocused(bool bFocused, AActor* Customer);
	virtual void OnShopFocused_Implementation(bool bFocused, AActor* Customer);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop",
		meta = (ToolTip = "商店库存组件的名称。当同一 Actor 上挂了多个 UNI_InventoryBaseComponent 时，通过这个名字指定哪个是商店库存。留空则自动取第一个。"))
	FName ShopInventoryComponentName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop",
		meta = (ToolTip = "是否在 BeginPlay 时自动按下方规则配置商店库存（包括 bMarkInventoryAsShop、销售规则等）。关闭后需自行在蓝图/C++ 中初始化 InventoryComponent。"))
	bool bAutoConfigureShopInventory = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "是否把目标 Inventory 标记为“商店”。编辑商店交互、UI 显示价格列等都依赖该标记。"))
	bool bMarkInventoryAsShop = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "是否允许外部（玩家）与商店库存交互。关闭则即使玩家按 E也无法打开商店（适合临时关闭或触发引导时）。"))
	bool bEnableExternalInventoryInteraction = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop|Rules",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "商店是否向玩家出售物品（即商店把东西卖给玩家）。关闭后玩家只能浏览或行走，不能购买。"))
	bool bCanSellToPlayers = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop|Rules",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "商店是否接受玩家售出（即玩家卖东西给商店）。默认关闭，NPC 商店通常不回购。"))
	bool bCanBuyFromPlayers = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop|Rules",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "商店库存是否无限。开启：买买不消耗库存；关闭：按库存数量限制，卖完后该商品不再刷新。"))
	bool bHasInfiniteStock = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop|Rules",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "是否把玩家卖给商店的物品存入商店库存。开启后玩家能再从商店把自己卖出的东西买回；关闭时购入物品会消失。"))
	bool bStoresPurchasedItems = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop|Rules",
		meta = (EditCondition = "bAutoConfigureShopInventory",
			ToolTip = "商店购买玩家物品时是否需要它自己有足够的货币。开启：商店破产时无法再购买；关闭：商店货币无限，总能收购玩家物品。"))
	bool bRequiresMoneyToBuyFromPlayers = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Highlight",
		meta = (ToolTip = "容器悬停描边高亮材质。留空则不应用悬停描边。"))
	TSoftObjectPtr<UMaterialInterface> HoverHighlightMaterial;

private:
	UFUNCTION()
	void HandleInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void HandleHoverUpdated(bool bIsHovering, UEI_InteractorComponent* HoveringInteractor, UEI_InteractableComponent* Interactable);

	UNI_InventoryBaseComponent* ResolveTargetInventory() const;
	UNI_InventoryBaseComponent* ResolveInteractorInventory(AActor* Interactor) const;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HoverHighlightMID;

	bool bHoverHighlightLoadAttempted = false;
};
