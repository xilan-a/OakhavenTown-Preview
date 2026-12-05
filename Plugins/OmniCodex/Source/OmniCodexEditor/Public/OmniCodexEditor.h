// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Modules/ModuleInterface.h"

OMNICODEXEDITOR_API DECLARE_LOG_CATEGORY_EXTERN(LogOmniCodexEditor, Log, All);

class OMNICODEXEDITOR_API FOmniCodexEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
