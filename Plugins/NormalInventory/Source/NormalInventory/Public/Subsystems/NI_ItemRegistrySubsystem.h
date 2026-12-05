
#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "GameplayTagContainer.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "NI_ItemRegistrySubsystem.generated.h"

class UNI_ItemDefinition;

UCLASS()
class NORMALINVENTORY_API UNI_ItemRegistrySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * 使用 AssetRegistry 元数据重建 Tag -> PrimaryAssetId 映射。
	 * 默认不会同步加载任何 UNI_ItemDefinition UObject——仅读取 AssetRegistry 里的
	 * NI_ItemTag 元数据。FindItemDefinition() 才会在命中时按需同步加载并缓存。
	 * 老行为会对所有 ItemDefinition 依次 TryLoad()，在物品规模上升后造成启动卡顿。
	 */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Registry")
	void RebuildDefinitionCache();

	/**
	 * 手动注册运行时新增的 ItemDefinition（比如运行期动态生成的 DataAsset）。
	 * 会同时更新元数据索引和强引用缓存。
	 */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Registry")
	void RegisterItemDefinition(UNI_ItemDefinition* Definition);

	/**
	 * 查找指定 Tag 对应的 ItemDefinition。
	 * 命中强引用缓存 -> 直接返回；
	 * 仅命中元数据索引 -> 同步 LoadSynchronous() 按需加载并缓存；
	 * 均未命中 -> 返回 nullptr。
	 */
	UFUNCTION(BlueprintCallable, Category = "Inventory|Registry")
	UNI_ItemDefinition* FindItemDefinition(FGameplayTag ItemTag);

	/**
	 * 按 Tag 列表异步预热 ItemDefinition 资产（含 AssetBundles = "Game" / "UI" 的软引用）。
	 * 建议在关卡加载 / 打开商店 / 读档前调用，避免 UNI_ItemComponent::BeginPlay、
	 * FNI_ItemManifest::SpawnPickupActor 或 ResolveManifestForSavedItem 第一次遇到时
	 * 临时走同步加载造成 hitch。
	 *
	 * @param ItemTags      要预热的物品 Tag 列表（已经注册到 Registry 的 Tag 才会被处理）。
	 * @param OnComplete    可选：所有资产加载完成（成功或失败）后在 GameThread 触发。
	 *                      不需要回调时直接传 Unbound delegate。
	 * @return              本次请求启动的 Streamable Handle；调用方可以选择持有它以延长
	 *                      资产驻留时间，或直接忽略——Subsystem 内部也会记住已成功加载
	 *                      的 Definition（通过 DefinitionsByTag 强引用）。
	 */
	TSharedPtr<FStreamableHandle> PreloadItemDefinitions(
		const TArray<FGameplayTag>& ItemTags,
		FStreamableDelegate OnComplete = FStreamableDelegate());

	/**
	 * 按 Tag 列表异步预热 PickupActorClass（丢弃/拾取时世界里要生成的 Actor）。
	 * 与 PreloadItemDefinitions 分开是为了让调用方可以只预热必要的资产——例如场景里
	 * 的 pickup 只需要 PickupActorClass，UI 展示只需要 ItemDefinition。
	 * 使用方式同 PreloadItemDefinitions。
	 */
	TSharedPtr<FStreamableHandle> PreloadPickupActorClasses(
		const TArray<FGameplayTag>& ItemTags,
		FStreamableDelegate OnComplete = FStreamableDelegate());

	static UNI_ItemRegistrySubsystem* Get(const UObject* WorldContextObject);
	static UNI_ItemDefinition* FindDefinition(const UObject* WorldContextObject,
		FGameplayTag ItemTag);

private:
	/** 已经加载并缓存的 ItemDefinition；强引用避免被 GC 回收。 */
	UPROPERTY(Transient, meta = (Categories = "GameItems"))
	TMap<FGameplayTag, TObjectPtr<UNI_ItemDefinition>> DefinitionsByTag;

	/** 元数据索引：Tag -> PrimaryAssetId；按需异步或同步加载。 */
	TMap<FGameplayTag, FPrimaryAssetId> AssetIdByTag;

	bool bCacheBuilt = false;

	TArray<TSharedPtr<FStreamableHandle>> ActivePreloadHandles;
	FDelegateHandle AssetRegistryFilesLoadedHandle;

	/**
	 * 尝试按 Tag 同步加载并缓存 ItemDefinition；返回 nullptr 表示元数据缺失或加载失败。
	 */
	UNI_ItemDefinition* LoadDefinitionForTag(FGameplayTag ItemTag);
};
