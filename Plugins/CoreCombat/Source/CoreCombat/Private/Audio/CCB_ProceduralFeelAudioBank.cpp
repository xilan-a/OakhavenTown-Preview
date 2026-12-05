// Copyright Cooker Game. All Rights Reserved.

#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "CoreCombat.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "UObject/UObjectGlobals.h"

namespace CCB_AudioCueKeys
{
	static const FName Fire_AR(TEXT("SW_CCB_Fire_AR"));
	static const FName Fire_SMG(TEXT("SW_CCB_Fire_SMG"));
	static const FName Fire_HMG(TEXT("SW_CCB_Fire_HMG"));
	static const FName Fire_Pistol(TEXT("SW_CCB_Fire_Pistol"));
	static const FName Fire_Shotgun(TEXT("SW_CCB_Fire_Shotgun"));
	static const FName Fire_Sniper(TEXT("SW_CCB_Fire_Sniper"));
	static const FName Fire_Rocket(TEXT("SW_CCB_Fire_Rocket"));
	static const FName Fire_Melee(TEXT("SW_CCB_Fire_Melee"));
	static const FName Fire_Silenced(TEXT("SW_CCB_Fire_Silenced"));
	static const FName Fire_MechBolt(TEXT("SW_CCB_Fire_MechBolt"));
	static const FName Fire_DistantTail(TEXT("SW_CCB_Fire_DistantTail"));

	static const FName Foley_DryFire(TEXT("SW_CCB_Foley_DryFire"));
	static const FName Foley_MagOut(TEXT("SW_CCB_Foley_MagOut"));
	static const FName Foley_MagIn(TEXT("SW_CCB_Foley_MagIn"));
	static const FName Foley_BoltRack(TEXT("SW_CCB_Foley_BoltRack"));
	static const FName Foley_ShellInsert(TEXT("SW_CCB_Foley_ShellInsert"));
	static const FName Foley_FireMode(TEXT("SW_CCB_Foley_FireMode"));
	static const FName Foley_AimIn(TEXT("SW_CCB_Foley_AimIn"));
	static const FName Foley_AimOut(TEXT("SW_CCB_Foley_AimOut"));
	static const FName Foley_ShellBounce(TEXT("SW_CCB_Foley_ShellBounce"));
	static const FName Foley_BulletWhiz(TEXT("SW_CCB_Foley_BulletWhiz"));

	static const FName Hit_Normal(TEXT("SW_CCB_Hit_Normal"));
	static const FName Hit_Armor(TEXT("SW_CCB_Hit_Armor"));
	static const FName Hit_ArmorBreak(TEXT("SW_CCB_Hit_ArmorBreak"));
	static const FName Hit_Headshot(TEXT("SW_CCB_Hit_Headshot"));
	static const FName Hit_KillConfirm(TEXT("SW_CCB_Hit_KillConfirm"));
}

namespace
{
	struct FCCB_DeterministicNoise
	{
		uint32 State = 0x9E3779B9u;
		explicit FCCB_DeterministicNoise(uint32 Seed) : State(Seed ? Seed : 0x9E3779B9u) {}

		FORCEINLINE float NextSigned()
		{
			State ^= State << 13;
			State ^= State >> 17;
			State ^= State << 5;
			return (static_cast<float>(State & 0x00FFFFFFu) / static_cast<float>(0x00800000u)) - 1.0f;
		}
	};

	struct FCCB_OnePoleLPF
	{
		float Prev = 0.0f;
		float Alpha = 0.25f;

		void SetCutoff(float CutoffHz, int32 SampleRate)
		{
			const float Dt = 1.0f / static_cast<float>(FMath::Max(SampleRate, 1));
			const float Rc = 1.0f / (2.0f * UE_PI * FMath::Max(CutoffHz, 10.0f));
			Alpha = FMath::Clamp(Dt / (Rc + Dt), 0.001f, 1.0f);
		}

		FORCEINLINE float Process(float Input)
		{
			Prev += Alpha * (Input - Prev);
			return Prev;
		}
	};

	FORCEINLINE float ExpDecay(float TimeSec, float DecaySec)
	{
		if (TimeSec < 0.0f) return 0.0f;
		return FMath::Exp(-TimeSec / FMath::Max(DecaySec, 0.0005f));
	}

	FORCEINLINE float SoftClip(float Sample, float Drive = 1.25f)
	{
		return FMath::Tanh(Sample * Drive);
	}

	void ConvertFloatToInt16PCM(const TArray<float>& FloatSamples, TArray<int16>& OutSamples)
	{
		const int32 Count = FloatSamples.Num();
		OutSamples.SetNumUninitialized(Count);
		const int32 FadeSamples = FMath::Min(64, Count / 8);
		for (int32 i = 0; i < Count; ++i)
		{
			float Gain = 1.0f;
			if (FadeSamples > 0 && i < FadeSamples)
			{
				Gain = static_cast<float>(i) / static_cast<float>(FadeSamples);
			}
			else if (FadeSamples > 0 && i >= Count - FadeSamples)
			{
				Gain = static_cast<float>(Count - 1 - i) / static_cast<float>(FadeSamples);
			}
			const float Clamped = FMath::Clamp(FloatSamples[i] * Gain, -0.98f, 0.98f);
			OutSamples[i] = static_cast<int16>(FMath::RoundToInt(Clamped * 32767.0f));
		}
	}

