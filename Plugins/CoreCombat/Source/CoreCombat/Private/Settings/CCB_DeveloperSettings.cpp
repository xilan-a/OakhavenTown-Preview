// Copyright @Xilan

#include "Settings/CCB_DeveloperSettings.h"
#include "CoreGlobals.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_CollisionChannels.h"

TMap<int32, UCCB_DeveloperSettings::FScopedRuntimeOverride> UCCB_DeveloperSettings::RuntimeOverridesByScope;

int32 UCCB_DeveloperSettings::GetCurrentOverrideScopeKey()
{
#if WITH_EDITOR
	return UE::GetPlayInEditorID();
#else
	return INDEX_NONE;
#endif
}

UCCB_DeveloperSettings::UCCB_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("CoreCombat");
	DefaultConfig.NetworkAndLagComp.CombatTraceChannel = CCB_Collision::DefaultCombatTrace;
}

void UCCB_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// 禁止在 CDO 初始化期触发同步磁盘加载；延迟至首次运行时查询并带负缓存。
	CachedOverrideAsset = nullptr;
	bOverrideLoadAttempted = false;
}

#if WITH_EDITOR
void UCCB_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	bOverrideLoadAttempted = false;
	RefreshCachedConfig();
}
#endif

void UCCB_DeveloperSettings::RefreshCachedConfig() const
{
	UCCB_DeveloperSettings* MutableSelf = const_cast<UCCB_DeveloperSettings*>(this);
	MutableSelf->bOverrideLoadAttempted = true;
	if (!OverrideConfigAsset.IsNull())
	{
		MutableSelf->CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
	}
	else
	{
		MutableSelf->CachedOverrideAsset = nullptr;
	}
}

const FCCB_FeatureConfig& UCCB_DeveloperSettings::GetActiveConfig()
{
	const int32 ScopeKey = GetCurrentOverrideScopeKey();
	auto TryResolveScope = [](int32 Key) -> const FCCB_FeatureConfig*
	{
		if (const FScopedRuntimeOverride* Found = RuntimeOverridesByScope.Find(Key))
		{
			if (Found->StructOverride.IsSet()) return &Found->StructOverride.GetValue();
			if (Found->AssetOverride.IsValid()) return &Found->AssetOverride->Config;
		}
		return nullptr;
	};

	if (const FCCB_FeatureConfig* Scoped = TryResolveScope(ScopeKey)) return *Scoped;
	if (ScopeKey != INDEX_NONE)
	{
		if (const FCCB_FeatureConfig* Global = TryResolveScope(INDEX_NONE)) return *Global;
	}

	if (const UCCB_DeveloperSettings* Settings = Get())
	{
		if (Settings->CachedOverrideAsset) return Settings->CachedOverrideAsset->Config;
		if (!Settings->bOverrideLoadAttempted && !Settings->OverrideConfigAsset.IsNull())
		{
			Settings->bOverrideLoadAttempted = true;
			if (const UCCB_ConfigDataAsset* Loaded = Settings->OverrideConfigAsset.LoadSynchronous())
			{
				const_cast<UCCB_DeveloperSettings*>(Settings)->CachedOverrideAsset = Loaded;
				return Loaded->Config;
			}
		}
		return Settings->DefaultConfig;
	}

	static const FCCB_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

const FCCB_FeatureConfig& UCCB_DeveloperSettings::GetActiveConfigForWorld(const UObject* WorldContextObject)
{
	if (const UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(WorldContextObject))
	{
		if (const FCCB_FeatureConfig* WorldOverride = RulesetSub->GetWorldFeatureConfigOverride())
		{
			return *WorldOverride;
		}
	}
	return GetActiveConfig();
}

void UCCB_DeveloperSettings::SetRuntimeConfigOverride(const UCCB_ConfigDataAsset* InPresetAsset)
{
	const int32 ScopeKey = GetCurrentOverrideScopeKey();
	if (!InPresetAsset)
	{
		RuntimeOverridesByScope.Remove(ScopeKey);
		return;
	}

	FScopedRuntimeOverride& Entry = RuntimeOverridesByScope.FindOrAdd(ScopeKey);
	Entry.StructOverride.Reset();
	Entry.AssetOverride.Reset(InPresetAsset);
}

void UCCB_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FCCB_FeatureConfig& InConfig)
{
	const int32 ScopeKey = GetCurrentOverrideScopeKey();
	FScopedRuntimeOverride& Entry = RuntimeOverridesByScope.FindOrAdd(ScopeKey);
	Entry.AssetOverride.Reset();
	Entry.StructOverride = InConfig;
}

void UCCB_DeveloperSettings::ClearRuntimeConfigOverride()
{
	RuntimeOverridesByScope.Remove(GetCurrentOverrideScopeKey());
}

void UCCB_DeveloperSettings::ClearAllRuntimeConfigOverrides()
{
	RuntimeOverridesByScope.Empty();
}
