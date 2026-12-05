// Copyright @Cooker Dev

#include "UDSControllerLevelModule.h"
#include "Utils/UDSC_LevelFontUtils.h"

DEFINE_LOG_CATEGORY(LogUDSControllerLevel);

#define LOCTEXT_NAMESPACE "FUDSControllerLevelModule"

void FUDSControllerLevelModule::StartupModule()
{
}

void FUDSControllerLevelModule::ShutdownModule()
{
	FUDSC_LevelFontUtils::ShutdownFontCaches();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUDSControllerLevelModule, UDSControllerLevel)
