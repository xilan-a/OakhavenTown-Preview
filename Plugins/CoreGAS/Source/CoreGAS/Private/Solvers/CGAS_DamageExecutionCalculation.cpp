// Copyright Cooker. All Rights Reserved.

#include "Solvers/CGAS_DamageExecutionCalculation.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Types/CGAS_Tags.h"
#include "AbilitySystemComponent.h"

struct FCGAS_DamageStatics
{
	// 攻击方属性捕获 (Source)
	DECLARE_ATTRIBUTE_CAPTUREDEF(AttackPower);
	DECLARE_ATTRIBUTE_CAPTUREDEF(CriticalRate);
	DECLARE_ATTRIBUTE_CAPTUREDEF(CriticalDamageMultiplier);

	// 受击方属性捕获 (Target)
	DECLARE_ATTRIBUTE_CAPTUREDEF(Armor);
	DECLARE_ATTRIBUTE_CAPTUREDEF(Damage);
	DECLARE_ATTRIBUTE_CAPTUREDEF(MetaIncomingDamage);

	FCGAS_DamageStatics()
	{
		// 攻击方属性在创建 GE Spec 时快照 (Snapshot = true)
		DEFINE_ATTRIBUTE_CAPTUREDEF(UCGAS_CombatSet, AttackPower, Source, true);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UCGAS_CombatSet, CriticalRate, Source, true);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UCGAS_CombatSet, CriticalDamageMultiplier, Source, true);

		// 受击方护甲与基础伤害在命中结算时实时读取 (Snapshot = false)
		DEFINE_ATTRIBUTE_CAPTUREDEF(UCGAS_CombatSet, Armor, Target, false);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UCGAS_AttributeSet, Damage, Target, false);
		MetaIncomingDamageProperty = FindFieldChecked<FProperty>(UCGAS_MetaSet::StaticClass(), GET_MEMBER_NAME_CHECKED(UCGAS_MetaSet, IncomingDamage));
		MetaIncomingDamageDef = FGameplayEffectAttributeCaptureDefinition(MetaIncomingDamageProperty, EGameplayEffectAttributeCaptureSource::Target, false);
	}
};

static const FCGAS_DamageStatics& DamageStatics()
{
	static FCGAS_DamageStatics DStatics;
	return DStatics;
}

UCGAS_DamageExecutionCalculation::UCGAS_DamageExecutionCalculation()
{
	RelevantAttributesToCapture.Add(DamageStatics().AttackPowerDef);
	RelevantAttributesToCapture.Add(DamageStatics().CriticalRateDef);
	RelevantAttributesToCapture.Add(DamageStatics().CriticalDamageMultiplierDef);
	RelevantAttributesToCapture.Add(DamageStatics().ArmorDef);
	RelevantAttributesToCapture.Add(DamageStatics().DamageDef);
	RelevantAttributesToCapture.Add(DamageStatics().MetaIncomingDamageDef);
}

