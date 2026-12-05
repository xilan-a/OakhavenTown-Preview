// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

UDSCONTROLLERLEVEL_API DECLARE_LOG_CATEGORY_EXTERN(LogUDSControllerLevel, Log, All);

class FUDSControllerLevelModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
