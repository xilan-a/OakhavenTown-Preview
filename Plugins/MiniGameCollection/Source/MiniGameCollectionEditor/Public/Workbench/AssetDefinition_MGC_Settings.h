// Copyright @Cooker Dev

#pragma once

#include "AssetDefinitionDefault.h"
#include "AssetDefinition_MGC_Settings.generated.h"

UCLASS()
class MINIGAMECOLLECTIONEDITOR_API UAssetDefinition_MGC_Settings final
	: public UAssetDefinitionDefault
{
	GENERATED_BODY()

protected:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual EAssetCommandResult OpenAssets(
		const FAssetOpenArgs& OpenArgs) const override;
};
