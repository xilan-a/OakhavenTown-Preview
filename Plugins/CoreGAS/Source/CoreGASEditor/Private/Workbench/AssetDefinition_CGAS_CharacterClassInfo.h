#pragma once

#include "AssetDefinitionDefault.h"
#include "AssetDefinition_CGAS_CharacterClassInfo.generated.h"

UCLASS()
class UAssetDefinition_CGAS_CharacterClassInfo final
	: public UAssetDefinitionDefault
{
	GENERATED_BODY()

protected:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual EAssetCommandResult OpenAssets(
		const FAssetOpenArgs& OpenArgs) const override;
	virtual EAssetCommandResult PerformAssetDiff(
		const FAssetDiffArgs& DiffArgs) const override;
};
