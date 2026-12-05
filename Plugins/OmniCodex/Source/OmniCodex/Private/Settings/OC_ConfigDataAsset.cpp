// Copyright Cooker Project. All Rights Reserved.

#include "Settings/OC_ConfigDataAsset.h"

#include "Math/UnrealMathUtility.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "OmniCodex"

const FPrimaryAssetType UOC_ConfigDataAsset::PrimaryAssetType(TEXT("OC_ConfigDataAsset"));

void FOC_FeatureConfig::Sanitize()
{
	RegistryAndUnlock.MaxUnlockedEntriesLimit = FMath::Clamp(RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);
	NetworkAndAntiCheat.MaxClientSyncBatchSize = FMath::Clamp(NetworkAndAntiCheat.MaxClientSyncBatchSize, 1, 65535);

	Persistence.AutoSaveDebounceSeconds = FMath::IsFinite(Persistence.AutoSaveDebounceSeconds)
		? FMath::Clamp(Persistence.AutoSaveDebounceSeconds, 0.0f, 60.0f)
		: 1.0f;
	Persistence.DefaultSaveUserIndex = FMath::Clamp(Persistence.DefaultSaveUserIndex, 0, 16);
	if (Persistence.DefaultSaveSlotName.TrimStartAndEnd().IsEmpty())
	{
		Persistence.DefaultSaveSlotName = TEXT("OmniCodexSaveSlot");
	}

	PreviewStage.GlobalCameraDistanceScale = FMath::IsFinite(PreviewStage.GlobalCameraDistanceScale)
		? FMath::Clamp(PreviewStage.GlobalCameraDistanceScale, 0.1f, 10.0f)
		: 1.0f;
	PreviewStage.GlobalRotationSpeedScale = FMath::IsFinite(PreviewStage.GlobalRotationSpeedScale)
		? FMath::Clamp(PreviewStage.GlobalRotationSpeedScale, 0.0f, 10.0f)
		: 1.0f;
	PreviewStage.GlobalZoomSpeedScale = FMath::IsFinite(PreviewStage.GlobalZoomSpeedScale)
		? FMath::Clamp(PreviewStage.GlobalZoomSpeedScale, 0.0f, 10.0f)
		: 1.0f;
	PreviewStage.GlobalLightIntensityScale = FMath::IsFinite(PreviewStage.GlobalLightIntensityScale)
		? FMath::Clamp(PreviewStage.GlobalLightIntensityScale, 0.0f, 10.0f)
		: 1.0f;
}

FPrimaryAssetId UOC_ConfigDataAsset::GetPrimaryAssetId() const
{
	if (HasAnyFlags(RF_ClassDefaultObject)) return Super::GetPrimaryAssetId();
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

UOC_ConfigDataAsset* UOC_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	UOC_ConfigDataAsset* Preset = NewObject<UOC_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = LOCTEXT("PresetRealisticName", "Realistic Standard Preset");

	Preset->Config.RegistryAndUnlock.bEnableCodexSystem = true;
	Preset->Config.RegistryAndUnlock.bEnableMetadataOnlyIndexing = true;
	Preset->Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck = true;
	Preset->Config.RegistryAndUnlock.bEnableInteractionUnlock = true;
	Preset->Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock = true;
	Preset->Config.RegistryAndUnlock.MaxUnlockedEntriesLimit = 4096;

	Preset->Config.NetworkAndAntiCheat.bEnableClientInitialSync = true;
	Preset->Config.NetworkAndAntiCheat.bEnableStrictClientSyncValidation = true;
	Preset->Config.NetworkAndAntiCheat.MaxClientSyncBatchSize = 4096;
	Preset->Config.NetworkAndAntiCheat.bPruneUnregisteredTagsOnServerReplace = true;

	Preset->Config.Persistence.bEnableDiskPersistence = true;
	Preset->Config.Persistence.bAutoLoadOnInitialize = true;
	Preset->Config.Persistence.bEnableDebouncedAutoSave = true;
	Preset->Config.Persistence.AutoSaveDebounceSeconds = 1.0f;

	Preset->Config.PreviewStage.bEnable3DPreviewStage = true;
	Preset->Config.PreviewStage.bEnablePreviewIdleAnimation = true;
	Preset->Config.PreviewStage.bEnablePreviewShadows = true;
	Preset->Config.PreviewStage.GlobalCameraDistanceScale = 1.0f;
	Preset->Config.PreviewStage.GlobalRotationSpeedScale = 1.0f;
	Preset->Config.PreviewStage.GlobalZoomSpeedScale = 1.0f;
	Preset->Config.PreviewStage.GlobalLightIntensityScale = 1.0f;

	Preset->Config.UIPresentation.bShowLockedEntriesInUI = true;
	Preset->Config.UIPresentation.bEnableAsyncIconStreaming = true;
	Preset->Config.Sanitize();
	return Preset;
}

