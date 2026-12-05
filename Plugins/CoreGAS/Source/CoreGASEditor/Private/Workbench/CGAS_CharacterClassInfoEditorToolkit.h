#pragma once

#include "CoreMinimal.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/GCObject.h"

class FSpawnTabArgs;
class SCGAS_CharacterWorkbench;
class SDockTab;
class UCGAS_CharacterClassInfo;

class FCGAS_CharacterClassInfoEditorToolkit final
	: public FAssetEditorToolkit
	, public FGCObject
{
public:
	FCGAS_CharacterClassInfoEditorToolkit();
	virtual ~FCGAS_CharacterClassInfoEditorToolkit() override;

	static bool IsLiveToolkitInstance(const IAssetEditorInstance* Instance);

	void InitCharacterEditor(
		EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InToolkitHost,
		UCGAS_CharacterClassInfo* InClassInfo);

	void ActivateSection(FName SectionId);

	void TrackEditingObject(UObject* Object);
	void UntrackEditingObject(UObject* Object);
	virtual void GetSaveableObjects(TArray<UObject*>& OutObjects) const override;
	virtual void SaveAssetAs_Execute() override;
	virtual void FindInContentBrowser_Execute() override;
	virtual void OnAssetsSaved(const TArray<UObject*>& SavedObjects) override;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;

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
	int32 GetAuxiliaryEditingObjectCountForTests() const;
#endif

private:
	TSharedRef<SDockTab> SpawnWorkspaceTab(const FSpawnTabArgs& Args);
	void PruneInvalidAuxiliaryObjects();

	static const FName WorkspaceTabId;
	static TSet<const IAssetEditorInstance*> LiveInstances;
	TWeakObjectPtr<UCGAS_CharacterClassInfo> ClassInfo;
	TArray<TObjectPtr<UObject>> AuxiliaryEditingObjects;
	TSharedPtr<SCGAS_CharacterWorkbench> WorkbenchWidget;
	mutable bool bPrimaryOnlySaveables = false;
};
