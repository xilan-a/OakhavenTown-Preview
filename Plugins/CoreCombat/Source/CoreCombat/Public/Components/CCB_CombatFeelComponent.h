// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Camera/CCB_CameraFeedbackReceiver.h"
#include "Data/CCB_FeelProfile.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_CombatFeelComponent.generated.h"

class UCCB_CombatComponent;
class UCCB_SuppressionComponent;
class UCCB_WeaponDefinition;
class USpringArmComponent;
class UCameraComponent;
class UMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UAnimInstance;
class UAnimMontage;

/**
 * 屏幕中心受击方位圆弧指示条目（保存世界空间伤害来源坐标，转动镜头时实时重算屏幕方位角）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DirectionalDamageEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	FVector WorldOrigin = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	float NormalizedIntensity = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	float ElapsedSeconds = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	float DurationSeconds = 1.65f;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	bool bArmorAbsorbed = false;

	UPROPERTY(BlueprintReadOnly, Category="CoreCombat|Feel")
	bool bShieldBroken = false;

	float GetRemainingAlpha() const
	{
		return FMath::Clamp(1.0f - (ElapsedSeconds / FMath::Max(DurationSeconds, 0.05f)), 0.0f, 1.0f);
	}
};

/**
 * CoreCombat 对标 COD 级第三人称/第一人称双模枪械使用体感组件（挂载于任意 Pawn/Character）
 * 职责闭环：
 * 1. 实现 ICCB_CameraFeedbackReceiver：二阶阻尼镜头平移+三轴旋转弹簧、Roll 扭转、FOV Kick、落地沉降与步态摇摆；
 * 2. COD TPS 动态越肩机位：腰射 / ADS 举镜推近 / 冲刺拉远 / 蹲伏下潜 / [X] 左右切肩，兼容第一人称零臂长模式；
 * 3. 枪模 6-DOF 物理后坐 (GunKick) + 呼吸/移动摆动叠加，零累积漂移 + 重机枪枪管过热赤红辉光；
 * 4. 本地相机后处理驱动：ADS 边缘聚焦暗角、开火瞬态色差脉冲、近失压制失焦去饱和、受击闪红与残血脉动；
 * 5. 自动桥接 UCCB_ProceduralFeelAudioBank 与 UCCB_BallisticVFXSubsystem（开火声光、抛壳、曳光、换弹三段拟音、受击火花）。
 */
UCLASS(ClassGroup=(CoreCombat), meta=(BlueprintSpawnableComponent))
class CORECOMBAT_API UCCB_CombatFeelComponent : public UActorComponent, public ICCB_CameraFeedbackReceiver
{
	GENERATED_BODY()

public:
	UCCB_CombatFeelComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- ICCB_CameraFeedbackReceiver ---
	virtual void ReceiveCombatCameraImpulse_Implementation(const FCCB_CameraImpulseData& Impulse) override;

	/** 切换第三人称越肩左右侧（+1.0 右肩 / -1.0 左肩） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Camera")
	void ToggleShoulderSide();

	UFUNCTION(BlueprintPure, Category="CoreCombat|Feel|Camera")
	float GetShoulderSideSign() const { return TargetShoulderSign; }

	/** 同步第一人称 / 第三人称模式（第一人称下自动收起越肩弹簧臂并放大枪模摆动精度） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Camera")
	void SetFirstPersonViewMode(bool bInFirstPerson);

	UFUNCTION(BlueprintPure, Category="CoreCombat|Feel|Camera")
	bool IsFirstPersonViewMode() const { return bFirstPersonMode; }

	/** 由宿主角色注入受击事件（驱动受击方位圆弧、屏幕色差震动与护甲破碎表现） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Damage")
	void NotifyIncomingDamage(float DamageAmount, FVector WorldDamageOrigin, bool bArmorHit, bool bShieldBroken);

	/** 由宿主角色注入当前生命与护盾归一化比例（驱动残血危机心跳暗角脉动） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Vitals")
	void SetVitalsNormalized(float InHealthPct, float InShieldPct);

	/** 由宿主注入武器热量比例 [0..1]（驱动枪管赤红发光与过热白烟） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Weapon")
	void SetWeaponHeatNormalized(float InHeatAlpha, bool bInOverheated);

	/** 解析武器真实枪口与抛壳窗世界变换（无视差曳光起点） */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Feel|Weapon")
	void ResolveWeaponMuzzleAndEjection(FVector& OutMuzzleLoc, FRotator& OutMuzzleRot, FVector& OutEjectionLoc) const;

	/** 获取当前活跃的受击方位指示列表（供 HUD 绘制环绕准星圆弧） */
	const TArray<FCCB_DirectionalDamageEntry>& GetActiveDamageIndicators() const { return ActiveDamageIndicators; }

