// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "Types/NI_EquipmentTypes.h"
#include "Types/NI_ItemManifest.h"
#include "NI_EquipmentProviderInterface.generated.h"

class AActor;

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UNI_EquipmentProviderInterface : public UInterface
{
	GENERATED_BODY()
};

class NORMALINVENTORY_API INI_EquipmentProviderInterface
{
	GENERATED_BODY()

public:
	/**
	 * 验证目标 Actor 的特定槽位是否可装备给定的 Manifest。
	 * @param TargetActor 装备受体角色或生物
	 * @param SlotTag 装备插槽标签 (e.g. Equipment.Slot.MainHand)
	 * @param Manifest 待装备物品的数据快照
	 * @param OutFailureTag 若不可装备，输出失败原因标签 (Categories="NI.Equipment.Failure")
	 */
	virtual bool CanEquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const = 0;

	/**
	 * 执行装备操作。
	 * 负责更新宿主视觉 Mesh、挂载附着物或附加技能，返回装备操作结果（含被替换下的原装备 Manifest）。
	 */
	virtual FNI_EquipmentOperationResult EquipItem(AActor* TargetActor, const FGameplayTag& SlotTag, const FNI_ItemManifest& Manifest) = 0;

	/**
	 * 执行卸下操作。
	 */
	virtual FNI_EquipmentOperationResult UnequipItem(AActor* TargetActor, const FGameplayTag& SlotTag) = 0;

	/**
	 * 获取指定槽位当前装备的 Manifest。
	 */
	virtual bool GetEquippedItemManifest(AActor* TargetActor, const FGameplayTag& SlotTag, FNI_ItemManifest& OutManifest) const = 0;

	/**
	 * 获取目标 Actor 支持的所有装备插槽标签。
	 */
	virtual void GetAllEquippedSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const = 0;

	/**
	 * 获取目标 Actor 支持的所有装备插槽标签（无论当前是否已穿戴）。
	 * 默认回退调用 GetAllEquippedSlots 以保持向后兼容。
	 */
	virtual void GetSupportedEquipmentSlots(AActor* TargetActor, TArray<FGameplayTag>& OutSlots) const
	{
		GetAllEquippedSlots(TargetActor, OutSlots);
	}
};
