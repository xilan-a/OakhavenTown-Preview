// Copyright Cooker Project. All Rights Reserved.

#include "Animation/EGA_NPCAnimInstance.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_Tags.h"

void UEGA_NPCAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedFeatureConfig = UEGA_DeveloperSettings::GetActiveConfig();
	ElapsedSinceEmbodimentSec = 0.0f;
	LastObservedEmbodimentSequence = 0;
}

void UEGA_NPCAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	AActor* TargetActor = TryGetPawnOwner();
	if (!IsValid(TargetActor)) TargetActor = GetOwningActor();
	RefreshEmbodimentSnapshotFromActor(TargetActor, DeltaSeconds);
}

void UEGA_NPCAnimInstance::RefreshEmbodimentSnapshotFromActor(AActor* TargetActor, float DeltaSeconds)
{
	const float ClampedDelta = FMath::Max(0.0f, DeltaSeconds);
	CachedFeatureConfig = UEGA_DeveloperSettings::GetActiveConfig();

	if (!IsValid(TargetActor))
	{
		GroundSpeed2D = 0.0f;
		bCachedHasGazeTarget = false;
		CachedWorldTimeSeconds += ClampedDelta;
		return;
	}

	GroundSpeed2D = TargetActor->GetVelocity().Size2D();
	if (const UWorld* World = TargetActor->GetWorld())
	{
		CachedWorldTimeSeconds = static_cast<float>(World->GetTimeSeconds());
	}
	else
	{
		CachedWorldTimeSeconds += ClampedDelta;
	}

	FVector ResolvedHeadLoc = TargetActor->GetActorLocation() + FVector(0.0f, 0.0f, FallbackEyeHeightOffsetCm);
	if (const USkeletalMeshComponent* SkelMesh = GetSkelMeshComponent())
	{
		if (!HeadSocketName.IsNone() && SkelMesh->DoesSocketExist(HeadSocketName))
		{
			ResolvedHeadLoc = SkelMesh->GetSocketLocation(HeadSocketName);
		}
	}
	CachedHeadWorldLocation = ResolvedHeadLoc;

	const UEGA_AgentComponent* AgentComp = TargetActor->FindComponentByClass<UEGA_AgentComponent>();
	if (!IsValid(AgentComp))
	{
		CachedBaseEmotion = EEGA_FaceEmotion::Neutral;
		CachedLeakEmotion = EEGA_MicroLeakEmotion::None;
		CachedGestureIntent = EEGA_GestureIntent::None;
		CachedActiveStateTags.Reset();
		CachedFearScore0To100 = 0.0f;
		bCachedLieOrConflictActive = false;
		bCachedHasGazeTarget = false;
		CachedSpeakerTargetLocation = CachedHeadWorldLocation + TargetActor->GetActorForwardVector() * 200.0f;
		return;
	}

	const FEGA_ReplicatedEmbodimentState& Embodiment = AgentComp->GetReplicatedEmbodiment();
	if (Embodiment.EmbodimentSequence != LastObservedEmbodimentSequence)
	{
		LastObservedEmbodimentSequence = Embodiment.EmbodimentSequence;
		ElapsedSinceEmbodimentSec = 0.0f;
	}
	else
	{
		ElapsedSinceEmbodimentSec += ClampedDelta;
	}

	CachedBaseEmotion = Embodiment.FaceEmotion;
	CachedLeakEmotion = Embodiment.LeakEmotion;
	CachedGestureIntent = Embodiment.Gesture;
	CachedActiveStateTags = AgentComp->ActiveStateTags;

	bCachedLieOrConflictActive =
		(CachedLeakEmotion == EEGA_MicroLeakEmotion::GuiltTwitch) ||
		(CachedLeakEmotion == EEGA_MicroLeakEmotion::FearFlash) ||
		(CachedLeakEmotion == EEGA_MicroLeakEmotion::Panic) ||
		(CachedBaseEmotion == EEGA_FaceEmotion::Guilt);

	float DerivedFear0To100 = CachedActiveStateTags.HasTag(EGA_Tags::State_Panicked) ? 85.0f : 0.0f;
	const FEGA_ReplicatedAttitudeSnapshot& AttitudeSnap = AgentComp->GetReplicatedAttitudeSnapshot();
	DerivedFear0To100 = FMath::Max(DerivedFear0To100, FMath::Clamp(AttitudeSnap.FearScore, 0.0f, 100.0f));
	if (AgentComp->HasAgentAuthority() && AttitudeSnap.SubjectKey.IsNone())
	{
		FEGA_NPCSubjectRelationRow Relation;
		bool bIgnored = false;
		if (AgentComp->QueryCachedSubjectAttitude(NAME_None, Relation, bIgnored, /*bUseThrottledCache=*/true))
		{
			DerivedFear0To100 = FMath::Max(DerivedFear0To100, FMath::Clamp(Relation.FearScore, 0.0f, 100.0f));
		}
	}
	CachedFearScore0To100 = DerivedFear0To100;

	// Use replicated actor pointer safely on clients & server — zero AIController dereference!
	AActor* GazeTargetActor = AgentComp->GetReplicatedGazeTargetActor();
	if (!IsValid(GazeTargetActor) && AgentComp->HasAgentAuthority())
	{
		GazeTargetActor = AgentComp->GetCurrentSubjectTargetActor();
	}

	if (IsValid(GazeTargetActor))
	{
		CachedSpeakerTargetLocation = GazeTargetActor->GetActorLocation() + FVector(0.0f, 0.0f, TargetEyeHeightOffsetCm);
		bCachedHasGazeTarget = true;
	}
	else
	{
		CachedSpeakerTargetLocation = CachedHeadWorldLocation + TargetActor->GetActorForwardVector() * 200.0f;
		bCachedHasGazeTarget = false;
	}
}

