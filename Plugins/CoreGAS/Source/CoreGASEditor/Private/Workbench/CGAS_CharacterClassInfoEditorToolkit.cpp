#include "Workbench/CGAS_CharacterClassInfoEditorToolkit.h"

#include "Workbench/SCGAS_CharacterWorkbench.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Data/SGAS_StatRegistry.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "UObject/Package.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "CGAS_CharacterClassInfoEditorToolkit"

const FName FCGAS_CharacterClassInfoEditorToolkit::WorkspaceTabId(
	TEXT("CGAS_CharacterWorkbench_Workspace"));

TSet<const IAssetEditorInstance*> FCGAS_CharacterClassInfoEditorToolkit::LiveInstances;

FCGAS_CharacterClassInfoEditorToolkit::FCGAS_CharacterClassInfoEditorToolkit()
{
	LiveInstances.Add(this);
}

FCGAS_CharacterClassInfoEditorToolkit::~FCGAS_CharacterClassInfoEditorToolkit()
{
	LiveInstances.Remove(this);
}

bool FCGAS_CharacterClassInfoEditorToolkit::IsLiveToolkitInstance(const IAssetEditorInstance* Instance)
{
	return Instance != nullptr && LiveInstances.Contains(Instance);
}

void FCGAS_CharacterClassInfoEditorToolkit::InitCharacterEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InToolkitHost,
	UCGAS_CharacterClassInfo* InClassInfo)
{
	check(InClassInfo);
	ClassInfo = InClassInfo;

	const TSharedRef<FTabManager::FLayout> Layout =
		FTabManager::NewLayout(TEXT("CGAS_CharacterWorkbench_Layout_v1"))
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
		TEXT("CGAS_CharacterWorkbench"),
		Layout,
		true,
		true,
		InClassInfo);
	RegenerateMenusAndToolbars();
}

void FCGAS_CharacterClassInfoEditorToolkit::ActivateSection(FName SectionId)
{
	if (!SectionId.IsNone() && WorkbenchWidget.IsValid()) WorkbenchWidget->ActivateSection(SectionId);
}

void FCGAS_CharacterClassInfoEditorToolkit::PruneInvalidAuxiliaryObjects()
{
	AuxiliaryEditingObjects.RemoveAllSwap(
		[](const TObjectPtr<UObject>& Object) { return !IsValid(Object.Get()); });
}

void FCGAS_CharacterClassInfoEditorToolkit::TrackEditingObject(UObject* Object)
{
	PruneInvalidAuxiliaryObjects();
	if (!IsValid(Object) || Object == ClassInfo.Get()) return;
	AuxiliaryEditingObjects.AddUnique(Object);
}

void FCGAS_CharacterClassInfoEditorToolkit::UntrackEditingObject(UObject* Object)
{
	if (Object)
	{
		AuxiliaryEditingObjects.RemoveSwap(Object);
	}
	PruneInvalidAuxiliaryObjects();
}

void FCGAS_CharacterClassInfoEditorToolkit::GetSaveableObjects(
	TArray<UObject*>& OutObjects) const
{
	FAssetEditorToolkit::GetSaveableObjects(OutObjects);
	if (bPrimaryOnlySaveables) return;

	for (const TObjectPtr<UObject>& Object : AuxiliaryEditingObjects)
	{
		UObject* RawObj = Object.Get();
		if (!IsValid(RawObj)) continue;
		for (UObject* Outer = RawObj; Outer; Outer = Outer->GetOuter())
		{
			if (Outer->IsAsset())
			{
				OutObjects.AddUnique(Outer);
				break;
			}
		}
	}
}

void FCGAS_CharacterClassInfoEditorToolkit::SaveAssetAs_Execute()
{
	// Save As operates only on the primary CharacterClassInfo asset, never on auxiliary/shared assets.
	TGuardValue<bool> PrimaryGuard(bPrimaryOnlySaveables, true);
	FAssetEditorToolkit::SaveAssetAs_Execute();
}

