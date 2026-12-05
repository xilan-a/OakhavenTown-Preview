// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CCB_GuardProfile.generated.h"

/** 防御判定结果枚举 */
UENUM(BlueprintType)
enum class ECCB_DefenseResult : uint8
{
	None,         // 未格挡 (角度不对或未举盾)
	Blocked,      // 普通格挡成功 (吸收部分伤害，消耗体力)
	Parried,      // 完美招架 (完全免伤，触发攻击者失衡)
	GuardBroken   // 破防 (体力不足或单次冲击超阈值)
};

/**
 * 格挡、招架与防御配置资产 (挂载于盾牌、近战武器或防御技能)
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_GuardProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 水平防护半角 (例如 75° 表示前方 150° 扇区均处于防护范围内) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="1.0", ClampMax="180.0", Units="deg"))
	float HalfAngleDegrees = 75.0f;

	/** 受防护的身体部位 Tag 列表 (为空时表示保护所有部位) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(Categories="CoreCombat.HitRegion,CCB.Zone"))
	FGameplayTagContainer ProtectedHitRegions;

	/** 普通格挡基础伤害减免比例 (0.8 = 减免 80% 伤害) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.0", ClampMax="1.0"))
	float DamageMitigationRatio = 0.8f;

	/** 招架有效时间窗口时长 (从举盾起始时刻开始算) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.05", ClampMax="0.5", Units="s"))
	float ParryWindowDurationSeconds = 0.2f;

	/** 招架伤害减免比例 (默认 1.0 完全免疫伤害) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ParryMitigationRatio = 1.0f;

	/** 每点吸收伤害折算的体力消耗系数 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.0"))
	float StaminaCostPerDamage = 0.5f;

	/** 招架延迟公平宽限上限 (秒) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense", meta=(ClampMin="0.0", ClampMax="0.15", Units="s"))
	float ParryLatencyGraceCapSeconds = 0.08f;

	/** 是否允许阻挡远程枪械弹丸 (防暴盾) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Defense")
	bool bBlockProjectiles = true;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
