// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_PredictionLedger.generated.h"

class UCCB_AttackDefinition;
class UCCB_HitscanTargetingModule;
class AActor;

/**
 * Server-authoritative combat state snapshot.
 * Directly implements Gabriel Gambetta Part II (ServerAuthoritativeState + LastProcessedInputSeq).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AuthoritativeCombatState
{
	GENERATED_BODY()

	/** Sequence number of the last client command processed by the server. */
	UPROPERTY()
	uint32 LastProcessedClientSequence = 0;

	/** Active fire session identifier on the server for held-fire correlation. */
	UPROPERTY()
	uint32 ActiveFireSessionId = 0;

	/** Highest ordinal shot index within ActiveFireSessionId processed by the server. */
	UPROPERTY()
	uint32 HighestProcessedShotIndex = 0;

	/** Authoritative remaining rounds in the active weapon magazine. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	int32 AuthoritativeMagazineRounds = 0;

	/** Authoritative remaining rounds in reserve inventory pool. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	int32 AuthoritativeReserveRounds = 0;

	/** Authoritative consecutive shot index for recoil patterns and bloom progression. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	int32 ConsecutiveShotIndex = -1;

	/** Authoritative spread bloom in half-angle degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	float AccuracyBloomDegrees = 0.0f;

	/** Server timestamp (seconds) of the most recent shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	double LastShotServerTimeSeconds = -1.0;

	/** Authoritative weapon heat level (0.0 to 1.0+). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	float WeaponHeat = 0.0f;

	/** Authoritative flag indicating if weapon is locked out due to overheat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Prediction")
	bool bIsOverheated = false;

	FORCEINLINE bool operator==(const FCCB_AuthoritativeCombatState& Other) const
	{
		return LastProcessedClientSequence == Other.LastProcessedClientSequence
			&& ActiveFireSessionId == Other.ActiveFireSessionId
			&& HighestProcessedShotIndex == Other.HighestProcessedShotIndex
			&& AuthoritativeMagazineRounds == Other.AuthoritativeMagazineRounds
			&& AuthoritativeReserveRounds == Other.AuthoritativeReserveRounds
			&& ConsecutiveShotIndex == Other.ConsecutiveShotIndex
			&& FMath::IsNearlyEqual(AccuracyBloomDegrees, Other.AccuracyBloomDegrees, 1e-4f)
			&& FMath::IsNearlyEqual(LastShotServerTimeSeconds, Other.LastShotServerTimeSeconds, 1e-4)
			&& FMath::IsNearlyEqual(WeaponHeat, Other.WeaponHeat, 1e-4f)
			&& bIsOverheated == Other.bIsOverheated;
	}

	FORCEINLINE bool operator!=(const FCCB_AuthoritativeCombatState& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * Single predicted client shot command recorded in the prediction ledger.
 * Unifies the legacy three-queue split:
 * (FCCB_PredictedAttackRecord, ClientPendingUnconfirmedShots, and old FCCB_PredictedShotEntry).
 */
struct CORECOMBAT_API FCCB_PredictedShotCommand
{
	/** Full attack request payload sent to the server. */
	FCCB_AttackRequest Request;

	/** Gameplay tag associated with the input action (e.g. CoreCombat.Input.AttackPrimary). */
	FGameplayTag InputTag;

	/** Ammunition cost predicted for this shot (default 1). */
	int32 PredictedAmmoCost = 1;

	/** Heat added by this shot (0.0 for non-heat weapons). */
	float PredictedHeatDelta = 0.0f;

	/** Locally spawned cosmetic actor (muzzle flash, tracer, shell casing). Destroyed on rejection. */
	TWeakObjectPtr<AActor> CosmeticActor;

	/** True if local audio, camera shake, and view kick were already triggered for this shot. */
	bool bPresentationHandled = false;

	/** True if cosmetic actors/visuals were already spawned locally for this shot. */
	bool bCosmeticHandled = false;

	/** True once confirmed by server ACK. */
	bool bAckedByServer = false;
};

/**
 * Legacy entry maintained for backward compatibility with existing tests.
 */
struct FCCB_PredictedShotEntry
{
	uint32 ClientSequence = 0;
	float TimestampSeconds = 0.0f;
	int32 AmmoCost = 1;
	bool bAcknowledged = false;
};

/**
 * Unified Prediction Ledger submodule for client prediction, authoritative reconciliation replay,
 * and server shot batching coordination.
 */
class CORECOMBAT_API FCCB_PredictionLedger
{
public:
	FCCB_PredictionLedger();

	// --- Sequence Management ---
	uint32 AllocateNextSequence() { return ++SequenceCounter; }
	uint32 GetCurrentSequence() const { return SequenceCounter; }
	void SetCurrentSequence(uint32 NewSequence) { SequenceCounter = NewSequence; }

