// Copyright @Xilan. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

class FGeneralWorldMapLevelModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
