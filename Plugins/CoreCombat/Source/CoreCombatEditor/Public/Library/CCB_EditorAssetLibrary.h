#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "CCB_EditorAssetLibrary.generated.h"

/** Editor-only helpers for authoring CoreCombat assets through Unreal Python. */
UCLASS(meta = (ScriptName = "CCB_EditorAssetLibrary"))
class CORECOMBATEDITOR_API UCCB_EditorAssetLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Returns the registered gameplay tag matching TagName, or an invalid tag when it is absent. */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Editor|Gameplay Tags")
	static FGameplayTag RequestGameplayTag(FName TagName, bool bErrorIfNotFound = false);

	/** Builds a container from registered tag names, omitting names that are not registered. */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Editor|Gameplay Tags")
	static FGameplayTagContainer MakeGameplayTagContainer(
		const TArray<FName>& TagNames,
		bool bErrorIfNotFound = false);
};
