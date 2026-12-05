// Copyright @Xilan

#include "GeneralWorldMapEditor.h"
#include "Data/GWM_MapDataAsset.h"
#include "Workbench/SGWM_MapDataAssetEditor.h"

void FGeneralWorldMapEditorModule::StartupModule()
{
}

void FGeneralWorldMapEditorModule::ShutdownModule()
{
}

TSharedRef<SWidget> FGeneralWorldMapEditorModule::CreateMapWorkbenchWidget(UGWM_MapDataAsset* Asset)
{
	return SNew(SGWM_MapDataAssetEditor)
		.MapDataAsset(Asset);
}

int32 FGeneralWorldMapEditorModule::GetMapWorkbenchSectionCount()
{
	return SGWM_MapDataAssetEditor::GetSectionCount();
}

void FGeneralWorldMapEditorModule::SelectMapWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, int32 SectionIndex)
{
	if (WorkbenchWidget->GetType() != FName(TEXT("SGWM_MapDataAssetEditor"))) return;
	StaticCastSharedRef<SGWM_MapDataAssetEditor>(WorkbenchWidget)->SelectSectionByIndex(SectionIndex);
}

IMPLEMENT_MODULE(FGeneralWorldMapEditorModule, GeneralWorldMapEditor)
