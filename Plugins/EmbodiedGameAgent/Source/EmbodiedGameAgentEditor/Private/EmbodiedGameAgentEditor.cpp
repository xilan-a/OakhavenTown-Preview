// Copyright Cooker Project. All Rights Reserved.

#include "EmbodiedGameAgentEditor.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Workbench/SEGA_PromptInspectorTab.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "EmbodiedGameAgentEditor"

const FName FEmbodiedGameAgentEditorModule::PromptInspectorTabId(TEXT("EGAPromptInspector"));

void FEmbodiedGameAgentEditorModule::StartupModule()
{
	RegisterTabSpawners();

	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FEmbodiedGameAgentEditorModule::RegisterMenus));

	OpenPromptInspectorConsoleCmd = IConsoleManager::Get().RegisterConsoleCommand(
		TEXT("EGA.OpenPromptInspector"),
		TEXT("Opens the EGA Prompt & Session Inspector dockable editor tab."),
		FConsoleCommandDelegate::CreateRaw(this, &FEmbodiedGameAgentEditorModule::OpenPromptInspectorTab),
		ECVF_Default);
}

void FEmbodiedGameAgentEditorModule::ShutdownModule()
{
	if (OpenPromptInspectorConsoleCmd != nullptr)
	{
		IConsoleManager::Get().UnregisterConsoleObject(OpenPromptInspectorConsoleCmd);
		OpenPromptInspectorConsoleCmd = nullptr;
	}

	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	UnregisterTabSpawners();
}

void FEmbodiedGameAgentEditorModule::OpenPromptInspectorTab()
{
	if (!FSlateApplication::IsInitialized()) return;
	FGlobalTabmanager::Get()->TryInvokeTab(PromptInspectorTabId);
}

void FEmbodiedGameAgentEditorModule::RegisterTabSpawners()
{
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
		PromptInspectorTabId,
		FOnSpawnTab::CreateRaw(this, &FEmbodiedGameAgentEditorModule::SpawnPromptInspectorTab))
		.SetDisplayName(LOCTEXT("PromptInspectorTabTitle", "EGA Prompt & Session Inspector"))
		.SetTooltipText(LOCTEXT(
			"PromptInspectorTabTooltip",
			"Inspect full unescaped EGA LLM prompts (Slots 1-8), exact wire prompts, and responses with strict session isolation."))
		.SetGroup(WorkspaceMenu::GetMenuStructure().GetToolsCategory())
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"));
}

void FEmbodiedGameAgentEditorModule::UnregisterTabSpawners()
{
	if (!FSlateApplication::IsInitialized()) return;
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(PromptInspectorTabId);
}

void FEmbodiedGameAgentEditorModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"));
	if (!ToolsMenu) return;

	FToolMenuSection& Section = ToolsMenu->FindOrAddSection(TEXT("EmbodiedGameAgentTools"));
	Section.Label = LOCTEXT("EGAToolsSectionLabel", "Embodied Game Agent");
	Section.AddMenuEntry(
		TEXT("OpenEGAPromptInspector"),
		LOCTEXT("OpenEGAPromptInspectorLabel", "EGA Prompt & Session Inspector"),
		LOCTEXT(
			"OpenEGAPromptInspectorTooltip",
			"Open the live & historical EGA Prompt & Session Inspector tab (session-isolated local mirror)."),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"),
		FUIAction(FExecuteAction::CreateRaw(this, &FEmbodiedGameAgentEditorModule::OpenPromptInspectorTab)));
}

TSharedRef<SDockTab> FEmbodiedGameAgentEditorModule::SpawnPromptInspectorTab(const FSpawnTabArgs& SpawnTabArgs)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.Label(LOCTEXT("PromptInspectorTabTitle", "EGA Prompt & Session Inspector"))
		[
			SNew(SEGA_PromptInspectorTab)
		];
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FEmbodiedGameAgentEditorModule, EmbodiedGameAgentEditor)
