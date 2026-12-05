// Copyright Cooker Team. All Rights Reserved.

#include "Settings/MNA_DeveloperSettings.h"
#include "MultiNetArch.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#if WITH_EDITOR
#include "Editor.h"
#endif

TWeakObjectPtr<const UMNA_ConfigDataAsset> UMNA_DeveloperSettings::RuntimeOverrideAsset = nullptr;
TOptional<FMNA_FeatureConfig> UMNA_DeveloperSettings::RuntimeOverrideStruct;

UMNA_DeveloperSettings::UMNA_DeveloperSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("MultiNetArch");
}

void UMNA_DeveloperSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// Avoid synchronous LoadSynchronous() during PostInitProperties/CDO initialization;
	// lazily load on first GetActiveConfig() access with attempted-path caching.
	CachedOverrideConfigAsset = nullptr;
	LastAttemptedOverrideAssetPath.Reset();
	bHasAttemptedOverrideAssetLoad = false;

#if WITH_EDITOR
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		EnsureEndPIEDelegateBound();
	}
#endif
}

bool UMNA_DeveloperSettings::AreLexiconConfigsEqual(const FMNA_FeatureConfig& A, const FMNA_FeatureConfig& B)
{
	return A.bEnableProfanityFilter == B.bEnableProfanityFilter &&
		A.bEnableBuiltInSensitiveLexicon == B.bEnableBuiltInSensitiveLexicon &&
		A.ExternalSensitiveLexiconPath == B.ExternalSensitiveLexiconPath &&
		A.BlockedProfanityWords == B.BlockedProfanityWords &&
		A.AllowlistedWords == B.AllowlistedWords;
}

#if WITH_EDITOR
void UMNA_DeveloperSettings::EnsureEndPIEDelegateBound()
{
	static FDelegateHandle EndPIEHandle;
	if (!EndPIEHandle.IsValid())
	{
		EndPIEHandle = FEditorDelegates::EndPIE.AddStatic(&UMNA_DeveloperSettings::HandleEndPIE);
	}
}

void UMNA_DeveloperSettings::HandleEndPIE(bool bIsSimulating)
{
	if (HasRuntimeConfigOverride())
	{
		ClearRuntimeConfigOverride();
	}
}

void UMNA_DeveloperSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	LastAttemptedOverrideAssetPath.Reset();
	bHasAttemptedOverrideAssetLoad = false;
	RefreshActiveConfigCache();

	const FName PropName = PropertyChangedEvent.GetPropertyName();
	const FName MemberPropName = PropertyChangedEvent.GetMemberPropertyName();

	const bool bLexiconRelevantChange =
		PropName.IsNone() ||
		PropName == GET_MEMBER_NAME_CHECKED(UMNA_DeveloperSettings, OverrideConfigAsset) ||
		MemberPropName == GET_MEMBER_NAME_CHECKED(UMNA_DeveloperSettings, OverrideConfigAsset) ||
		PropName == GET_MEMBER_NAME_CHECKED(FMNA_FeatureConfig, bEnableProfanityFilter) ||
		PropName == GET_MEMBER_NAME_CHECKED(FMNA_FeatureConfig, bEnableBuiltInSensitiveLexicon) ||
		PropName == GET_MEMBER_NAME_CHECKED(FMNA_FeatureConfig, ExternalSensitiveLexiconPath) ||
		PropName == GET_MEMBER_NAME_CHECKED(FMNA_FeatureConfig, BlockedProfanityWords) ||
		PropName == GET_MEMBER_NAME_CHECKED(FMNA_FeatureConfig, AllowlistedWords);

	if (bLexiconRelevantChange)
	{
		UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();
	}
}
#endif

void UMNA_DeveloperSettings::RefreshActiveConfigCache() const
{
	if (OverrideConfigAsset.IsNull())
	{
		CachedOverrideConfigAsset = nullptr;
		LastAttemptedOverrideAssetPath.Reset();
		bHasAttemptedOverrideAssetLoad = false;
		return;
	}

	const FSoftObjectPath TargetPath = OverrideConfigAsset.ToSoftObjectPath();
	if (OverrideConfigAsset.IsValid())
	{
		CachedOverrideConfigAsset = OverrideConfigAsset.Get();
		LastAttemptedOverrideAssetPath = TargetPath;
		bHasAttemptedOverrideAssetLoad = true;
		return;
	}

	if (bHasAttemptedOverrideAssetLoad && LastAttemptedOverrideAssetPath == TargetPath) return;

	LastAttemptedOverrideAssetPath = TargetPath;
	bHasAttemptedOverrideAssetLoad = true;
	CachedOverrideConfigAsset = OverrideConfigAsset.LoadSynchronous();
	if (!IsValid(CachedOverrideConfigAsset))
	{
		UE_LOG(LogMNA, Warning,
			TEXT("[MNA_Settings] OverrideConfigAsset '%s' could not be loaded; falling back to inline DefaultConfig."),
			*TargetPath.ToString());
	}
}

const FMNA_FeatureConfig& UMNA_DeveloperSettings::GetActiveConfig()
{
	if (RuntimeOverrideStruct.IsSet()) return RuntimeOverrideStruct.GetValue();
	if (RuntimeOverrideAsset.IsValid()) return RuntimeOverrideAsset->Config;

	const UMNA_DeveloperSettings* Settings = Get();
	if (!Settings)
	{
		static const FMNA_FeatureConfig FallbackConfig;
		return FallbackConfig;
	}

	if (IsValid(Settings->CachedOverrideConfigAsset)) return Settings->CachedOverrideConfigAsset->Config;

	if (!Settings->OverrideConfigAsset.IsNull())
	{
		const FSoftObjectPath TargetPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
		if (!Settings->bHasAttemptedOverrideAssetLoad || Settings->LastAttemptedOverrideAssetPath != TargetPath)
		{
			Settings->RefreshActiveConfigCache();
		}
		if (IsValid(Settings->CachedOverrideConfigAsset)) return Settings->CachedOverrideConfigAsset->Config;
	}

	return Settings->DefaultConfig;
}

void UMNA_DeveloperSettings::SetRuntimeConfigOverride(const UMNA_ConfigDataAsset* InPresetAsset)
{
#if WITH_EDITOR
	EnsureEndPIEDelegateBound();
#endif
	const FMNA_FeatureConfig PreviousConfig = GetActiveConfig();
	RuntimeOverrideAsset = InPresetAsset;
	RuntimeOverrideStruct.Reset();
	if (!AreLexiconConfigsEqual(PreviousConfig, GetActiveConfig()))
	{
		UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();
	}
}

void UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(const FMNA_FeatureConfig& InConfig)
{
#if WITH_EDITOR
	EnsureEndPIEDelegateBound();
#endif
	const FMNA_FeatureConfig PreviousConfig = GetActiveConfig();
	RuntimeOverrideStruct = InConfig;
	RuntimeOverrideAsset.Reset();
	if (!AreLexiconConfigsEqual(PreviousConfig, GetActiveConfig()))
	{
		UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();
	}
}

bool UMNA_DeveloperSettings::HasRuntimeConfigOverride()
{
	return RuntimeOverrideStruct.IsSet() || RuntimeOverrideAsset.IsValid();
}

void UMNA_DeveloperSettings::ClearRuntimeConfigOverride()
{
	const FMNA_FeatureConfig PreviousConfig = GetActiveConfig();
	RuntimeOverrideAsset.Reset();
	RuntimeOverrideStruct.Reset();
	if (!AreLexiconConfigsEqual(PreviousConfig, GetActiveConfig()))
	{
		UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();
	}
}
