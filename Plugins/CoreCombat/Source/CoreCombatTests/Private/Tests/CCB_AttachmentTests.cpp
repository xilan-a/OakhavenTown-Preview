// Copyright @Xilan

#include "Misc/AutomationTest.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_AmmoTypeDefinition.h"
#include "Solvers/CCB_AttachmentRules.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include "Types/CCB_Tags.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. Slot Mismatch Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttachmentSlotMismatchTest, "CoreCombat.Attachment.Compatibility.SlotMismatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttachmentSlotMismatchTest::RunTest(const FString& Parameters)
{
	UCCB_WeaponArchetype* Archetype = NewObject<UCCB_WeaponArchetype>();
	Archetype->SupportedAttachmentSlots = { CCB_Tags::Attachment_Slot_Muzzle, CCB_Tags::Attachment_Slot_Optic };

	UCCB_AttachmentDefinition* OpticAttachment = NewObject<UCCB_AttachmentDefinition>();
	OpticAttachment->SlotTag = CCB_Tags::Attachment_Slot_Optic;

	TArray<const UCCB_AttachmentDefinition*> CurrentAttachments;

	// Target slot is Muzzle, but attachment occupies Optic
	FCCB_AttachmentCompatibilityResult Result = FCCB_AttachmentRules::CheckCompatibility(
		Archetype, OpticAttachment, CurrentAttachments, CCB_Tags::Attachment_Slot_Muzzle);

	TestFalse(TEXT("Optic cannot be installed in Muzzle slot"), Result.bCompatible);
	TestTrue(TEXT("Failure tag should be Failure_SlotUnsupported"), Result.FailureTag.MatchesTagExact(CCB_Tags::Failure_SlotUnsupported));

	// Correct slot
	FCCB_AttachmentCompatibilityResult SuccessResult = FCCB_AttachmentRules::CheckCompatibility(
		Archetype, OpticAttachment, CurrentAttachments, CCB_Tags::Attachment_Slot_Optic);
	TestTrue(TEXT("Optic fits in Optic slot"), SuccessResult.bCompatible);

	return true;
}

// 2. Archetype Restriction Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttachmentArchetypeRestrictionTest, "CoreCombat.Attachment.Compatibility.ArchetypeCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttachmentArchetypeRestrictionTest::RunTest(const FString& Parameters)
{
	UCCB_WeaponArchetype* RifleArchetype = NewObject<UCCB_WeaponArchetype>();
	RifleArchetype->WeaponCategoryTag = CCB_Tags::Weapon_AssaultRifle;
	RifleArchetype->SupportedAttachmentSlots = { CCB_Tags::Attachment_Slot_Barrel };

	UCCB_WeaponArchetype* PistolArchetype = NewObject<UCCB_WeaponArchetype>();
	PistolArchetype->WeaponCategoryTag = CCB_Tags::Weapon_Pistol;
	PistolArchetype->SupportedAttachmentSlots = { CCB_Tags::Attachment_Slot_Barrel };

	UCCB_AttachmentDefinition* HeavyBarrel = NewObject<UCCB_AttachmentDefinition>();
	HeavyBarrel->SlotTag = CCB_Tags::Attachment_Slot_Barrel;
	HeavyBarrel->SupportedArchetypeTags.AddTag(CCB_Tags::Weapon_AssaultRifle);

	TArray<const UCCB_AttachmentDefinition*> CurrentAttachments;

	// Pistol archetype should fail category check
	FCCB_AttachmentCompatibilityResult PistolResult = FCCB_AttachmentRules::CheckCompatibility(
		PistolArchetype, HeavyBarrel, CurrentAttachments, CCB_Tags::Attachment_Slot_Barrel);
	TestFalse(TEXT("Pistol cannot equip rifle-only heavy barrel"), PistolResult.bCompatible);
	TestTrue(TEXT("Failure tag should be Failure_AttachmentIncompatible"), PistolResult.FailureTag.MatchesTagExact(CCB_Tags::Failure_AttachmentIncompatible));

	// Rifle archetype should succeed
	FCCB_AttachmentCompatibilityResult RifleResult = FCCB_AttachmentRules::CheckCompatibility(
		RifleArchetype, HeavyBarrel, CurrentAttachments, CCB_Tags::Attachment_Slot_Barrel);
	TestTrue(TEXT("Rifle can equip rifle heavy barrel"), RifleResult.bCompatible);

	return true;
}

