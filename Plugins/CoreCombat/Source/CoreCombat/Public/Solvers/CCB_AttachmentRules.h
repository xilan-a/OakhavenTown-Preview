// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_StatTypes.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_AmmoTypeDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "CCB_AttachmentRules.generated.h"

/**
 * Result of checking attachment compatibility against a weapon archetype and equipped attachments.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AttachmentCompatibilityResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Attachment")
	bool bCompatible = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Attachment")
	FString FailureReason;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Attachment",
		meta=(Categories="CoreCombat.Failure,CCB.Failure"))
	FGameplayTag FailureTag;

	static FCCB_AttachmentCompatibilityResult Success()
	{
		FCCB_AttachmentCompatibilityResult Res;
		Res.bCompatible = true;
		return Res;
	}

	static FCCB_AttachmentCompatibilityResult Failure(const FString& InReason, const FGameplayTag& InTag)
	{
		FCCB_AttachmentCompatibilityResult Res;
		Res.bCompatible = false;
		Res.FailureReason = InReason;
		Res.FailureTag = InTag;
		return Res;
	}
};

/**
 * Pure C++ attachment compatibility rules and modifier aggregation.
 * Independent of UWorld or component lifecycles for headless unit testing.
 */
class CORECOMBAT_API FCCB_AttachmentRules
{
public:
	/**
	 * Checks if an attachment can be equipped in TargetSlotTag on the given Archetype with current attachments.
	 */
	static FCCB_AttachmentCompatibilityResult CheckCompatibility(
		const UCCB_WeaponArchetype* Archetype,
		const UCCB_AttachmentDefinition* Attachment,
		const TArray<const UCCB_AttachmentDefinition*>& CurrentAttachments,
		const FGameplayTag& TargetSlotTag);

	/**
	 * Aggregates all stat modifiers from an array of equipped attachments.
	 */
	static void CollectStatModifiers(
		const TArray<const UCCB_AttachmentDefinition*>& Attachments,
		TArray<FCCB_StatModifier>& OutModifiers);

	/**
	 * Gathers all active payload tags from an ammo type.
	 */
	static void CollectAmmoPayload(
		const UCCB_AmmoTypeDefinition* AmmoDef,
		FGameplayTagContainer& OutPayloadTags);

	/**
	 * Applies per-shot ammo overlay stats to a base damage and penetration value.
	 */
	static void ApplyAmmoOverlay(
		const UCCB_AmmoTypeDefinition* AmmoDef,
		float BaseDamage,
		float BasePenetration,
		float& OutDamage,
		float& OutPenetration);
};
