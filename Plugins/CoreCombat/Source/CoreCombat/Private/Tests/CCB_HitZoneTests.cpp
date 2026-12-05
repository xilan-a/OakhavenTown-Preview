// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CCB_HitZoneProfile.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitZoneProfileResolutionTest,
	"CoreCombat.HitZone.ProfileResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitZoneProfileResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_HitZoneProfile* Profile = UCCB_HitZoneProfile::CreateDefaultMannequinProfile();
	TestNotNull(TEXT("Default Mannequin Profile created"), Profile);
	if (!Profile) return false;

	// Head resolution
	FCCB_HitZoneEntry HeadEntry;
	TestTrue(TEXT("Resolve head bone"), Profile->ResolveHitZone(TEXT("head"), HeadEntry));
	TestEqual(TEXT("Head tag matches"), HeadEntry.ZoneTag, CCB_CoreTags::Zone_Head.GetTag());
	TestEqual(TEXT("Head priority is 10"), HeadEntry.Priority, 10);
	TestNearlyEqual(TEXT("Head penetration factor"), HeadEntry.PenetrationDamageFactor, 0.70f, 0.001f);
	TestEqual(TEXT("Head precision is Full"), HeadEntry.RewindPrecision, ECCB_RewindPrecision::Full);

	// Chest resolution
	FCCB_HitZoneEntry ChestEntry;
	TestTrue(TEXT("Resolve chest bone"), Profile->ResolveHitZone(TEXT("spine_05"), ChestEntry));
	TestEqual(TEXT("Chest tag matches"), ChestEntry.ZoneTag, CCB_CoreTags::Zone_Chest.GetTag());
	TestNearlyEqual(TEXT("Chest penetration factor"), ChestEntry.PenetrationDamageFactor, 0.80f, 0.001f);

	// Leg resolution
	TestEqual(TEXT("Calf resolves to Leg zone"), Profile->GetZoneTag(TEXT("calf_l")), CCB_CoreTags::Zone_Leg.GetTag());
	TestNearlyEqual(TEXT("Calf penetration factor"), Profile->GetPenetrationFactor(TEXT("calf_l")), 0.90f, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitZonePriorityTest,
	"CoreCombat.HitZone.PriorityAndOverlaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitZonePriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_HitZoneProfile* Profile = NewObject<UCCB_HitZoneProfile>();
	TestNotNull(TEXT("Profile instantiated"), Profile);
	if (!Profile) return false;

	// Add overlapping entries with different priorities
	FCCB_HitZoneEntry LowPrio;
	LowPrio.BoneOrBodyName = TEXT("OverlappingBone");
	LowPrio.ZoneTag = CCB_CoreTags::Zone_Chest;
	LowPrio.Priority = 2;
	Profile->ZoneEntries.Add(LowPrio);

	FCCB_HitZoneEntry HighPrio;
	HighPrio.BoneOrBodyName = TEXT("OverlappingBone");
	HighPrio.ZoneTag = CCB_CoreTags::Zone_Head;
	HighPrio.Priority = 8;
	Profile->ZoneEntries.Add(HighPrio);

	FCCB_HitZoneEntry Resolved;
	TestTrue(TEXT("Resolve overlapping bone"), Profile->ResolveHitZone(TEXT("OverlappingBone"), Resolved));
	TestEqual(TEXT("Higher priority entry wins"), Resolved.ZoneTag, CCB_CoreTags::Zone_Head.GetTag());
	TestEqual(TEXT("Resolved priority is 8"), Resolved.Priority, 8);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_HitZoneFallbackTest,
	"CoreCombat.HitZone.UnmappedFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitZoneFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_HitZoneProfile* Profile = UCCB_HitZoneProfile::CreateDefaultMannequinProfile();
	TestNotNull(TEXT("Profile instantiated"), Profile);
	if (!Profile) return false;

	FCCB_HitZoneEntry UnmappedEntry;
	const bool bResolved = Profile->ResolveHitZone(TEXT("NonExistentVirtualBone"), UnmappedEntry);
	TestFalse(TEXT("Unmapped bone returns false for specific mapping"), bResolved);
	TestEqual(TEXT("Unmapped bone safely falls back to DefaultZoneTag"), UnmappedEntry.ZoneTag, CCB_CoreTags::Zone_Default.GetTag());
	TestEqual(TEXT("GetZoneTag on unmapped bone falls back to default"), Profile->GetZoneTag(TEXT("NonExistentVirtualBone")), CCB_CoreTags::Zone_Default.GetTag());
	TestNearlyEqual(TEXT("GetPenetrationFactor on unmapped bone returns standard default"), Profile->GetPenetrationFactor(TEXT("NonExistentVirtualBone")), 0.8f, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ZoneMultiplierTableTest,
	"CoreCombat.HitZone.MultiplierTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ZoneMultiplierTableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ZoneMultiplierTable Table = FCCB_ZoneMultiplierTable::MakeDefaultTable();
	TestNearlyEqual(TEXT("Head multiplier is 2.0x"), Table.GetMultiplier(CCB_CoreTags::Zone_Head.GetTag()), 2.0f, 0.001f);
	TestNearlyEqual(TEXT("Neck multiplier is 1.5x"), Table.GetMultiplier(CCB_CoreTags::Zone_Neck.GetTag()), 1.5f, 0.001f);
	TestNearlyEqual(TEXT("Chest multiplier is 1.0x"), Table.GetMultiplier(CCB_CoreTags::Zone_Chest.GetTag()), 1.0f, 0.001f);
	TestNearlyEqual(TEXT("Arm multiplier is 0.75x"), Table.GetMultiplier(CCB_CoreTags::Zone_Arm.GetTag()), 0.75f, 0.001f);
	TestNearlyEqual(TEXT("Leg multiplier is 0.75x"), Table.GetMultiplier(CCB_CoreTags::Zone_Leg.GetTag()), 0.75f, 0.001f);

	// Custom fallback for unmapped tag
	const FGameplayTag UnregisteredTag = CCB_CoreTags::Damage_Type_Melee.GetTag();
	TestNearlyEqual(TEXT("Unmapped tag uses fallback"), Table.GetMultiplier(UnregisteredTag, 1.25f), 1.25f, 0.001f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
