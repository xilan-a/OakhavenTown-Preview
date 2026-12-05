// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/GWM_ConfigDataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "GWM_MapSettings.generated.h"

class UGWM_MapDataAsset;
class UMaterialInterface;
class UGameInstance;

/**
 * 通用世界地图插件项目级设置（Project Settings -> Plugins -> GeneralWorldMap）。
 * 采用 UDeveloperSettings + UPrimaryDataAsset 双核配置架构：
 *   1. 若 OverrideConfigAsset 指定了有效资产（或运行期设置了临时覆盖），GetActiveConfig() 优先返回覆盖配置；
 *   2. 否则回退使用本设置类中的 DefaultConfig（持久化于 Config/DefaultGame.ini）。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "General World Map"))
class GENERALWORLDMAP_API UGWM_MapSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE(FGWM_OnActiveConfigChanged);

	/** 当激活配置因运行期覆盖切换、Project Settings 编辑或 OverrideConfigAsset 资产属性修改而变化时广播 */
	static FGWM_OnActiveConfigChanged OnActiveConfigChanged;

	UGWM_MapSettings();

	// ~Begin UObject Interface
	virtual void PostInitProperties() override;
	virtual void BeginDestroy() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	// ~End UObject Interface

	// ~Begin UDeveloperSettings Interface
	virtual FName GetContainerName() const override { return FName("Project"); }
	virtual FName GetCategoryName() const override { return FName("Plugins"); }
	virtual FName GetSectionName() const override { return FName("GeneralWorldMap"); }
	// ~End UDeveloperSettings Interface

	/**
	 * 可选的外部预设数据资产覆盖项。
	 * 若指定了有效的 UGWM_ConfigDataAsset，GetActiveConfig() 将优先使用该资产中的配置；
	 * 若为空，则回退使用下方 DefaultConfig。
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_PresetOverride")
	TSoftObjectPtr<UGWM_ConfigDataAsset> OverrideConfigAsset;

	/**
	 * 插件默认全量功能开关与全局参数配置（当 OverrideConfigAsset 为空时生效）。
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "01_DefaultConfig", meta = (ShowOnlyInnerProperties))
	FGWM_FeatureConfig DefaultConfig;

	/** 获取设置单例（CDO） */
	static const UGWM_MapSettings* Get();

	/**
	 * 获取当前激活的插件配置（零拷贝高频访问接口）。
	 * 优先级：运行期临时覆盖 > OverrideConfigAsset > DefaultConfig。
	 */
	UFUNCTION(BlueprintPure, Category = "GeneralWorldMap|Settings", meta = (DisplayName = "Get GWM Active Config"))
	static const FGWM_FeatureConfig& GetActiveConfig();

	/**
	 * 运行期或自动化测试中注入临时预设数据资产覆盖（传入 nullptr 则清除覆盖并恢复默认解析）。
	 */
	UFUNCTION(BlueprintCallable, Category = "GeneralWorldMap|Settings")
	static void SetRuntimeConfigOverride(const UGWM_ConfigDataAsset* InOverrideAsset);

	/**
	 * 运行期或自动化测试中直接注入结构体临时覆盖。
	 */
	UFUNCTION(BlueprintCallable, Category = "GeneralWorldMap|Settings")
	static void SetRuntimeFeatureConfigOverride(const FGWM_FeatureConfig& InOverrideConfig);

	/** 清除运行期临时覆盖，恢复 Project Settings 配置解析 */
	UFUNCTION(BlueprintCallable, Category = "GeneralWorldMap|Settings")
	static void ClearRuntimeConfigOverride();

	/** 查询当前是否存在运行期覆盖 */
	static bool HasRuntimeConfigOverride() { return bHasRuntimeConfigOverride; }

	/** 强制重新解析 OverrideConfigAsset / DefaultConfig 并刷新静态缓存 */
	static void RefreshActiveConfigCache();

private:
	static void RefreshActiveConfigCacheInternal(bool bBroadcastChange);

#if WITH_EDITOR
	static void EnsureEditorHooksRegistered();
	static void UnregisterEditorHooks();
	static void HandleObjectPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent& PropertyChangedEvent);
	static void HandlePIEEnded(UGameInstance* EndedGameInstance);

	static FDelegateHandle ObjectPropertyChangedHandle;
	static FDelegateHandle PIEEndedHandle;
#endif

	static FGWM_FeatureConfig CachedActiveConfig;
	static FGWM_FeatureConfig RuntimeOverrideConfig;
	static TWeakObjectPtr<const UGWM_ConfigDataAsset> RuntimeOverrideAsset;
	static bool bHasRuntimeConfigOverride;
	static bool bActiveConfigCacheInitialized;
};

/**
 * RAII 作用域配置覆写守卫（适用于自动化测试与临时运行期切换，析构自动恢复原配置状态，防止跨测试/跨 PIE 污染）
 */
struct FGWM_ScopedFeatureConfigOverride
{
	explicit FGWM_ScopedFeatureConfigOverride(const FGWM_FeatureConfig& InConfig)
		: bHadPreviousOverride(UGWM_MapSettings::HasRuntimeConfigOverride())
		, PreviousConfig(UGWM_MapSettings::GetActiveConfig())
	{
		UGWM_MapSettings::SetRuntimeFeatureConfigOverride(InConfig);
	}

	explicit FGWM_ScopedFeatureConfigOverride(const UGWM_ConfigDataAsset* InAsset)
		: bHadPreviousOverride(UGWM_MapSettings::HasRuntimeConfigOverride())
		, PreviousConfig(UGWM_MapSettings::GetActiveConfig())
	{
		UGWM_MapSettings::SetRuntimeConfigOverride(InAsset);
	}

	~FGWM_ScopedFeatureConfigOverride()
	{
		if (bHadPreviousOverride)
		{
			UGWM_MapSettings::SetRuntimeFeatureConfigOverride(PreviousConfig);
		}
		else
		{
			UGWM_MapSettings::ClearRuntimeConfigOverride();
		}
	}

	FGWM_ScopedFeatureConfigOverride(const FGWM_ScopedFeatureConfigOverride&) = delete;
	FGWM_ScopedFeatureConfigOverride& operator=(const FGWM_ScopedFeatureConfigOverride&) = delete;

private:
	bool bHadPreviousOverride = false;
	FGWM_FeatureConfig PreviousConfig;
};
