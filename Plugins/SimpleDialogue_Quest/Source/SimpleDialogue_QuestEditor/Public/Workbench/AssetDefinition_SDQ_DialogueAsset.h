#pragma once

#include "AssetDefinitionDefault.h"

#include "AssetDefinition_SDQ_DialogueAsset.generated.h"

UCLASS()
class SIMPLEDIALOGUE_QUESTEDITOR_API UAssetDefinition_SDQ_DialogueAsset final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};