	// --- Command Recording ---
	void RecordPredictedCommand(const FCCB_PredictedShotCommand& Command);
	void RecordPredictedShot(uint32 Sequence, float TimestampSeconds, int32 AmmoCost = 1);

	// --- Command Queries ---
	int32 GetPendingCount() const { return PendingCommands.Num(); }
	bool HasPendingCommands() const { return PendingCommands.Num() > 0; }
	void Clear();

	const TArray<FCCB_PredictedShotCommand>& GetPendingCommands() const { return PendingCommands; }
	TArray<FCCB_PredictedShotCommand>& GetPendingCommands() { return PendingCommands; }

	const FCCB_PredictedShotCommand* FindCommandBySequence(uint32 Sequence) const;
	FCCB_PredictedShotCommand* FindCommandBySequence(uint32 Sequence);
	const FCCB_PredictedShotCommand* FindCommand(uint32 FireSessionId, uint32 ShotIndexInSession) const;
	FCCB_PredictedShotCommand* FindCommand(uint32 FireSessionId, uint32 ShotIndexInSession);
	FCCB_PredictedShotCommand* FindCommandBySessionIndex16(uint16 FireSessionId16, uint16 ShotIndex16);

	int32 GetTotalUnackedAmmoCost() const;

	// --- Batch Extraction for Sliding Window RPCs ---
	void GetUnacknowledgedRequests(uint32 FireSessionId, TArray<FCCB_AttackRequest>& OutRequests, int32 MaxCount = 8) const;
	FCCB_ShotBatch BuildUnackedShotBatch(uint32 FireSessionId, int32 MaxShots = 8) const;

	// --- Authoritative State Accessors ---
	const FCCB_AuthoritativeCombatState& GetLastAuthoritativeState() const { return LastAuthoritativeState; }
	const FCCB_AuthoritativeCombatState& GetReconciledPredictedState() const { return ReconciledPredictedState; }
	void SetAuthoritativeState(const FCCB_AuthoritativeCombatState& NewState);

	// --- Pure Deterministic Step Functions (Shared across Client & Server) ---
	static void StepShotCombatState(
		const UCCB_AttackDefinition* AttackDef,
		const UCCB_HitscanTargetingModule* AccuracyModule,
		double ShotServerTimeSeconds,
		int32 AmmoCost,
		int32& InOutMagazineRounds,
		int32& InOutConsecutiveShotIndex,
		float& InOutBloomDegrees,
		double& InOutLastShotTimeSeconds,
		float& OutShotBloomUsed);

	static void StepShotCombatState(
		const UCCB_AttackDefinition* AttackDef,
		const UCCB_HitscanTargetingModule* AccuracyModule,
		const FCCB_PredictedShotCommand& Command,
		FCCB_AuthoritativeCombatState& InOutState,
		float& OutShotBloomUsed);

	// --- Client Reconciliation Callbacks ---
	using FAttackDefinitionResolver = TFunctionRef<const UCCB_AttackDefinition*(FGameplayTag)>;
	using FAccuracyModuleResolver = TFunctionRef<const UCCB_HitscanTargetingModule*(FGameplayTag)>;

	void ReconcileWithServerState(
		const FCCB_AuthoritativeCombatState& NewAuthoritativeState,
		FAttackDefinitionResolver AttackResolver,
		FAccuracyModuleResolver AccuracyResolver);

	void AcknowledgeSequence(uint32 ServerAckedSequence);
	void AcknowledgeSessionShot(uint32 FireSessionId, uint32 HighestProcessedShotIndex);
	void AcknowledgeSessionShotIndex(uint32 FireSessionId, uint32 HighestProcessedShotIndex);

	int32 RollbackRejectedCommand(
		uint32 RejectedSequence,
		FAttackDefinitionResolver AttackResolver,
		FAccuracyModuleResolver AccuracyResolver);

	int32 RollbackRejectedShot(uint32 RejectedSequence);

	void NotifyCosmeticHandled(uint32 ClientSequence);
	void PruneCommand(uint32 ClientSequence);
	void DiscardCommand(uint32 ClientSequence);

private:
	void ReplayPendingCommands(
		FAttackDefinitionResolver AttackResolver,
		FAccuracyModuleResolver AccuracyResolver);

	uint32 SequenceCounter = 0;
	uint32 LastAckedSequence = 0;
	bool bHasAuthoritativeBaseline = false;

	FCCB_AuthoritativeCombatState LastAuthoritativeState;
	FCCB_AuthoritativeCombatState ReconciledPredictedState;

	TArray<FCCB_PredictedShotCommand> PendingCommands;

	static constexpr int32 MaxTrackedCommands = 128;
};
