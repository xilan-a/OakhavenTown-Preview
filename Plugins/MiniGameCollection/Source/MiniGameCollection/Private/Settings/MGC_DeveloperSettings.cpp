// Copyright @Cooker Dev

#include "Settings/MGC_DeveloperSettings.h"

UMGC_DeveloperSettings::UMGC_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("MiniGameCollection");
}

void UMGC_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	RefreshActiveConfigCache();
}

#if WITH_EDITOR
FText UMGC_DeveloperSettings::GetSectionText() const
{
	return NSLOCTEXT("MiniGameCollection", "DeveloperSettingsSectionText", "MiniGame Collection");
}

FText UMGC_DeveloperSettings::GetSectionDescription() const
{
	return NSLOCTEXT("MiniGameCollection", "DeveloperSettingsSectionDesc", "Configure global feature toggles, multipliers, and preset overrides for MiniGameCollection.");
}

void UMGC_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshActiveConfigCache();
}
#endif

const UMGC_DeveloperSettings* UMGC_DeveloperSettings::Get()
{
	return GetDefault<UMGC_DeveloperSettings>();
}

const FMGC_FeatureConfig& UMGC_DeveloperSettings::GetActiveConfig()
{
	const UMGC_DeveloperSettings* Settings = Get();
	if (!Settings)
	{
		static const FMGC_FeatureConfig FallbackConfig;
		return FallbackConfig;
	}

	if (!Settings->CachedOverrideAsset && !Settings->bOverrideLoadAttempted && !Settings->OverrideConfigAsset.IsNull())
	{
		Settings->RefreshActiveConfigCache();
	}

	if (IsValid(Settings->CachedOverrideAsset)) return Settings->CachedOverrideAsset->Config;
	return Settings->DefaultConfig;
}

void UMGC_DeveloperSettings::RefreshActiveConfigCache() const
{
	bOverrideLoadAttempted = true;
	if (!OverrideConfigAsset.IsNull())
	{
		CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
	}
	else
	{
		CachedOverrideAsset = nullptr;
	}
}

void UMGC_DeveloperSettings::SetRuntimeOverrideConfigAsset(UMGC_ConfigDataAsset* InAsset) const
{
	if (InAsset)
	{
		CachedOverrideAsset = InAsset;
		bOverrideLoadAttempted = true;
	}
	else
	{
		RefreshActiveConfigCache();
	}
}
