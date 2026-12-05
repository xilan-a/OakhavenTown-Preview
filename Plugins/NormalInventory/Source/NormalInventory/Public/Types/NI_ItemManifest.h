// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Actors/NI_ItemBaseActor.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/SoftObjectPtr.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemInstanceId.h"
#include "Types/NI_GridType.h"
#include "NI_ItemManifest.generated.h"

class UNI_InventoryItem;
class UNI_ItemDefinition;

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ItemManifest
{
	GENERATED_BODY()

	TArray<TInstancedStruct<FNI_ItemFragment>>& GetFragmentsMutable() { return Fragments; }
	const TArray<TInstancedStruct<FNI_ItemFragment>>& GetFragments() const { return Fragments; }
	UNI_InventoryItem* Manifest(UObject* NewOuter);
	ENI_ItemCategory GetItemCategory() const { return ItemCategory; }
	FGameplayTag GetItemTypeTag() const { return ItemType; }
	void SetItemCategory(ENI_ItemCategory NewCategory) { ItemCategory = NewCategory; }
	void SetItemTypeTag(const FGameplayTag& NewItemType) { ItemType = NewItemType; }

	const FNI_ItemInstanceId& GetInstanceId() const { return InstanceId; }
	void SetInstanceId(const FNI_ItemInstanceId& InId) { InstanceId = InId; }
	void EnsureValidInstanceId() { if (!InstanceId.IsValid()) InstanceId = FNI_ItemInstanceId::GenerateNew(); }

	int32 GetDefinitionVersion() const { return DefinitionVersion; }
	void SetDefinitionVersion(int32 InVersion) { DefinitionVersion = InVersion; }

	int32 GetSchemaVersion() const { return SchemaVersion; }
	void SetSchemaVersion(int32 InVersion) { SchemaVersion = InVersion; }

	bool HasManifested() const { return bHasManifested; }
	void SetHasManifested(bool bInManifested) { bHasManifested = bInManifested; }

	FNI_StackCompatibilityKey BuildStackCompatibilityKey() const;

	int32 GetTotalStackCount() const;
	void SetTotalStackCount(int32 InCount);

	void SetItemDefinition(TSoftObjectPtr<UNI_ItemDefinition> NewItemDefinition)
	{
		ItemDefinition = NewItemDefinition;
	}
	TSoftObjectPtr<UNI_ItemDefinition> GetItemDefinition() const
	{
		return ItemDefinition;
	}
	void SetPickupActorClass(TSoftClassPtr<ANI_ItemBaseActor> NewPickupActorClass)
	{
		PickupActorClass = NewPickupActorClass;
	}
	TSoftClassPtr<ANI_ItemBaseActor> GetPickupActorClass() const { return PickupActorClass; }
	const FNI_ItemFragment* FindFragmentByTag(const FGameplayTag& FragmentTag) const;
	FNI_ItemFragment* FindMutableFragmentByTag(const FGameplayTag& FragmentTag);
	bool SetFragmentByTag(const FGameplayTag& FragmentTag,
		const TInstancedStruct<FNI_ItemFragment>& NewFragment,
		bool bAddIfMissing = true,
		bool bMarkRuntimeMutation = true);
	bool RemoveFragmentByTag(const FGameplayTag& FragmentTag);
	bool IsStackCompatibleWith(const FNI_ItemManifest& Other) const;
	bool RequiresSingleInstanceStack() const;

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	const T* GetFragment() const;

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	T* GetMutableFragment();

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	T* GetMutableFragmentNoMutationMark();

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	const T* GetFragmentByTag(const FGameplayTag& FragmentTag) const
	{
		if (!FragmentTag.IsValid()) return nullptr;
		for (const auto& Fragment : Fragments)
		{
			if (const T* FragmentPtr = Fragment.GetPtr<T>())
			{
				if (!FragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag)) continue;
				return FragmentPtr;
			}
		}
		return nullptr;
	}

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	T* GetMutableFragmentByTag(const FGameplayTag& FragmentTag)
	{
		if (!FragmentTag.IsValid()) return nullptr;
		for (auto& Fragment : Fragments)
		{
			if (T* FragmentPtr = Fragment.GetMutablePtr<T>())
			{
				if (!FragmentPtr->GetFragmentTag().MatchesTagExact(FragmentTag)) continue;
				FragmentPtr->SetRuntimeMutation(true);
				return FragmentPtr;
			}
		}
		return nullptr;
	}

	template<typename T> requires std::derived_from<T, FNI_ItemFragment>
	TArray<const T*> GetAllFragmentsOfType() const;

	/**
	 * 在世界中生成掉落/拾取 Actor。返回成功生成的 Actor 指针；若 PickupActorClass 未配置、
	 * 同步加载失败或 SpawnActor 失败则返回 nullptr，调用方可据此回滚库存修改以避免物品丢失。
	 */
	ANI_ItemBaseActor* SpawnPickupActor(const UObject* WorldContextObject, const FVector& SpawnLocation, const FRotator& SpawnRotation);

	void AssimilateInventoryFragments(UNI_CompositeBase* Composite) const;

	/**
	 * 获取物品的本地化显示名。
	 * - 优先查找 FragmentTag == FragmentTags::ItemNameFragment 的 FNI_TextFragment，返回其 FText（支持本地化）。
	 * - 若未配置 NameFragment，则回退到 ItemTypeTag 的最后一段（作为开发期 fallback）。
	 * - 若 ItemTypeTag 也无效，返回 NSLOCTEXT 中的 "Item" 默认值。
	 */
	FText GetDisplayName() const;

