// Copyright Epic Games, Inc. All Rights Reserved.

#include "ExampleInteractionEditor.h"

IMPLEMENT_MODULE(FExampleInteractionEditorModule, ExampleInteractionEditor)

void FExampleInteractionEditorModule::StartupModule()
{
	// UAssetDefinition_EI_InteractionKey 由 UE 5.9 UAssetDefinitionRegistry 自动发现与注册
}

void FExampleInteractionEditorModule::ShutdownModule()
{
	IModuleInterface::ShutdownModule();
}
