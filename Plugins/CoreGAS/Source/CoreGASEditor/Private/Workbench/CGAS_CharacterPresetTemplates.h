// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/CGAS_CharacterClassInfo.h"

/** 预设摘要特性条目 (支持动态语言查表) */
struct FCGAS_PresetFeatureSummary
{
	FName LabelKey;
	FText LabelFallback;
	FName ValueKey;
	FText ValueFallback;

	FCGAS_PresetFeatureSummary() = default;
	FCGAS_PresetFeatureSummary(FName InLabelKey, const FText& InLabelFallback, FName InValueKey, const FText& InValueFallback)
		: LabelKey(InLabelKey)
		, LabelFallback(InLabelFallback)
		, ValueKey(InValueKey)
		, ValueFallback(InValueFallback)
	{}

	FText GetLocalizedLabel() const;
	FText GetLocalizedValue() const;
};

/** 预设描述信息 */
struct FCGAS_CharacterPresetDescription
{
	FName PresetId;
	FName DisplayNameKey;
	FText DisplayNameFallback;
	FName CategoryKey;
	FText CategoryFallback;
	FName DescriptionKey;
	FText DescriptionFallback;

	/** 兼容快照字段 (随语言查询动态同步) */
	FText DisplayName;
	FText Category;
	FText Description;
	ECGAS_CharacterRuntimeMode TargetMode = ECGAS_CharacterRuntimeMode::FullGAS;
	TArray<FCGAS_PresetFeatureSummary> FeatureSummaries;
	TFunction<void(UCGAS_CharacterClassInfo*)> ApplyFunc;

	FCGAS_CharacterPresetDescription() = default;
	FCGAS_CharacterPresetDescription(
		FName InId,
		FName InNameKey,
		const FText& InNameFallback,
		FName InCatKey,
		const FText& InCatFallback,
		FName InDescKey,
		const FText& InDescFallback,
		ECGAS_CharacterRuntimeMode InMode,
		TArray<FCGAS_PresetFeatureSummary> InFeatures,
		TFunction<void(UCGAS_CharacterClassInfo*)> InFunc)
		: PresetId(InId)
		, DisplayNameKey(InNameKey)
		, DisplayNameFallback(InNameFallback)
		, CategoryKey(InCatKey)
		, CategoryFallback(InCatFallback)
		, DescriptionKey(InDescKey)
		, DescriptionFallback(InDescFallback)
		, DisplayName(InNameFallback)
		, Category(InCatFallback)
		, Description(InDescFallback)
		, TargetMode(InMode)
		, FeatureSummaries(MoveTemp(InFeatures))
		, ApplyFunc(MoveTemp(InFunc))
	{}

	FText GetLocalizedDisplayName() const;
	FText GetLocalizedCategory() const;
	FText GetLocalizedDescription() const;
	void RefreshLocalizedTexts();
};

/**
 * 角色类预设模板注册中心 (Character Preset Registry)
 * 提供开箱即用的典型角色属性配置、技能与规则预设，供工厂与工作台一键套用。
 */
class FCGAS_CharacterPresetRegistry
{
public:
	/** 获取所有可用的预设模板列表 */
	static const TArray<FCGAS_CharacterPresetDescription>& GetAvailablePresets();

	/** 根据预设 ID 查找预设描述信息 */
	static const FCGAS_CharacterPresetDescription* FindPreset(FName PresetId);

	/** 将指定预设应用至目标 CharacterClassInfo 资产 */
	static bool ApplyPreset(FName PresetId, UCGAS_CharacterClassInfo* TargetInfo);
};
