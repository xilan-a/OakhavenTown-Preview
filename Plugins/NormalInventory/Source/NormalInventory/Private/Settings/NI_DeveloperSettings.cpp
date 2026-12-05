// Copyright @Xilan

#include "Settings/NI_DeveloperSettings.h"

UNI_DeveloperSettings::UNI_DeveloperSettings()
{
	OverrideConfigAsset = TSoftObjectPtr<UNI_ConfigDataAsset>(
		FSoftObjectPath(TEXT("/NormalInventory/Settings/DA_NI_DefaultConfig.DA_NI_DefaultConfig")));
}

void UNI_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	CachedOverrideAsset = nullptr;
	CachedOverrideAssetPath.Reset();
	bOverrideLoadAttempted = false;
}

#if WITH_EDITOR
void UNI_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	bOverrideLoadAttempted = false;
	CachedOverrideAssetPath.Reset();
	RefreshCachedOverrideAsset();
}
#endif

const UNI_DeveloperSettings* UNI_DeveloperSettings::Get()
{
	return GetDefault<UNI_DeveloperSettings>();
}

UNI_DeveloperSettings* UNI_DeveloperSettings::GetMutable()
{
	return GetMutableDefault<UNI_DeveloperSettings>();
}

const FNI_FeatureConfig& UNI_DeveloperSettings::GetActiveConfig()
{
	if (const UNI_DeveloperSettings* Settings = Get()) return Settings->ResolveActiveConfig();

	static const FNI_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

const FNI_FeatureConfig& UNI_DeveloperSettings::ResolveActiveConfig() const
{
	if (bHasRuntimeStructOverride) return RuntimeOverrideConfig;
	if (IsValid(RuntimeOverrideAsset)) return RuntimeOverrideAsset->Config;

	if (!OverrideConfigAsset.IsNull())
	{
		const FSoftObjectPath& CurrentPath = OverrideConfigAsset.ToSoftObjectPath();
		if (!bOverrideLoadAttempted || CurrentPath != CachedOverrideAssetPath)
		{
			RefreshCachedOverrideAsset();
		}
		if (IsValid(CachedOverrideAsset)) return CachedOverrideAsset->Config;
	}

	return DefaultConfig;
}

void UNI_DeveloperSettings::SetRuntimeConfigOverride(const UNI_ConfigDataAsset* InOverrideAsset)
{
	RuntimeOverrideAsset = InOverrideAsset;
	bHasRuntimeStructOverride = false;
}

void UNI_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FNI_FeatureConfig& InOverrideConfig)
{
	RuntimeOverrideConfig = InOverrideConfig;
	bHasRuntimeStructOverride = true;
	RuntimeOverrideAsset = nullptr;
}

void UNI_DeveloperSettings::ClearRuntimeConfigOverride()
{
	RuntimeOverrideAsset = nullptr;
	bHasRuntimeStructOverride = false;
	RuntimeOverrideConfig = FNI_FeatureConfig();
}

bool UNI_DeveloperSettings::HasRuntimeConfigOverride() const
{
	return bHasRuntimeStructOverride || IsValid(RuntimeOverrideAsset);
}

void UNI_DeveloperSettings::RefreshCachedOverrideAsset() const
{
	CachedOverrideAssetPath = OverrideConfigAsset.ToSoftObjectPath();
	bOverrideLoadAttempted = true;

	if (CachedOverrideAssetPath.IsNull())
	{
		CachedOverrideAsset = nullptr;
		return;
	}

	CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
}
