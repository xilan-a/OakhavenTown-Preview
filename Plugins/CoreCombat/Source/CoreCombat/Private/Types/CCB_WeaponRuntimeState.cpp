// Copyright @Xilan

#include "Types/CCB_WeaponRuntimeState.h"
#include "CoreCombat.h"

bool FCCB_WeaponPublicState::AddOrReplaceAttachment(const FGameplayTag& InSlotTag, const FPrimaryAssetId& InAttachmentId)
{
	for (FCCB_WeaponAttachmentState& Existing : Attachments)
	{
		if (Existing.SlotTag == InSlotTag)
		{
			Existing.AttachmentId = InAttachmentId;
			++Revision;
			return true;
		}
	}

	if (Attachments.Num() >= CCB_MAX_ATTACHMENT_SLOTS)
	{
		UE_LOG(LogCoreCombat, Warning, TEXT("FCCB_WeaponPublicState::AddOrReplaceAttachment: Max attachment slot limit (%d) reached; rejecting slot '%s'."),
			CCB_MAX_ATTACHMENT_SLOTS, *InSlotTag.ToString());
		return false;
	}

	FCCB_WeaponAttachmentState NewAttach;
	NewAttach.SlotTag = InSlotTag;
	NewAttach.AttachmentId = InAttachmentId;
	Attachments.Add(NewAttach);
	++Revision;
	return true;
}

bool FCCB_WeaponPublicState::RemoveAttachment(const FGameplayTag& InSlotTag)
{
	for (int32 Index = 0; Index < Attachments.Num(); ++Index)
	{
		if (Attachments[Index].SlotTag == InSlotTag)
		{
			Attachments.RemoveAt(Index);
			++Revision;
			return true;
		}
	}
	return false;
}

bool FCCB_WeaponPublicState::FindAttachment(const FGameplayTag& InSlotTag, FPrimaryAssetId& OutAttachmentId) const
{
	for (const FCCB_WeaponAttachmentState& Attach : Attachments)
	{
		if (Attach.SlotTag == InSlotTag)
		{
			OutAttachmentId = Attach.AttachmentId;
			return true;
		}
	}
	return false;
}

int32 FCCB_AmmoPool::GetAmmoCount(const FGameplayTag& AmmoTag) const
{
	const int32* Found = AmmoCounts.Find(AmmoTag);
	if (!Found) return 0;
	return *Found;
}

void FCCB_AmmoPool::SetAmmoCount(const FGameplayTag& AmmoTag, int32 NewCount)
{
	AmmoCounts.FindOrAdd(AmmoTag) = FMath::Max(0, NewCount);
}

int32 FCCB_AmmoPool::AddAmmo(const FGameplayTag& AmmoTag, int32 AmountToAdd)
{
	if (AmountToAdd <= 0) return GetAmmoCount(AmmoTag);
	int32& Count = AmmoCounts.FindOrAdd(AmmoTag);
	const int64 Sum = static_cast<int64>(FMath::Max(0, Count)) + static_cast<int64>(AmountToAdd);
	Count = static_cast<int32>(FMath::Clamp<int64>(Sum, 0, MAX_int32));
	return Count;
}

int32 FCCB_AmmoPool::ConsumeAmmo(const FGameplayTag& AmmoTag, int32 AmountToConsume)
{
	if (AmountToConsume <= 0) return 0;
	int32* Found = AmmoCounts.Find(AmmoTag);
	if (!Found || *Found <= 0) return 0;

	const int32 Consumed = FMath::Min(*Found, AmountToConsume);
	*Found -= Consumed;
	return Consumed;
}
