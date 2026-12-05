// Copyright Epic Games, Inc. All Rights Reserved.

#include "ExampleInteractionLevelModule.h"
#include "Utils/EI_LevelFontUtils.h"

#define LOCTEXT_NAMESPACE "FExampleInteractionLevelModule"

void FExampleInteractionLevelModule::StartupModule()
{
}

void FExampleInteractionLevelModule::ShutdownModule()
{
	FEI_LevelFontUtils::ShutdownFontCache();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FExampleInteractionLevelModule, ExampleInteractionLevel)
