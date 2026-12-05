// Copyright Cooker. All Rights Reserved.

#include "Settings/CGAS_DeveloperSettings.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#if WITH_EDITOR
#include "Editor.h"
#endif

TWeakObjectPtr<const UCGAS_ConfigDataAsset> UCGAS_DeveloperSettings::RuntimeOverrideAsset = nullptr;
TOptional<FCGAS_FeatureConfig> UCGAS_DeveloperSettings::RuntimeOverrideStruct;

#if WITH_EDITOR
namespace CGAS_DeveloperSettings_Internal
{
	static FDelegateHandle GEndPIEDelegateHandle;

	static void EnsureEndPIEHookRegistered()
	{
		if (GEndPIEDelegateHandle.IsValid()) return;
		GEndPIEDelegateHandle = FEditorDelegates::EndPIE.AddLambda([](const bool)
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		});
	}

	static void UnregisterEndPIEHook()
	{
		if (!GEndPIEDelegateHandle.IsValid()) return;
		FEditorDelegates::EndPIE.Remove(GEndPIEDelegateHandle);
		GEndPIEDelegateHandle.Reset();
	}
}
#endif

UCGAS_DeveloperSettings::UCGAS_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("CoreGAS");
}

void UCGAS_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// 严禁在 CDO 构造期同步加载 OverrideConfigAsset；仅同步兼容软引用字段
	SyncRegistryCompatibilityFields();
}

#if WITH_EDITOR
void UCGAS_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName MemberPropertyName = PropertyChangedEvent.GetMemberPropertyName();
	const FName PropertyName = PropertyChangedEvent.GetPropertyName();

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UCGAS_DeveloperSettings, DefaultConfig))
	{
		if (PropertyName == GET_MEMBER_NAME_CHECKED(FCGAS_FeatureConfig, DefaultSimStatRegistry))
		{
			DefaultSimStatRegistry = DefaultConfig.DefaultSimStatRegistry;
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(FCGAS_FeatureConfig, DefaultSimTagRegistry))
		{
			DefaultSimTagRegistry = DefaultConfig.DefaultSimTagRegistry;
		}
	}
	else if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UCGAS_DeveloperSettings, DefaultSimStatRegistry))
	{
		DefaultConfig.DefaultSimStatRegistry = DefaultSimStatRegistry;
	}
	else if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UCGAS_DeveloperSettings, DefaultSimTagRegistry))
	{
		DefaultConfig.DefaultSimTagRegistry = DefaultSimTagRegistry;
	}

	RefreshCachedConfig();
}
#endif

void UCGAS_DeveloperSettings::SyncRegistryCompatibilityFields() const
{
	UCGAS_DeveloperSettings* MutableSelf = const_cast<UCGAS_DeveloperSettings*>(this);
	if (MutableSelf->DefaultConfig.DefaultSimStatRegistry.IsNull() && !MutableSelf->DefaultSimStatRegistry.IsNull())
	{
		MutableSelf->DefaultConfig.DefaultSimStatRegistry = MutableSelf->DefaultSimStatRegistry;
	}
	else if (!MutableSelf->DefaultConfig.DefaultSimStatRegistry.IsNull() && MutableSelf->DefaultSimStatRegistry.IsNull())
	{
		MutableSelf->DefaultSimStatRegistry = MutableSelf->DefaultConfig.DefaultSimStatRegistry;
	}

	if (MutableSelf->DefaultConfig.DefaultSimTagRegistry.IsNull() && !MutableSelf->DefaultSimTagRegistry.IsNull())
	{
		MutableSelf->DefaultConfig.DefaultSimTagRegistry = MutableSelf->DefaultSimTagRegistry;
	}
	else if (!MutableSelf->DefaultConfig.DefaultSimTagRegistry.IsNull() && MutableSelf->DefaultSimTagRegistry.IsNull())
	{
		MutableSelf->DefaultSimTagRegistry = MutableSelf->DefaultConfig.DefaultSimTagRegistry;
	}
}

