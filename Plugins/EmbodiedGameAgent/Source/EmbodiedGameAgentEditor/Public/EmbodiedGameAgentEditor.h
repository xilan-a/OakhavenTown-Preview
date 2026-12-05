// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FSpawnTabArgs;
class IConsoleObject;
class SDockTab;

class EMBODIEDGAMEAGENTEDITOR_API FEmbodiedGameAgentEditorModule final : public IModuleInterface
{
public:
	static const FName PromptInspectorTabId;

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Opens or focuses the EGA Prompt & Session Inspector nomad tab in the UE Editor. */
	void OpenPromptInspectorTab();

private:
	void RegisterTabSpawners();
	void UnregisterTabSpawners();
	void RegisterMenus();
	TSharedRef<SDockTab> SpawnPromptInspectorTab(const FSpawnTabArgs& SpawnTabArgs);

	IConsoleObject* OpenPromptInspectorConsoleCmd = nullptr;
};