private:
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ExcludeBaseStruct,
			ToolTip = "运行时物品片段列表。保存物品实例的描述、消耗效果、堆叠数量等数据；在 ItemDefinition 中应通过 DefaultFragments 配置。"))
	TArray<TInstancedStruct<FNI_ItemFragment>> Fragments;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (Categories = "GameItems",
			ToolTip = "运行时物品类型标签。通常由 ItemDefinition 自动写入，不建议手动编辑。"))
	FGameplayTag ItemType;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (ToolTip = "运行时物品分类。通常由 ItemDefinition 自动写入，用于 UI 分类和格子过滤。"))
	ENI_ItemCategory ItemCategory = ENI_ItemCategory::None;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (AssetBundles = "Game",
			ToolTip = "生成该 Manifest 的物品定义资产。用于存档恢复、注册表查找和重建运行时数据。"))
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory",
		meta = (AssetBundles = "Game",
			ToolTip = "运行时掉落 Actor 类。通常由 ItemDefinition 自动写入，只允许 NI_ItemBaseActor 派生类。"))
	TSoftClassPtr<ANI_ItemBaseActor> PickupActorClass;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Identity",
		meta = (ToolTip = "全局唯一的物品实例 ID。在拆堆、合堆、掉落拾取和存档读写中保持稳定跟踪。"))
	FNI_ItemInstanceId InstanceId;

	/** 生成该 Manifest 时的 ItemDefinition 版本号（预留用于后续 Definition 资产增量迁移与堆叠兼容性隔离；默认 0）。 */
	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Versioning",
		meta = (ToolTip = "生成该 Manifest 时的 ItemDefinition 版本（预留用于后续资产版本迁移与堆叠兼容性隔离）。"))
	int32 DefinitionVersion = 0;

	UPROPERTY(EditAnywhere, SaveGame, Category = "Inventory|Versioning",
		meta = (ToolTip = "Manifest 数据 Schema 版本号。"))
	int32 SchemaVersion = 1;

	UPROPERTY(SaveGame)
	bool bHasManifested = false;

	void ClearFragments();
};

template<typename T> requires std::derived_from<T, FNI_ItemFragment>
const T* FNI_ItemManifest::GetFragment() const
{
	for (const auto& Fragment : Fragments)
	{
		if (const T* FragmentPtr = Fragment.GetPtr<T>())
			return FragmentPtr;
	}
	return nullptr;
}

template<typename T> requires std::derived_from<T, FNI_ItemFragment>
T* FNI_ItemManifest::GetMutableFragment()
{
	for (auto& Fragment : Fragments)
	{
		if (T* FragmentPtr = Fragment.GetMutablePtr<T>())
		{
			FragmentPtr->SetRuntimeMutation(true);
			return FragmentPtr;
		}
	}
	return nullptr;
}

template<typename T> requires std::derived_from<T, FNI_ItemFragment>
T* FNI_ItemManifest::GetMutableFragmentNoMutationMark()
{
	for (auto& Fragment : Fragments)
	{
		if (T* FragmentPtr = Fragment.GetMutablePtr<T>()) return FragmentPtr;
	}
	return nullptr;
}

template<typename T> requires std::derived_from<T, FNI_ItemFragment>
TArray<const T*> FNI_ItemManifest::GetAllFragmentsOfType() const
{
	TArray<const T*> Result;
	for (const auto& Fragment : Fragments)
	{
		if (const T* FragmentPtr = Fragment.GetPtr<T>())
			Result.Add(FragmentPtr);
	}
	return Result;
}
