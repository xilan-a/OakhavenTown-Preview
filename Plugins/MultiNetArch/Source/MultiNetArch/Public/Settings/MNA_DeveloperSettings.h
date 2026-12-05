// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "MNA_DeveloperSettings.generated.h"

/**
 * MultiNetArch 全局开发者设置中枢 (UDeveloperSettings)。
 * 严格统一注册至 Project Settings -> Plugins -> MultiNetArch，
 * 支持直接调节内联 DefaultConfig，或绑定 OverrideConfigAsset (UMNA_ConfigDataAsset) 覆盖全局预设。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "MultiNetArch"))
class MULTINETARCH_API UMNA_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMNA_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("MultiNetArch"); }

	virtual void PostInitProperties() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 全局快速访问入口 */
	static const UMNA_DeveloperSettings* Get() { return GetDefault<UMNA_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（优先级：运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category = "MNA|Settings")
	static const FMNA_FeatureConfig& GetActiveConfig();

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置） */
	UFUNCTION(BlueprintCallable, Category = "MNA|Settings")
	static void SetRuntimeConfigOverride(const UMNA_ConfigDataAsset* InPresetAsset);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖 */
	static void SetRuntimeFeatureConfigOverride(const FMNA_FeatureConfig& InConfig);

	/** 当前是否存在激活的运行时配置覆盖 */
	UFUNCTION(BlueprintPure, Category = "MNA|Settings")
	static bool HasRuntimeConfigOverride();

	/** 清除运行时覆盖，恢复使用 DeveloperSettings 配置 */
	UFUNCTION(BlueprintCallable, Category = "MNA|Settings")
	static void ClearRuntimeConfigOverride();

	/** 刷新预设覆盖资产缓存 */
	void RefreshActiveConfigCache() const;

	/** 可选的预设数据资产覆盖（指定后 GetActiveConfig 优先返回该资产内的 Config） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (DisplayName = "Override Config Preset Asset",
			ToolTip = "Optional preset DataAsset override. When assigned, GetActiveConfig() returns the preset's FMNA_FeatureConfig instead of DefaultConfig."))
	TSoftObjectPtr<UMNA_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> MultiNetArch 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "01_FeatureConfig", meta = (ShowOnlyInnerProperties))
	FMNA_FeatureConfig DefaultConfig;

private:
	static bool AreLexiconConfigsEqual(const FMNA_FeatureConfig& A, const FMNA_FeatureConfig& B);

#if WITH_EDITOR
	static void EnsureEndPIEDelegateBound();
	static void HandleEndPIE(bool bIsSimulating);
#endif

	UPROPERTY(Transient)
	mutable TObjectPtr<const UMNA_ConfigDataAsset> CachedOverrideConfigAsset = nullptr;

	mutable FSoftObjectPath LastAttemptedOverrideAssetPath;
	mutable bool bHasAttemptedOverrideAssetLoad = false;

	static TWeakObjectPtr<const UMNA_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FMNA_FeatureConfig> RuntimeOverrideStruct;
};

/** 历史类名兼容别名 */
using UMNA_Settings = UMNA_DeveloperSettings;
