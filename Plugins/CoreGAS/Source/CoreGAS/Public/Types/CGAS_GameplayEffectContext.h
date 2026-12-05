// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"
#include "CGAS_GameplayEffectContext.generated.h"

/**
 * 3A 工业级标准自定义 GameplayEffectContext (WP1.2 / Section 5.2)
 * 在网络与结算管线中完整传递暴击、未减免原始伤害、护盾吸收量以及受击前/后生命值。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_GameplayEffectContext : public FGameplayEffectContext
{
	GENERATED_BODY()

public:
	bool IsCriticalHit() const { return bIsCriticalHit; }
	void SetIsCriticalHit(bool bInIsCriticalHit)
	{
		bIsCriticalHit = bInIsCriticalHit;
		bHasExecutionResolvedCrit = false;
		bWasPresetCriticalHit = bInIsCriticalHit;
	}

	/**
	 * [CGAS-P1-05] AoE 共享 Context 时隔离外部预设暴击与单目标随机结算输出：
	 * 仅在外部显式预设 SetIsCriticalHit(true) 时返回 true，防止首目标随机暴击污染后续目标。
	 */
	bool ShouldUsePresetCriticalHit() const
	{
		return bHasExecutionResolvedCrit ? bWasPresetCriticalHit : bIsCriticalHit;
	}

	/** 记录当前目标的暴击结算结果供紧随其后的 PostGameplayEffectExecute 读取，不改写原始预设标记 */
	void RecordExecutionCriticalHitResult(bool bInIsCriticalHit)
	{
		if (!bHasExecutionResolvedCrit)
		{
			bWasPresetCriticalHit = bIsCriticalHit;
			bHasExecutionResolvedCrit = true;
		}
		bIsCriticalHit = bInIsCriticalHit;
	}

	float GetUnmitigatedDamage() const { return UnmitigatedDamage; }
	void SetUnmitigatedDamage(float InDamage) { UnmitigatedDamage = InDamage; }

	float GetMitigatedDamage() const { return MitigatedDamage; }
	void SetMitigatedDamage(float InDamage) { MitigatedDamage = InDamage; }

	float GetShieldAbsorbed() const { return ShieldAbsorbed; }
	void SetShieldAbsorbed(float InShield) { ShieldAbsorbed = InShield; }

	float GetOldHealth() const { return OldHealth; }
	void SetOldHealth(float InHealth) { OldHealth = InHealth; }

	float GetNewHealth() const { return NewHealth; }
	void SetNewHealth(float InHealth) { NewHealth = InHealth; }

	/** 返回实际派生类的 UScriptStruct，供 GAS 复制与克隆反射识别 */
	virtual UScriptStruct* GetScriptStruct() const override
	{
		return FCGAS_GameplayEffectContext::StaticStruct();
	}

	/** 深拷贝派生类上下文对象 */
	virtual FCGAS_GameplayEffectContext* Duplicate() const override
	{
		FCGAS_GameplayEffectContext* NewContext = new FCGAS_GameplayEffectContext();
		*NewContext = *this;
		if (GetHitResult())
		{
			NewContext->AddHitResult(*GetHitResult(), true);
		}
		return NewContext;
	}

	/** 网络序列化覆写：高效位域压缩网络传输 */
	virtual bool NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess) override;

	/** 类型安全快速提取器 */
	static FCGAS_GameplayEffectContext* ExtractEffectContext(struct FGameplayEffectContextHandle Handle);

protected:
	UPROPERTY()
	bool bIsCriticalHit = false;

	UPROPERTY()
	float UnmitigatedDamage = 0.0f;

	UPROPERTY()
	float MitigatedDamage = 0.0f;

	UPROPERTY()
	float ShieldAbsorbed = 0.0f;

	UPROPERTY()
	float OldHealth = 0.0f;

	UPROPERTY()
	float NewHealth = 0.0f;

private:
	/** 非复制运行期标记，区分外部预设暴击与 ExecutionCalculation 已结算的单目标输出 */
	bool bHasExecutionResolvedCrit = false;
	bool bWasPresetCriticalHit = false;
};

template<>
struct TStructOpsTypeTraits<FCGAS_GameplayEffectContext> : public TStructOpsTypeTraitsBase2<FCGAS_GameplayEffectContext>
{
	enum
	{
		WithNetSerializer = true,
		WithCopy = true
	};
};
