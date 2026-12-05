// Copyright @Cooker Dev

#pragma once

#include "Modules/ModuleManager.h"

/** 《小游戏合集》编辑器模块：设置合集的定制资产编辑器（NI 工作台同款交互）。 */
class FMiniGameCollectionEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
