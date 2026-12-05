// Copyright @Cooker Dev

#include "Workbench/AssetDefinition_UDSC.h"

#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Framework/Application/SlateApplication.h"
#include "UDSControllerEditor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_UDSC)

#define LOCTEXT_NAMESPACE "AssetDefinition_UDSC"

namespace
{
	/** 三种资产共用：仅加载并打开第一个有效对象，避免多选时触发全量同步加载。 */
	EAssetCommandResult OpenFirstInWorkbench(UObject* Object)
	{
		if (!FSlateApplication::IsInitialized() || !IsValid(Object)) return EAssetCommandResult::Unhandled;
		FUDSControllerEditorModule::OpenWorkbench(Object);
		return EAssetCommandResult::Handled;
	}
}

// ---- 天空外观 ----
FText UAssetDefinition_UDSC_SkyWeatherProfile::GetAssetDisplayName() const { return LOCTEXT("SkyProfileName", "UDSC 天空外观"); }
FLinearColor UAssetDefinition_UDSC_SkyWeatherProfile::GetAssetColor() const { return FLinearColor(FColor(80, 160, 230)); }
TSoftClassPtr<UObject> UAssetDefinition_UDSC_SkyWeatherProfile::GetAssetClass() const { return UUDSC_SkyWeatherProfile::StaticClass(); }
EAssetCommandResult UAssetDefinition_UDSC_SkyWeatherProfile::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	return OpenFirstInWorkbench(OpenArgs.LoadFirstValid<UUDSC_SkyWeatherProfile>());
}

// ---- 气候 ----
FText UAssetDefinition_UDSC_ClimateProfile::GetAssetDisplayName() const { return LOCTEXT("ClimateProfileName", "UDSC 气候"); }
FLinearColor UAssetDefinition_UDSC_ClimateProfile::GetAssetColor() const { return FLinearColor(FColor(90, 190, 140)); }
TSoftClassPtr<UObject> UAssetDefinition_UDSC_ClimateProfile::GetAssetClass() const { return UUDSC_ClimateProfileAsset::StaticClass(); }
EAssetCommandResult UAssetDefinition_UDSC_ClimateProfile::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	return OpenFirstInWorkbench(OpenArgs.LoadFirstValid<UUDSC_ClimateProfileAsset>());
}

// ---- 日历 ----
FText UAssetDefinition_UDSC_CalendarConfig::GetAssetDisplayName() const { return LOCTEXT("CalendarConfigName", "UDSC 日历"); }
FLinearColor UAssetDefinition_UDSC_CalendarConfig::GetAssetColor() const { return FLinearColor(FColor(230, 170, 70)); }
TSoftClassPtr<UObject> UAssetDefinition_UDSC_CalendarConfig::GetAssetClass() const { return UUDSC_CalendarConfigAsset::StaticClass(); }
EAssetCommandResult UAssetDefinition_UDSC_CalendarConfig::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	return OpenFirstInWorkbench(OpenArgs.LoadFirstValid<UUDSC_CalendarConfigAsset>());
}

#undef LOCTEXT_NAMESPACE
