// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "AssetDefinitionDefault.h"
#include "AssetDefinition_OC_CodexEntryData.generated.h"

/**
 * AssetDefinition for UOC_CodexEntryData.
 * Note: Intentionally provides thumbnail/open metadata without a Content Browser Miscellaneous NewMenu UFactory
 * to remain compliant with host project DataAsset Hub policies (CookerEditor.DataAssetHub.FactoryMiscellaneousMenuAndCreateNewCoverage).
 */
UCLASS()
class OMNICODEXEDITOR_API UAssetDefinition_OC_CodexEntryData final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
};

/**
 * AssetDefinition for UOC_ConfigDataAsset.
 * Note: Intentionally omits a Content Browser NewMenu UFactory (authored via DataAsset Hub or standard DataAsset picker).
 */
UCLASS()
class OMNICODEXEDITOR_API UAssetDefinition_OC_ConfigDataAsset final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
};
