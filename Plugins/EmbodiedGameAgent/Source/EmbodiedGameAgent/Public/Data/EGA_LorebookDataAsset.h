// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "EGA_LorebookDataAsset.generated.h"

/**
 * Single deterministic SillyTavern-style Lorebook entry with anti-spoiler permission mask (Master TDD v3.0 §4.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_LorebookEntry
{
	GENERATED_BODY()

	/** Unique entry identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook")
	FName EntryId = NAME_None;

	/** Green-light activation keywords matched case-insensitively against recent dialogue text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook")
	TArray<FString> GreenLightKeywords;

	/** Blue-light constant flag: when true, activates without requiring keyword hits (scoped by RegionTags if non-empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook")
	bool bAlwaysActiveBlueLight = false;

	/** Geographic region scope (empty = global; non-empty = requires CurrentLocationTag match under EGA.Location). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook", meta = (Categories = "EGA.Location"))
	FGameplayTagContainer RegionTags;

	/** Anti-spoiler epistemic permission mask: NPC MUST possess ALL required tags (`NPCKnowledgeTags.HasAll(...)`) to see this entry! */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer RequiredKnowledgeTags;

	/** Concise lore/worldbuilding snippet injected into Harness slot #4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook", meta = (MultiLine = "true"))
	FString ContentSnippet;

	/** Higher-priority entries survive truncation when more than MaxEntries match. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Lorebook")
	int32 TokenPriority = 0;
};

/**
 * Zero-Vector-DB deterministic permission-masked Lorebook DataAsset (Master TDD v3.0 §0 Rule 3 & §4.2).
 */
UCLASS(BlueprintType, meta = (DisplayName = "EGA Lorebook Data Asset"))
class EMBODIEDGAMEAGENT_API UEGA_LorebookDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Authoritative list of regional blue-light and keyword green-light lore entries. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "EGA|Lorebook")
	TArray<FEGA_LorebookEntry> Entries;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	/**
	 * Deterministic O(N) retrieval enforcing 100% anti-spoiler knowledge masking (`NPCKnowledgeTags.HasAll(Entry.RequiredKnowledgeTags)`),
	 * regional scope matching, blue-light/green-light keyword activation, and descending TokenPriority top-K selection.
	 */
	TArray<FEGA_LorebookEntry> QueryAuthorizedEntries(
		const FString& DialogueText,
		const FGameplayTag& CurrentLocationTag,
		const FGameplayTagContainer& NPCKnowledgeTags,
		int32 MaxEntries = 4) const;
};