void UCGAS_DamageExecutionCalculation::Execute_Implementation(
	const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	OUT FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableDamageCalculation) return;

	UAbilitySystemComponent* TargetASC = ExecutionParams.GetTargetAbilitySystemComponent();
	const FGameplayEffectSpec& Spec = ExecutionParams.GetOwningSpec();

	const FGameplayTagContainer* SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
	const FGameplayTagContainer* TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();

	// 无敌状态标签直接免疫伤害
	if (TargetTags && TargetTags->HasTag(CGAS_Tags::State::Invincible)) return;

	FAggregatorEvaluateParameters EvaluationParameters;
	EvaluationParameters.SourceTags = SourceTags;
	EvaluationParameters.TargetTags = TargetTags;

	// 1. 获取基础伤害 (兼容 GE Modifier 注入的 Damage / MetaIncomingDamage 与 SetByCaller.Damage)
	float BaseDamage = 0.0f;
	float CapturedLegacyDamage = 0.0f;
	if (ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().DamageDef, EvaluationParameters, CapturedLegacyDamage)
		&& FMath::IsFinite(CapturedLegacyDamage))
	{
		BaseDamage += FMath::Max(CapturedLegacyDamage, 0.0f);
	}
	float CapturedMetaDamage = 0.0f;
	if (ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().MetaIncomingDamageDef, EvaluationParameters, CapturedMetaDamage)
		&& FMath::IsFinite(CapturedMetaDamage))
	{
		BaseDamage += FMath::Max(CapturedMetaDamage, 0.0f);
	}
	const float SetByCallerDamage = Spec.GetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, false, 0.0f);
	if (FMath::IsFinite(SetByCallerDamage))
	{
		BaseDamage += FMath::Max(SetByCallerDamage, 0.0f);
	}

	// 2. 获取攻击方攻击力 (若攻击方挂载了 CombatSet，叠加 AttackPower)
	float AttackPower = 0.0f;
	if (ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().AttackPowerDef, EvaluationParameters, AttackPower)
		&& FMath::IsFinite(AttackPower))
	{
		BaseDamage += FMath::Max(AttackPower, 0.0f);
	}

	if (!FMath::IsFinite(BaseDamage) || BaseDamage <= 0.0f) return;

	// 3. 暴击判定与暴击倍率结算 (支持通过 Context 预设确定性暴击标志，同时隔离 AoE 共享 Context)
	float CritRate = 0.0f;
	float CritMultiplier = 1.5f;
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().CriticalRateDef, EvaluationParameters, CritRate);
	ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().CriticalDamageMultiplierDef, EvaluationParameters, CritMultiplier);

	CritRate = FMath::IsFinite(CritRate) ? FMath::Clamp(CritRate, 0.0f, 1.0f) : 0.0f;
	CritMultiplier = FMath::IsFinite(CritMultiplier) ? FMath::Max(CritMultiplier, 1.0f) : 1.5f;

	float UnmitigatedDamage = BaseDamage;
	bool bIsCrit = false;
	FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Spec.GetContext());
	if (ActiveConfig.bEnableCriticalHits)
	{
		if (CGASCtx && CGASCtx->ShouldUsePresetCriticalHit())
		{
			UnmitigatedDamage *= CritMultiplier;
			bIsCrit = true;
		}
		else if (CritRate > 0.0f && FMath::FRand() < CritRate)
		{
			UnmitigatedDamage *= CritMultiplier;
			bIsCrit = true;
		}
	}

	// 4. 受击方护甲减免结算: Damage * (K / (K + Armor))
	// 允许负护甲（破甲/易伤加深伤害），并在极端负值/NaN 下安全兜底防止除零或负伤害 [SEC-05 / CGAS-P1-05]
	float ArmorMitigation = 1.0f;
	if (ActiveConfig.bEnableArmorMitigation)
	{
		float TargetArmor = 0.0f;
		ExecutionParams.AttemptCalculateCapturedAttributeMagnitude(DamageStatics().ArmorDef, EvaluationParameters, TargetArmor);
		if (!FMath::IsFinite(TargetArmor)) TargetArmor = 0.0f;
		const float RawK = FMath::IsFinite(ActiveConfig.ArmorMitigationConstant) ? ActiveConfig.ArmorMitigationConstant : 100.0f;
		const float K = FMath::Max(RawK, 1.0f);
		TargetArmor = FMath::Clamp(TargetArmor, -0.9f * K, 10000.0f);
		ArmorMitigation = K / FMath::Max(K + TargetArmor, 0.1f * K);
	}

	const float RawScale = FMath::IsFinite(ActiveConfig.GlobalDamageScale) ? ActiveConfig.GlobalDamageScale : 1.0f;
	const float DamageScale = FMath::Max(RawScale, 0.0f);
	const float RawFinalDamage = UnmitigatedDamage * ArmorMitigation * DamageScale;
	const float FinalDamage = FMath::IsFinite(RawFinalDamage) ? FMath::Max(RawFinalDamage, 0.0f) : 0.0f;

	if (CGASCtx)
	{
		CGASCtx->RecordExecutionCriticalHitResult(bIsCrit);
		CGASCtx->SetUnmitigatedDamage(FMath::IsFinite(UnmitigatedDamage) ? UnmitigatedDamage : 0.0f);
		CGASCtx->SetMitigatedDamage(FinalDamage);
	}

	if (FinalDamage > 0.0f)
	{
		// [SEC-05 / CGAS-P1-05] 优先输出至 UCGAS_MetaSet，仅在显式存在旧版 UCGAS_AttributeSet 时回退，杜绝隐式创建僵尸属性集
		if (TargetASC && TargetASC->GetSet<UCGAS_MetaSet>())
		{
			OutExecutionOutput.AddOutputModifier(
				FGameplayModifierEvaluatedData(UCGAS_MetaSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, FinalDamage));
		}
		else if (TargetASC && TargetASC->GetSet<UCGAS_AttributeSet>())
		{
			OutExecutionOutput.AddOutputModifier(
				FGameplayModifierEvaluatedData(UCGAS_AttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, FinalDamage));
		}
	}
}
