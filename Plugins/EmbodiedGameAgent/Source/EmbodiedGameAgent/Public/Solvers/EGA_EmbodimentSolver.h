// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "Ports/EGA_CorePorts.h"
#include "Types/EGA_CoreTypes.h"
#include "UObject/ScriptInterface.h"
#include "EGA_EmbodimentSolver.generated.h"

struct FEGA_FeatureConfig;

/**
 * Track 1 / Track 2 lower-face FACS / MetaHuman viseme curve weights solved at 60FPS from mono PCM audio (Master TDD v3.0 §7.3).
 * Strictly decoupled from LLM generation; all weights are normalized in [0.0, 1.0].
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_VisemeCurveWeights
{
	GENERATED_BODY()

	/** Primary jaw drop driven by voiced vowel RMS energy in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JawOpen = 0.0f;

	/** Open rounded lip funneling curve in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LipsFunnel = 0.0f;

	/** Narrow lip rounding / puckering curve in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LipsPucker = 0.0f;

	/** Lateral lip-corner spread driven by higher zero-crossing fricatives / front vowels in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LipCornerPull = 0.0f;

	/** Bilabial lip closure / consonant press curve in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LipsPress = 0.0f;

	/** Clamps all five viseme curve weights into [0.0, 1.0]. */
	void ClampInPlace();

	/** Returns true when all five viseme curves are within Tolerance of zero. */
	bool IsZeroed(float Tolerance = KINDA_SMALL_NUMBER) const;
};

/**
 * Track 2 upper-face subconscious micro-leak (`0.35s` flash) -> primary `FaceEmotion` blend state (Master TDD v3.0 §7.2, §7.3 & §9.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_FacialBlendState
{
	GENERATED_BODY()

	/** Blend weight in [0.0, 1.0] driving the involuntary upper-face micro-expression (`> 0.5` during initial flash window). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float UpperFaceLeakAlpha = 0.0f;

	/** Blend weight in [0.0, 1.0] driving the outward/masked primary `FaceEmotion` pose asset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LowerAndFullFaceBaseAlpha = 1.0f;

	/** Currently active subconscious micro-expression (`None` once the leak window expires or when micro-expressions are disabled). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	EEGA_MicroLeakEmotion ActiveLeak = EEGA_MicroLeakEmotion::None;

	/** Active outward primary emotion targeted on the MetaHuman face rig. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	EEGA_FaceEmotion ActiveBase = EEGA_FaceEmotion::Neutral;
};

/**
 * Track 3 procedural eyeball Control Rig IK target, nervous saccade offset, and blink-rate multiplier (Master TDD v3.0 §7.3 & §9.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_EyeGazeState
{
	GENERATED_BODY()

	/** World-space IK target point for the NPC's procedural eye/head aim solver. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	FVector WorldLookAtTarget = FVector::ZeroVector;

	/** High-frequency pupil saccade angular offset applied on top of eye aim when anxious, frightened, or lying. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	FRotator SaccadeAngularOffset = FRotator::ZeroRotator;

	/** Procedural eyelid blink frequency multiplier (`1.0` = calm baseline, `> 1.5` = elevated stress blinking). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float BlinkRateMultiplier = 1.0f;

	/** True when gaze is actively averted downward/laterally due to `FearScore >= 60`, guilt/panic leak, or active lie conflict. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	bool bGazeAverted = false;
};

/**
 * Track 4 UE5 Chooser-compatible upper-body layered gesture descriptor preserving GASP lower-body locomotion (Master TDD v3.0 §7.3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_UpperBodyGestureDescriptor
{
	GENERATED_BODY()

	/** Root spine bone for `Layered blend per bone` upper-body additive/override blending (`"spine_01"`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	FName LayeredBoneName = TEXT("spine_01");

	/** Animation Montage slot routed above the pelvis (`"UpperBody"`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	FName MontageSlotName = TEXT("UpperBody");

	/** Upper-body layer blend weight in [0.0, 1.0] (`0.0` when `Gesture == None` or Chooser gesture blend is disabled). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BlendWeight = 0.0f;

	/** Emotion-modulated montage playback rate (`1.0` neutral baseline). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float PlayRate = 1.0f;

	/** Context tags forwarded into the UE5 Chooser Table alongside `Gesture` and `Emotion`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment", meta = (Categories = "EGA"))
	FGameplayTagContainer ChooserContextTags;

	/** Resolved semantic gesture enum routed into the Chooser Table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** Resolved primary emotion accompanying the gesture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	EEGA_FaceEmotion Emotion = EEGA_FaceEmotion::Neutral;

	/** Always true: upper-body `spine_01` layering leaves GASP lower-body locomotion & foot-placement intact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Embodiment")
	bool bPreservesLowerBodyLocomotion = true;
};

/**
 * Stateless, deterministic System 0 C++ 4-Track MetaHuman Embodiment Solver (Master TDD v3.0 §7.3, §9.1 & §9.4).
 *
 * Strictly enforces Zero-Fake-Switch feature gates (`bEnableEmergentAgentEngine`, `bEnableStreamingChunkedTTS`,
 * `bEnableAudioToVisemeLipSync`, `bEnableUpperFaceMicroExpression`, `bEnableChooserGestureBlend`, `LeakEmotionDurationSeconds`)
 * and guarantees zero LLM involvement in bone, curve, or IK math (Anti-Drift Rule #6).
 */