	void SynthesizeGunshotModel(
		TArray<int16>& OutSamples,
		float DurationSec,
		float SubStartHz,
		float SubEndHz,
		float SubWeight,
		float CrackCutoffHz,
		float CrackDecaySec,
		float BodyCutoffHz,
		float BodyDecaySec,
		float Drive,
		uint32 Seed)
	{
		const int32 SR = UCCB_ProceduralFeelAudioBank::DefaultSampleRate;
		const int32 NumSamples = FMath::Max(256, FMath::RoundToInt(DurationSec * SR));
		TArray<float> Buffer;
		Buffer.SetNumZeroed(NumSamples);

		FCCB_DeterministicNoise Rng(Seed);
		FCCB_OnePoleLPF CrackLPF;
		CrackLPF.SetCutoff(CrackCutoffHz, SR);
		FCCB_OnePoleLPF BodyLPF;
		BodyLPF.SetCutoff(BodyCutoffHz, SR);

		float Phase = 0.0f;
		const float InvSR = 1.0f / static_cast<float>(SR);
		for (int32 i = 0; i < NumSamples; ++i)
		{
			const float T = static_cast<float>(i) * InvSR;
			const float FreqAlpha = FMath::Clamp(T / FMath::Max(BodyDecaySec * 0.85f, 0.02f), 0.0f, 1.0f);
			const float InstFreq = FMath::Lerp(SubStartHz, SubEndHz, FMath::Sqrt(FreqAlpha));
			Phase += 2.0f * UE_PI * InstFreq * InvSR;

			const float RawNoise = Rng.NextSigned();
			const float Crack = (RawNoise - BodyLPF.Prev) * ExpDecay(T, CrackDecaySec);
			const float FilteredCrack = CrackLPF.Process(Crack);
			const float Body = BodyLPF.Process(RawNoise) * ExpDecay(T, BodyDecaySec);
			const float SubPunch = FMath::Sin(Phase) * ExpDecay(T, BodyDecaySec * 0.55f) * SubWeight;

			Buffer[i] = SoftClip(FilteredCrack * 1.15f + Body * 0.85f + SubPunch, Drive);
		}

		ConvertFloatToInt16PCM(Buffer, OutSamples);
	}
	class FCCB_OneShotPCMSoundGenerator final : public ISoundGenerator
	{
	public:
		FCCB_OneShotPCMSoundGenerator(TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> InSamples, int32 InStartSample = 0)
			: Samples(MoveTemp(InSamples))
			, ReadIndex(FMath::Max(InStartSample, 0))
		{
		}

		virtual int32 GetNumChannels() const override { return 1; }
		virtual int32 GetDesiredNumSamplesToRenderPerCallback() const override { return 1024; }
		virtual bool IsFinished() const override { return !Samples.IsValid() || ReadIndex >= Samples->Num(); }

		virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override
		{
			if (!OutAudio || NumSamples <= 0) return 0;
			if (!Samples.IsValid())
			{
				FMemory::Memzero(OutAudio, NumSamples * sizeof(float));
				return 0;
			}
			const int32 TotalSamples = Samples->Num();
			if (ReadIndex >= TotalSamples)
			{
				FMemory::Memzero(OutAudio, NumSamples * sizeof(float));
				return 0;
			}

			const int32 Count = FMath::Min(NumSamples, TotalSamples - ReadIndex);
			const int16* Src = Samples->GetData() + ReadIndex;
			constexpr float InvScale = 1.0f / 32768.0f;
			for (int32 i = 0; i < Count; ++i)
			{
				OutAudio[i] = static_cast<float>(Src[i]) * InvScale;
			}
			if (Count < NumSamples)
			{
				FMemory::Memzero(OutAudio + Count, (NumSamples - Count) * sizeof(float));
			}
			ReadIndex += Count;
			return Count;
		}

	private:
		TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> Samples;
		int32 ReadIndex = 0;
	};

	bool CanPlayAudioInWorld(const UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) return false;
		if (!FApp::CanEverRenderAudio()) return false;
		if (!World->GetAudioDevice()) return false;
		return true;
	}
}

UCCB_OneShotProceduralSoundWave::UCCB_OneShotProceduralSoundWave(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bProcedural = true;
	DecompressionType = DTYPE_Procedural;
	NumChannels = 1;
	bLooping = false;
	VirtualizationMode = EVirtualizationMode::Disabled;
}

void UCCB_OneShotProceduralSoundWave::Serialize(FArchive& Ar)
{
	// Skip USoundWave bulk/cooked serialization for transient procedural waves.
	USoundBase::Serialize(Ar);
}

void UCCB_OneShotProceduralSoundWave::InitializeFromPCMTemplate(const TArray<uint8>& InPCMBytes, int32 InSampleRate)
{
	const int32 NumSamples = InPCMBytes.Num() / static_cast<int32>(sizeof(int16));
	TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> SampleCopy = MakeShared<TArray<int16>, ESPMode::ThreadSafe>();
	if (NumSamples > 0)
	{
		SampleCopy->SetNumUninitialized(NumSamples);
		FMemory::Memcpy(SampleCopy->GetData(), InPCMBytes.GetData(), NumSamples * sizeof(int16));
	}
	InitializeFromPCMTemplate(TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe>(SampleCopy), InSampleRate);
}

void UCCB_OneShotProceduralSoundWave::InitializeFromPCMTemplate(
	TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> InSamples, int32 InSampleRate)
{
	const int32 SafeRate = FMath::Max(InSampleRate, 8000);
	SourceSampleRate = SafeRate;
	PCMTemplate = MoveTemp(InSamples);

	bProcedural = true;
	DecompressionType = DTYPE_Procedural;
	SetSampleRate(SafeRate);
	SetImportedSampleRate(SafeRate);
	NumChannels = 1;
	bLooping = false;
	VirtualizationMode = EVirtualizationMode::Disabled;

	const int32 NumSamples = PCMTemplate.IsValid() ? PCMTemplate->Num() : 0;
	TotalSamples = static_cast<float>(NumSamples);
	SetNumFrames(static_cast<uint32>(NumSamples));
	Duration = (NumSamples > 0)
		? (static_cast<float>(NumSamples) / static_cast<float>(SafeRate))
		: 0.01f;
}

ISoundGeneratorPtr UCCB_OneShotProceduralSoundWave::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	const int32 Total = PCMTemplate.IsValid() ? PCMTemplate->Num() : 0;
	const int32 StartSample = (InParams.StartTime > 0.0f && Total > 0)
		? FMath::Clamp(FMath::RoundToInt(InParams.StartTime * static_cast<float>(SourceSampleRate)), 0, Total)
		: 0;
	return MakeShared<FCCB_OneShotPCMSoundGenerator, ESPMode::ThreadSafe>(PCMTemplate, StartSample);
}

bool UCCB_ProceduralFeelAudioBank::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	return !IsRunningDedicatedServer();
}

void UCCB_ProceduralFeelAudioBank::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (FApp::CanEverRenderAudio()) EnsureAudioObjectsCreated();
}

void UCCB_ProceduralFeelAudioBank::Deinitialize()
{
	CachedDiskWaveAssets.Empty();
	CachedProceduralWaves.Empty();
	MissingDiskWaveKeys.Empty();
	PendingAsyncAudioPaths.Empty();
	AsyncPreloadHandles.Empty();
	CachedPCMTemplates.Empty();
	WeaponFireConcurrency = nullptr;
	FoleyAndTailConcurrency = nullptr;
	HitmarkerConcurrency = nullptr;
	ShellBounceConcurrency = nullptr;
	CloseFireAttenuation = nullptr;
	DistantTailAttenuation = nullptr;
	Super::Deinitialize();
}

