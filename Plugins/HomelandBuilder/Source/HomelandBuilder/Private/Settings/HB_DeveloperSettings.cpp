// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/HB_DeveloperSettings.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "HomelandBuilderLog.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"

namespace
{
	bool IsInstanceScopedSettingsContext(const UObject* WorldContextObject)
	{
		if (!WorldContextObject) return false;
		return Cast<UGameInstance>(WorldContextObject) != nullptr
			|| Cast<UGameInstanceSubsystem>(WorldContextObject) != nullptr
			|| Cast<ULocalPlayer>(WorldContextObject) != nullptr
			|| Cast<ULocalPlayerSubsystem>(WorldContextObject) != nullptr;
	}
}

TWeakObjectPtr<const UHB_ConfigDataAsset> UHB_DeveloperSettings::RuntimeOverrideAsset = nullptr;
TOptional<FHB_FeatureConfig> UHB_DeveloperSettings::RuntimeOverrideStruct;

UHB_DeveloperSettings::UHB_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("HomelandBuilder");
}

void UHB_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	RefreshCachedConfig();
}

#if WITH_EDITOR
void UHB_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshCachedConfig();
}
#endif

void UHB_DeveloperSettings::RefreshCachedConfig() const
{
	FailedOverrideAssetPath.Reset();
	if (!OverrideConfigAsset.IsNull())
	{
		const FSoftObjectPath AssetPath = OverrideConfigAsset.ToSoftObjectPath();
		CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
		if (!CachedOverrideAsset && AssetPath.IsValid())
		{
			FailedOverrideAssetPath = AssetPath;
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("[HB_DeveloperSettings] Failed to load OverrideConfigAsset '%s'; latching failure until property changes."),
				*AssetPath.ToString());
		}
	}
	else
	{
		CachedOverrideAsset = nullptr;
	}
}

const FHB_FeatureConfig& UHB_DeveloperSettings::GetActiveConfig(const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (const UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			if (const FHB_FeatureConfig* InstanceOverride = Bridge->GetRuntimeConfigOverride()) return *InstanceOverride;
		}
	}

	if (RuntimeOverrideStruct.IsSet()) return RuntimeOverrideStruct.GetValue();
	if (RuntimeOverrideAsset.IsValid()) return RuntimeOverrideAsset->Config;

	if (const UHB_DeveloperSettings* Settings = Get())
	{
		if (Settings->CachedOverrideAsset) return Settings->CachedOverrideAsset->Config;
		if (!Settings->OverrideConfigAsset.IsNull())
		{
			const FSoftObjectPath AssetPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
			if (AssetPath.IsValid() && AssetPath != Settings->FailedOverrideAssetPath)
			{
				if (const UHB_ConfigDataAsset* Loaded = Settings->OverrideConfigAsset.LoadSynchronous())
				{
					Settings->CachedOverrideAsset = Loaded;
					Settings->FailedOverrideAssetPath.Reset();
					return Loaded->Config;
				}
				Settings->FailedOverrideAssetPath = AssetPath;
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("[HB_DeveloperSettings] Failed to load OverrideConfigAsset '%s'; falling back to DefaultConfig."),
					*AssetPath.ToString());
			}
		}
		return Settings->DefaultConfig;
	}

	static const FHB_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

void UHB_DeveloperSettings::SetRuntimeConfigOverride(const UHB_ConfigDataAsset* InPresetAsset, const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->SetRuntimeConfigOverride(InPresetAsset);
			return;
		}
		if (IsInstanceScopedSettingsContext(WorldContextObject)) return;
	}
	RuntimeOverrideStruct.Reset();
	RuntimeOverrideAsset = InPresetAsset;
}

void UHB_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FHB_FeatureConfig& InConfig, const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->SetRuntimeFeatureConfigOverride(InConfig);
			return;
		}
		if (IsInstanceScopedSettingsContext(WorldContextObject)) return;
	}
	RuntimeOverrideAsset = nullptr;
	RuntimeOverrideStruct = InConfig;
}

void UHB_DeveloperSettings::ClearRuntimeConfigOverride(const UObject* WorldContextObject)
{
	if (WorldContextObject)
	{
		if (UHB_BridgeSubsystem* Bridge = UHB_BridgeSubsystem::Get(WorldContextObject))
		{
			Bridge->ClearRuntimeConfigOverride();
			return;
		}
		if (IsInstanceScopedSettingsContext(WorldContextObject)) return;
	}
	RuntimeOverrideAsset = nullptr;
	RuntimeOverrideStruct.Reset();
}
