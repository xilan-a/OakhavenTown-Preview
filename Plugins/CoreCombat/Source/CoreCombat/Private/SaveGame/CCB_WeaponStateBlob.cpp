// Copyright @Xilan

#include "SaveGame/CCB_WeaponStateBlob.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"

FCCB_WeaponStateBlob FCCB_WeaponStateBlob::ExportFrom(
	const FCCB_WeaponPublicState& PublicState,
	const FCCB_WeaponPrivateState& PrivateState)
{
	FCCB_WeaponStateBlob Blob;
	Blob.SchemaVersion = 1;

	FMemoryWriter Writer(Blob.RawBytes, true);

	uint32 Magic = CCB_WEAPON_BLOB_MAGIC;
	Writer << Magic;

	uint8 Version = Blob.SchemaVersion;
	Writer << Version;

	// Public State
	FGameplayTag SlotTag = PublicState.SlotTag;
	Writer << SlotTag;

	FPrimaryAssetId DefId = PublicState.DefinitionId;
	Writer << DefId;

	FGameplayTag FireMode = PublicState.CurrentFireModeTag;
	Writer << FireMode;

	bool bJammed = PublicState.bJammed;
	Writer << bJammed;

	bool bNeedsCock = PublicState.bNeedsCock;
	Writer << bNeedsCock;

	float Durability = PublicState.Durability;
	Writer << Durability;

	int32 Revision = PublicState.Revision;
	Writer << Revision;

	FGuid ExtId = PublicState.OpaqueExternalId;
	Writer << ExtId;

	int32 NumAttachments = FMath::Min(PublicState.Attachments.Num(), CCB_MAX_ATTACHMENT_SLOTS);
	Writer << NumAttachments;
	for (int32 i = 0; i < NumAttachments; ++i)
	{
		FGameplayTag AttSlot = PublicState.Attachments[i].SlotTag;
		FPrimaryAssetId AttId = PublicState.Attachments[i].AttachmentId;
		Writer << AttSlot;
		Writer << AttId;
	}

	// Private State
	int32 ChamberRounds = PrivateState.ChamberRounds;
	Writer << ChamberRounds;

	FGameplayTag ChamberAmmo = PrivateState.ChamberAmmoTag;
	Writer << ChamberAmmo;

	int32 MagRounds = PrivateState.MagazineRounds;
	Writer << MagRounds;

	FGameplayTag MagAmmo = PrivateState.MagazineAmmoTag;
	Writer << MagAmmo;

	return Blob;
}

bool FCCB_WeaponStateBlob::ImportTo(
	const FCCB_WeaponStateBlob& Blob,
	FCCB_WeaponPublicState& OutPublicState,
	FCCB_WeaponPrivateState& OutPrivateState,
	FString& OutErrorReport)
{
	OutErrorReport.Reset();
	if (Blob.SchemaVersion == 0 || Blob.SchemaVersion > 1)
	{
		OutErrorReport = FString::Printf(TEXT("Unsupported outer blob schema version: %d"), Blob.SchemaVersion);
		return false;
	}

	if (Blob.RawBytes.Num() < 8)
	{
		OutErrorReport = TEXT("Blob byte payload too small.");
		return false;
	}

	FMemoryReader Reader(Blob.RawBytes, true);

	uint32 Magic = 0;
	Reader << Magic;
	if (Reader.IsError() || Reader.IsCriticalError() || Magic != CCB_WEAPON_BLOB_MAGIC)
	{
		OutErrorReport = FString::Printf(TEXT("Invalid blob magic: 0x%X"), Magic);
		return false;
	}

	uint8 Version = 0;
	Reader << Version;
	if (Reader.IsError() || Reader.IsCriticalError() || Version == 0 || Version > 1 || Version != Blob.SchemaVersion)
	{
		OutErrorReport = FString::Printf(TEXT("Unsupported schema version: %d"), Version);
		return false;
	}

	FCCB_WeaponPublicState TempPublic;
	FCCB_WeaponPrivateState TempPrivate;

	Reader << TempPublic.SlotTag;
	Reader << TempPublic.DefinitionId;
	Reader << TempPublic.CurrentFireModeTag;
	Reader << TempPublic.bJammed;
	Reader << TempPublic.bNeedsCock;
	Reader << TempPublic.Durability;
	Reader << TempPublic.Revision;
	Reader << TempPublic.OpaqueExternalId;
	if (Reader.IsError() || Reader.IsCriticalError())
	{
		OutErrorReport = TEXT("Corrupted or truncated public weapon state payload.");
		return false;
	}

	int32 NumAttachments = 0;
	Reader << NumAttachments;
	if (Reader.IsError() || Reader.IsCriticalError() || NumAttachments < 0 || NumAttachments > CCB_MAX_ATTACHMENT_SLOTS)
	{
		OutErrorReport = FString::Printf(TEXT("Invalid attachment count in blob: %d (max %d)"), NumAttachments, CCB_MAX_ATTACHMENT_SLOTS);
		return false;
	}

	TempPublic.Attachments.Reset(NumAttachments);
	for (int32 i = 0; i < NumAttachments; ++i)
	{
		FCCB_WeaponAttachmentState Att;
		Reader << Att.SlotTag;
		Reader << Att.AttachmentId;
		if (Reader.IsError() || Reader.IsCriticalError())
		{
			OutErrorReport = FString::Printf(TEXT("Truncated attachment entry at index %d."), i);
			return false;
		}
		TempPublic.Attachments.Add(MoveTemp(Att));
	}

	TempPrivate.SlotTag = TempPublic.SlotTag;
	Reader << TempPrivate.ChamberRounds;
	Reader << TempPrivate.ChamberAmmoTag;
	Reader << TempPrivate.MagazineRounds;
	Reader << TempPrivate.MagazineAmmoTag;
	if (Reader.IsError() || Reader.IsCriticalError())
	{
		OutErrorReport = TEXT("Corrupted or truncated private weapon state payload.");
		return false;
	}

	// 数值合法性净化：拦截 NaN/Inf 耐久度与负弹药
	TempPublic.Durability = FMath::IsFinite(TempPublic.Durability) ? FMath::Clamp(TempPublic.Durability, 0.0f, 1.0f) : 1.0f;
	TempPublic.Revision = FMath::Max(0, TempPublic.Revision);
	TempPrivate.ChamberRounds = FMath::Max(0, TempPrivate.ChamberRounds);
	TempPrivate.MagazineRounds = FMath::Max(0, TempPrivate.MagazineRounds);

	OutPublicState = MoveTemp(TempPublic);
	OutPrivateState = MoveTemp(TempPrivate);
	return true;
}
