// Copyright @Xilan

#include "Workbench/GWM_MapDataAssetEditorToolkit.h"
#include "Data/GWM_MapDataAsset.h"
#include "Localization/GWM_EditorLoc.h"
#include "Workbench/SGWM_MapDataAssetEditor.h"
#include "Widgets/Docking/SDockTab.h"

const FName FGWM_MapDataAssetEditorToolkit::WorkspaceTabId(TEXT("GWM_MapDataAssetEditor_Workspace"));

void FGWM_MapDataAssetEditorToolkit::InitMapDataAssetEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InToolkitHost,
	UGWM_MapDataAsset* InMapAsset,
	const TOptional<EAssetOpenMethod>& InOpenMethod)
{
	if (!IsValid(InMapAsset)) return;

	MapDataAsset = InMapAsset;

	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout("GWM_MapDataAssetEditor_Layout_v1")
		->AddArea
		(
			FTabManager::NewPrimaryArea()->SetOrientation(Orient_Vertical)
			->Split
			(
				FTabManager::NewStack()
				->SetSizeCoefficient(1.0f)
				->AddTab(WorkspaceTabId, ETabState::OpenedTab)
			)
		);

	FAssetEditorToolkit::InitAssetEditor(
		Mode,
		InToolkitHost,
		FName("GWM_MapDataAssetEditorApp"),
		Layout,
		/*bCreateDefaultStandaloneMenu=*/ true,
		/*bCreateDefaultToolbar=*/ true,
		InMapAsset,
		/*bInIsToolbarFocusable=*/ false,
		/*bInUseSmallToolbarIcons=*/ false,
		InOpenMethod);
}

void FGWM_MapDataAssetEditorToolkit::OnClose()
{
	EditorWidget.Reset();
	FAssetEditorToolkit::OnClose();
}

void FGWM_MapDataAssetEditorToolkit::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(MapDataAsset);
}

FString FGWM_MapDataAssetEditorToolkit::GetReferencerName() const
{
	return TEXT("FGWM_MapDataAssetEditorToolkit");
}

FName FGWM_MapDataAssetEditorToolkit::GetToolkitFName() const
{
	return FName("GWM_MapDataAssetEditor");
}

FText FGWM_MapDataAssetEditorToolkit::GetBaseToolkitName() const
{
	return GWM_ED_LOC("Toolkit_AppLabel", "World Map Workbench", "世界地图工作台");
}

FString FGWM_MapDataAssetEditorToolkit::GetWorldCentricTabPrefix() const
{
	return GWM_ED_LOC("Toolkit_WorldCentricPrefix", "WorldMap ", "世界地图 ").ToString();
}

FLinearColor FGWM_MapDataAssetEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.25f, 0.6f, 0.9f);
}

void FGWM_MapDataAssetEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		GWM_ED_LOC("Toolkit_WorkspaceMenu", "World Map Editor", "世界地图编辑器"));

	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

	InTabManager->RegisterTabSpawner(
		WorkspaceTabId,
		FOnSpawnTab::CreateSP(this, &FGWM_MapDataAssetEditorToolkit::SpawnWorkspaceTab))
		.SetDisplayName(GWM_ED_LOC("Toolkit_WorkspaceTabTitle", "Map Workbench", "地图工作台"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FGWM_MapDataAssetEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
	InTabManager->UnregisterTabSpawner(WorkspaceTabId);
}

TSharedRef<SDockTab> FGWM_MapDataAssetEditorToolkit::SpawnWorkspaceTab(const FSpawnTabArgs& Args)
{
	check(Args.GetTabId() == WorkspaceTabId);

	EditorWidget = SNew(SGWM_MapDataAssetEditor)
		.MapDataAsset(MapDataAsset)
		.EditorToolkit(SharedThis(this));

	return SNew(SDockTab)
		.Label(GWM_ED_LOC("Toolkit_WorkspaceTabTitle", "Map Workbench", "地图工作台"))
		.TabColorScale(GetWorldCentricTabColorScale())
		.OnTabClosed(SDockTab::FOnTabClosedCallback::CreateSP(this, &FGWM_MapDataAssetEditorToolkit::HandleWorkspaceTabClosed))
		[
			EditorWidget.ToSharedRef()
		];
}

void FGWM_MapDataAssetEditorToolkit::HandleWorkspaceTabClosed(TSharedRef<SDockTab> ClosedTab)
{
	(void)ClosedTab;
	EditorWidget.Reset();
}
