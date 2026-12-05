// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Types/NI_ItemManifest.h"
#include "NI_InventoryItem.generated.h"

class UNI_InventoryBaseComponent;
class UNI_InventoryItem;

DECLARE_MULTICAST_DELEGATE_OneParam(FNI_InventoryItemManifestChanged,
	UNI_InventoryItem*);

UCLASS()
class NORMALINVENTORY_API UNI_InventoryItem : public UObject
{
	GENERATED_BODY()

public:
	UNI_InventoryItem();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool IsSupportedForNetworking() const override { return true; }

	/** Local notification for authority-side writes and client-side replication. */
	FNI_InventoryItemManifestChanged OnItemManifestChanged;

	void SetItemManifest(const FNI_ItemManifest& Manifest);
	const FNI_ItemManifest& GetItemManifest() const;
	FNI_ItemManifest& GetItemManifestMutable();
	/** 返回已同步 TotalStackCount 到 StackableFragment 的 Manifest 副本（用于存档、丢弃与导出）。 */
	FNI_ItemManifest GetItemManifestSnapshotWithStackCount() const;
	const FNI_ItemInstanceId& GetItemInstanceId() const { return GetItemManifest().GetInstanceId(); }

	UFUNCTION(BlueprintPure, Category = "Inventory|Item")
	FGameplayTag GetItemTypeTag() const { return GetItemManifest().GetItemTypeTag(); }

	const class UNI_ItemDefinition* GetItemDefinition() const;

	bool IsStackable() const;
	int32 GetMaxStackSize() const;
	int32 GetTotalStackCount() const { return TotalStackCount; }
	void SetTotalStackCount(const int32 Count);
	int32 GetSlotIndex() const { return SlotIndex; }
	void SetSlotIndex(const int32 InSlotIndex) { SlotIndex = InSlotIndex; }

private:
	UFUNCTION()
	void OnRep_ItemManifest();

	UFUNCTION()
	void OnRep_TotalStackCount(int32 OldStackCount);

	UFUNCTION()
	void OnRep_SlotIndex(int32 OldSlotIndex);

	UNI_InventoryBaseComponent* ResolveOwnerInventory() const;

	UPROPERTY(SaveGame, VisibleAnywhere, ReplicatedUsing = OnRep_ItemManifest, Category = "Inventory|Item",
		meta = (BaseStruct = "/Script/NormalInventory.NI_ItemManifest",
			ToolTip = "该物品实例的完整 Manifest。包含物品标签、分类、定义引用、掉落 Actor 和所有实例 Fragment。"))
	FInstancedStruct ItemManifest;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_TotalStackCount, VisibleAnywhere,
		BlueprintReadOnly, Category = "Inventory|Item",
		meta = (AllowPrivateAccess = "true",
			ToolTip = "该物品实例当前总堆叠数量。服务器修改后复制到客户端。"))
	int32 TotalStackCount = 1;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_SlotIndex, VisibleAnywhere,
		BlueprintReadOnly, Category = "Inventory|Item",
		meta = (AllowPrivateAccess = "true",
			ToolTip = "该物品实例所在的库存 Slot 索引。服务器权威修改并复制到客户端。"))
	int32 SlotIndex = INDEX_NONE;
};

template <typename T>
const T* GetFragment(const UNI_InventoryItem* Item, const FGameplayTag& Tag)
{
	if (!IsValid(Item)) return nullptr;

	const FNI_ItemManifest& Manifest = Item->GetItemManifest();
	return Manifest.GetFragmentByTag<T>(Tag);
}
