// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Toolkits/AssetEditorToolkit.h"

class SDockTab;
class SNI_ItemDefinitionEditor;
class UNI_ItemDefinition;
class FSpawnTabArgs;
class FPackageReloadedEvent;
enum class EPackageReloadPhase : uint8;

class FNI_ItemDefinitionEditorToolkit final
	: public FAssetEditorToolkit
{
public:
	virtual ~FNI_ItemDefinitionEditorToolkit() override;

	void InitItemDefinitionEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InToolkitHost,
		UNI_ItemDefinition* Definition,
		EAssetOpenMethod InOpenMethod = EAssetOpenMethod::Edit);

	void TrackEditingObject(UObject* Object);
	void UntrackEditingObject(UObject* Object);
	virtual void GetSaveableObjects(TArray<UObject*>& OutObjects) const override;
	virtual void SaveAssetAs_Execute() override;
	virtual void FindInContentBrowser_Execute() override;
	virtual FText GetTabSuffix() const override;
	virtual void OnClose() override;

	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void RegisterTabSpawners(
		const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(
		const TSharedRef<FTabManager>& InTabManager) override;

#if WITH_DEV_AUTOMATION_TESTS
	void SetPrimaryEditingObjectForTests(UObject* Object);
	UObject* GetPrimaryEditingObjectForTests() const;
	int32 GetPrimaryEditingObjectCountForTests() const;
	int32 GetAuxiliaryEditingObjectCountForTests() const;
#endif

private:
	TSharedRef<SDockTab> SpawnWorkspaceTab(const FSpawnTabArgs& Args);
	void HandlePackageReloaded(EPackageReloadPhase ReloadPhase, FPackageReloadedEvent* Event);
	void HandleAssetsPreDelete(const TArray<UObject*>& ObjectsToDelete);
	void CleanupDelegatesAndState();

	static const FName WorkspaceTabId;
	TWeakObjectPtr<UNI_ItemDefinition> ItemDefinition;
	TArray<TWeakObjectPtr<UObject>> AuxiliaryEditingObjects;
	TSharedPtr<SNI_ItemDefinitionEditor> EditorWidget;
	FDelegateHandle PackageReloadedHandle;
	FDelegateHandle AssetsPreDeleteHandle;
	FDelegateHandle PreForceDeleteHandle;
};