// 3. Mutual Exclusion and Dependency Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttachmentExclusionAndDependencyTest, "CoreCombat.Attachment.Compatibility.ExclusionAndDependency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttachmentExclusionAndDependencyTest::RunTest(const FString& Parameters)
{
	UCCB_WeaponArchetype* Archetype = NewObject<UCCB_WeaponArchetype>();
	Archetype->SupportedAttachmentSlots = { CCB_Tags::Attachment_Slot_Muzzle, CCB_Tags::Attachment_Slot_Optic, CCB_Tags::Attachment_Slot_Barrel };

	// 使用已注册的原生 CCB_Tags，禁止 RequestGameplayTag 产生空 Tag 静默跳过断言
	const FGameplayTag TagMuzzleA = CCB_Tags::Attachment_Slot_Muzzle.GetTag();
	const FGameplayTag TagMuzzleB = CCB_Tags::Attachment_Slot_Underbarrel.GetTag();
	const FGameplayTag TagRail = CCB_Tags::Attachment_Slot_Barrel.GetTag();
	TestTrue(TEXT("TagMuzzleA native tag is valid"), TagMuzzleA.IsValid());
	TestTrue(TEXT("TagMuzzleB native tag is valid"), TagMuzzleB.IsValid());
	TestTrue(TEXT("TagRail native tag is valid"), TagRail.IsValid());

	UCCB_AttachmentDefinition* Rail = NewObject<UCCB_AttachmentDefinition>();
	Rail->SlotTag = CCB_Tags::Attachment_Slot_Barrel;
	Rail->AttachmentTag = TagRail;

	UCCB_AttachmentDefinition* AdvancedScope = NewObject<UCCB_AttachmentDefinition>();
	AdvancedScope->SlotTag = CCB_Tags::Attachment_Slot_Optic;
	AdvancedScope->AttachmentTag = CCB_Tags::Attachment_Slot_Optic.GetTag();
	AdvancedScope->RequiredAttachmentTags.AddTag(TagRail);

	UCCB_AttachmentDefinition* Comp = NewObject<UCCB_AttachmentDefinition>();
	Comp->SlotTag = CCB_Tags::Attachment_Slot_Muzzle;
	Comp->AttachmentTag = TagMuzzleA;

	UCCB_AttachmentDefinition* Silencer = NewObject<UCCB_AttachmentDefinition>();
	Silencer->SlotTag = CCB_Tags::Attachment_Slot_Optic;
	Silencer->AttachmentTag = TagMuzzleB;
	Silencer->IncompatibleAttachmentTags.AddTag(TagMuzzleA);

	TArray<const UCCB_AttachmentDefinition*> Equipped;

	// 1. 前置依赖检查 (AdvancedScope 需要先安装 Rail)
	const FCCB_AttachmentCompatibilityResult DepFail = FCCB_AttachmentRules::CheckCompatibility(
		Archetype, AdvancedScope, Equipped, CCB_Tags::Attachment_Slot_Optic);
	TestFalse(TEXT("Advanced scope fails without rail"), DepFail.bCompatible);

	Equipped.Add(Rail);
	const FCCB_AttachmentCompatibilityResult DepPass = FCCB_AttachmentRules::CheckCompatibility(
		Archetype, AdvancedScope, Equipped, CCB_Tags::Attachment_Slot_Optic);
	TestTrue(TEXT("Advanced scope succeeds with rail equipped"), DepPass.bCompatible);
	Equipped.Reset();

	// 2. 跨槽位互斥检查 (Comp 占 Muzzle，Silencer 占 Optic 但声明与 TagMuzzleA 互斥)
	Equipped.Add(Comp);
	const FCCB_AttachmentCompatibilityResult MutFailDistinct = FCCB_AttachmentRules::CheckCompatibility(
		Archetype, Silencer, Equipped, CCB_Tags::Attachment_Slot_Optic);
	TestFalse(TEXT("Mutually exclusive items cannot coexist across slots"), MutFailDistinct.bCompatible);
	TestTrue(TEXT("Mutual exclusion reports Failure_AttachmentIncompatible"),
		MutFailDistinct.FailureTag.MatchesTagExact(CCB_Tags::Failure_AttachmentIncompatible));

	return true;
}