struct EMBODIEDGAMEAGENT_API FEGA_EmbodimentSolver
{
	/** Fear score threshold (`[0..100]`) at or above which procedural eye IK enters anxious gaze aversion & saccades. */
	static constexpr float HighFearGazeThreshold = 60.0f;

	/** Noise-floor RMS threshold below which mono PCM audio is treated as rest-pose silence. */
	static constexpr float SilenceRmsNoiseFloor = 0.004f;

	// --------------------------------------------------------------------------------------------
	// Zero-Fake-Switch Feature Gate Queries
	// --------------------------------------------------------------------------------------------

	static bool IsStreamingTTSEnabled();
	static bool IsStreamingTTSEnabled(const FEGA_FeatureConfig& Config);

	static bool IsAudioToVisemeEnabled();
	static bool IsAudioToVisemeEnabled(const FEGA_FeatureConfig& Config);

	static bool IsUpperFaceMicroExpressionEnabled();
	static bool IsUpperFaceMicroExpressionEnabled(const FEGA_FeatureConfig& Config);

	static bool IsChooserGestureEnabled();
	static bool IsChooserGestureEnabled(const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Track 1: Streaming Sentence TTS Dispatch & 60FPS Audio-to-Viseme Lip-Sync Envelope
	// --------------------------------------------------------------------------------------------

	/** Computes normalized perceptual speech RMS envelope in [0.0, 1.0] from mono PCM float samples `[-1..1]`. */
	static float ComputeNormalizedRMSEnvelope(TConstArrayView<float> NormalizedPCMSamples);

	/** Computes normalized zero-crossing rate in [0.0, 1.0] distinguishing voiced vowels from sibilants/fricatives. */
	static float ComputeZeroCrossingRate(TConstArrayView<float> NormalizedPCMSamples);

	/** Solves clamped `[0, 1]` viseme curve weights from normalized RMS amplitude and zero-crossing rate. */
	static FEGA_VisemeCurveWeights ComputeVisemeFrameFromEnvelopeAndZCR(
		float RmsAmplitude01,
		float ZeroCrossingRate01);

	static FEGA_VisemeCurveWeights ComputeVisemeFrameFromEnvelopeAndZCR(
		float RmsAmplitude01,
		float ZeroCrossingRate01,
		const FEGA_FeatureConfig& Config);

	/** Solves clamped `[0, 1]` viseme curve weights directly from mono PCM samples (returns zeroed curves when disabled). */
	static FEGA_VisemeCurveWeights ComputeVisemeFrameFromPCM(TConstArrayView<float> NormalizedPCMSamples);
	static FEGA_VisemeCurveWeights ComputeVisemeFrameFromPCM(
		TConstArrayView<float> NormalizedPCMSamples,
		const FEGA_FeatureConfig& Config);

	/** Splits spoken dialogue into punctuation-bounded sentence chunks suitable for low-latency streaming TTS. */
	static TArray<FString> SplitSentenceForTTSPort(const FString& SpeechText);

	/**
	 * Slices `Sentence` on punctuation boundaries, synthesizes each chunk via `TTSPort` (when `bEnableStreamingChunkedTTS` is enabled),
	 * and feeds synthesized PCM waveforms + amplitude envelopes into `LipSyncPort` (when `bEnableAudioToVisemeLipSync` is enabled).
	 * @return Number of sentence chunks dispatched to `TTSPort`.
	 */
	static int32 DispatchSentenceToTTSAndLipSync(
		const FString& Sentence,
		EEGA_FaceEmotion Emotion,
		TScriptInterface<IEGA_TTSPort> TTSPort,
		TScriptInterface<IEGA_LipSyncPort> LipSyncPort);

	static int32 DispatchSentenceToTTSAndLipSync(
		const FString& Sentence,
		EEGA_FaceEmotion Emotion,
		TScriptInterface<IEGA_TTSPort> TTSPort,
		TScriptInterface<IEGA_LipSyncPort> LipSyncPort,
		const FEGA_FeatureConfig& Config,
		FName VoiceId = NAME_None,
		TArray<FGuid>* OutSynthesisRequestIds = nullptr);

	// --------------------------------------------------------------------------------------------
	// Track 2: 0.35s Subconscious Upper-Face Micro-Leak -> Base FaceEmotion Crossfade
	// --------------------------------------------------------------------------------------------

	/** Evaluates the `[0, LeakEmotionDurationSeconds)` involuntary micro-leak flash and smooth crossfade into `BaseEmotion`. */
	static FEGA_FacialBlendState EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion BaseEmotion,
		EEGA_MicroLeakEmotion LeakEmotion,
		float ElapsedSinceEmbodimentSec);

