// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/CCB_FeelProfile.h"
#include "Types/CCB_CombatTypes.h"
#include "UObject/SoftObjectPath.h"
#include "CCB_BallisticVFXSubsystem.generated.h"

class AActor;
class UStaticMesh;
class UStaticMeshComponent;
class UPointLightComponent;
class UDecalComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
struct FStreamableHandle;

/**
 * CoreCombat 枪口、外弹道曳光、物理抛壳与命中特效对象池子系统（UTickableWorldSubsystem）
 * - DedicatedServer 自动跳过创建，零服务端开销；
 * - 所有网格体、点光源、弹孔贴花均采用固定上限环形对象池复用，高频连射下零 GC 抖动；
 * - 优先消费 /CoreCombat/VFX/ 下的材质与 Niagara 资产，未配置时自动以内置高发光程序化池化图元兜底。
 */
UCLASS()
class CORECOMBAT_API UCCB_BallisticVFXSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UCCB_BallisticVFXSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool IsTickable() const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** 触发开火枪口综合视觉反馈（枪口星芒闪光 + 瞬态动态点光源 + 抛壳） */
	void TriggerWeaponMuzzleAndEjectionFX(
		const FVector& MuzzleLocation,
		const FRotator& MuzzleRotation,
		const FVector& EjectionLocation,
		const UCCB_FeelProfile* FeelProfile,
		bool bSuppressMuzzleFlash,
		AActor* IgnoredActor = nullptr);

	/** 生成从真实枪口插槽飞向落点的无视差高速发光曳光弹 */
	void SpawnBulletTracer(
		const FVector& StartLocation,
		const FVector& EndLocation,
		int32 ShotIndex,
		const UCCB_FeelProfile* FeelProfile);

	/** 生成材质/护甲/弱点感知的落点火花飞溅与场景弹孔贴花 */
	void SpawnImpactFX(
		const FVector& ImpactLocation,
		const FVector& ImpactNormal,
		uint8 SurfaceType,
		bool bCharacterHit,
		bool bArmorHit,
		bool bHeadshot,
		const UCCB_FeelProfile* FeelProfile,
		bool bAllowDecal = true);

	/** 生成枪管过热专用枪口热浪火星（绝不产生悬空弹孔贴花） */
	void SpawnMuzzleHeatSparks(
		const FVector& MuzzleLocation,
		const FVector& UpDirection,
		const UCCB_FeelProfile* FeelProfile = nullptr);

	/** 自动化测试与性能检视查询接口 */
	int32 GetActiveTracerCount() const;
	int32 GetActiveShellCount() const;
	int32 GetActiveMuzzleLightCount() const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FPooledMuzzleFlash
	{
		TWeakObjectPtr<UStaticMeshComponent> AxialCone;
		TWeakObjectPtr<UStaticMeshComponent> CrossFlare;
		TWeakObjectPtr<UMaterialInstanceDynamic> DynamicMat;
		float Elapsed = 0.0f;
		float Duration = 0.045f;
		float BaseScale = 1.0f;
		bool bActive = false;
	};

	struct FPooledMuzzleLight
	{
		TWeakObjectPtr<UPointLightComponent> LightComp;
		float Elapsed = 0.0f;
		float Duration = 0.038f;
		float PeakIntensity = 3200.0f;
		bool bActive = false;
	};

	struct FPooledTracer
	{
		TWeakObjectPtr<UStaticMeshComponent> MeshComp;
		TWeakObjectPtr<UMaterialInstanceDynamic> DynamicMat;
		FVector StartPos = FVector::ZeroVector;
		FVector EndPos = FVector::ZeroVector;
		FVector Direction = FVector::ForwardVector;
		float TotalDistance = 0.0f;
		float TravelledDistance = 0.0f;
		float Speed = 48000.0f;
		float SegmentLength = 260.0f;
		float Thickness = 1.8f;
		bool bActive = false;
	};

	struct FPooledShellCasing
	{
		TWeakObjectPtr<UStaticMeshComponent> MeshComp;
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FRotator AngularVelocity = FRotator::ZeroRotator;
		TWeakObjectPtr<const UCCB_FeelProfile> SourceProfile;
		TWeakObjectPtr<AActor> IgnoredOwner;
		float Elapsed = 0.0f;
		float MaxLifetime = 1.55f;
		int32 BounceCount = 0;
		bool bActive = false;
	};

	struct FPooledImpactSpark
	{
		TWeakObjectPtr<UStaticMeshComponent> MeshComp;
		TWeakObjectPtr<UMaterialInstanceDynamic> DynamicMat;
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Elapsed = 0.0f;
		float Duration = 0.16f;
		float BaseScale = 0.08f;
		bool bActive = false;
	};

	struct FPooledBulletDecal
	{
		TWeakObjectPtr<UDecalComponent> DecalComp;
		float Elapsed = 0.0f;
		float Lifetime = 12.0f;
		bool bActive = false;
	};

	bool EnsurePoolInitialized();
	void HandleWorldBeginTearDown(UWorld* InWorld);
	void DestroyCarrierAndClearPools();
	void RequestAsyncAssetLoad(const FSoftObjectPath& AssetPath);
	void ConfigureGlowMaterial(UMaterialInstanceDynamic* MID, const FLinearColor& Color, float EmissiveBoost);

	template<typename TAsset>
	TAsset* ResolveSoftAssetNonBlocking(const TSoftObjectPtr<TAsset>& SoftPtr)
	{
		if (SoftPtr.IsNull()) return nullptr;
		if (TAsset* Loaded = SoftPtr.Get()) return Loaded;
		RequestAsyncAssetLoad(SoftPtr.ToSoftObjectPath());
		return nullptr;
	}

	static constexpr int32 MaxPooledFlashes = 8;
	static constexpr int32 MaxPooledLights = 6;
	static constexpr int32 MaxPooledTracers = 32;
	static constexpr int32 MaxPooledShells = 24;
	static constexpr int32 MaxPooledSparks = 48;
	static constexpr int32 MaxPooledDecals = 48;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CarrierActor;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CachedSphereMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CachedCylinderMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CachedConeMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CachedEmissiveBaseMat = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CachedBrassBaseMat = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> CachedDecalBaseMat = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SharedBrassMID = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OwnedPoolMaterials;

	TArray<FPooledMuzzleFlash> FlashPool;
	TArray<FPooledMuzzleLight> LightPool;
	TArray<FPooledTracer> TracerPool;
	TArray<FPooledShellCasing> ShellPool;
	TArray<FPooledImpactSpark> SparkPool;
	TArray<FPooledBulletDecal> DecalPool;

	int32 NextFlashCursor = 0;
	int32 NextLightCursor = 0;
	int32 NextTracerCursor = 0;
	int32 NextShellCursor = 0;
	int32 NextSparkCursor = 0;
	int32 NextDecalCursor = 0;
	int32 ActiveVFXCount = 0;

	FDelegateHandle WorldBeginTearDownHandle;
	TSet<FSoftObjectPath> PendingAsyncVFXPaths;
	TArray<TSharedPtr<FStreamableHandle>> AsyncPreloadHandles;
};
