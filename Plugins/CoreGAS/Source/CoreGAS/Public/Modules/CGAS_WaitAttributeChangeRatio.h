#pragma once

#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "AttributeSet.h"
#include "CGAS_WaitAttributeChangeRatio.generated.h"

class UAbilitySystemComponent;

UENUM(BlueprintType)
enum class ECGASAttributeRatioComparison : uint8
{
	/** Fire when Ratio < Threshold */
	LessThan UMETA(DisplayName = "<"),
	/** Fire when Ratio <= Threshold (e.g. health <= 30%) */
	LessOrEqual UMETA(DisplayName = "<="),
	/** Fire when Ratio > Threshold */
	GreaterThan UMETA(DisplayName = ">"),
	/** Fire when Ratio >= Threshold */
	GreaterOrEqual UMETA(DisplayName = ">="),
	/** Fire on any crossing of Threshold (either direction) */
	AnyCrossing UMETA(DisplayName = "Any Crossing"),
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCGAS_AttributeChangeRatioDelegate, float, NewNumerator, float, NewDenominator, float, NewRatio);

/**
 * Ability Task that watches the ratio between two attributes (e.g. Health / MaxHealth)
 * and fires delegates when the ratio crosses a threshold.
 *
 * Typical usage: flash a "low health" warning when Health/MaxHealth drops to <= 0.3, or
 * trigger a second-wind ability at a specific HP%.
 */
UCLASS()
class COREGAS_API UCGAS_WaitAttributeChangeRatio : public UAbilityTask
{
	GENERATED_BODY()

public:
	UCGAS_WaitAttributeChangeRatio(const FObjectInitializer& ObjectInitializer);

	/** Broadcast on every ratio update (throttled to actual attribute changes). */
	UPROPERTY(BlueprintAssignable)
	FCGAS_AttributeChangeRatioDelegate OnRatioChanged;

	/** Broadcast when the ratio satisfies the Comparison against Threshold. */
	UPROPERTY(BlueprintAssignable)
	FCGAS_AttributeChangeRatioDelegate OnThresholdReached;

	/**
	 * @param Numerator           The "current" attribute (e.g. Health).
	 * @param Denominator         The "max" attribute (e.g. MaxHealth). If invalid or zero, broadcasts stop.
	 * @param Comparison          Threshold comparison mode.
	 * @param Threshold           Value to compare the ratio against (range typically 0..1).
	 * @param bTriggerOnceAndEnd  If true, EndTask after the first OnThresholdReached broadcast.
	 * @param OptionalASC         Override the ASC; defaults to the ability's ASC.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Ability|Tasks",
		meta = (HidePin = "OwningAbility", DefaultToSelf = "OwningAbility", BlueprintInternalUseOnly = "TRUE"))
	static UCGAS_WaitAttributeChangeRatio* WaitAttributeChangeRatio(
		UGameplayAbility* OwningAbility,
		FName TaskInstanceName,
		FGameplayAttribute Numerator,
		FGameplayAttribute Denominator,
		ECGASAttributeRatioComparison Comparison = ECGASAttributeRatioComparison::LessOrEqual,
		float Threshold = 0.3f,
		bool bTriggerOnceAndEnd = false,
		UAbilitySystemComponent* OptionalASC = nullptr);

	virtual void Activate() override;
	virtual void OnDestroy(bool AbilityEnded) override;

private:
	UPROPERTY()
	FGameplayAttribute NumeratorAttribute;

	UPROPERTY()
	FGameplayAttribute DenominatorAttribute;

	ECGASAttributeRatioComparison Comparison = ECGASAttributeRatioComparison::LessOrEqual;
	float Threshold = 0.3f;
	bool bTriggerOnceAndEnd = false;

	TWeakObjectPtr<UAbilitySystemComponent> WatchedASC;

	FDelegateHandle NumeratorHandle;
	FDelegateHandle DenominatorHandle;

	float LastNumerator = 0.f;
	float LastDenominator = 1.f;
	float LastRatio = 0.f;
	bool bWasSatisfied = false;
	/** [CGAS-P2-06] 记录最近一次非等于阈值侧别（-1 表示 < Threshold，+1 表示 > Threshold，0 未建立），防止擦边反弹误触发 AnyCrossing */
	int8 LastNonEqualSide = 0;

	void OnNumeratorChanged(const struct FOnAttributeChangeData& Data);
	void OnDenominatorChanged(const struct FOnAttributeChangeData& Data);
	void Recompute();
	bool IsSatisfied(float Ratio) const;
};