UCCB_ProceduralFeelAudioBank* UCCB_ProceduralFeelAudioBank::Get()
{
	if (!GEngine) return nullptr;
	return GEngine->GetEngineSubsystem<UCCB_ProceduralFeelAudioBank>();
}

void UCCB_ProceduralFeelAudioBank::EnsureAudioObjectsCreated()
{
	if (!WeaponFireConcurrency)
	{
		WeaponFireConcurrency = Cast<USoundConcurrency>(StaticLoadObject(
			USoundConcurrency::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SC_CCB_WeaponFire.SC_CCB_WeaponFire"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!WeaponFireConcurrency)
	{
		WeaponFireConcurrency = NewObject<USoundConcurrency>(this, TEXT("CCB_WeaponFireConcurrency"));
		WeaponFireConcurrency->Concurrency.MaxCount = 12;
		WeaponFireConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
	}

	if (!FoleyAndTailConcurrency)
	{
		FoleyAndTailConcurrency = Cast<USoundConcurrency>(StaticLoadObject(
			USoundConcurrency::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SC_CCB_FoleyAndTail.SC_CCB_FoleyAndTail"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!FoleyAndTailConcurrency)
	{
		FoleyAndTailConcurrency = NewObject<USoundConcurrency>(this, TEXT("CCB_FoleyAndTailConcurrency"));
		FoleyAndTailConcurrency->Concurrency.MaxCount = 12;
		FoleyAndTailConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
		FoleyAndTailConcurrency->Concurrency.RetriggerTime = 0.015f;
	}

	if (!HitmarkerConcurrency)
	{
		HitmarkerConcurrency = Cast<USoundConcurrency>(StaticLoadObject(
			USoundConcurrency::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SC_CCB_Hitmarker.SC_CCB_Hitmarker"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!HitmarkerConcurrency)
	{
		HitmarkerConcurrency = NewObject<USoundConcurrency>(this, TEXT("CCB_HitmarkerConcurrency"));
		HitmarkerConcurrency->Concurrency.MaxCount = 3;
		HitmarkerConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopOldest;
		HitmarkerConcurrency->Concurrency.RetriggerTime = 0.016f;
	}

	if (!ShellBounceConcurrency)
	{
		ShellBounceConcurrency = Cast<USoundConcurrency>(StaticLoadObject(
			USoundConcurrency::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SC_CCB_ShellBounce.SC_CCB_ShellBounce"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!ShellBounceConcurrency)
	{
		ShellBounceConcurrency = NewObject<USoundConcurrency>(this, TEXT("CCB_ShellBounceConcurrency"));
		ShellBounceConcurrency->Concurrency.MaxCount = 6;
		ShellBounceConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
		ShellBounceConcurrency->Concurrency.RetriggerTime = 0.02f;
	}

	if (!CloseFireAttenuation)
	{
		CloseFireAttenuation = Cast<USoundAttenuation>(StaticLoadObject(
			USoundAttenuation::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SA_CCB_WeaponClose3D.SA_CCB_WeaponClose3D"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!CloseFireAttenuation)
	{
		CloseFireAttenuation = NewObject<USoundAttenuation>(this, TEXT("CCB_CloseFireAttenuation"));
		CloseFireAttenuation->Attenuation.bAttenuate = true;
		CloseFireAttenuation->Attenuation.bSpatialize = true;
		CloseFireAttenuation->Attenuation.AttenuationShapeExtents = FVector(280.0f, 0.0f, 0.0f);
		CloseFireAttenuation->Attenuation.FalloffDistance = 6500.0f;
		CloseFireAttenuation->Attenuation.bAttenuateWithLPF = true;
		CloseFireAttenuation->Attenuation.LPFRadiusMin = 800.0f;
		CloseFireAttenuation->Attenuation.LPFRadiusMax = 5500.0f;
		CloseFireAttenuation->Attenuation.LPFFrequencyAtMin = 20000.0f;
		CloseFireAttenuation->Attenuation.LPFFrequencyAtMax = 2400.0f;
	}

	if (!DistantTailAttenuation)
	{
		DistantTailAttenuation = Cast<USoundAttenuation>(StaticLoadObject(
			USoundAttenuation::StaticClass(), nullptr,
			TEXT("/CoreCombat/Audio/Settings/SA_CCB_WeaponTail3D.SA_CCB_WeaponTail3D"), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	if (!DistantTailAttenuation)
	{
		DistantTailAttenuation = NewObject<USoundAttenuation>(this, TEXT("CCB_DistantTailAttenuation"));
		DistantTailAttenuation->Attenuation.bAttenuate = true;
		DistantTailAttenuation->Attenuation.bSpatialize = true;
		DistantTailAttenuation->Attenuation.AttenuationShapeExtents = FVector(650.0f, 0.0f, 0.0f);
		DistantTailAttenuation->Attenuation.FalloffDistance = 14000.0f;
	}
}

FName UCCB_ProceduralFeelAudioBank::GetFireCueKeyForArchetype(ECCB_WeaponAcousticArchetype Archetype)
{
	switch (Archetype)
	{
	case ECCB_WeaponAcousticArchetype::SubmachineGun:   return CCB_AudioCueKeys::Fire_SMG;
	case ECCB_WeaponAcousticArchetype::HeavyMachineGun: return CCB_AudioCueKeys::Fire_HMG;
	case ECCB_WeaponAcousticArchetype::Pistol:          return CCB_AudioCueKeys::Fire_Pistol;
	case ECCB_WeaponAcousticArchetype::Shotgun:         return CCB_AudioCueKeys::Fire_Shotgun;
	case ECCB_WeaponAcousticArchetype::SniperRifle:     return CCB_AudioCueKeys::Fire_Sniper;
	case ECCB_WeaponAcousticArchetype::RocketLauncher:  return CCB_AudioCueKeys::Fire_Rocket;
	case ECCB_WeaponAcousticArchetype::Melee:           return CCB_AudioCueKeys::Fire_Melee;
	case ECCB_WeaponAcousticArchetype::AssaultRifle:
	default:                                            return CCB_AudioCueKeys::Fire_AR;
	}
}

void UCCB_ProceduralFeelAudioBank::GetAllStandardCueKeys(TArray<FName>& OutCueKeys)
{
	OutCueKeys = {
		CCB_AudioCueKeys::Fire_AR,
		CCB_AudioCueKeys::Fire_SMG,
		CCB_AudioCueKeys::Fire_HMG,
		CCB_AudioCueKeys::Fire_Pistol,
		CCB_AudioCueKeys::Fire_Shotgun,
		CCB_AudioCueKeys::Fire_Sniper,
		CCB_AudioCueKeys::Fire_Rocket,
		CCB_AudioCueKeys::Fire_Melee,
		CCB_AudioCueKeys::Fire_Silenced,
		CCB_AudioCueKeys::Fire_MechBolt,
		CCB_AudioCueKeys::Fire_DistantTail,
		CCB_AudioCueKeys::Foley_DryFire,
		CCB_AudioCueKeys::Foley_MagOut,
		CCB_AudioCueKeys::Foley_MagIn,
		CCB_AudioCueKeys::Foley_BoltRack,
		CCB_AudioCueKeys::Foley_ShellInsert,
		CCB_AudioCueKeys::Foley_FireMode,
		CCB_AudioCueKeys::Foley_AimIn,
		CCB_AudioCueKeys::Foley_AimOut,
		CCB_AudioCueKeys::Foley_ShellBounce,
		CCB_AudioCueKeys::Foley_BulletWhiz,
		CCB_AudioCueKeys::Hit_Normal,
		CCB_AudioCueKeys::Hit_Armor,
		CCB_AudioCueKeys::Hit_ArmorBreak,
		CCB_AudioCueKeys::Hit_Headshot,
		CCB_AudioCueKeys::Hit_KillConfirm
	};
}

void UCCB_ProceduralFeelAudioBank::SynthesizeCueInternal(FName CueKey, TArray<int16>& OutSamples)
{
	const int32 SR = DefaultSampleRate;
	const float InvSR = 1.0f / static_cast<float>(SR);

	if (CueKey == CCB_AudioCueKeys::Fire_AR)
	{
		SynthesizeGunshotModel(OutSamples, 0.24f, 118.0f, 46.0f, 0.95f, 4800.0f, 0.016f, 1150.0f, 0.095f, 1.45f, 0x101u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_SMG)
	{
		SynthesizeGunshotModel(OutSamples, 0.16f, 155.0f, 68.0f, 0.78f, 5400.0f, 0.011f, 1450.0f, 0.062f, 1.35f, 0x102u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_HMG)
	{
		SynthesizeGunshotModel(OutSamples, 0.32f, 84.0f, 34.0f, 1.25f, 3800.0f, 0.024f, 920.0f, 0.145f, 1.65f, 0x103u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Pistol)
	{
		SynthesizeGunshotModel(OutSamples, 0.18f, 168.0f, 76.0f, 0.72f, 5900.0f, 0.012f, 1600.0f, 0.068f, 1.30f, 0x104u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Shotgun)
	{
		SynthesizeGunshotModel(OutSamples, 0.38f, 72.0f, 28.0f, 1.40f, 4200.0f, 0.032f, 840.0f, 0.185f, 1.80f, 0x105u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Sniper)
	{
		SynthesizeGunshotModel(OutSamples, 0.48f, 64.0f, 25.0f, 1.45f, 6800.0f, 0.028f, 980.0f, 0.240f, 1.85f, 0x106u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Rocket)
	{
		SynthesizeGunshotModel(OutSamples, 0.52f, 58.0f, 24.0f, 1.30f, 2800.0f, 0.065f, 720.0f, 0.290f, 1.55f, 0x107u);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Melee)
	{
		const int32 Num = FMath::RoundToInt(0.16f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x108u);
		FCCB_OnePoleLPF Lpf;
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Env = FMath::Sin(FMath::Clamp(T / 0.16f, 0.0f, 1.0f) * UE_PI);
			Lpf.SetCutoff(380.0f + 1900.0f * Env, SR);
			Buf[i] = SoftClip(Lpf.Process(Rng.NextSigned()) * Env * 0.9f, 1.2f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_Silenced)
	{
		const int32 Num = FMath::RoundToInt(0.11f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x109u);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(3600.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float GasHiss = Lpf.Process(Rng.NextSigned()) * ExpDecay(T, 0.022f) * 0.72f;
			const float SubThwip = FMath::Sin(2.0f * UE_PI * (240.0f - 120.0f * FMath::Min(T * 14.0f, 1.0f)) * T) * ExpDecay(T, 0.018f) * 0.55f;
			const float BoltClick = (T > 0.024f) ? FMath::Sin(2.0f * UE_PI * 1850.0f * (T - 0.024f)) * ExpDecay(T - 0.024f, 0.009f) * 0.42f : 0.0f;
			Buf[i] = SoftClip(GasHiss + SubThwip + BoltClick, 1.3f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_MechBolt)
	{
		const int32 Num = FMath::RoundToInt(0.085f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x10Au);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Hit1 = (FMath::Sin(2.0f * UE_PI * 1680.0f * T) + 0.5f * Rng.NextSigned()) * ExpDecay(T, 0.008f) * 0.55f;
			const float Hit2 = (T >= 0.026f)
				? (FMath::Sin(2.0f * UE_PI * 2420.0f * (T - 0.026f)) + 0.4f * Rng.NextSigned()) * ExpDecay(T - 0.026f, 0.011f) * 0.62f
				: 0.0f;
			Buf[i] = SoftClip(Hit1 + Hit2, 1.25f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Fire_DistantTail)
	{
		const int32 Num = FMath::RoundToInt(0.55f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x10Bu);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(420.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Attack = FMath::Clamp(T / 0.035f, 0.0f, 1.0f);
			Lpf.SetCutoff(FMath::Lerp(580.0f, 165.0f, FMath::Clamp(T / 0.5f, 0.0f, 1.0f)), SR);
			Buf[i] = SoftClip(Lpf.Process(Rng.NextSigned()) * Attack * ExpDecay(T, 0.21f) * 0.68f, 1.1f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_DryFire || CueKey == CCB_AudioCueKeys::Foley_FireMode)
	{
		const bool bSelector = (CueKey == CCB_AudioCueKeys::Foley_FireMode);
		const int32 Num = FMath::RoundToInt((bSelector ? 0.035f : 0.055f) * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(bSelector ? 0x201u : 0x202u);
		const float F1 = bSelector ? 3350.0f : 2750.0f;
		const float F2 = bSelector ? 1420.0f : 940.0f;
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Pin = (FMath::Sin(2.0f * UE_PI * F1 * T) * 0.65f + FMath::Sin(2.0f * UE_PI * F2 * T) * 0.45f + Rng.NextSigned() * 0.35f)
				* ExpDecay(T, bSelector ? 0.0055f : 0.0085f);
			Buf[i] = SoftClip(Pin, 1.4f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_MagOut || CueKey == CCB_AudioCueKeys::Foley_MagIn)
	{
		const bool bMagIn = (CueKey == CCB_AudioCueKeys::Foley_MagIn);
		const int32 Num = FMath::RoundToInt(0.18f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(bMagIn ? 0x203u : 0x204u);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(1350.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Slide = Lpf.Process(Rng.NextSigned()) * ExpDecay(T, 0.048f) * 0.45f;
			const float ThudTime = bMagIn ? 0.0f : 0.045f;
			const float LatchTime = bMagIn ? 0.052f : 0.005f;
			const float Thud = (T >= ThudTime)
				? FMath::Sin(2.0f * UE_PI * 165.0f * (T - ThudTime)) * ExpDecay(T - ThudTime, 0.022f) * 0.72f
				: 0.0f;
			const float Latch = (T >= LatchTime)
				? FMath::Sin(2.0f * UE_PI * 2450.0f * (T - LatchTime)) * ExpDecay(T - LatchTime, 0.009f) * 0.58f
				: 0.0f;
			Buf[i] = SoftClip(Slide + Thud + Latch, 1.35f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_BoltRack || CueKey == CCB_AudioCueKeys::Foley_ShellInsert)
	{
		const bool bShell = (CueKey == CCB_AudioCueKeys::Foley_ShellInsert);
		const int32 Num = FMath::RoundToInt((bShell ? 0.11f : 0.22f) * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(bShell ? 0x205u : 0x206u);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(2400.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			float Val = Lpf.Process(Rng.NextSigned()) * ExpDecay(T, 0.032f) * 0.45f
				+ FMath::Sin(2.0f * UE_PI * (bShell ? 1950.0f : 1480.0f) * T) * ExpDecay(T, 0.014f) * 0.55f;
			if (!bShell && T >= 0.092f)
			{
				const float T2 = T - 0.092f;
				Val += (FMath::Sin(2.0f * UE_PI * 2180.0f * T2) * 0.65f + Lpf.Process(Rng.NextSigned()) * 0.5f) * ExpDecay(T2, 0.022f);
			}
			Buf[i] = SoftClip(Val, 1.4f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_AimIn || CueKey == CCB_AudioCueKeys::Foley_AimOut)
	{
		const bool bIn = (CueKey == CCB_AudioCueKeys::Foley_AimIn);
		const int32 Num = FMath::RoundToInt(0.095f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(bIn ? 0x207u : 0x208u);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(bIn ? 780.0f : 620.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Cloth = Lpf.Process(Rng.NextSigned()) * FMath::Sin(FMath::Clamp(T / 0.095f, 0.0f, 1.0f) * UE_PI) * 0.36f;
			const float Shoulder = FMath::Sin(2.0f * UE_PI * (bIn ? 128.0f : 98.0f) * T) * ExpDecay(T, 0.024f) * 0.28f;
			Buf[i] = SoftClip(Cloth + Shoulder, 1.1f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_ShellBounce)
	{
		const int32 Num = FMath::RoundToInt(0.16f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		const float BounceTimes[3] = { 0.0f, 0.048f, 0.086f };
		const float BounceGains[3] = { 0.68f, 0.42f, 0.24f };
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			float Acc = 0.0f;
			for (int32 b = 0; b < 3; ++b)
			{
				if (T >= BounceTimes[b])
				{
					const float Tb = T - BounceTimes[b];
					const float Ring = FMath::Sin(2.0f * UE_PI * 4320.0f * Tb) * 0.55f
						+ FMath::Sin(2.0f * UE_PI * 6680.0f * Tb) * 0.32f
						+ FMath::Sin(2.0f * UE_PI * 9410.0f * Tb) * 0.18f;
					Acc += Ring * ExpDecay(Tb, 0.014f) * BounceGains[b];
				}
			}
			Buf[i] = SoftClip(Acc, 1.2f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Foley_BulletWhiz)
	{
		const int32 Num = FMath::RoundToInt(0.14f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x20Au);
		FCCB_OnePoleLPF Lpf;
		float Phase = 0.0f;
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Alpha = FMath::Clamp(T / 0.14f, 0.0f, 1.0f);
			const float Env = FMath::Sin(Alpha * UE_PI);
			const float DopplerHz = FMath::Lerp(2150.0f, 480.0f, Alpha);
			Phase += 2.0f * UE_PI * DopplerHz * InvSR;
			Lpf.SetCutoff(DopplerHz * 1.4f, SR);
			Buf[i] = SoftClip((FMath::Sin(Phase) * 0.45f + Lpf.Process(Rng.NextSigned()) * 0.65f) * Env * 0.82f, 1.25f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Hit_Normal)
	{
		const int32 Num = FMath::RoundToInt(0.042f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x301u);
		FCCB_OnePoleLPF Lpf;
		Lpf.SetCutoff(2400.0f, SR);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Thwack = Lpf.Process(Rng.NextSigned()) * ExpDecay(T, 0.0065f) * 0.85f
				+ FMath::Sin(2.0f * UE_PI * 340.0f * T) * ExpDecay(T, 0.009f) * 0.65f
				+ FMath::Sin(2.0f * UE_PI * 1920.0f * T) * ExpDecay(T, 0.0045f) * 0.45f;
			Buf[i] = SoftClip(Thwack, 1.45f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Hit_Armor)
	{
		const int32 Num = FMath::RoundToInt(0.075f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x302u);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Plate = FMath::Sin(2.0f * UE_PI * 1120.0f * T) * ExpDecay(T, 0.018f) * 0.58f
				+ FMath::Sin(2.0f * UE_PI * 2380.0f * T) * ExpDecay(T, 0.011f) * 0.42f
				+ FMath::Sin(2.0f * UE_PI * 210.0f * T) * ExpDecay(T, 0.016f) * 0.65f
				+ Rng.NextSigned() * ExpDecay(T, 0.007f) * 0.45f;
			Buf[i] = SoftClip(Plate, 1.4f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Hit_ArmorBreak)
	{
		const int32 Num = FMath::RoundToInt(0.18f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x303u);
		const float ShardTimes[4] = { 0.0f, 0.022f, 0.046f, 0.074f };
		const float ShardFreqs[4] = { 2180.0f, 3420.0f, 4680.0f, 2890.0f };
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			float Val = FMath::Sin(2.0f * UE_PI * 155.0f * T) * ExpDecay(T, 0.035f) * 0.85f
				+ Rng.NextSigned() * ExpDecay(T, 0.028f) * 0.55f;
			for (int32 s = 0; s < 4; ++s)
			{
				if (T >= ShardTimes[s])
				{
					const float Ts = T - ShardTimes[s];
					Val += FMath::Sin(2.0f * UE_PI * ShardFreqs[s] * Ts) * ExpDecay(Ts, 0.026f) * 0.42f;
				}
			}
			Buf[i] = SoftClip(Val, 1.5f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}
	if (CueKey == CCB_AudioCueKeys::Hit_Headshot)
	{
		const int32 Num = FMath::RoundToInt(0.125f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x304u);
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float Crunch = Rng.NextSigned() * ExpDecay(T, 0.008f) * 0.72f
				+ FMath::Sin(2.0f * UE_PI * 290.0f * T) * ExpDecay(T, 0.014f) * 0.65f;
			const float HelmetBell = FMath::Sin(2.0f * UE_PI * 2680.0f * T) * ExpDecay(T, 0.042f) * 0.58f
				+ FMath::Sin(2.0f * UE_PI * 4020.0f * T) * ExpDecay(T, 0.024f) * 0.28f;
			Buf[i] = SoftClip(Crunch + HelmetBell, 1.45f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}

	if (CueKey == CCB_AudioCueKeys::Hit_KillConfirm)
	{
		// Hit_KillConfirm: COD signature sub-bass confirmation + crisp double accent
		const int32 Num = FMath::RoundToInt(0.155f * SR);
		TArray<float> Buf;
		Buf.SetNumZeroed(Num);
		FCCB_DeterministicNoise Rng(0x305u);
		float SubPhase = 0.0f;
		for (int32 i = 0; i < Num; ++i)
		{
			const float T = i * InvSR;
			const float SubHz = FMath::Lerp(125.0f, 52.0f, FMath::Clamp(T / 0.12f, 0.0f, 1.0f));
			SubPhase += 2.0f * UE_PI * SubHz * InvSR;
			float Val = FMath::Sin(SubPhase) * ExpDecay(T, 0.055f) * 0.85f
				+ (FMath::Sin(2.0f * UE_PI * 2150.0f * T) + Rng.NextSigned() * 0.5f) * ExpDecay(T, 0.009f) * 0.65f;
			if (T >= 0.032f)
			{
				const float T2 = T - 0.032f;
				Val += FMath::Sin(2.0f * UE_PI * 3120.0f * T2) * ExpDecay(T2, 0.028f) * 0.55f;
			}
			Buf[i] = SoftClip(Val, 1.45f);
		}
		ConvertFloatToInt16PCM(Buf, OutSamples);
		return;
	}

	UE_LOG(LogCoreCombat, Warning, TEXT("[CCB_ProceduralFeelAudioBank] Unknown procedural audio CueKey '%s'."), *CueKey.ToString());
	OutSamples.Reset();
}

TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> UCCB_ProceduralFeelAudioBank::GetOrSynthesizeSamples(
	FName CueKey, float& OutDurationSeconds)
{
	OutDurationSeconds = 0.0f;
	if (CueKey.IsNone()) return nullptr;

	if (const FCachedPCMTemplate* Existing = CachedPCMTemplates.Find(CueKey))
	{
		OutDurationSeconds = Existing->DurationSeconds;
		return Existing->Samples;
	}

	TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> Synthesized = MakeShared<TArray<int16>, ESPMode::ThreadSafe>();
	SynthesizeCueInternal(CueKey, *Synthesized);
	if (Synthesized->Num() <= 0) return nullptr;

	OutDurationSeconds = static_cast<float>(Synthesized->Num()) / static_cast<float>(DefaultSampleRate);
	FCachedPCMTemplate& Entry = CachedPCMTemplates.FindOrAdd(CueKey);
	Entry.Samples = Synthesized;
	Entry.DurationSeconds = OutDurationSeconds;
	return Entry.Samples;
}

bool UCCB_ProceduralFeelAudioBank::GetSynthesizedPCM(
	FName CueKey, TArray<uint8>& OutPCMBytes, int32& OutSampleRate, float& OutDurationSeconds)
{
	OutSampleRate = DefaultSampleRate;
	OutDurationSeconds = 0.0f;
	if (CueKey.IsNone()) return false;

	if (UCCB_ProceduralFeelAudioBank* Bank = Get())
	{
		TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> Samples = Bank->GetOrSynthesizeSamples(CueKey, OutDurationSeconds);
		if (!Samples.IsValid() || Samples->Num() <= 0) return false;

		const int32 ByteCount = Samples->Num() * sizeof(int16);
		OutPCMBytes.SetNumUninitialized(ByteCount);
		FMemory::Memcpy(OutPCMBytes.GetData(), Samples->GetData(), ByteCount);
		return true;
	}

	TArray<int16> Samples;
	SynthesizeCueInternal(CueKey, Samples);
	if (Samples.Num() <= 0) return false;

	const int32 ByteCount = Samples.Num() * sizeof(int16);
	OutPCMBytes.SetNumUninitialized(ByteCount);
	FMemory::Memcpy(OutPCMBytes.GetData(), Samples.GetData(), ByteCount);
	OutDurationSeconds = static_cast<float>(Samples.Num()) / static_cast<float>(DefaultSampleRate);
	return true;
}

void UCCB_ProceduralFeelAudioBank::RequestAsyncSoundLoad(const TSoftObjectPtr<USoundBase>& AssetPtr)
{
	if (AssetPtr.IsNull() || AssetPtr.IsValid()) return;
	const FSoftObjectPath Path = AssetPtr.ToSoftObjectPath();
	if (!Path.IsValid() || PendingAsyncAudioPaths.Contains(Path)) return;
	if (!UAssetManager::IsInitialized()) return;

	PendingAsyncAudioPaths.Add(Path);
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		Path, FStreamableDelegate(), FStreamableManager::DefaultAsyncLoadPriority);
	if (Handle.IsValid())
	{
		AsyncPreloadHandles.Add(Handle);
	}
}

USoundBase* UCCB_ProceduralFeelAudioBank::ResolvePlayableSound(
	const TSoftObjectPtr<USoundBase>& OverrideAsset, FName FallbackCueKey)
{
	EnsureAudioObjectsCreated();

	if (!OverrideAsset.IsNull())
	{
		if (USoundBase* LoadedOverride = OverrideAsset.Get()) return LoadedOverride;
		// Non-blocking on hot combat path: kick off async load and use cached fallback for this frame.
		RequestAsyncSoundLoad(OverrideAsset);
	}

	if (!FallbackCueKey.IsNone())
	{
		if (const TObjectPtr<USoundBase>* CachedAsset = CachedDiskWaveAssets.Find(FallbackCueKey))
		{
			if (IsValid(*CachedAsset)) return *CachedAsset;
		}

		if (!MissingDiskWaveKeys.Contains(FallbackCueKey))
		{
			const FString AssetPath = FString::Printf(TEXT("/CoreCombat/Audio/Waves/%s.%s"),
				*FallbackCueKey.ToString(), *FallbackCueKey.ToString());
			if (USoundBase* DiskAsset = Cast<USoundBase>(StaticLoadObject(USoundBase::StaticClass(), nullptr, *AssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet)))
			{
				CachedDiskWaveAssets.Add(FallbackCueKey, DiskAsset);
				return DiskAsset;
			}
			MissingDiskWaveKeys.Add(FallbackCueKey);
		}

		if (const TObjectPtr<UCCB_OneShotProceduralSoundWave>* CachedWave = CachedProceduralWaves.Find(FallbackCueKey))
		{
			if (IsValid(*CachedWave)) return *CachedWave;
		}

		float DurationSec = 0.0f;
		if (TSharedPtr<const TArray<int16>, ESPMode::ThreadSafe> Samples = GetOrSynthesizeSamples(FallbackCueKey, DurationSec))
		{
			UCCB_OneShotProceduralSoundWave* ReusableWave = NewObject<UCCB_OneShotProceduralSoundWave>(this);
			ReusableWave->InitializeFromPCMTemplate(MoveTemp(Samples), DefaultSampleRate);
			CachedProceduralWaves.Add(FallbackCueKey, ReusableWave);
			return ReusableWave;
		}
	}

	return nullptr;
}

void UCCB_ProceduralFeelAudioBank::PlayWeaponFireAudio(
	const UObject* WorldContextObject,
	const FVector& MuzzleLocation,
	const UCCB_FeelProfile* FeelProfile,
	bool bMuzzleSuppressed,
	bool bIsLocalInstigator)
{
	if (!WorldContextObject) return;
	UWorld* World = WorldContextObject->GetWorld();
	if (!CanPlayAudioInWorld(World)) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableLayeredWeaponAudio) return;

	UCCB_ProceduralFeelAudioBank* Bank = Get();
	if (!Bank) return;

	const UCCB_FeelProfile* EffectiveProfile = FeelProfile ? FeelProfile : UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
	const FCCB_WeaponAudioLayers& Layers = EffectiveProfile->AudioLayers;
	const float PitchJitter = FMath::FRandRange(0.97f, 1.03f) * FMath::Clamp(Layers.CaliberPitchMultiplier, 0.4f, 2.2f);
	const float BaseVol = FMath::Clamp(Layers.CaliberVolumeMultiplier, 0.1f, 2.5f) * (bIsLocalInstigator ? 1.0f : 0.85f);

	const FName PrimaryKey = bMuzzleSuppressed
		? CCB_AudioCueKeys::Fire_Silenced
		: GetFireCueKeyForArchetype(Layers.AcousticArchetype);
	const TSoftObjectPtr<USoundBase>& PrimaryOverride = bMuzzleSuppressed ? Layers.SilencedFireSound : Layers.CloseFireSound;

	if (USoundBase* CloseSound = Bank->ResolvePlayableSound(PrimaryOverride, PrimaryKey))
	{
		UGameplayStatics::PlaySoundAtLocation(
			World, CloseSound, MuzzleLocation, FRotator::ZeroRotator,
			BaseVol, PitchJitter, 0.0f,
			Bank->GetCloseFireAttenuation(), Bank->GetWeaponFireConcurrency());
	}

	if (Layers.AcousticArchetype != ECCB_WeaponAcousticArchetype::Melee)
	{
		if (USoundBase* MechSound = Bank->ResolvePlayableSound(Layers.MechanicalLayerSound, CCB_AudioCueKeys::Fire_MechBolt))
		{
			UGameplayStatics::PlaySoundAtLocation(
				World, MechSound, MuzzleLocation, FRotator::ZeroRotator,
				BaseVol * (bIsLocalInstigator ? 0.36f : 0.18f), FMath::FRandRange(0.96f, 1.04f), 0.0f,
				Bank->GetCloseFireAttenuation(), Bank->GetFoleyAndTailConcurrency());
		}

		if (!bMuzzleSuppressed)
		{
			const TSoftObjectPtr<USoundBase>& TailOverride = !Layers.TailSound.IsNull() ? Layers.TailSound : Layers.DistantFireSound;
			if (USoundBase* TailSound = Bank->ResolvePlayableSound(TailOverride, CCB_AudioCueKeys::Fire_DistantTail))
			{
				UGameplayStatics::PlaySoundAtLocation(
					World, TailSound, MuzzleLocation, FRotator::ZeroRotator,
					BaseVol * 0.42f, PitchJitter * 0.96f, 0.0f,
					Bank->GetDistantTailAttenuation(), Bank->GetFoleyAndTailConcurrency());
			}
		}
	}
}

void UCCB_ProceduralFeelAudioBank::PlayTacticalFoley(
	const UObject* WorldContextObject,
	const FVector& WorldLocation,
	ECCB_TacticalFoleyType FoleyType,
	const UCCB_FeelProfile* FeelProfile,
	bool bPlay2DForLocalOwner)
{
	if (!WorldContextObject) return;
	UWorld* World = WorldContextObject->GetWorld();
	if (!CanPlayAudioInWorld(World)) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableLayeredWeaponAudio) return;

	UCCB_ProceduralFeelAudioBank* Bank = Get();
	if (!Bank) return;

	const UCCB_FeelProfile* EffectiveProfile = FeelProfile ? FeelProfile : UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
	const FCCB_WeaponAudioLayers& Layers = EffectiveProfile->AudioLayers;

	FName FallbackKey = CCB_AudioCueKeys::Foley_DryFire;
	TSoftObjectPtr<USoundBase> AssetOverride;
	float Vol = 0.72f;

	switch (FoleyType)
	{
	case ECCB_TacticalFoleyType::DryFireClick:
		FallbackKey = CCB_AudioCueKeys::Foley_DryFire;
		AssetOverride = Layers.DryFireSound;
		Vol = 0.80f;
		break;
	case ECCB_TacticalFoleyType::ReloadMagOut:
		FallbackKey = CCB_AudioCueKeys::Foley_MagOut;
		AssetOverride = Layers.MagOutSound;
		Vol = 0.76f;
		break;
	case ECCB_TacticalFoleyType::ReloadMagIn:
		FallbackKey = CCB_AudioCueKeys::Foley_MagIn;
		AssetOverride = Layers.MagInSound;
		Vol = 0.82f;
		break;
	case ECCB_TacticalFoleyType::ReloadBoltRack:
		FallbackKey = CCB_AudioCueKeys::Foley_BoltRack;
		AssetOverride = Layers.BoltRackSound;
		Vol = 0.85f;
		break;
	case ECCB_TacticalFoleyType::ReloadShellInsert:
		FallbackKey = CCB_AudioCueKeys::Foley_ShellInsert;
		AssetOverride = Layers.ShellInsertSound;
		Vol = 0.74f;
		break;
	case ECCB_TacticalFoleyType::FireModeClick:
		FallbackKey = CCB_AudioCueKeys::Foley_FireMode;
		AssetOverride = Layers.FireModeSwitchSound;
		Vol = 0.70f;
		break;
	case ECCB_TacticalFoleyType::AimIn:
		FallbackKey = CCB_AudioCueKeys::Foley_AimIn;
		AssetOverride = Layers.AimInSound;
		Vol = 0.42f;
		break;
	case ECCB_TacticalFoleyType::AimOut:
		FallbackKey = CCB_AudioCueKeys::Foley_AimOut;
		AssetOverride = Layers.AimOutSound;
		Vol = 0.38f;
		break;
	}

	USoundBase* Sound = Bank->ResolvePlayableSound(AssetOverride, FallbackKey);
	if (!Sound) return;

	const float Pitch = FMath::FRandRange(0.98f, 1.03f);
	if (bPlay2DForLocalOwner)
	{
		UGameplayStatics::PlaySound2D(World, Sound, Vol, Pitch, 0.0f, Bank->GetFoleyAndTailConcurrency());
	}
	else
	{
		UGameplayStatics::PlaySoundAtLocation(
			World, Sound, WorldLocation, FRotator::ZeroRotator,
			Vol * 0.75f, Pitch, 0.0f,
			Bank->GetCloseFireAttenuation(), Bank->GetFoleyAndTailConcurrency());
	}
}

void UCCB_ProceduralFeelAudioBank::PlayHitConfirmation2D(
	const UObject* WorldContextObject,
	ECCB_HitFeedbackTier Tier,
	const UCCB_FeelProfile* FeelProfile)
{
	if (!WorldContextObject) return;
	if (Tier == ECCB_HitFeedbackTier::None || Tier == ECCB_HitFeedbackTier::Environment) return;

	UWorld* World = WorldContextObject->GetWorld();
	if (!CanPlayAudioInWorld(World)) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableHitConfirmationAudio) return;

	UCCB_ProceduralFeelAudioBank* Bank = Get();
	if (!Bank) return;

	const UCCB_FeelProfile* EffectiveProfile = FeelProfile ? FeelProfile : UCCB_FeelProfile::GetFallbackProfileForTag(FGameplayTag());
	const FCCB_WeaponAudioLayers& Layers = EffectiveProfile->AudioLayers;

	FName CueKey = CCB_AudioCueKeys::Hit_Normal;
	TSoftObjectPtr<USoundBase> OverrideAsset = Layers.HitNormalSound;
	float Vol = 0.82f;

	switch (Tier)
	{
	case ECCB_HitFeedbackTier::KillConfirm:
		CueKey = CCB_AudioCueKeys::Hit_KillConfirm;
		OverrideAsset = Layers.HitKillConfirmSound;
		Vol = 1.0f;
		break;
	case ECCB_HitFeedbackTier::ArmorBroken:
		CueKey = CCB_AudioCueKeys::Hit_ArmorBreak;
		OverrideAsset = Layers.HitArmorBreakSound;
		Vol = 0.96f;
		break;
	case ECCB_HitFeedbackTier::Headshot:
		CueKey = CCB_AudioCueKeys::Hit_Headshot;
		OverrideAsset = Layers.HitHeadshotSound;
		Vol = 0.95f;
		break;
	case ECCB_HitFeedbackTier::ArmorHit:
		CueKey = CCB_AudioCueKeys::Hit_Armor;
		OverrideAsset = Layers.HitArmorSound;
		Vol = 0.86f;
		break;
	case ECCB_HitFeedbackTier::Normal:
	default:
		break;
	}

	if (USoundBase* HitSound = Bank->ResolvePlayableSound(OverrideAsset, CueKey))
	{
		UGameplayStatics::PlaySound2D(
			World, HitSound, Vol, FMath::FRandRange(0.985f, 1.02f), 0.0f, Bank->GetHitmarkerConcurrency());
	}
}

void UCCB_ProceduralFeelAudioBank::PlayShellBounce3D(
	const UObject* WorldContextObject,
	const FVector& BounceLocation,
	const UCCB_FeelProfile* FeelProfile,
	float VolumeScale)
{
	if (!WorldContextObject) return;
	UWorld* World = WorldContextObject->GetWorld();
	if (!CanPlayAudioInWorld(World)) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableLayeredWeaponAudio) return;

	UCCB_ProceduralFeelAudioBank* Bank = Get();
	if (!Bank) return;

	const TSoftObjectPtr<USoundBase> Override = FeelProfile ? FeelProfile->AudioLayers.ShellBounceSound : TSoftObjectPtr<USoundBase>();
	if (USoundBase* Sound = Bank->ResolvePlayableSound(Override, CCB_AudioCueKeys::Foley_ShellBounce))
	{
		UGameplayStatics::PlaySoundAtLocation(
			World, Sound, BounceLocation, FRotator::ZeroRotator,
			FMath::Clamp(VolumeScale * 0.48f, 0.05f, 1.0f), FMath::FRandRange(0.93f, 1.08f), 0.0f,
			Bank->GetCloseFireAttenuation(), Bank->GetShellBounceConcurrency());
	}
}

void UCCB_ProceduralFeelAudioBank::PlayBulletWhiz3D(
	const UObject* WorldContextObject,
	const FVector& ClosestPointOnRay,
	const UCCB_FeelProfile* FeelProfile)
{
	if (!WorldContextObject) return;
	UWorld* World = WorldContextObject->GetWorld();
	if (!CanPlayAudioInWorld(World)) return;
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableLayeredWeaponAudio) return;

	UCCB_ProceduralFeelAudioBank* Bank = Get();
	if (!Bank) return;

	const TSoftObjectPtr<USoundBase> Override = FeelProfile ? FeelProfile->AudioLayers.BulletWhizSound : TSoftObjectPtr<USoundBase>();
	if (USoundBase* Sound = Bank->ResolvePlayableSound(Override, CCB_AudioCueKeys::Foley_BulletWhiz))
	{
		UGameplayStatics::PlaySoundAtLocation(
			World, Sound, ClosestPointOnRay, FRotator::ZeroRotator,
			0.88f, FMath::FRandRange(0.94f, 1.07f), 0.0f,
			Bank->GetCloseFireAttenuation(), Bank->GetFoleyAndTailConcurrency());
	}
}
