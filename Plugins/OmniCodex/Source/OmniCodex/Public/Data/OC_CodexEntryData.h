// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/OC_CodexFragments.h"
#include "OC_CodexEntryData.generated.h"

class UTexture2D;

/**
 * Static metadata for a single Codex Entry.
 */
UCLASS(BlueprintType)
class OMNICODEX_API UOC_CodexEntryData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UOC_CodexEntryData();

	static const FPrimaryAssetType PrimaryAssetType;
	static const FName EntryTagAssetRegistryTag;
	static const FName CategoryTagAssetRegistryTag;
	static const FName RelatedItemTagAssetRegistryTag;
	static const FName UnlockOnFirstAcquisitionAssetRegistryTag;

	/** The GameplayTag that uniquely identifies this unlockable codex entry */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex", meta = (Categories = "Codex"))
	FGameplayTag EntryTag;

	/** Category classification for filtering */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex", meta = (Categories = "Codex"))
	FGameplayTag CategoryTag;

	/** Optional Item identity that owns this codex entry. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex|Item", meta = (Categories = "GameItems"))
	FGameplayTag RelatedItemTag;

	/** Unlock this entry when the related Item is acquired for the first time. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex|Item")
	bool bUnlockOnFirstAcquisition = true;

	/** Display name shown in UI */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex")
	FText DisplayName;

	/** Detailed descriptive text */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex", meta = (MultiLine = true))
	FText DescriptionText;

#if WITH_EDITORONLY_DATA
	/** Icon shown in UI lists (Legacy) */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "Codex", meta = (DeprecatedProperty, DeprecationMessage = "Use IconThumbnail. The hard icon reference is retained only for legacy assets."))
	TObjectPtr<UTexture2D> IconTexture;
#endif

	/** Soft UI icon authority. Loaded through the UI Asset Bundle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex", meta = (AssetBundles = "UI"))
	TSoftObjectPtr<UTexture2D> IconThumbnail;

	/** Extensible polymorphic data fragments (e.g. 3D preview meshes, extended lore) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Codex|Extensions", meta = (ExcludeBaseStruct))
	TArray<TInstancedStruct<FOC_CodexEntryFragment>> Fragments;

	/** Helper template method to query specific fragment type */
	template <typename TFragment>
	const TFragment* FindFragment() const
	{
		for (const TInstancedStruct<FOC_CodexEntryFragment>& Frag : Fragments)
		{
			if (const TFragment* TypedFrag = Frag.GetPtr<TFragment>()) return TypedFrag;
		}
		return nullptr;
	}

	/** Helper template method to query a mutable fragment of a specific type */
	template <typename TFragment>
	TFragment* FindMutableFragment()
	{
		for (TInstancedStruct<FOC_CodexEntryFragment>& Frag : Fragments)
		{
			if (TFragment* TypedFrag = Frag.GetMutablePtr<TFragment>()) return TypedFrag;
		}
		return nullptr;
	}

	/** Primary Asset Id override to support AssetManager registry search */
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
	virtual void PostLoad() override;
};
