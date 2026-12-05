// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_MemoryRetentionSolver.h"

#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Types/EGA_Tags.h"

namespace EGA_MemoryRetentionInternal
{
	static FString ExtractThirdPersonCoreSummary(const FString& RawSummary)
	{
		FString Core = RawSummary.TrimStartAndEnd();
		if (Core.IsEmpty()) return FString();

		// Unwrap previous Chinese hearsay headers so multi-hop mutations avoid cascading nested prefixes
		static const TCHAR* PriorHearsayWrappers[] = {
			TEXT("听说（"),
			TEXT("道听途说（")
		};
		for (const TCHAR* Wrapper : PriorHearsayWrappers)
		{
			if (Core.StartsWith(Wrapper, ESearchCase::CaseSensitive))
			{
				const int32 ColonIdx = Core.Find(TEXT("："), ESearchCase::CaseSensitive);
				if (ColonIdx != INDEX_NONE)
				{
					Core.RightChopInline(ColonIdx + 1, EAllowShrinking::No);
					Core.TrimStartAndEndInline();
				}
				break;
			}
		}

		// Strip any leading exaggerated/biased dash clause from prior distortion hops
		const int32 DashIdx = Core.Find(TEXT("——"), ESearchCase::CaseSensitive);
		if (DashIdx != INDEX_NONE && DashIdx < 48)
		{
			Core.RightChopInline(DashIdx + 2, EAllowShrinking::No);
			Core.TrimStartAndEndInline();
		}

		static const TCHAR* FirstPersonStripPrefixes[] = {
			TEXT("I personally witnessed "),
			TEXT("I personally saw "),
			TEXT("I witnessed "),
			TEXT("I saw "),
			TEXT("我亲眼看见"),
			TEXT("我亲眼目击"),
			TEXT("我亲眼见到"),
			TEXT("我亲眼瞧见")
		};
		for (const TCHAR* FirstPersonPrefix : FirstPersonStripPrefixes)
		{
			if (Core.StartsWith(FirstPersonPrefix, ESearchCase::IgnoreCase))
			{
				Core.RightChopInline(FCString::Strlen(FirstPersonPrefix), EAllowShrinking::No);
				Core.TrimStartAndEndInline();
				break;
			}
		}

		Core.ReplaceInline(TEXT("I personally witnessed "), TEXT("someone witnessed "), ESearchCase::IgnoreCase);
		Core.ReplaceInline(TEXT("我亲眼看见"), TEXT("有人目击"), ESearchCase::CaseSensitive);
		Core.ReplaceInline(TEXT("我亲眼目击"), TEXT("有人目击"), ESearchCase::CaseSensitive);
		Core.ReplaceInline(TEXT("我亲眼瞧见"), TEXT("有人目击"), ESearchCase::CaseSensitive);
		Core.ReplaceInline(TEXT("我刚才在"), TEXT("有人在"), ESearchCase::CaseSensitive);
		Core.ReplaceInline(TEXT("我刚刚在"), TEXT("有人在"), ESearchCase::CaseSensitive);
		return Core;
	}
	static int32 ClampConfiguredMaxSlots(const FEGA_FeatureConfig& Config)
	{
		return FMath::Clamp(Config.MemoryAndGossip.MaxEpisodicSlotsPerNPC, 1, FEGA_MemoryRetentionSolver::HardMaxEpisodicSlots);
	}

	static bool HasDuplicateInboxRumor(
		const TArray<FEGA_PendingInboxEntry>& InboxEntries,
		const FString& EventId,
		const FString& RumorSummary)
	{
		for (const FEGA_PendingInboxEntry& Entry : InboxEntries)
		{
			const bool bSameEvent = !EventId.IsEmpty() && Entry.EventId.Equals(EventId, ESearchCase::CaseSensitive);
			const bool bSameSummary = Entry.RumorSummary.Equals(RumorSummary, ESearchCase::IgnoreCase);
			if (bSameEvent && bSameSummary) return true;
			if (EventId.IsEmpty() && Entry.EventId.IsEmpty() && bSameSummary) return true;
		}
		return false;
	}

	static void PutOrReplaceSlotByIndex(
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		const FEGA_EpisodicMemorySlot& NewSlot)
	{
		const int32 ExistingArrayIdx = FEGA_MemoryRetentionSolver::FindSlotArrayIndexBySlotNumber(InOutSlots, NewSlot.SlotIndex);
		if (ExistingArrayIdx != INDEX_NONE)
		{
			InOutSlots[ExistingArrayIdx] = NewSlot;
		}
		else
		{
			InOutSlots.Add(NewSlot);
		}
	}
}

