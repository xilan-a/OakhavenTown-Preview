// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UDSC_UserSettings.generated.h"

/** 玩家画质预设。只影响画质相关项（粒子、体积雾、粒子碰撞、地表效果），不动无障碍和云速。 */
UENUM(BlueprintType)
enum class EUDSC_WeatherQualityPreset : uint8
{
	Low    UMETA(DisplayName="低", ToolTip="最省性能：关闭体积雾，粒子减半以上，不计算粒子碰撞。"),
	Medium UMETA(DisplayName="中", ToolTip="均衡：体积雾开启但偏淡，粒子 65%，低质量粒子碰撞。"),
	High   UMETA(DisplayName="高", ToolTip="推荐：体积雾和粒子全开，高质量粒子碰撞。"),
	Epic   UMETA(DisplayName="极致", ToolTip="画面最佳：体积雾加浓，粒子全开，高质量粒子碰撞。"),
	Custom UMETA(DisplayName="自定义", ToolTip="手动调整过高级设置，与任何预设都不完全一致。")
};

/**
 * Client-local user-facing graphics, accessibility, and camera thermal visual feedback settings
 * for Ultra Dynamic Sky & Weather. Saved exclusively to GameUserSettings.ini so local graphics
 * changes never pollute Game.ini or override server-authoritative gameplay/thermal balance.
 */
UCLASS(Config=GameUserSettings, meta=(DisplayName="UDS Controller Settings"))
class UDSCONTROLLER_API UUDSC_UserSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUDSC_UserSettings();

	static const UUDSC_UserSettings* Get();

	virtual FName GetCategoryName() const override { return TEXT("Game"); }
	virtual FName GetSectionName() const override { return TEXT("UDS Controller Settings"); }

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	virtual void PostInitProperties() override;

	/** Clamps and validates all setting ranges to prevent invalid or out-of-spec configurations. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	void ValidateAndClampSettings();

	/** Validates/clamps and saves user-local settings to GameUserSettings.ini (never Game.ini). */
	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	void SaveUserSettings();

	/** 把预设对应的画质项写入本设置（不保存、不应用到关卡，调用方负责）。Custom 不做任何事。 */
	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	void ApplyQualityPreset(EUDSC_WeatherQualityPreset Preset);

	/** 根据当前画质项判断最接近哪个预设；与任何预设都不一致时返回 Custom。 */
	UFUNCTION(BlueprintPure, Category="UDSController|Settings")
	EUDSC_WeatherQualityPreset DetectCurrentPreset() const;

	/** 与 DetectCurrentPreset 相同的判断，但直接用传入的数值（供设置界面在尚未写入设置前使用）。 */
	UFUNCTION(BlueprintPure, Category="UDSController|Settings")
	static EUDSC_WeatherQualityPreset DetectPresetFromValues(float InParticleDensity, bool bInVolumetricFog, float InFogIntensity, int32 InCollisionQuality, bool bInMaterialEffects);

	/** 预设的一句话说明，显示在设置界面里。 */
	UFUNCTION(BlueprintPure, Category="UDSController|Settings")
	static FText GetQualityPresetSummary(EUDSC_WeatherQualityPreset Preset);
	/** Returns effective lightning flash intensity scaling, dampening flashes when photosensitive protection is active. */
	UFUNCTION(BlueprintPure, Category="UDSController|Settings")
	float GetEffectiveLightningFlashScale(float BaseIntensity = 1.0f) const;

public:
	/** Scale weather particle density (rain, snow, dust) [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Scalability", meta=(DisplayName="粒子密度", ToolTip="雨、雪、沙尘粒子的数量比例，越低越省性能。", UIMin=0.0, UIMax=1.0, UDSCHintLow="稀疏", UDSCHintHigh="密集", ClampMin=0.0, ClampMax=1.0))
	float ParticleDensityScale = 1.0f;

	/** User toggle for volumetric fog rendering. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Scalability", meta=(DisplayName="体积雾", ToolTip="开启光柱和雾体积效果，关闭可明显提升性能。"))
	bool bEnableVolumetricFog = true;

	/** Volumetric fog density multiplier [0.0, 2.0]. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Scalability", meta=(DisplayName="体积雾浓度倍率", ToolTip="在天气设定的基础上再乘以这个倍率。", UDSCHintLow="更通透", UDSCHintHigh="更浓", UDSCUnit="x", ClampMin=0.0, ClampMax=2.0))
	float VolumetricFogIntensity = 1.0f;

	/** Cloud animation speed multiplier [0.0, 5.0]. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Scalability", meta=(DisplayName="云速倍率", ToolTip="云飘动速度的整体倍率，1 为设计值。", UIMin=0.0, UIMax=2.0, UDSCHintLow="静止", UDSCHintHigh="加速", UDSCUnit="x", ClampMin=0.0, ClampMax=5.0))
	float CloudSpeedScale = 1.0f;

	/** Photosensitive protection: dampens lightning flash intensity by at least 90%. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Accessibility", meta=(DisplayName="减少闪电闪光", ToolTip="光敏保护：把闪电亮度压低到不足原来的十分之一。"))
	bool bReduceLightningFlashes = false;

	/** Screen shake intensity multiplier for thunder and high wind [0.0, 2.0]. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Accessibility", meta=(DisplayName="镜头晃动强度", ToolTip="雷声和大风引起的镜头晃动程度，0 为关闭。", UDSCHintLow="无", UDSCHintHigh="强烈", UDSCUnit="x", ClampMin=0.0, ClampMax=2.0))
	float ScreenShakeScale = 1.0f;

	/** Toggle for surface material weather effects (wetness, snow, dust). */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Surface", meta=(DisplayName="地表天气效果", ToolTip="地面的潮湿、积雪、积尘表现，关闭后地面不随天气变化。"))
	bool bEnableMaterialWeatherEffects = true;

	/** Surface material wetness multiplier [0.0, 2.0]. */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Surface", meta=(DisplayName="地面湿润程度", ToolTip="下雨时地面显得多湿，1 为设计值。", UDSCHintLow="偏干", UDSCHintHigh="更湿", UDSCUnit="x", ClampMin=0.0, ClampMax=2.0))
	float MaterialWetnessIntensity = 1.0f;

	/** Toggle for player camera temperature visual effects (screen frost and heat shimmer). */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Camera", meta=(DisplayName="体温画面效果", ToolTip="过冷过热时镜头出现结霜或热浪扭曲。"))
	bool bEnableTemperatureVisualEffects = true;

	/** Weather particle collision quality (0 = Off, 1 = Low, 2 = High). */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Scalability", meta=(DisplayName="粒子碰撞质量", ToolTip="0 关闭，1 低，2 高；雨雪粒子是否会打在物体上。", ClampMin=0, ClampMax=2))
	int32 CollisionQuality = 2;

	// ============================================================================
	// Camera: 客户端本地镜头冷热反馈上限（服务端权威热力学参数位于 FUDSC_FeatureConfig）
	// ============================================================================

	/** 寒冷热压迫对本地镜头边缘结霜的最大强度贡献 [0, 1]。 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Camera", meta=(DisplayName="镜头结霜最大贡献", ClampMin=0.0, ClampMax=1.0))
	float MaxThermalScreenFrostContribution = 0.35f;

	/** 高温热压迫对本地镜头热浪扭曲的最大强度贡献 [0, 1]。 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadWrite, Category="Camera", meta=(DisplayName="镜头热浪最大贡献", ClampMin=0.0, ClampMax=1.0))
	float MaxThermalHeatDistortionContribution = 0.12f;
};
