#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCoreCombat, Log, All);

/**
 * Compile-time gate for the verbose per-shot fire/clock-sync diagnostics.
 * Define CCB_ENABLE_FIRE_LOG=0 (or build Shipping) to strip both the log calls
 * and their argument formatting from the hot fire path entirely.
 */
#ifndef CCB_ENABLE_FIRE_LOG
	#define CCB_ENABLE_FIRE_LOG 1
#endif

#if CCB_ENABLE_FIRE_LOG && !UE_BUILD_SHIPPING
	#define CCB_FIRE_LOG(Category, Format, ...) UE_LOG(Category, Verbose, Format, ##__VA_ARGS__)
#else
	#define CCB_FIRE_LOG(Category, Format, ...)
#endif

class FCoreCombatModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
