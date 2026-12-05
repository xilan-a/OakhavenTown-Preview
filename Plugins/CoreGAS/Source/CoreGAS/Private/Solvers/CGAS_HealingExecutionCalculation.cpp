// Copyright Cooker. All Rights Reserved.

#include "Solvers/CGAS_HealingExecutionCalculation.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_Tags.h"
#include "AbilitySystemComponent.h"

UCGAS_HealingExecutionCalculation::UCGAS_HealingExecutionCalculation()
{
}

void UCGAS_HealingExecutionCalculation::Execute_Implementation(
	const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	OUT FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableHealingCalculation) return;

	UAbilitySystemComponent* TargetASC = ExecutionParams.GetTargetAbilitySystemComponent();
	const FGameplayEffectSpec& Spec = ExecutionParams.GetOwningSpec();

	// [CGAS-P1-05] 普通治疗拦截已死亡目标，防止残余 HoT/AoE 治疗自动复活尸体；复活请走专用 HandleRespawn
	const FGameplayTagContainer* TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();
	if ((TargetTags && TargetTags->HasTag(CGAS_Tags::State::Dead))
		|| (TargetASC && TargetASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead)))
	{
		return;
	}

	const float RawHealing = Spec.GetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Healing, false, 0.0f);
	if (!FMath::IsFinite(RawHealing)) return;
	const float RawScale = FMath::IsFinite(ActiveConfig.GlobalHealingScale) ? ActiveConfig.GlobalHealingScale : 1.0f;
	const float HealingAmount = FMath::Max(RawHealing, 0.0f) * FMath::Max(RawScale, 0.0f);
	if (!FMath::IsFinite(HealingAmount) || HealingAmount <= 0.0f) return;

	if (TargetASC && TargetASC->GetSet<UCGAS_MetaSet>())
	{
		OutExecutionOutput.AddOutputModifier(
			FGameplayModifierEvaluatedData(UCGAS_MetaSet::GetIncomingHealingAttribute(), EGameplayModOp::Additive, HealingAmount));
	}
	else if (TargetASC && TargetASC->GetSet<UCGAS_AttributeSet>())
	{
		OutExecutionOutput.AddOutputModifier(
			FGameplayModifierEvaluatedData(UCGAS_AttributeSet::GetIncomingHealingAttribute(), EGameplayModOp::Additive, HealingAmount));
	}
}
