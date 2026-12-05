// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

COREGAS_API DECLARE_LOG_CATEGORY_EXTERN(LogCoreGAS, Log, All);

class FCoreGASModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
