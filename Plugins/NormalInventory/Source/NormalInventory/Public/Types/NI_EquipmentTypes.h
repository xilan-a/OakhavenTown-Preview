// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/NI_ItemInstanceId.h"
#include "Types/NI_ItemManifest.h"
#include "NI_EquipmentTypes.generated.h"

UENUM(BlueprintType)
enum class ENI_EquipmentOperationType : uint8
{
	Equip UMETA(DisplayName = "Equip"),
	Unequip UMETA(DisplayName = "Unequip"),
	Swap UMETA(DisplayName = "Swap")
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_EquipmentSlotInfo
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment",
		meta = (Categories = "Equipment.Slot", ToolTip = "装备槽位标识标签，如 Equipment.Slot.MainHand。"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment",
		meta = (Categories = "GameItems", ToolTip = "该槽位允许放入的物品标签集合（为空表示接受所有装备）。"))
	FGameplayTagContainer AllowedItemTags;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Equipment",
		meta = (ToolTip = "当前插槽中装备物品的唯一实例 ID。"))
	FNI_ItemInstanceId EquippedInstanceId;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Equipment",
		meta = (ToolTip = "当前插槽中装备物品的 Manifest 快照。"))
	FNI_ItemManifest EquippedManifest;

	bool IsEmpty() const { return !EquippedInstanceId.IsValid(); }
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_EquipmentOperationResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment")
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment",
		meta = (Categories = "Equipment.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment",
		meta = (Categories = "NI.Equipment.Failure"))
	FGameplayTag FailureReasonTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Equipment",
		meta = (ToolTip = "被替换或卸下的原有物品 Manifest。"))
	FNI_ItemManifest DisplacedManifest;
};
