// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleManager.h"

OMNICODEX_API DECLARE_LOG_CATEGORY_EXTERN(LogOmniCodex, Log, All);

class FOmniCodexModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
