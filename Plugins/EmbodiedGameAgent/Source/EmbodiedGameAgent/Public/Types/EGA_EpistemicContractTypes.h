// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "EGA_EpistemicContractTypes.generated.h"

/**
 * Tier-2/3 subjective epistemic record stored per NPC in `UEGA_MemorySubsystem` (EGA v5 Seam 1).
 * Tracks both direct sensory sightings (`Confidence01 == 1.0f`) and dialogue rumors (`0.15f..0.90f`)
 * so out-of-sight queries never leak omniscient live world state.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PerceivedWorldFact
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FName ObserverNPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FName SubjectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FName FactKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FName SourceEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FString ObservedValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	double ObservedSimHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Confidence01 = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	FVector LastKnownLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Epistemic")
	bool bHasLastKnownLocation = false;
};

/** Per-NPC SaveGame container for subjective epistemic facts (LRU capped at 48/NPC). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SavedPerceivedFactsRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_PerceivedWorldFact> Facts;
};

/** Kind of authoritative C++ world mutation receipt emitted to verify task completion predicates (EGA v5 Seam 2). */
UENUM(BlueprintType)
enum class EEGA_WorldReceiptKind : uint8
{
	DeliverItem			UMETA(DisplayName = "Deliver Item"),
	PayOrSettleDebt		UMETA(DisplayName = "Pay Or Settle Debt"),
	CraftOutput			UMETA(DisplayName = "Craft Output"),
	VisitLocation		UMETA(DisplayName = "Visit Location"),
	TradeExchange		UMETA(DisplayName = "Trade Exchange"),
	GrantAuthorization	UMETA(DisplayName = "Grant Authorization")
};

/** Authoritative immutable C++ world-mutation receipt consumed idempotently via `FEGA_AgentTask::ConsumedReceiptIds`. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_WorldActionReceipt
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FGuid ReceiptId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	EEGA_WorldReceiptKind Kind = EEGA_WorldReceiptKind::DeliverItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName ActorEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName CounterpartyEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName ObjectOrItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0"))
	int32 Quantity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	double SimTimeHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FString Summary;

	/** EGA v5.0.2 [P0-6]: Optional explicit bilateral proposal GUID bound to this receipt (prevents settling unrelated proposals). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FGuid LinkedProposalId;
};

/** Objective predicate kind gating authoritative `Completed` status transitions on `FEGA_AgentTask`. */
UENUM(BlueprintType)
enum class EEGA_CompletionPredicateKind : uint8
{
	None				UMETA(DisplayName = "None (Unconstrained)"),
	DeliverItem			UMETA(DisplayName = "Deliver Item"),
	PayOrSettleDebt		UMETA(DisplayName = "Pay Or Settle Debt"),
	CraftOutput			UMETA(DisplayName = "Craft Output"),
	VisitLocation		UMETA(DisplayName = "Visit Location")
};

/** Machine-checkable objective completion predicate satisfied ONLY by authoritative `FEGA_WorldActionReceipt` emissions. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CompletionPredicate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	EEGA_CompletionPredicateKind Kind = EEGA_CompletionPredicateKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FName TargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FName SubjectItemOrTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks", meta = (ClampMin = "0"))
	int32 RequiredQuantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks", meta = (ClampMin = "0"))
	int32 FulfilledQuantity = 0;

	bool IsSatisfied() const
	{
		if (Kind == EEGA_CompletionPredicateKind::None) return true;
		return FulfilledQuantity >= FMath::Max(1, RequiredQuantity);
	}
};

/** Category of bilateral negotiation proposal shared symmetrically by Players and NPCs (EGA v5 Seam 2). */
UENUM(BlueprintType)
enum class EEGA_ProposalKind : uint8
{
	PrivateBarter		UMETA(DisplayName = "Private Barter"),
	CreditOrDebt		UMETA(DisplayName = "Credit Or Debt"),
	FacilityAccess		UMETA(DisplayName = "Facility Access"),
	OutputForRent		UMETA(DisplayName = "Output For Rent"),
	HireAssistance		UMETA(DisplayName = "Hire Assistance")
};

