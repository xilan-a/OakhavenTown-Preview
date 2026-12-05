// Copyright @Xilan

#include "Types/CCB_Tags.h"

namespace CCB_CoreTags
{
	// Damage Group (10)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_Base, "CCB.Stat.Damage.Base");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_HeadMult, "CCB.Stat.Damage.HeadMult");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_LimbMult, "CCB.Stat.Damage.LimbMult");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_RangeStart, "CCB.Stat.Damage.RangeStart");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_RangeEnd, "CCB.Stat.Damage.RangeEnd");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_RangeMult, "CCB.Stat.Damage.RangeMult");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_MinScale, "CCB.Stat.Damage.MinScale");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_Pen_Thickness, "CCB.Stat.Damage.Pen.Thickness");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_Pen_Loss, "CCB.Stat.Damage.Pen.Loss");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Damage_ArmorPierce, "CCB.Stat.Damage.ArmorPierce");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Explosion_Radius, "CCB.Stat.Explosion.Radius");

	// Fire & Ammo Group (7)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Fire_Rpm, "CCB.Stat.Fire.Rpm");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Fire_PelletCount, "CCB.Stat.Fire.PelletCount");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Fire_BurstInterval, "CCB.Stat.Fire.BurstInterval");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Fire_ChargeTime, "CCB.Stat.Fire.ChargeTime");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Fire_SpinUpTime, "CCB.Stat.Fire.SpinUpTime");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Ammo_MagSize, "CCB.Stat.Ammo.MagSize");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Ammo_PerShot, "CCB.Stat.Ammo.PerShot");

	// Handling Group (5)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Handling_ReloadSpeed, "CCB.Stat.Handling.ReloadSpeed");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Handling_EquipSpeed, "CCB.Stat.Handling.EquipSpeed");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Handling_AdsSpeed, "CCB.Stat.Handling.AdsSpeed");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Handling_SprintToFireTime, "CCB.Stat.Handling.SprintToFireTime");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Handling_MeleeSpeed, "CCB.Stat.Handling.MeleeSpeed");

	// Movement Group (3)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Move_HipSpeedMult, "CCB.Stat.Move.HipSpeedMult");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Move_AdsSpeedMult, "CCB.Stat.Move.AdsSpeedMult");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Move_SprintSpeedMult, "CCB.Stat.Move.SprintSpeedMult");

	// Recoil Group (6)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Vertical, "CCB.Stat.Recoil.Vertical");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Horizontal, "CCB.Stat.Recoil.Horizontal");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Randomness, "CCB.Stat.Recoil.Randomness");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Recovery, "CCB.Stat.Recoil.Recovery");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_FirstShotScale, "CCB.Stat.Recoil.FirstShotScale");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_KickScale, "CCB.Stat.Recoil.KickScale");

	// Spread Group (6)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_Hip, "CCB.Stat.Spread.Hip");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_Ads, "CCB.Stat.Spread.Ads");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_MovePenalty, "CCB.Stat.Spread.MovePenalty");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_AirPenalty, "CCB.Stat.Spread.AirPenalty");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_BloomPerShot, "CCB.Stat.Spread.BloomPerShot");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_Recovery, "CCB.Stat.Spread.Recovery");

	// Noise & Suppression Group (2)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Noise_Loudness, "CCB.Stat.Noise.Loudness");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Suppression_Out, "CCB.Stat.Suppression.Out");

	// Hit Reaction & Poise Group (4)
	UE_DEFINE_GAMEPLAY_TAG(Stat_Poise_Max, "CCB.Stat.Poise.Max");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Poise_Recovery, "CCB.Stat.Poise.Recovery");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Poise_DamageOut, "CCB.Stat.Poise.DamageOut");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Flinch_Resist, "CCB.Stat.Flinch.Resist");

	// Internal Combat States (8)
	UE_DEFINE_GAMEPLAY_TAG(State_Ads, "CCB.State.Ads");
	UE_DEFINE_GAMEPLAY_TAG(State_Sprinting, "CCB.State.Sprinting");
	UE_DEFINE_GAMEPLAY_TAG(State_Moving, "CCB.State.Moving");
	UE_DEFINE_GAMEPLAY_TAG(State_Airborne, "CCB.State.Airborne");
	UE_DEFINE_GAMEPLAY_TAG(State_Crouching, "CCB.State.Crouching");
	UE_DEFINE_GAMEPLAY_TAG(State_Reloading, "CCB.State.Reloading");
	UE_DEFINE_GAMEPLAY_TAG(State_Firing, "CCB.State.Firing");
	UE_DEFINE_GAMEPLAY_TAG(State_Sliding, "CCB.State.Sliding");

	// Damage Types, Zones & Flags (7)
	UE_DEFINE_GAMEPLAY_TAG(Damage_Type_Melee, "CCB.Damage.Type.Melee");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Type_Ranged, "CCB.Damage.Type.Ranged");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Type_Explosive, "CCB.Damage.Type.Explosive");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Zone_Head, "CCB.Damage.Zone.Head");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Zone_Torso, "CCB.Damage.Zone.Torso");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Zone_Limbs, "CCB.Damage.Zone.Limbs");
	UE_DEFINE_GAMEPLAY_TAG(Damage_Flag_Penetrated, "CCB.Damage.Flag.Penetrated");

	// HitZone Subdivisions (8)
	UE_DEFINE_GAMEPLAY_TAG(Zone_Head, "CCB.Zone.Head");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Torso, "CCB.Zone.Torso");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Neck, "CCB.Zone.Neck");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Chest, "CCB.Zone.Chest");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Abdomen, "CCB.Zone.Abdomen");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Pelvis, "CCB.Zone.Pelvis");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Arm, "CCB.Zone.Arm");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Leg, "CCB.Zone.Leg");
	UE_DEFINE_GAMEPLAY_TAG(Zone_Default, "CCB.Zone.Default");
}

