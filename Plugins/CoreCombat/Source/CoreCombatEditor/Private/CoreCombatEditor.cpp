// Copyright Cooker Game. All Rights Reserved.

#include "CoreCombatEditor.h"
#include "Localization/CCB_EditorLoc.h"
#include "Modules/ModuleManager.h"

void FCoreCombatEditorModule::StartupModule()
{
	FCCB_EditorLoc::InitializeIfNeeded();
}

void FCoreCombatEditorModule::ShutdownModule()
{
	FCCB_EditorLoc::Shutdown();
}

IMPLEMENT_MODULE(FCoreCombatEditorModule, CoreCombatEditor)
