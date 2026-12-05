#include "Modules/CGAS_WaitAttributeChangeRatio.h"
#include "AbilitySystemComponent.h"

UCGAS_WaitAttributeChangeRatio::UCGAS_WaitAttributeChangeRatio(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UCGAS_WaitAttributeChangeRatio* UCGAS_WaitAttributeChangeRatio::WaitAttributeChangeRatio(
	UGameplayAbility* OwningAbility,
	FName TaskInstanceName,
	FGameplayAttribute Numerator,
	FGameplayAttribute Denominator,
	ECGASAttributeRatioComparison Comparison,
	float Threshold,
	bool bTriggerOnceAndEnd,
	UAbilitySystemComponent* OptionalASC)
{
	UCGAS_WaitAttributeChangeRatio* Task = NewAbilityTask<UCGAS_WaitAttributeChangeRatio>(OwningAbility, TaskInstanceName);
	Task->NumeratorAttribute = Numerator;
	Task->DenominatorAttribute = Denominator;
	Task->Comparison = Comparison;
	Task->Threshold = Threshold;
	Task->bTriggerOnceAndEnd = bTriggerOnceAndEnd;
	Task->WatchedASC = OptionalASC;
	return Task;
}

void UCGAS_WaitAttributeChangeRatio::Activate()
{
	if (!WatchedASC.IsValid())
	{
		WatchedASC = AbilitySystemComponent.Get();
	}

	UAbilitySystemComponent* ASC = WatchedASC.Get();
	if (!ASC || !NumeratorAttribute.IsValid() || !DenominatorAttribute.IsValid())
	{
		EndTask();
		return;
	}

	LastNumerator = ASC->GetNumericAttribute(NumeratorAttribute);
	LastDenominator = ASC->GetNumericAttribute(DenominatorAttribute);

	NumeratorHandle = ASC->GetGameplayAttributeValueChangeDelegate(NumeratorAttribute)
		.AddUObject(this, &UCGAS_WaitAttributeChangeRatio::OnNumeratorChanged);
	DenominatorHandle = ASC->GetGameplayAttributeValueChangeDelegate(DenominatorAttribute)
		.AddUObject(this, &UCGAS_WaitAttributeChangeRatio::OnDenominatorChanged);

	// [CGAS-P2-06] 分母 <= 0 或非有限值时停止广播，不伪造 0.f 比例触发低血阈值
	if (!FMath::IsFinite(LastNumerator) || !FMath::IsFinite(LastDenominator) || LastDenominator <= 0.f)
	{
		LastRatio = 0.f;
		bWasSatisfied = false;
		LastNonEqualSide = 0;
		return;
	}

	LastRatio = LastNumerator / LastDenominator;
	if (LastRatio < Threshold) LastNonEqualSide = -1;
	else if (LastRatio > Threshold) LastNonEqualSide = 1;
	else LastNonEqualSide = 0;

	bWasSatisfied = (Comparison == ECGASAttributeRatioComparison::AnyCrossing) ? false : IsSatisfied(LastRatio);

	// Initial evaluation so callers can react to already-satisfied states without waiting for a change.
	if (ShouldBroadcastAbilityTaskDelegates())
	{
		OnRatioChanged.Broadcast(LastNumerator, LastDenominator, LastRatio);
		if (bWasSatisfied && ShouldBroadcastAbilityTaskDelegates())
		{
			OnThresholdReached.Broadcast(LastNumerator, LastDenominator, LastRatio);
			if (bTriggerOnceAndEnd)
			{
				EndTask();
				return;
			}
		}
	}
}

void UCGAS_WaitAttributeChangeRatio::OnDestroy(bool AbilityEnded)
{
	if (UAbilitySystemComponent* ASC = WatchedASC.Get())
	{
		if (NumeratorHandle.IsValid())
		{
			ASC->GetGameplayAttributeValueChangeDelegate(NumeratorAttribute).Remove(NumeratorHandle);
		}
		if (DenominatorHandle.IsValid())
		{
			ASC->GetGameplayAttributeValueChangeDelegate(DenominatorAttribute).Remove(DenominatorHandle);
		}
	}

	Super::OnDestroy(AbilityEnded);
}

void UCGAS_WaitAttributeChangeRatio::OnNumeratorChanged(const FOnAttributeChangeData& Data)
{
	LastNumerator = Data.NewValue;
	Recompute();
}

void UCGAS_WaitAttributeChangeRatio::OnDenominatorChanged(const FOnAttributeChangeData& Data)
{
	LastDenominator = Data.NewValue;
	Recompute();
}

void UCGAS_WaitAttributeChangeRatio::Recompute()
{
	// [CGAS-P2-06] 分母无效或 <= 0 时停止广播
	if (!FMath::IsFinite(LastNumerator) || !FMath::IsFinite(LastDenominator) || LastDenominator <= 0.f) return;

	const float NewRatio = LastNumerator / LastDenominator;
	if (!FMath::IsFinite(NewRatio)) return;

	const bool bNowSatisfied = IsSatisfied(NewRatio);
	LastRatio = NewRatio;
	if (NewRatio < Threshold) LastNonEqualSide = -1;
	else if (NewRatio > Threshold) LastNonEqualSide = 1;

	if (!ShouldBroadcastAbilityTaskDelegates()) return;

	const bool bShouldTriggerThreshold = (bNowSatisfied && !bWasSatisfied);
	bWasSatisfied = (Comparison == ECGASAttributeRatioComparison::AnyCrossing) ? false : bNowSatisfied;

	OnRatioChanged.Broadcast(LastNumerator, LastDenominator, NewRatio);

	// [CGAS-P2-06] 首个广播可能已结束任务或技能，二次广播前必须重判存活
	if (bShouldTriggerThreshold && ShouldBroadcastAbilityTaskDelegates())
	{
		OnThresholdReached.Broadcast(LastNumerator, LastDenominator, NewRatio);
		if (bTriggerOnceAndEnd)
		{
			EndTask();
			return;
		}
	}
}

bool UCGAS_WaitAttributeChangeRatio::IsSatisfied(float Ratio) const
{
	switch (Comparison)
	{
	case ECGASAttributeRatioComparison::LessThan:       return Ratio <  Threshold;
	case ECGASAttributeRatioComparison::LessOrEqual:    return Ratio <= Threshold;
	case ECGASAttributeRatioComparison::GreaterThan:    return Ratio >  Threshold;
	case ECGASAttributeRatioComparison::GreaterOrEqual: return Ratio >= Threshold;
	case ECGASAttributeRatioComparison::AnyCrossing:
		// [CGAS-P2-06] 仅当严格跨越阈值两侧（< Threshold -> > Threshold 或反之）时触发，防止擦边反弹误报
		return (LastNonEqualSide < 0 && Ratio > Threshold) || (LastNonEqualSide > 0 && Ratio < Threshold);
	default: return false;
	}
}
