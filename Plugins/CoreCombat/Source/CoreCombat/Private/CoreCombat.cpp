#include "CoreCombat.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "UI/CCB_CombatStatusWidget.h"

#define LOCTEXT_NAMESPACE "FCoreCombatModule"

DEFINE_LOG_CATEGORY(LogCoreCombat);

void FCoreCombatModule::StartupModule()
{
}

void FCoreCombatModule::ShutdownModule()
{
	UCCB_DeveloperSettings::ClearAllRuntimeConfigOverrides();
	UCCB_CombatStatusWidget::CleanupCachedResources();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FCoreCombatModule, CoreCombat)
