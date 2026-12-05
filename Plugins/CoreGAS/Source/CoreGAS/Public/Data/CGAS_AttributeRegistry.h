// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CGAS_AttributeTypes.h"
#include "Data/CGAS_AttributeDefinition.h"
#include "CGAS_AttributeRegistry.generated.h"

/**
 * 属性注册表资产 (PrimaryDataAsset) (WP3.1)
 * 汇总项目中所有的属性定义资产，建立 AttrId 到 UCGAS_AttributeDefinition 的全局映射与高效索引缓存。
 */
UCLASS(BlueprintType)
class COREGAS_API UCGAS_AttributeRegistry : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCGAS_AttributeRegistry();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** 属性定义资产集合 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "注册表", meta = (DisplayName = "属性定义列表"))
	TArray<TObjectPtr<UCGAS_AttributeDefinition>> Definitions;

	/** 根据属性标识标签查找其定义 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	const UCGAS_AttributeDefinition* FindDefinition(UPARAM(meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat")) FGameplayTag InAttrId) const;

	/** 获取指定属性的默认值 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	bool GetDefaultValue(UPARAM(meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat")) FGameplayTag InAttrId, float& OutDefaultValue) const;

	/** 使用对应属性的 ClampPolicy 进行截断 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	bool ClampValue(UPARAM(meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat")) FGameplayTag InAttrId, float InValue, float& OutClampedValue) const;

	/** 使用对应属性的 Format 格式化文本 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	bool FormatValue(UPARAM(meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat")) FGameplayTag InAttrId, float InValue, FText& OutFormatted) const;

	/** 获取所有已注册的属性定义 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	void GetAllDefinitions(TArray<UCGAS_AttributeDefinition*>& OutDefinitions) const;

	/** 按后端类型筛选属性定义 (支持 Both 与指定后端匹配) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|注册表")
	void GetDefinitionsByBackend(ECGAS_AttributeBackend Backend, TArray<UCGAS_AttributeDefinition*>& OutDefinitions) const;

	/** 重建快速查找哈希缓存 */
	UFUNCTION(BlueprintCallable, Category = "CGAS|注册表")
	void RebuildRuntimeCache();

	/** 标记运行时缓存失效，下次查询时按需重建 */
	void MarkRuntimeCacheDirty() { bCacheDirty = true; }

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
	virtual void PostLoad() override;
	virtual void PostInitProperties() override;

private:
	/** 运行时快速检索哈希表 (AttrId -> Definition) */
	UPROPERTY(Transient, meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat"))
	TMap<FGameplayTag, TObjectPtr<UCGAS_AttributeDefinition>> TagToDefinitionMap;

	/** 标记哈希缓存是否需要重建（避免全无效项场景反复重建） */
	mutable bool bCacheDirty = true;
};
