// Copyright Vinipi Studios 2024. All rights reserved.

#include "Settings/EI_ConfigDataAsset.h"
#include "Data/EI_InteractionKey.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Font.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	const TCHAR* GDefaultInteractionKeyPath = TEXT("/ExampleInteraction/Data/B_EI_SimpleInteractionKey.B_EI_SimpleInteractionKey");
	const TCHAR* GDefaultPromptWidgetClassPath = TEXT("/ExampleInteraction/UI/WBP_EI_Square.WBP_EI_Square_C");
	const TCHAR* GDefaultFallbackChineseFontPath = TEXT("/ExampleInteraction/Fonts/NotoSansSC-Black_Font.NotoSansSC-Black_Font");
}

const TCHAR* FEI_FeatureConfig::GetDefaultInteractionKeyPath()
{
	return GDefaultInteractionKeyPath;
}

const TCHAR* FEI_FeatureConfig::GetDefaultPromptWidgetClassPath()
{
	return GDefaultPromptWidgetClassPath;
}

const TCHAR* FEI_FeatureConfig::GetDefaultFallbackChineseFontPath()
{
	return GDefaultFallbackChineseFontPath;
}

FEI_FeatureConfig::FEI_FeatureConfig()
{
	DefaultInteractionKey = TSoftObjectPtr<UEI_InteractionKey>(FSoftObjectPath(GDefaultInteractionKeyPath));
	DefaultPromptWidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(GDefaultPromptWidgetClassPath));
	FallbackChineseFont = TSoftObjectPtr<UFont>(FSoftObjectPath(GDefaultFallbackChineseFontPath));
}

UEI_ConfigDataAsset::UEI_ConfigDataAsset()
{
}

FPrimaryAssetId UEI_ConfigDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("EI_ConfigDataAsset"), GetFName());
}
