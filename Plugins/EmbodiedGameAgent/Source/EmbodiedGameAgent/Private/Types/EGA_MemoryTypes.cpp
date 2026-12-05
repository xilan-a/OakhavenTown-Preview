// Copyright Cooker Project. All Rights Reserved.

#include "Types/EGA_MemoryTypes.h"

#include "Math/UnrealMathUtility.h"
#include "Misc/Crc.h"

bool FEGA_NPCCognitiveProfileRow::IsValidRow() const
{
	return !NPCId.IsNone();
}

void FEGA_NPCSubjectRelationRow::SanitizeInPlace()
{
	FearScore = FMath::Clamp(FearScore, 0.0f, 100.0f);
	RespectScore = FMath::Clamp(RespectScore, 0.0f, 100.0f);
	DisgustScore = FMath::Clamp(DisgustScore, 0.0f, 100.0f);
	ConsecutiveRepeatCount = FMath::Max(0, ConsecutiveRepeatCount);
	if (ImpressionSummary80.Len() > MaxImpressionChars)
	{
		ImpressionSummary80.LeftInline(MaxImpressionChars, EAllowShrinking::No);
	}
}

bool FEGA_NPCSubjectRelationRow::IsIgnoredAt(double CurrentWorldSeconds) const
{
	if (IgnoreUntilWorldSeconds <= 0.0) return false;
	return CurrentWorldSeconds < IgnoreUntilWorldSeconds;
}

bool FEGA_EpisodicMemorySlot::IsEmptySlot() const
{
	return EventId.IsEmpty() && SummaryText.IsEmpty();
}

bool FEGA_EpisodicMemorySlot::IsEffectivelyLocked(float PermanentLockImportanceThreshold) const
{
	return bPermanentLocked || (InitialImportance >= PermanentLockImportanceThreshold);
}

FEGA_EpisodicMemorySlot FEGA_EpisodicMemorySlot::MakeFromPhysicalAtom(
	FName InObserverNPCId,
	const FString& InEventId,
	const FEGA_PhysicalEventAtom& Atom,
	float InInitialImportance,
	const FString& InSummaryText,
	float PermanentLockImportanceThreshold)
{
	FEGA_EpisodicMemorySlot Slot;
	Slot.NPCId = InObserverNPCId;
	Slot.SlotIndex = 0;
	Slot.EventId = InEventId;
	Slot.InitialImportance = FMath::Clamp(InInitialImportance, 0.0f, 100.0f);
	Slot.CurrentRetentionScore = Slot.InitialImportance;
	Slot.bPermanentLocked = (Slot.InitialImportance >= PermanentLockImportanceThreshold);
	Slot.SourceType = Atom.SourceType;
	Slot.SourceCredibilityWeight = FEGA_EpistemicWeights::GetSourceWeight(Atom.SourceType);
	Slot.SourceNPCId = NAME_None;
	Slot.VerbTag = Atom.VerbTag;
	Slot.LocationTag = Atom.LocationTag;
	Slot.CreatedDay = Atom.WorldDayIndex;
	Slot.LastReinforcedDay = Atom.WorldDayIndex;

	// Corpse/scene discovery without witnessing the act itself MUST keep SubjectKey empty unless culprit was directly observed
	if (Atom.SourceType != EEGA_EpistemicSourceType::CorpseOrSceneDiscovered)
	{
		Slot.SubjectKey = Atom.InstigatorId;
		Slot.SubjectAppearanceTags = Atom.InstigatorAppearanceTags;
	}

	Slot.SummaryText = InSummaryText.IsEmpty() ? Atom.FormatAtomCompact() : InSummaryText;
	return Slot;
}

FEGA_EpisodicMemorySlot FEGA_PendingInboxEntry::ToCandidateMemorySlot() const
{
	FEGA_EpisodicMemorySlot Slot;
	Slot.NPCId = ReceiverNPCId;
	Slot.SlotIndex = 0;
	Slot.EventId = EventId;
	Slot.SubjectKey = SubjectKey;
	Slot.SummaryText = RumorSummary;
	Slot.InitialImportance = FMath::Clamp(PerceivedImportance, 0.0f, 100.0f);
	Slot.CurrentRetentionScore = Slot.InitialImportance;
	Slot.bPermanentLocked = false;
	Slot.SourceType = SourceType;
	Slot.SourceCredibilityWeight = FEGA_EpistemicWeights::GetSourceWeight(SourceType);
	Slot.SourceNPCId = SenderNPCId;
	Slot.VerbTag = VerbTag;
	Slot.LocationTag = LocationTag;
	Slot.SubjectAppearanceTags = SubjectAppearanceTags;
	Slot.CreatedDay = ReceivedDay;
	Slot.LastReinforcedDay = ReceivedDay;
	return Slot;
}

uint32 FEGA_SaveGameMemoryBlob::ComputeCrc32() const
{
	if (DatabaseBytes.IsEmpty()) return 0u;
	return FCrc::MemCrc32(DatabaseBytes.GetData(), DatabaseBytes.Num());
}

uint32 FEGA_SaveGameMemoryBlob::SealSnapshot(int32 InSchemaVersion)
{
	SchemaVersion = InSchemaVersion;
	CapturedUtc = FDateTime::UtcNow();
	ChecksumCrc32 = ComputeCrc32();
	return ChecksumCrc32;
}

bool FEGA_SaveGameMemoryBlob::IsValidSnapshot() const
{
	if (SchemaVersion < MinSupportedSchemaVersion || SchemaVersion > CurrentSchemaVersion) return false;
	if (DatabaseBytes.IsEmpty()) return false;
	return ChecksumCrc32 == ComputeCrc32();
}

FString FEGA_MemoryTagSerializer::SerializeTag(const FGameplayTag& Tag)
{
	if (!Tag.IsValid()) return FString();
	return Tag.ToString();
}

FGameplayTag FEGA_MemoryTagSerializer::DeserializeTag(const FString& StoredTagString)
{
	FString Trimmed = StoredTagString;
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty() || Trimmed.Equals(TEXT("None"), ESearchCase::IgnoreCase)) return FGameplayTag();

	FGameplayTag RestoredTag;
	RestoredTag.FromExportString(Trimmed);
	return RestoredTag;
}

FString FEGA_MemoryTagSerializer::SerializeTagContainer(const FGameplayTagContainer& Container)
{
	if (Container.IsEmpty()) return FString();
	return Container.ToString();
}

FGameplayTagContainer FEGA_MemoryTagSerializer::DeserializeTagContainer(const FString& StoredContainerString)
{
	FString Trimmed = StoredContainerString;
	Trimmed.TrimStartAndEndInline();
	if (Trimmed.IsEmpty()) return FGameplayTagContainer();

	FGameplayTagContainer RestoredContainer;
	if (Trimmed.StartsWith(TEXT("(")))
	{
		RestoredContainer.FromExportString(Trimmed);
		return RestoredContainer;
	}

	TArray<FString> Tokens;
	Trimmed.ParseIntoArray(Tokens, TEXT(","), true);
	for (FString& Token : Tokens)
	{
		Token.TrimStartAndEndInline();
		Token.TrimQuotesInline();
		const FGameplayTag ParsedTag = DeserializeTag(Token);
		if (ParsedTag.IsValid())
		{
			RestoredContainer.AddTag(ParsedTag);
		}
	}
	return RestoredContainer;
}
