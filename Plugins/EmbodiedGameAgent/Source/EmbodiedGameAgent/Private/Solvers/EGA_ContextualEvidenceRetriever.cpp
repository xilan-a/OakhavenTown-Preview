// Copyright Cooker Project. All Rights Reserved.

#include "Solvers/EGA_ContextualEvidenceRetriever.h"

#include "Components/EGA_AgentComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"

namespace EGA_ContextualEvidenceInternal
{
	static FString TruncateCompact(const FString& InStr, int32 MaxChars)
	{
		if (MaxChars <= 0) return FString();
		if (InStr.Len() <= MaxChars) return InStr;
		if (MaxChars <= 3) return InStr.Left(MaxChars);
		return InStr.Left(MaxChars - 3) + TEXT("...");
	}

	static const TCHAR* ProposalKindToShortLabel(EEGA_ProposalKind Kind)
	{
		switch (Kind)
		{
		case EEGA_ProposalKind::PrivateBarter: return TEXT("Barter");
		case EEGA_ProposalKind::CreditOrDebt: return TEXT("Credit");
		case EEGA_ProposalKind::FacilityAccess: return TEXT("StationAccess");
		case EEGA_ProposalKind::OutputForRent: return TEXT("OutputForRent");
		case EEGA_ProposalKind::HireAssistance: return TEXT("Hire");
		default: return TEXT("Contract");
		}
	}
}

FEGA_ContextualEvidencePacket FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
	const UEGA_HarnessWorldSubsystem* Harness,
	FName ObserverNPCId,
	FName InterlocutorEntityId,
	const FString& TopicHint,
	int32 MaxCombinedEpistemicProposalChars)
{
	FEGA_ContextualEvidencePacket Packet;
	if (!IsValid(Harness) || ObserverNPCId.IsNone()) return Packet;

	const int32 TotalBudget = FMath::Clamp(MaxCombinedEpistemicProposalChars, 80, DefaultMaxEpistemicProposalBudgetChars);
	const double NowSimHours = Harness->GetCurrentAuthoritativeSimTimeHours();

	// 1. Prioritize actionable open bilateral proposals (incoming proposals targeting Observer first!).
	const TArray<FEGA_BilateralProposal> OpenProposals = Harness->QueryCommitmentProposalsForEntity(ObserverNPCId, /*bOnlyOpen=*/true);
	if (!OpenProposals.IsEmpty())
	{
		TArray<const FEGA_BilateralProposal*> SortedProposals;
		SortedProposals.Reserve(OpenProposals.Num());
		for (const FEGA_BilateralProposal& P : OpenProposals)
		{
			SortedProposals.Add(&P);
		}
		SortedProposals.Sort([ObserverNPCId, InterlocutorEntityId](const FEGA_BilateralProposal& A, const FEGA_BilateralProposal& B)
		{
			const int32 ScoreA = (A.TargetEntityId == ObserverNPCId ? 4 : 0)
				+ ((!InterlocutorEntityId.IsNone() && (A.ProposerEntityId == InterlocutorEntityId || A.TargetEntityId == InterlocutorEntityId)) ? 2 : 0);
			const int32 ScoreB = (B.TargetEntityId == ObserverNPCId ? 4 : 0)
				+ ((!InterlocutorEntityId.IsNone() && (B.ProposerEntityId == InterlocutorEntityId || B.TargetEntityId == InterlocutorEntityId)) ? 2 : 0);
			if (ScoreA != ScoreB) return ScoreA > ScoreB;
			return A.CreatedSimTimeHours > B.CreatedSimTimeHours;
		});

		const int32 ProposalBudget = FMath::Min(TotalBudget, 150);
		TArray<FString> Lines;
		int32 UsedChars = 0;
		for (const FEGA_BilateralProposal* P : SortedProposals)
		{
			if (!P || Lines.Num() >= 2) break;
			const bool bIncoming = (P->TargetEntityId == ObserverNPCId);
			const FName PeerId = bIncoming ? P->ProposerEntityId : P->TargetEntityId;
			const FString ShortGuid = P->ProposalId.ToString(EGuidFormats::Digits).Left(8);
			const FString Terms = !P->TermsSummary.IsEmpty()
				? EGA_ContextualEvidenceInternal::TruncateCompact(P->TermsSummary, 48)
				: FString::Printf(TEXT("%s@%s"), EGA_ContextualEvidenceInternal::ProposalKindToShortLabel(P->Kind), *P->TargetStationOrObjectId.ToString());
			const FString Entry = FString::Printf(
				TEXT("%s[%s]%s:%s"),
				bIncoming ? TEXT("IN:") : TEXT("OUT:"),
				*ShortGuid,
				*PeerId.ToString(),
				*Terms);
			const int32 AddedLen = Entry.Len() + (Lines.IsEmpty() ? 0 : 2);
			if (UsedChars + AddedLen > ProposalBudget && !Lines.IsEmpty()) break;
			Lines.Add(Entry);
			UsedChars += AddedLen;
		}
		if (!Lines.IsEmpty())
		{
			Packet.PendingProposalsSummary = EGA_ContextualEvidenceInternal::TruncateCompact(
				FString::Join(Lines, TEXT("; ")),
				ProposalBudget);
		}
	}

	// 2. Fill remaining budget with highest-relevance subjective epistemic facts (direct sightings & trusted rumors).
	const int32 RemainingBudget = TotalBudget - Packet.PendingProposalsSummary.Len();
	if (RemainingBudget >= 40)
	{
		if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(Harness))
		{
			const TArray<FEGA_PerceivedWorldFact> Facts = MemSub->GetPerceivedWorldFacts(ObserverNPCId, NAME_None, 16);
			if (!Facts.IsEmpty())
			{
				TArray<const FEGA_PerceivedWorldFact*> Ranked;
				Ranked.Reserve(Facts.Num());
				for (const FEGA_PerceivedWorldFact& F : Facts) Ranked.Add(&F);

				Ranked.Sort([InterlocutorEntityId, &TopicHint](const FEGA_PerceivedWorldFact& A, const FEGA_PerceivedWorldFact& B)
				{
					auto ScoreFact = [InterlocutorEntityId, &TopicHint](const FEGA_PerceivedWorldFact& F) -> float
					{
						float Score = F.Confidence01 * 2.0f;
						if (!InterlocutorEntityId.IsNone() && (F.SubjectId == InterlocutorEntityId || F.SourceEntityId == InterlocutorEntityId))
						{
							Score += 3.0f;
						}
						if (!TopicHint.IsEmpty()
							&& (TopicHint.Contains(F.SubjectId.ToString(), ESearchCase::IgnoreCase)
								|| TopicHint.Contains(F.FactKey.ToString(), ESearchCase::IgnoreCase)
								|| (!F.ObservedValue.IsEmpty() && TopicHint.Contains(F.ObservedValue.Left(12), ESearchCase::IgnoreCase))))
						{
							Score += 2.5f;
						}
						return Score;
					};
					const float SA = ScoreFact(A);
					const float SB = ScoreFact(B);
					if (!FMath::IsNearlyEqual(SA, SB, 0.01f)) return SA > SB;
					return A.ObservedSimHours > B.ObservedSimHours;
				});

				TArray<FString> FactLines;
				int32 UsedChars = 0;
				for (const FEGA_PerceivedWorldFact* F : Ranked)
				{
					if (!F || FactLines.Num() >= 3) break;
					const float AgeHours = static_cast<float>(FMath::Max(0.0, NowSimHours - F->ObservedSimHours));
					const FString SrcLabel = (F->Confidence01 >= 0.99f || F->SourceEntityId == ObserverNPCId)
						? TEXT("saw")
						: FString::Printf(TEXT("via:%s@%.1f"), *F->SourceEntityId.ToString(), F->Confidence01);
					const FString ValCompact = EGA_ContextualEvidenceInternal::TruncateCompact(F->ObservedValue, 32);
					const FString Entry = FString::Printf(
						TEXT("%s.%s=%s(%s,%.1fh)"),
						*F->SubjectId.ToString(),
						*F->FactKey.ToString(),
						*ValCompact,
						*SrcLabel,
						AgeHours);
					const int32 AddedLen = Entry.Len() + (FactLines.IsEmpty() ? 0 : 2);
					if (UsedChars + AddedLen > RemainingBudget && !FactLines.IsEmpty()) break;
					FactLines.Add(Entry);
					UsedChars += AddedLen;
				}
				if (!FactLines.IsEmpty())
				{
					Packet.ObservedWorldSummary = EGA_ContextualEvidenceInternal::TruncateCompact(
						FString::Join(FactLines, TEXT("; ")),
						RemainingBudget);
				}
			}
		}
	}

	return Packet;
}

