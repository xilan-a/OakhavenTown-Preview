// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "AIController.h"
#include "CoreMinimal.h"
#include "Perception/AIPerceptionTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "EGA_NPCAIController.generated.h"

class AActor;
class APawn;
class UAIPerceptionComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UStateTree;
class UStateTreeAIComponent;

/**
 * Server-authoritative AI Controller bridging UE5 StateTree (`UStateTreeAIComponent`) and AI Perception
 * (`Sight` 2200cm/75deg + `Hearing` 2800cm) into `UEGA_AgentComponent` & `UEGA_SensoryTranscriberComponent`.
 *
 * Notice all StateTree execution and perception transcription execute strictly on `HasAuthority()` so
 * remote multiplayer clients never drive authoritative AI logic or memory writes.
 */
UCLASS(Blueprintable)
class EMBODIEDGAMEAGENT_API AEGA_NPCAIController : public AAIController
{
	GENERATED_BODY()

public:
	AEGA_NPCAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	/** Returns the primary StateTree AI BrainComponent owned by this controller. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|AI")
	UStateTreeAIComponent* GetStateTreeAIComponent() const { return StateTreeAIComponent; }

	/** Returns true when `StateTreeAIComponent` is valid, running, and unpaused. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|AI")
	bool IsStateTreeRunning() const;

	/**
	 * Suspends `StateTreeAIComponent` when this NPC demotes into `LOD3_MassCrowd` (`FEGA_LOD3CrowdPool` takeover).
	 * Safe to call repeatedly; executes only on `HasAuthority()`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	void StopStateTreeForLOD3(const FString& Reason = TEXT("LOD3"));

	/**
	 * Starts or resumes `StateTreeAIComponent` when returning from `LOD3_MassCrowd` into full simulation.
	 * Resolves and loads the Pawn's `UEGA_AgentComponent::ResolveDefaultStateTreeAsset()` when no tree is set yet.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	bool StartOrResumeStateTree();

	/** Updates `StateTreeAIComponent` component tick interval (seconds; `0.0f` ticks every frame) for LOD1/LOD2 throttling. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	void SetStateTreeTickInterval(float IntervalSeconds);

	/**
	 * Core perception bridge handler translating sensed actors/cues into `TranscribeWitnessedEvent`,
	 * `TranscribeDiscoveredCorpseOrScene`, live System 0 threat tracking, and immediate attitude reflexes.
	 * Exposed as callable for deterministic automated verification alongside `OnTargetPerceptionUpdated`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	bool ProcessPerceivedActorStimulus(
		AActor* PerceivedActor,
		bool bSuccessfullySensed,
		FName StimulusTagName = NAME_None,
		FVector StimulusLocation = FVector::ZeroVector);

	/**
	 * Re-evaluates actors currently perceived via Sight (or `OptionalSpecificActor`) against this NPC's stored
	 * `FearScore >= 85` relations, updating `SetLastPerceivedThreatActor` on recognition or clearing stale threat
	 * when a disguised culprit sheds their disguise (anti-omniscience safe).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	void RefreshPerceivedThreatsFromSight(AActor* OptionalSpecificActor = nullptr);

public:
	/** Default StateTree soft path used when the possessed Pawn's `UEGA_AgentComponent` specifies none. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "EmbodiedAgent|AI")
	TSoftObjectPtr<UStateTree> FallbackStateTreeAsset;

protected:
	/** Sight perception radius in centimeters (`2200 cm` default). */
	UPROPERTY(EditDefaultsOnly, Category = "EmbodiedAgent|AI|Perception", meta = (ClampMin = "100.0"))
	float SightRadiusCm = 2200.0f;

	/** Sight lose radius in centimeters (`2500 cm` default). */
	UPROPERTY(EditDefaultsOnly, Category = "EmbodiedAgent|AI|Perception", meta = (ClampMin = "100.0"))
	float LoseSightRadiusCm = 2500.0f;

	/** Sight peripheral vision half-angle in degrees (`75 deg` default -> `150 deg` full FOV cone). */
	UPROPERTY(EditDefaultsOnly, Category = "EmbodiedAgent|AI|Perception", meta = (ClampMin = "5.0", ClampMax = "180.0"))
	float SightPeripheralHalfAngleDeg = 75.0f;

	/** Hearing perception range in centimeters (`2800 cm` default). */
	UPROPERTY(EditDefaultsOnly, Category = "EmbodiedAgent|AI|Perception", meta = (ClampMin = "100.0"))
	float HearingRangeCm = 2800.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|AI")
	TObjectPtr<UStateTreeAIComponent> StateTreeAIComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|AI")
	TObjectPtr<UAIPerceptionComponent> AIPerceptionComponent = nullptr;

	UPROPERTY()
	TObjectPtr<UAISenseConfig_Sight> SightSenseConfig = nullptr;

	UPROPERTY()
	TObjectPtr<UAISenseConfig_Hearing> HearingSenseConfig = nullptr;

private:
	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

	void ConfigurePerceptionDefaults();
	bool EnsureStateTreeAssetAssigned(APawn* TargetPawn);
};
