// Copyright @Cooker Dev

#include "Modules/MGC_ShooterSettingSection.h"

#include "Data/MGC_ShooterWeaponDef.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

void UMGC_ShooterSettingSection::BuildCatalogStats(TArray<FMGC_ShooterWeaponStats>& OutStats) const
{
	OutStats.Reset();
	for (const TObjectPtr<UMGC_ShooterWeaponDef>& Def : WeaponCatalog)
	{
		if (Def) OutStats.Add(Def->Stats);
	}
}

TArray<FMGC_ShooterWeaponStats> UMGC_ShooterSettingSection::MakeDefaultCatalogStats()
{
	TArray<FMGC_ShooterWeaponStats> Catalog;

	FMGC_ShooterWeaponStats Rifle;
	Rifle.WeaponId = TEXT("rifle");
	Rifle.DisplayName = NSLOCTEXT("MGC", "WeaponRifle", "步枪");
	Rifle.Delivery = EMGC_ShooterDelivery::Hitscan;
	Rifle.FireMode = EMGC_ShooterFireMode::Auto;
	Rifle.Rpm = 600.f;
	Rifle.Damage = 18.f;
	Rifle.HeadMul = 1.5f;
	Rifle.MaxRange = 6000.f;
	Rifle.FalloffStart = 1500.f;
	Rifle.MagSize = 30;
	Rifle.ReserveMags = 3;
	Rifle.ReloadSeconds = 2.f;
	Catalog.Add(Rifle);

	FMGC_ShooterWeaponStats Pistol;
	Pistol.WeaponId = TEXT("pistol");
	Pistol.DisplayName = NSLOCTEXT("MGC", "WeaponPistol", "手枪");
	Pistol.FireMode = EMGC_ShooterFireMode::Semi;
	Pistol.Rpm = 400.f;
	Pistol.Damage = 16.f;
	Pistol.MagSize = 12;
	Pistol.ReserveMags = 3;
	Pistol.ReloadSeconds = 1.1f;
	Catalog.Add(Pistol);

	FMGC_ShooterWeaponStats Lmg;
	Lmg.WeaponId = TEXT("lmg");
	Lmg.DisplayName = NSLOCTEXT("MGC", "WeaponLmg", "重机枪");
	Lmg.bHeavy = true;
	Lmg.Rpm = 750.f;
	Lmg.Damage = 14.f;
	Lmg.HeadMul = 1.2f;
	Lmg.SpinUpSeconds = 0.6f;
	Lmg.MoveSpeedMul = 0.75f;
	Lmg.MagSize = 100;
	Lmg.ReserveMags = 1;
	Lmg.ReloadSeconds = 5.f;
	Lmg.BloomPerShotDeg = 0.15f;
	Lmg.MaxBloomDeg = 3.f;
	Catalog.Add(Lmg);

	FMGC_ShooterWeaponStats Shotgun;
	Shotgun.WeaponId = TEXT("shotgun");
	Shotgun.DisplayName = NSLOCTEXT("MGC", "WeaponShotgun", "霰弹枪");
	Shotgun.FireMode = EMGC_ShooterFireMode::Semi;
	Shotgun.Rpm = 70.f;
	Shotgun.Pellets = 10;
	Shotgun.BaseSpreadDeg = 5.f;
	Shotgun.Damage = 11.f;
	Shotgun.HeadMul = 1.f;
	Shotgun.MaxRange = 2000.f;
	Shotgun.FalloffStart = 300.f;
	Shotgun.MinFalloffMul = 0.15f;
	Shotgun.MagSize = 6;
	Shotgun.ReserveMags = 4;
	Shotgun.ReloadSeconds = 0.45f;
	Shotgun.bReloadPerShell = true;
	Catalog.Add(Shotgun);

	FMGC_ShooterWeaponStats Sniper;
	Sniper.WeaponId = TEXT("sniper");
	Sniper.DisplayName = NSLOCTEXT("MGC", "WeaponSniper", "狙击枪");
	Sniper.bHeavy = true;
	Sniper.FireMode = EMGC_ShooterFireMode::Semi; // 与武器 DA 资产一致（栓动）：默认 Auto 会让 42RPM 狙击按住连发
	Sniper.Rpm = 42.f;
	Sniper.Damage = 80.f;
	Sniper.HeadMul = 2.f;
	Sniper.MaxRange = 12000.f;
	Sniper.FalloffStart = 6000.f;
	Sniper.MinFalloffMul = 0.9f;
	Sniper.BaseSpreadDeg = 4.f;      // 未开镜散布极大
	Sniper.AdsSpreadMul = 0.05f;     // 开镜后极准
	Sniper.MoveSpeedMul = 0.9f;
	Sniper.MagSize = 5;
	Sniper.ReloadSeconds = 3.2f;
	Catalog.Add(Sniper);

	FMGC_ShooterWeaponStats Rpg;
	Rpg.WeaponId = TEXT("rpg");
	Rpg.DisplayName = NSLOCTEXT("MGC", "WeaponRpg", "RPG");
	Rpg.bHeavy = true;
	Rpg.Delivery = EMGC_ShooterDelivery::Projectile;
	Rpg.FireMode = EMGC_ShooterFireMode::Semi;
	Rpg.Rpm = 16.f;
	Rpg.Damage = 110.f;
	Rpg.MoveSpeedMul = 0.85f;
	Rpg.ProjectileSpeed = 3500.f;
	Rpg.ArmDistance = 200.f;
	Rpg.ExplosionRadius = 350.f;
	Rpg.SplashEdgeMul = 0.3f;
	Rpg.SelfDamageMul = 0.5f;
	Rpg.MagSize = 1;
	Rpg.ReserveMags = 3;
	Rpg.ReloadSeconds = 3.8f;
	Catalog.Add(Rpg);

	return Catalog;
}

#if WITH_EDITOR
UMGC_ShooterSettingSection* UMGC_ShooterSettingSection::MakeDefaultForEditor(UObject* Outer, const FString& SettingsDir)
{
	UMGC_ShooterSettingSection* Section = NewObject<UMGC_ShooterSettingSection>(Outer);

	// 武器资产名后缀（与 WeaponId 一一对应）
	const TArray<TPair<FName, FString>> Suffixes = {
		{TEXT("pistol"), TEXT("Pistol")},
		{TEXT("rifle"), TEXT("Rifle")},
		{TEXT("lmg"), TEXT("LMG")},
		{TEXT("shotgun"), TEXT("Shotgun")},
		{TEXT("sniper"), TEXT("Sniper")},
		{TEXT("rpg"), TEXT("RPG")},
	};

	TArray<FMGC_ShooterWeaponStats> Defaults = MakeDefaultCatalogStats();
	for (const FMGC_ShooterWeaponStats& Stats : Defaults)
	{
		const TPair<FName, FString>* Found = Suffixes.FindByPredicate([&Stats](const TPair<FName, FString>& Pair)
		{
			return Pair.Key == Stats.WeaponId;
		});
		if (!Found) continue;

		const FString AssetName = TEXT("DA_MGC_Shooter_") + Found->Value;
		const FString PackagePath = SettingsDir / AssetName;

		UMGC_ShooterWeaponDef* Def = LoadObject<UMGC_ShooterWeaponDef>(nullptr, *(PackagePath + TEXT(".") + AssetName));
		if (!Def)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Def = NewObject<UMGC_ShooterWeaponDef>(Package, FName(*AssetName), RF_Public | RF_Standalone);
			Def->Stats = Stats;
			Def->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Def);
		}
		Section->WeaponCatalog.Add(Def);
	}
	return Section;
}
#endif
