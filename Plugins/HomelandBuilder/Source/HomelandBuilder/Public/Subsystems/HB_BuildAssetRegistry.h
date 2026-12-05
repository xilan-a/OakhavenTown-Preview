// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_BuildAssetRegistry.generated.h"

class UBuildingAssetDefinition;

/**
 * 维护 InventoryItemTag <-> UBuildingAssetDefinition.PrimaryAssetId 的双向缓存。
 *
 * 设计：
 * - 启动时从 AssetManager 拉取所有 UBuildingAssetDefinition 类型的 Primary Asset，
 *   按其 InventoryItemTag 建立映射；
 * - 资产改动后可由编辑器/工具显式调用 RebuildIndex 重新扫描；
 * - 所有查询接口都是 O(1)。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_BuildAssetRegistry : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 强制重新扫描 AssetManager 中所有 UBuildingAssetDefinition，重建索引。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Backpack")
	void RebuildIndex();

	/** 设置重复 InventoryItemTag 冲突时的优先资产路径前缀（由宿主工程或测试关卡按需显式配置），变更后自动重建索引。 */
	void SetPreferredAssetPathPrefix(const FString& InPrefix);
	const FString& GetPreferredAssetPathPrefix() const { return PreferredAssetPathPrefix; }

	/** 查询：给定 InventoryItemTag，返回对应建造资产的 PrimaryAssetId。未命中返回 invalid。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	FPrimaryAssetId FindAssetIdByItemTag(FGameplayTag ItemTag) const;

	/** 查询：给定 InventoryItemTag，返回（已加载）的 UBuildingAssetDefinition。未命中或未加载返回 nullptr。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	UBuildingAssetDefinition* FindDefinitionByItemTag(FGameplayTag ItemTag) const;

	/** 反向：给定 PrimaryAssetId，返回它声明的 InventoryItemTag。未命中返回 EmptyTag。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	FGameplayTag FindItemTagByAssetId(const FPrimaryAssetId& AssetId) const;

	/** 调试：当前已索引的条目数量。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	int32 GetIndexedEntryCount() const { return ItemTagToAssetId.Num(); }

	/** 返回当前索引内的全部 InventoryItemTag。供调试 / 编辑器工具批量喂入背包用。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	TArray<FGameplayTag> GetAllIndexedItemTags() const
	{
		TArray<FGameplayTag> Out;
		ItemTagToAssetId.GetKeys(Out);
		return Out;
	}

	/** 返回当前 AssetManager 中所有已注册的 UBuildingAssetDefinition。供沙盒 / 演示关卡 / UI 列表展示用。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	TArray<UBuildingAssetDefinition*> GetAllBuildingAssetDefinitions() const;

	/** 查询或加载 UBuildingAssetDefinition，结果缓存在子系统生命周期内，避免重复同步磁盘 I/O。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Backpack")
	UBuildingAssetDefinition* FindAssetDefinition(const FPrimaryAssetId& AssetId) const;

	static UHB_BuildAssetRegistry* Get(const UObject* WorldContext);

private:
	/** 优先通过已加载对象与 AssetRegistry 导出标签解析 PrimaryAssetId 的 InventoryItemTag，避免启动全量加载且绝不修改资产内存。 */
	FGameplayTag ResolveItemTagFromAssetId(const FPrimaryAssetId& AssetId) const;

	UPROPERTY(Transient, meta = (Categories = "GameItems"))
	TMap<FGameplayTag, FPrimaryAssetId> ItemTagToAssetId;

	UPROPERTY(Transient, meta = (Categories = "GameItems"))
	TMap<FPrimaryAssetId, FGameplayTag> AssetIdToItemTag;

	UPROPERTY(Transient)
	mutable TMap<FPrimaryAssetId, TObjectPtr<UBuildingAssetDefinition>> CachedDefinitions;

	FString PreferredAssetPathPrefix;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHB_BuildAssetRegistryRoundTripTest;
	friend class FHB_BuildBackpackBridgeEnumerateTest;
#endif
};
