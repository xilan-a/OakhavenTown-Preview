// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "CGAS_AttributeSourceInterface.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FCGAS_OnAttributeChangedNative, FGameplayTag /*AttrId*/, float /*NewValue*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCGAS_OnAttributeChangedDynamic, FGameplayTag, AttrId, float, NewValue);

DECLARE_MULTICAST_DELEGATE_TwoParams(FCGAS_OnStateTagChangedNative, FGameplayTag /*Tag*/, bool /*bAdded*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCGAS_OnStateTagChangedDynamic, FGameplayTag, Tag, bool, bAdded);

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UCGAS_AttributeSource : public UInterface
{
	GENERATED_BODY()
};

/**
 * 统一属性与状态读取门面接口 (WP2.3)
 *
 * 抹平 FullGAS (ASC + AttributeSets) 与 SimGAS (NPCComponent 位图与数值表) 的后端差异。
 * 上层 UI、AI 行为树、感知与交互系统仅通过此接口统一查询属性值、归一化比例与状态标签。
 */
class COREGAS_API ICGAS_AttributeSource
{
	GENERATED_BODY()

public:
	/**
	 * 读取属性绝对值。
	 * FullGAS: 读取对应 GameplayAttribute 的当前数值。
	 * SimGAS: 读取 Stat 的 0..255 整数值转换为 float。
	 *
	 * @param AttrId 属性标识标签 (如 Attribute.Vital.Health 或 Sim.Stat.Hunger)
	 * @param OutValue 输出数值
	 * @return 是否成功找到并读取属性
	 */
	virtual bool GetAttributeValue(FGameplayTag AttrId, float& OutValue) const = 0;

	/**
	 * 读取属性归一化比例 (0.0f ~ 1.0f)。
	 * FullGAS: Current / Max (基于配套的 Max 属性计算并 Clamp)。
	 * SimGAS: 0..255 映射到 0.0f ~ 1.0f。
	 *
	 * @param AttrId 属性标识标签
	 * @param OutNormalized 输出归一化数值 (0.0f ~ 1.0f)
	 * @return 是否成功读取
	 */
	virtual bool GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized) const = 0;

	/**
	 * 查询角色是否拥有指定的状态标签。
	 * FullGAS: ASC 的 Loose / Replicated GameplayTags。
	 * SimGAS: 基于位图缓存的高速 O(1) 状态查询。
	 */
	virtual bool HasStateTag(FGameplayTag Tag) const = 0;

	/** 获取属性数值变化的原生委托引用 */
	virtual FCGAS_OnAttributeChangedNative& GetOnAttributeChangedNative() = 0;

	/** 获取状态标签变化的原生委托引用 */
	virtual FCGAS_OnStateTagChangedNative& GetOnStateTagChangedNative() = 0;
};
