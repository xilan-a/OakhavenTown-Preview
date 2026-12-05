// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEGA_AgentComponent;
class UEGA_CharacterCardDataAsset;
class UEGA_HarnessWorldSubsystem;

/**
 * Unified bounded evidence packet shared identically across Player Dialogue, PeerDialogue, and Autonomous ReAct
 * (EGA v5 Seam 4 — Two-Brain Unification).
 * Combined `ObservedWorldSummary` + `PendingProposalsSummary` is strictly bounded to `<= 280` chars
 * and emitted as empty strings when no facts/proposals apply (preserving `PLAYER_REACT MAX <= 6,500c`).
 */
struct EMBODIEDGAMEAGENT_API FEGA_ContextualEvidencePacket
{
	FString ObservedWorldSummary;
	FString PendingProposalsSummary;
	FString CurrentDutyCostNote;
	FString IdleAspirationHint;
};

/**
 * Stateless pure C++ evidence retriever unifying subjective epistemic ledger facts, pending bilateral proposals,
 * soft duty-cost awareness (replacing hard work-hour social blackouts), and personal aspiration seeds
 * across Interactive Player Dialogue, NPC PeerDialogue, and Autonomous ReAct.
 */
class EMBODIEDGAMEAGENT_API FEGA_ContextualEvidenceRetriever
{
public:
	static constexpr int32 DefaultMaxEpistemicProposalBudgetChars = 280;

	/**
	 * Retrieves bounded subjective `[ObservedWorld]` and `[PendingProposals]` summaries for `ObserverNPCId`
	 * relevant to `InterlocutorEntityId` and `TopicHint`. Returns empty strings when nothing applies.
	 */
	static FEGA_ContextualEvidencePacket BuildEvidencePacket(
		const UEGA_HarnessWorldSubsystem* Harness,
		FName ObserverNPCId,
		FName InterlocutorEntityId,
		const FString& TopicHint,
		int32 MaxCombinedEpistemicProposalChars = DefaultMaxEpistemicProposalBudgetChars);

	/**
	 * Builds a compact non-blocking duty-cost note replacing legacy hard work-hour social blackouts:
	 * lets the NPC weigh active shift/open task opportunity cost organically instead of silently forbidding social interaction.
	 */
	static FString BuildDutyCostNote(
		const UEGA_AgentComponent* AgentComp,
		float HourOfDay,
		bool bIsRestDay);

	/**
	 * Deterministically selects an aspiration seed hint from `Card->AspirationSeeds` during idle windows
	 * so NPCs without urgent survival deficits can spark genuine `Origin = SelfMotivated` life projects.
	 */
	static FString SelectIdleAspirationHint(
		const UEGA_CharacterCardDataAsset* Card,
		FName NPCId,
		int32 CurrentDayIndex,
		double CurrentSimHours);
};
