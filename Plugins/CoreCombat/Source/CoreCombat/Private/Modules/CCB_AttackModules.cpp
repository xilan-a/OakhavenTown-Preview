#include "Modules/CCB_AttackModules.h"

bool UCCB_ValidationModuleBase::Validate_Implementation(
	const FCCB_AttackContext& Context, FText& OutFailureReason) const
{
	(void)Context;
	OutFailureReason = FText::GetEmpty();
	return true;
}

bool UCCB_CostModuleBase::Commit_Implementation(const FCCB_AttackContext& Context,
	FCCB_CostReceipt& OutReceipt, FText& OutFailureReason) const
{
	(void)Context;
	OutReceipt = FCCB_CostReceipt();
	OutFailureReason = FText::GetEmpty();
	return true;
}

void UCCB_CostModuleBase::Rollback_Implementation(const FCCB_AttackContext& Context,
	const FCCB_CostReceipt& Receipt) const
{
	(void)Context;
	(void)Receipt;
}

bool UCCB_TargetingModuleBase::AcquireTargets_Implementation(
	const FCCB_AttackContext& Context, TArray<FCCB_ValidatedHit>& OutHits,
	FText& OutFailureReason) const
{
	(void)Context;
	OutHits.Reset();
	OutFailureReason = FText::GetEmpty();
	return true;
}

bool UCCB_TargetingModuleBase::ShouldDeferToAttackWindow_Implementation() const
{
	return false;
}

float UCCB_TargetingModuleBase::GetFallbackWindowDelaySeconds_Implementation() const
{
	return -1.0f;
}

float UCCB_TargetingModuleBase::GetFallbackWindowDurationSeconds_Implementation() const
{
	return 0.1f;
}

bool UCCB_EffectModuleBase::ApplyEffects_Implementation(
	const FCCB_AttackContext& Context, const TArray<FCCB_ValidatedHit>& Hits,
	FCCB_AttackResult& InOutResult, FText& OutFailureReason) const
{
	(void)Context;
	(void)Hits;
	(void)InOutResult;
	OutFailureReason = FText::GetEmpty();
	return true;
}

void UCCB_PresentationModuleBase::PlayPresentation_Implementation(
	const FCCB_AttackContext& Context, const FCCB_AttackResult& Result) const
{
	(void)Context;
	(void)Result;
}

void UCCB_PresentationModuleBase::GatherPreloadAssets(
	TArray<FSoftObjectPath>& OutAssets) const
{
	(void)OutAssets;
}