FString FEGA_ContextualEvidenceRetriever::BuildDutyCostNote(
	const UEGA_AgentComponent* AgentComp,
	float HourOfDay,
	bool bIsRestDay)
{
	if (!IsValid(AgentComp)) return FString();

	const bool bIsTypicalWorkHours = !bIsRestDay && ((HourOfDay >= 8.5f && HourOfDay < 12.0f) || (HourOfDay >= 13.5f && HourOfDay < 17.5f));
	const bool bHasOpenTasks = AgentComp->HasOpenAgentTasks();

	if (bHasOpenTasks)
	{
		return TEXT("DutyCost: You have an active task; brief practical exchange is fine, avoid long detours unless urgent/profitable.");
	}
	if (bIsTypicalWorkHours)
	{
		return TEXT("DutyCost: Currently on shift (leaving post briefly is allowed for trade, contracts, help, or urgent matters, but costs shift time).");
	}
	if (bIsRestDay)
	{
		return TEXT("DutyCost: Rest day off-duty; free to socialize, trade, craft, or pursue personal projects.");
	}
	return FString();
}

FString FEGA_ContextualEvidenceRetriever::SelectIdleAspirationHint(
	const UEGA_CharacterCardDataAsset* Card,
	FName NPCId,
	int32 CurrentDayIndex,
	double CurrentSimHours)
{
	if (!IsValid(Card) || Card->AspirationSeeds.IsEmpty()) return FString();

	TArray<FString> ValidSeeds;
	for (const FString& RawSeed : Card->AspirationSeeds)
	{
		const FString Trimmed = RawSeed.TrimStartAndEnd();
		if (!Trimmed.IsEmpty()) ValidSeeds.Add(Trimmed);
	}
	if (ValidSeeds.IsEmpty()) return FString();

	const int32 WindowIndex = FMath::FloorToInt(CurrentSimHours / 3.0);
	const uint32 HashVal = HashCombineFast(GetTypeHash(NPCId), HashCombineFast(GetTypeHash(CurrentDayIndex), GetTypeHash(WindowIndex)));
	return ValidSeeds[static_cast<int32>(HashVal % static_cast<uint32>(ValidSeeds.Num()))];
}
