// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/CGAS_ConfigDataAsset.h"
#include "CGAS_DeveloperSettings.generated.h"

class USGAS_StatRegistry;
class USGAS_TagRegistry;

/**
 * CoreGAS 插件全局设置中枢（统一注册至 Project Settings -> Plugins -> CoreGAS）。
 * 采用 UDeveloperSettings + UPrimaryDataAsset (UCGAS_ConfigDataAsset) 双核配置架构。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "CoreGAS"))
class COREGAS_API UCGAS_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UCGAS_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("CoreGAS"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产中的配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (DisplayName = "Override Config Preset Asset",
			ToolTip = "Optional UCGAS_ConfigDataAsset preset override. When assigned, GetActiveConfig() returns the preset's FCGAS_FeatureConfig instead of DefaultConfig."))
	TSoftObjectPtr<UCGAS_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> CoreGAS 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FCGAS_FeatureConfig DefaultConfig;

	/** 兼容字段：默认 NPC 属性表（自动与 DefaultConfig.DefaultSimStatRegistry 保持同步） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "01_Defaults",
		meta = (DisplayName = "默认 NPC 属性表 (兼容)",
			ToolTip = "CharacterClassInfo 未覆盖时使用。日常策划请在 Character Workbench 中编辑。"))
	TSoftObjectPtr<USGAS_StatRegistry> DefaultSimStatRegistry;

	/** 兼容字段：默认 NPC Tag Registry（自动与 DefaultConfig.DefaultSimTagRegistry 保持同步） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "01_Defaults",
		meta = (DisplayName = "默认 NPC Tag Registry (兼容)",
			ToolTip = "GameplayTag 到内部位图的技术映射；日常策划不需要编辑。"))
	TSoftObjectPtr<USGAS_TagRegistry> DefaultSimTagRegistry;

	/** 全局快速访问入口 */
	static const UCGAS_DeveloperSettings* Get() { return GetDefault<UCGAS_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（优先级：运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category = "CoreGAS|Settings")
	static const FCGAS_FeatureConfig& GetActiveConfig();

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置） */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Settings")
	static void SetRuntimeConfigOverride(const UCGAS_ConfigDataAsset* InPresetAsset);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖 */
	static void SetRuntimeFeatureConfigOverride(const FCGAS_FeatureConfig& InConfig);

	/** 清除运行时覆盖，恢复使用 DeveloperSettings 配置 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Settings")
	static void ClearRuntimeConfigOverride();

	/** 模块卸载时清理运行期配置覆盖与编辑器 PIE 清理委托 */
	static void ShutdownRuntimeOverridesAndDelegates();

	/** 刷新预设覆盖资产缓存并同步顶层兼容字段 */
	void RefreshCachedConfig() const;

	UFUNCTION(BlueprintPure, Category = "CoreGAS|Settings")
	USGAS_StatRegistry* LoadDefaultSimStatRegistry() const;

	UFUNCTION(BlueprintPure, Category = "CoreGAS|Settings")
	USGAS_TagRegistry* LoadDefaultSimTagRegistry() const;

private:
	/** 仅同步 DefaultConfig 与顶层兼容注册表引用，不触发同步磁盘加载 */
	void SyncRegistryCompatibilityFields() const;

	UPROPERTY(Transient)
	TObjectPtr<const UCGAS_ConfigDataAsset> CachedOverrideAsset = nullptr;

	/** 缓存上次尝试加载 OverrideConfigAsset 的软路径，配合 bOverrideAssetLoadAttempted 防止缺失资产每帧触发同步 I/O */
	mutable FSoftObjectPath CachedOverrideAssetPath;
	mutable bool bOverrideAssetLoadAttempted = false;

	static TWeakObjectPtr<const UCGAS_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FCGAS_FeatureConfig> RuntimeOverrideStruct;
};
