// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/NI_ItemDefinitionEditorToolkit.h"

#include "Data/NI_ItemDefinition.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "Framework/Docking/TabManager.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Docking/SDockTab.h"
#include "Workbench/SNI_ItemDefinitionEditor.h"

#define LOCTEXT_NAMESPACE "NI_ItemDefinitionEditorToolkit"

const FName FNI_ItemDefinitionEditorToolkit::WorkspaceTabId(
	TEXT("NI_ItemDefinitionEditor_Workspace"));

FNI_ItemDefinitionEditorToolkit::~FNI_ItemDefinitionEditorToolkit()
{
	CleanupDelegatesAndState();
}

void FNI_ItemDefinitionEditorToolkit::InitItemDefinitionEditor(
	const EToolkitMode::Type Mode,
	const TSharedPtr<IToolkitHost>& InToolkitHost,
	UNI_ItemDefinition* Definition,
	const EAssetOpenMethod InOpenMethod)
{
	check(Definition);
	ItemDefinition = Definition;

	if (!PackageReloadedHandle.IsValid())
	{
		PackageReloadedHandle = FCoreUObjectDelegates::OnPackageReloaded.AddSP(
			this, &FNI_ItemDefinitionEditorToolkit::HandlePackageReloaded);
	}
	if (!AssetsPreDeleteHandle.IsValid())
	{
		AssetsPreDeleteHandle = FEditorDelegates::OnAssetsPreDelete.AddSP(
			this, &FNI_ItemDefinitionEditorToolkit::HandleAssetsPreDelete);
	}
	if (!PreForceDeleteHandle.IsValid())
	{
		PreForceDeleteHandle = FEditorDelegates::OnPreForceDeleteObjects.AddSP(
			this, &FNI_ItemDefinitionEditorToolkit::HandleAssetsPreDelete);
	}

	const TSharedRef<FTabManager::FLayout> Layout =
		FTabManager::NewLayout(TEXT("NI_ItemDefinitionEditor_Layout_v1"))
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
		TEXT("NI_ItemDefinitionEditor"),
		Layout,
		true,
		true,
		Definition,
		false,
		false,
		TOptional<EAssetOpenMethod>(InOpenMethod));
	RegenerateMenusAndToolbars();
}

void FNI_ItemDefinitionEditorToolkit::TrackEditingObject(UObject* Object)
{
	AuxiliaryEditingObjects.RemoveAllSwap(
		[](const TWeakObjectPtr<UObject>& WeakObj)
		{
			return !WeakObj.IsValid();
		});

	if (!IsValid(Object) || Object == ItemDefinition.Get()) return;
	AuxiliaryEditingObjects.AddUnique(Object);
}

void FNI_ItemDefinitionEditorToolkit::UntrackEditingObject(UObject* Object)
{
	AuxiliaryEditingObjects.RemoveAllSwap(
		[Object](const TWeakObjectPtr<UObject>& WeakObj)
		{
			return !WeakObj.IsValid() || (Object != nullptr && WeakObj.Get() == Object);
		});
}

void FNI_ItemDefinitionEditorToolkit::GetSaveableObjects(
	TArray<UObject*>& OutObjects) const
{
	FAssetEditorToolkit::GetSaveableObjects(OutObjects);
	OutObjects.RemoveAll([](const UObject* Object) { return !IsValid(Object); });

	for (const TWeakObjectPtr<UObject>& WeakObject : AuxiliaryEditingObjects)
	{
		UObject* RawObject = WeakObject.Get();
		if (!IsValid(RawObject)) continue;

		for (UObject* TestObject = RawObject; TestObject != nullptr;
			TestObject = TestObject->GetOuter())
		{
			if (!TestObject->IsAsset()) continue;

			UPackage* Pkg = TestObject->GetOutermost();
			if (IsValid(Pkg) && Pkg->IsDirty())
			{
				OutObjects.AddUnique(TestObject);
			}
			break;
		}
	}
}

