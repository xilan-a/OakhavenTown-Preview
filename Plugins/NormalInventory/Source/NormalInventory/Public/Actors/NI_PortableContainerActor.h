// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Types/NI_ItemInstanceId.h"
#include "NI_PortableContainerActor.generated.h"

class AActor;

/**
 * 便携容器运行时交互 Actor：在服务端由开启的容器物品（如空间折叠袋）动态生成并挂载，
 * 复用标准容器交互与胸部网格通道向拥有者提供隔离物品存储，关闭或移出物品时回写并销毁。
 */
UCLASS(NotPlaceable)
class NORMALINVENTORY_API ANI_PortableContainerActor : public ANI_InventoryInteractableActor
{
	GENERATED_BODY()

public:
	ANI_PortableContainerActor(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void OnRep_Owner() override;
	virtual bool ShouldCreateInteractionComponent() const override { return false; }

	/** 配置便携容器关联的原物品实例 ID、网格列数与跟随挂载目标。 */
	void ConfigurePortableContainer(
		AActor* InAttachTarget,
		const FNI_ItemInstanceId& InBagInstanceId,
		int32 InGridColumns);

	UFUNCTION(BlueprintPure, Category = "Inventory|Container")
	const FNI_ItemInstanceId& GetBackingBagItemInstanceId() const { return BackingBagItemInstanceId; }

	UFUNCTION(BlueprintPure, Category = "Inventory|Container")
	int32 GetContainerGridColumns() const { return ContainerGridColumns; }

private:
	void DisableWorldPresence();
	void NotifyOwnerOfPortableContainerReady();

	UFUNCTION()
	void OnRep_ContainerGridColumns();

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Inventory|Container",
		meta = (AllowPrivateAccess = "true"))
	FNI_ItemInstanceId BackingBagItemInstanceId;

	UPROPERTY(ReplicatedUsing = OnRep_ContainerGridColumns, BlueprintReadOnly, Category = "Inventory|Container",
		meta = (AllowPrivateAccess = "true"))
	int32 ContainerGridColumns = 3;
};
