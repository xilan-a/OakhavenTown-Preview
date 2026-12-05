// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

MULTINETARCH_API DECLARE_LOG_CATEGORY_EXTERN(LogMNA, Log, All);

class FMultiNetArchModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