	static FEGA_FacialBlendState EvaluateFacialEmotionBlend(
		EEGA_FaceEmotion BaseEmotion,
		EEGA_MicroLeakEmotion LeakEmotion,
		float ElapsedSinceEmbodimentSec,
		const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Track 3: Procedural Eye Gaze & Lie/Fear Saccade IK Solver
	// --------------------------------------------------------------------------------------------

	/**
	 * Solves procedural eye look-at target, pupil saccade offset, and blink-rate multiplier:
	 * - Steady speaker eye contact under calm/honest conditions.
	 * - Downward/lateral gaze aversion + rapid pupil saccades + elevated blink rate when `FearScore >= 60.0f`,
	 *   `LeakEmotion` is `GuiltTwitch`/`Panic`/`FearFlash`, or `bLieOrConflictActive == true`.
	 */
	static FEGA_EyeGazeState EvaluateEyeGazeState(
		FVector HeadWorldLocation,
		FVector SpeakerTargetLocation,
		float FearScore,
		EEGA_MicroLeakEmotion LeakEmotion,
		bool bLieOrConflictActive,
		float TimeSeconds);

	static FEGA_EyeGazeState EvaluateEyeGazeState(
		FVector HeadWorldLocation,
		FVector SpeakerTargetLocation,
		float FearScore,
		EEGA_MicroLeakEmotion LeakEmotion,
		bool bLieOrConflictActive,
		float TimeSeconds,
		const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Track 4: Chooser-Compatible Upper-Body `spine_01` Gesture Selector
	// --------------------------------------------------------------------------------------------

	/** Resolves upper-body `spine_01` layered Chooser gesture parameters without disturbing GASP lower-body locomotion. */
	static FEGA_UpperBodyGestureDescriptor ResolveUpperBodyGesture(
		EEGA_GestureIntent Gesture,
		EEGA_FaceEmotion Emotion,
		const FGameplayTagContainer& ActiveStateTags);

	static FEGA_UpperBodyGestureDescriptor ResolveUpperBodyGesture(
		EEGA_GestureIntent Gesture,
		EEGA_FaceEmotion Emotion,
		const FGameplayTagContainer& ActiveStateTags,
		const FEGA_FeatureConfig& Config);
};
