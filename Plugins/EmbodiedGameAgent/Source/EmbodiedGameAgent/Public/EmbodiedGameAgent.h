// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

EMBODIEDGAMEAGENT_API DECLARE_LOG_CATEGORY_EXTERN(LogEGA, Log, All);

class FEmbodiedGameAgentModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
