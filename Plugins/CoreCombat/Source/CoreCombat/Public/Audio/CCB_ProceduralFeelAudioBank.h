// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/EngineSubsystem.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundGenerator.h"
#include "Data/CCB_FeelProfile.h"
#include "Types/CCB_CombatTypes.h"
#include "UObject/SoftObjectPath.h"
#include "CCB_ProceduralFeelAudioBank.generated.h"

class USoundBase;
class USoundConcurrency;
class USoundAttenuation;
struct FStreamableHandle;

/**
 * 战术操作与环境拟音事件分类
 */
UENUM(BlueprintType)
enum class ECCB_TacticalFoleyType : uint8
{
	DryFireClick,
	ReloadMagOut,
	ReloadMagIn,
	ReloadBoltRack,
	ReloadShellInsert,
	FireModeClick,
	AimIn,
	AimOut
};

/**
 * 单次播放自动终止的程序化音波：通过 UE 5.9 ISoundGenerator 按需拉取只读共享 PCM 模板，
 * 播完后由 ISoundGenerator::IsFinished() 返回 true 立即释放并发语音槽位，杜绝音频渲染线程死锁与数据竞争。
 */
UCLASS()
class CORECOMBAT_API UCCB_OneShotProceduralSoundWave : public USoundWave
{
	GENERATED_BODY()

public:
	UCCB_OneShotProceduralSoundWave(const FObjectInitializer& ObjectInitializer);

	void InitializeFromPCMTemplate(const TArray<uint8>& InPCMBytes, int32 InSampleRate);
	void InitializeFromPCMTemplate(TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> InSamples, int32 InSampleRate);

	//~ Begin UObject Interface
	virtual void Serialize(FArchive& Ar) override;
	//~ End UObject Interface

	//~ Begin USoundBase / USoundWave Interface
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
	virtual bool HasCompressedData(FName Format, ITargetPlatform* TargetPlatform) const override { return false; }
	virtual void BeginGetCompressedData(FName Format, const FPlatformAudioCookOverrides* CompressionOverrides, const ITargetPlatform* InTargetPlatform) override {}
	virtual FByteBulkData* GetCompressedData(FName Format, const FPlatformAudioCookOverrides* CompressionOverrides, const ITargetPlatform* InTargetPlatform) override { return nullptr; }
	virtual void InitAudioResource(FByteBulkData& CompressedData) override {}
	virtual bool InitAudioResource(FName Format) override { return true; }
	virtual int32 GetResourceSizeForFormat(FName Format) override { return 0; }
	virtual bool IsSeekable() const override { return false; }
	//~ End USoundBase / USoundWave Interface

private:
	TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> PCMTemplate;
	int32 SourceSampleRate = 44100;
};

/**
 * CoreCombat 高品质分层枪械与命中确认音频中枢（UEngineSubsystem）
 * - 优先加载并播放 /CoreCombat/Audio/Waves/ 下的自包含 USoundWave 资产或 FeelProfile 显式覆写资产；
 * - 若资产尚未构建或在无头/纯 C++ 环境下运行，自动回退至预合成缓存的 44.1kHz 16-bit 录音棚级包络 PCM 模板；
 * - 内置武器开火、命中确认、弹壳弹跳三套独立 USoundConcurrency 与 3D 距离衰减配置。
 */
