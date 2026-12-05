// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/NI_HighLightStaticMesh.h"
#include "Components/EI_InteractableComponent.h"
#include "Ports/NI_InventoryInteractionAdapter.h"
#include "NI_PickupInteractionComponent.generated.h"

class UNI_InventoryBaseComponent;
class UNI_ItemComponent;
class UEI_InteractorComponent;

UCLASS(ClassGroup = (Inventory), meta = (BlueprintSpawnableComponent))
class NORMALINVENTORYLEVEL_API UNI_PickupInteractionComponent : public UEI_InteractableComponent, public INI_InventoryInteractionAdapter
{
	GENERATED_BODY()

public:
	UNI_PickupInteractionComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//~ Begin INI_InventoryInteractionAdapter Interface
	virtual bool IsInteractionActive() const override { return UEI_InteractableComponent::IsInteractionActive(); }
	virtual void SetInteractionActiveAuthority(bool bActive) override { UEI_InteractableComponent::SetInteractionActiveAuthority(bActive); }
	virtual float GetInteractionPriority() const override { return static_cast<float>(UEI_InteractableComponent::GetInteractionPriority()); }
	//~ End INI_InventoryInteractionAdapter Interface

protected:
	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnItemFocused(bool bFocused, AActor* Interactor);
	virtual void OnItemFocused_Implementation(bool bFocused, AActor* Interactor);

	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Interaction")
	void OnItemInteracted(AActor* Interactor);
	virtual void OnItemInteracted_Implementation(AActor* Interactor);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Highlight",
		meta = (ToolTip = "拾取物高亮等级：被玩家 Hover 时该物件使用的描边颜色/强度对应的品质（Common/Rare/Epic 等）。仅影响视觉反馈，不影响掉落逻辑。"))
	ENI_ItemQuality HighlightQuality = ENI_ItemQuality::Common;

private:
	UFUNCTION()
	void HandleInteract(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void HandleHoverUpdated(bool bIsHovering, UEI_InteractorComponent* HoveringInteractor, UEI_InteractableComponent* Interactable);

	UNI_ItemComponent* ResolveItemComponent() const;
	UNI_HighLightStaticMesh* ResolveItemMesh() const;
	UNI_InventoryBaseComponent* ResolveInventoryComponent(AActor* Interactor) const;
	void RefreshDisplayTextFromItem();
};