void FNI_ItemDefinitionEditorToolkit::SaveAssetAs_Execute()
{
	UNI_ItemDefinition* Primary = ItemDefinition.Get();
	if (!IsValid(Primary)) return;

	TArray<UObject*> ObjectsToSave;
	ObjectsToSave.Add(Primary);

	TArray<UObject*> SavedObjects;
	FEditorFileUtils::SaveAssetsAs(ObjectsToSave, SavedObjects);
	if (SavedObjects.IsEmpty()) return;

	OnAssetsSavedAs(SavedObjects);

	if (!GEditor) return;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem) return;

	TArray<UObject*> ObjectsToReopen;
	for (UObject* SavedObject : SavedObjects)
	{
		if (IsValid(SavedObject) && SavedObject != Primary && ShouldReopenEditorForSavedAsset(SavedObject))
		{
			ObjectsToReopen.AddUnique(SavedObject);
		}
	}

	if (ObjectsToReopen.Num() > 0)
	{
		const EToolkitMode::Type SavedToolkitMode = ToolkitMode;
		const TSharedPtr<IToolkitHost> SavedHost = ToolkitHost.Pin();
		AssetEditorSubsystem->CloseAllEditorsForAsset(Primary);
		AssetEditorSubsystem->OpenEditorForAssets_Advanced(ObjectsToReopen, SavedToolkitMode, SavedHost);
	}
}

void FNI_ItemDefinitionEditorToolkit::FindInContentBrowser_Execute()
{
	UNI_ItemDefinition* Primary = ItemDefinition.Get();
	if (!IsValid(Primary) || !GEditor) return;

	TArray<UObject*> ObjectsToSync;
	ObjectsToSync.Add(Primary);
	GEditor->SyncBrowserToObjects(ObjectsToSync);
}

FText FNI_ItemDefinitionEditorToolkit::GetTabSuffix() const
{
	const FText BaseSuffix = FAssetEditorToolkit::GetTabSuffix();
	if (!BaseSuffix.IsEmpty()) return BaseSuffix;

	if (const UNI_ItemDefinition* Primary = ItemDefinition.Get())
	{
		if (const UPackage* PrimaryPkg = Primary->GetOutermost(); IsValid(PrimaryPkg) && PrimaryPkg->IsDirty()) return INVTEXT("*");
	}

	for (const TWeakObjectPtr<UObject>& WeakObject : AuxiliaryEditingObjects)
	{
		const UObject* RawObject = WeakObject.Get();
		if (!IsValid(RawObject)) continue;

		if (const UPackage* Pkg = RawObject->GetOutermost(); IsValid(Pkg) && Pkg->IsDirty()) return INVTEXT("*");
	}

	return FText::GetEmpty();
}

void FNI_ItemDefinitionEditorToolkit::OnClose()
{
	CleanupDelegatesAndState();
	FAssetEditorToolkit::OnClose();
}

void FNI_ItemDefinitionEditorToolkit::CleanupDelegatesAndState()
{
	if (PackageReloadedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnPackageReloaded.Remove(PackageReloadedHandle);
		PackageReloadedHandle.Reset();
	}
	if (AssetsPreDeleteHandle.IsValid())
	{
		FEditorDelegates::OnAssetsPreDelete.Remove(AssetsPreDeleteHandle);
		AssetsPreDeleteHandle.Reset();
	}
	if (PreForceDeleteHandle.IsValid())
	{
		FEditorDelegates::OnPreForceDeleteObjects.Remove(PreForceDeleteHandle);
		PreForceDeleteHandle.Reset();
	}

	EditorWidget.Reset();
	AuxiliaryEditingObjects.Reset();
}

void FNI_ItemDefinitionEditorToolkit::HandlePackageReloaded(
	const EPackageReloadPhase ReloadPhase,
	FPackageReloadedEvent* Event)
{
	if (ReloadPhase != EPackageReloadPhase::OnPackageFixup || !Event) return;

	bool bChanged = false;
	if (UNI_ItemDefinition* OldPrimary = ItemDefinition.Get())
	{
		UObject* NewPrimaryObj = nullptr;
		if (Event->GetRepointedObject(OldPrimary, NewPrimaryObj))
		{
			ItemDefinition = Cast<UNI_ItemDefinition>(NewPrimaryObj);
			bChanged = true;
		}
	}

	for (int32 Index = AuxiliaryEditingObjects.Num() - 1; Index >= 0; --Index)
	{
		UObject* OldAux = AuxiliaryEditingObjects[Index].Get();
		if (!IsValid(OldAux))
		{
			AuxiliaryEditingObjects.RemoveAtSwap(Index);
			bChanged = true;
			continue;
		}

		UObject* NewAux = nullptr;
		if (Event->GetRepointedObject(OldAux, NewAux))
		{
			if (IsValid(NewAux)) AuxiliaryEditingObjects[Index] = NewAux;
			else AuxiliaryEditingObjects.RemoveAtSwap(Index);
			bChanged = true;
		}
	}

	if (bChanged && EditorWidget.IsValid())
	{
		EditorWidget->RefreshForReloadedAsset(ItemDefinition.Get());
	}
}

