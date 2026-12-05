// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "AssetDefinition.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/GCObject.h"

class UGWM_MapDataAsset;
class SGWM_MapDataAssetEditor;
class SDockTab;

/**
 * UGWM_MapDataAsset 专属资产编辑器宿主（NI Item Workbench 同款体系）。
 * 管理 TabDock、Ctrl+S 快速保存与工作台控件生命周期。
 */
class FGWM_MapDataAssetEditorToolkit : public FAssetEditorToolkit, public FGCObject
{
public:
	void InitMapDataAssetEditor(
		const EToolkitMode::Type Mode,
		const TSharedPtr<IToolkitHost>& InToolkitHost,
		UGWM_MapDataAsset* InMapAsset,
		const TOptional<EAssetOpenMethod>& InOpenMethod = TOptional<EAssetOpenMethod>());

	/** 公有转发接口：调用基类 FAssetEditorToolkit::GetSaveableObjects（含 IsAsset 与 AddUnique 校验） */
	void CollectSaveableObjects(TArray<UObject*>& OutObjects) const { GetSaveableObjects(OutObjects); }

	// ---- FAssetEditorToolkit ----
	virtual void OnClose() override;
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
	void HandleWorkspaceTabClosed(TSharedRef<SDockTab> ClosedTab);

	static const FName WorkspaceTabId;

	TObjectPtr<UGWM_MapDataAsset> MapDataAsset;
	TSharedPtr<SGWM_MapDataAssetEditor> EditorWidget;
};
