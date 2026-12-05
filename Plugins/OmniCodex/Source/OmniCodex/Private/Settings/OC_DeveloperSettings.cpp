// Copyright Cooker Project. All Rights Reserved.

#include "Settings/OC_DeveloperSettings.h"

#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "Misc/CoreDelegates.h"
#include "Misc/ScopeLock.h"
#include "OmniCodex.h"
#include "UObject/GarbageCollection.h"

#if WITH_EDITOR
#include "Engine/World.h"
#endif

namespace OCDeveloperSettingsPrivate
{
	FCriticalSection GConfigStateMutex;
	bool bLifecycleHooksRegistered = false;
	FDelegateHandle EnginePreExitHandle;
#if WITH_EDITOR
	FDelegateHandle PIEEndedHandle;
#endif

	void HandleEnginePreExit()
	{
		if (EnginePreExitHandle.IsValid())
		{
			FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
			EnginePreExitHandle.Reset();
		}
#if WITH_EDITOR
		if (PIEEndedHandle.IsValid())
		{
			FWorldDelegates::OnPIEEnded.Remove(PIEEndedHandle);
			PIEEndedHandle.Reset();
		}
#endif
		bLifecycleHooksRegistered = false;
		UOC_DeveloperSettings::ClearRuntimeConfigOverride();
	}

#if WITH_EDITOR
	void HandlePIEEnded(UGameInstance* /*GameInstance*/)
	{
		UOC_DeveloperSettings::ClearRuntimeConfigOverride();
	}
#endif
}

TStrongObjectPtr<const UOC_ConfigDataAsset> UOC_DeveloperSettings::RuntimeOverrideAsset;
TOptional<FOC_FeatureConfig> UOC_DeveloperSettings::RuntimeOverrideStruct;

UOC_DeveloperSettings::UOC_DeveloperSettings()
{
}

void UOC_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();

	// 严禁在 PostInitProperties 早期阶段同步加载 UAsset，改为 GetActiveConfig 惰性解析
	FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
	CachedOverrideAsset = nullptr;
	CachedOverrideAssetPath.Reset();
	bOverrideLoadAttempted = false;
}

#if WITH_EDITOR
void UOC_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	DefaultConfig.Sanitize();
	RefreshCachedConfig();
}
#endif

void UOC_DeveloperSettings::EnsureLifecycleHooksRegistered()
{
	if (!IsInGameThread() || GExitPurge || OCDeveloperSettingsPrivate::bLifecycleHooksRegistered) return;

	OCDeveloperSettingsPrivate::EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&OCDeveloperSettingsPrivate::HandleEnginePreExit);
#if WITH_EDITOR
	OCDeveloperSettingsPrivate::PIEEndedHandle = FWorldDelegates::OnPIEEnded.AddStatic(&OCDeveloperSettingsPrivate::HandlePIEEnded);
#endif
	OCDeveloperSettingsPrivate::bLifecycleHooksRegistered = true;
}

void UOC_DeveloperSettings::RefreshCachedConfig() const
{
	UOC_DeveloperSettings* MutableSelf = const_cast<UOC_DeveloperSettings*>(this);

	FSoftObjectPath TargetPath;
	{
		FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
		TargetPath = OverrideConfigAsset.ToSoftObjectPath();
		if (TargetPath.IsNull() || !IsInGameThread() || GIsInitialLoad || IsGarbageCollecting() || GExitPurge)
		{
			MutableSelf->CachedOverrideAsset = nullptr;
			MutableSelf->CachedOverrideAssetPath.Reset();
			MutableSelf->bOverrideLoadAttempted = false;
			return;
		}
	}

	// 释放锁后再同步加载，避免加载链路递归访问配置引起死锁
	const UOC_ConfigDataAsset* LoadedAsset = Cast<UOC_ConfigDataAsset>(TargetPath.TryLoad());
	if (!LoadedAsset)
	{
		UE_LOG(LogOmniCodex, Warning, TEXT("UOC_DeveloperSettings: Failed to load OverrideConfigAsset '%s'. Falling back to DefaultConfig."), *TargetPath.ToString());
	}

	FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
	if (OverrideConfigAsset.ToSoftObjectPath() == TargetPath)
	{
		MutableSelf->CachedOverrideAsset = LoadedAsset;
		MutableSelf->CachedOverrideAssetPath = TargetPath;
		MutableSelf->bOverrideLoadAttempted = true;
	}
}

