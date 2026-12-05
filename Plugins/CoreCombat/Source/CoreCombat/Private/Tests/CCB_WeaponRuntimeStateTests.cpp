// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_WeaponRuntimeState.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponRuntimeStateAttachmentTest,
	"CoreCombat.WeaponState.AttachmentRevisions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponRuntimeStateAttachmentTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_WeaponPublicState State;
	TestEqual(TEXT("Initial revision should be 0"), State.Revision, 0);

	const FGameplayTag OpticSlot = CCB_Tags::Attachment_Slot_Optic.GetTag();
	const FGameplayTag BarrelSlot = CCB_Tags::Attachment_Slot_Barrel.GetTag();
	TestTrue(TEXT("OpticSlot native tag is valid"), OpticSlot.IsValid());
	TestTrue(TEXT("BarrelSlot native tag is valid"), BarrelSlot.IsValid());

	const FPrimaryAssetId RedDotId(TEXT("WeaponAttachment"), TEXT("DA_Optic_RedDot"));
	const FPrimaryAssetId Scope4xId(TEXT("WeaponAttachment"), TEXT("DA_Optic_Scope4x"));

	// Add new attachment
	TestTrue(TEXT("Add optic attachment succeeds"), State.AddOrReplaceAttachment(OpticSlot, RedDotId));
	TestEqual(TEXT("Revision increments after add"), State.Revision, 1);
	TestEqual(TEXT("Attachments count is 1"), State.Attachments.Num(), 1);

	FPrimaryAssetId FoundId;
	TestTrue(TEXT("Found optic attachment"), State.FindAttachment(OpticSlot, FoundId));
	TestEqual(TEXT("Attachment ID matches RedDot"), FoundId, RedDotId);

	// Replace existing attachment
	TestTrue(TEXT("Replace optic attachment succeeds"), State.AddOrReplaceAttachment(OpticSlot, Scope4xId));
	TestEqual(TEXT("Revision increments after replace"), State.Revision, 2);
	TestEqual(TEXT("Attachments count remains 1"), State.Attachments.Num(), 1);
	TestTrue(TEXT("Found replaced optic"), State.FindAttachment(OpticSlot, FoundId));
	TestEqual(TEXT("Attachment ID matches Scope4x"), FoundId, Scope4xId);

	// Remove attachment
	TestTrue(TEXT("Removal succeeds"), State.RemoveAttachment(OpticSlot));
	TestEqual(TEXT("Revision increments after removal"), State.Revision, 3);
	TestEqual(TEXT("Attachments count is 0"), State.Attachments.Num(), 0);
	TestFalse(TEXT("Cannot find removed attachment"), State.FindAttachment(OpticSlot, FoundId));

	// Remove non-existent attachment
	TestFalse(TEXT("Cannot remove non-existent attachment"), State.RemoveAttachment(BarrelSlot));
	TestEqual(TEXT("Revision does not increment on failed remove"), State.Revision, 3);

	// Enforce CCB_MAX_ATTACHMENT_SLOTS hard cap (DATA-19)
	const FGameplayTag CapSlots[CCB_MAX_ATTACHMENT_SLOTS] = {
		CCB_Tags::Attachment_Slot_Muzzle.GetTag(),
		CCB_Tags::Attachment_Slot_Optic.GetTag(),
		CCB_Tags::Attachment_Slot_Underbarrel.GetTag(),
		CCB_Tags::Attachment_Slot_Magazine.GetTag(),
		CCB_Tags::Attachment_Slot_Stock.GetTag(),
		CCB_Tags::Attachment_Slot_Barrel.GetTag(),
		CCB_Tags::Slot_Primary.GetTag(),
		CCB_Tags::Slot_Secondary.GetTag()
	};
	for (int32 i = 0; i < CCB_MAX_ATTACHMENT_SLOTS; ++i)
	{
		TestTrue(TEXT("Cap slot tag valid"), CapSlots[i].IsValid());
		TestTrue(TEXT("Attachment within max slot cap succeeds"), State.AddOrReplaceAttachment(CapSlots[i], RedDotId));
	}
	TestEqual(TEXT("Attachments filled to max cap"), State.Attachments.Num(), CCB_MAX_ATTACHMENT_SLOTS);
	const int32 RevAtCap = State.Revision;
	TestFalse(TEXT("Exceeding CCB_MAX_ATTACHMENT_SLOTS is rejected"),
		State.AddOrReplaceAttachment(CCB_Tags::Slot_Melee.GetTag(), Scope4xId));
	TestEqual(TEXT("Attachment count stays capped"), State.Attachments.Num(), CCB_MAX_ATTACHMENT_SLOTS);
	TestEqual(TEXT("Revision unchanged when cap rejects new slot"), State.Revision, RevAtCap);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponRuntimeStateAmmoPoolTest,
	"CoreCombat.WeaponState.AmmoPoolManagement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponRuntimeStateAmmoPoolTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_AmmoPool Pool;
	const FGameplayTag RifleAmmoTag = CCB_Tags::Ammo_Standard.GetTag();
	const FGameplayTag PistolAmmoTag = CCB_Tags::Ammo_ArmorPiercing.GetTag();
	TestTrue(TEXT("RifleAmmoTag native tag is valid"), RifleAmmoTag.IsValid());
	TestTrue(TEXT("PistolAmmoTag native tag is valid"), PistolAmmoTag.IsValid());

	TestEqual(TEXT("Initial rifle ammo count is 0"), Pool.GetAmmoCount(RifleAmmoTag), 0);

	// Add ammo
	TestEqual(TEXT("Add 60 rifle rounds returns 60"), Pool.AddAmmo(RifleAmmoTag, 60), 60);
	TestEqual(TEXT("GetAmmoCount is 60"), Pool.GetAmmoCount(RifleAmmoTag), 60);
	TestEqual(TEXT("Negative AddAmmo is a no-op returning current count 60"), Pool.AddAmmo(RifleAmmoTag, -10), 60);
	TestEqual(TEXT("Ammo unaffected by negative AddAmmo"), Pool.GetAmmoCount(RifleAmmoTag), 60);

	// Consume ammo partially
	TestEqual(TEXT("Consume 25 rifle rounds returns 25"), Pool.ConsumeAmmo(RifleAmmoTag, 25), 25);
	TestEqual(TEXT("Remaining rifle rounds is 35"), Pool.GetAmmoCount(RifleAmmoTag), 35);
	TestEqual(TEXT("Negative ConsumeAmmo returns 0"), Pool.ConsumeAmmo(RifleAmmoTag, -5), 0);
	TestEqual(TEXT("Ammo unaffected by negative ConsumeAmmo"), Pool.GetAmmoCount(RifleAmmoTag), 35);

	// Consume more ammo than available
	TestEqual(TEXT("Over-consume consumes remaining 35 rounds"), Pool.ConsumeAmmo(RifleAmmoTag, 100), 35);
	TestEqual(TEXT("Remaining rifle rounds is 0"), Pool.GetAmmoCount(RifleAmmoTag), 0);

	// Set ammo and negative clamp check
	Pool.SetAmmoCount(PistolAmmoTag, 50);
	TestEqual(TEXT("Pistol rounds set to 50"), Pool.GetAmmoCount(PistolAmmoTag), 50);
	Pool.SetAmmoCount(PistolAmmoTag, -10);
	TestEqual(TEXT("Negative ammo count clamped to 0"), Pool.GetAmmoCount(PistolAmmoTag), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponRuntimeStateBlobRoundTripTest,
	"CoreCombat.WeaponState.BlobRoundTripSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponRuntimeStateBlobRoundTripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_WeaponPublicState SourcePublic;
	SourcePublic.SlotTag = CCB_Tags::Slot_Primary.GetTag();
	SourcePublic.DefinitionId = FPrimaryAssetId(TEXT("WeaponDefinition"), TEXT("DA_W_Rifle_M4A1"));
	SourcePublic.CurrentFireModeTag = CCB_Tags::FireMode_Auto.GetTag();
	SourcePublic.bJammed = true;
	SourcePublic.bNeedsCock = false;
	SourcePublic.Durability = 0.85f;
	SourcePublic.Revision = 42;
	SourcePublic.OpaqueExternalId = FGuid::NewGuid();

	const FGameplayTag OpticSlot = CCB_Tags::Attachment_Slot_Optic.GetTag();
	const FPrimaryAssetId RedDotId(TEXT("WeaponAttachment"), TEXT("DA_Optic_RedDot"));
	TestTrue(TEXT("SlotTag native tag valid"), SourcePublic.SlotTag.IsValid());
	TestTrue(TEXT("FireModeTag native tag valid"), SourcePublic.CurrentFireModeTag.IsValid());
	TestTrue(TEXT("OpticSlot native tag valid"), OpticSlot.IsValid());
	TestTrue(TEXT("Add optic attachment succeeds"), SourcePublic.AddOrReplaceAttachment(OpticSlot, RedDotId));

	FCCB_WeaponPrivateState SourcePrivate;
	SourcePrivate.SlotTag = SourcePublic.SlotTag;
	SourcePrivate.ChamberRounds = 1;
	SourcePrivate.ChamberAmmoTag = CCB_Tags::Ammo_Standard.GetTag();
	SourcePrivate.MagazineRounds = 30;
	SourcePrivate.MagazineAmmoTag = CCB_Tags::Ammo_ArmorPiercing.GetTag();
	TestTrue(TEXT("ChamberAmmoTag native tag valid"), SourcePrivate.ChamberAmmoTag.IsValid());
	TestTrue(TEXT("MagazineAmmoTag native tag valid"), SourcePrivate.MagazineAmmoTag.IsValid());

	// Export to Blob
	const FCCB_WeaponStateBlob Blob = FCCB_WeaponStateBlob::ExportFrom(SourcePublic, SourcePrivate);
	TestTrue(TEXT("Blob bytes should be generated"), Blob.RawBytes.Num() > 0);
	TestEqual(TEXT("Schema version is 1"), Blob.SchemaVersion, (uint8)1);

	// Import to Target
	FCCB_WeaponPublicState RestoredPublic;
	FCCB_WeaponPrivateState RestoredPrivate;
	FString ErrorReport;

	const bool bImportSuccess = FCCB_WeaponStateBlob::ImportTo(Blob, RestoredPublic, RestoredPrivate, ErrorReport);
	TestTrue(TEXT("Import should succeed"), bImportSuccess);
	TestTrue(TEXT("Error report should be empty"), ErrorReport.IsEmpty());

	// Verify Public State Equality (and non-empty tag validity)
	TestTrue(TEXT("Restored SlotTag is valid"), RestoredPublic.SlotTag.IsValid());
	TestEqual(TEXT("SlotTag matches"), RestoredPublic.SlotTag, SourcePublic.SlotTag);
	TestEqual(TEXT("DefinitionId matches"), RestoredPublic.DefinitionId, SourcePublic.DefinitionId);
	TestTrue(TEXT("Restored FireModeTag is valid"), RestoredPublic.CurrentFireModeTag.IsValid());
	TestEqual(TEXT("FireMode matches"), RestoredPublic.CurrentFireModeTag, SourcePublic.CurrentFireModeTag);
	TestEqual(TEXT("bJammed matches"), RestoredPublic.bJammed, SourcePublic.bJammed);
	TestEqual(TEXT("bNeedsCock matches"), RestoredPublic.bNeedsCock, SourcePublic.bNeedsCock);
	TestNearlyEqual(TEXT("Durability matches"), RestoredPublic.Durability, SourcePublic.Durability, 1e-4f);
	TestEqual(TEXT("Revision matches"), RestoredPublic.Revision, SourcePublic.Revision);
	TestEqual(TEXT("OpaqueExternalId matches"), RestoredPublic.OpaqueExternalId, SourcePublic.OpaqueExternalId);
	TestEqual(TEXT("Attachments count matches"), RestoredPublic.Attachments.Num(), SourcePublic.Attachments.Num());
	if (RestoredPublic.Attachments.Num() > 0)
	{
		TestTrue(TEXT("Restored attachment slot tag is valid"), RestoredPublic.Attachments[0].SlotTag.IsValid());
		TestEqual(TEXT("Attachment slot matches"), RestoredPublic.Attachments[0].SlotTag, OpticSlot);
		TestEqual(TEXT("Attachment ID matches"), RestoredPublic.Attachments[0].AttachmentId, RedDotId);
	}

	// Verify Private State Equality
	TestEqual(TEXT("Chamber rounds match"), RestoredPrivate.ChamberRounds, SourcePrivate.ChamberRounds);
	TestTrue(TEXT("Restored chamber ammo tag is valid"), RestoredPrivate.ChamberAmmoTag.IsValid());
	TestEqual(TEXT("Chamber ammo tag matches"), RestoredPrivate.ChamberAmmoTag, SourcePrivate.ChamberAmmoTag);
	TestEqual(TEXT("Magazine rounds match"), RestoredPrivate.MagazineRounds, SourcePrivate.MagazineRounds);
	TestTrue(TEXT("Restored magazine ammo tag is valid"), RestoredPrivate.MagazineAmmoTag.IsValid());
	TestEqual(TEXT("Magazine ammo tag matches"), RestoredPrivate.MagazineAmmoTag, SourcePrivate.MagazineAmmoTag);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponRuntimeStateBlobMalformedHandlingTest,
	"CoreCombat.WeaponState.BlobMalformedHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponRuntimeStateBlobMalformedHandlingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_WeaponPublicState TargetPublic;
	FCCB_WeaponPrivateState TargetPrivate;
	FString ErrorReport;

	// Case 1: Truncated blob (< 8 bytes)
	FCCB_WeaponStateBlob ShortBlob;
	ShortBlob.RawBytes.Add(0x01);
	ShortBlob.RawBytes.Add(0x02);
	TestFalse(TEXT("Short blob should fail to import"),
		FCCB_WeaponStateBlob::ImportTo(ShortBlob, TargetPublic, TargetPrivate, ErrorReport));
	TestTrue(TEXT("Short blob emits error report"), ErrorReport.Contains(TEXT("too small")));

	// Case 2: Invalid Magic Header
	FCCB_WeaponStateBlob InvalidMagicBlob;
	InvalidMagicBlob.RawBytes.SetNumZeroed(32);
	uint32 BadMagic = 0xDEADBEEF;
	FMemory::Memcpy(InvalidMagicBlob.RawBytes.GetData(), &BadMagic, sizeof(uint32));
	TestFalse(TEXT("Invalid magic should fail to import"),
		FCCB_WeaponStateBlob::ImportTo(InvalidMagicBlob, TargetPublic, TargetPrivate, ErrorReport));
	TestTrue(TEXT("Invalid magic emits error report"), ErrorReport.Contains(TEXT("Invalid blob magic")));

	// Case 3: Unsupported SchemaVersion
	FCCB_WeaponStateBlob BadVersionBlob;
	BadVersionBlob.SchemaVersion = 99;
	BadVersionBlob.RawBytes.SetNumZeroed(32);
	TestFalse(TEXT("Unsupported outer schema version fails to import"),
		FCCB_WeaponStateBlob::ImportTo(BadVersionBlob, TargetPublic, TargetPrivate, ErrorReport));
	TestTrue(TEXT("Unsupported schema version emits error report"), ErrorReport.Contains(TEXT("schema version")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