bool FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled()
{
	return IsWorkingMemoryEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_MemoryRetentionSolver::IsWorkingMemoryEnabled(const FEGA_FeatureConfig& Config)
{
	return Config.CoreAndTier.bEnableEmergentAgentEngine && Config.MemoryAndGossip.bEnableSQLiteWorkingMemory;
}

bool FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled()
{
	return IsZeroComputeGossipEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_MemoryRetentionSolver::IsZeroComputeGossipEnabled(const FEGA_FeatureConfig& Config)
{
	return IsWorkingMemoryEnabled(Config) && Config.MemoryAndGossip.bEnableZeroComputeGossip;
}

bool FEGA_MemoryRetentionSolver::IsLazyConsolidationEnabled()
{
	return IsLazyConsolidationEnabled(UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_MemoryRetentionSolver::IsLazyConsolidationEnabled(const FEGA_FeatureConfig& Config)
{
	return IsWorkingMemoryEnabled(Config) && Config.MemoryAndGossip.bEnableLazyMemoryConsolidation;
}

void FEGA_MemoryRetentionSolver::NormalizeEpisodicSlot(FEGA_EpisodicMemorySlot& InOutSlot)
{
	NormalizeEpisodicSlot(InOutSlot, UEGA_DeveloperSettings::GetActiveConfig());
}

void FEGA_MemoryRetentionSolver::NormalizeEpisodicSlot(FEGA_EpisodicMemorySlot& InOutSlot, const FEGA_FeatureConfig& Config)
{
	InOutSlot.InitialImportance = FMath::Clamp(InOutSlot.InitialImportance, 0.0f, 100.0f);
	if (InOutSlot.CurrentRetentionScore <= 0.0f && InOutSlot.InitialImportance > 0.0f)
	{
		InOutSlot.CurrentRetentionScore = InOutSlot.InitialImportance;
	}
	else
	{
		InOutSlot.CurrentRetentionScore = FMath::Clamp(InOutSlot.CurrentRetentionScore, 0.0f, 100.0f);
	}

	InOutSlot.SourceCredibilityWeight = FEGA_EpistemicWeights::GetSourceWeight(InOutSlot.SourceType);
	InOutSlot.bPermanentLocked = InOutSlot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance);

	// Corpse/scene discovery without directly witnessing the perpetrator keeps SubjectKey empty
	if (InOutSlot.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered)
	{
		InOutSlot.SubjectKey = NAME_None;
		InOutSlot.SubjectAppearanceTags.Reset();
	}
}

int32 FEGA_MemoryRetentionSolver::SelectSlotForEpisodicInsert(
	const TArray<FEGA_EpisodicMemorySlot>& ExistingSlots,
	float IncomingImportance)
{
	return SelectSlotForEpisodicInsert(ExistingSlots, IncomingImportance, UEGA_DeveloperSettings::GetActiveConfig());
}

int32 FEGA_MemoryRetentionSolver::SelectSlotForEpisodicInsert(
	const TArray<FEGA_EpisodicMemorySlot>& ExistingSlots,
	float IncomingImportance,
	const FEGA_FeatureConfig& Config)
{
	if (!IsWorkingMemoryEnabled(Config)) return INDEX_NONE;

	const int32 MaxSlots = EGA_MemoryRetentionInternal::ClampConfiguredMaxSlots(Config);
	const float LockThreshold = Config.MemoryAndGossip.PermanentLockImportance;

	const FEGA_EpisodicMemorySlot* OccupiedBySlot[HardMaxEpisodicSlots] = { nullptr };
	for (const FEGA_EpisodicMemorySlot& Slot : ExistingSlots)
	{
		if (Slot.IsEmptySlot()) continue;
		if (Slot.SlotIndex < 0 || Slot.SlotIndex >= MaxSlots) continue;
		OccupiedBySlot[Slot.SlotIndex] = &Slot;
	}

	// 1. Prefer the lowest-numbered unoccupied slot index in [0 .. MaxSlots - 1]
	for (int32 SlotIdx = 0; SlotIdx < MaxSlots; ++SlotIdx)
	{
		if (OccupiedBySlot[SlotIdx] == nullptr) return SlotIdx;
	}

	// 2. All slots occupied: scan unlocked slots for lowest CurrentRetentionScore (never evict locked trauma memories!)
	int32 BestVictimSlotIdx = INDEX_NONE;
	float LowestRetention = TNumericLimits<float>::Max();
	int32 OldestReinforcedDay = TNumericLimits<int32>::Max();

	for (int32 SlotIdx = 0; SlotIdx < MaxSlots; ++SlotIdx)
	{
		const FEGA_EpisodicMemorySlot& Occupied = *OccupiedBySlot[SlotIdx];
		if (Occupied.IsEffectivelyLocked(LockThreshold)) continue;

		const bool bStrictlyLowerRetention = Occupied.CurrentRetentionScore < LowestRetention;
		const bool bTiedRetentionOlderMemory = FMath::IsNearlyEqual(Occupied.CurrentRetentionScore, LowestRetention)
			&& (Occupied.LastReinforcedDay < OldestReinforcedDay);

		if (BestVictimSlotIdx == INDEX_NONE || bStrictlyLowerRetention || bTiedRetentionOlderMemory)
		{
			BestVictimSlotIdx = SlotIdx;
			LowestRetention = Occupied.CurrentRetentionScore;
			OldestReinforcedDay = Occupied.LastReinforcedDay;
		}
	}

	if (BestVictimSlotIdx == INDEX_NONE) return INDEX_NONE;
	if (IncomingImportance > LowestRetention) return BestVictimSlotIdx;
	return INDEX_NONE;
}

int32 FEGA_MemoryRetentionSolver::ApplyDailyDecayToSlots(
	TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
	int32 DaysElapsed,
	TArray<int32>& OutPurgedSlotIndices)
{
	return ApplyDailyDecayToSlots(InOutSlots, DaysElapsed, OutPurgedSlotIndices, UEGA_DeveloperSettings::GetActiveConfig());
}

int32 FEGA_MemoryRetentionSolver::ApplyDailyDecayToSlots(
	TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
	int32 DaysElapsed,
	TArray<int32>& OutPurgedSlotIndices,
	const FEGA_FeatureConfig& Config)
{
	OutPurgedSlotIndices.Reset();
	if (!IsWorkingMemoryEnabled(Config)) return 0;
	if (DaysElapsed <= 0 || InOutSlots.IsEmpty()) return 0;

	const float LockThreshold = Config.MemoryAndGossip.PermanentLockImportance;
	const float DecayAmount = FMath::Max(0.0f, Config.MemoryAndGossip.DailyDecayRate) * static_cast<float>(DaysElapsed);
	const float PurgeThreshold = Config.MemoryAndGossip.RetentionPurgeThreshold;

	TArray<FEGA_EpisodicMemorySlot> SurvivingSlots;
	SurvivingSlots.Reserve(InOutSlots.Num());

	for (FEGA_EpisodicMemorySlot& Slot : InOutSlots)
	{
		if (Slot.IsEffectivelyLocked(LockThreshold))
		{
			Slot.bPermanentLocked = true;
			if (Slot.CurrentRetentionScore <= 0.0f && Slot.InitialImportance > 0.0f)
			{
				Slot.CurrentRetentionScore = Slot.InitialImportance;
			}
			SurvivingSlots.Add(MoveTemp(Slot));
			continue;
		}

		Slot.CurrentRetentionScore = FMath::Max(0.0f, Slot.CurrentRetentionScore - DecayAmount);
		if (Slot.CurrentRetentionScore < PurgeThreshold)
		{
			OutPurgedSlotIndices.Add(Slot.SlotIndex);
		}
		else
		{
			SurvivingSlots.Add(MoveTemp(Slot));
		}
	}

	InOutSlots = MoveTemp(SurvivingSlots);
	return OutPurgedSlotIndices.Num();
}

EEGA_EpistemicVerdict FEGA_MemoryRetentionSolver::EvaluateEpistemicChallenge(
	const FEGA_EpisodicMemorySlot& ExistingSlot,
	const FEGA_EpisodicMemorySlot& IncomingClaim)
{
	return EvaluateEpistemicChallenge(ExistingSlot, IncomingClaim, UEGA_DeveloperSettings::GetActiveConfig());
}

EEGA_EpistemicVerdict FEGA_MemoryRetentionSolver::EvaluateEpistemicChallenge(
	const FEGA_EpisodicMemorySlot& ExistingSlot,
	const FEGA_EpisodicMemorySlot& IncomingClaim,
	const FEGA_FeatureConfig& Config)
{
	if (!IsWorkingMemoryEnabled(Config)) return EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	if (ExistingSlot.IsEmptySlot()) return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	const bool bDifferentEvents = !ExistingSlot.EventId.IsEmpty()
		&& !IncomingClaim.EventId.IsEmpty()
		&& (ExistingSlot.EventId != IncomingClaim.EventId);
	if (bDifferentEvents) return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;

	const float ExistingWeight = FEGA_EpistemicWeights::GetSourceWeight(ExistingSlot.SourceType);
	const float IncomingWeight = FEGA_EpistemicWeights::GetSourceWeight(IncomingClaim.SourceType);

	const bool bSubjectConflict = !ExistingSlot.SubjectKey.IsNone()
		&& !IncomingClaim.SubjectKey.IsNone()
		&& (ExistingSlot.SubjectKey != IncomingClaim.SubjectKey);
	const bool bDeniesWitnessedCulprit = !ExistingSlot.SubjectKey.IsNone() && IncomingClaim.SubjectKey.IsNone();
	const bool bAddsMissingCulprit = ExistingSlot.SubjectKey.IsNone() && !IncomingClaim.SubjectKey.IsNone();
	const bool bSummaryConflict = !ExistingSlot.SummaryText.IsEmpty()
		&& !IncomingClaim.SummaryText.IsEmpty()
		&& !ExistingSlot.SummaryText.Equals(IncomingClaim.SummaryText, ESearchCase::IgnoreCase);
	const bool bContradictsFact = bSubjectConflict || bDeniesWitnessedCulprit || bSummaryConflict;
	const bool bLazyConsolidationOn = Config.MemoryAndGossip.bEnableLazyMemoryConsolidation;

	// 1. FirstHandWitnessed (1.0f): immune to lower-credibility overwrites; contradicting UnverifiedPlayerClaim (0.2f) is flagged as a lie
	if (ExistingSlot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed)
	{
		if (IncomingClaim.SourceType == EEGA_EpistemicSourceType::UnverifiedPlayerClaim)
		{
			return bContradictsFact
				? EEGA_EpistemicVerdict::LieDetected_RejectOverwrite
				: EEGA_EpistemicVerdict::RejectLowerCredibility;
		}

		if (IncomingClaim.SourceType != EEGA_EpistemicSourceType::FirstHandWitnessed)
		{
			if (bAddsMissingCulprit && bLazyConsolidationOn) return EEGA_EpistemicVerdict::ConflictRouteToInbox;
			return EEGA_EpistemicVerdict::RejectLowerCredibility;
		}

		if (ExistingSlot.IsEffectivelyLocked(Config.MemoryAndGossip.PermanentLockImportance) && bSubjectConflict)
		{
			return bLazyConsolidationOn
				? EEGA_EpistemicVerdict::ConflictRouteToInbox
				: EEGA_EpistemicVerdict::RejectLowerCredibility;
		}

		return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	}

	// 2. CorpseOrSceneDiscovered (0.85f): empty SubjectKey unless culprit directly witnessed; upgraded by 1.0f witness or routed to inbox on culprit rumor
	if (ExistingSlot.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered)
	{
		if (IncomingWeight >= ExistingWeight) return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;

		if (IncomingClaim.SourceType == EEGA_EpistemicSourceType::UnverifiedPlayerClaim)
		{
			if (!ExistingSlot.SubjectKey.IsNone() && bContradictsFact) return EEGA_EpistemicVerdict::LieDetected_RejectOverwrite;
			return EEGA_EpistemicVerdict::RejectLowerCredibility;
		}

		if ((bAddsMissingCulprit || bSummaryConflict) && bLazyConsolidationOn) return EEGA_EpistemicVerdict::ConflictRouteToInbox;
		return EEGA_EpistemicVerdict::RejectLowerCredibility;
	}

	// 3. Report / Gossip / Claim tiers (0.75f / 0.50f / 0.20f)
	if (IncomingWeight > ExistingWeight) return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;

	if (FMath::IsNearlyEqual(IncomingWeight, ExistingWeight))
	{
		if (bSubjectConflict || bAddsMissingCulprit || bSummaryConflict)
		{
			return bLazyConsolidationOn
				? EEGA_EpistemicVerdict::ConflictRouteToInbox
				: EEGA_EpistemicVerdict::RejectLowerCredibility;
		}
		return EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
	}

	const bool bShouldStageLowerConflict = (bSubjectConflict || bAddsMissingCulprit)
		&& (IncomingClaim.SourceType != EEGA_EpistemicSourceType::UnverifiedPlayerClaim)
		&& bLazyConsolidationOn;
	if (bShouldStageLowerConflict) return EEGA_EpistemicVerdict::ConflictRouteToInbox;

	return EEGA_EpistemicVerdict::RejectLowerCredibility;
}

int32 FEGA_MemoryRetentionSolver::FindSlotArrayIndexByEventId(
	const TArray<FEGA_EpisodicMemorySlot>& Slots,
	const FString& EventId)
{
	if (EventId.IsEmpty()) return INDEX_NONE;
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (!Slots[Index].IsEmptySlot() && Slots[Index].EventId.Equals(EventId, ESearchCase::CaseSensitive)) return Index;
	}
	return INDEX_NONE;
}

int32 FEGA_MemoryRetentionSolver::FindSlotArrayIndexBySlotNumber(
	const TArray<FEGA_EpisodicMemorySlot>& Slots,
	int32 TargetSlotIndex)
{
	if (TargetSlotIndex < 0) return INDEX_NONE;
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (Slots[Index].SlotIndex == TargetSlotIndex) return Index;
	}
	return INDEX_NONE;
}

FString FEGA_MemoryRetentionSolver::RewriteSummaryAsSecondHandHearsay(
	FName SenderNPCId,
	const FString& SenderSummary)
{
	const FString Trimmed = SenderSummary.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();

	static const TCHAR* AlreadyHearsayPrefixes[] = {
		TEXT("听说"),
		TEXT("据"),
		TEXT("传闻"),
		TEXT("街头传闻"),
		TEXT("道听途说"),
		TEXT("Rumor"),
		TEXT("Heard")
	};
	for (const TCHAR* Prefix : AlreadyHearsayPrefixes)
	{
		if (Trimmed.StartsWith(Prefix, ESearchCase::IgnoreCase)) return Trimmed;
	}

	FString Core = Trimmed;
	static const TCHAR* FirstPersonStripPrefixes[] = {
		TEXT("I personally witnessed "),
		TEXT("I personally saw "),
		TEXT("I witnessed "),
		TEXT("I saw "),
		TEXT("我亲眼看见"),
		TEXT("我亲眼目击"),
		TEXT("我亲眼见到"),
		TEXT("我亲眼瞧见")
	};
	for (const TCHAR* FirstPersonPrefix : FirstPersonStripPrefixes)
	{
		if (Core.StartsWith(FirstPersonPrefix, ESearchCase::IgnoreCase))
		{
			Core.RightChopInline(FCString::Strlen(FirstPersonPrefix), EAllowShrinking::No);
			Core.TrimStartAndEndInline();
			break;
		}
	}

	Core.ReplaceInline(TEXT("I personally witnessed "), TEXT("someone witnessed "), ESearchCase::IgnoreCase);
	Core.ReplaceInline(TEXT("我亲眼看见"), TEXT("有人目击"), ESearchCase::CaseSensitive);
	Core.ReplaceInline(TEXT("我亲眼目击"), TEXT("有人目击"), ESearchCase::CaseSensitive);
	Core.ReplaceInline(TEXT("我亲眼瞧见"), TEXT("有人目击"), ESearchCase::CaseSensitive);
	Core.ReplaceInline(TEXT("我刚才在"), TEXT("有人在"), ESearchCase::CaseSensitive);
	Core.ReplaceInline(TEXT("我刚刚在"), TEXT("有人在"), ESearchCase::CaseSensitive);

	const FString SenderLabel = !SenderNPCId.IsNone() ? SenderNPCId.ToString() : TEXT("旁人");
	return FString::Printf(TEXT("听说（据%s转述，非本人亲眼所见）：%s"), *SenderLabel, *Core);
}

TArray<FEGA_GossipTransferDecision> FEGA_MemoryRetentionSolver::EvaluateZeroComputeGossip(
	FName SenderNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
	FName ReceiverNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
	const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
	int32 CurrentDay)
{
	return EvaluateZeroComputeGossip(
		SenderNPCId,
		SenderSlots,
		ReceiverNPCId,
		ReceiverSlots,
		ReceiverInbox,
		CurrentDay,
		UEGA_DeveloperSettings::GetActiveConfig());
}

TArray<FEGA_GossipTransferDecision> FEGA_MemoryRetentionSolver::EvaluateZeroComputeGossip(
	FName SenderNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
	FName ReceiverNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
	const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
	int32 CurrentDay,
	const FEGA_FeatureConfig& Config)
{
	TArray<FEGA_GossipTransferDecision> Decisions;
	if (!IsZeroComputeGossipEnabled(Config)) return Decisions;
	if (SenderSlots.IsEmpty() || SenderNPCId.IsNone() || ReceiverNPCId.IsNone()) return Decisions;
	if (SenderNPCId == ReceiverNPCId) return Decisions;

	const float MinGossipScore = Config.MemoryAndGossip.GossipMinImportance;
	const float GossipSourceWeight = FEGA_EpistemicWeights::GetSourceWeight(EEGA_EpistemicSourceType::SecondHandGossip);

	// Local working copies ensure multiple gossip items in one encounter claim distinct receiver slots and avoid duplicate inbox staging
	TArray<FEGA_EpisodicMemorySlot> SimulatedReceiverSlots = ReceiverSlots;
	TArray<FEGA_PendingInboxEntry> SimulatedReceiverInbox = ReceiverInbox;

	for (const FEGA_EpisodicMemorySlot& SenderSlot : SenderSlots)
	{
		if (SenderSlot.IsEmptySlot()) continue;
		if (SenderSlot.CurrentRetentionScore < MinGossipScore) continue;
		const FString HearsaySummary = RewriteSummaryAsSecondHandHearsay(SenderNPCId, SenderSlot.SummaryText);
		if (EGA_MemoryRetentionInternal::HasDuplicateInboxRumor(SimulatedReceiverInbox, SenderSlot.EventId, SenderSlot.SummaryText)
			|| EGA_MemoryRetentionInternal::HasDuplicateInboxRumor(SimulatedReceiverInbox, SenderSlot.EventId, HearsaySummary))
		{
			continue;
		}

		// Keep second-hand gossip strictly below PermanentLockImportance so attenuated rumors never accidentally become trauma-locked.
		const float MaxGossipImportance = FMath::Max(0.0f, Config.MemoryAndGossip.PermanentLockImportance - 0.1f);
		const float AttenuatedImportance = FMath::Min(
			FMath::Clamp(SenderSlot.InitialImportance * GossipImportanceAttenuation, 0.0f, 100.0f),
			MaxGossipImportance);
		// Derive receiver retention from sender's current retention so decayed memories cannot rejuvenate via gossip bounce.
		const float EffectiveSenderRetention = (SenderSlot.CurrentRetentionScore > 0.0f)
			? SenderSlot.CurrentRetentionScore
			: SenderSlot.InitialImportance;
		const float AttenuatedRetention = FMath::Min(
			AttenuatedImportance,
			FMath::Clamp(EffectiveSenderRetention * GossipImportanceAttenuation, 0.0f, 100.0f));
		const int32 MatchingReceiverIdx = FindSlotArrayIndexByEventId(SimulatedReceiverSlots, SenderSlot.EventId);

		if (MatchingReceiverIdx != INDEX_NONE)
		{
			const FEGA_EpisodicMemorySlot& ExistingReceiverSlot = SimulatedReceiverSlots[MatchingReceiverIdx];
			const float ReceiverWeight = FEGA_EpistemicWeights::GetSourceWeight(ExistingReceiverSlot.SourceType);

			// Complete first-hand eyewitness memories are immune to street gossip
			const bool bCompleteEyewitness = (ExistingReceiverSlot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed)
				&& !ExistingReceiverSlot.SubjectKey.IsNone();
			if (bCompleteEyewitness) continue;

			const bool bConflictingSubject = (SenderSlot.SubjectKey != ExistingReceiverSlot.SubjectKey);
			const bool bConflictingSummary = !SenderSlot.SummaryText.IsEmpty()
				&& !ExistingReceiverSlot.SummaryText.IsEmpty()
				&& !SenderSlot.SummaryText.Equals(ExistingReceiverSlot.SummaryText, ESearchCase::IgnoreCase);

			// Prevent infinite gossip -> consolidation -> paraphrased-summary -> re-conflict loops:
			// Once the receiver already agrees on SubjectKey and consolidated this event (same/later day or already heard from Sender),
			// do not re-stage mere wording differences into Pending_Inbox.
			const bool bReceiverAlreadyConsolidatedSameSubject = !bConflictingSubject
				&& (ExistingReceiverSlot.SourceNPCId == SenderNPCId
					|| (ReceiverWeight >= GossipSourceWeight && ExistingReceiverSlot.LastReinforcedDay >= SenderSlot.LastReinforcedDay));
			const bool bHasConflict = bConflictingSubject || (bConflictingSummary && !bReceiverAlreadyConsolidatedSameSubject);

			if (bHasConflict)
			{
				if (!Config.MemoryAndGossip.bEnableLazyMemoryConsolidation) continue;

				FEGA_GossipTransferDecision ConflictDecision;
				ConflictDecision.bShouldTransfer = true;
				ConflictDecision.bRouteToPendingInbox = true;
				ConflictDecision.bMarkNeedsConsolidation = true;
				ConflictDecision.DirectTargetSlotIndex = INDEX_NONE;

				ConflictDecision.InboxPayload.InboxRowId = 0;
				ConflictDecision.InboxPayload.ReceiverNPCId = ReceiverNPCId;
				ConflictDecision.InboxPayload.SenderNPCId = SenderNPCId;
				ConflictDecision.InboxPayload.EventId = SenderSlot.EventId;
				ConflictDecision.InboxPayload.SubjectKey = SenderSlot.SubjectKey;
				ConflictDecision.InboxPayload.RumorSummary = HearsaySummary;
				ConflictDecision.InboxPayload.PerceivedImportance = AttenuatedImportance;
				ConflictDecision.InboxPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
				ConflictDecision.InboxPayload.VerbTag = SenderSlot.VerbTag;
				ConflictDecision.InboxPayload.LocationTag = SenderSlot.LocationTag;
				ConflictDecision.InboxPayload.SubjectAppearanceTags = SenderSlot.SubjectAppearanceTags;
				ConflictDecision.InboxPayload.bConflictsWithExistingMemory = true;
				ConflictDecision.InboxPayload.ReceivedDay = CurrentDay;

				SimulatedReceiverInbox.Add(ConflictDecision.InboxPayload);
				Decisions.Add(MoveTemp(ConflictDecision));
				continue;
			}

			// No conflict: skip if receiver already holds EventId at >= SecondHandGossip (0.5f) weight
			if (ReceiverWeight >= GossipSourceWeight) continue;

			// Receiver only held a weaker unverified claim (0.2f) with matching content: upgrade in-place to SecondHandGossip (0.5f)
			FEGA_GossipTransferDecision UpgradeDecision;
			UpgradeDecision.bShouldTransfer = true;
			UpgradeDecision.bRouteToPendingInbox = false;
			UpgradeDecision.bMarkNeedsConsolidation = false;
			UpgradeDecision.DirectTargetSlotIndex = ExistingReceiverSlot.SlotIndex;

			UpgradeDecision.DirectSlotPayload = SenderSlot;
			UpgradeDecision.DirectSlotPayload.NPCId = ReceiverNPCId;
			UpgradeDecision.DirectSlotPayload.SlotIndex = ExistingReceiverSlot.SlotIndex;
			UpgradeDecision.DirectSlotPayload.SummaryText = HearsaySummary;
			UpgradeDecision.DirectSlotPayload.InitialImportance = AttenuatedImportance;
			UpgradeDecision.DirectSlotPayload.CurrentRetentionScore = AttenuatedRetention;
			UpgradeDecision.DirectSlotPayload.bPermanentLocked = false;
			UpgradeDecision.DirectSlotPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
			UpgradeDecision.DirectSlotPayload.SourceCredibilityWeight = GossipSourceWeight;
			UpgradeDecision.DirectSlotPayload.SourceNPCId = SenderNPCId;
			UpgradeDecision.DirectSlotPayload.CreatedDay = CurrentDay;
			UpgradeDecision.DirectSlotPayload.LastReinforcedDay = CurrentDay;

			SimulatedReceiverSlots[MatchingReceiverIdx] = UpgradeDecision.DirectSlotPayload;
			Decisions.Add(MoveTemp(UpgradeDecision));
			continue;
		}

		// Receiver does not yet hold EventId: select an available or evictable unlocked slot
		const int32 TargetSlotIdx = SelectSlotForEpisodicInsert(SimulatedReceiverSlots, AttenuatedImportance, Config);
		if (TargetSlotIdx == INDEX_NONE) continue;

		FEGA_GossipTransferDecision DirectDecision;
		DirectDecision.bShouldTransfer = true;
		DirectDecision.bRouteToPendingInbox = false;
		DirectDecision.bMarkNeedsConsolidation = false;
		DirectDecision.DirectTargetSlotIndex = TargetSlotIdx;

		DirectDecision.DirectSlotPayload = SenderSlot;
		DirectDecision.DirectSlotPayload.NPCId = ReceiverNPCId;
		DirectDecision.DirectSlotPayload.SlotIndex = TargetSlotIdx;
		DirectDecision.DirectSlotPayload.SummaryText = HearsaySummary;
		DirectDecision.DirectSlotPayload.InitialImportance = AttenuatedImportance;
		DirectDecision.DirectSlotPayload.CurrentRetentionScore = AttenuatedRetention;
		DirectDecision.DirectSlotPayload.bPermanentLocked = false;
		DirectDecision.DirectSlotPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
		DirectDecision.DirectSlotPayload.SourceCredibilityWeight = GossipSourceWeight;
		DirectDecision.DirectSlotPayload.SourceNPCId = SenderNPCId;
		DirectDecision.DirectSlotPayload.CreatedDay = CurrentDay;
		DirectDecision.DirectSlotPayload.LastReinforcedDay = CurrentDay;

		EGA_MemoryRetentionInternal::PutOrReplaceSlotByIndex(SimulatedReceiverSlots, DirectDecision.DirectSlotPayload);
		Decisions.Add(MoveTemp(DirectDecision));
	}

	return Decisions;
}

float FEGA_MemoryRetentionSolver::GetCredibilityWeightForHearsayHop(int32 HopCount)
{
	if (HopCount <= 0) return 1.0f;
	if (HopCount == 1) return 0.72f;
	return 0.48f;
}

FString FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
	FName SenderNPCId,
	FGameplayTag SenderArchetypeTag,
	const FEGA_NPCSubjectRelationRow* SenderRelationToSubject,
	const FString& OriginalSummary,
	int32 NewHopCount,
	FName& OutDistortionTag)
{
	OutDistortionTag = NAME_None;
	const FString Trimmed = OriginalSummary.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return FString();

	if (SenderArchetypeTag == EGA_Tags::AnimStyle_Archetype_Drunkard)
	{
		OutDistortionTag = FName(TEXT("ExaggeratedByDrunkard"));
		FString ExaggeratedCore = EGA_MemoryRetentionInternal::ExtractThirdPersonCoreSummary(Trimmed);
		static const TCHAR* ConflictOrCrimeCues[] = {
			TEXT("争执"), TEXT("口角"), TEXT("推搡"), TEXT("打架"), TEXT("殴打"), TEXT("刺"), TEXT("杀"), TEXT("血"),
			TEXT("偷"), TEXT("盗"), TEXT("窃"), TEXT("抢"), TEXT("尸体"), TEXT("命案"), TEXT("凶"), TEXT("威逼"),
			TEXT("拔剑"), TEXT("冲突"), TEXT("斗殴"), TEXT("袭击"), TEXT("伤人"),
			TEXT("argument"), TEXT("dispute"), TEXT("fight"), TEXT("brawl"), TEXT("murder"), TEXT("kill"),
			TEXT("attack"), TEXT("assault"), TEXT("steal"), TEXT("theft"), TEXT("crime"), TEXT("blood"), TEXT("corpse")
		};
		bool bHasConflictOrCrime = false;
		for (const TCHAR* Cue : ConflictOrCrimeCues)
		{
			if (Cue && (Trimmed.Contains(Cue, ESearchCase::IgnoreCase) || ExaggeratedCore.Contains(Cue, ESearchCase::IgnoreCase)))
			{
				bHasConflictOrCrime = true;
				break;
			}
		}
		if (!bHasConflictOrCrime)
		{
			return FString::Printf(TEXT("听说（带点酒气闲聊）：%s"), *ExaggeratedCore);
		}
		ExaggeratedCore.ReplaceInline(TEXT("争执"), TEXT("大打出手"), ESearchCase::CaseSensitive);
		ExaggeratedCore.ReplaceInline(TEXT("口角"), TEXT("血腥冲突"), ESearchCase::CaseSensitive);
		ExaggeratedCore.ReplaceInline(TEXT("推搡"), TEXT("持械斗殴"), ESearchCase::CaseSensitive);
		ExaggeratedCore.ReplaceInline(TEXT("argument"), TEXT("violent brawl"), ESearchCase::IgnoreCase);
		ExaggeratedCore.ReplaceInline(TEXT("dispute"), TEXT("bloody fight"), ESearchCase::IgnoreCase);
		return FString::Printf(TEXT("听说（醉汉夸大传闻，恐有失实）：闹得天翻地覆，甚至差点出人命——%s"), *ExaggeratedCore);
	}

	if (SenderRelationToSubject != nullptr
		&& (SenderRelationToSubject->DisgustScore >= 60.0f || SenderRelationToSubject->FearScore >= 60.0f))
	{
		OutDistortionTag = FName(TEXT("HostileAggressorFlip"));
		const FString Core = EGA_MemoryRetentionInternal::ExtractThirdPersonCoreSummary(Trimmed);
		return FString::Printf(TEXT("听说（带敌意转述）：那家伙存心挑衅生事——%s"), *Core);
	}

	if (SenderRelationToSubject != nullptr && SenderRelationToSubject->RespectScore >= 70.0f)
	{
		OutDistortionTag = FName(TEXT("RespectSoftened"));
		const FString Core = EGA_MemoryRetentionInternal::ExtractThirdPersonCoreSummary(Trimmed);
		return FString::Printf(TEXT("听说（熟人替其开脱）：多半是场误会——%s"), *Core);
	}

	if (NewHopCount >= 2)
	{
		OutDistortionTag = FName(TEXT("MultiHopVague"));
		const FString Core = EGA_MemoryRetentionInternal::ExtractThirdPersonCoreSummary(Trimmed);
		return FString::Printf(TEXT("道听途说（经多人转述，真假难辨）：%s"), *Core);
	}

	OutDistortionTag = FName(TEXT("StandardHearsay"));
	return RewriteSummaryAsSecondHandHearsay(SenderNPCId, Trimmed);
}

