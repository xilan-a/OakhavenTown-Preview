// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogEI, Warning, All);

#define EI_PRINT_FILE (FPaths::GetCleanFilename(TEXT(__FILE__)))
#define EI_PRINT_FUNC (FString(__FUNCTION__))
#define EI_PRINT_LINE (FString::FromInt(__LINE__))
#define EI_LOGS_LINE (EI_PRINT_FILE + TEXT("[") + EI_PRINT_LINE + TEXT("]--> ") + EI_PRINT_FUNC + TEXT(": "))

class FExampleInteractionModule : public IModuleInterface
{
public:

};
