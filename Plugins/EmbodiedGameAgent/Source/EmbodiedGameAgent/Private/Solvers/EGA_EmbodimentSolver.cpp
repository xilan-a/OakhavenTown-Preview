// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_EmbodimentSolver.h"

#include "Math/UnrealMathUtility.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_StreamingFieldParser.h"
#include "Types/EGA_Tags.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace EGA_EmbodimentSolverInternal
{
	static IEGA_TTSPort* ResolveTTSPort(const TScriptInterface<IEGA_TTSPort>& Port)
	{
		if (IEGA_TTSPort* DirectInterface = Port.GetInterface()) return DirectInterface;
		return Cast<IEGA_TTSPort>(Port.GetObject());
	}

	static IEGA_LipSyncPort* ResolveLipSyncPort(const TScriptInterface<IEGA_LipSyncPort>& Port)
	{
		if (IEGA_LipSyncPort* DirectInterface = Port.GetInterface()) return DirectInterface;
		return Cast<IEGA_LipSyncPort>(Port.GetObject());
	}

	static bool IsAnxiousOrDeceptiveLeak(EEGA_MicroLeakEmotion LeakEmotion)
	{
		return LeakEmotion == EEGA_MicroLeakEmotion::GuiltTwitch
			|| LeakEmotion == EEGA_MicroLeakEmotion::Panic
			|| LeakEmotion == EEGA_MicroLeakEmotion::FearFlash;
	}
}

// ------------------------------------------------------------------------------------------------
// FEGA_VisemeCurveWeights
// ------------------------------------------------------------------------------------------------

void FEGA_VisemeCurveWeights::ClampInPlace()
{
	JawOpen = FMath::Clamp(JawOpen, 0.0f, 1.0f);
	LipsFunnel = FMath::Clamp(LipsFunnel, 0.0f, 1.0f);
	LipsPucker = FMath::Clamp(LipsPucker, 0.0f, 1.0f);
	LipCornerPull = FMath::Clamp(LipCornerPull, 0.0f, 1.0f);
	LipsPress = FMath::Clamp(LipsPress, 0.0f, 1.0f);
}

bool FEGA_VisemeCurveWeights::IsZeroed(float Tolerance) const
{
	return FMath::IsNearlyZero(JawOpen, Tolerance)
		&& FMath::IsNearlyZero(LipsFunnel, Tolerance)
		&& FMath::IsNearlyZero(LipsPucker, Tolerance)
		&& FMath::IsNearlyZero(LipCornerPull, Tolerance)
		&& FMath::IsNearlyZero(LipsPress, Tolerance);
}

// ------------------------------------------------------------------------------------------------
// Feature Gates
// ------------------------------------------------------------------------------------------------

bool FEGA_EmbodimentSolver::IsStreamingTTSEnabled()
{
	return IsStreamingTTSEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_EmbodimentSolver::IsStreamingTTSEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.EmbodimentAndLOD.bEnableStreamingChunkedTTS;
}

bool FEGA_EmbodimentSolver::IsAudioToVisemeEnabled()
{
	return IsAudioToVisemeEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_EmbodimentSolver::IsAudioToVisemeEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.EmbodimentAndLOD.bEnableAudioToVisemeLipSync;
}

bool FEGA_EmbodimentSolver::IsUpperFaceMicroExpressionEnabled()
{
	return IsUpperFaceMicroExpressionEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_EmbodimentSolver::IsUpperFaceMicroExpressionEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.EmbodimentAndLOD.bEnableUpperFaceMicroExpression;
}

bool FEGA_EmbodimentSolver::IsChooserGestureEnabled()
{
	return IsChooserGestureEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_EmbodimentSolver::IsChooserGestureEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.EmbodimentAndLOD.bEnableChooserGestureBlend;
}

// ------------------------------------------------------------------------------------------------
// Track 1: Streaming Sentence TTS Dispatch & 60FPS Audio-to-Viseme Lip-Sync Envelope
// ------------------------------------------------------------------------------------------------

