// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Misc/Optional.h"
#include "Settings/OC_ConfigDataAsset.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "OC_DeveloperSettings.generated.h"

/**
 * OmniCodex 插件全局设置中枢（统一注册至 Project Settings -> Plugins -> OmniCodex）。
 * 采用 UDeveloperSettings + UPrimaryDataAsset (UOC_ConfigDataAsset) 双核配置架构。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "OmniCodex"))
class OMNICODEX_API UOC_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UOC_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("OmniCodex"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产中的配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (DisplayName = "Override Config Preset Asset",
			ToolTip = "Optional UOC_ConfigDataAsset preset override. When assigned, GetActiveConfig() returns the preset's FOC_FeatureConfig instead of DefaultConfig."))
	TSoftObjectPtr<UOC_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> OmniCodex 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FOC_FeatureConfig DefaultConfig;

	/** 全局快速访问入口 */
	static const UOC_DeveloperSettings* Get() { return GetDefault<UOC_DeveloperSettings>(); }

	/** 获取当前生效的完整配置快照（按值返回，优先级：运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Settings")
	static FOC_FeatureConfig GetActiveConfig();

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置，内部强引用保活防 GC 回收） */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Settings")
	static void SetRuntimeConfigOverride(const UOC_ConfigDataAsset* InPresetAsset);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖 */
	static void SetRuntimeFeatureConfigOverride(const FOC_FeatureConfig& InConfig);

	/** 清除运行时覆盖，恢复使用 DeveloperSettings 配置 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Settings")
	static void ClearRuntimeConfigOverride();

	/** 刷新预设覆盖资产缓存 */
	void RefreshCachedConfig() const;

private:
	static void EnsureLifecycleHooksRegistered();

	UPROPERTY(Transient)
	TObjectPtr<const UOC_ConfigDataAsset> CachedOverrideAsset = nullptr;

	FSoftObjectPath CachedOverrideAssetPath;
	bool bOverrideLoadAttempted = false;

	static TStrongObjectPtr<const UOC_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FOC_FeatureConfig> RuntimeOverrideStruct;
};
