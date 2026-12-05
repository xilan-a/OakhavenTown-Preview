// Copyright @Xilan

#include "Types/CCB_StatTypes.h"
#include "Types/CCB_Tags.h"
#include "Misc/ScopeLock.h"

FCriticalSection FCCB_StatRegistry::RegistryMutex;
TArray<FCCB_StatMetadata> FCCB_StatRegistry::DefaultEntries;
TMap<FGameplayTag, ECCB_StatKey> FCCB_StatRegistry::TagToKeyMap;
TAtomic<bool> FCCB_StatRegistry::bInitialized(false);

void FCCB_StatRegistry::EnsureInitialized()
{
	if (bInitialized.Load()) return;
	FScopeLock Lock(&RegistryMutex);
	if (bInitialized.Load()) return;

	DefaultEntries.Reset();
	DefaultEntries.Reserve(static_cast<int32>(ECCB_StatKey::Count));
	TagToKeyMap.Reset();

	auto AddEntry = [](
		const FGameplayTag& Tag,
		ECCB_StatKey Key,
		ECCB_StatCategory Cat,
		ECCB_StatValueType ValType,
		float DefVal,
		float MinVal,
		float MaxVal,
		uint8 OpsMask,
		bool bAllowCond)
	{
		FCCB_StatMetadata Meta;
		Meta.StatTag = Tag;
		Meta.Key = Key;
		Meta.Category = Cat;
		Meta.ValueType = ValType;
		Meta.DefaultValue = DefVal;
		Meta.MinValue = MinVal;
		Meta.MaxValue = MaxVal;
		Meta.AllowedOpsMask = OpsMask;
		Meta.bAllowConditionalModifiers = bAllowCond;

		DefaultEntries.Add(Meta);
		TagToKeyMap.Add(Tag, Key);
	};

	const uint8 AllOps = static_cast<uint8>(ECCB_StatModifierOp::All);
	const uint8 DiscreteOps = static_cast<uint8>(ECCB_StatModifierOp::Add | ECCB_StatModifierOp::Override);

	// Damage Group (10)
	AddEntry(CCB_CoreTags::Stat_Damage_Base, ECCB_StatKey::Damage_Base, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 30.0f, 0.0f, 10000.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_HeadMult, ECCB_StatKey::Damage_HeadMult, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 2.0f, 1.0f, 10.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_LimbMult, ECCB_StatKey::Damage_LimbMult, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 0.8f, 0.1f, 2.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_RangeStart, ECCB_StatKey::Damage_RangeStart, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 2000.0f, 0.0f, 50000.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_RangeEnd, ECCB_StatKey::Damage_RangeEnd, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 6000.0f, 0.0f, 100000.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_MinScale, ECCB_StatKey::Damage_MinScale, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 0.5f, 0.0f, 1.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_Pen_Thickness, ECCB_StatKey::Damage_Pen_Thickness, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 20.0f, 0.0f, 500.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_Pen_Loss, ECCB_StatKey::Damage_Pen_Loss, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 0.3f, 0.0f, 1.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Damage_ArmorPierce, ECCB_StatKey::Damage_ArmorPierce, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 0.0f, 0.0f, 1.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Explosion_Radius, ECCB_StatKey::Explosion_Radius, ECCB_StatCategory::Damage, ECCB_StatValueType::Float, 0.0f, 0.0f, 5000.0f, AllOps, true);

	// Fire & Ammo Group (7)
	AddEntry(CCB_CoreTags::Stat_Fire_Rpm, ECCB_StatKey::Fire_Rpm, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Float, 600.0f, 1.0f, 3000.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Fire_PelletCount, ECCB_StatKey::Fire_PelletCount, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Integer, 1.0f, 1.0f, 64.0f, DiscreteOps, false);
	AddEntry(CCB_CoreTags::Stat_Fire_BurstInterval, ECCB_StatKey::Fire_BurstInterval, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Float, 0.08f, 0.01f, 2.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Fire_ChargeTime, ECCB_StatKey::Fire_ChargeTime, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Float, 0.0f, 0.0f, 10.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Fire_SpinUpTime, ECCB_StatKey::Fire_SpinUpTime, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Float, 0.0f, 0.0f, 10.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Ammo_MagSize, ECCB_StatKey::Ammo_MagSize, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Integer, 30.0f, 1.0f, 500.0f, DiscreteOps, false);
	AddEntry(CCB_CoreTags::Stat_Ammo_PerShot, ECCB_StatKey::Ammo_PerShot, ECCB_StatCategory::FireAmmo, ECCB_StatValueType::Integer, 1.0f, 1.0f, 20.0f, DiscreteOps, false);

	// Handling Group (5)
	AddEntry(CCB_CoreTags::Stat_Handling_ReloadSpeed, ECCB_StatKey::Handling_ReloadSpeed, ECCB_StatCategory::Handling, ECCB_StatValueType::Float, 1.0f, 0.1f, 5.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Handling_EquipSpeed, ECCB_StatKey::Handling_EquipSpeed, ECCB_StatCategory::Handling, ECCB_StatValueType::Float, 1.0f, 0.1f, 5.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Handling_AdsSpeed, ECCB_StatKey::Handling_AdsSpeed, ECCB_StatCategory::Handling, ECCB_StatValueType::Float, 1.0f, 0.1f, 5.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Handling_SprintToFireTime, ECCB_StatKey::Handling_SprintToFireTime, ECCB_StatCategory::Handling, ECCB_StatValueType::Float, 0.25f, 0.01f, 2.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Handling_MeleeSpeed, ECCB_StatKey::Handling_MeleeSpeed, ECCB_StatCategory::Handling, ECCB_StatValueType::Float, 1.0f, 0.1f, 5.0f, AllOps, true);

	// Movement Group (3)
	AddEntry(CCB_CoreTags::Stat_Move_HipSpeedMult, ECCB_StatKey::Move_HipSpeedMult, ECCB_StatCategory::Movement, ECCB_StatValueType::Float, 1.0f, 0.1f, 2.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Move_AdsSpeedMult, ECCB_StatKey::Move_AdsSpeedMult, ECCB_StatCategory::Movement, ECCB_StatValueType::Float, 0.6f, 0.1f, 2.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Move_SprintSpeedMult, ECCB_StatKey::Move_SprintSpeedMult, ECCB_StatCategory::Movement, ECCB_StatValueType::Float, 1.3f, 0.1f, 2.0f, AllOps, true);

	// Recoil Group (6)
	AddEntry(CCB_CoreTags::Stat_Recoil_Vertical, ECCB_StatKey::Recoil_Vertical, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 1.8f, 0.0f, 45.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Recoil_Horizontal, ECCB_StatKey::Recoil_Horizontal, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 0.8f, 0.0f, 45.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Recoil_Randomness, ECCB_StatKey::Recoil_Randomness, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 0.15f, 0.0f, 1.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Recoil_Recovery, ECCB_StatKey::Recoil_Recovery, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 8.0f, 0.1f, 30.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Recoil_FirstShotScale, ECCB_StatKey::Recoil_FirstShotScale, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 1.0f, 0.1f, 5.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Recoil_KickScale, ECCB_StatKey::Recoil_KickScale, ECCB_StatCategory::Recoil, ECCB_StatValueType::Float, 1.0f, 0.0f, 5.0f, AllOps, true);

	// Spread Group (6)
	AddEntry(CCB_CoreTags::Stat_Spread_Hip, ECCB_StatKey::Spread_Hip, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 3.0f, 0.0f, 30.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Spread_Ads, ECCB_StatKey::Spread_Ads, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 0.5f, 0.0f, 30.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Spread_MovePenalty, ECCB_StatKey::Spread_MovePenalty, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 2.0f, 0.0f, 20.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Spread_AirPenalty, ECCB_StatKey::Spread_AirPenalty, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 5.0f, 0.0f, 30.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Spread_BloomPerShot, ECCB_StatKey::Spread_BloomPerShot, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 0.3f, 0.0f, 10.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Spread_Recovery, ECCB_StatKey::Spread_Recovery, ECCB_StatCategory::Spread, ECCB_StatValueType::Float, 12.0f, 0.1f, 50.0f, AllOps, true);

	// Noise & Suppression Group (2)
	AddEntry(CCB_CoreTags::Stat_Noise_Loudness, ECCB_StatKey::Noise_Loudness, ECCB_StatCategory::AcousticSuppression, ECCB_StatValueType::Float, 80.0f, 0.0f, 200.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Suppression_Out, ECCB_StatKey::Suppression_Out, ECCB_StatCategory::AcousticSuppression, ECCB_StatValueType::Float, 10.0f, 0.0f, 100.0f, AllOps, true);

	// Hit Reaction & Poise Group (4)
	AddEntry(CCB_CoreTags::Stat_Poise_Max, ECCB_StatKey::Poise_Max, ECCB_StatCategory::HitReaction, ECCB_StatValueType::Float, 100.0f, 1.0f, 1000.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Poise_Recovery, ECCB_StatKey::Poise_Recovery, ECCB_StatCategory::HitReaction, ECCB_StatValueType::Float, 10.0f, 0.0f, 100.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Poise_DamageOut, ECCB_StatKey::Poise_DamageOut, ECCB_StatCategory::HitReaction, ECCB_StatValueType::Float, 15.0f, 0.0f, 500.0f, AllOps, true);
	AddEntry(CCB_CoreTags::Stat_Flinch_Resist, ECCB_StatKey::Flinch_Resist, ECCB_StatCategory::HitReaction, ECCB_StatValueType::Float, 0.0f, 0.0f, 1.0f, AllOps, true);

	bInitialized.Store(true);
}

ECCB_StatKey FCCB_StatRegistry::TagToStatKey(const FGameplayTag& Tag)
{
	EnsureInitialized();
	const ECCB_StatKey* Found = TagToKeyMap.Find(Tag);
	return Found ? *Found : ECCB_StatKey::Invalid;
}

FGameplayTag FCCB_StatRegistry::StatKeyToTag(ECCB_StatKey Key)
{
	EnsureInitialized();
	const uint8 Index = static_cast<uint8>(Key);
	if (Index >= DefaultEntries.Num()) return FGameplayTag::EmptyTag;
	return DefaultEntries[Index].StatTag;
}

const FCCB_StatMetadata* FCCB_StatRegistry::GetMetadata(ECCB_StatKey Key)
{
	EnsureInitialized();
	const uint8 Index = static_cast<uint8>(Key);
	if (Index >= DefaultEntries.Num()) return nullptr;
	return &DefaultEntries[Index];
}

const TArray<FCCB_StatMetadata>& FCCB_StatRegistry::GetDefaultCatalog()
{
	EnsureInitialized();
	return DefaultEntries;
}
