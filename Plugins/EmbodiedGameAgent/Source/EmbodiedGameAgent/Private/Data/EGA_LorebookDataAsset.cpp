// Copyright Cooker Project. All Rights Reserved.

#include "Data/EGA_LorebookDataAsset.h"

FPrimaryAssetId UEGA_LorebookDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("EGA_Lorebook"), GetFName());
}

TArray<FEGA_LorebookEntry> UEGA_LorebookDataAsset::QueryAuthorizedEntries(
	const FString& DialogueText,
	const FGameplayTag& CurrentLocationTag,
	const FGameplayTagContainer& NPCKnowledgeTags,
	int32 MaxEntries) const
{
	TArray<FEGA_LorebookEntry> AuthorizedMatches;
	if (MaxEntries <= 0) return AuthorizedMatches;

	for (const FEGA_LorebookEntry& Entry : Entries)
	{
		if (Entry.ContentSnippet.IsEmpty()) continue;

		// 1. Strict anti-spoiler permission gate: NPC must possess every RequiredKnowledgeTag
		if (!NPCKnowledgeTags.HasAll(Entry.RequiredKnowledgeTags)) continue;

		// 2. Geographic region scope gate (when RegionTags is non-empty)
		if (!Entry.RegionTags.IsEmpty())
		{
			if (!CurrentLocationTag.IsValid() || !CurrentLocationTag.MatchesAny(Entry.RegionTags)) continue;
		}

		// 3. Activation check: Blue-Light (always active within scope) OR Green-Light (keyword hit)
		bool bActivated = Entry.bAlwaysActiveBlueLight;
		if (!bActivated)
		{
			for (const FString& Keyword : Entry.GreenLightKeywords)
			{
				if (!Keyword.IsEmpty() && DialogueText.Contains(Keyword, ESearchCase::IgnoreCase))
				{
					bActivated = true;
					break;
				}
			}
		}

		if (bActivated)
		{
			AuthorizedMatches.Add(Entry);
		}
	}

	AuthorizedMatches.StableSort([](const FEGA_LorebookEntry& A, const FEGA_LorebookEntry& B)
	{
		return A.TokenPriority > B.TokenPriority;
	});

	if (AuthorizedMatches.Num() > MaxEntries)
	{
		AuthorizedMatches.SetNum(MaxEntries);
	}

	return AuthorizedMatches;
}
