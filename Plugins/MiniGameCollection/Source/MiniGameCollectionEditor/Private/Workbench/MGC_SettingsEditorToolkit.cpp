// Copyright @Cooker Dev

#include "Workbench/MGC_SettingsEditorToolkit.h"

#include "Settings/MGC_MinigameSettings.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Workbench/SMGC_SettingsEditor.h"

#define LOCTEXT_NAMESPACE "MGC_SettingsEditorToolkit"

const FName FMGC_SettingsEditorToolkit::WorkspaceTabId(
	TEXT("MGC_SettingsEditor_Workspace"));

void FMGC_SettingsEditorToolkit::InitSettingsEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InToolkitHost,
	UMGC_MinigameSettings* InSettings)
{
	check(InSettings);
	Settings = InSettings;

	const TSharedRef<FTabManager::FLayout> Layout =
		FTabManager::NewLayout(TEXT("MGC_SettingsEditor_Layout_v1"))
		->AddArea(
			FTabManager::NewPrimaryArea()
			->SetOrientation(Orient_Vertical)
			->Split(
				FTabManager::NewStack()
				->SetHideTabWell(true)
				->AddTab(WorkspaceTabId, ETabState::OpenedTab)));

	InitAssetEditor(
		Mode,
		InToolkitHost,
		TEXT("MGC_SettingsEditor"),
		Layout,
		true,
		true,
		InSettings);
	RegenerateMenusAndToolbars();
}

void FMGC_SettingsEditorToolkit::TrackEditingObject(UObject* Object)
{
	if (IsValid(Object) && Object != Settings.Get())
	{
		AuxiliaryEditingObjects.AddUnique(Object);
	}
}

void FMGC_SettingsEditorToolkit::UntrackEditingObject(UObject* Object)
{
	// 会话级跟踪是有意的：分区实例可能先于控件销毁被重建，
	// 此处移除会丢失 Ctrl+S 覆盖与 Toolkit 的强引用；集合随 Toolkit 释放。
	(void)Object;
}

void FMGC_SettingsEditorToolkit::GetSaveableObjects(TArray<UObject*>& OutObjects) const
{
	FAssetEditorToolkit::GetSaveableObjects(OutObjects);
	for (const TObjectPtr<UObject>& Object : AuxiliaryEditingObjects)
	{
		for (UObject* TestObject = Object.Get(); TestObject != nullptr;
			TestObject = TestObject->GetOuter())
		{
			if (TestObject->IsAsset())
			{
				OutObjects.AddUnique(TestObject);
				break;
			}
		}
	}
}

void FMGC_SettingsEditorToolkit::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObjects(AuxiliaryEditingObjects);
	AuxiliaryEditingObjects.RemoveAllSwap(
		[](const UObject* Object)
		{
			return Object == nullptr;
		});
}

FString FMGC_SettingsEditorToolkit::GetReferencerName() const
{
	return TEXT("FMGC_SettingsEditorToolkit");
}

FName FMGC_SettingsEditorToolkit::GetToolkitFName() const
{
	return TEXT("MGC_SettingsEditor");
}

FText FMGC_SettingsEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "MiniGame Settings 工作台");
}

FString FMGC_SettingsEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("MGCSettings ");
}

FLinearColor FMGC_SettingsEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.59f, 0.43f, 0.82f, 1.0f);
}

void FMGC_SettingsEditorToolkit::RegisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu", "MiniGame Settings 工作台"));
	InTabManager->RegisterTabSpawner(
		WorkspaceTabId,
		FOnSpawnTab::CreateSP(
			this, &FMGC_SettingsEditorToolkit::SpawnWorkspaceTab))
		.SetDisplayName(LOCTEXT("WorkspaceTab", "MiniGame Settings"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FMGC_SettingsEditorToolkit::UnregisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	InTabManager->UnregisterTabSpawner(WorkspaceTabId);
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
}

TSharedRef<SDockTab> FMGC_SettingsEditorToolkit::SpawnWorkspaceTab(
	const FSpawnTabArgs& Args)
{
	check(Args.GetTabId() == WorkspaceTabId);
	return SNew(SDockTab)
		.Label(LOCTEXT("WorkspaceTabLabel", "MiniGame Settings 工作台"))
		[
			SAssignNew(EditorWidget, SMGC_SettingsEditor)
			.Settings(Settings)
			.EditorToolkit(SharedThis(this))
		];
}

#undef LOCTEXT_NAMESPACE