void FCGAS_CharacterClassInfoEditorToolkit::FindInContentBrowser_Execute()
{
	// Browse in Content Browser focuses only on the primary CharacterClassInfo asset.
	if (!GEditor || !HasEditingObject()) return;
	GEditor->SyncBrowserToObjects(GetEditingObjects());
}

void FCGAS_CharacterClassInfoEditorToolkit::OnAssetsSaved(const TArray<UObject*>& SavedObjects)
{
	FAssetEditorToolkit::OnAssetsSaved(SavedObjects);

	// Release shared USGAS_StatRegistry references once saved so global registries are not pinned indefinitely.
	AuxiliaryEditingObjects.RemoveAllSwap([](const TObjectPtr<UObject>& Obj)
	{
		UObject* RawObj = Obj.Get();
		if (!IsValid(RawObj)) return true;
		if (RawObj->IsA<USGAS_StatRegistry>())
		{
			const UPackage* Pkg = RawObj->GetOutermost();
			return !Pkg || !Pkg->IsDirty();
		}
		return false;
	});
}

void FCGAS_CharacterClassInfoEditorToolkit::AddReferencedObjects(
	FReferenceCollector& Collector)
{
	// Never mutate container structure inside GC reference collection callback.
	Collector.AddReferencedObjects(AuxiliaryEditingObjects);
}

FString FCGAS_CharacterClassInfoEditorToolkit::GetReferencerName() const
{
	return TEXT("FCGAS_CharacterClassInfoEditorToolkit");
}

FName FCGAS_CharacterClassInfoEditorToolkit::GetToolkitFName() const
{
	return TEXT("CGAS_CharacterWorkbench");
}

FText FCGAS_CharacterClassInfoEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "Character Workbench");
}

FString FCGAS_CharacterClassInfoEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("Character ");
}

FLinearColor
FCGAS_CharacterClassInfoEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.72f, 0.28f, 0.35f, 1.0f);
}

void FCGAS_CharacterClassInfoEditorToolkit::RegisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu", "Character Workbench"));
	InTabManager->RegisterTabSpawner(
		WorkspaceTabId,
		FOnSpawnTab::CreateSP(
			this, &FCGAS_CharacterClassInfoEditorToolkit::SpawnWorkspaceTab))
		.SetDisplayName(LOCTEXT("WorkspaceTab", "Character"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FCGAS_CharacterClassInfoEditorToolkit::UnregisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	InTabManager->UnregisterTabSpawner(WorkspaceTabId);
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
}

TSharedRef<SDockTab>
FCGAS_CharacterClassInfoEditorToolkit::SpawnWorkspaceTab(
	const FSpawnTabArgs& Args)
{
	check(Args.GetTabId() == WorkspaceTabId);
	return SNew(SDockTab)
		.Label(LOCTEXT("WorkspaceTabLabel", "Character Workbench"))
		[
			SAssignNew(WorkbenchWidget, SCGAS_CharacterWorkbench)
			.ClassInfo(ClassInfo)
			.EditorToolkit(SharedThis(this))
		];
}

#if WITH_DEV_AUTOMATION_TESTS

void FCGAS_CharacterClassInfoEditorToolkit::SetPrimaryEditingObjectForTests(
	UObject* Object)
{
	if (HasEditingObject())
	{
		const TArray<UObject*> ExistingObjects = GetEditingObjects();
		for (UObject* ExistingObject : ExistingObjects)
		{
			RemoveEditingObject(ExistingObject);
		}
	}

	ClassInfo = Cast<UCGAS_CharacterClassInfo>(Object);
	if (IsValid(Object))
	{
		AddEditingObject(Object);
	}
}

int32 FCGAS_CharacterClassInfoEditorToolkit::
	GetAuxiliaryEditingObjectCountForTests() const
{
	return AuxiliaryEditingObjects.Num();
}

#endif

#undef LOCTEXT_NAMESPACE