	/** 纯函数：计算世界空间伤害源相对于观察者水平视线的方位角（0=正前方, +90=右侧, -90=左侧, ±180=正后方） */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Feel|Math")
	static float ComputeDamageAzimuthDegrees(const FVector& ViewerLocation, const FRotator& ViewerRotation, const FVector& DamageOrigin);

	/** 解析当前装备武器的有效 FeelProfile（永不返回空指针） */
	const UCCB_FeelProfile* ResolveActiveFeelProfile() const;

	/** 触发近战命中停顿（严格遵循 R19：仅缩放可视骨骼当前蒙太奇速率，时长 <= 0.08s 并通过定时器恢复） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|HitStop")
	void TriggerMeleeHitStop(const UCCB_FeelProfile* ProfileOverride = nullptr);

	/** 由防御多播触发格挡/弹反/破防体感反馈（镜头冲击、格挡火花音效与完美弹反短帧停顿） */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Feel|Defense")
	void NotifyGuardFeedback(bool bPerfectParry, bool bGuardBroken);

	/** 测试与诊断访问器 */
	FVector GetCurrentCameraSpringTranslation() const { return SpringTranslation; }
	FRotator GetCurrentCameraSpringRotation() const { return SpringRotation; }
	float GetCurrentFovKickOffset() const { return SpringFovOffset; }
	float GetCurrentPostProcessVignette() const { return LastAppliedVignette; }
	float GetCurrentPostProcessChromatic() const { return LastAppliedChromatic; }

	/** 基础腰射垂直/水平基准 FOV */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Feel|Camera", meta=(ClampMin="60.0", ClampMax="130.0"))
	float BaseHipFieldOfView = 90.0f;

