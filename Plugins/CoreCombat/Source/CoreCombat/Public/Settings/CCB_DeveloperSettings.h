// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Settings/CCB_ConfigDataAsset.h"
#include "UObject/StrongObjectPtr.h"
#include "CCB_DeveloperSettings.generated.h"

/**
 * CoreCombat 插件全局设置中枢 (统一注册至 Project Settings -> Plugins -> Core Combat)
 * 采用 UDeveloperSettings + UPrimaryDataAsset 双核配置架构。
 */
UCLASS(Config=CoreCombat, DefaultConfig, meta=(DisplayName="Core Combat"))
class CORECOMBAT_API UCCB_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UCCB_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("CoreCombat"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产中的配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="00_Preset", meta=(DisplayName="Override Config Preset Asset"))
	TSoftObjectPtr<UCCB_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> Core Combat 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Settings", meta=(ShowOnlyInnerProperties))
	FCCB_FeatureConfig DefaultConfig;

	/** 全局快速访问入口 */
	static const UCCB_DeveloperSettings* Get() { return GetDefault<UCCB_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（优先级：当前 PIE/运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Settings")
	static const FCCB_FeatureConfig& GetActiveConfig();

	/** 获取指定 World 作用域下生效的配置（优先读取 UCCB_RulesetSubsystem 世界级覆盖，再回退 GetActiveConfig） */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Settings", meta=(WorldContext="WorldContextObject"))
	static const FCCB_FeatureConfig& GetActiveConfigForWorld(const UObject* WorldContextObject);

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置；强引用防临时预设被 GC 回收） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	static void SetRuntimeConfigOverride(const UCCB_ConfigDataAsset* InPresetAsset);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖 */
	static void SetRuntimeFeatureConfigOverride(const FCCB_FeatureConfig& InConfig);

	/** 清除当前 PIE/全局运行时覆盖，恢复使用 DeveloperSettings 配置 */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	static void ClearRuntimeConfigOverride();

	/** 模块卸载时释放全部强引用与跨 PIE 覆盖缓存 */
	static void ClearAllRuntimeConfigOverrides();

	/** 刷新预设覆盖资产并同步顶层兼容字段 */
	void RefreshCachedConfig() const;

private:
	struct FScopedRuntimeOverride
	{
		TStrongObjectPtr<const UCCB_ConfigDataAsset> AssetOverride;
		TOptional<FCCB_FeatureConfig> StructOverride;
	};

	static int32 GetCurrentOverrideScopeKey();

	UPROPERTY(Transient)
	TObjectPtr<const UCCB_ConfigDataAsset> CachedOverrideAsset = nullptr;

	mutable bool bOverrideLoadAttempted = false;

	static TMap<int32, FScopedRuntimeOverride> RuntimeOverridesByScope;
};
