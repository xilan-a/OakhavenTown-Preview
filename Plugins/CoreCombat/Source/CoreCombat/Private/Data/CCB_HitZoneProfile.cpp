// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/CCB_HitZoneProfile.h"
#include "Types/CCB_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

float FCCB_ZoneMultiplierTable::GetMultiplier(const FGameplayTag& ZoneTag, float FallbackMult) const
{
	if (const float* Found = Multipliers.Find(ZoneTag)) return *Found;
	if (CCB_Tags::IsHeadHitRegion(ZoneTag))
	{
		if (const float* HeadZone = Multipliers.Find(CCB_CoreTags::Zone_Head.GetTag())) return *HeadZone;
		if (const float* HeadRegion = Multipliers.Find(CCB_Tags::HitRegion_Head.GetTag())) return *HeadRegion;
	}
	return FallbackMult;
}

FCCB_ZoneMultiplierTable FCCB_ZoneMultiplierTable::MakeDefaultTable()
{
	FCCB_ZoneMultiplierTable Table;
	Table.Multipliers.Add(CCB_CoreTags::Zone_Head, 2.0f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Neck, 1.5f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Chest, 1.0f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Abdomen, 1.0f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Pelvis, 0.9f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Arm, 0.75f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Leg, 0.75f);
	Table.Multipliers.Add(CCB_CoreTags::Zone_Default, 1.0f);
	return Table;
}

UCCB_HitZoneProfile::UCCB_HitZoneProfile()
{
	DefaultZoneTag = CCB_CoreTags::Zone_Default;
}

bool UCCB_HitZoneProfile::ResolveHitZone(FName BoneName, FCCB_HitZoneEntry& OutEntry) const
{
	const FCCB_HitZoneEntry* BestMatch = nullptr;
	int32 HighestPriority = -MAX_int32;

	for (const FCCB_HitZoneEntry& Entry : ZoneEntries)
	{
		if (Entry.BoneOrBodyName == BoneName)
		{
			if (Entry.Priority >= HighestPriority)
			{
				HighestPriority = Entry.Priority;
				BestMatch = &Entry;
			}
		}
	}

	if (BestMatch)
	{
		OutEntry = *BestMatch;
		return true;
	}

	// Fallback to default
	OutEntry.BoneOrBodyName = BoneName;
	OutEntry.ZoneTag = DefaultZoneTag.IsValid() ? DefaultZoneTag : CCB_CoreTags::Zone_Default;
	OutEntry.Priority = 0;
	OutEntry.PenetrationDamageFactor = 0.8f;
	OutEntry.RewindPrecision = ECCB_RewindPrecision::Full;
	return false;
}

FGameplayTag UCCB_HitZoneProfile::GetZoneTag(FName BoneName) const
{
	FCCB_HitZoneEntry Entry;
	ResolveHitZone(BoneName, Entry);
	return Entry.ZoneTag;
}

float UCCB_HitZoneProfile::GetPenetrationFactor(FName BoneName) const
{
	FCCB_HitZoneEntry Entry;
	ResolveHitZone(BoneName, Entry);
	return Entry.PenetrationDamageFactor;
}

UCCB_HitZoneProfile* UCCB_HitZoneProfile::CreateDefaultMannequinProfile(UObject* Outer)
{
	UCCB_HitZoneProfile* Profile = NewObject<UCCB_HitZoneProfile>(Outer ? Outer : GetTransientPackage());
	Profile->DefaultZoneTag = CCB_CoreTags::Zone_Default;

	auto AddEntry = [&](FName Name, const FGameplayTag& Tag, int32 Prio, float PenFactor, ECCB_RewindPrecision Prec)
	{
		FCCB_HitZoneEntry E;
		E.BoneOrBodyName = Name;
		E.ZoneTag = Tag;
		E.Priority = Prio;
		E.PenetrationDamageFactor = PenFactor;
		E.RewindPrecision = Prec;
		Profile->ZoneEntries.Add(E);
	};

	AddEntry(TEXT("head"), CCB_CoreTags::Zone_Head, 10, 0.70f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("neck_01"), CCB_CoreTags::Zone_Neck, 9, 0.75f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("spine_05"), CCB_CoreTags::Zone_Chest, 8, 0.80f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("spine_02"), CCB_CoreTags::Zone_Abdomen, 7, 0.80f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("pelvis"), CCB_CoreTags::Zone_Pelvis, 6, 0.85f, ECCB_RewindPrecision::Full);

	AddEntry(TEXT("upperarm_l"), CCB_CoreTags::Zone_Arm, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("upperarm_r"), CCB_CoreTags::Zone_Arm, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("lowerarm_l"), CCB_CoreTags::Zone_Arm, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("lowerarm_r"), CCB_CoreTags::Zone_Arm, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("hand_l"), CCB_CoreTags::Zone_Arm, 4, 0.95f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("hand_r"), CCB_CoreTags::Zone_Arm, 4, 0.95f, ECCB_RewindPrecision::Full);

	AddEntry(TEXT("thigh_l"), CCB_CoreTags::Zone_Leg, 5, 0.85f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("thigh_r"), CCB_CoreTags::Zone_Leg, 5, 0.85f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("calf_l"), CCB_CoreTags::Zone_Leg, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("calf_r"), CCB_CoreTags::Zone_Leg, 5, 0.90f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("foot_l"), CCB_CoreTags::Zone_Leg, 4, 0.95f, ECCB_RewindPrecision::Full);
	AddEntry(TEXT("foot_r"), CCB_CoreTags::Zone_Leg, 4, 0.95f, ECCB_RewindPrecision::Full);

	return Profile;
}

#if WITH_EDITOR
EDataValidationResult UCCB_HitZoneProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!DefaultZoneTag.IsValid())
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidDefaultHitZoneTag", "HitZoneProfile DefaultZoneTag must be valid."));
		Result = EDataValidationResult::Invalid;
	}

	for (int32 i = 0; i < ZoneEntries.Num(); ++i)
	{
		const FCCB_HitZoneEntry& Entry = ZoneEntries[i];
		if (Entry.BoneOrBodyName.IsNone())
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "EmptyHitZoneBone", "ZoneEntries[{0}] has NAME_None BoneOrBodyName."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
		if (!Entry.ZoneTag.IsValid())
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "InvalidHitZoneEntryTag", "ZoneEntries[{0}] has an invalid ZoneTag."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
		if (Entry.PenetrationDamageFactor < 0.0f || Entry.PenetrationDamageFactor > 1.0f)
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "InvalidHitZonePenFactor", "ZoneEntries[{0}] PenetrationDamageFactor must be in [0.0, 1.0]."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
