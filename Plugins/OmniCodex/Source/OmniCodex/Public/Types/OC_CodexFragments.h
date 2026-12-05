// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "OC_CodexFragments.generated.h"

class UAnimSequenceBase;
class UOC_CodexEntryData;
class UStreamableRenderAsset;

namespace OmniCodexTags
{
	OMNICODEX_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Codex_Root);
}

/**
 * Base polymorphic data fragment for extensible Codex Entry properties.
 */
USTRUCT(BlueprintType)
struct OMNICODEX_API FOC_CodexEntryFragment
{
	GENERATED_BODY()
};

/**
 * 3D visual preview fragment specifying meshes, idle animations, and inspection framing.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "3D Model Preview Fragment"))
struct OMNICODEX_API FOC_CodexFragment_3DPreview : public FOC_CodexEntryFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preview", meta = (AssetBundles = "Preview3D"))
	TSoftObjectPtr<UStreamableRenderAsset> PreviewMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preview", meta = (AssetBundles = "Preview3D"))
	TSoftObjectPtr<UAnimSequenceBase> IdleAnimation;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preview")
	FTransform RelativeTransformOffset = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preview", meta = (ClampMin = "0.1"))
	float DefaultCameraDistanceMultiplier = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Preview")
	FRotator InitialRotation = FRotator::ZeroRotator;
};

/**
 * Lore narrative fragment for detailed background story and mastery unlock progression.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Lore Fragment"))
struct OMNICODEX_API FOC_CodexFragment_Lore : public FOC_CodexEntryFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lore", meta = (MultiLine = true))
	FText ExtendedLoreText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lore", meta = (ClampMin = "1"))
	int32 UnlockMasteryStage = 1;
};

/**
 * Cached array wrapper for loaded UOC_CodexEntryData pointers per category.
 */
USTRUCT()
struct OMNICODEX_API FOC_CodexEntryArray
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<UOC_CodexEntryData>> Entries;
};

/**
 * Lightweight soft-path index array per category populated from AssetRegistry metadata.
 */
USTRUCT()
struct OMNICODEX_API FOC_CodexEntryAssetPathArray
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FSoftObjectPath> EntryPaths;
};
