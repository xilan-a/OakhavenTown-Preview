// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "AssetDefinitionDefault.h"
#include "AssetDefinition_EI_InteractionKey.generated.h"

/**
 * UE 5.9 AssetDefinition for UEI_InteractionKey.
 * Replaces legacy FAssetTypeActions_Base registration and exposes root EAssetCategoryPaths::Misc.
 */
UCLASS()
class EXAMPLEINTERACTIONEDITOR_API UAssetDefinition_EI_InteractionKey : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
};
