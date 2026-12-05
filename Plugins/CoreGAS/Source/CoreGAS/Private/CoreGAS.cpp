// Copyright Cooker. All Rights Reserved.

#include "CoreGAS.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Solvers/CGAS_CharacterAssetLoader.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "GameplayDebugger.h"
#include "Modules/CGAS_GameplayDebuggerCategory.h"
#endif

DEFINE_LOG_CATEGORY(LogCoreGAS);

#define LOCTEXT_NAMESPACE "FCoreGASModule"

void FCoreGASModule::StartupModule()
{
#if WITH_GAMEPLAY_DEBUGGER
	if (IGameplayDebugger::IsAvailable())
	{
		IGameplayDebugger& GameplayDebuggerModule = IGameplayDebugger::Get();
		GameplayDebuggerModule.RegisterCategory("CoreGAS", IGameplayDebugger::FOnGetCategory::CreateStatic(&FCGAS_GameplayDebuggerCategory::MakeInstance), EGameplayDebuggerCategoryState::EnabledInGameAndSimulate, 5);
		GameplayDebuggerModule.NotifyCategoriesChanged();
	}
#endif
}

void FCoreGASModule::ShutdownModule()
{
	UCGAS_CharacterInitializer::ShutdownFeatureInstallersAndDelegates();
	FCGAS_CharacterAssetLoader::ShutdownFallbackStreamableManager();

#if WITH_GAMEPLAY_DEBUGGER
	if (IGameplayDebugger::IsAvailable())
	{
		IGameplayDebugger& GameplayDebuggerModule = IGameplayDebugger::Get();
		GameplayDebuggerModule.UnregisterCategory("CoreGAS");
		GameplayDebuggerModule.NotifyCategoriesChanged();
	}
#endif
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FCoreGASModule, CoreGAS)