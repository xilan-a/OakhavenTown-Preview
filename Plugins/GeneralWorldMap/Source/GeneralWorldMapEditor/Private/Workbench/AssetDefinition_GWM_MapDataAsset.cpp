// Copyright @Xilan

#include "Workbench/AssetDefinition_GWM_MapDataAsset.h"
#include "Data/GWM_MapDataAsset.h"
#include "Workbench/GWM_MapDataAssetEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_GWM_MapDataAsset)

#define LOCTEXT_NAMESPACE "AssetDefinition_GWM_MapDataAsset"

FText UAssetDefinition_GWM_MapDataAsset::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "World Map Data Asset");
}

FLinearColor UAssetDefinition_GWM_MapDataAsset::GetAssetColor() const
{
	return FLinearColor(FColor(70, 160, 230));
}

TSoftClassPtr<UObject> UAssetDefinition_GWM_MapDataAsset::GetAssetClass() const
{
	return UGWM_MapDataAsset::StaticClass();
}

FAssetOpenSupport UAssetDefinition_GWM_MapDataAsset::GetAssetOpenSupport(const FAssetOpenSupportArgs& OpenSupportArgs) const
{
	const bool bSupported = (OpenSupportArgs.OpenMethod == EAssetOpenMethod::Edit || OpenSupportArgs.OpenMethod == EAssetOpenMethod::View);
	return FAssetOpenSupport(OpenSupportArgs.OpenMethod, bSupported);
}

EAssetCommandResult UAssetDefinition_GWM_MapDataAsset::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	bool bOpenedAny = false;
	for (UGWM_MapDataAsset* MapAsset : OpenArgs.LoadObjects<UGWM_MapDataAsset>())
	{
		if (!IsValid(MapAsset)) continue;

		TSharedRef<FGWM_MapDataAssetEditorToolkit> Editor = MakeShared<FGWM_MapDataAssetEditorToolkit>();
		Editor->InitMapDataAssetEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, MapAsset, OpenArgs.OpenMethod);
		bOpenedAny = true;
	}

	return bOpenedAny ? EAssetCommandResult::Handled : EAssetCommandResult::Unhandled;
}

#undef LOCTEXT_NAMESPACE
