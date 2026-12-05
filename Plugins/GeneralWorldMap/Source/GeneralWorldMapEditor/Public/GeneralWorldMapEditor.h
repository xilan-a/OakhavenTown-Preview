// Copyright @Xilan

#pragma once

#include "Modules/ModuleManager.h"

class SWidget;
class UGWM_MapDataAsset;

/**
 * 通用世界地图编辑器模块：
 * 提供针对 UGWM_MapDataAsset 的可视化统一工作台（与 NI Item 工作台同款交互体验）。
 */
class FGeneralWorldMapEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** 工作台测试与程序化创建辅助接口 */
	GENERALWORLDMAPEDITOR_API static TSharedRef<SWidget> CreateMapWorkbenchWidget(UGWM_MapDataAsset* Asset);
	GENERALWORLDMAPEDITOR_API static int32 GetMapWorkbenchSectionCount();
	GENERALWORLDMAPEDITOR_API static void SelectMapWorkbenchSection(const TSharedRef<SWidget>& WorkbenchWidget, int32 SectionIndex);
};
