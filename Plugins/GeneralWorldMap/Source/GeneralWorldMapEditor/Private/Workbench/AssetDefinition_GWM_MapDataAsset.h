// Copyright @Xilan

#pragma once

#include "AssetDefinitionDefault.h"
#include "AssetDefinition_GWM_MapDataAsset.generated.h"

/**
 * 拦截 UGWM_MapDataAsset 的双击打开行为，呼出专用的可视化统一工作台。
 */
UCLASS()
class GENERALWORLDMAPEDITOR_API UAssetDefinition_GWM_MapDataAsset final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

protected:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual FAssetOpenSupport GetAssetOpenSupport(const FAssetOpenSupportArgs& OpenSupportArgs) const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};