TArray<FEGA_GossipTransferDecision> FEGA_MemoryRetentionSolver::EvaluatePersonaBiasedZeroComputeGossip(
	FName SenderNPCId,
	FGameplayTag SenderArchetypeTag,
	const TMap<FName, FEGA_NPCSubjectRelationRow>& SenderRelations,
	const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
	FName ReceiverNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
	const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
	int32 CurrentDay)
{
	return EvaluatePersonaBiasedZeroComputeGossip(
		SenderNPCId,
		SenderArchetypeTag,
		SenderRelations,
		SenderSlots,
		ReceiverNPCId,
		ReceiverSlots,
		ReceiverInbox,
		CurrentDay,
		UEGA_DeveloperSettings::GetActiveConfig());
}

TArray<FEGA_GossipTransferDecision> FEGA_MemoryRetentionSolver::EvaluatePersonaBiasedZeroComputeGossip(
	FName SenderNPCId,
	FGameplayTag SenderArchetypeTag,
	const TMap<FName, FEGA_NPCSubjectRelationRow>& SenderRelations,
	const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
	FName ReceiverNPCId,
	const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
	const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
	int32 CurrentDay,
	const FEGA_FeatureConfig& Config)
{
	TArray<FEGA_GossipTransferDecision> Decisions;
	if (!IsZeroComputeGossipEnabled(Config)) return Decisions;
	if (SenderSlots.IsEmpty() || SenderNPCId.IsNone() || ReceiverNPCId.IsNone()) return Decisions;
	if (SenderNPCId == ReceiverNPCId) return Decisions;

	const float MinGossipScore = Config.MemoryAndGossip.GossipMinImportance;

	TArray<FEGA_EpisodicMemorySlot> SimulatedReceiverSlots = ReceiverSlots;
	TArray<FEGA_PendingInboxEntry> SimulatedReceiverInbox = ReceiverInbox;

	for (const FEGA_EpisodicMemorySlot& SenderSlot : SenderSlots)
	{
		if (SenderSlot.IsEmptySlot()) continue;
		if (SenderSlot.CurrentRetentionScore < MinGossipScore) continue;

		const int32 NewHop = FMath::Max(0, SenderSlot.HearsayHopCount) + 1;
		const float HopCredibilityWeight = GetCredibilityWeightForHearsayHop(NewHop);
		const FEGA_NPCSubjectRelationRow* SenderRelation = !SenderSlot.SubjectKey.IsNone()
			? SenderRelations.Find(SenderSlot.SubjectKey)
			: nullptr;

		FName DistortionTag = NAME_None;
		const FString MutatedSummary = ApplyPersonaBiasedRumorMutation(
			SenderNPCId,
			SenderArchetypeTag,
			SenderRelation,
			SenderSlot.SummaryText,
			NewHop,
			DistortionTag);

		if (EGA_MemoryRetentionInternal::HasDuplicateInboxRumor(SimulatedReceiverInbox, SenderSlot.EventId, SenderSlot.SummaryText)
			|| EGA_MemoryRetentionInternal::HasDuplicateInboxRumor(SimulatedReceiverInbox, SenderSlot.EventId, MutatedSummary))
		{
			continue;
		}

		const float MaxGossipImportance = FMath::Max(0.0f, Config.MemoryAndGossip.PermanentLockImportance - 0.1f);
		const float AttenuatedImportance = FMath::Min(
			FMath::Clamp(SenderSlot.InitialImportance * GossipImportanceAttenuation, 0.0f, 100.0f),
			MaxGossipImportance);
		const float EffectiveSenderRetention = (SenderSlot.CurrentRetentionScore > 0.0f)
			? SenderSlot.CurrentRetentionScore
			: SenderSlot.InitialImportance;
		const float AttenuatedRetention = FMath::Min(
			AttenuatedImportance,
			FMath::Clamp(EffectiveSenderRetention * GossipImportanceAttenuation, 0.0f, 100.0f));
		const int32 MatchingReceiverIdx = FindSlotArrayIndexByEventId(SimulatedReceiverSlots, SenderSlot.EventId);

		if (MatchingReceiverIdx != INDEX_NONE)
		{
			const FEGA_EpisodicMemorySlot& ExistingReceiverSlot = SimulatedReceiverSlots[MatchingReceiverIdx];
			const float ReceiverWeight = (ExistingReceiverSlot.SourceCredibilityWeight > 0.0f)
				? ExistingReceiverSlot.SourceCredibilityWeight
				: FEGA_EpistemicWeights::GetSourceWeight(ExistingReceiverSlot.SourceType);

			const bool bCompleteEyewitness = (ExistingReceiverSlot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed)
				&& !ExistingReceiverSlot.SubjectKey.IsNone();
			if (bCompleteEyewitness) continue;

			const bool bConflictingSubject = (SenderSlot.SubjectKey != ExistingReceiverSlot.SubjectKey);
			const bool bConflictingSummary = !MutatedSummary.IsEmpty()
				&& !ExistingReceiverSlot.SummaryText.IsEmpty()
				&& !MutatedSummary.Equals(ExistingReceiverSlot.SummaryText, ESearchCase::IgnoreCase)
				&& !SenderSlot.SummaryText.Equals(ExistingReceiverSlot.SummaryText, ESearchCase::IgnoreCase);

			const bool bReceiverAlreadyConsolidatedSameSubject = !bConflictingSubject
				&& (ExistingReceiverSlot.SourceNPCId == SenderNPCId
					|| (ReceiverWeight >= HopCredibilityWeight && ExistingReceiverSlot.LastReinforcedDay >= SenderSlot.LastReinforcedDay));
			const bool bHasConflict = bConflictingSubject || (bConflictingSummary && !bReceiverAlreadyConsolidatedSameSubject);

			if (bHasConflict)
			{
				if (!Config.MemoryAndGossip.bEnableLazyMemoryConsolidation) continue;

				FEGA_GossipTransferDecision ConflictDecision;
				ConflictDecision.bShouldTransfer = true;
				ConflictDecision.bRouteToPendingInbox = true;
				ConflictDecision.bMarkNeedsConsolidation = true;
				ConflictDecision.DirectTargetSlotIndex = INDEX_NONE;

				ConflictDecision.InboxPayload.InboxRowId = 0;
				ConflictDecision.InboxPayload.ReceiverNPCId = ReceiverNPCId;
				ConflictDecision.InboxPayload.SenderNPCId = SenderNPCId;
				ConflictDecision.InboxPayload.EventId = SenderSlot.EventId;
				ConflictDecision.InboxPayload.SubjectKey = SenderSlot.SubjectKey;
				ConflictDecision.InboxPayload.RumorSummary = MutatedSummary;
				ConflictDecision.InboxPayload.PerceivedImportance = AttenuatedImportance;
				ConflictDecision.InboxPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
				ConflictDecision.InboxPayload.VerbTag = SenderSlot.VerbTag;
				ConflictDecision.InboxPayload.LocationTag = SenderSlot.LocationTag;
				ConflictDecision.InboxPayload.SubjectAppearanceTags = SenderSlot.SubjectAppearanceTags;
				ConflictDecision.InboxPayload.bConflictsWithExistingMemory = true;
				ConflictDecision.InboxPayload.ReceivedDay = CurrentDay;

				SimulatedReceiverInbox.Add(ConflictDecision.InboxPayload);
				Decisions.Add(MoveTemp(ConflictDecision));
				continue;
			}

			if (ReceiverWeight >= HopCredibilityWeight) continue;

			FEGA_GossipTransferDecision UpgradeDecision;
			UpgradeDecision.bShouldTransfer = true;
			UpgradeDecision.bRouteToPendingInbox = false;
			UpgradeDecision.bMarkNeedsConsolidation = false;
			UpgradeDecision.DirectTargetSlotIndex = ExistingReceiverSlot.SlotIndex;

			UpgradeDecision.DirectSlotPayload = SenderSlot;
			UpgradeDecision.DirectSlotPayload.NPCId = ReceiverNPCId;
			UpgradeDecision.DirectSlotPayload.SlotIndex = ExistingReceiverSlot.SlotIndex;
			UpgradeDecision.DirectSlotPayload.SummaryText = MutatedSummary;
			UpgradeDecision.DirectSlotPayload.InitialImportance = AttenuatedImportance;
			UpgradeDecision.DirectSlotPayload.CurrentRetentionScore = AttenuatedRetention;
			UpgradeDecision.DirectSlotPayload.bPermanentLocked = false;
			UpgradeDecision.DirectSlotPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
			UpgradeDecision.DirectSlotPayload.SourceCredibilityWeight = HopCredibilityWeight;
			UpgradeDecision.DirectSlotPayload.SourceNPCId = SenderNPCId;
			UpgradeDecision.DirectSlotPayload.CreatedDay = CurrentDay;
			UpgradeDecision.DirectSlotPayload.LastReinforcedDay = CurrentDay;
			UpgradeDecision.DirectSlotPayload.HearsayHopCount = NewHop;
			UpgradeDecision.DirectSlotPayload.RumorDistortionTag = DistortionTag;

			SimulatedReceiverSlots[MatchingReceiverIdx] = UpgradeDecision.DirectSlotPayload;
			Decisions.Add(MoveTemp(UpgradeDecision));
			continue;
		}

		const int32 TargetSlotIdx = SelectSlotForEpisodicInsert(SimulatedReceiverSlots, AttenuatedImportance, Config);
		if (TargetSlotIdx == INDEX_NONE) continue;

		FEGA_GossipTransferDecision DirectDecision;
		DirectDecision.bShouldTransfer = true;
		DirectDecision.bRouteToPendingInbox = false;
		DirectDecision.bMarkNeedsConsolidation = false;
		DirectDecision.DirectTargetSlotIndex = TargetSlotIdx;

		DirectDecision.DirectSlotPayload = SenderSlot;
		DirectDecision.DirectSlotPayload.NPCId = ReceiverNPCId;
		DirectDecision.DirectSlotPayload.SlotIndex = TargetSlotIdx;
		DirectDecision.DirectSlotPayload.SummaryText = MutatedSummary;
		DirectDecision.DirectSlotPayload.InitialImportance = AttenuatedImportance;
		DirectDecision.DirectSlotPayload.CurrentRetentionScore = AttenuatedRetention;
		DirectDecision.DirectSlotPayload.bPermanentLocked = false;
		DirectDecision.DirectSlotPayload.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
		DirectDecision.DirectSlotPayload.SourceCredibilityWeight = HopCredibilityWeight;
		DirectDecision.DirectSlotPayload.SourceNPCId = SenderNPCId;
		DirectDecision.DirectSlotPayload.CreatedDay = CurrentDay;
		DirectDecision.DirectSlotPayload.LastReinforcedDay = CurrentDay;
		DirectDecision.DirectSlotPayload.HearsayHopCount = NewHop;
		DirectDecision.DirectSlotPayload.RumorDistortionTag = DistortionTag;

		EGA_MemoryRetentionInternal::PutOrReplaceSlotByIndex(SimulatedReceiverSlots, DirectDecision.DirectSlotPayload);
		Decisions.Add(MoveTemp(DirectDecision));
	}

	return Decisions;
}