UOC_ConfigDataAsset* UOC_ConfigDataAsset::MakeArcadePreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	UOC_ConfigDataAsset* Preset = NewObject<UOC_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = LOCTEXT("PresetArcadeName", "Arcade Fast Preset");

	Preset->Config.RegistryAndUnlock.bEnableCodexSystem = true;
	Preset->Config.RegistryAndUnlock.bEnableMetadataOnlyIndexing = true;
	Preset->Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck = false;
	Preset->Config.RegistryAndUnlock.bEnableInteractionUnlock = true;
	Preset->Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock = true;
	Preset->Config.RegistryAndUnlock.MaxUnlockedEntriesLimit = 8192;

	Preset->Config.NetworkAndAntiCheat.bEnableClientInitialSync = true;
	Preset->Config.NetworkAndAntiCheat.bEnableStrictClientSyncValidation = false;
	Preset->Config.NetworkAndAntiCheat.MaxClientSyncBatchSize = 8192;
	Preset->Config.NetworkAndAntiCheat.bPruneUnregisteredTagsOnServerReplace = false;

	Preset->Config.Persistence.bEnableDiskPersistence = true;
	Preset->Config.Persistence.bAutoLoadOnInitialize = true;
	Preset->Config.Persistence.bEnableDebouncedAutoSave = true;
	Preset->Config.Persistence.AutoSaveDebounceSeconds = 0.25f;

	Preset->Config.PreviewStage.bEnable3DPreviewStage = true;
	Preset->Config.PreviewStage.bEnablePreviewIdleAnimation = true;
	Preset->Config.PreviewStage.bEnablePreviewShadows = true;
	Preset->Config.PreviewStage.GlobalCameraDistanceScale = 0.9f;
	Preset->Config.PreviewStage.GlobalRotationSpeedScale = 1.5f;
	Preset->Config.PreviewStage.GlobalZoomSpeedScale = 1.5f;
	Preset->Config.PreviewStage.GlobalLightIntensityScale = 1.25f;

	Preset->Config.UIPresentation.bShowLockedEntriesInUI = true;
	Preset->Config.UIPresentation.bEnableAsyncIconStreaming = true;
	Preset->Config.Sanitize();
	return Preset;
}

UOC_ConfigDataAsset* UOC_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	UOC_ConfigDataAsset* Preset = NewObject<UOC_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = LOCTEXT("PresetMinimalPerformanceName", "Minimal Performance Preset");

	Preset->Config.RegistryAndUnlock.bEnableCodexSystem = true;
	Preset->Config.RegistryAndUnlock.bEnableMetadataOnlyIndexing = true;
	Preset->Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck = true;
	Preset->Config.RegistryAndUnlock.bEnableInteractionUnlock = true;
	Preset->Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock = true;
	Preset->Config.RegistryAndUnlock.MaxUnlockedEntriesLimit = 2048;

	Preset->Config.NetworkAndAntiCheat.bEnableClientInitialSync = true;
	Preset->Config.NetworkAndAntiCheat.bEnableStrictClientSyncValidation = true;
	Preset->Config.NetworkAndAntiCheat.MaxClientSyncBatchSize = 2048;
	Preset->Config.NetworkAndAntiCheat.bPruneUnregisteredTagsOnServerReplace = true;

	Preset->Config.Persistence.bEnableDiskPersistence = true;
	Preset->Config.Persistence.bAutoLoadOnInitialize = true;
	Preset->Config.Persistence.bEnableDebouncedAutoSave = true;
	Preset->Config.Persistence.AutoSaveDebounceSeconds = 5.0f;

	Preset->Config.PreviewStage.bEnable3DPreviewStage = true;
	Preset->Config.PreviewStage.bEnablePreviewIdleAnimation = false;
	Preset->Config.PreviewStage.bEnablePreviewShadows = false;
	Preset->Config.PreviewStage.GlobalCameraDistanceScale = 1.0f;
	Preset->Config.PreviewStage.GlobalRotationSpeedScale = 1.0f;
	Preset->Config.PreviewStage.GlobalZoomSpeedScale = 1.0f;
	Preset->Config.PreviewStage.GlobalLightIntensityScale = 0.8f;

	Preset->Config.UIPresentation.bShowLockedEntriesInUI = true;
	Preset->Config.UIPresentation.bEnableAsyncIconStreaming = true;
	Preset->Config.Sanitize();
	return Preset;
}

#undef LOCTEXT_NAMESPACE