	/** 是否由本组件接管 FollowCamera 的 FieldOfView 计算 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Feel|Camera")
	bool bDriveCameraFieldOfView = true;

	/** 是否由本组件接管第三人称 USpringArmComponent 动态越肩过渡 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Feel|Camera")
	bool bDriveTPSCameraStance = true;

	/** 第一人称站立时弹簧臂插槽偏移 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Feel|Camera")
	FVector FirstPersonStandSocketOffset = FVector(10.0f, 0.0f, 65.0f);

	/** 第一人称蹲伏时弹簧臂插槽偏移 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Feel|Camera")
	FVector FirstPersonCrouchSocketOffset = FVector(10.0f, 0.0f, 42.0f);

private:
	void DiscoverOwnerComponents();
	void CaptureCameraBaseline(UCameraComponent* Cam);
	void RestoreCameraPostProcess();
	void RestoreCameraBaseline();
	void RestoreWeaponMeshTransform();
	void RestoreWeaponHeatMaterial();
	void RestoreMeleeHitStop();
	UMeshComponent* ResolveActiveWeaponMesh() const;

	void HandleCosmeticShotFired(const FCCB_AttackContext& Context, const FCCB_AttackResult& Result, bool bIsLocalPredicted);

	UFUNCTION()
	void HandleAttackImpact(const FCCB_AttackResult& Result);

	UFUNCTION()
	void HandleDryFire();

	UFUNCTION()
	void HandleFireModeSwitched(FGameplayTag NewFireModeTag);

	UFUNCTION()
	void HandleWeaponChanged(UCCB_WeaponDefinition* NewWeapon);

	UFUNCTION()
	void HandleWeaponActionStateChanged(ECCB_WeaponActionState NewState);

	UFUNCTION()
	void HandleSuppressionChanged(float SuppressionAlpha, bool bSuppressed);

	void StepCameraSprings(float DeltaTime, const UCCB_FeelProfile* Profile);
	void StepTPSCameraStanceAndFOV(float DeltaTime, const UCCB_FeelProfile* Profile);
	void StepWeaponMeshKickAndHeat(float DeltaTime, const UCCB_FeelProfile* Profile);
	void StepReloadAndAimFoley(float DeltaTime, const UCCB_FeelProfile* Profile);
	void StepScreenPostProcess(float DeltaTime, const UCCB_FeelProfile* Profile);
	void StepDamageIndicators(float DeltaTime);

	TWeakObjectPtr<UCCB_CombatComponent> CachedCombatComp;
	TWeakObjectPtr<UCCB_SuppressionComponent> CachedSuppressionComp;
	TWeakObjectPtr<USpringArmComponent> CachedSpringArm;
	TWeakObjectPtr<UCameraComponent> CachedCamera;
	mutable TWeakObjectPtr<UMeshComponent> LastAppliedWeaponMesh;

	FDelegateHandle CosmeticShotHandle;

	// --- 二阶欠阻尼镜头弹簧状态 ---
	FVector SpringTranslation = FVector::ZeroVector;
	FVector SpringTranslationVel = FVector::ZeroVector;
	FVector SpringRotationVec = FVector::ZeroVector; // X=Roll, Y=Pitch, Z=Yaw
	FVector SpringRotationVel = FVector::ZeroVector;
	FRotator SpringRotation = FRotator::ZeroRotator;
	float SpringFovOffset = 0.0f;
	float SpringFovVel = 0.0f;
	float ActiveSpringFreqHz = 18.0f;
	float ActiveSpringDamping = 0.62f;

	// --- 落地沉降与步态时钟 ---
	bool bWasAirborneLastFrame = false;
	float LastFallingSpeedZ = 0.0f;
	float LandingDipOffsetZ = 0.0f;
	float LandingDipVelZ = 0.0f;
	float WalkBobClock = 0.0f;
	int32 CosmeticShotCounter = 0;

	// --- TPS 越肩姿态 ---
	float TargetShoulderSign = 1.0f;
	float SmoothedShoulderSign = 1.0f;
	bool bFirstPersonMode = false;

	// --- 枪模基准变换与过热追踪（零累积漂移 + 冷却还原原材质） ---
	FVector WeaponBaseRelativeLocation = FVector::ZeroVector;
	FRotator WeaponBaseRelativeRotation = FRotator::ZeroRotator;
	FVector LastWrittenWeaponLocation = FVector::ZeroVector;
	FRotator LastWrittenWeaponRotation = FRotator::ZeroRotator;
	bool bHasCachedWeaponBaseTransform = false;
	float CurrentHeatNormalized = 0.0f;
	bool bWeaponOverheated = false;
	float OverheatSmokeAccum = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WeaponHeatMID = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> OriginalWeaponSlot0Material = nullptr;

	bool bHasSavedOriginalWeaponMaterial = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<UMeshComponent> WeaponHeatBoundMesh;

	// --- 相机基准变换与后处理备份（EndPlay 与静息态完整还原） ---
	bool bHasCapturedCameraBaseline = false;
	FVector CameraBaseRelativeLocation = FVector::ZeroVector;
	FRotator CameraBaseRelativeRotation = FRotator::ZeroRotator;
	float BaselinePostProcessBlendWeight = 1.0f;
	bool bBaselineOverride_VignetteIntensity = false;
	float BaselineVignetteIntensity = 0.4f;
	bool bBaselineOverride_SceneFringeIntensity = false;
	float BaselineSceneFringeIntensity = 0.0f;
	bool bBaselineOverride_ChromaticAberrationStartOffset = false;
	float BaselineChromaticAberrationStartOffset = 0.0f;
	bool bBaselineOverride_ColorSaturation = false;
	FVector4 BaselineColorSaturation = FVector4(1.0, 1.0, 1.0, 1.0);
	bool bBaselineOverride_SceneColorTint = false;
	FLinearColor BaselineSceneColorTint = FLinearColor::White;
	bool bHasCapturedSpringArmBaseline = false;
	bool BaselineSpringArmDoCollisionTest = true;
	float SmoothedBaseFOV = 90.0f;
	bool bHasInitializedSmoothedBaseFOV = false;
	int32 ComponentDiscoveryAttempts = 0;

	// --- 换弹与举镜拟音状态追踪 ---
	bool bWasAimingLastFrame = false;
	bool bReloadFoleyActive = false;
	float LocalReloadElapsedSeconds = 0.0f;
	float LocalReloadEstimatedDuration = 2.0f;
	bool bPlayedMagOutThisReload = false;
	bool bPlayedMagInThisReload = false;
	bool bPlayedBoltRackThisReload = false;
	bool bPerRoundStartComplete = false;
	bool bPlayedPerRoundEndThisReload = false;
	float PerRoundShellTimer = 0.0f;

	// --- 屏幕后处理与受击脉冲状态 ---
	float ShotChromaticPulse = 0.0f;
	float ShotVignettePulse = 0.0f;
	float IncomingDamageFlash = 0.0f;
	float ShieldBreakFlash = 0.0f;
	float CurrentSuppressionAlpha = 0.0f;
	float LastWhizTimestamp = -10.0f;
	float CachedHealthPct = 1.0f;
	float CachedShieldPct = 1.0f;
	float LowHealthPulseClock = 0.0f;
	float LastAppliedVignette = 0.0f;
	float LastAppliedChromatic = 0.0f;

	TArray<FCCB_DirectionalDamageEntry> ActiveDamageIndicators;

	// --- 近战命中停顿状态 (R19) ---
	FTimerHandle HitStopRestoreTimerHandle;
	TWeakObjectPtr<UAnimInstance> HitStopAnimInstance;
	TWeakObjectPtr<UAnimMontage> HitStopMontage;
	float HitStopSavedPlayRate = 1.0f;
	bool bHitStopActive = false;
};
