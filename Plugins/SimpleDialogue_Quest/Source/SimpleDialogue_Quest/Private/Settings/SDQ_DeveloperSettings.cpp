// Copyright @Xilan

#include "Settings/SDQ_DeveloperSettings.h"
#include "CoreGlobals.h"
#include "Misc/CoreDelegates.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#endif

namespace
{
	struct FSDQ_RuntimeConfigOverrideEntry
	{
		TStrongObjectPtr<const USDQ_ConfigDataAsset> Asset;
		TOptional<FSDQ_FeatureConfig> StructConfig;
	};

	TMap<int32, FSDQ_RuntimeConfigOverrideEntry>& GetRuntimeConfigOverrideMap()
	{
		static TMap<int32, FSDQ_RuntimeConfigOverrideEntry> OverridesByPIEInstance;
		return OverridesByPIEInstance;
	}

	int32 GetCurrentRuntimeOverrideContextKey()
	{
#if WITH_EDITOR
		return UE::GetPlayInEditorID();
#else
		return INDEX_NONE;
#endif
	}

	bool bGRuntimeOverrideHooksBound = false;
	FDelegateHandle GPreExitDelegateHandle;
#if WITH_EDITOR
	FDelegateHandle GEndPIEDelegateHandle;
	FDelegateHandle GWorldPIEEndedDelegateHandle;

	void HandleWorldPIEEnded(UGameInstance* GameInstance)
	{
		if (!GameInstance) return;
		if (const FWorldContext* WorldContext = GameInstance->GetWorldContext())
		{
			GetRuntimeConfigOverrideMap().Remove(WorldContext->PIEInstance);
		}
	}

	void HandleEndPIE(bool bIsSimulating)
	{
		(void)bIsSimulating;
		TMap<int32, FSDQ_RuntimeConfigOverrideEntry>& OverrideMap = GetRuntimeConfigOverrideMap();
		for (auto It = OverrideMap.CreateIterator(); It; ++It)
		{
			if (It.Key() != INDEX_NONE)
			{
				It.RemoveCurrent();
			}
		}
	}
#endif

	void EnsureRuntimeOverrideCleanupHooksBound()
	{
		if (bGRuntimeOverrideHooksBound) return;
		bGRuntimeOverrideHooksBound = true;

		GPreExitDelegateHandle = FCoreDelegates::OnPreExit.AddStatic(&USDQ_DeveloperSettings::ShutdownRuntimeOverrides);
#if WITH_EDITOR
		GEndPIEDelegateHandle = FEditorDelegates::EndPIE.AddStatic(&HandleEndPIE);
		GWorldPIEEndedDelegateHandle = FWorldDelegates::OnPIEEnded.AddStatic(&HandleWorldPIEEnded);
#endif
	}
}

USDQ_DeveloperSettings::USDQ_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("SimpleDialogue_Quest");
}

void USDQ_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	RefreshCachedConfig();
}

#if WITH_EDITOR
void USDQ_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshCachedConfig();
}
#endif

void USDQ_DeveloperSettings::RefreshCachedConfig() const
{
	USDQ_DeveloperSettings* MutableSelf = const_cast<USDQ_DeveloperSettings*>(this);
	if (!OverrideConfigAsset.IsNull())
	{
		MutableSelf->CachedOverrideAsset = OverrideConfigAsset.LoadSynchronous();
	}
	else
	{
		MutableSelf->CachedOverrideAsset = nullptr;
	}
}

const FSDQ_FeatureConfig& USDQ_DeveloperSettings::GetActiveConfig()
{
	const int32 ContextKey = GetCurrentRuntimeOverrideContextKey();
	if (const FSDQ_RuntimeConfigOverrideEntry* Entry = GetRuntimeConfigOverrideMap().Find(ContextKey))
	{
		if (Entry->StructConfig.IsSet()) return Entry->StructConfig.GetValue();
		if (Entry->Asset.IsValid() && IsValid(Entry->Asset.Get())) return Entry->Asset->Config;
	}

	if (const USDQ_DeveloperSettings* Settings = Get())
	{
		if (Settings->CachedOverrideAsset) return Settings->CachedOverrideAsset->Config;
		if (!Settings->OverrideConfigAsset.IsNull())
		{
			if (const USDQ_ConfigDataAsset* Loaded = Settings->OverrideConfigAsset.LoadSynchronous())
			{
				const_cast<USDQ_DeveloperSettings*>(Settings)->CachedOverrideAsset = Loaded;
				return Loaded->Config;
			}
		}
		return Settings->DefaultConfig;
	}

	static const FSDQ_FeatureConfig FallbackConfig;
	return FallbackConfig;
}

void USDQ_DeveloperSettings::SetRuntimeConfigOverride(const USDQ_ConfigDataAsset* InPresetAsset)
{
	EnsureRuntimeOverrideCleanupHooksBound();

	const int32 ContextKey = GetCurrentRuntimeOverrideContextKey();
	if (!IsValid(InPresetAsset))
	{
		GetRuntimeConfigOverrideMap().Remove(ContextKey);
		return;
	}

	FSDQ_RuntimeConfigOverrideEntry& Entry = GetRuntimeConfigOverrideMap().FindOrAdd(ContextKey);
	Entry.StructConfig.Reset();
	Entry.Asset.Reset(InPresetAsset);
}

void USDQ_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FSDQ_FeatureConfig& InConfig)
{
	EnsureRuntimeOverrideCleanupHooksBound();

	const int32 ContextKey = GetCurrentRuntimeOverrideContextKey();
	FSDQ_RuntimeConfigOverrideEntry& Entry = GetRuntimeConfigOverrideMap().FindOrAdd(ContextKey);
	Entry.Asset.Reset();
	Entry.StructConfig = InConfig;
}

void USDQ_DeveloperSettings::ClearRuntimeConfigOverride()
{
	const int32 ContextKey = GetCurrentRuntimeOverrideContextKey();
	GetRuntimeConfigOverrideMap().Remove(ContextKey);
}

void USDQ_DeveloperSettings::ClearAllRuntimeConfigOverrides()
{
	GetRuntimeConfigOverrideMap().Empty();
}

void USDQ_DeveloperSettings::ShutdownRuntimeOverrides()
{
	GetRuntimeConfigOverrideMap().Empty();

	if (!bGRuntimeOverrideHooksBound) return;
	bGRuntimeOverrideHooksBound = false;

	if (GPreExitDelegateHandle.IsValid())
	{
		FCoreDelegates::OnPreExit.Remove(GPreExitDelegateHandle);
		GPreExitDelegateHandle.Reset();
	}
#if WITH_EDITOR
	if (GEndPIEDelegateHandle.IsValid())
	{
		FEditorDelegates::EndPIE.Remove(GEndPIEDelegateHandle);
		GEndPIEDelegateHandle.Reset();
	}
	if (GWorldPIEEndedDelegateHandle.IsValid())
	{
		FWorldDelegates::OnPIEEnded.Remove(GWorldPIEEndedDelegateHandle);
		GWorldPIEEndedDelegateHandle.Reset();
	}
#endif
}

bool USDQ_DeveloperSettings::HasRuntimeConfigOverride()
{
	const int32 ContextKey = GetCurrentRuntimeOverrideContextKey();
	const FSDQ_RuntimeConfigOverrideEntry* Entry = GetRuntimeConfigOverrideMap().Find(ContextKey);
	if (!Entry) return false;
	return Entry->StructConfig.IsSet() || (Entry->Asset.IsValid() && IsValid(Entry->Asset.Get()));
}
