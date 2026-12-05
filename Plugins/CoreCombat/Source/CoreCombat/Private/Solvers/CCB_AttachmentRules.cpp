// Copyright @Xilan

#include "Solvers/CCB_AttachmentRules.h"
#include "Types/CCB_Tags.h"

FCCB_AttachmentCompatibilityResult FCCB_AttachmentRules::CheckCompatibility(
	const UCCB_WeaponArchetype* Archetype,
	const UCCB_AttachmentDefinition* Attachment,
	const TArray<const UCCB_AttachmentDefinition*>& CurrentAttachments,
	const FGameplayTag& TargetSlotTag)
{
	if (!Attachment) return FCCB_AttachmentCompatibilityResult::Failure(TEXT("Attachment definition is null"), CCB_Tags::Failure_InvalidRequest);
	if (!TargetSlotTag.IsValid()) return FCCB_AttachmentCompatibilityResult::Failure(TEXT("Target slot tag is invalid"), CCB_Tags::Failure_InvalidRequest);

	// 1. Verify Slot Tag match
	if (!Attachment->SlotTag.MatchesTagExact(TargetSlotTag))
	{
		return FCCB_AttachmentCompatibilityResult::Failure(
			FString::Printf(TEXT("Attachment slot '%s' does not match target slot '%s'"),
				*Attachment->SlotTag.ToString(), *TargetSlotTag.ToString()),
			CCB_Tags::Failure_SlotUnsupported);
	}

	// 2. Verify Archetype slot support
	if (Archetype)
	{
		bool bSlotSupported = false;
		for (const FGameplayTag& SupportedSlot : Archetype->SupportedAttachmentSlots)
		{
			if (SupportedSlot.MatchesTagExact(TargetSlotTag))
			{
				bSlotSupported = true;
				break;
			}
		}

		if (!bSlotSupported)
		{
			return FCCB_AttachmentCompatibilityResult::Failure(
				FString::Printf(TEXT("Archetype '%s' does not support slot '%s'"),
					*Archetype->ArchetypeName.ToString(), *TargetSlotTag.ToString()),
				CCB_Tags::Failure_SlotUnsupported);
		}

		// 3. Verify Archetype category restriction
		if (!Attachment->SupportedArchetypeTags.IsEmpty() &&
			Archetype->WeaponCategoryTag.IsValid() &&
			!Attachment->SupportedArchetypeTags.HasTag(Archetype->WeaponCategoryTag))
		{
			return FCCB_AttachmentCompatibilityResult::Failure(
				FString::Printf(TEXT("Attachment does not support weapon archetype category '%s'"),
					*Archetype->WeaponCategoryTag.ToString()),
				CCB_Tags::Failure_AttachmentIncompatible);
		}
	}

	// Collect currently equipped tags (excluding any item in the same slot being replaced)
	FGameplayTagContainer EquippedAttachmentTags;
	FGameplayTagContainer EquippedGroupTags;

	for (const UCCB_AttachmentDefinition* ExistingAttach : CurrentAttachments)
	{
		if (!ExistingAttach) continue;
		if (ExistingAttach->SlotTag.MatchesTagExact(TargetSlotTag)) continue;

		if (ExistingAttach->AttachmentTag.IsValid())
		{
			EquippedAttachmentTags.AddTag(ExistingAttach->AttachmentTag);
		}
		EquippedGroupTags.AppendTags(ExistingAttach->IncompatibleGroupTags);
	}

	// 4. Verify mutual exclusions (Attachment IncompatibleAttachmentTags vs equipped AttachmentTags)
	if (!Attachment->IncompatibleAttachmentTags.IsEmpty() && EquippedAttachmentTags.HasAny(Attachment->IncompatibleAttachmentTags))
	{
		return FCCB_AttachmentCompatibilityResult::Failure(
			TEXT("Attachment is mutually exclusive with an already equipped attachment"),
			CCB_Tags::Failure_AttachmentIncompatible);
	}

	// 5. Verify reverse mutual exclusions
	for (const UCCB_AttachmentDefinition* ExistingAttach : CurrentAttachments)
	{
		if (!ExistingAttach || ExistingAttach->SlotTag.MatchesTagExact(TargetSlotTag)) continue;
		if (Attachment->AttachmentTag.IsValid() && ExistingAttach->IncompatibleAttachmentTags.HasTag(Attachment->AttachmentTag))
		{
			return FCCB_AttachmentCompatibilityResult::Failure(
				FString::Printf(TEXT("Equipped attachment '%s' is incompatible with this attachment"), *ExistingAttach->GetName()),
				CCB_Tags::Failure_AttachmentIncompatible);
		}
	}

	// 6. Verify group conflicts
	if (!Attachment->IncompatibleGroupTags.IsEmpty() && EquippedGroupTags.HasAny(Attachment->IncompatibleGroupTags))
	{
		return FCCB_AttachmentCompatibilityResult::Failure(
			TEXT("Attachment conflicts with an existing attachment modification group"),
			CCB_Tags::Failure_AttachmentIncompatible);
	}

	// 7. Verify dependencies / prerequisites
	if (!Attachment->RequiredAttachmentTags.IsEmpty() && !EquippedAttachmentTags.HasAll(Attachment->RequiredAttachmentTags))
	{
		return FCCB_AttachmentCompatibilityResult::Failure(
			TEXT("Attachment requires missing prerequisite attachments to be equipped"),
			CCB_Tags::Failure_AttachmentIncompatible);
	}

	return FCCB_AttachmentCompatibilityResult::Success();
}

void FCCB_AttachmentRules::CollectStatModifiers(
	const TArray<const UCCB_AttachmentDefinition*>& Attachments,
	TArray<FCCB_StatModifier>& OutModifiers)
{
	for (const UCCB_AttachmentDefinition* Attach : Attachments)
	{
		if (!Attach) continue;
		OutModifiers.Append(Attach->StatModifiers);
	}
}

void FCCB_AttachmentRules::CollectAmmoPayload(
	const UCCB_AmmoTypeDefinition* AmmoDef,
	FGameplayTagContainer& OutPayloadTags)
{
	if (!AmmoDef) return;
	OutPayloadTags.AppendTags(AmmoDef->PayloadTags);
}

void FCCB_AttachmentRules::ApplyAmmoOverlay(
	const UCCB_AmmoTypeDefinition* AmmoDef,
	float BaseDamage,
	float BasePenetration,
	float& OutDamage,
	float& OutPenetration)
{
	if (!AmmoDef)
	{
		OutDamage = BaseDamage;
		OutPenetration = BasePenetration;
		return;
	}

	OutDamage = BaseDamage * AmmoDef->OverlayStats.DamageMultiplier;
	OutPenetration = BasePenetration * AmmoDef->OverlayStats.PenetrationMultiplier;
}
