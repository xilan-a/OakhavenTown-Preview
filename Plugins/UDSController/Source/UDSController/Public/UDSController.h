// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

UDSCONTROLLER_API DECLARE_LOG_CATEGORY_EXTERN(LogUDSController, Log, All);

class FUDSControllerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
