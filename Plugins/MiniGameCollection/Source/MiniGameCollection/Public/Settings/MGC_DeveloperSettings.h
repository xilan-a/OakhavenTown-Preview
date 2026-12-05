// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/MGC_ConfigDataAsset.h"
#include "MGC_DeveloperSettings.generated.h"

/**
 * MiniGameCollection 插件全局配置中枢（UDeveloperSettings + UPrimaryDataAsset 双轨驱动）。
 * 自动注册至 Project Settings -> Plugins -> MiniGameCollection。
 */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "MiniGame Collection"))
class MINIGAMECOLLECTION_API UMGC_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMGC_DeveloperSettings();

	// ~Begin UDeveloperSettings Interface
	virtual FName GetContainerName() const override { return FName("Project"); }
	virtual FName GetCategoryName() const override { return FName("Plugins"); }
	virtual FName GetSectionName() const override { return FName("MiniGameCollection"); }

#if WITH_EDITOR
	virtual FText GetSectionText() const override;
	virtual FText GetSectionDescription() const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	// ~End UDeveloperSettings Interface

	virtual void PostInitProperties() override;

	/**
	 * 可选：指定外部预设资产（UMGC_ConfigDataAsset）。
	 * 若绑定有效，GetActiveConfig() 优先返回该 DataAsset 内的配置；若为空，则回退使用下方 DefaultConfig。
	 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "00_PresetOverride", meta = (DisplayName = "Override Config DataAsset"))
	TSoftObjectPtr<UMGC_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联配置（直接持久化于 DefaultGame.ini） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "DefaultConfig", meta = (ShowOnlyInnerProperties))
	FMGC_FeatureConfig DefaultConfig;

	/** 获取设置单例 */
	static const UMGC_DeveloperSettings* Get();

	/**
	 * 统一配置访问入口（O(1) 无锁读取）：
	 * 自动判断 OverrideConfigAsset 是否有效，返回当前生效的 FMGC_FeatureConfig。
	 */
	UFUNCTION(BlueprintPure, Category = "MGC|Settings", meta = (DisplayName = "Get MGC Active Config"))
	static const FMGC_FeatureConfig& GetActiveConfig();

	/** 强制刷新缓存的 OverrideConfigAsset（编辑器改值或运行时切换预设后调用） */
	void RefreshActiveConfigCache() const;

	/** 运行时或自动化测试动态注入/清除覆写预设资产 */
	void SetRuntimeOverrideConfigAsset(UMGC_ConfigDataAsset* InAsset) const;

private:
	/** 缓存已加载的覆写资产，避免高频路径重复同步 Load */
	UPROPERTY(Transient)
	mutable TObjectPtr<UMGC_ConfigDataAsset> CachedOverrideAsset = nullptr;

	/** 标记是否已尝试过加载 OverrideConfigAsset，防止软路径指向缺失资产时每帧重复同步 LoadSynchronous */
	mutable bool bOverrideLoadAttempted = false;
};
