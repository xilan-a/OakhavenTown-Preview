// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "Animation/AnimInstance.h"
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Solvers/EGA_EmbodimentSolver.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_NPCAnimInstance.generated.h"

class AActor;

/**
 * Thread-safe AnimInstance base for Embodied Agent NPCs (`Animation/` closed-set runtime class).
 *
 * Multiplayer & Thread-Safety Design:
 * - GameThread (`NativeUpdateAnimation`): gathers a pure-data snapshot strictly from replicated
 *   `UEGA_AgentComponent::GetReplicatedEmbodiment()`, `GetReplicatedGazeTargetActor()`, and Pawn geometry.
 *   Never dereferences `AIController` (unavailable on `NM_Client`) or disk databases.
 * - Worker Thread (`NativeThreadSafeUpdateAnimation`): runs deterministic `FEGA_EmbodimentSolver`
 *   functions (`EvaluateFacialEmotionBlend`, `EvaluateEyeGazeState`, `ResolveUpperBodyGesture`) on the
 *   cached snapshot and writes AnimBP/Chooser/ControlRig-ready outputs.
 */
UCLASS(Blueprintable)
class EMBODIEDGAMEAGENT_API UEGA_NPCAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

	/** GameThread snapshot helper directly callable in headless tests for a target NPC actor. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Animation")
	void RefreshEmbodimentSnapshotFromActor(AActor* TargetActor, float DeltaSeconds);

	/** Thread-safe solver evaluation helper executing Track 2-4 `FEGA_EmbodimentSolver` from cached snapshot data. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Animation")
	void EvaluateEmbodimentThreadSafe(float DeltaSeconds);

	/** Pushes normalized PCM amplitude & zero-crossing weights into `VisemeWeights` (Track 1 real-time lip-sync). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Animation")
	void ApplyVisemeFrameFromAudio(float RmsAmplitude01, float ZeroCrossingRate01);

	/** Resets lower-face viseme curves to neutral rest pose when TTS playback completes. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Animation")
	void ResetVisemeWeights();

public:
	/** Skeletal socket name used as the origin for procedural eye LookAt vectors (`head` fallback to capsule eye offset). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Animation|Config")
	FName HeadSocketName = TEXT("head");

	/** Fallback vertical eye height offset above Actor origin (cm) when `HeadSocketName` does not exist on the mesh. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Animation|Config", meta = (ClampMin = "0.0"))
	float FallbackEyeHeightOffsetCm = 152.0f;

	/** Vertical eye height offset added to gaze target actor origins when aiming at another character. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Animation|Config", meta = (ClampMin = "0.0"))
	float TargetEyeHeightOffsetCm = 150.0f;

	// --------------------------------------------------------------------------------------------
	// AnimGraph / Chooser / MetaHuman Control Rig Read-Only Outputs (Thread-Safe Updated)
	// --------------------------------------------------------------------------------------------

	/** Track 2 full facial emotion & 0.35s micro-leak crossfade output. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FEGA_FacialBlendState FacialBlendState;

	/** Track 3 procedural eye IK target, pupil saccades, and blink multiplier. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FEGA_EyeGazeState EyeGazeState;

	/** Track 4 Chooser-compatible `spine_01` upper-body gesture descriptor (preserves lower-body locomotion). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FEGA_UpperBodyGestureDescriptor UpperBodyGesture;

	/** Track 1 lower-face lip-sync curve weights in `[0..1]`. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FEGA_VisemeCurveWeights VisemeWeights;

	/** Convenience unpacked upper-face micro-leak alpha in `[0..1]`. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float UpperFaceLeakAlpha = 0.0f;

	/** Convenience unpacked primary facial emotion blend alpha in `[0..1]`. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float BaseEmotionAlpha = 1.0f;

	/** Convenience unpacked active outward emotion enum. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	EEGA_FaceEmotion ActiveFaceEmotion = EEGA_FaceEmotion::Neutral;

	/** Convenience unpacked subconscious micro-leak enum. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	EEGA_MicroLeakEmotion ActiveLeakEmotion = EEGA_MicroLeakEmotion::None;

	/** Convenience unpacked Chooser gesture enum. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	EEGA_GestureIntent ActiveGestureIntent = EEGA_GestureIntent::None;

	/** Convenience unpacked upper-body blend weight `[0..1]`. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float UpperBodyBlendWeight = 0.0f;

	/** Convenience unpacked upper-body montage playback rate. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float UpperBodyPlayRate = 1.0f;

	/** Convenience unpacked world-space eye/head LookAt target position. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FVector LookAtTargetWorld = FVector::ZeroVector;

	/** Convenience unpacked pupil saccade angular offset. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	FRotator EyeSaccadeOffset = FRotator::ZeroRotator;

	/** Convenience unpacked eyelid blink-rate multiplier (`1.0` = calm baseline). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float BlinkRateMultiplier = 1.0f;

	/** True when eye gaze is averted due to high fear, lie conflict, or panic/guilt leak. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	bool bGazeAverted = false;

	/** True when a valid interlocutor/threat gaze target actor is tracked. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	bool bHasGazeTarget = false;

	/** Planar 2D ground movement speed (cm/s) for locomotion blend spaces. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Outputs")
	float GroundSpeed2D = 0.0f;

protected:
	/** GameThread-snapshotted `ActiveStateTags` forwarded into Track 4 Chooser evaluation. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "EmbodiedAgent|Animation|Snapshot", meta = (Categories = "EGA"))
	FGameplayTagContainer CachedActiveStateTags;

private:
	uint32 LastObservedEmbodimentSequence = 0;
	float ElapsedSinceEmbodimentSec = 0.0f;
	float CachedWorldTimeSeconds = 0.0f;
	float CachedFearScore0To100 = 0.0f;
	bool bCachedLieOrConflictActive = false;
	bool bCachedHasGazeTarget = false;

	EEGA_FaceEmotion CachedBaseEmotion = EEGA_FaceEmotion::Neutral;
	EEGA_MicroLeakEmotion CachedLeakEmotion = EEGA_MicroLeakEmotion::None;
	EEGA_GestureIntent CachedGestureIntent = EEGA_GestureIntent::None;

	FVector CachedHeadWorldLocation = FVector::ZeroVector;
	FVector CachedSpeakerTargetLocation = FVector(200.0f, 0.0f, 150.0f);
	FEGA_FeatureConfig CachedFeatureConfig;
};
