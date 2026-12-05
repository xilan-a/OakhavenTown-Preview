#include "Workbench/AssetDefinition_SDQ_DialogueAsset.h"

#include "Workbench/SDQ_AssetEditorToolkit.h"

#include "Data/SDQ_DialogueAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_SDQ_DialogueAsset)

#define LOCTEXT_NAMESPACE "SDQAssetDefinition"

FText UAssetDefinition_SDQ_DialogueAsset::GetAssetDisplayName() const
{
	return LOCTEXT("DialogueAssetName", "Dialogue");
}

FLinearColor UAssetDefinition_SDQ_DialogueAsset::GetAssetColor() const
{
	return FLinearColor(0.20f, 0.56f, 0.93f);
}

TSoftClassPtr<UObject> UAssetDefinition_SDQ_DialogueAsset::GetAssetClass() const
{
	return USDQ_DialogueAsset::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_SDQ_DialogueAsset::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { EAssetCategoryPaths::Misc, EAssetCategoryPaths::Gameplay };
	return Categories;
}

EAssetCommandResult UAssetDefinition_SDQ_DialogueAsset::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	bool bOpenedAny = false;
	for (USDQ_DialogueAsset* Asset : OpenArgs.LoadObjects<USDQ_DialogueAsset>())
	{
		if (!IsValid(Asset)) continue;
		TSharedRef<FSDQ_AssetEditorToolkit> Editor = MakeShared<FSDQ_AssetEditorToolkit>();
		Editor->Init(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Asset);
		bOpenedAny = true;
	}
	return bOpenedAny ? EAssetCommandResult::Handled : EAssetCommandResult::Unhandled;
}

#undef LOCTEXT_NAMESPACE