void FNI_ItemDefinitionEditorToolkit::HandleAssetsPreDelete(const TArray<UObject*>& ObjectsToDelete)
{
	if (ObjectsToDelete.IsEmpty()) return;

	TSet<const UObject*> DeletingSet;
	DeletingSet.Reserve(ObjectsToDelete.Num());
	for (const UObject* Obj : ObjectsToDelete)
	{
		if (Obj) DeletingSet.Add(Obj);
	}

	const int32 Removed = AuxiliaryEditingObjects.RemoveAllSwap(
		[&DeletingSet](const TWeakObjectPtr<UObject>& WeakObj)
		{
			const UObject* RawObj = WeakObj.Get();
			if (!IsValid(RawObj)) return true;
			for (const UObject* Current = RawObj; Current != nullptr; Current = Current->GetOuter())
			{
				if (DeletingSet.Contains(Current)) return true;
			}
			return false;
		});

	if (Removed > 0 && EditorWidget.IsValid())
	{
		EditorWidget->TriggerSectionContextRefresh();
	}
}

#if WITH_DEV_AUTOMATION_TESTS

void FNI_ItemDefinitionEditorToolkit::SetPrimaryEditingObjectForTests(
	UObject* Object)
{
	TArray<UObject*> ExistingObjects;
	if (HasEditingObject()) ExistingObjects = GetEditingObjects();

	for (UObject* ExistingObject : ExistingObjects)
	{
		RemoveEditingObject(ExistingObject);
	}

	ItemDefinition = Cast<UNI_ItemDefinition>(Object);
	if (IsValid(Object)) AddEditingObject(Object);
}

UObject* FNI_ItemDefinitionEditorToolkit::GetPrimaryEditingObjectForTests()
	const
{
	return GetPrimaryEditingObjectCountForTests() == 1
		? GetEditingObject()
		: nullptr;
}

int32 FNI_ItemDefinitionEditorToolkit::GetPrimaryEditingObjectCountForTests()
	const
{
	return HasEditingObject() ? GetEditingObjects().Num() : 0;
}

int32 FNI_ItemDefinitionEditorToolkit::GetAuxiliaryEditingObjectCountForTests()
	const
{
	int32 ValidCount = 0;
	for (const TWeakObjectPtr<UObject>& WeakObj : AuxiliaryEditingObjects)
	{
		if (WeakObj.IsValid()) ++ValidCount;
	}
	return ValidCount;
}

#endif // WITH_DEV_AUTOMATION_TESTS

FName FNI_ItemDefinitionEditorToolkit::GetToolkitFName() const
{
	return TEXT("NI_ItemDefinitionEditor");
}

FText FNI_ItemDefinitionEditorToolkit::GetBaseToolkitName() const
{
	return LOCTEXT("ToolkitName", "Item Workbench");
}

FString FNI_ItemDefinitionEditorToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("Item ");
}

FLinearColor FNI_ItemDefinitionEditorToolkit::GetWorldCentricTabColorScale() const
{
	return FLinearColor(0.28f, 0.61f, 0.82f, 1.0f);
}

void FNI_ItemDefinitionEditorToolkit::RegisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	FAssetEditorToolkit::RegisterTabSpawners(InTabManager);
	WorkspaceMenuCategory = InTabManager->AddLocalWorkspaceMenuCategory(
		LOCTEXT("WorkspaceMenu", "Item Workbench"));
	InTabManager->RegisterTabSpawner(
		WorkspaceTabId,
		FOnSpawnTab::CreateSP(
			this, &FNI_ItemDefinitionEditorToolkit::SpawnWorkspaceTab))
		.SetDisplayName(LOCTEXT("WorkspaceTab", "Item"))
		.SetGroup(WorkspaceMenuCategory.ToSharedRef());
}

void FNI_ItemDefinitionEditorToolkit::UnregisterTabSpawners(
	const TSharedRef<FTabManager>& InTabManager)
{
	InTabManager->UnregisterTabSpawner(WorkspaceTabId);
	FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
}

TSharedRef<SDockTab> FNI_ItemDefinitionEditorToolkit::SpawnWorkspaceTab(
	const FSpawnTabArgs& Args)
{
	check(Args.GetTabId() == WorkspaceTabId);
	return SNew(SDockTab)
		.Label(LOCTEXT("WorkspaceTabLabel", "Item Workbench"))
		[
			SAssignNew(EditorWidget, SNI_ItemDefinitionEditor)
			.ItemDefinition(ItemDefinition)
			.EditorToolkit(SharedThis(this))
			.IsReadOnly(GetOpenMethod() == EAssetOpenMethod::View)
		];
}

#undef LOCTEXT_NAMESPACE
