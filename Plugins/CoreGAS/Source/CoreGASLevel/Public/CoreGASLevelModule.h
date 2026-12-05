// Copyright Cooker. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

class FCoreGASLevelModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
