// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CCB_FeelProfile.generated.h"

class UNiagaraSystem;
class USoundBase;
class UStaticMesh;
class UMaterialInterface;

/**
 * 表现事件消费角色
 */
UENUM(BlueprintType)
enum class ECCB_PresentationRole : uint8
{
	Owner UMETA(DisplayName = "Owner (Local First-Person)"),
	Remote UMETA(DisplayName = "Remote (Simulated Proxy Third-Person)"),
	DedicatedServer UMETA(DisplayName = "Dedicated Server (Skip Presentation)")
};

/**
 * 武器声学与视觉量感分类（用于分层音频瞬态厚度与特效口径匹配）
 */
UENUM(BlueprintType)
enum class ECCB_WeaponAcousticArchetype : uint8
{
	AssaultRifle,
	SubmachineGun,
	HeavyMachineGun,
	Pistol,
	Shotgun,
	SniperRifle,
	RocketLauncher,
	Melee
};

/**
 * 曳光表现参数 (R21: 纯表现装饰)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TracerVisualSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer")
	bool bEnableTracers = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer", meta = (ClampMin = "1"))
	int32 TracerFrequency = 1; // 1 = 每发, 3 = 每3发一发曳光

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer", meta = (ClampMin = "1000.0"))
	float TracerSpeed = 48000.0f; // cm/s

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer", meta = (ClampMin = "10.0"))
	float TracerLength = 260.0f; // cm

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer", meta = (ClampMin = "0.2", ClampMax = "12.0"))
	float TracerThickness = 1.8f; // cm

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer")
	FLinearColor TracerColor = FLinearColor(1.0f, 0.78f, 0.28f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<UNiagaraSystem> TracerVFX;
};

/**
 * 枪口瞬态动态点光源配置（消音器激活时自动抑制）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MuzzleLightSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MuzzleLight")
	bool bEnableMuzzlePointLight = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MuzzleLight")
	FLinearColor LightColor = FLinearColor(1.0f, 0.62f, 0.22f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MuzzleLight", meta = (ClampMin = "0.0", ClampMax = "25000.0"))
	float LightIntensity = 3200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MuzzleLight", meta = (ClampMin = "20.0", ClampMax = "2000.0"))
	float LightRadius = 380.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MuzzleLight", meta = (ClampMin = "0.01", ClampMax = "0.25"))
	float LightDurationSeconds = 0.038f;
};

/**
 * 枪口焰与抛壳表现
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MuzzleAndEjectionSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle", meta = (ClampMin = "0.0"))
	float MuzzleFlashScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle", meta = (ClampMin = "0.01"))
	float MuzzleFlashDuration = 0.045f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<UNiagaraSystem> MuzzleFlashVFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<UNiagaraSystem> SuppressedSmokeVFX;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle")
	FCCB_MuzzleLightSettings DynamicLight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ejection")
	bool bEnableShellEjection = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ejection")
	FVector EjectionVelocity = FVector(-25.0f, 210.0f, 145.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ejection", meta = (ClampMin = "0.0", ClampMax = "60.0"))
	float EjectionSpread = 14.0f; // 随机发散角度 (度)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ejection", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float ShellScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ejection", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<UStaticMesh> ShellMesh;
};

/**
 * 开火、战术操作与命中确认分层音频配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponAudioLayers
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Archetype")
	ECCB_WeaponAcousticArchetype AcousticArchetype = ECCB_WeaponAcousticArchetype::AssaultRifle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Archetype", meta = (ClampMin = "0.4", ClampMax = "2.2"))
	float CaliberPitchMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Archetype", meta = (ClampMin = "0.1", ClampMax = "2.5"))
	float CaliberVolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> CloseFireSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> MechanicalLayerSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> DistantFireSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> TailSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> SilencedFireSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Fire", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> DryFireSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> MagOutSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> MagInSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> BoltRackSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> ShellInsertSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> FireModeSwitchSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> AimInSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> AimOutSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> ShellBounceSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|Handling", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> BulletWhizSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|HitConfirm", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> HitNormalSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|HitConfirm", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> HitArmorSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|HitConfirm", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> HitArmorBreakSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|HitConfirm", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> HitHeadshotSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio|HitConfirm", meta = (AssetBundles = "Game"))
	TSoftObjectPtr<USoundBase> HitKillConfirmSound;
};

/**
 * COD TPS 第三人称越肩机位动态过渡配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TPSCameraStanceSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera", meta = (ClampMin = "60.0", ClampMax = "500.0"))
	float HipTargetArmLength = 245.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera", meta = (ClampMin = "50.0", ClampMax = "400.0"))
	float AimedTargetArmLength = 152.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera", meta = (ClampMin = "80.0", ClampMax = "550.0"))
	float SprintTargetArmLength = 272.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera")
	FVector HipSocketOffset = FVector(0.0f, 48.0f, 24.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera")
	FVector AimedSocketOffset = FVector(0.0f, 56.0f, 20.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera")
	FVector CrouchSocketOffsetDelta = FVector(0.0f, 0.0f, -22.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float SprintFieldOfViewBonusDegrees = 6.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TPSCamera", meta = (ClampMin = "1.0", ClampMax = "40.0"))
	float StanceTransitionInterpSpeed = 14.0f;
};

/**
 * 屏幕后处理与开火瞬态视觉冲击参数（仅本地主控相机生效）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ScreenFeelSettings
{
	GENERATED_BODY()

	/** 单发边缘色差脉冲强度 (SceneFringeIntensity) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float PerShotChromaticPulse = 0.45f;

	/** 单发微暗角脉冲强度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float PerShotVignettePulse = 0.06f;

	/** 单发高频微震倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float PerShotMicroShakeScale = 1.0f;

	/** ADS 举镜聚焦周边暗角强度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "0.6"))
	float AimEdgeVignetteIntensity = 0.18f;

	/** 近失压制满值暗角强度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "0.8"))
	float SuppressionMaxVignette = 0.42f;

	/** 近失压制满值去饱和度比例 (0=原色, 0.4=降低40%饱和度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX", meta = (ClampMin = "0.0", ClampMax = "0.8"))
	float SuppressionDesaturation = 0.28f;
};

/**
 * 镜头手感与抖动 (ViewKick / FOV Kick / 落地回弹)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ViewKickVisualSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick")
	float FovKickDegrees = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick")
	float FovRecoverySpeed = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick")
	float LandingDipZ = 5.5f; // 落地视口下沉幅度 (cm)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick")
	float LandingRecoverySpeed = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick")
	float WeaponSwayScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ViewKick", meta = (ClampMin = "0.0", ClampMax = "5.0"))
	float CameraRollKickDegrees = 0.75f;
};

/**
 * 命中停顿参数 (严格遵循 R19 铁律: 仅缩放本地蒙太奇速率，时长不得超过 0.08s)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_HitStopSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop")
	bool bEnableHitStop = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop")
	float PlayRateScale = 0.1f; // 击中瞬间播放速率

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop")
	float DurationSeconds = 0.05f; // 最大硬上限 0.08s
};

/**
 * 第一人称视口模型程序化位移与旋转输出 (供动画蓝图或相机消费)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ViewModelOffsets
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Offsets")
	FVector LocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Offsets")
	FRotator RotationOffset = FRotator::ZeroRotator;
};

/**
 * 武器级手感与表现配置数据资产 (可挂载在 Archetype 或 WeaponDefinition 上)
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_FeelProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_FeelProfile();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracer")
	FCCB_TracerVisualSettings TracerSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muzzle")
	FCCB_MuzzleAndEjectionSettings MuzzleSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Audio")
	FCCB_WeaponAudioLayers AudioLayers;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FCCB_ViewKickVisualSettings ViewKickSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FCCB_TPSCameraStanceSettings TPSCameraSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ScreenFX")
	FCCB_ScreenFeelSettings ScreenSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HitStop")
	FCCB_HitStopSettings HitStopSettings;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("CCB_FeelProfile"), GetFName());
	}

	/** 按武器分类标签写入 COD 标定级声学、抖动、越肩机位与特效参数 */
	void ApplyCaliberDefaults(const FGameplayTag& WeaponCategoryTag);

	/** 解析指定武器标签的常驻兜底 FeelProfile（零每帧分配，退出时自动清理） */
	static const UCCB_FeelProfile* GetFallbackProfileForTag(const FGameplayTag& WeaponCategoryTag);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