FEGA_ConsolidationApplyResult FEGA_MemoryRetentionSolver::ApplyConsolidationOutput(
	const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
	TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
	FEGA_NPCSubjectRelationRow& InOutSubjectRelation,
	int32 CurrentDay,
	const FEGA_EpisodicMemorySlot* OptionalCandidateSlot,
	EEGA_EpistemicSourceType ChallengingSourceType,
	FEGA_NPCCognitiveProfileRow* OptionalInOutProfile)
{
	return ApplyConsolidationOutput(
		ConsolidationOutput,
		InOutSlots,
		InOutSubjectRelation,
		CurrentDay,
		UEGA_DeveloperSettings::GetActiveConfig(),
		OptionalCandidateSlot,
		ChallengingSourceType,
		OptionalInOutProfile);
}

FEGA_ConsolidationApplyResult FEGA_MemoryRetentionSolver::ApplyConsolidationOutput(
	const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
	TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
	FEGA_NPCSubjectRelationRow& InOutSubjectRelation,
	int32 CurrentDay,
	const FEGA_FeatureConfig& Config,
	const FEGA_EpisodicMemorySlot* OptionalCandidateSlot,
	EEGA_EpistemicSourceType ChallengingSourceType,
	FEGA_NPCCognitiveProfileRow* OptionalInOutProfile)
{
	FEGA_ConsolidationApplyResult Result;
	if (!IsLazyConsolidationEnabled(Config))
	{
		Result.bExecuted = false;
		Result.SlotVerdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
		return Result;
	}

	Result.bExecuted = true;

	FEGA_MemoryConsolidationOutput Sanitized = ConsolidationOutput;
	Sanitized.SanitizeInPlace();

	const int32 MaxSlots = EGA_MemoryRetentionInternal::ClampConfiguredMaxSlots(Config);
	const float LockThreshold = Config.MemoryAndGossip.PermanentLockImportance;
	const EEGA_EpistemicSourceType EffectiveSource = OptionalCandidateSlot ? OptionalCandidateSlot->SourceType : ChallengingSourceType;
	const float IncomingWeight = FEGA_EpistemicWeights::GetSourceWeight(EffectiveSource);

	// Pre-validate Overwrite against C++ Engine Sovereignty Gate BEFORE mutating slots or letting a hallucinated lie wipe impression
	if (Sanitized.Operation == EEGA_MemoryOperation::Overwrite)
	{
		if (Sanitized.TargetSlotIndex < 0 || Sanitized.TargetSlotIndex >= MaxSlots)
		{
			Result.bSovereigntyBlockedOverwrite = true;
			Result.AffectedSlotIndex = Sanitized.TargetSlotIndex;
			Result.SlotVerdict = EEGA_EpistemicVerdict::RejectLowerCredibility;
			return Result;
		}

		const int32 ExistingArrayIdx = FindSlotArrayIndexBySlotNumber(InOutSlots, Sanitized.TargetSlotIndex);
		if (ExistingArrayIdx != INDEX_NONE)
		{
			const FEGA_EpisodicMemorySlot& TargetSlot = InOutSlots[ExistingArrayIdx];
			const float ExistingWeight = FEGA_EpistemicWeights::GetSourceWeight(TargetSlot.SourceType);
			const bool bLowerCredibilityAgainstWitness = (TargetSlot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed)
				&& (IncomingWeight < ExistingWeight || (TargetSlot.IsEffectivelyLocked(LockThreshold) && OptionalCandidateSlot == nullptr));
			const bool bLockedSlotBlockedByLowerClaim = TargetSlot.IsEffectivelyLocked(LockThreshold)
				&& (IncomingWeight < ExistingWeight)
				&& (!TargetSlot.SubjectKey.IsNone() || EffectiveSource == EEGA_EpistemicSourceType::UnverifiedPlayerClaim);

			if (bLowerCredibilityAgainstWitness || bLockedSlotBlockedByLowerClaim)
			{
				Result.bSovereigntyBlockedOverwrite = true;
				Result.bSlotsModified = false;
				Result.AffectedSlotIndex = Sanitized.TargetSlotIndex;
				Result.SlotVerdict = (EffectiveSource == EEGA_EpistemicSourceType::UnverifiedPlayerClaim)
					? EEGA_EpistemicVerdict::LieDetected_RejectOverwrite
					: EEGA_EpistemicVerdict::RejectLowerCredibility;
				return Result;
			}
		}
	}

	const bool bHasExplicitEpisodicSummary = !Sanitized.EpisodicSummary60.IsEmpty();

	// Update per-subject qualitative impression (<= 80 chars) and [0, 100] System 0 reflex cache
	InOutSubjectRelation.FearScore = Sanitized.FearScore;
	InOutSubjectRelation.RespectScore = Sanitized.RespectScore;
	InOutSubjectRelation.DisgustScore = Sanitized.DisgustScore;
	if (!Sanitized.RewrittenImpression80.IsEmpty())
	{
		InOutSubjectRelation.ImpressionSummary80 = Sanitized.RewrittenImpression80;
	}
	InOutSubjectRelation.SanitizeInPlace();
	Result.bRelationUpdated = true;

	if (OptionalInOutProfile)
	{
		OptionalInOutProfile->bNeedsConsolidation = false;
		OptionalInOutProfile->LastConsolidatedDay = CurrentDay;
		if (Sanitized.TomorrowAutonomousGoalTag.IsValid() && Config.MemoryAndGossip.bEnableSleepRumination)
		{
			OptionalInOutProfile->TomorrowAutonomousGoalTag = Sanitized.TomorrowAutonomousGoalTag;
		}
	}

	switch (Sanitized.Operation)
	{
	case EEGA_MemoryOperation::Ignore:
		Result.SlotVerdict = EEGA_EpistemicVerdict::RejectLowerCredibility;
		break;

	case EEGA_MemoryOperation::LieDetected:
		Result.SlotVerdict = EEGA_EpistemicVerdict::LieDetected_RejectOverwrite;
		break;

	case EEGA_MemoryOperation::Add:
	{
		FEGA_EpisodicMemorySlot NewSlot;
		if (OptionalCandidateSlot)
		{
			NewSlot = *OptionalCandidateSlot;
			if (bHasExplicitEpisodicSummary)
			{
				NewSlot.SummaryText = Sanitized.EpisodicSummary60;
				if (Sanitized.EpisodicImportance > 0.0f)
				{
					NewSlot.InitialImportance = Sanitized.EpisodicImportance;
					NewSlot.CurrentRetentionScore = Sanitized.EpisodicImportance;
				}
			}
		}
		else
		{
			NewSlot.NPCId = InOutSubjectRelation.NPCId;
			NewSlot.SubjectKey = InOutSubjectRelation.SubjectKey;
			if (bHasExplicitEpisodicSummary)
			{
				NewSlot.SummaryText = Sanitized.EpisodicSummary60;
				NewSlot.InitialImportance = (Sanitized.EpisodicImportance > 0.0f) ? Sanitized.EpisodicImportance : 50.0f;
				NewSlot.CurrentRetentionScore = NewSlot.InitialImportance;
			}
			else
			{
				NewSlot.SummaryText = Sanitized.RewrittenImpression80;
				const float MaxEmotion = FMath::Max3(Sanitized.FearScore, Sanitized.RespectScore, Sanitized.DisgustScore);
				NewSlot.InitialImportance = (MaxEmotion > 0.0f) ? MaxEmotion : 50.0f;
			}
			NewSlot.SourceType = EffectiveSource;
			NewSlot.CreatedDay = CurrentDay;
		}

		if (NewSlot.NPCId.IsNone()) NewSlot.NPCId = InOutSubjectRelation.NPCId;
		if (NewSlot.CreatedDay <= 0) NewSlot.CreatedDay = CurrentDay;
		NewSlot.LastReinforcedDay = CurrentDay;
		NormalizeEpisodicSlot(NewSlot, Config);

		const int32 TargetSlotIdx = SelectSlotForEpisodicInsert(InOutSlots, NewSlot.InitialImportance, Config);
		if (TargetSlotIdx != INDEX_NONE)
		{
			NewSlot.SlotIndex = TargetSlotIdx;
			EGA_MemoryRetentionInternal::PutOrReplaceSlotByIndex(InOutSlots, NewSlot);
			Result.bSlotsModified = true;
			Result.AffectedSlotIndex = TargetSlotIdx;
			Result.SlotVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
		}
		else
		{
			Result.SlotVerdict = EEGA_EpistemicVerdict::RejectLowerCredibility;
		}
		break;
	}

	case EEGA_MemoryOperation::Overwrite:
	{
		const int32 ExistingArrayIdx = FindSlotArrayIndexBySlotNumber(InOutSlots, Sanitized.TargetSlotIndex);
		if (ExistingArrayIdx != INDEX_NONE)
		{
			FEGA_EpisodicMemorySlot& ExistingSlot = InOutSlots[ExistingArrayIdx];
			const bool bWasLockedBeforeMerge = ExistingSlot.IsEffectivelyLocked(LockThreshold);

			if (OptionalCandidateSlot)
			{
				if (!OptionalCandidateSlot->EventId.IsEmpty()) ExistingSlot.EventId = OptionalCandidateSlot->EventId;
				if (!OptionalCandidateSlot->SubjectKey.IsNone()) ExistingSlot.SubjectKey = OptionalCandidateSlot->SubjectKey;
				if (!OptionalCandidateSlot->SubjectAppearanceTags.IsEmpty()) ExistingSlot.SubjectAppearanceTags = OptionalCandidateSlot->SubjectAppearanceTags;
				if (OptionalCandidateSlot->VerbTag.IsValid()) ExistingSlot.VerbTag = OptionalCandidateSlot->VerbTag;
				if (OptionalCandidateSlot->LocationTag.IsValid()) ExistingSlot.LocationTag = OptionalCandidateSlot->LocationTag;

				if (IncomingWeight >= FEGA_EpistemicWeights::GetSourceWeight(ExistingSlot.SourceType))
				{
					ExistingSlot.SourceType = OptionalCandidateSlot->SourceType;
					ExistingSlot.SourceCredibilityWeight = IncomingWeight;
					ExistingSlot.SourceNPCId = OptionalCandidateSlot->SourceNPCId;
				}
			}

			if (bHasExplicitEpisodicSummary)
			{
				ExistingSlot.SummaryText = Sanitized.EpisodicSummary60;
				if (ExistingSlot.SubjectKey.IsNone() && !InOutSubjectRelation.SubjectKey.IsNone())
				{
					ExistingSlot.SubjectKey = InOutSubjectRelation.SubjectKey;
				}
				if (Sanitized.EpisodicImportance > 0.0f)
				{
					ExistingSlot.InitialImportance = bWasLockedBeforeMerge
						? FMath::Clamp(FMath::Max(ExistingSlot.InitialImportance, Sanitized.EpisodicImportance), 0.0f, 100.0f)
						: Sanitized.EpisodicImportance;
					ExistingSlot.CurrentRetentionScore = bWasLockedBeforeMerge
						? FMath::Clamp(FMath::Max(ExistingSlot.CurrentRetentionScore, Sanitized.EpisodicImportance), 0.0f, 100.0f)
						: Sanitized.EpisodicImportance;
				}
			}
			else if (OptionalCandidateSlot)
			{
				if (!OptionalCandidateSlot->SummaryText.IsEmpty()) ExistingSlot.SummaryText = OptionalCandidateSlot->SummaryText;
				ExistingSlot.InitialImportance = FMath::Clamp(FMath::Max(ExistingSlot.InitialImportance, OptionalCandidateSlot->InitialImportance), 0.0f, 100.0f);
				ExistingSlot.CurrentRetentionScore = FMath::Clamp(
					FMath::Max(ExistingSlot.CurrentRetentionScore, OptionalCandidateSlot->CurrentRetentionScore > 0.0f ? OptionalCandidateSlot->CurrentRetentionScore : ExistingSlot.InitialImportance),
					0.0f,
					100.0f);
			}
			else
			{
				if (!Sanitized.RewrittenImpression80.IsEmpty()) ExistingSlot.SummaryText = Sanitized.RewrittenImpression80;
				if (ExistingSlot.SubjectKey.IsNone() && !InOutSubjectRelation.SubjectKey.IsNone())
				{
					ExistingSlot.SubjectKey = InOutSubjectRelation.SubjectKey;
				}
			}

			ExistingSlot.bPermanentLocked = bWasLockedBeforeMerge || ExistingSlot.IsEffectivelyLocked(LockThreshold);
			ExistingSlot.LastReinforcedDay = CurrentDay;
		}
		else
		{
			FEGA_EpisodicMemorySlot InsertedSlot = OptionalCandidateSlot ? *OptionalCandidateSlot : FEGA_EpisodicMemorySlot();
			if (InsertedSlot.NPCId.IsNone()) InsertedSlot.NPCId = InOutSubjectRelation.NPCId;
			if (InsertedSlot.SubjectKey.IsNone()) InsertedSlot.SubjectKey = InOutSubjectRelation.SubjectKey;
			if (bHasExplicitEpisodicSummary)
			{
				InsertedSlot.SummaryText = Sanitized.EpisodicSummary60;
				if (Sanitized.EpisodicImportance > 0.0f)
				{
					InsertedSlot.InitialImportance = Sanitized.EpisodicImportance;
					InsertedSlot.CurrentRetentionScore = Sanitized.EpisodicImportance;
				}
			}
			else
			{
				if (InsertedSlot.SummaryText.IsEmpty()) InsertedSlot.SummaryText = Sanitized.RewrittenImpression80;
				if (InsertedSlot.InitialImportance <= 0.0f)
				{
					const float MaxEmotion = FMath::Max3(Sanitized.FearScore, Sanitized.RespectScore, Sanitized.DisgustScore);
					InsertedSlot.InitialImportance = (MaxEmotion > 0.0f) ? MaxEmotion : 50.0f;
				}
			}
			InsertedSlot.SlotIndex = Sanitized.TargetSlotIndex;
			InsertedSlot.SourceType = EffectiveSource;
			if (InsertedSlot.CreatedDay <= 0) InsertedSlot.CreatedDay = CurrentDay;
			InsertedSlot.LastReinforcedDay = CurrentDay;
			NormalizeEpisodicSlot(InsertedSlot, Config);
			InOutSlots.Add(MoveTemp(InsertedSlot));
		}

		Result.bSlotsModified = true;
		Result.AffectedSlotIndex = Sanitized.TargetSlotIndex;
		Result.SlotVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
		break;
	}

	default:
		Result.SlotVerdict = EEGA_EpistemicVerdict::RejectLowerCredibility;
		break;
	}

	return Result;
}