float FEGA_EmbodimentSolver::ComputeNormalizedRMSEnvelope(TConstArrayView<float> NormalizedPCMSamples)
{
	if (NormalizedPCMSamples.IsEmpty()) return 0.0f;

	double SumSquares = 0.0;
	for (const float Sample : NormalizedPCMSamples)
	{
		const double ClampedSample = static_cast<double>(FMath::Clamp(Sample, -1.0f, 1.0f));
		SumSquares += ClampedSample * ClampedSample;
	}

	const float RawRms = static_cast<float>(FMath::Sqrt(SumSquares / static_cast<double>(NormalizedPCMSamples.Num())));
	if (RawRms <= SilenceRmsNoiseFloor) return 0.0f;

	// Perceptual speech gain maps typical [-0.25..0.25] conversational waveforms cleanly onto [0..1] viseme range
	return FMath::Clamp((RawRms - SilenceRmsNoiseFloor) * 2.65f, 0.0f, 1.0f);
}

float FEGA_EmbodimentSolver::ComputeZeroCrossingRate(TConstArrayView<float> NormalizedPCMSamples)
{
	if (NormalizedPCMSamples.Num() < 2) return 0.0f;

	int32 ZeroCrossings = 0;
	for (int32 Index = 1; Index < NormalizedPCMSamples.Num(); ++Index)
	{
		const float Prev = NormalizedPCMSamples[Index - 1];
		const float Curr = NormalizedPCMSamples[Index];
		if ((Prev >= 0.0f && Curr < 0.0f) || (Prev < 0.0f && Curr >= 0.0f))
		{
			++ZeroCrossings;
		}
	}

	return FMath::Clamp(
		static_cast<float>(ZeroCrossings) / static_cast<float>(NormalizedPCMSamples.Num() - 1),
		0.0f,
		1.0f);
}

