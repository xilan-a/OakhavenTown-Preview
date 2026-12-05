// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/EI_ConfigDataAsset.h"
#include "EI_InteractionSettings.generated.h"

class UEI_InteractionKey;
class UUserWidget;

/**
 * ExampleInteraction 全局开发者设置中枢 (UDeveloperSettings)。
 * 严格注册至 Project Settings -> Plugins -> ExampleInteraction，
 * 支持直接调节内联 DefaultConfig，或指定 OverrideConfigAsset (UEI_ConfigDataAsset) 覆盖全局预设。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Example Interaction"))
class EXAMPLEINTERACTION_API UEI_InteractionSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEI_InteractionSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("ExampleInteraction"); }

	virtual void PostInitProperties() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 全局快速访问入口 */
	static const UEI_InteractionSettings* Get() { return GetDefault<UEI_InteractionSettings>(); }
	static UEI_InteractionSettings* GetMutable() { return GetMutableDefault<UEI_InteractionSettings>(); }

	/** 获取当前生效的完整配置（若指定并加载了 OverrideConfigAsset 则优先返回 DataAsset 中的配置，否则返回 Settings 内联配置） */
	static const FEI_FeatureConfig& GetActiveConfig();

	/** 可选的预设数据资产覆盖（指定后 GetActiveConfig 优先返回该资产内的 Config） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (ToolTip = "Optional preset DataAsset override. When assigned, GetActiveConfig() returns the preset's FEI_FeatureConfig instead of DefaultConfig."))
	TSoftObjectPtr<UEI_ConfigDataAsset> OverrideConfigAsset;

	/** 内联默认功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "01_FeatureConfig", meta = (ShowOnlyInnerProperties))
	FEI_FeatureConfig DefaultConfig;

	/** 默认交互按键（兼容 DefaultGame.ini 顶层键配置与外部反射读取；编辑器请修改上方 01_Defaults 项，二者自动双向同步） */
	UPROPERTY(Config, BlueprintReadOnly, Category = "01_Defaults|Legacy",
		meta = (ToolTip = "Legacy top-level INI mirror for DefaultConfig.DefaultInteractionKey."))
	TSoftObjectPtr<UEI_InteractionKey> DefaultInteractionKey;

	/** 默认交互提示浮窗类（兼容 DefaultGame.ini 顶层键配置与外部反射读取；编辑器请修改上方 01_Defaults 项，二者自动双向同步） */
	UPROPERTY(Config, BlueprintReadOnly, Category = "01_Defaults|Legacy",
		meta = (ToolTip = "Legacy top-level INI mirror for DefaultConfig.DefaultPromptWidgetClass."))
	TSoftClassPtr<UUserWidget> DefaultPromptWidgetClass;

	UFUNCTION(BlueprintPure, Category = "ExampleInteraction|Settings")
	UEI_InteractionKey* LoadDefaultInteractionKey() const;

	/** 仅返回已常驻内存的活动默认交互按键，不触发同步磁盘加载 */
	UEI_InteractionKey* GetCachedDefaultInteractionKey() const;

	UFUNCTION(BlueprintPure, Category = "ExampleInteraction|Settings")
	TSubclassOf<UUserWidget> LoadDefaultPromptWidgetClass() const;

	/** 刷新顶层兼容属性同步与预设缓存（不触发同步磁盘加载） */
	void RefreshActiveConfigCache() const;

	/** 运行时或测试中动态注入/清除预设资产覆盖（优先级高于 OverrideConfigAsset 与 DefaultConfig） */
	void SetRuntimeOverrideConfigAsset(const UEI_ConfigDataAsset* InPresetAsset) const;

private:
	UPROPERTY(Transient)
	mutable TObjectPtr<const UEI_ConfigDataAsset> RuntimeOverrideConfigAsset = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<const UEI_ConfigDataAsset> CachedOverrideConfigAsset = nullptr;

	mutable FSoftObjectPath CachedOverrideConfigAssetPath;
};

using UEI_DeveloperSettings = UEI_InteractionSettings;