UCLASS()
class CORECOMBAT_API UCCB_ProceduralFeelAudioBank : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 DefaultSampleRate = 44100;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UCCB_ProceduralFeelAudioBank* Get();

	/** 播放分层开火音效（近景瞬态 + 机匣机械层 + 室外远景尾音；消音器激活时自动切换亚音速消音层） */
	static void PlayWeaponFireAudio(
		const UObject* WorldContextObject,
		const FVector& MuzzleLocation,
		const UCCB_FeelProfile* FeelProfile,
		bool bMuzzleSuppressed,
		bool bIsLocalInstigator);

	/** 播放战术枪械操作拟音（空仓咔哒、拔插弹匣、拉栓、塞霰弹、快慢机拨片、举镜/收镜） */
	static void PlayTacticalFoley(
		const UObject* WorldContextObject,
		const FVector& WorldLocation,
		ECCB_TacticalFoleyType FoleyType,
		const UCCB_FeelProfile* FeelProfile,
		bool bPlay2DForLocalOwner);

	/** 播放本地主控专属 COD 四级 2D 命中确认音效（Normal / ArmorHit / ArmorBroken / Headshot / KillConfirm） */
	static void PlayHitConfirmation2D(
		const UObject* WorldContextObject,
		ECCB_HitFeedbackTier Tier,
		const UCCB_FeelProfile* FeelProfile);

	/** 播放黄铜弹壳落地清脆弹跳声（3D 并发限流） */
	static void PlayShellBounce3D(
		const UObject* WorldContextObject,
		const FVector& BounceLocation,
		const UCCB_FeelProfile* FeelProfile,
		float VolumeScale = 1.0f);

	/** 播放近失子弹超音速擦过呼啸声（本地受害者 3D 空间定位） */
	static void PlayBulletWhiz3D(
		const UObject* WorldContextObject,
		const FVector& ClosestPointOnRay,
		const UCCB_FeelProfile* FeelProfile);

	/** 获取或生成指定 CueKey 的 44.1kHz 单声道 16-bit PCM 字节流（供运行时与资产构建 Commandlet 共用） */
	static bool GetSynthesizedPCM(FName CueKey, TArray<uint8>& OutPCMBytes, int32& OutSampleRate, float& OutDurationSeconds);

	/** 获取全部内置标准音效 CueKey 列表（用于自动化测试与 Commandlet 批量构建资产） */
	static void GetAllStandardCueKeys(TArray<FName>& OutCueKeys);

	/** 将声学武器分类映射至标准 CueKey */
	static FName GetFireCueKeyForArchetype(ECCB_WeaponAcousticArchetype Archetype);

	USoundConcurrency* GetWeaponFireConcurrency() const { return WeaponFireConcurrency; }
	USoundConcurrency* GetFoleyAndTailConcurrency() const { return FoleyAndTailConcurrency; }
	USoundConcurrency* GetHitmarkerConcurrency() const { return HitmarkerConcurrency; }
	USoundConcurrency* GetShellBounceConcurrency() const { return ShellBounceConcurrency; }
	USoundAttenuation* GetCloseFireAttenuation() const { return CloseFireAttenuation; }
	USoundAttenuation* GetDistantTailAttenuation() const { return DistantTailAttenuation; }

private:
	struct FCachedPCMTemplate
	{
		TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> Samples;
		float DurationSeconds = 0.0f;
	};

	void EnsureAudioObjectsCreated();
	void RequestAsyncSoundLoad(const TSoftObjectPtr<USoundBase>& AssetPtr);
	USoundBase* ResolvePlayableSound(const TSoftObjectPtr<USoundBase>& OverrideAsset, FName FallbackCueKey);
	TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> GetOrSynthesizeSamples(FName CueKey, float& OutDurationSeconds);

	static void SynthesizeCueInternal(FName CueKey, TArray<int16>& OutSamples);

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> WeaponFireConcurrency = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> FoleyAndTailConcurrency = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> HitmarkerConcurrency = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> ShellBounceConcurrency = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> CloseFireAttenuation = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> DistantTailAttenuation = nullptr;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USoundBase>> CachedDiskWaveAssets;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UCCB_OneShotProceduralSoundWave>> CachedProceduralWaves;

	TSet<FName> MissingDiskWaveKeys;
	TSet<FSoftObjectPath> PendingAsyncAudioPaths;
	TArray<TSharedPtr<FStreamableHandle>> AsyncPreloadHandles;

	TMap<FName, FCachedPCMTemplate> CachedPCMTemplates;
};
