#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_ResourceProvider.generated.h"

UINTERFACE(BlueprintType)
class CORECOMBAT_API UCCB_ResourceProvider : public UInterface
{
	GENERATED_BODY()
};

class CORECOMBAT_API ICCB_ResourceProvider
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool GetWeaponResourceSnapshot(
		FCCB_WeaponResourceSnapshot& OutSnapshot) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool CanReloadWeapon(int32 MaxRoundsToLoad, FText& OutFailureReason) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool CommitWeaponReload(int32 MaxRoundsToLoad,
		FCCB_ReloadCommitResult& OutResult);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool CanCommitCost(const FCCB_ResourceCost& Cost, FText& OutFailureReason) const;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool CommitCost(const FCCB_ResourceCost& Cost, FCCB_CostReceipt& OutReceipt);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	void RollbackCost(const FCCB_CostReceipt& Receipt);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="CoreCombat|Resources")
	bool SpawnRecoverablePickup(const FCCB_CostReceipt& Receipt,
		const FTransform& SpawnTransform, AActor*& OutPickupActor);
};
