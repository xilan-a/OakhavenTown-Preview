// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogOakhavenTown, Log, All);

/**
 * 橡木港开放世界展示关卡独立运行时模块（Source/OakhavenTown）。
 * 依赖 Cooker / CookerBridge 与全插件，独立于 Cooker 核心业务源码，可整体插拔。
 */
class OAKHAVENTOWN_API FOakhavenTownModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
