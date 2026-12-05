// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/SGAS_TagTypes.h"
#include "SGAS_TagRegistry.generated.h"

/**
 * 标签注册表资产 (SimGAS Tag Registry)
 * 维护 GameplayTag 到 0..63 固定位索引的显式映射，支持互斥组与废弃标记，
 * 提供快速运行时 O(1) 查找及父标签预计算查询 (Parent Tag Query)。
 */
UCLASS(BlueprintType)
class COREGAS_API USGAS_TagRegistry : public UDataAsset
{
	GENERATED_BODY()

public:
	USGAS_TagRegistry();

	/** 显式标签绑定列表 (0..63) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "标签绑定列表 (Tag Bindings)"))
	TArray<FSGAS_TagBinding> TagBindings;

	/** 扫描根标签：用于辅助自动生成初始绑定或校验范围 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|TagRegistry",
		meta = (DisplayName = "扫描根标签 (Scanned Roots)", ToolTip = "用于校验和自动生成绑定的根标签集。", Categories = "Sim"))
	FGameplayTagContainer ScannedRoots;

	/** 运行时兼容缓存：Tag -> bit (0..63) */
	UPROPERTY(VisibleAnywhere, Transient, Category = "SimGAS|TagRegistry|Debug", meta = (Categories = "Sim"))
	TMap<FGameplayTag, int32> TagToBitIndex;

	/** 运行时兼容缓存：Bit -> Tag */
	UPROPERTY(VisibleAnywhere, Transient, Category = "SimGAS|TagRegistry|Debug", meta = (Categories = "Sim"))
	TArray<FGameplayTag> BitToTag;

	// ---------- 查询接口 ----------

	/** 获取标签对应的位索引 (0..63)，若未注册则返回 INDEX_NONE */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	int32 GetBitIndex(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag) const;

	/** 快速查找标签位索引 */
	bool TryGetBitIndex(FGameplayTag Tag, uint8& OutBitIndex) const;

	/** 获取指定位索引处的标签，若越界或未映射则返回空标签 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	FGameplayTag GetTagByBit(int32 BitIndex) const;

	/** 获取标签的完整绑定定义 */
	const FSGAS_TagBinding* FindBinding(FGameplayTag Tag) const;

	/** 获取位索引处的完整绑定定义 */
	const FSGAS_TagBinding* FindBindingByBit(uint8 BitIndex) const;

	/** 检查标签是否被标记为已废弃 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	bool IsTagDeprecated(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag) const;

	/** 父标签预计算查询：返回匹配 QueryTag 自身及其所有已注册子孙标签的位掩码 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	FSGAS_TagMask GetMaskForTagOrParent(UPARAM(meta = (Categories = "Sim")) FGameplayTag QueryTag) const;

	/** 获取指定互斥组内所有标签组成的掩码 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	FSGAS_TagMask GetExclusiveGroupMask(FName GroupName) const;

	/** 当前映射的有效标签数量 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|TagRegistry")
	int32 GetMappedTagCount() const;

	// ---------- 构建与维护 ----------

	/** 从 ScannedRoots 扫描所有子标签，按字典序填充 TagBindings（Bit = 0..N），常用于初始化配置 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|TagRegistry")
	void RebuildFromScannedRoots();

	/** 兼容旧接口，重新构建运行时缓存 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|TagRegistry")
	void RebuildBitMap();

	/** 重建所有 O(1) 查找缓存、父标签掩码和互斥组掩码 */
	void RebuildRuntimeCache();

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
	virtual void PostLoad() override;
	virtual void PostInitProperties() override;

private:
	/** O(1) 快速哈希缓存 */
	TMap<FGameplayTag, uint8> TagToFastBitMap;
	TMap<uint8, FGameplayTag> FastBitToTagMap;
	TMap<FGameplayTag, FSGAS_TagBinding> TagToBindingMap;
	TMap<uint8, FSGAS_TagBinding> BitToBindingMap;
	TMap<FGameplayTag, FSGAS_TagMask> PrecomputedParentMasks;
	TMap<FName, FSGAS_TagMask> PrecomputedExclusiveGroupMasks;
};
