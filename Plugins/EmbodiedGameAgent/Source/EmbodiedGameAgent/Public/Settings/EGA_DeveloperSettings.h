// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "EGA_DeveloperSettings.generated.h"

/**
 * EmbodiedGameAgent 插件全局设置中枢（统一注册至 Project Settings -> Plugins -> Embodied Game Agent）。
 * 采用 UDeveloperSettings + UPrimaryDataAsset (UEGA_ConfigDataAsset) 双核配置架构，
 * 支持 5 级 O(1) 覆盖优先级：RuntimeOverrideStruct > RuntimeOverrideAsset > CachedOverrideAsset > DefaultConfig > FallbackConfig。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Embodied Game Agent"))
class EMBODIEDGAMEAGENT_API UEGA_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEGA_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("EmbodiedGameAgent"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并加载成功，且无运行时覆盖时，GetActiveConfig() 优先返回该资产配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (DisplayName = "Override Config Preset Asset",
			ToolTip = "Optional UEGA_ConfigDataAsset preset override. Precedence: RuntimeOverrideStruct > RuntimeOverrideAsset > OverrideConfigAsset > DefaultConfig."))
	TSoftObjectPtr<UEGA_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联七大分域功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> Embodied Game Agent 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FEGA_FeatureConfig DefaultConfig;

	/** 全局快速访问入口 */
	static const UEGA_DeveloperSettings* Get() { return GetDefault<UEGA_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（5 级优先级：RuntimeOverrideStruct > RuntimeOverrideAsset > OverrideConfigAsset > DefaultConfig > FallbackConfig） */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Settings")
	static const FEGA_FeatureConfig& GetActiveConfig();

	/** 在运行时或自动化测试中注入最高优先级的结构体覆盖 */
	static void SetRuntimeConfigOverride(const FEGA_FeatureConfig& InConfig);

	/** 清除运行时结构体覆盖（若仍绑定了 RuntimeOverrideAsset 则回退至该资产，否则回退至 DeveloperSettings） */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static void ClearRuntimeConfigOverride();

	/** 在运行时动态绑定预设数据资产覆盖（优先级低于 RuntimeOverrideStruct，高于 OverrideConfigAsset 与 DefaultConfig） */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static void SetRuntimeAssetOverride(const UEGA_ConfigDataAsset* InPresetAsset);

	/** 清除运行时预设数据资产覆盖 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static void ClearRuntimeAssetOverride();

	/** 一键清除所有运行时结构体与资产覆盖 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Settings")
	static void ClearAllRuntimeOverrides();

	/** 查询当前是否存在运行时结构体覆盖 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Settings")
	static bool HasRuntimeConfigOverride() { return RuntimeOverrideStruct.IsSet(); }

	/** 查询当前是否存在运行时资产覆盖 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Settings")
	static bool HasRuntimeAssetOverride() { return RuntimeOverrideAsset.IsValid(); }

	/** 读取当前运行时结构体覆盖快照（供 RAII 测试守卫保存与恢复） */
	static const TOptional<FEGA_FeatureConfig>& GetRuntimeConfigOverride() { return RuntimeOverrideStruct; }

	/** 读取当前运行时资产覆盖指针（供 RAII 测试守卫保存与恢复） */
	static const UEGA_ConfigDataAsset* GetRuntimeAssetOverride() { return RuntimeOverrideAsset.Get(); }

	/** 刷新预设覆盖资产缓存 */
	void RefreshCachedConfig() const;

private:
	UPROPERTY(Transient)
	mutable TObjectPtr<const UEGA_ConfigDataAsset> CachedOverrideAsset = nullptr;

	static TWeakObjectPtr<const UEGA_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FEGA_FeatureConfig> RuntimeOverrideStruct;
};
