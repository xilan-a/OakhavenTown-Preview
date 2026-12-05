// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/NI_ConfigDataAsset.h"
#include "NI_DeveloperSettings.generated.h"

/**
 * NormalInventory 全局插件设置（UDeveloperSettings 核）
 * 自动注册至 Project Settings -> Plugins -> Normal Inventory。
 *
 * 配置解析优先级：
 * 1. 运行时测试/玩法临时覆盖（SetRuntimeConfigOverride / SetRuntimeFeatureConfigOverride）
 * 2. OverrideConfigAsset（若指定了外部 UNI_ConfigDataAsset 预设资产）
 * 3. DefaultConfig（当前 Project Settings 面板中直接编辑并保存在 DefaultGame.ini 的内联配置）
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Normal Inventory"))
class NORMALINVENTORY_API UNI_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UNI_DeveloperSettings();

	//~ Begin UDeveloperSettings Interface
	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("NormalInventory"); }
	//~ End UDeveloperSettings Interface

	//~ Begin UObject Interface
	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	//~ End UObject Interface

	/**
	 * 可选的外部预设数据资产（UNI_ConfigDataAsset）。
	 * 若指定，GetActiveConfig() 优先返回该资产内的配置；若置空，则回退使用下方 DefaultConfig。
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_Preset",
		meta = (ToolTip = "可选的外部预设数据资产。若指定则优先使用该 DataAsset 中的配置；若置空则回退使用下方内联 DefaultConfig。"))
	TSoftObjectPtr<UNI_ConfigDataAsset> OverrideConfigAsset;

	/**
	 * 默认内联配置（直接保存在 DefaultGame.ini 中，未指定 OverrideConfigAsset 时生效）。
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "NormalInventory",
		meta = (ShowOnlyInnerProperties))
	FNI_FeatureConfig DefaultConfig;

	/** 获取只读 CDO 设置单例 */
	static const UNI_DeveloperSettings* Get();

	/** 获取可写 CDO 设置单例（供运行时测试或编辑器工具修改） */
	static UNI_DeveloperSettings* GetMutable();

	/**
	 * 零分配热路径读取当前生效的全局配置：
	 * 优先级：RuntimeOverride > OverrideConfigAsset > DefaultConfig
	 */
	static const FNI_FeatureConfig& GetActiveConfig();

	/** 实例级解析当前生效的配置 */
	const FNI_FeatureConfig& ResolveActiveConfig() const;

	/** 注入运行时 DataAsset 覆盖（用于自动化测试或特殊模式切换） */
	void SetRuntimeConfigOverride(const UNI_ConfigDataAsset* InOverrideAsset);

	/** 注入运行时结构体覆盖（用于自动化测试或动态玩法规则覆盖） */
	void SetRuntimeFeatureConfigOverride(const FNI_FeatureConfig& InOverrideConfig);

	/** 清除所有运行时配置覆盖，恢复使用 OverrideConfigAsset 或 DefaultConfig */
	UFUNCTION(BlueprintCallable, Category = "NormalInventory|Settings")
	void ClearRuntimeConfigOverride();

	/** 当前是否处于运行时覆盖状态 */
	UFUNCTION(BlueprintPure, Category = "NormalInventory|Settings")
	bool HasRuntimeConfigOverride() const;

	/** 重新加载并缓存 OverrideConfigAsset */
	void RefreshCachedOverrideAsset() const;

private:
	UPROPERTY(Transient)
	mutable TObjectPtr<const UNI_ConfigDataAsset> CachedOverrideAsset = nullptr;

	mutable FSoftObjectPath CachedOverrideAssetPath;
	mutable bool bOverrideLoadAttempted = false;

	UPROPERTY(Transient)
	TObjectPtr<const UNI_ConfigDataAsset> RuntimeOverrideAsset = nullptr;

	mutable FNI_FeatureConfig RuntimeOverrideConfig;
	bool bHasRuntimeStructOverride = false;
};

using UNI_InventorySettings = UNI_DeveloperSettings;
