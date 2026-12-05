// Copyright Cooker Project. All Rights Reserved.

#include "OmniCodexEditor.h"

#include "Localization/OC_EditorLoc.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogOmniCodexEditor);

void FOmniCodexEditorModule::StartupModule()
{
	FOC_EditorLoc::InitializeIfNeeded();
}

void FOmniCodexEditorModule::ShutdownModule()
{
	FOC_EditorLoc::Shutdown();
}

IMPLEMENT_MODULE(FOmniCodexEditorModule, OmniCodexEditor)
