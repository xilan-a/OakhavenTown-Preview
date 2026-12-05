// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "EGA_PlayerDialogueComponent.generated.h"

class AActor;

/**
 * Per-player private dialogue session state replicated strictly via `COND_OwnerOnly` (Master TDD v3.0 §10.3 & `AGENTS.md`).
 * Prevents cross-player leakage of private haggle prices, sovereignty verdicts, turn IDs, or per-subject quarantine status!
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PrivateDialogueSessionState
{
	GENERATED_BODY()

	/** Canonical NPC identifier of the active or most recent dialogue partner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	FName ActiveNPCId = NAME_None;

	/** Authoritative TurnId of the player's latest dialogue submission (used for SFT/DPO quality labeling). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	FGuid LastTurnId;

	/** Sovereignty Gate verdict from the latest MCP tool arbitration on this player's session. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	EEGA_SovereigntyVerdict LastToolVerdict = EEGA_SovereigntyVerdict::Approved;

	/** Authoritative unit price after `MinTradePriceFloorRatio` clamp (`0.0f` when no priced trade occurred). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	float LastClampedUnitPrice = 0.0f;

	/** True when `ActiveNPCId` has quarantined/ignored this specific player (`State_IgnorePlayer`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	bool bIsQuarantinedByActiveNPC = false;

	/** Latest NPC response summary, local fallback bark, or Sovereignty Gate rejection feedback for owner HUD display. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Session")
	FString LastRejectionOrStatusMessage;
};

/** Broadcast on owning Client & Server whenever `PrivateSessionState` updates. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGAPrivateSessionUpdated,
	const FEGA_PrivateDialogueSessionState& /*SessionState*/);

/**
 * Multiplayer Player Dialogue Component attached to `APlayerController` or `APawn` (Master TDD v3.0 §8.1 & §10.3).
 *
 * Guarantees:
 * 1. `PrivateSessionState` replicates exclusively to the owning player via `DOREPLIFETIME_CONDITION(..., COND_OwnerOnly)`.
 * 2. `RequestSendDialogueToNPC` performs a 0ms client-side `FEGA_InputSanitizer` pre-check before sending `Server_SubmitDialogueToNPC`.
 * 3. `Server_SubmitDialogueToNPC` resolves the canonical `SubjectKey` strictly on the Server from the owning `APlayerController` /
 *    `APlayerState` / `APawn`, NEVER trusting client-supplied player identifiers!
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENT_API UEGA_PlayerDialogueComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEGA_PlayerDialogueComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Owner-only replicated dialogue session telemetry, haggle verdict, and quarantine state (`COND_OwnerOnly`). */
	UPROPERTY(ReplicatedUsing = OnRep_PrivateSessionState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Session")
	FEGA_PrivateDialogueSessionState PrivateSessionState;

	/** Native delegate fired on owning Client & Server whenever `PrivateSessionState` updates. */
	FOnEGAPrivateSessionUpdated OnPrivateSessionUpdated;

public:
	/** Hard protocol character cap enforced inside `Server_SubmitDialogueToNPC_Validate` against Reliable RPC flooding. */
	static constexpr int32 MaxPlayerInputChars = 2048;

	/** Server-authoritative maximum distance in centimeters allowed to initiate dialogue with an NPC (`0.0f` disables check). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Dialogue", meta = (ClampMin = "0.0"))
	float MaxDialogueInteractDistanceCm = 3000.0f;

	/** Returns true when running with authoritative server permissions (`HasAuthority()` and not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	bool HasDialogueAuthority() const;

	/** Optional authority override for deterministic headless unit tests. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Server-authoritative canonical `SubjectKey` override (ignored on clients; useful for dedicated server login or headless tests). */
	void SetServerCanonicalSubjectKey(FName InServerSubjectKey);

	/** Resolves canonical server-side `SubjectKey` from `APlayerController`/`APlayerState`/`APawn` without trusting client input. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	FName ResolveCanonicalServerSubjectKey() const;

	/** Resolves the physical Pawn/Character actor representing this player in the world (falls back to `GetOwner()`). */
	AActor* ResolveInitiatorPawnOrActor() const;

	/** Returns the latest owner-only session state snapshot. */
	const FEGA_PrivateDialogueSessionState& GetPrivateSessionState() const { return PrivateSessionState; }

	/** Returns any local 0ms client pre-check rejection warning from the most recent `RequestSendDialogueToNPC` call. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	const FString& GetLastLocalPreCheckWarning() const { return LastLocalPreCheckWarning; }

	/**
	 * Client/UI entry point: runs 0ms `FEGA_InputSanitizer` pre-check locally; if valid, dispatches `Server_SubmitDialogueToNPC`.
	 * @return True if local pre-check passed and the server RPC was dispatched; false if blocked locally as empty/spam.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Dialogue")
	bool RequestSendDialogueToNPC(AActor* TargetNPC, const FString& RawPlayerInput);

	/** Reliable Server RPC submitting player dialogue to `TargetNPC`'s `UEGA_AgentComponent` using canonical server `SubjectKey`. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SubmitDialogueToNPC(AActor* TargetNPC, const FString& RawPlayerInput);

	/**
	 * Client/UI entry point closing the active dialogue session with `TargetNPC` (or the current active NPC when `nullptr`)
	 * and dispatching `Server_EndDialogueWithNPC` so departure Hippocampus consolidation runs on the Server.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Dialogue")
	bool RequestEndDialogueWithNPC(AActor* TargetNPC = nullptr);

	/** Reliable Server RPC ending dialogue with `TargetNPC` and triggering asynchronous Hippocampus departure consolidation. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_EndDialogueWithNPC(AActor* TargetNPC);

	/** Reliable Server RPC tagging the player's `LastTurnId` as `GoodSample` or `BadSample` in `.jsonl` telemetry. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_MarkLastTurnQuality(bool bGoodSample);

	/** Server-only session state mutator invoked by `UEGA_AgentComponent` as dialogue/arbitration progresses. */
	void ApplyServerDialogueTurnOutcome(
		FName InActiveNPCId,
		const FGuid& InTurnId,
		EEGA_SovereigntyVerdict InToolVerdict,
		float InClampedUnitPrice,
		bool bInQuarantined,
		const FString& InStatusMessage);

	UFUNCTION()
	void OnRep_PrivateSessionState();

private:
	FName ServerCanonicalSubjectKeyOverride = NAME_None;
	FString LastLocalPreCheckWarning;
	TWeakObjectPtr<AActor> ActiveDialogueNPCActor;
	TWeakObjectPtr<AActor> LastClientTargetNPCActor;
	TOptional<bool> AuthorityOverrideForTesting;
};
