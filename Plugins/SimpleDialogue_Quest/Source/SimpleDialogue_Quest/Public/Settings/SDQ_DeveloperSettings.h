// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/SDQ_ConfigDataAsset.h"
#include "SDQ_DeveloperSettings.generated.h"

/**
 * SimpleDialogue_Quest 插件全局设置中枢（统一注册至 Project Settings -> Plugins -> SimpleDialogue_Quest）。
 * 采用 UDeveloperSettings + UPrimaryDataAsset (USDQ_ConfigDataAsset) 双核配置架构。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "SimpleDialogue_Quest"))
class SIMPLEDIALOGUE_QUEST_API USDQ_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	USDQ_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("SimpleDialogue_Quest"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产中的配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (DisplayName = "Override Config Preset Asset",
			ToolTip = "Optional USDQ_ConfigDataAsset preset override. When assigned, GetActiveConfig() returns the preset's FSDQ_FeatureConfig instead of DefaultConfig."))
	TSoftObjectPtr<USDQ_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> SimpleDialogue_Quest 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FSDQ_FeatureConfig DefaultConfig;

	/** 全局快速访问入口 */
	static const USDQ_DeveloperSettings* Get() { return GetDefault<USDQ_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（优先级：运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category = "SimpleDialogue_Quest|Settings")
	static const FSDQ_FeatureConfig& GetActiveConfig();

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置，按 PIE 实例隔离并强持有防 GC） */
	UFUNCTION(BlueprintCallable, Category = "SimpleDialogue_Quest|Settings")
	static void SetRuntimeConfigOverride(const USDQ_ConfigDataAsset* InPresetAsset);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖（按 PIE 实例隔离） */
	static void SetRuntimeFeatureConfigOverride(const FSDQ_FeatureConfig& InConfig);

	/** 清除当前 PIE/运行时上下文的覆盖，恢复使用 DeveloperSettings 配置 */
	UFUNCTION(BlueprintCallable, Category = "SimpleDialogue_Quest|Settings")
	static void ClearRuntimeConfigOverride();

	/** 清除全部 PIE/运行时上下文的覆盖并释放强引用 */
	static void ClearAllRuntimeConfigOverrides();

	/** 模块卸载与引擎预退出时统一清理运行时覆盖并解绑全局委托 */
	static void ShutdownRuntimeOverrides();

	/** 当前 PIE/运行时上下文是否存在激活的运行时配置覆盖 */
	UFUNCTION(BlueprintPure, Category = "SimpleDialogue_Quest|Settings")
	static bool HasRuntimeConfigOverride();

	/** 刷新预设覆盖资产缓存 */
	void RefreshCachedConfig() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<const USDQ_ConfigDataAsset> CachedOverrideAsset = nullptr;
};
