// Copyright Cooker Project. All Rights Reserved.

#include "Settings/EGA_DeveloperSettings.h"

TWeakObjectPtr<const UEGA_ConfigDataAsset> UEGA_DeveloperSettings::RuntimeOverrideAsset = nullptr;
TOptional<FEGA_FeatureConfig> UEGA_DeveloperSettings::RuntimeOverrideStruct;

UEGA_DeveloperSettings::UEGA_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("EmbodiedGameAgent");
}

void UEGA_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	RefreshCachedConfig();
}

#if WITH_EDITOR
void UEGA_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshCachedConfig();
}
#endif

void UEGA_DeveloperSettings::RefreshCachedConfig() const
{
	if (!OverrideConfigAsset.IsNull())
	{
		CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
	}
	else
	{
		CachedOverrideAsset = nullptr;
	}
}

const FEGA_FeatureConfig& UEGA_DeveloperSettings::GetActiveConfig()
{
	if (RuntimeOverrideStruct.IsSet()) return RuntimeOverrideStruct.GetValue();
	if (const UEGA_ConfigDataAsset* OverrideAsset = RuntimeOverrideAsset.Get()) return OverrideAsset->Config;

	if (const UEGA_DeveloperSettings* Settings = Get())
	{
		if (Settings->CachedOverrideAsset) return Settings->CachedOverrideAsset->Config;
		if (!Settings->OverrideConfigAsset.IsNull())
		{
			if (const UEGA_ConfigDataAsset* AlreadyLoaded = Settings->OverrideConfigAsset.Get()) return AlreadyLoaded->Config;
			if (IsInGameThread())
			{
				if (const UEGA_ConfigDataAsset* Loaded = Settings->OverrideConfigAsset.LoadSynchronous())
				{
					Settings->CachedOverrideAsset = Loaded;
					return Loaded->Config;
				}
			}
		}
		return Settings->DefaultConfig;
	}

	static const FEGA_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

void UEGA_DeveloperSettings::SetRuntimeConfigOverride(const FEGA_FeatureConfig& InConfig)
{
	RuntimeOverrideStruct = InConfig;
}

void UEGA_DeveloperSettings::ClearRuntimeConfigOverride()
{
	RuntimeOverrideStruct.Reset();
}

void UEGA_DeveloperSettings::SetRuntimeAssetOverride(const UEGA_ConfigDataAsset* InPresetAsset)
{
	RuntimeOverrideAsset = InPresetAsset;
}

void UEGA_DeveloperSettings::ClearRuntimeAssetOverride()
{
	RuntimeOverrideAsset.Reset();
}

void UEGA_DeveloperSettings::ClearAllRuntimeOverrides()
{
	RuntimeOverrideStruct.Reset();
	RuntimeOverrideAsset.Reset();
}
