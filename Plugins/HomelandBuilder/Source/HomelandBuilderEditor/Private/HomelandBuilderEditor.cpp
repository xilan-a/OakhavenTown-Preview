// Copyright Epic Games, Inc. All Rights Reserved.

#include "HomelandBuilderEditor.h"

#include "Localization/HB_EditorLoc.h"

void FHomelandBuilderEditorModule::StartupModule()
{
	FHB_EditorLoc::InitializeIfNeeded();
}

void FHomelandBuilderEditorModule::ShutdownModule()
{
	FHB_EditorLoc::Shutdown();
}

IMPLEMENT_MODULE(FHomelandBuilderEditorModule, HomelandBuilderEditor)
