// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/AssetDefinition_NI_ItemDefinition.h"

#include "Workbench/NI_ItemDefinitionEditorToolkit.h"
#include "Data/NI_ItemDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_NI_ItemDefinition)

#define LOCTEXT_NAMESPACE "AssetDefinition_NI_ItemDefinition"

FText UAssetDefinition_NI_ItemDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "Item Definition");
}

FLinearColor UAssetDefinition_NI_ItemDefinition::GetAssetColor() const
{
	return FLinearColor(FColor(72, 156, 210));
}

TSoftClassPtr<UObject> UAssetDefinition_NI_ItemDefinition::GetAssetClass() const
{
	return UNI_ItemDefinition::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_NI_ItemDefinition::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { EAssetCategoryPaths::Gameplay };
	return Categories;
}

FAssetOpenSupport UAssetDefinition_NI_ItemDefinition::GetAssetOpenSupport(
	const FAssetOpenSupportArgs& OpenSupportArgs) const
{
	const bool bSupported = OpenSupportArgs.OpenMethod == EAssetOpenMethod::Edit
		|| OpenSupportArgs.OpenMethod == EAssetOpenMethod::View;
	return FAssetOpenSupport(OpenSupportArgs.OpenMethod, bSupported);
}

EAssetCommandResult UAssetDefinition_NI_ItemDefinition::OpenAssets(
	const FAssetOpenArgs& OpenArgs) const
{
	bool bOpenedAny = false;
	for (UNI_ItemDefinition* Definition :
		OpenArgs.LoadObjects<UNI_ItemDefinition>())
	{
		if (!IsValid(Definition)) continue;

		TSharedRef<FNI_ItemDefinitionEditorToolkit> Editor =
			MakeShared<FNI_ItemDefinitionEditorToolkit>();
		Editor->InitItemDefinitionEditor(
			OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Definition, OpenArgs.OpenMethod);
		bOpenedAny = true;
	}

	return bOpenedAny
		? EAssetCommandResult::Handled
		: EAssetCommandResult::Unhandled;
}

#undef LOCTEXT_NAMESPACE