/** Lifecycle state of a bilateral `FEGA_BilateralProposal`. */
UENUM(BlueprintType)
enum class EEGA_ProposalStatus : uint8
{
	Pending				UMETA(DisplayName = "Pending"),
	Accepted			UMETA(DisplayName = "Accepted"),
	Countered			UMETA(DisplayName = "Countered"),
	Rejected			UMETA(DisplayName = "Rejected"),
	Expired				UMETA(DisplayName = "Expired"),
	Fulfilled			UMETA(DisplayName = "Fulfilled"),
	Breached			UMETA(DisplayName = "Breached")
};

/** Bilateral agreement / contract proposal negotiated between any two entities (Player <-> NPC or NPC <-> NPC). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_BilateralProposal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FGuid ProposalId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	EEGA_ProposalKind Kind = EEGA_ProposalKind::PrivateBarter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName ProposerEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName TargetEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName TargetStationOrObjectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName OfferItemOrTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName RequestItemOrTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0"))
	int32 OfferQuantity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0"))
	int32 OfferGold = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0"))
	int32 RequestQuantity = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0"))
	int32 RequestGold = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts", meta = (ClampMin = "0.0"))
	float AuthorizationDurationSimHours = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	double CreatedSimTimeHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	double ExpiresSimTimeHours = -1.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	EEGA_ProposalStatus Status = EEGA_ProposalStatus::Pending;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FString TermsSummary;

	/** EGA v5.0.2 [P0-8]: Persisted entity ID of the party who authored the most recent counteroffer (`SaveGame`, survives SL reload). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName LastCounteringEntityId = NAME_None;

	bool IsOpen() const
	{
		return Status == EEGA_ProposalStatus::Pending || Status == EEGA_ProposalStatus::Countered;
	}
};

/** Time/use-bounded bilateral standing authorization granted on proposal acceptance (station rental, private barter consent, etc.). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_StandingAuthorization
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FGuid AuthorizationId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FGuid SourceProposalId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName GrantorEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName GranteeEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName TargetObjectOrScopeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	FName AllowedVerb = NAME_None;

	/** `-1` = unlimited uses until expiry; `>0` = decremented on each use; `0` = exhausted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	int32 RemainingUses = -1;

	/** `<= 0.0` = no expiry; `> 0.0` = valid while `CurrentSimTimeHours <= ExpiresSimTimeHours`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	double ExpiresSimTimeHours = -1.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Contracts")
	bool bRevoked = false;

	bool IsActiveAt(double CurrentSimTimeHours) const
	{
		if (bRevoked || RemainingUses == 0) return false;
		if (ExpiresSimTimeHours > 0.0 && CurrentSimTimeHours > ExpiresSimTimeHours) return false;
		return true;
	}
};

/** Single ingredient input required by a parameterized SmartObject crafting/processing recipe (EGA v5 Seam 3). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_StationRecipeInput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (ClampMin = "1"))
	int32 Quantity = 1;
};

/** Data-driven recipe spec declared on a SmartObject station for 100% Player/NPC execution parity. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_StationRecipeSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FName RecipeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FName RequiredVerb = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	TArray<FEGA_StationRecipeInput> Inputs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (Categories = "GameItems"))
	FGameplayTag OutputItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (ClampMin = "1"))
	int32 OutputQuantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (ClampMin = "0.0"))
	float WorkDurationSeconds = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	bool bRequiresOwnerOrStandingAuthorization = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (ClampMin = "0"))
	int32 DefaultRentalFeeCoins = 0;
};

/** Authoritative outcome returned by `IEGA_ParameterizedStationPort::ExecuteStationRecipeAuthoritative`. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_StationExecutionResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	bool bSucceeded = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FString ErrorCode;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FString Detail;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FName RecipeId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (Categories = "GameItems"))
	FGameplayTag OutputItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station", meta = (ClampMin = "0"))
	int32 OutputQuantity = 0;

	/** Receipt emitted exclusively by the station port (callers MUST NOT double-emit when valid!). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Station")
	FGuid EmittedReceiptId;
};

/** Bounded per-NPC pending sensory/social observation entry replacing single-slot motivation overwrite (cap 6/NPC). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PendingObservationEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FName SourceEventTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FName SubjectEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString Summary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Urgency01 = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	double ObservedSimHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	double EnqueuedWorldSeconds = 0.0;
};