void UEGA_NPCAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	EvaluateEmbodimentThreadSafe(DeltaSeconds);
}

void UEGA_NPCAnimInstance::EvaluateEmbodimentThreadSafe(float /*DeltaSeconds*/)
{
	// Pure deterministic solver math on cached snapshot data only — zero UObject/World/AIController access!
	FacialBlendState = FEGA_EmbodimentSolver::EvaluateFacialEmotionBlend(
		CachedBaseEmotion,
		CachedLeakEmotion,
		ElapsedSinceEmbodimentSec,
		CachedFeatureConfig);

	EyeGazeState = FEGA_EmbodimentSolver::EvaluateEyeGazeState(
		CachedHeadWorldLocation,
		CachedSpeakerTargetLocation,
		CachedFearScore0To100,
		CachedLeakEmotion,
		bCachedLieOrConflictActive,
		CachedWorldTimeSeconds,
		CachedFeatureConfig);

	UpperBodyGesture = FEGA_EmbodimentSolver::ResolveUpperBodyGesture(
		CachedGestureIntent,
		CachedBaseEmotion,
		CachedActiveStateTags,
		CachedFeatureConfig);

	UpperFaceLeakAlpha = FacialBlendState.UpperFaceLeakAlpha;
	BaseEmotionAlpha = FacialBlendState.LowerAndFullFaceBaseAlpha;
	ActiveFaceEmotion = FacialBlendState.ActiveBase;
	ActiveLeakEmotion = FacialBlendState.ActiveLeak;

	ActiveGestureIntent = UpperBodyGesture.Gesture;
	UpperBodyBlendWeight = UpperBodyGesture.BlendWeight;
	UpperBodyPlayRate = UpperBodyGesture.PlayRate;

	LookAtTargetWorld = EyeGazeState.WorldLookAtTarget;
	EyeSaccadeOffset = EyeGazeState.SaccadeAngularOffset;
	BlinkRateMultiplier = EyeGazeState.BlinkRateMultiplier;
	bGazeAverted = EyeGazeState.bGazeAverted;
	bHasGazeTarget = bCachedHasGazeTarget;
}

void UEGA_NPCAnimInstance::ApplyVisemeFrameFromAudio(float RmsAmplitude01, float ZeroCrossingRate01)
{
	VisemeWeights = FEGA_EmbodimentSolver::ComputeVisemeFrameFromEnvelopeAndZCR(
		RmsAmplitude01,
		ZeroCrossingRate01,
		CachedFeatureConfig);
}

void UEGA_NPCAnimInstance::ResetVisemeWeights()
{
	VisemeWeights = FEGA_VisemeCurveWeights();
}
