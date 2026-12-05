#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_ImpactReceiver.generated.h"

UINTERFACE(BlueprintType)
class CORECOMBAT_API UCCB_ImpactReceiver : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_ImpactReceiver
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Impact")
	bool CanReceiveCombatImpact(const FCCB_AttackContext& Context,
		const FCCB_ValidatedHit& Hit, FText& OutFailureReason) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Impact")
	void ReceiveCombatImpact(const FCCB_AttackContext& Context,
		const FCCB_ValidatedHit& Hit, float HealthDamage, float PoiseDamage);
};