FEGA_VisemeCurveWeights FEGA_EmbodimentSolver::ComputeVisemeFrameFromEnvelopeAndZCR(
	float RmsAmplitude01,
	float ZeroCrossingRate01)
{
	return ComputeVisemeFrameFromEnvelopeAndZCR(
		RmsAmplitude01,
		ZeroCrossingRate01,
		UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_VisemeCurveWeights FEGA_EmbodimentSolver::ComputeVisemeFrameFromEnvelopeAndZCR(
	float RmsAmplitude01,
	float ZeroCrossingRate01,
	const FEGA_FeatureConfig& Config)
{
	FEGA_VisemeCurveWeights Weights;
	if (!IsAudioToVisemeEnabled(Config)) return Weights;

	const float Energy = FMath::Clamp(RmsAmplitude01, 0.0f, 1.0f);
	if (Energy <= KINDA_SMALL_NUMBER) return Weights;

	const float Zcr = FMath::Clamp(ZeroCrossingRate01, 0.0f, 1.0f);
	const float VoicedFactor = FMath::Clamp(1.0f - (Zcr * 1.35f), 0.15f, 1.0f);
	const float SibilantFactor = FMath::Clamp(Zcr * 1.85f, 0.0f, 1.0f);

	Weights.JawOpen = Energy * (0.35f + 0.65f * VoicedFactor);
	Weights.LipsFunnel = Energy * 0.55f * VoicedFactor * (1.0f - 0.40f * SibilantFactor);
	Weights.LipsPucker = Energy * 0.42f * VoicedFactor * FMath::Clamp(1.0f - Energy * 0.45f, 0.2f, 1.0f);
	Weights.LipCornerPull = Energy * (0.20f + 0.70f * SibilantFactor);
	Weights.LipsPress = FMath::Clamp((1.0f - VoicedFactor) * 0.45f * Energy + (Energy < 0.22f ? Energy * 0.65f : 0.0f), 0.0f, 1.0f);
	Weights.ClampInPlace();
	return Weights;
}

FEGA_VisemeCurveWeights FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(TConstArrayView<float> NormalizedPCMSamples)
{
	return ComputeVisemeFrameFromPCM(NormalizedPCMSamples, UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_VisemeCurveWeights FEGA_EmbodimentSolver::ComputeVisemeFrameFromPCM(
	TConstArrayView<float> NormalizedPCMSamples,
	const FEGA_FeatureConfig& Config)
{
	FEGA_VisemeCurveWeights Weights;
	if (!IsAudioToVisemeEnabled(Config) || NormalizedPCMSamples.IsEmpty()) return Weights;

	const float Envelope01 = ComputeNormalizedRMSEnvelope(NormalizedPCMSamples);
	if (Envelope01 <= KINDA_SMALL_NUMBER) return Weights;

	const float Zcr01 = ComputeZeroCrossingRate(NormalizedPCMSamples);
	return ComputeVisemeFrameFromEnvelopeAndZCR(Envelope01, Zcr01, Config);
}

TArray<FString> FEGA_EmbodimentSolver::SplitSentenceForTTSPort(const FString& SpeechText)
{
	TArray<FString> Chunks;
	if (SpeechText.IsEmpty()) return Chunks;

	FString CurrentBuffer;
	CurrentBuffer.Reserve(SpeechText.Len());

	for (int32 Index = 0; Index < SpeechText.Len(); ++Index)
	{
		const TCHAR Ch = SpeechText[Index];
		if (Ch == TEXT('\r')) continue;

		if (Ch == TEXT('\n'))
		{
			FString TrimmedLine = CurrentBuffer;
			TrimmedLine.TrimStartAndEndInline();
			if (!TrimmedLine.IsEmpty())
			{
				Chunks.Add(MoveTemp(TrimmedLine));
			}
			CurrentBuffer.Reset();
			continue;
		}

		CurrentBuffer.AppendChar(Ch);
		if (FEGA_StreamingFieldParser::IsSentenceBoundaryPunctuation(Ch))
		{
			// Consume consecutive closing quotes/brackets or repeated punctuation (e.g. "？！" or "?!") into the same chunk
			while (Index + 1 < SpeechText.Len())
			{
				const TCHAR NextCh = SpeechText[Index + 1];
				if (FEGA_StreamingFieldParser::IsSentenceBoundaryPunctuation(NextCh)
					|| NextCh == TEXT('”')
					|| NextCh == TEXT('’')
					|| NextCh == TEXT('"')
					|| NextCh == TEXT('」')
					|| NextCh == TEXT('』'))
				{
					CurrentBuffer.AppendChar(NextCh);
					++Index;
				}
				else
				{
					break;
				}
			}

			FString TrimmedChunk = CurrentBuffer;
			TrimmedChunk.TrimStartAndEndInline();
			if (!TrimmedChunk.IsEmpty())
			{
				Chunks.Add(MoveTemp(TrimmedChunk));
			}
			CurrentBuffer.Reset();
		}
	}

	FString TrailingChunk = CurrentBuffer;
	TrailingChunk.TrimStartAndEndInline();
	if (!TrailingChunk.IsEmpty())
	{
		Chunks.Add(MoveTemp(TrailingChunk));
	}

	return Chunks;
}

int32 FEGA_EmbodimentSolver::DispatchSentenceToTTSAndLipSync(
	const FString& Sentence,
	EEGA_FaceEmotion Emotion,
	TScriptInterface<IEGA_TTSPort> TTSPort,
	TScriptInterface<IEGA_LipSyncPort> LipSyncPort)
{
	return DispatchSentenceToTTSAndLipSync(
		Sentence,
		Emotion,
		TTSPort,
		LipSyncPort,
		UEGA_DeveloperSettings::GetActiveConfig());
}

int32 FEGA_EmbodimentSolver::DispatchSentenceToTTSAndLipSync(
	const FString& Sentence,
	EEGA_FaceEmotion Emotion,
	TScriptInterface<IEGA_TTSPort> TTSPort,
	TScriptInterface<IEGA_LipSyncPort> LipSyncPort,
	const FEGA_FeatureConfig& Config,
	FName VoiceId,
	TArray<FGuid>* OutSynthesisRequestIds)
{
	if (OutSynthesisRequestIds)
	{
		OutSynthesisRequestIds->Reset();
	}

	IEGA_LipSyncPort* InitialLipSync = EGA_EmbodimentSolverInternal::ResolveLipSyncPort(LipSyncPort);
	const bool bAllowLipSync = IsAudioToVisemeEnabled(Config);
	if (!bAllowLipSync && InitialLipSync)
	{
		InitialLipSync->ResetVisemeState();
	}

	if (!IsStreamingTTSEnabled(Config)) return 0;

	IEGA_TTSPort* ResolvedTTS = EGA_EmbodimentSolverInternal::ResolveTTSPort(TTSPort);
	if (!ResolvedTTS) return 0;

	const TArray<FString> SentenceChunks = SplitSentenceForTTSPort(Sentence);
	if (SentenceChunks.IsEmpty()) return 0;

	TWeakObjectPtr<UObject> WeakLipSyncObj(LipSyncPort.GetObject());
	IEGA_LipSyncPort* NonUObjectLipSyncFallback = (LipSyncPort.GetObject() == nullptr) ? LipSyncPort.GetInterface() : nullptr;

	int32 DispatchedCount = 0;
	for (const FString& Chunk : SentenceChunks)
	{
		FEGA_OnTTSSynthesisCompleted OnChunkSynthesized;
		OnChunkSynthesized.BindLambda(
			[WeakLipSyncObj, NonUObjectLipSyncFallback, bAllowLipSync](
				const FGuid& /*RequestId*/,
				bool bSuccess,
				const TArray<float>& PcmSamples,
				int32 SampleRate)
			{
				IEGA_LipSyncPort* ActiveLipSync = nullptr;
				if (UObject* ValidObj = WeakLipSyncObj.Get())
				{
					ActiveLipSync = Cast<IEGA_LipSyncPort>(ValidObj);
				}
				else
				{
					ActiveLipSync = NonUObjectLipSyncFallback;
				}
				if (!ActiveLipSync) return;

				if (!bAllowLipSync)
				{
					ActiveLipSync->ResetVisemeState();
					return;
				}

				if (!bSuccess || PcmSamples.IsEmpty())
				{
					ActiveLipSync->ResetVisemeState();
					return;
				}

				ActiveLipSync->PushPcmSamplesToViseme(PcmSamples, FMath::Max(8000, SampleRate));
				const float NormalizedEnvelope = FEGA_EmbodimentSolver::ComputeNormalizedRMSEnvelope(PcmSamples);
				ActiveLipSync->PushAmplitudeEnvelopeToViseme(NormalizedEnvelope);
			});

		const FGuid RequestId = ResolvedTTS->SynthesizeSentenceChunk(Chunk, VoiceId, Emotion, MoveTemp(OnChunkSynthesized));
		if (OutSynthesisRequestIds && RequestId.IsValid())
		{
			OutSynthesisRequestIds->Add(RequestId);
		}
		++DispatchedCount;
	}

	return DispatchedCount;
}

// ------------------------------------------------------------------------------------------------
// Track 2: 0.35s Subconscious Upper-Face Micro-Leak -> Base FaceEmotion Crossfade
// ------------------------------------------------------------------------------------------------

FEGA_FacialBlendState FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
	EEGA_FaceEmotion BaseEmotion,
	EEGA_MicroLeakEmotion LeakEmotion,
	float ElapsedSinceEmbodimentSec)
{
	return EvaluateFacialEmotionBlend(
		BaseEmotion,
		LeakEmotion,
		ElapsedSinceEmbodimentSec,
		UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_FacialBlendState FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
	EEGA_FaceEmotion BaseEmotion,
	EEGA_MicroLeakEmotion LeakEmotion,
	float ElapsedSinceEmbodimentSec,
	const FEGA_FeatureConfig& Config)
{
	FEGA_FacialBlendState State;
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine)
	{
		State.UpperFaceLeakAlpha = 0.0f;
		State.LowerAndFullFaceBaseAlpha = 0.0f;
		State.ActiveLeak = EEGA_MicroLeakEmotion::None;
		State.ActiveBase = EEGA_FaceEmotion::Neutral;
		return State;
	}

	State.ActiveBase = BaseEmotion;
	if (!Config.EmbodimentAndLOD.bEnableUpperFaceMicroExpression || LeakEmotion == EEGA_MicroLeakEmotion::None)
	{
		State.UpperFaceLeakAlpha = 0.0f;
		State.LowerAndFullFaceBaseAlpha = 1.0f;
		State.ActiveLeak = EEGA_MicroLeakEmotion::None;
		return State;
	}

	const float LeakDuration = FMath::Max(0.05f, Config.EmbodimentAndLOD.LeakEmotionDurationSeconds);
	const float ClampedElapsed = FMath::Max(0.0f, ElapsedSinceEmbodimentSec);
	if (ClampedElapsed >= LeakDuration)
	{
		State.UpperFaceLeakAlpha = 0.0f;
		State.LowerAndFullFaceBaseAlpha = 1.0f;
		State.ActiveLeak = EEGA_MicroLeakEmotion::None;
		return State;
	}

	// Normalized progress u in [0, 1): holds > 0.5 through initial involuntary flash before smoothly decaying to 0.0
	const float NormalizedProgress = ClampedElapsed / LeakDuration;
	const float LeakAlpha = FMath::Clamp(1.0f - FMath::Pow(NormalizedProgress, 2.5f), 0.0f, 1.0f);

	State.UpperFaceLeakAlpha = LeakAlpha;
	State.LowerAndFullFaceBaseAlpha = FMath::Clamp(1.0f - LeakAlpha, 0.0f, 1.0f);
	State.ActiveLeak = LeakEmotion;
	return State;
}

// ------------------------------------------------------------------------------------------------
// Track 3: Procedural Eye Gaze & Lie/Fear Saccade IK Solver
// ------------------------------------------------------------------------------------------------

FEGA_EyeGazeState FEGA_EmbodimentSolver::EvaluateEyeGazeState(
	FVector HeadWorldLocation,
	FVector SpeakerTargetLocation,
	float FearScore,
	EEGA_MicroLeakEmotion LeakEmotion,
	bool bLieOrConflictActive,
	float TimeSeconds)
{
	return EvaluateEyeGazeState(
		HeadWorldLocation,
		SpeakerTargetLocation,
		FearScore,
		LeakEmotion,
		bLieOrConflictActive,
		TimeSeconds,
		UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_EyeGazeState FEGA_EmbodimentSolver::EvaluateEyeGazeState(
	FVector HeadWorldLocation,
	FVector SpeakerTargetLocation,
	float FearScore,
	EEGA_MicroLeakEmotion LeakEmotion,
	bool bLieOrConflictActive,
	float TimeSeconds,
	const FEGA_FeatureConfig& Config)
{
	FEGA_EyeGazeState Gaze;
	Gaze.WorldLookAtTarget = SpeakerTargetLocation;
	Gaze.SaccadeAngularOffset = FRotator::ZeroRotator;
	Gaze.BlinkRateMultiplier = 1.0f;
	Gaze.bGazeAverted = false;

	if (!IsUpperFaceMicroExpressionEnabled(Config)) return Gaze;

	const float ClampedFear = FMath::Clamp(FearScore, 0.0f, 100.0f);
	const bool bHighFear = (ClampedFear >= HighFearGazeThreshold);
	const bool bAnxiousLeak = EGA_EmbodimentSolverInternal::IsAnxiousOrDeceptiveLeak(LeakEmotion);
	if (!bHighFear && !bAnxiousLeak && !bLieOrConflictActive) return Gaze;

	Gaze.bGazeAverted = true;

	const float FearFactor = FMath::Clamp((ClampedFear - 40.0f) / 60.0f, 0.0f, 1.0f);
	const float LeakFactor = bAnxiousLeak ? 0.65f : 0.0f;
	const float LieFactor = bLieOrConflictActive ? 0.75f : 0.0f;
	const float StressIntensity = FMath::Clamp(FMath::Max3(FearFactor, LeakFactor, LieFactor), 0.55f, 1.0f);

	Gaze.BlinkRateMultiplier = FMath::Clamp(1.75f + (1.35f * StressIntensity), 1.0f, 5.0f);

	// Non-zero phase seeds guarantee immediate saccadic deflection even at TimeSeconds == 0.0f
	const float SaccadePitch = (-8.5f * StressIntensity) + (2.6f * FMath::Sin(TimeSeconds * 19.0f + 0.85f));
	const float LateralSign = (FMath::Cos(TimeSeconds * 7.5f + 0.35f) >= 0.0f) ? 1.0f : -1.0f;
	const float SaccadeYaw = (11.5f * StressIntensity * LateralSign) + (3.4f * FMath::Sin(TimeSeconds * 23.0f + 1.15f));
	Gaze.SaccadeAngularOffset = FRotator(SaccadePitch, SaccadeYaw, 0.0f);

	const FVector ToSpeaker = SpeakerTargetLocation - HeadWorldLocation;
	const double SpeakerDistance = FMath::Max(120.0, ToSpeaker.Size());
	const FVector ForwardDir = ToSpeaker.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector LateralRightDir = FVector::CrossProduct(FVector::UpVector, ForwardDir).GetSafeNormal();
	if (LateralRightDir.IsNearlyZero())
	{
		LateralRightDir = FVector::RightVector;
	}

	const double DownwardOffsetCm = SpeakerDistance * 0.24 * static_cast<double>(StressIntensity);
	const double LateralOffsetCm = SpeakerDistance * 0.30 * static_cast<double>(StressIntensity) * static_cast<double>(LateralSign);
	Gaze.WorldLookAtTarget = SpeakerTargetLocation
		- (FVector::UpVector * DownwardOffsetCm)
		+ (LateralRightDir * LateralOffsetCm);

	return Gaze;
}

// ------------------------------------------------------------------------------------------------
// Track 4: Chooser-Compatible Upper-Body `spine_01` Gesture Selector
// ------------------------------------------------------------------------------------------------

FEGA_UpperBodyGestureDescriptor FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
	EEGA_GestureIntent Gesture,
	EEGA_FaceEmotion Emotion,
	const FGameplayTagContainer& ActiveStateTags)
{
	return ResolveUpperBodyGesture(
		Gesture,
		Emotion,
		ActiveStateTags,
		UEGA_DeveloperSettings::GetActiveConfig());
}

FEGA_UpperBodyGestureDescriptor FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
	EEGA_GestureIntent Gesture,
	EEGA_FaceEmotion Emotion,
	const FGameplayTagContainer& ActiveStateTags,
	const FEGA_FeatureConfig& Config)
{
	FEGA_UpperBodyGestureDescriptor Descriptor;
	Descriptor.LayeredBoneName = TEXT("spine_01");
	Descriptor.MontageSlotName = TEXT("UpperBody");
	Descriptor.Gesture = Gesture;
	Descriptor.Emotion = Emotion;
	Descriptor.bPreservesLowerBodyLocomotion = true;

	for (const FGameplayTag& Tag : ActiveStateTags)
	{
		if (Tag.IsValid())
		{
			Descriptor.ChooserContextTags.AddTag(Tag);
		}
	}

	if (!IsChooserGestureEnabled(Config) || Gesture == EEGA_GestureIntent::None)
	{
		Descriptor.BlendWeight = 0.0f;
		Descriptor.PlayRate = 1.0f;
		return Descriptor;
	}

	switch (Gesture)
	{
	case EEGA_GestureIntent::SlamTable:
	case EEGA_GestureIntent::ReachWeapon:
	case EEGA_GestureIntent::PointFinger:
		Descriptor.BlendWeight = 1.0f;
		break;
	case EEGA_GestureIntent::CrossArms:
	case EEGA_GestureIntent::StepBack:
		Descriptor.BlendWeight = 0.92f;
		break;
	case EEGA_GestureIntent::Shrug:
	case EEGA_GestureIntent::WaveHand:
	case EEGA_GestureIntent::WipeCounter:
		Descriptor.BlendWeight = 0.85f;
		break;
	default:
		Descriptor.BlendWeight = 0.85f;
		break;
	}

	switch (Emotion)
	{
	case EEGA_FaceEmotion::Anger:
	case EEGA_FaceEmotion::Fear:
	case EEGA_FaceEmotion::Surprise:
		Descriptor.PlayRate = 1.15f;
		break;
	case EEGA_FaceEmotion::Sadness:
	case EEGA_FaceEmotion::Guilt:
		Descriptor.PlayRate = 0.88f;
		break;
	default:
		Descriptor.PlayRate = 1.0f;
		break;
	}

	if (Gesture == EEGA_GestureIntent::ReachWeapon)
	{
		Descriptor.ChooserContextTags.AddTag(EGA_Tags::State_WeaponDrawn);
	}
	else if (Gesture == EEGA_GestureIntent::StepBack && Emotion == EEGA_FaceEmotion::Fear)
	{
		Descriptor.ChooserContextTags.AddTag(EGA_Tags::State_Panicked);
	}

	return Descriptor;
}
