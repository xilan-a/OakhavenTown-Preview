// Copyright @Cooker Dev

#pragma once

#include "Toolkits/AssetEditorToolkit.h"

class UMGC_MinigameSettings;
class SMGC_SettingsEditor;

/** 《小游戏设置合集》定制编辑器宿主（NI Item Workbench 同款骨架）。 */
class FMGC_SettingsEditorToolkit : public FAssetEditorToolkit, public FGCObject
{
public:
	void InitSettingsEditor(
		const EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InToolkitHost,
		UMGC_MinigameSettings* InSettings);

	// 分区实例由编辑器动态创建，需纳入 Ctrl+S 覆盖与 GC 持有
	void TrackEditingObject(UObject* Object);
	void UntrackEditingObject(UObject* Object);

	// ---- FAssetEditorToolkit ----
	virtual void GetSaveableObjects(TArray<UObject*>& OutObjects) const override;
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;

protected:
	TSharedRef<SDockTab> SpawnWorkspaceTab(const FSpawnTabArgs& Args);

	static const FName WorkspaceTabId;

	TWeakObjectPtr<UMGC_MinigameSettings> Settings;
	TSharedPtr<SMGC_SettingsEditor> EditorWidget;
	TArray<TObjectPtr<UObject>> AuxiliaryEditingObjects;
};