void UCGAS_DeveloperSettings::RefreshCachedConfig() const
{
	SyncRegistryCompatibilityFields();

	UCGAS_DeveloperSettings* MutableSelf = const_cast<UCGAS_DeveloperSettings*>(this);
	if (!OverrideConfigAsset.IsNull())
	{
		const FSoftObjectPath TargetPath = OverrideConfigAsset.ToSoftObjectPath();
		MutableSelf->CachedOverrideAssetPath = TargetPath;
		MutableSelf->bOverrideAssetLoadAttempted = true;
		MutableSelf->CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
	}
	else
	{
		MutableSelf->CachedOverrideAsset = nullptr;
		MutableSelf->CachedOverrideAssetPath.Reset();
		MutableSelf->bOverrideAssetLoadAttempted = false;
	}
}

const FCGAS_FeatureConfig& UCGAS_DeveloperSettings::GetActiveConfig()
{
	if (RuntimeOverrideStruct.IsSet()) return RuntimeOverrideStruct.GetValue();
	if (RuntimeOverrideAsset.IsValid()) return RuntimeOverrideAsset->Config;

	if (const UCGAS_DeveloperSettings* Settings = Get())
	{
		if (!Settings->OverrideConfigAsset.IsNull())
		{
			const FSoftObjectPath TargetPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
			if (Settings->CachedOverrideAsset && Settings->CachedOverrideAssetPath == TargetPath) return Settings->CachedOverrideAsset->Config;
			if (Settings->bOverrideAssetLoadAttempted && Settings->CachedOverrideAssetPath == TargetPath) return Settings->DefaultConfig;

			UCGAS_DeveloperSettings* MutableSettings = const_cast<UCGAS_DeveloperSettings*>(Settings);
			MutableSettings->CachedOverrideAssetPath = TargetPath;
			MutableSettings->bOverrideAssetLoadAttempted = true;
			if (const UCGAS_ConfigDataAsset* Loaded = Settings->OverrideConfigAsset.LoadSynchronous())
			{
				MutableSettings->CachedOverrideAsset = Loaded;
				return Loaded->Config;
			}
			MutableSettings->CachedOverrideAsset = nullptr;
		}
		return Settings->DefaultConfig;
	}

	static const FCGAS_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

void UCGAS_DeveloperSettings::SetRuntimeConfigOverride(const UCGAS_ConfigDataAsset* InPresetAsset)
{
	if (!InPresetAsset)
	{
		ClearRuntimeConfigOverride();
		return;
	}

#if WITH_EDITOR
	CGAS_DeveloperSettings_Internal::EnsureEndPIEHookRegistered();
#endif

	// 直接拷贝 Config 到强持有结构体，避免 GetTransientPackage() 下瞬态预设资产被 GC 回收导致覆盖静默失效
	RuntimeOverrideAsset = InPresetAsset;
	RuntimeOverrideStruct = InPresetAsset->Config;
}

void UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FCGAS_FeatureConfig& InConfig)
{
#if WITH_EDITOR
	CGAS_DeveloperSettings_Internal::EnsureEndPIEHookRegistered();
#endif

	RuntimeOverrideAsset = nullptr;
	RuntimeOverrideStruct = InConfig;
}

void UCGAS_DeveloperSettings::ClearRuntimeConfigOverride()
{
	RuntimeOverrideAsset = nullptr;
	RuntimeOverrideStruct.Reset();
}

void UCGAS_DeveloperSettings::ShutdownRuntimeOverridesAndDelegates()
{
#if WITH_EDITOR
	CGAS_DeveloperSettings_Internal::UnregisterEndPIEHook();
#endif
	ClearRuntimeConfigOverride();
}

USGAS_StatRegistry* UCGAS_DeveloperSettings::LoadDefaultSimStatRegistry() const
{
	const FCGAS_FeatureConfig& Active = GetActiveConfig();
	if (!Active.DefaultSimStatRegistry.IsNull()) return Active.DefaultSimStatRegistry.LoadSynchronous();
	return DefaultSimStatRegistry.LoadSynchronous();
}

USGAS_TagRegistry* UCGAS_DeveloperSettings::LoadDefaultSimTagRegistry() const
{
	const FCGAS_FeatureConfig& Active = GetActiveConfig();
	if (!Active.DefaultSimTagRegistry.IsNull()) return Active.DefaultSimTagRegistry.LoadSynchronous();
	return DefaultSimTagRegistry.LoadSynchronous();
}
