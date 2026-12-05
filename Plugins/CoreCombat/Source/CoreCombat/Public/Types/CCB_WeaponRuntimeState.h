// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "SaveGame/CCB_WeaponStateBlob.h"
#include "CCB_WeaponRuntimeState.generated.h"

constexpr int32 CCB_MAX_ATTACHMENT_SLOTS = 8;

/**
 * Slot-specific attachment representation.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponAttachmentState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon|Attachment",
		meta=(Categories="CCB.Attachment"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon|Attachment")
	FPrimaryAssetId AttachmentId;

	bool operator==(const FCCB_WeaponAttachmentState& Other) const
	{
		return SlotTag == Other.SlotTag && AttachmentId == Other.AttachmentId;
	}
};

/**
 * Public weapon runtime state visible to all network clients (attachments, cosmetic state, jam flags).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponPublicState : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(Categories="CoreCombat.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	FPrimaryAssetId DefinitionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(Categories="CCB.FireMode"))
	FGameplayTag CurrentFireModeTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	TArray<FCCB_WeaponAttachmentState> Attachments;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	bool bJammed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	bool bNeedsCock = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(ClampMin="0.0", ClampMax="1.0"))
	float Durability = 1.0f;

	/** Monotonically increasing revision tracking state modifications. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	int32 Revision = 0;

	/** Opaque external identity forwarded to bridge adapters (e.g. inventory item GUID). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	FGuid OpaqueExternalId;

	bool AddOrReplaceAttachment(const FGameplayTag& InSlotTag, const FPrimaryAssetId& InAttachmentId);
	bool RemoveAttachment(const FGameplayTag& InSlotTag);
	bool FindAttachment(const FGameplayTag& InSlotTag, FPrimaryAssetId& OutAttachmentId) const;
};

/**
 * Private weapon runtime state replicated only to the weapon owner (ammo counts).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponPrivateState : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(Categories="CoreCombat.Slot"))
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	int32 ChamberRounds = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(Categories="CCB.Ammo"))
	FGameplayTag ChamberAmmoTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon")
	int32 MagazineRounds = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Weapon",
		meta=(Categories="CCB.Ammo"))
	FGameplayTag MagazineAmmoTag;
};

/**
 * Combat reserve ammo pool managing spare rounds per ammo tag.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AmmoPool
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ammo", meta=(Categories="CCB.Ammo,CoreCombat.Resource.Ammo"))
	TMap<FGameplayTag, int32> AmmoCounts;

	int32 GetAmmoCount(const FGameplayTag& AmmoTag) const;
	void SetAmmoCount(const FGameplayTag& AmmoTag, int32 NewCount);
	int32 AddAmmo(const FGameplayTag& AmmoTag, int32 AmountToAdd);
	int32 ConsumeAmmo(const FGameplayTag& AmmoTag, int32 AmountToConsume);
};
