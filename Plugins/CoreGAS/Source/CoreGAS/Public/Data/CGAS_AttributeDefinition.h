// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CGAS_AttributeTypes.h"
#include "CGAS_AttributeDefinition.generated.h"

class UTexture2D;

/**
 * 单个属性的核心数据驱动定义 (PrimaryDataAsset) (WP3.1)
 * 声明属性标识、展示名称、数值约束、网络同步条件与所属后端。
 */
UCLASS(BlueprintType)
class COREGAS_API UCGAS_AttributeDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCGAS_AttributeDefinition();

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/** 属性全局唯一标识标签 (例如 Attribute.Vital.Health 或 Sim.Stat.Hunger) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义", meta = (Categories = "Attribute,CGAS.Attr,Sim.Stat"))
	FGameplayTag AttrId;

	/** 编辑器与 UI 中展示的属性名称 (本地化文本) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示")
	FText DisplayName;

	/** 属性功能详细描述说明 (本地化文本) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示")
	FText Description;

	/** 属性展示图标 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示")
	TSoftObjectPtr<UTexture2D> Icon;

	/** UI 展示格式化模式 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示")
	ECGAS_AttributeFormat Format = ECGAS_AttributeFormat::Integer;

	/** 当 Format 为 Percentage 时，是否将原始 0..1 小数按 *100 换算为百分比展示（如 0.25 -> 25%） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示",
		meta = (DisplayName = "按小数比例换算百分比 (0..1 -> 0%..100%)", EditCondition = "Format == ECGAS_AttributeFormat::Percentage"))
	bool bPercentageIsFraction = false;

	/** 是否在通用角色面板/HUD UI 中显示 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|展示")
	bool bShowInUI = true;

	/** 属性分类标签 (例如 Attribute.Category.Vital, Attribute.Category.Resource 等) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|分类", meta = (Categories = "Attribute.Category,CGAS.AttrCategory"))
	FGameplayTag CategoryTag;

	/** 属性适用的逻辑后端 (FullGAS / SimGAS / 双后端通用) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|架构")
	ECGAS_AttributeBackend Backend = ECGAS_AttributeBackend::Both;

	/** 默认初始数值 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|数值")
	float DefaultValue = 100.0f;

	/** 允许的最小数值 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|数值")
	float MinValue = 0.0f;

	/** 允许的最大数值 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|数值")
	float MaxValue = 100.0f;

	/** 数值截断约束策略 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|数值")
	ECGAS_AttributeClampPolicy ClampPolicy = ECGAS_AttributeClampPolicy::ClampBoth;

	/** 属性上限变动时的当前值联动调整策略 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|数值")
	ECGAS_AttributeMaxChangePolicy OnMaxChangedPolicy = ECGAS_AttributeMaxChangePolicy::KeepRatio;

	/** 网络同步可见性条件 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "属性定义|网络")
	ECGAS_AttributeRepCondition ReplicationCondition = ECGAS_AttributeRepCondition::Replicated;

	// ---------- 运行时与格式化辅助方法 ----------

	/** 根据 Format 规则将数值格式化为本地化文本 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|属性")
	FText FormatValue(float Value) const;

	/** 根据 ClampPolicy 规则截断传入的数值 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|属性")
	float ClampValue(float Value) const;

	/** 计算归一化比例 (0.0f ~ 1.0f)。当 bUseOverrideMaxValue 为 true 时严格采用 InMaxValue（支持合法 <= 0 上限），否则在 InMaxValue > 0 时向后兼容作为覆盖上限 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CGAS|属性")
	float CalculateNormalized(float CurrentValue, float InMaxValue = 0.0f, bool bUseOverrideMaxValue = false) const;

	/** C++ 精确版归一化计算：使用 TOptional 明确区分“未传入上限”与“显式传入任意上限值” */
	float CalculateNormalizedOptional(float CurrentValue, TOptional<float> OverrideMaxValue = TOptional<float>()) const;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