// 4. Modifier Aggregation Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttachmentModifierAggregationTest, "CoreCombat.Attachment.Stats.ModifierAggregation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttachmentModifierAggregationTest::RunTest(const FString& Parameters)
{
	UCCB_AttachmentDefinition* AttachA = NewObject<UCCB_AttachmentDefinition>();
	FCCB_StatModifier ModA;
	ModA.Key = ECCB_StatKey::Recoil_Vertical;
	ModA.Op = ECCB_StatModifierOp::Mul;
	ModA.Value = 0.85f;
	AttachA->StatModifiers.Add(ModA);

	UCCB_AttachmentDefinition* AttachB = NewObject<UCCB_AttachmentDefinition>();
	FCCB_StatModifier ModB;
	ModB.Key = ECCB_StatKey::Damage_RangeStart;
	ModB.Op = ECCB_StatModifierOp::Add;
	ModB.Value = 5.0f;
	AttachB->StatModifiers.Add(ModB);

	TArray<const UCCB_AttachmentDefinition*> AttachList = { AttachA, AttachB };
	TArray<FCCB_StatModifier> Collected;
	FCCB_AttachmentRules::CollectStatModifiers(AttachList, Collected);

	TestEqual(TEXT("Collected 2 modifiers"), Collected.Num(), 2);
	TestEqual(TEXT("First mod is Recoil_Vertical"), Collected[0].Key, ECCB_StatKey::Recoil_Vertical);
	TestEqual(TEXT("Second mod is Damage_RangeStart"), Collected[1].Key, ECCB_StatKey::Damage_RangeStart);

	return true;
}

// 5. Ammo Overlay and Payload Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AmmoOverlayAndPayloadTest, "CoreCombat.Ammo.OverlayAndPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AmmoOverlayAndPayloadTest::RunTest(const FString& Parameters)
{
	UCCB_AmmoTypeDefinition* AmmoDef = NewObject<UCCB_AmmoTypeDefinition>();
	AmmoDef->AmmoTag = CCB_Tags::Ammo_Incendiary;
	AmmoDef->OverlayStats.DamageMultiplier = 1.15f;
	AmmoDef->OverlayStats.PenetrationMultiplier = 0.75f;
	AmmoDef->PayloadTags.AddTag(CCB_Tags::Payload_Incendiary);

	float OutDmg = 0.0f;
	float OutPen = 0.0f;
	FCCB_AttachmentRules::ApplyAmmoOverlay(AmmoDef, 50.0f, 10.0f, OutDmg, OutPen);

	TestNearlyEqual(TEXT("Damage scaled by 1.15"), OutDmg, 57.5f, 0.001f);
	TestNearlyEqual(TEXT("Penetration scaled by 0.75"), OutPen, 7.5f, 0.001f);

	FGameplayTagContainer Payloads;
	FCCB_AttachmentRules::CollectAmmoPayload(AmmoDef, Payloads);
	TestTrue(TEXT("Payload contains Incendiary tag"), Payloads.HasTagExact(CCB_Tags::Payload_Incendiary));

	return true;
}

// 6. Binary Blob Serialization with Attachments Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttachmentBlobSerializationTest, "CoreCombat.Attachment.BlobSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttachmentBlobSerializationTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponPublicState OrigPublic;
	OrigPublic.Revision = 7;
	OrigPublic.AddOrReplaceAttachment(CCB_Tags::Attachment_Slot_Muzzle, FPrimaryAssetId(TEXT("CCBAttachment:Silencer_Tier1")));
	OrigPublic.AddOrReplaceAttachment(CCB_Tags::Attachment_Slot_Optic, FPrimaryAssetId(TEXT("CCBAttachment:RedDot_Sight")));

	FCCB_WeaponPrivateState OrigPrivate;
	OrigPrivate.ChamberRounds = 1;
	OrigPrivate.MagazineRounds = 30;

	// Export to binary blob
	FCCB_WeaponStateBlob Blob = FCCB_WeaponStateBlob::ExportFrom(OrigPublic, OrigPrivate);
	TestTrue(TEXT("Blob raw bytes not empty"), Blob.RawBytes.Num() > 0);

	// Import back
	FCCB_WeaponPublicState RestoredPublic;
	FCCB_WeaponPrivateState RestoredPrivate;
	FString ErrorReport;
	const bool bImported = FCCB_WeaponStateBlob::ImportTo(Blob, RestoredPublic, RestoredPrivate, ErrorReport);

	TestTrue(TEXT("Blob import succeeded"), bImported);
	TestEqual(TEXT("Restored revision equals original"), RestoredPublic.Revision, OrigPublic.Revision);
	TestEqual(TEXT("Restored attachments count equals original"), RestoredPublic.Attachments.Num(), 2);

	FPrimaryAssetId MuzzleId;
	TestTrue(TEXT("Found muzzle attachment"), RestoredPublic.FindAttachment(CCB_Tags::Attachment_Slot_Muzzle, MuzzleId));
	TestEqual(TEXT("Muzzle attachment matches"), MuzzleId.ToString(), FString(TEXT("CCBAttachment:Silencer_Tier1")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
