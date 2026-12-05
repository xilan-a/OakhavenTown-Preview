// Copyright Vinipi Studios 2024. All rights reserved.

#include "Settings/EI_InteractionSettings.h"

#include "Data/EI_InteractionKey.h"
#include "Blueprint/UserWidget.h"
#include "UObject/SoftObjectPath.h"

UEI_InteractionSettings::UEI_InteractionSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("ExampleInteraction");

	DefaultInteractionKey = TSoftObjectPtr<UEI_InteractionKey>(FSoftObjectPath(FEI_FeatureConfig::GetDefaultInteractionKeyPath()));
	DefaultPromptWidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(FEI_FeatureConfig::GetDefaultPromptWidgetClassPath()));
	DefaultConfig.DefaultInteractionKey = DefaultInteractionKey;
	DefaultConfig.DefaultPromptWidgetClass = DefaultPromptWidgetClass;
}

void UEI_InteractionSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// 严禁在 PreDefault CDO 初始化期调用 LoadSynchronous()，仅做纯内存路径对齐与缓存复位
	RefreshActiveConfigCache();
}

#if WITH_EDITOR
void UEI_InteractionSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	const FName MemberPropertyName = PropertyChangedEvent.GetMemberPropertyName();

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(UEI_InteractionSettings, DefaultConfig))
	{
		if (PropertyName == GET_MEMBER_NAME_CHECKED(FEI_FeatureConfig, DefaultInteractionKey))
		{
			DefaultInteractionKey = DefaultConfig.DefaultInteractionKey;
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(FEI_FeatureConfig, DefaultPromptWidgetClass))
		{
			DefaultPromptWidgetClass = DefaultConfig.DefaultPromptWidgetClass;
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UEI_InteractionSettings, DefaultConfig))
		{
			DefaultInteractionKey = DefaultConfig.DefaultInteractionKey;
			DefaultPromptWidgetClass = DefaultConfig.DefaultPromptWidgetClass;
		}
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UEI_InteractionSettings, DefaultInteractionKey))
	{
		DefaultConfig.DefaultInteractionKey = DefaultInteractionKey;
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UEI_InteractionSettings, DefaultPromptWidgetClass))
	{
		DefaultConfig.DefaultPromptWidgetClass = DefaultPromptWidgetClass;
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UEI_InteractionSettings, OverrideConfigAsset))
	{
		CachedOverrideConfigAsset = nullptr;
		CachedOverrideConfigAssetPath.Reset();
	}

	RefreshActiveConfigCache();
}
#endif

void UEI_InteractionSettings::RefreshActiveConfigCache() const
{
	UEI_InteractionSettings* MutableThis = const_cast<UEI_InteractionSettings*>(this);
	const FSoftObjectPath FallbackKeyPath(FEI_FeatureConfig::GetDefaultInteractionKeyPath());
	const FSoftObjectPath FallbackWidgetPath(FEI_FeatureConfig::GetDefaultPromptWidgetClassPath());

	if (!DefaultInteractionKey.IsNull() && DefaultInteractionKey.ToSoftObjectPath() != FallbackKeyPath
		&& DefaultConfig.DefaultInteractionKey.ToSoftObjectPath() == FallbackKeyPath)
	{
		MutableThis->DefaultConfig.DefaultInteractionKey = DefaultInteractionKey;
	}
	else if (!DefaultConfig.DefaultInteractionKey.IsNull() && DefaultConfig.DefaultInteractionKey.ToSoftObjectPath() != FallbackKeyPath)
	{
		MutableThis->DefaultInteractionKey = DefaultConfig.DefaultInteractionKey;
	}

	if (!DefaultPromptWidgetClass.IsNull() && DefaultPromptWidgetClass.ToSoftObjectPath() != FallbackWidgetPath
		&& DefaultConfig.DefaultPromptWidgetClass.ToSoftObjectPath() == FallbackWidgetPath)
	{
		MutableThis->DefaultConfig.DefaultPromptWidgetClass = DefaultPromptWidgetClass;
	}
	else if (!DefaultConfig.DefaultPromptWidgetClass.IsNull() && DefaultConfig.DefaultPromptWidgetClass.ToSoftObjectPath() != FallbackWidgetPath)
	{
		MutableThis->DefaultPromptWidgetClass = DefaultConfig.DefaultPromptWidgetClass;
	}

	const FSoftObjectPath ConfiguredOverridePath = OverrideConfigAsset.ToSoftObjectPath();
	if (OverrideConfigAsset.IsNull())
	{
		CachedOverrideConfigAsset = nullptr;
		CachedOverrideConfigAssetPath.Reset();
	}
	else if (OverrideConfigAsset.IsValid())
	{
		CachedOverrideConfigAsset = OverrideConfigAsset.Get();
		CachedOverrideConfigAssetPath = ConfiguredOverridePath;
	}
	else if (CachedOverrideConfigAssetPath != ConfiguredOverridePath)
	{
		// 仅清除过期缓存，保持延迟加载，严禁在此处调用 LoadSynchronous()
		CachedOverrideConfigAsset = nullptr;
		CachedOverrideConfigAssetPath.Reset();
	}
}

