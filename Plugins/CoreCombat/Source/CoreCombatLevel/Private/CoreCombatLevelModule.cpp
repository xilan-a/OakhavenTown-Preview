// Copyright Cooker Game. All Rights Reserved.

#include "CoreCombatLevelModule.h"
#include "Utils/CCB_ProvingGroundsCatalog.h"

#define LOCTEXT_NAMESPACE "FCoreCombatLevelModule"

void FCoreCombatLevelModule::StartupModule()
{
}

void FCoreCombatLevelModule::ShutdownModule()
{
	FCCB_ProvingGroundsCatalog::Shutdown();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FCoreCombatLevelModule, CoreCombatLevel)
