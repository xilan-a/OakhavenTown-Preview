// Copyright @Cooker Dev

#include "Workbench/AssetDefinition_MGC_Settings.h"

#include "Settings/MGC_MinigameSettings.h"
#include "Workbench/MGC_SettingsEditorToolkit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_MGC_Settings)

#define LOCTEXT_NAMESPACE "AssetDefinition_MGC_Settings"

FText UAssetDefinition_MGC_Settings::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "MiniGame Settings");
}

FLinearColor UAssetDefinition_MGC_Settings::GetAssetColor() const
{
	return FLinearColor(FColor(150, 110, 210));
}

TSoftClassPtr<UObject> UAssetDefinition_MGC_Settings::GetAssetClass() const
{
	return UMGC_MinigameSettings::StaticClass();
}

EAssetCommandResult UAssetDefinition_MGC_Settings::OpenAssets(
	const FAssetOpenArgs& OpenArgs) const
{
	bool bOpenedAny = false;
	for (UMGC_MinigameSettings* Settings : OpenArgs.LoadObjects<UMGC_MinigameSettings>())
	{
		if (!IsValid(Settings)) continue;

		TSharedRef<FMGC_SettingsEditorToolkit> Editor = MakeShared<FMGC_SettingsEditorToolkit>();
		Editor->InitSettingsEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, Settings);
		bOpenedAny = true;
	}

	return bOpenedAny
		? EAssetCommandResult::Handled
		: EAssetCommandResult::Unhandled;
}

#undef LOCTEXT_NAMESPACE
