#include "Workbench/AssetDefinition_SDQ_QuestAsset.h"

#include "Workbench/SDQ_AssetEditorToolkit.h"

#include "Data/SDQ_QuestAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_SDQ_QuestAsset)

#define LOCTEXT_NAMESPACE "SDQAssetDefinition"

FText UAssetDefinition_SDQ_QuestAsset::GetAssetDisplayName() const
{
	return LOCTEXT("QuestAssetName", "Quest");
}

FLinearColor UAssetDefinition_SDQ_QuestAsset::GetAssetColor() const
{
	return FLinearColor(0.94f, 0.62f, 0.20f);
}

TSoftClassPtr<UObject> UAssetDefinition_SDQ_QuestAsset::GetAssetClass() const
{
	return USDQ_QuestAsset::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_SDQ_QuestAsset::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { EAssetCategoryPaths::Misc, EAssetCategoryPaths::Gameplay };
	return Categories;
}

EAssetCommandResult UAssetDefinition_SDQ_QuestAsset::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	bool bOpenedAny = false;
	for (USDQ_QuestAsset* Asset : OpenArgs.LoadObjects<USDQ_QuestAsset>())
	{
		if (!IsValid(Asset)) continue;
		TSharedRef<FSDQ_AssetEditorToolkit> Editor = MakeShared<FSDQ_AssetEditorToolkit>();
		Editor->Init(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Asset);
		bOpenedAny = true;
	}
	return bOpenedAny ? EAssetCommandResult::Handled : EAssetCommandResult::Unhandled;
}

#undef LOCTEXT_NAMESPACE
