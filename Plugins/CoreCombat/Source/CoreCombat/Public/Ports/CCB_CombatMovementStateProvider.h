#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "CCB_CombatMovementStateProvider.generated.h"

/** Project-neutral locomotion state queried by CoreCombat accuracy/camera systems. */
UINTERFACE(BlueprintType)
class CORECOMBAT_API UCCB_CombatMovementStateProvider : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_CombatMovementStateProvider
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Movement")
	bool IsCombatCrouched() const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Movement")
	bool IsCombatAirborne() const;
};
