// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Settings/UDSC_ConfigDataAsset.h"
#include "UObject/StrongObjectPtr.h"
#include "UDSC_DeveloperSettings.generated.h"

class UWorld;

/**
 * UDSController 插件全局设置中枢 (统一注册至 Project Settings -> Plugins -> UDS Controller)
 * 采用 UDeveloperSettings + UPrimaryDataAsset 双核配置架构。
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="UDS Controller"))
class UDSCONTROLLER_API UUDSC_DeveloperSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUDSC_DeveloperSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("UDSController"); }

	virtual void PostInitProperties() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** 可选的预设数据资产覆盖（若指定并成功加载，则 GetActiveConfig() 优先返回该资产配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="00_Preset", meta=(DisplayName="Override Config Preset Asset"))
	TSoftObjectPtr<UUDSC_ConfigDataAsset> OverrideConfigAsset;

	/** 默认内联功能开关与全局环境参数配置 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Settings", meta=(ShowOnlyInnerProperties))
	FUDSC_FeatureConfig DefaultConfig;

	static const UUDSC_DeveloperSettings* Get() { return GetDefault<UUDSC_DeveloperSettings>(); }

	UFUNCTION(BlueprintPure, Category="UDSController|Settings")
	static const FUDSC_FeatureConfig& GetActiveConfig();

	/** Returns the active config for a specific world (checks world-scoped override first, then global GetActiveConfig()). */
	UFUNCTION(BlueprintPure, Category="UDSController|Settings", meta=(WorldContext="WorldContextObject"))
	static const FUDSC_FeatureConfig& GetActiveConfigForWorld(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	static void SetRuntimeConfigOverride(const UUDSC_ConfigDataAsset* InPresetAsset);

	static void SetRuntimeFeatureConfigOverride(const FUDSC_FeatureConfig& InConfig);

	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	static void ClearRuntimeConfigOverride();

	/** Sets a world-scoped preset override isolated from other PIE worlds. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Settings", meta=(WorldContext="WorldContextObject"))
	static void SetWorldRuntimeConfigOverride(const UObject* WorldContextObject, const UUDSC_ConfigDataAsset* InPresetAsset);

	/** Sets a world-scoped struct override isolated from other PIE worlds. */
	static void SetWorldRuntimeFeatureConfigOverride(const UObject* WorldContextObject, const FUDSC_FeatureConfig& InConfig);

	/** Clears any world-scoped runtime override for the given world. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Settings", meta=(WorldContext="WorldContextObject"))
	static void ClearWorldRuntimeConfigOverride(const UObject* WorldContextObject);

	/** Releases all strongly-held runtime override references (called on module shutdown). */
	static void ShutdownRuntimeOverrides();

	void RefreshCachedConfig() const;

	const UUDSC_CalendarConfigAsset* GetCalendarConfigAsset() const { return GetActiveConfig().LoadCalendarConfigAsset(); }
	const UUDSC_ClimateProfileAsset* GetClimateProfileAsset() const { return GetActiveConfig().LoadClimateProfileAsset(); }
	const UUDSC_SkyWeatherProfile* GetDefaultSkyWeatherProfileAsset() const { return GetActiveConfig().LoadDefaultSkyWeatherProfile(); }

private:
	struct FWorldRuntimeOverride
	{
		TStrongObjectPtr<const UUDSC_ConfigDataAsset> AssetOverride;
		TOptional<FUDSC_FeatureConfig> StructOverride;
	};

	static const UWorld* ResolveWorldFromContext(const UObject* WorldContextObject);
	static void PruneStaleWorldOverrides();

	UPROPERTY(Transient)
	mutable TObjectPtr<const UUDSC_ConfigDataAsset> CachedOverrideAsset = nullptr;

	mutable FSoftObjectPath CachedOverrideAssetPath;
	mutable bool bHasAttemptedOverrideLoad = false;

	static TStrongObjectPtr<const UUDSC_ConfigDataAsset> RuntimeOverrideAsset;
	static TOptional<FUDSC_FeatureConfig> RuntimeOverrideStruct;
	static TMap<TWeakObjectPtr<const UWorld>, FWorldRuntimeOverride> WorldRuntimeOverrides;
};
