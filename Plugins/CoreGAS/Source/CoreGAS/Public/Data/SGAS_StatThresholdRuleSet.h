// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/SGAS_ThresholdTypes.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif
#include "SGAS_StatThresholdRuleSet.generated.h"

/**
 * Designer-authored bundle of stat-to-tag threshold rules and rate modifier rules.
 *
 * One asset = one "personality / class / trait" worth of behaviour. An NPC
 * picks any number of these; all rules from all referenced RuleSets are
 * flattened together and cached by USGAS_SimulationSubsystem.
 */
UCLASS(BlueprintType)
class COREGAS_API USGAS_StatThresholdRuleSet : public UDataAsset
{
	GENERATED_BODY()

public:
	/** 数据资产版本号，用于迁移管理 (v2: FSGAS_StatThreshold::Stat 默认改为 MAX_STATS，优先 StatId) */
	UPROPERTY(VisibleAnywhere, Category = "SimGAS|版本")
	int32 SchemaVersion = 2;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|规则",
		meta = (DisplayName = "阈值规则列表 (Threshold Rules)", ToolTip = "属性值跨越阈值时挂载/移除标签的规则列表"))
	TArray<FSGAS_StatThreshold> ThresholdRules;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|规则",
		meta = (DisplayName = "速率修正规则列表 (Rate Modifier Rules)", ToolTip = "根据标签或环境因子修改属性衰减倍率的规则列表"))
	TArray<FSGAS_RateModifierRule> RateModifierRules;

	virtual void PostLoad() override;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