namespace CCB_Tags
{
	UE_DEFINE_GAMEPLAY_TAG(Input_Primary, "CoreCombat.Input.Primary");
	UE_DEFINE_GAMEPLAY_TAG(Input_Secondary, "CoreCombat.Input.Secondary");
	UE_DEFINE_GAMEPLAY_TAG(Input_Heavy, "CoreCombat.Input.Heavy");
	UE_DEFINE_GAMEPLAY_TAG(Input_Throw, "CoreCombat.Input.Throw");

	UE_DEFINE_GAMEPLAY_TAG(Attack_Hitscan_Primary, "CoreCombat.Attack.Hitscan.Primary");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Hitscan_Automatic, "CoreCombat.Attack.Hitscan.Automatic");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Hitscan_Shotgun, "CoreCombat.Attack.Hitscan.Shotgun");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Projectile_Rocket, "CoreCombat.Attack.Projectile.Rocket");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Melee_Light, "CoreCombat.Attack.Melee.Light");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Melee_Heavy, "CoreCombat.Attack.Melee.Heavy");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Melee_Knife, "CoreCombat.Attack.Melee.Knife");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Melee_Torch, "CoreCombat.Attack.Melee.Torch");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Melee_Punch, "CoreCombat.Attack.Melee.Punch");
	UE_DEFINE_GAMEPLAY_TAG(Attack_Projectile_Throw, "CoreCombat.Attack.Projectile.Throw");

	UE_DEFINE_GAMEPLAY_TAG(Weapon_Pistol, "CoreCombat.Weapon.Firearm.Pistol");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_LightPistol, "CoreCombat.Weapon.Firearm.LightPistol");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Firearm_Revolver, "CoreCombat.Weapon.Firearm.Revolver");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_SubmachineGun, "CoreCombat.Weapon.Firearm.SubmachineGun");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_AssaultRifle, "CoreCombat.Weapon.Firearm.AssaultRifle");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_SniperRifle, "CoreCombat.Weapon.Firearm.SniperRifle");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Shotgun, "CoreCombat.Weapon.Firearm.Shotgun");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_HeavyMachineGun, "CoreCombat.Weapon.Firearm.HeavyMachineGun");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_RocketLauncher, "CoreCombat.Weapon.Firearm.RocketLauncher");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Ranged_Bow, "CoreCombat.Weapon.Ranged.Bow");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_FryingPan, "CoreCombat.Weapon.Melee.FryingPan");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_Dagger, "CoreCombat.Weapon.Melee.Dagger");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_Longsword, "CoreCombat.Weapon.Melee.Longsword");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_Greatsword, "CoreCombat.Weapon.Melee.Greatsword");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_Polearm, "CoreCombat.Weapon.Melee.Polearm");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_BattleAxe, "CoreCombat.Weapon.Melee.BattleAxe");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee_WarHammer, "CoreCombat.Weapon.Melee.WarHammer");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Thrown, "CoreCombat.Weapon.Thrown");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_ThrowingPlate, "CoreCombat.Weapon.Thrown.Plate");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_ThrowingKnife, "CoreCombat.Weapon.Thrown.Knife");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Torch, "CoreCombat.Weapon.Melee.Torch");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Unarmed, "CoreCombat.Weapon.Melee.Unarmed");

	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_Pistol, "CoreCombat.Resource.Ammo.Pistol");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_Rifle, "CoreCombat.Resource.Ammo.Rifle");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_Sniper, "CoreCombat.Resource.Ammo.Sniper");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_ShotgunShell, "CoreCombat.Resource.Ammo.ShotgunShell");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_Rocket, "CoreCombat.Resource.Ammo.Rocket");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Ammo_Arrow, "CoreCombat.Resource.Ammo.Arrow");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Durability, "CoreCombat.Resource.Durability");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Stamina, "CoreCombat.Resource.Stamina");
	UE_DEFINE_GAMEPLAY_TAG(Resource_Throwable, "CoreCombat.Resource.Throwable");

	UE_DEFINE_GAMEPLAY_TAG(HitRegion_Head, "CoreCombat.HitRegion.Head");
	UE_DEFINE_GAMEPLAY_TAG(HitRegion_Body, "CoreCombat.HitRegion.Body");
	UE_DEFINE_GAMEPLAY_TAG(HitRegion_Limb, "CoreCombat.HitRegion.Limb");

	UE_DEFINE_GAMEPLAY_TAG(State_Invincible, "CoreCombat.State.Invincible");
	UE_DEFINE_GAMEPLAY_TAG(State_PoiseBroken, "CoreCombat.State.PoiseBroken");
	UE_DEFINE_GAMEPLAY_TAG(State_Attacking, "CoreCombat.State.Attacking");

	UE_DEFINE_GAMEPLAY_TAG(State_Sprinting, "CoreCombat.State.Sprinting");
	UE_DEFINE_GAMEPLAY_TAG(State_Dead, "CoreCombat.State.Dead");
	UE_DEFINE_GAMEPLAY_TAG(State_Equipping, "CCB.State.Equipping");
	UE_DEFINE_GAMEPLAY_TAG(State_Holstering, "CCB.State.Holstering");
	// State_Reloading is aliased directly from CCB_CoreTags::State_Reloading ("CCB.State.Reloading") in CCB_Tags.h.
	UE_DEFINE_GAMEPLAY_TAG(State_Reloading_Tactical, "CCB.State.Reloading.Tactical");
	UE_DEFINE_GAMEPLAY_TAG(State_Reloading_Empty, "CCB.State.Reloading.Empty");
	UE_DEFINE_GAMEPLAY_TAG(State_Reloading_Incremental, "CCB.State.Reloading.Incremental");
	UE_DEFINE_GAMEPLAY_TAG(State_Inspecting, "CCB.State.Inspecting");
	UE_DEFINE_GAMEPLAY_TAG(State_Deploying, "CCB.State.Deploying");
	UE_DEFINE_GAMEPLAY_TAG(State_Meleeing, "CCB.State.Meleeing");
	UE_DEFINE_GAMEPLAY_TAG(State_Throwing, "CCB.State.Throwing");
	UE_DEFINE_GAMEPLAY_TAG(State_Jammed, "CCB.State.Jammed");

	UE_DEFINE_GAMEPLAY_TAG(Event_Impact_Light, "CoreCombat.Event.Impact.Light");
	UE_DEFINE_GAMEPLAY_TAG(Event_Impact_Heavy, "CoreCombat.Event.Impact.Heavy");
	UE_DEFINE_GAMEPLAY_TAG(Event_Impact_Stagger, "CoreCombat.Event.Impact.Stagger");

	UE_DEFINE_GAMEPLAY_TAG(Failure_InvalidRequest, "CoreCombat.Failure.InvalidRequest");
	UE_DEFINE_GAMEPLAY_TAG(Failure_Cooldown, "CoreCombat.Failure.Cooldown");
	UE_DEFINE_GAMEPLAY_TAG(Failure_Cost, "CoreCombat.Failure.Cost");
	UE_DEFINE_GAMEPLAY_TAG(Failure_Targeting, "CoreCombat.Failure.Targeting");
	UE_DEFINE_GAMEPLAY_TAG(Failure_FriendlyFire, "CoreCombat.Failure.FriendlyFire");
	UE_DEFINE_GAMEPLAY_TAG(Failure_Validation, "CoreCombat.Failure.Validation");

	UE_DEFINE_GAMEPLAY_TAG(Failure_Sprinting, "CoreCombat.Failure.Sprinting");

	UE_DEFINE_GAMEPLAY_TAG(Data_Damage, "CoreCombat.Data.Damage");
	UE_DEFINE_GAMEPLAY_TAG(Data_PoiseDamage, "CoreCombat.Data.PoiseDamage");
	UE_DEFINE_GAMEPLAY_TAG(Data_HitRegionMultiplier, "CoreCombat.Data.HitRegionMultiplier");

	UE_DEFINE_GAMEPLAY_TAG(FireMode_Semi, "CCB.FireMode.Semi");
	UE_DEFINE_GAMEPLAY_TAG(FireMode_Burst, "CCB.FireMode.Burst");
	UE_DEFINE_GAMEPLAY_TAG(FireMode_Auto, "CCB.FireMode.Auto");
	UE_DEFINE_GAMEPLAY_TAG(FireMode_Charge, "CCB.FireMode.Charge");
	UE_DEFINE_GAMEPLAY_TAG(FireMode_SpinUp, "CCB.FireMode.SpinUp");
	UE_DEFINE_GAMEPLAY_TAG(Failure_ModeViolation, "CCB.Failure.ModeViolation");

	// WP2.8: Attachments & Gunsmith Slots
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Muzzle, "CCB.Attachment.Slot.Muzzle");
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Optic, "CCB.Attachment.Slot.Optic");
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Underbarrel, "CCB.Attachment.Slot.Underbarrel");
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Magazine, "CCB.Attachment.Slot.Magazine");
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Stock, "CCB.Attachment.Slot.Stock");
	UE_DEFINE_GAMEPLAY_TAG(Attachment_Slot_Barrel, "CCB.Attachment.Slot.Barrel");

	// Weapon & Firing States
	UE_DEFINE_GAMEPLAY_TAG(State_Suppressed, "CCB.State.Suppressed");

	// Combatant States (lag compensation & suppression)
	UE_DEFINE_GAMEPLAY_TAG(State_SpawnProtected, "CCB.State.SpawnProtected");
	UE_DEFINE_GAMEPLAY_TAG(State_UnderSuppression, "CCB.State.UnderSuppression");

	// Ammo Types
	UE_DEFINE_GAMEPLAY_TAG(Ammo_Standard, "CCB.Ammo.Standard");
	UE_DEFINE_GAMEPLAY_TAG(Ammo_ArmorPiercing, "CCB.Ammo.ArmorPiercing");
	UE_DEFINE_GAMEPLAY_TAG(Ammo_HighExplosive, "CCB.Ammo.HighExplosive");
	UE_DEFINE_GAMEPLAY_TAG(Ammo_Incendiary, "CCB.Ammo.Incendiary");
	UE_DEFINE_GAMEPLAY_TAG(Ammo_Subsonic, "CCB.Ammo.Subsonic");

	// Opaque Payload Tags
	UE_DEFINE_GAMEPLAY_TAG(Payload_Incendiary, "CCB.Payload.Incendiary");
	UE_DEFINE_GAMEPLAY_TAG(Payload_Toxic, "CCB.Payload.Toxic");

	// Attachment Failures
	UE_DEFINE_GAMEPLAY_TAG(Failure_AttachmentIncompatible, "CCB.Failure.AttachmentIncompatible");
	UE_DEFINE_GAMEPLAY_TAG(Failure_SlotUnsupported, "CCB.Failure.SlotUnsupported");
	UE_DEFINE_GAMEPLAY_TAG(Failure_ActionRestricted, "CCB.Failure.ActionRestricted");

	// Use Actions (Bandage, Medkit, Armor, Defibrillator, Generic)
	UE_DEFINE_GAMEPLAY_TAG(Action_Use_Bandage, "Action.Use.Bandage");
	UE_DEFINE_GAMEPLAY_TAG(Action_Use_Medkit, "Action.Use.Medkit");
	UE_DEFINE_GAMEPLAY_TAG(Action_Use_ArmorPlate, "Action.Use.ArmorPlate");
	UE_DEFINE_GAMEPLAY_TAG(Action_Use_Defibrillator, "Action.Use.Defibrillator");
	UE_DEFINE_GAMEPLAY_TAG(Action_Use_Generic, "Action.Use.Generic");

	// Equipment Slots
	UE_DEFINE_GAMEPLAY_TAG(Slot_Primary, "CoreCombat.Slot.Primary");
	UE_DEFINE_GAMEPLAY_TAG(Slot_Secondary, "CoreCombat.Slot.Secondary");
	UE_DEFINE_GAMEPLAY_TAG(Slot_Melee, "CoreCombat.Slot.Melee");
	UE_DEFINE_GAMEPLAY_TAG(Slot_Gadget, "CoreCombat.Slot.Gadget");

	UE_DEFINE_GAMEPLAY_TAG(Target_Player, "CCB.Target.Player");
	UE_DEFINE_GAMEPLAY_TAG(Target_AI, "CCB.Target.AI");
	UE_DEFINE_GAMEPLAY_TAG(Deployable_Claymore, "CoreCombat.Deployable.Claymore");
	UE_DEFINE_GAMEPLAY_TAG(Weapon_Melee, "CoreCombat.Weapon.Melee");

	bool IsHeadHitRegion(const FGameplayTag& Tag)
	{
		if (!Tag.IsValid()) return false;
		return Tag.MatchesTag(HitRegion_Head)
			|| Tag.MatchesTag(CCB_CoreTags::Zone_Head)
			|| Tag.MatchesTag(CCB_CoreTags::Damage_Zone_Head);
	}
}
