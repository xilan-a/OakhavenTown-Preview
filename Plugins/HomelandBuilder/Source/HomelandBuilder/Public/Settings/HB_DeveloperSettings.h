// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/HB_ConfigDataAsset.h"
#include "HB_DeveloperSettings.generated.h"

/**
 * HomelandBuilder 插件全局设置中枢 (统一注册至 Project Settings -> Plugins -> Homeland Builder)
 * 采用 UDeveloperSettings + UPrimaryDataAsset 双核配置架构，统一管控自由建造 (HB)、农耕 (HBF) 与模板建造 (HBT)。
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Homeland Builder"))
class HOMELANDBUILDER_API UHB_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UHB_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("HomelandBuilder"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产中的配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="00_Preset", meta=(DisplayName="Override Config Preset Asset"))
	TSoftObjectPtr<UHB_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局参数配置（无需创建资产即可在 Project Settings -> Plugins -> Homeland Builder 中直接调节） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Settings", meta=(ShowOnlyInnerProperties))
	FHB_FeatureConfig DefaultConfig;

	/** 全局快速访问入口 */
	static const UHB_DeveloperSettings* Get() { return GetDefault<UHB_DeveloperSettings>(); }

	/** 获取当前生效的完整配置（优先级：per-GI 运行时覆盖 > 全局运行时覆盖 > OverrideConfigAsset 预设资产 > DefaultConfig 内联配置） */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Settings", meta=(WorldContext="WorldContextObject"))
	static const FHB_FeatureConfig& GetActiveConfig(const UObject* WorldContextObject = nullptr);

	/** 在运行时动态绑定预设资产覆盖（传 nullptr 恢复默认 Settings 配置；传入 WorldContextObject 时按 UGameInstance 隔离） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Settings", meta=(WorldContext="WorldContextObject"))
	static void SetRuntimeConfigOverride(const UHB_ConfigDataAsset* InPresetAsset, const UObject* WorldContextObject = nullptr);

	/** 在运行时或自动化测试中直接注入自定义配置结构覆盖（传入 WorldContextObject 时按 UGameInstance 隔离） */
	static void SetRuntimeFeatureConfigOverride(const FHB_FeatureConfig& InConfig, const UObject* WorldContextObject = nullptr);

	/** 清除运行时覆盖，恢复使用 DeveloperSettings 配置（传入 WorldContextObject 时仅清除对应 UGameInstance 覆盖） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Settings", meta=(WorldContext="WorldContextObject"))
	static void ClearRuntimeConfigOverride(const UObject* WorldContextObject = nullptr);

	/** 刷新预设覆盖资产缓存 */
	void RefreshCachedConfig() const;

private:
	UPROPERTY(Transient)
	mutable TObjectPtr<const UHB_ConfigDataAsset> CachedOverrideAsset = nullptr;

	/** 失败加载锁存路径，避免损坏的 OverrideConfigAsset 在热路径反复调用 LoadSynchronous() */
	mutable FSoftObjectPath FailedOverrideAssetPath;

	static TWeakObjectPtr<const UHB_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FHB_FeatureConfig> RuntimeOverrideStruct;
};
