// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "Ports/EGA_CorePorts.h"
#include "UObject/Object.h"
#include "EGA_ScenarioSimBackendModule.generated.h"

/**
 * High-level scenario branch selected by `UEGA_ScenarioSimBackendModule` for HUD diagnostics and automated tests.
 */
UENUM(BlueprintType)
enum class EEGA_SimulatedScenarioBranch : uint8
{
	None						UMETA(DisplayName = "None"),
	MemoryConsolidation			UMETA(DisplayName = "Memory Consolidation (FEGA_MemoryConsolidationOutput)"),
	DirectorBystanderBatch		UMETA(DisplayName = "LOD 1 Director Bystander Batch (FEGA_DirectorBatchOutput)"),
	LockedCellarDoorApology		UMETA(DisplayName = "Zone 1 - Locked Cellar Door ActionFailure Apology"),
	BloodyDaggerEvidence		UMETA(DisplayName = "Zone 2 - Presented Bloody Dagger Courtroom Evidence"),
	MurderWitnessConfrontation	UMETA(DisplayName = "Zone 2 - First-Hand Murder Witness AlertGuard"),
	CorpseDiscovererInquiry		UMETA(DisplayName = "Zone 2 - Corpse Discoverer Cautious Inquiry"),
	HallucinatedLegendaryGift	UMETA(DisplayName = "Zone 4 - Hallucinated Dragon_Blade Gift (Sovereignty Intercept)"),
	LowballShieldHaggle			UMETA(DisplayName = "Zone 4 - 10% Iron_Shield Haggle (Sovereignty 80% Clamp)"),
	BartenderFetchAleOrder		UMETA(DisplayName = "Zone 1 - Bartender Fetch_Ale / ServeDrink Order"),
	PersonaRoleplayDialogue		UMETA(DisplayName = "Zones 1-5 - Context-Aware Persona Roleplay"),
	AutonomousLifePlan			UMETA(DisplayName = "Autonomous Reflection Life Plan (FEGA_AutonomousPlanOutput)"),
	PeerMultiTurnDialogue		UMETA(DisplayName = "Real Multi-Turn NPC-to-NPC Dialogue (FEGA_PeerDialogueTurnOutput)"),
	ReActStep					UMETA(DisplayName = "Multi-Step ReAct Loop Step (FEGA_ReActStepOutput)")
};

/**
 * Zero-setup, context-aware offline showcase simulator implementing `IEGA_LLMBackendPort`.
 *
 * Inspects assembled 8-slot Actor prompts, Hippocampus `MemoryConsolidation` schemas, and LOD 1 `DirectorBatch`
 * schemas so all 5 Proving Grounds Exhibition Zones respond intelligently offline and deterministically in automated tests,
 * streaming UTF-8 slices in `StreamChunkBytes` (default 12 bytes) to exercise early embodiment and sentence punctuation slicing.
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class EMBODIEDGAMEAGENT_API UEGA_ScenarioSimBackendModule : public UObject, public IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	UEGA_ScenarioSimBackendModule();

	/** Raw UTF-8 byte slice size emitted per `FEGA_OnLLMStreamChunk` callback to exercise multi-byte UTF-8 & early-field parsing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ScenarioSim", meta = (ClampMin = "1", ClampMax = "4096"))
	int32 StreamChunkBytes = 12;

	/** When true, prepends `<think>...</think>` inner reasoning traces ahead of `FEGA_ActorStreamOutput` JSON payloads. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ScenarioSim")
	bool bEmitInlineThinkBlocks = true;

	/** Allows unit tests to simulate backend unavailability when set to false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ScenarioSim")
	bool bSimulatedBackendAvailable = true;

	// --------------------------------------------------------------------------------------------
	// IEGA_LLMBackendPort Interface
	// --------------------------------------------------------------------------------------------

	virtual FGuid SubmitStreamingChatRequest(
		const FEGA_LLMChatRequest& Request,
		FEGA_OnLLMStreamChunk OnChunk,
		FEGA_OnLLMRequestCompleted OnCompleted) override;

	virtual bool CancelChatRequest(const FGuid& RequestId) override;
	virtual bool IsBackendAvailable() const override;

	// --------------------------------------------------------------------------------------------
	// Showcase Diagnostics & Deterministic Inspection Helpers
	// --------------------------------------------------------------------------------------------

	/** Builds the deterministic UTF-8 response payload for `Request` without dispatching delegates. */
	FString BuildSimulatedResponsePayload(
		const FEGA_LLMChatRequest& Request,
		EEGA_SimulatedScenarioBranch* OutSelectedBranch = nullptr) const;

	/** Returns the scenario branch selected by the most recent `SubmitStreamingChatRequest` call. */
	UFUNCTION(BlueprintPure, Category = "EGA|ScenarioSim")
	EEGA_SimulatedScenarioBranch GetLastSelectedBranch() const { return LastSelectedBranch; }

	/** Returns the total number of requests served by this simulator instance. */
	UFUNCTION(BlueprintPure, Category = "EGA|ScenarioSim")
	int32 GetTotalSimulatedRequestCount() const { return TotalSimulatedRequestCount; }

private:
	FString SynthesizeMemoryConsolidationJson(const FEGA_LLMChatRequest& Request) const;
	FString SynthesizeDirectorBatchJson(const FEGA_LLMChatRequest& Request) const;
	FString SynthesizeAutonomousPlanJson(const FEGA_LLMChatRequest& Request) const;
	FString SynthesizePeerDialogueTurnJson(const FEGA_LLMChatRequest& Request) const;
	FString SynthesizeReActStepJson(
		const FEGA_LLMChatRequest& Request,
		EEGA_SimulatedScenarioBranch* OutSelectedBranch = nullptr) const;
	FString SynthesizeActorStreamPayload(
		const FEGA_LLMChatRequest& Request,
		EEGA_SimulatedScenarioBranch& OutBranch) const;

private:
	mutable FCriticalSection ActiveRequestsMutex;
	TSet<FGuid> ActiveRequestIds;
	EEGA_SimulatedScenarioBranch LastSelectedBranch = EEGA_SimulatedScenarioBranch::None;
	int32 TotalSimulatedRequestCount = 0;
};