void UEI_InteractionSettings::SetRuntimeOverrideConfigAsset(const UEI_ConfigDataAsset* InPresetAsset) const
{
	RuntimeOverrideConfigAsset = InPresetAsset;
}

const FEI_FeatureConfig& UEI_InteractionSettings::GetActiveConfig()
{
	const UEI_InteractionSettings* Settings = Get();
	if (!Settings)
	{
		static const FEI_FeatureConfig FallbackConfig;
		return FallbackConfig;
	}

	// 优先级 1：运行时/测试注入覆盖
	if (IsValid(Settings->RuntimeOverrideConfigAsset)) return Settings->RuntimeOverrideConfigAsset->Config;

	// 优先级 2：项目设置指定的预设数据资产（首次运行期惰性加载）
	if (!Settings->OverrideConfigAsset.IsNull())
	{
		const FSoftObjectPath DesiredPath = Settings->OverrideConfigAsset.ToSoftObjectPath();
		if (Settings->CachedOverrideConfigAssetPath != DesiredPath)
		{
			Settings->CachedOverrideConfigAsset = nullptr;
			Settings->CachedOverrideConfigAssetPath.Reset();
		}

		if (!IsValid(Settings->CachedOverrideConfigAsset))
		{
			if (const UEI_ConfigDataAsset* LoadedPreset = Settings->OverrideConfigAsset.LoadSynchronous())
			{
				Settings->CachedOverrideConfigAsset = LoadedPreset;
				Settings->CachedOverrideConfigAssetPath = DesiredPath;
			}
		}

		if (IsValid(Settings->CachedOverrideConfigAsset)) return Settings->CachedOverrideConfigAsset->Config;
	}
	else
	{
		Settings->CachedOverrideConfigAsset = nullptr;
		Settings->CachedOverrideConfigAssetPath.Reset();
	}

	// 优先级 3：内联 DefaultConfig（启动与编辑期已同步顶层 Legacy 字段）
	return Settings->DefaultConfig;
}

UEI_InteractionKey* UEI_InteractionSettings::LoadDefaultInteractionKey() const
{
	const FEI_FeatureConfig& ActiveCfg = GetActiveConfig();
	if (!ActiveCfg.DefaultInteractionKey.IsNull())
	{
		if (UEI_InteractionKey* LoadedKey = ActiveCfg.DefaultInteractionKey.LoadSynchronous()) return LoadedKey;
	}
	if (!DefaultInteractionKey.IsNull()) return DefaultInteractionKey.LoadSynchronous();
	return nullptr;
}

UEI_InteractionKey* UEI_InteractionSettings::GetCachedDefaultInteractionKey() const
{
	const FEI_FeatureConfig& ActiveCfg = GetActiveConfig();
	if (ActiveCfg.DefaultInteractionKey.IsValid()) return ActiveCfg.DefaultInteractionKey.Get();
	if (DefaultInteractionKey.IsValid()) return DefaultInteractionKey.Get();
	return nullptr;
}

TSubclassOf<UUserWidget> UEI_InteractionSettings::LoadDefaultPromptWidgetClass() const
{
	const FEI_FeatureConfig& ActiveCfg = GetActiveConfig();
	if (!ActiveCfg.DefaultPromptWidgetClass.IsNull())
	{
		if (TSubclassOf<UUserWidget> LoadedClass = ActiveCfg.DefaultPromptWidgetClass.LoadSynchronous()) return LoadedClass;
	}
	if (!DefaultPromptWidgetClass.IsNull()) return DefaultPromptWidgetClass.LoadSynchronous();
	return nullptr;
}
