#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CGAS_InputConfig.generated.h"

class UInputAction;

/**
 * Struct used to map an Enhanced Input Action to a Gameplay Tag
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_InputAction
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Input")
	TObjectPtr<const UInputAction> InputAction = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Input", meta = (Categories = "Input"))
	FGameplayTag InputTag;
};

/**
 * Data Asset to store Enhanced Input to Gameplay Tag mappings
 */
UCLASS(BlueprintType)
class COREGAS_API UCGAS_InputConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Finds the corresponding UInputAction for a given InputTag */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|Input")
	const UInputAction* FindNativeInputActionForTag(UPARAM(meta = (Categories = "Input")) const FGameplayTag& InputTag, bool bLogNotFound = false) const;

	/** Reverse lookup: finds the InputTag bound to a given UInputAction. */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|Input")
	FGameplayTag FindInputTagForAction(const UInputAction* InputAction, bool bLogNotFound = false) const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "CoreGAS|Input")
	TArray<FCGAS_InputAction> AbilityInputActions;
};