FOC_FeatureConfig UOC_DeveloperSettings::GetActiveConfig()
{
	FOC_FeatureConfig Result;
	bool bNeedLazyLoad = false;
	const UOC_DeveloperSettings* Settings = Get();

	{
		FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);

		if (RuntimeOverrideStruct.IsSet())
		{
			Result = RuntimeOverrideStruct.GetValue();
			Result.Sanitize();
			return Result;
		}

		if (IsValid(RuntimeOverrideAsset.Get()))
		{
			Result = RuntimeOverrideAsset->Config;
			Result.Sanitize();
			return Result;
		}

		if (!Settings)
		{
			Result.Sanitize();
			return Result;
		}

		const FSoftObjectPath CurrentPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
		if (CurrentPath.IsNull())
		{
			if (IsInGameThread() && (Settings->CachedOverrideAsset != nullptr || Settings->bOverrideLoadAttempted))
			{
				UOC_DeveloperSettings* MutableSettings = const_cast<UOC_DeveloperSettings*>(Settings);
				MutableSettings->CachedOverrideAsset = nullptr;
				MutableSettings->CachedOverrideAssetPath.Reset();
				MutableSettings->bOverrideLoadAttempted = false;
			}
			Result = Settings->DefaultConfig;
			Result.Sanitize();
			return Result;
		}

		const UOC_ConfigDataAsset* CachedAsset = Settings->CachedOverrideAsset.Get();
		if (IsValid(CachedAsset) && Settings->CachedOverrideAssetPath == CurrentPath)
		{
			Result = CachedAsset->Config;
			Result.Sanitize();
			return Result;
		}

		const bool bPathChanged = Settings->CachedOverrideAssetPath != CurrentPath;
		const bool bCanLoadNow = IsInGameThread() && !GIsInitialLoad && !IsGarbageCollecting() && !GExitPurge;
		if (bCanLoadNow && (bPathChanged || !Settings->bOverrideLoadAttempted))
		{
			bNeedLazyLoad = true;
		}
		else
		{
			Result = Settings->DefaultConfig;
			Result.Sanitize();
			return Result;
		}
	}

	if (bNeedLazyLoad && Settings)
	{
		Settings->RefreshCachedConfig();

		FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
		if (RuntimeOverrideStruct.IsSet())
		{
			Result = RuntimeOverrideStruct.GetValue();
			Result.Sanitize();
			return Result;
		}
		if (IsValid(RuntimeOverrideAsset.Get()))
		{
			Result = RuntimeOverrideAsset->Config;
			Result.Sanitize();
			return Result;
		}

		const FSoftObjectPath CurrentPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
		const UOC_ConfigDataAsset* CachedAsset = Settings->CachedOverrideAsset.Get();
		if (IsValid(CachedAsset) && Settings->CachedOverrideAssetPath == CurrentPath)
		{
			Result = CachedAsset->Config;
			Result.Sanitize();
			return Result;
		}

		Result = Settings->DefaultConfig;
		Result.Sanitize();
		return Result;
	}

	Result.Sanitize();
	return Result;
}

void UOC_DeveloperSettings::SetRuntimeConfigOverride(const UOC_ConfigDataAsset* InPresetAsset)
{
	EnsureLifecycleHooksRegistered();

	FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
	RuntimeOverrideStruct.Reset();
	if (IsValid(InPresetAsset))
	{
		RuntimeOverrideAsset.Reset(InPresetAsset);
	}
	else
	{
		RuntimeOverrideAsset.Reset();
	}
}

void UOC_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FOC_FeatureConfig& InConfig)
{
	EnsureLifecycleHooksRegistered();

	FOC_FeatureConfig SanitizedConfig = InConfig;
	SanitizedConfig.Sanitize();

	FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
	RuntimeOverrideAsset.Reset();
	RuntimeOverrideStruct = MoveTemp(SanitizedConfig);
}

void UOC_DeveloperSettings::ClearRuntimeConfigOverride()
{
	FScopeLock Lock(&OCDeveloperSettingsPrivate::GConfigStateMutex);
	RuntimeOverrideAsset.Reset();
	RuntimeOverrideStruct.Reset();
}