bool FEGA_MemoryRetentionSolver::UpdateSubjectRepeatQuarantine(
	FEGA_NPCSubjectRelationRow& InOutRelation,
	bool bIsRepeatedInput,
	double CurrentWorldSeconds)
{
	return UpdateSubjectRepeatQuarantine(InOutRelation, bIsRepeatedInput, CurrentWorldSeconds, UEGA_DeveloperSettings::GetActiveConfig());
}

bool FEGA_MemoryRetentionSolver::UpdateSubjectRepeatQuarantine(
	FEGA_NPCSubjectRelationRow& InOutRelation,
	bool bIsRepeatedInput,
	double CurrentWorldSeconds,
	const FEGA_FeatureConfig& Config)
{
	if (!Config.CoreAndTier.bEnableEmergentAgentEngine) return false;
	if (InOutRelation.IsIgnoredAt(CurrentWorldSeconds)) return true;

	// If a previous quarantine cooldown has expired, reset repeat history so one stray repeat does not instantly re-ban.
	if (InOutRelation.IgnoreUntilWorldSeconds > 0.0 && CurrentWorldSeconds >= InOutRelation.IgnoreUntilWorldSeconds)
	{
		InOutRelation.IgnoreUntilWorldSeconds = 0.0;
		InOutRelation.ConsecutiveRepeatCount = 0;
	}

	if (!bIsRepeatedInput)
	{
		InOutRelation.ConsecutiveRepeatCount = 0;
		return false;
	}

	InOutRelation.ConsecutiveRepeatCount = FMath::Max(0, InOutRelation.ConsecutiveRepeatCount) + 1;
	const int32 QuarantineThreshold = FMath::Max(1, Config.SensoryAndAntiAbuse.RepeatIgnoreCount);
	if (InOutRelation.ConsecutiveRepeatCount >= QuarantineThreshold)
	{
		const double CooldownSec = static_cast<double>(FMath::Max(0.0f, Config.SensoryAndAntiAbuse.IgnoreCooldownSeconds));
		InOutRelation.IgnoreUntilWorldSeconds = CurrentWorldSeconds + CooldownSec;
		return true;
	}

	return false;
}
