// Copyright @Cooker Dev

#include "Settings/UDSC_DeveloperSettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

TStrongObjectPtr<const UUDSC_ConfigDataAsset> UUDSC_DeveloperSettings::RuntimeOverrideAsset;
TOptional<FUDSC_FeatureConfig> UUDSC_DeveloperSettings::RuntimeOverrideStruct;
TMap<TWeakObjectPtr<const UWorld>, UUDSC_DeveloperSettings::FWorldRuntimeOverride> UUDSC_DeveloperSettings::WorldRuntimeOverrides;

UUDSC_DeveloperSettings::UUDSC_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("UDSController");
}

void UUDSC_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// Never synchronously load OverrideConfigAsset during CDO/PostInitProperties; lazy-load on first GetActiveConfig().
	DefaultConfig.ValidateAndClamp();
	CachedOverrideAsset = nullptr;
	CachedOverrideAssetPath.Reset();
	bHasAttemptedOverrideLoad = false;
}

#if WITH_EDITOR
void UUDSC_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	DefaultConfig.ValidateAndClamp();
	RefreshCachedConfig();
}
#endif

const UWorld* UUDSC_DeveloperSettings::ResolveWorldFromContext(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	if (const UWorld* DirectWorld = Cast<UWorld>(WorldContextObject)) return DirectWorld;
	if (GEngine)
	{
		if (UWorld* Resolved = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)) return Resolved;
	}
	return WorldContextObject->GetWorld();
}

void UUDSC_DeveloperSettings::PruneStaleWorldOverrides()
{
	for (auto It = WorldRuntimeOverrides.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
}

const FUDSC_FeatureConfig& UUDSC_DeveloperSettings::GetActiveConfig()
{
	if (RuntimeOverrideStruct.IsSet()) return RuntimeOverrideStruct.GetValue();
	if (RuntimeOverrideAsset.IsValid()) return RuntimeOverrideAsset->Config;

	const UUDSC_DeveloperSettings* Settings = Get();
	if (!Settings)
	{
		static const FUDSC_FeatureConfig FallbackConfig;
		return FallbackConfig;
	}

	const FSoftObjectPath DesiredPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
	if (!Settings->bHasAttemptedOverrideLoad || Settings->CachedOverrideAssetPath != DesiredPath)
	{
		Settings->RefreshCachedConfig();
	}
	if (IsValid(Settings->CachedOverrideAsset)) return Settings->CachedOverrideAsset->Config;

	return Settings->DefaultConfig;
}

const FUDSC_FeatureConfig& UUDSC_DeveloperSettings::GetActiveConfigForWorld(const UObject* WorldContextObject)
{
	if (const UWorld* World = ResolveWorldFromContext(WorldContextObject))
	{
		if (const FWorldRuntimeOverride* Found = WorldRuntimeOverrides.Find(World))
		{
			if (Found->StructOverride.IsSet()) return Found->StructOverride.GetValue();
			if (Found->AssetOverride.IsValid()) return Found->AssetOverride->Config;
		}
	}
	return GetActiveConfig();
}

void UUDSC_DeveloperSettings::SetRuntimeConfigOverride(const UUDSC_ConfigDataAsset* InPresetAsset)
{
	RuntimeOverrideStruct.Reset();
	if (IsValid(InPresetAsset)) RuntimeOverrideAsset.Reset(InPresetAsset);
	else RuntimeOverrideAsset.Reset();
}

void UUDSC_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FUDSC_FeatureConfig& InConfig)
{
	RuntimeOverrideAsset.Reset();
	FUDSC_FeatureConfig Validated = InConfig;
	Validated.ValidateAndClamp();
	RuntimeOverrideStruct = MoveTemp(Validated);
}

void UUDSC_DeveloperSettings::ClearRuntimeConfigOverride()
{
	RuntimeOverrideAsset.Reset();
	RuntimeOverrideStruct.Reset();
}

void UUDSC_DeveloperSettings::SetWorldRuntimeConfigOverride(const UObject* WorldContextObject, const UUDSC_ConfigDataAsset* InPresetAsset)
{
	PruneStaleWorldOverrides();
	const UWorld* World = ResolveWorldFromContext(WorldContextObject);
	if (!World) return;

	if (!IsValid(InPresetAsset))
	{
		WorldRuntimeOverrides.Remove(World);
		return;
	}

	FWorldRuntimeOverride& Entry = WorldRuntimeOverrides.FindOrAdd(World);
	Entry.StructOverride.Reset();
	Entry.AssetOverride.Reset(InPresetAsset);
}

void UUDSC_DeveloperSettings::SetWorldRuntimeFeatureConfigOverride(const UObject* WorldContextObject, const FUDSC_FeatureConfig& InConfig)
{
	PruneStaleWorldOverrides();
	const UWorld* World = ResolveWorldFromContext(WorldContextObject);
	if (!World) return;

	FUDSC_FeatureConfig Validated = InConfig;
	Validated.ValidateAndClamp();
	FWorldRuntimeOverride& Entry = WorldRuntimeOverrides.FindOrAdd(World);
	Entry.AssetOverride.Reset();
	Entry.StructOverride = MoveTemp(Validated);
}

void UUDSC_DeveloperSettings::ClearWorldRuntimeConfigOverride(const UObject* WorldContextObject)
{
	PruneStaleWorldOverrides();
	const UWorld* World = ResolveWorldFromContext(WorldContextObject);
	if (!World) return;
	WorldRuntimeOverrides.Remove(World);
}

void UUDSC_DeveloperSettings::ShutdownRuntimeOverrides()
{
	RuntimeOverrideAsset.Reset();
	RuntimeOverrideStruct.Reset();
	WorldRuntimeOverrides.Empty();
}

void UUDSC_DeveloperSettings::RefreshCachedConfig() const
{
	CachedOverrideAssetPath = OverrideConfigAsset.ToSoftObjectPath();
	bHasAttemptedOverrideLoad = true;
	if (CachedOverrideAssetPath.IsNull())
	{
		CachedOverrideAsset = nullptr;
		return;
	}
	CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
}
