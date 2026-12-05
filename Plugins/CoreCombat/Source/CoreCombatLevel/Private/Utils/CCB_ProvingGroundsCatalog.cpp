// Copyright Cooker Game. All Rights Reserved.

#include "Utils/CCB_ProvingGroundsCatalog.h"
#include "Misc/PackageName.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Types/CCB_StatTypes.h"
#include "Types/CCB_Tags.h"
#include "Modules/CCB_BuiltinModules.h"
#include "UObject/Package.h"

bool FCCB_ProvingGroundsCatalog::bInitialized = false;
TArray<FCCB_WeaponCatalogEntry> FCCB_ProvingGroundsCatalog::WeaponEntries;
TArray<TObjectPtr<UCCB_AttachmentDefinition>> FCCB_ProvingGroundsCatalog::AttachmentEntries;
TArray<TPair<FGameplayTag, FText>> FCCB_ProvingGroundsCatalog::SlotDefinitions;
TArray<TStrongObjectPtr<UObject>> FCCB_ProvingGroundsCatalog::OwnedTransientObjects;

void FCCB_ProvingGroundsCatalog::Shutdown()
{
	WeaponEntries.Reset();
	AttachmentEntries.Reset();
	SlotDefinitions.Reset();
	for (TStrongObjectPtr<UObject>& StrongObj : OwnedTransientObjects)
	{
		if (UObject* Obj = StrongObj.Get())
		{
			Obj->ClearFlags(RF_Standalone | RF_MarkAsRootSet);
			Obj->RemoveFromRoot();
		}
	}
	OwnedTransientObjects.Reset();
	bInitialized = false;
}

void FCCB_ProvingGroundsCatalog::EnsureInitialized()
{
	if (bInitialized) return;
	bInitialized = true;

	auto RetainTransient = [](UObject* Obj)
	{
		if (!Obj) return;
		Obj->ClearFlags(RF_Standalone | RF_MarkAsRootSet);
		Obj->SetFlags(RF_Transient);
		OwnedTransientObjects.Emplace(Obj);
	};

	// 1. 定义 6 大标准枪匠槽位
	SlotDefinitions = {
		{ CCB_Tags::Attachment_Slot_Optic,       FText::FromString(TEXT("瞄具 (Optic)")) },
		{ CCB_Tags::Attachment_Slot_Muzzle,      FText::FromString(TEXT("枪口 (Muzzle)")) },
		{ CCB_Tags::Attachment_Slot_Magazine,    FText::FromString(TEXT("弹匣 (Magazine)")) },
		{ CCB_Tags::Attachment_Slot_Underbarrel, FText::FromString(TEXT("下挂 (Underbarrel)")) },
		{ CCB_Tags::Attachment_Slot_Barrel,      FText::FromString(TEXT("枪管 (Barrel)")) },
		{ CCB_Tags::Attachment_Slot_Stock,       FText::FromString(TEXT("枪托 (Stock)")) }
	};

	// 2. 注册全部武器资产并挂载标定级 COD FeelProfile（一律克隆至 Transient 包，绝不原地污染磁盘资产或创建 RF_Standalone 脏包）
	auto ResolveFeelAssetNameForWeapon = [](const UCCB_WeaponDefinition* Def) -> FName
	{
		if (!Def) return TEXT("DA_CCB_Feel_AssaultRifle");
		const FGameplayTag& Tag = Def->WeaponTag;
		if (Tag.MatchesTag(CCB_Tags::Weapon_SubmachineGun))   return TEXT("DA_CCB_Feel_SubmachineGun");
		if (Tag.MatchesTag(CCB_Tags::Weapon_HeavyMachineGun)) return TEXT("DA_CCB_Feel_HeavyMachineGun");
		if (Tag.MatchesTag(CCB_Tags::Weapon_Pistol) || Tag.MatchesTag(CCB_Tags::Weapon_LightPistol)) return TEXT("DA_CCB_Feel_Pistol");
		if (Tag.MatchesTag(CCB_Tags::Weapon_Shotgun))         return TEXT("DA_CCB_Feel_Shotgun");
		if (Tag.MatchesTag(CCB_Tags::Weapon_SniperRifle))     return TEXT("DA_CCB_Feel_SniperRifle");
		if (Tag.MatchesTag(CCB_Tags::Weapon_RocketLauncher))  return TEXT("DA_CCB_Feel_RocketLauncher");
		if (Tag.MatchesTag(CCB_Tags::Weapon_FryingPan) || Tag.MatchesTag(CCB_Tags::Weapon_Torch)
			|| Tag.MatchesTag(CCB_Tags::Weapon_Unarmed) || Tag.MatchesTag(CCB_Tags::Weapon_Thrown))
		{
			return TEXT("DA_CCB_Feel_Melee");
		}
		return TEXT("DA_CCB_Feel_AssaultRifle");
	};

	auto BindCalibratedFeelProfile = [&ResolveFeelAssetNameForWeapon, &RetainTransient](UCCB_WeaponDefinition* Def)
	{
		if (!Def || Def->FeelProfileOverride) return;
		const FName FeelAssetName = ResolveFeelAssetNameForWeapon(Def);
		const FString PkgPath = FString::Printf(TEXT("/CoreCombat/Data/FeelProfiles/%s"), *FeelAssetName.ToString());
		const FString ObjPath = FString::Printf(TEXT("%s.%s"), *PkgPath, *FeelAssetName.ToString());
		if (FPackageName::DoesPackageExist(PkgPath))
		{
			if (UCCB_FeelProfile* DiskFeel = LoadObject<UCCB_FeelProfile>(nullptr, *ObjPath))
			{
				OwnedTransientObjects.Emplace(DiskFeel);
				Def->FeelProfileOverride = DiskFeel;
				return;
			}
		}
		UCCB_FeelProfile* RuntimeFeel = FindObject<UCCB_FeelProfile>(GetTransientPackage(), *FeelAssetName.ToString());
		if (!RuntimeFeel)
		{
			RuntimeFeel = NewObject<UCCB_FeelProfile>(GetTransientPackage(), FeelAssetName, RF_Public | RF_Transient);
			RuntimeFeel->ApplyCaliberDefaults(Def->WeaponTag);
		}
		RetainTransient(RuntimeFeel);
		Def->FeelProfileOverride = RuntimeFeel;
	};

	auto CloneWeaponToTransient = [&RetainTransient](UCCB_WeaponDefinition* DiskDef) -> UCCB_WeaponDefinition*
	{
		if (!DiskDef) return nullptr;
		const FName WeaponName = DiskDef->GetFName();
		if (UObject* ExistingObj = StaticFindObjectFast(UObject::StaticClass(), GetTransientPackage(), WeaponName))
		{
			ExistingObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}
		UCCB_WeaponDefinition* Clone = DuplicateObject<UCCB_WeaponDefinition>(DiskDef, GetTransientPackage(), WeaponName);
		if (!Clone) return nullptr;
		RetainTransient(Clone);

		// 独立克隆外置 Archetype，防止对 SupportedFireModes / SupportedAttachmentSlots 的补齐污染磁盘资产
		if (Clone->Archetype && Clone->Archetype->GetOuter() != Clone)
		{
			UCCB_WeaponArchetype* ArchetypeClone = DuplicateObject<UCCB_WeaponArchetype>(Clone->Archetype, GetTransientPackage());
			if (ArchetypeClone)
			{
				RetainTransient(ArchetypeClone);
				Clone->Archetype = ArchetypeClone;
			}
		}

		// 独立克隆外置 AttackDefinition，防止原地修改磁盘攻击定义
		for (FCCB_AttackBinding& Binding : Clone->AttackBindings)
		{
			if (Binding.AttackDefinition && Binding.AttackDefinition->GetOuter() != Clone)
			{
				UCCB_AttackDefinition* AttackClone = DuplicateObject<UCCB_AttackDefinition>(Binding.AttackDefinition, Clone);
				if (AttackClone)
				{
					AttackClone->ClearFlags(RF_Standalone | RF_MarkAsRootSet);
					AttackClone->SetFlags(RF_Transient);
					Binding.AttackDefinition = AttackClone;
				}
			}
			if (Binding.AimedAttackDefinition && Binding.AimedAttackDefinition->GetOuter() != Clone)
			{
				UCCB_AttackDefinition* AimedClone = DuplicateObject<UCCB_AttackDefinition>(Binding.AimedAttackDefinition, Clone);
				if (AimedClone)
				{
					AimedClone->ClearFlags(RF_Standalone | RF_MarkAsRootSet);
					AimedClone->SetFlags(RF_Transient);
					Binding.AimedAttackDefinition = AimedClone;
				}
			}
		}
		return Clone;
	};

	auto RegisterWeaponAsset = [&BindCalibratedFeelProfile, &CloneWeaponToTransient](const TCHAR* Path, FName CatGroup, const TCHAR* CatTitle, const TCHAR* Name, const TCHAR* Desc)
	{
		UCCB_WeaponDefinition* DiskDef = LoadObject<UCCB_WeaponDefinition>(nullptr, Path);
		if (!DiskDef) return;

		UCCB_WeaponDefinition* Def = CloneWeaponToTransient(DiskDef);
		if (!Def) return;

		BindCalibratedFeelProfile(Def);
		for (FCCB_AttackBinding& Binding : Def->AttackBindings)
		{
			UCCB_AttackDefinition* AttacksToCheck[] = { Binding.AttackDefinition, Binding.AimedAttackDefinition };
			for (UCCB_AttackDefinition* Attack : AttacksToCheck)
			{
				if (!Attack) continue;
				if (!Attack->AttackTag.IsValid())
				{
					Attack->AttackTag = Cast<UCCB_ProjectileTargetingModule>(Attack->TargetingModule)
						? CCB_Tags::Attack_Projectile_Throw
						: CCB_Tags::Attack_Hitscan_Automatic;
				}
				bool bHasRecoilMod = false;
				for (UCCB_PresentationModuleBase* PresMod : Attack->PresentationModules)
				{
					if (UCCB_CameraRecoilPresentationModule* RecoilMod = Cast<UCCB_CameraRecoilPresentationModule>(PresMod))
					{
						bHasRecoilMod = true;
						RecoilMod->bRecoverViewRotation = true;
						RecoilMod->RecoveryDelaySeconds = FMath::Max(RecoilMod->RecoveryDelaySeconds, 0.22f);
					}
				}
				if (!bHasRecoilMod && CatGroup != TEXT("Melee"))
				{
					UCCB_CameraRecoilPresentationModule* NewRecoil = NewObject<UCCB_CameraRecoilPresentationModule>(Attack);
					NewRecoil->bRecoverViewRotation = true;
					NewRecoil->RecoveryDelaySeconds = 0.22f;
					Attack->PresentationModules.Add(NewRecoil);
				}
			}
		}
		FCCB_WeaponCatalogEntry Entry;
		Entry.CategoryGroup = CatGroup;
		Entry.CategoryTitle = FText::FromString(CatTitle);
		Entry.DisplayName = FText::FromString(Name);
		Entry.Description = FText::FromString(Desc);
		Entry.WeaponDef = Def;
		WeaponEntries.Add(Entry);
	};

	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_AssaultRifle.DA_CCB_AssaultRifle"), TEXT("Firearm"), TEXT("步枪/自动武器"), TEXT("突击步枪 (Assault Rifle)"), TEXT("全自动/半自动主力步枪，均衡的中远距离压枪与瞄准表现"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_SubmachineGun.DA_CCB_SubmachineGun"), TEXT("Firearm"), TEXT("步枪/自动武器"), TEXT("冲锋枪 (SMG)"), TEXT("高射速近距离压制冲锋枪，高机动与快速跑射转换"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_HeavyMachineGun.DA_CCB_HeavyMachineGun"), TEXT("Firearm"), TEXT("步枪/自动武器"), TEXT("重机枪 (HMG)"), TEXT("SpinUp 预热旋转 + 持续射击过热锁定机制"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Pistol.DA_CCB_Pistol"), TEXT("Firearm"), TEXT("步枪/自动武器"), TEXT("战术手枪 (Pistol)"), TEXT("高机动副手手枪，支持快速换弹与精准单发点射"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_LightPistol.DA_CCB_LightPistol"), TEXT("Firearm"), TEXT("步枪/自动武器"), TEXT("轻型手枪 (Light Pistol)"), TEXT("极速切枪与换弹的轻量副手，倒地白名单可用武器"));

	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Shotgun.DA_CCB_Shotgun"), TEXT("ShotgunSniper"), TEXT("霰弹/狙击"), TEXT("泵动式霰弹枪 (Shotgun)"), TEXT("多弹丸散射合并结算，支持单发逐颗装填 (Per-Round)"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_SniperRifle.DA_CCB_SniperRifle"), TEXT("ShotgunSniper"), TEXT("霰弹/狙击"), TEXT("高精狙击步枪 (Sniper)"), TEXT("高穿透高倍镜，支持 [左Alt] 屏息稳定与远距一击必杀"));

	// 程序化物理弹道步枪 (Ballistic Rifle) — 一律在 GetTransientPackage() 创建，严禁污染 /CoreCombat/Data/ 包目录
	{
		const FName BallisticName(TEXT("DA_CCB_BallisticRifle"));
		UCCB_WeaponDefinition* BallisticRifle = nullptr;
		if (FPackageName::DoesPackageExist(TEXT("/CoreCombat/Data/Weapons/DA_CCB_BallisticRifle")))
		{
			if (UCCB_WeaponDefinition* DiskBallistic = LoadObject<UCCB_WeaponDefinition>(nullptr, TEXT("/CoreCombat/Data/Weapons/DA_CCB_BallisticRifle.DA_CCB_BallisticRifle")))
			{
				BallisticRifle = CloneWeaponToTransient(DiskBallistic);
			}
		}
		if (!BallisticRifle)
		{
			if (UObject* ExistingObj = StaticFindObjectFast(UObject::StaticClass(), GetTransientPackage(), BallisticName))
			{
				ExistingObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			}
			BallisticRifle = NewObject<UCCB_WeaponDefinition>(GetTransientPackage(), BallisticName, RF_Public | RF_Transient);
			RetainTransient(BallisticRifle);
		}
		if (BallisticRifle && BallisticRifle->AttackBindings.Num() == 0)
		{
			UCCB_WeaponDefinition* BaseRifle = FindWeaponByName(FName(TEXT("DA_CCB_AssaultRifle")));
			if (BaseRifle)
			{
				BallisticRifle->WeaponTag = BaseRifle->WeaponTag;
				BallisticRifle->Archetype = BaseRifle->Archetype;
				BallisticRifle->DisplayName = FText::FromString(TEXT("物理弹道步枪 (450m/s)"));
				BallisticRifle->WorldStaticMesh = BaseRifle->WorldStaticMesh;
				BallisticRifle->WorldSkeletalMesh = BaseRifle->WorldSkeletalMesh;
				BallisticRifle->HandlingConfiguration = BaseRifle->HandlingConfiguration;
				BallisticRifle->AimConfiguration = BaseRifle->AimConfiguration;
			}
			UCCB_AttackDefinition* BallisticAttack = NewObject<UCCB_AttackDefinition>(BallisticRifle, TEXT("AD_BallisticRifle_Primary"), RF_Public | RF_Transient);
			BallisticAttack->AttackTag = CCB_Tags::Attack_Hitscan_Automatic;
			BallisticAttack->BaseDamage = 45.0f;
			BallisticAttack->CooldownSeconds = 0.15f;
			BallisticAttack->bSupportsHeldInput = true;

			if (BaseRifle && BaseRifle->AttackBindings.Num() > 0 && BaseRifle->AttackBindings[0].AttackDefinition)
			{
				UCCB_AttackDefinition* BaseAttack = BaseRifle->AttackBindings[0].AttackDefinition;
				BallisticAttack->PresentationModules = BaseAttack->PresentationModules;
				BallisticAttack->ImpactPresentationModules = BaseAttack->ImpactPresentationModules;
				BallisticAttack->EffectModules = BaseAttack->EffectModules;
				BallisticAttack->CostModules = BaseAttack->CostModules;
				BallisticAttack->ValidationModules = BaseAttack->ValidationModules;
			}

			UCCB_BallisticTargetingModule* Targeting = NewObject<UCCB_BallisticTargetingModule>(BallisticAttack, TEXT("TM_BallisticRifle"), RF_Public | RF_Transient);
			Targeting->BulletConfig.MuzzleVelocity = 45000.0f;
			Targeting->BulletConfig.GravityScale = 1.0f;
			Targeting->BulletConfig.DragCoefficient = 0.0001f;
			Targeting->BulletConfig.MaxPenetrationCount = 2;
			Targeting->bDrawDebugTrajectory = true;
			BallisticAttack->TargetingModule = Targeting;

			FCCB_AttackBinding Binding;
			Binding.InputTag = CCB_Tags::Input_Primary;
			Binding.AttackDefinition = BallisticAttack;
			BallisticRifle->AttackBindings = { Binding };
		}
		if (BallisticRifle)
		{
			BindCalibratedFeelProfile(BallisticRifle);
			FCCB_WeaponCatalogEntry Entry;
			Entry.CategoryGroup = TEXT("ShotgunSniper");
			Entry.CategoryTitle = FText::FromString(TEXT("霰弹/狙击"));
			Entry.DisplayName = FText::FromString(TEXT("物理弹道步枪 (450m/s)"));
			Entry.Description = FText::FromString(TEXT("有限弹速(450m/s) + 重力抛物线下坠 + 空气阻力与延迟追赶"));
			Entry.WeaponDef = BallisticRifle;
			WeaponEntries.Add(Entry);
		}
	}

	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_RocketLauncher.DA_CCB_RocketLauncher"), TEXT("HeavyThrown"), TEXT("重武/投掷"), TEXT("火箭发射器 (RPG)"), TEXT("实体飞行弹体 + 爆炸半径衰减 + 多采样视线遮挡判定"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_ThrowingKnife.DA_CCB_ThrowingKnife"), TEXT("HeavyThrown"), TEXT("重武/投掷"), TEXT("投掷飞刀 (Throwing Knife)"), TEXT("客户端预测镜像 + 服务端权威落点对账 + 命中可回收"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_ThrowingPlate.DA_CCB_ThrowingPlate"), TEXT("HeavyThrown"), TEXT("重武/投掷"), TEXT("投掷餐盘 (Throwing Plate)"), TEXT("自旋投掷物弹道与移动速度继承验证"));

	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_FryingPan.DA_CCB_FryingPan"), TEXT("Melee"), TEXT("近战武器"), TEXT("战术平底锅 (Frying Pan)"), TEXT("重型近战武器，支持微步防穿透挥砍、格挡减伤与完美招架"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Torch.DA_CCB_Torch"), TEXT("Melee"), TEXT("近战武器"), TEXT("近战火把 (Torch)"), TEXT("近战挥击与 30° 火焰锥形范围判定"));
	RegisterWeaponAsset(TEXT("/CoreCombat/Data/Weapons/DA_CCB_Unarmed.DA_CCB_Unarmed"), TEXT("Melee"), TEXT("近战武器"), TEXT("徒手格斗 (Unarmed)"), TEXT("快速拳击连段与受击方向测试"));

	// 3. 注册全槽位枪匠配件（统一在 GetTransientPackage() 创建或克隆，绝不修改磁盘包、绝不创建 RF_Standalone 脏包）
	auto EnsureAttachment = [&RetainTransient](const FName& AssetName, const FGameplayTag& SlotTag, const TCHAR* DisplayStr, auto Configurator)
	{
		if (UObject* ExistingObj = StaticFindObjectFast(UObject::StaticClass(), GetTransientPackage(), AssetName))
		{
			ExistingObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		}

		UCCB_AttachmentDefinition* Def = nullptr;
		const FString PkgPath = FString::Printf(TEXT("/CoreCombat/Data/Attachments/%s"), *AssetName.ToString());
		const FString ObjPath = FString::Printf(TEXT("%s.%s"), *PkgPath, *AssetName.ToString());
		if (FPackageName::DoesPackageExist(PkgPath))
		{
			if (UCCB_AttachmentDefinition* DiskDef = LoadObject<UCCB_AttachmentDefinition>(nullptr, *ObjPath))
			{
				Def = DuplicateObject<UCCB_AttachmentDefinition>(DiskDef, GetTransientPackage(), AssetName);
			}
		}
		if (!Def)
		{
			Def = NewObject<UCCB_AttachmentDefinition>(GetTransientPackage(), AssetName, RF_Public | RF_Transient);
		}
		if (!Def) return;

		RetainTransient(Def);
		Def->SlotTag = SlotTag;
		Def->AttachmentTag = SlotTag;
		Def->DisplayName = FText::FromString(DisplayStr);
		Def->StatModifiers.Reset();
		Configurator(Def);
		AttachmentEntries.AddUnique(Def);
	};

	// --- 弹匣槽 (Magazine) ---
	EnsureAttachment(TEXT("DA_CCB_ExtMag"), CCB_Tags::Attachment_Slot_Magazine, TEXT("扩容弹匣 (+15发 / 换弹+50%)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->MagazineData.MagazineCapacityDelta = 15;
			FCCB_StatModifier Mod;
			Mod.Key = ECCB_StatKey::Handling_ReloadSpeed;
			Mod.Op = ECCB_StatModifierOp::AddPct;
			Mod.Value = 0.5f;
			D->StatModifiers.Add(Mod);
		});

	EnsureAttachment(TEXT("DA_CCB_FastMag"), CCB_Tags::Attachment_Slot_Magazine, TEXT("战术快拔弹匣 (-5发 / 换弹+80%)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->MagazineData.MagazineCapacityDelta = -5;
			FCCB_StatModifier Mod;
			Mod.Key = ECCB_StatKey::Handling_ReloadSpeed;
			Mod.Op = ECCB_StatModifierOp::AddPct;
			Mod.Value = 0.8f;
			D->StatModifiers.Add(Mod);
		});

	// --- 瞄具槽 (Optic) ---
	EnsureAttachment(TEXT("DA_CCB_ACOG4x"), CCB_Tags::Attachment_Slot_Optic, TEXT("4x ACOG 光学瞄具 (FOV 16.25°)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->OpticData.Magnification = 4.0f;
			D->OpticData.TargetFieldOfViewDegrees = 16.25f;
		});

	EnsureAttachment(TEXT("DA_CCB_RedDot"), CCB_Tags::Attachment_Slot_Optic, TEXT("全息红点镜 (1.25x / 开镜速度+25%)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->OpticData.Magnification = 1.25f;
			D->OpticData.TargetFieldOfViewDegrees = 52.0f;
			FCCB_StatModifier Mod;
			Mod.Key = ECCB_StatKey::Handling_AdsSpeed;
			Mod.Op = ECCB_StatModifierOp::AddPct;
			Mod.Value = 0.25f;
			D->StatModifiers.Add(Mod);
		});

	// --- 枪口槽 (Muzzle) ---
	EnsureAttachment(TEXT("DA_CCB_Silencer"), CCB_Tags::Attachment_Slot_Muzzle, TEXT("战术消音器 (消音隐蔽 / 散布微调)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->MuzzleData.bIsSuppressed = true;
			D->MuzzleData.bSuppressMuzzleFlash = true;

			FCCB_StatModifier AdsSpreadMod;
			AdsSpreadMod.Key = ECCB_StatKey::Spread_Ads;
			AdsSpreadMod.Op = ECCB_StatModifierOp::Mul;
			AdsSpreadMod.Value = 0.90f;
			D->StatModifiers.Add(AdsSpreadMod);

			FCCB_StatModifier HipSpreadMod;
			HipSpreadMod.Key = ECCB_StatKey::Spread_Hip;
			HipSpreadMod.Op = ECCB_StatModifierOp::Mul;
			HipSpreadMod.Value = 0.90f;
			D->StatModifiers.Add(HipSpreadMod);
		});

	EnsureAttachment(TEXT("DA_CCB_Compensator"), CCB_Tags::Attachment_Slot_Muzzle, TEXT("制退补偿器 (后坐抑制 / 散布优化)"),
		[](UCCB_AttachmentDefinition* D)
		{
			D->MuzzleData.bIsSuppressed = false;

			FCCB_StatModifier VertRecoilMod;
			VertRecoilMod.Key = ECCB_StatKey::Recoil_Vertical;
			VertRecoilMod.Op = ECCB_StatModifierOp::Mul;
			VertRecoilMod.Value = 0.75f;
			D->StatModifiers.Add(VertRecoilMod);

			FCCB_StatModifier HorizRecoilMod;
			HorizRecoilMod.Key = ECCB_StatKey::Recoil_Horizontal;
			HorizRecoilMod.Op = ECCB_StatModifierOp::Mul;
			HorizRecoilMod.Value = 0.85f;
			D->StatModifiers.Add(HorizRecoilMod);

			FCCB_StatModifier AdsSpreadMod;
			AdsSpreadMod.Key = ECCB_StatKey::Spread_Ads;
			AdsSpreadMod.Op = ECCB_StatModifierOp::Mul;
			AdsSpreadMod.Value = 0.85f;
			D->StatModifiers.Add(AdsSpreadMod);

			FCCB_StatModifier HipSpreadMod;
			HipSpreadMod.Key = ECCB_StatKey::Spread_Hip;
			HipSpreadMod.Op = ECCB_StatModifierOp::Mul;
			HipSpreadMod.Value = 0.85f;
			D->StatModifiers.Add(HipSpreadMod);
		});

	// --- 下挂槽 (Underbarrel) ---
	EnsureAttachment(TEXT("DA_CCB_Foregrip"), CCB_Tags::Attachment_Slot_Underbarrel, TEXT("轻量前握把 (后坐优化 / 散布抑制)"),
		[](UCCB_AttachmentDefinition* D)
		{
			FCCB_StatModifier HorizRecoilMod;
			HorizRecoilMod.Key = ECCB_StatKey::Recoil_Horizontal;
			HorizRecoilMod.Op = ECCB_StatModifierOp::Mul;
			HorizRecoilMod.Value = 0.70f;
			D->StatModifiers.Add(HorizRecoilMod);

			FCCB_StatModifier VertRecoilMod;
			VertRecoilMod.Key = ECCB_StatKey::Recoil_Vertical;
			VertRecoilMod.Op = ECCB_StatModifierOp::Mul;
			VertRecoilMod.Value = 0.82f;
			D->StatModifiers.Add(VertRecoilMod);

			FCCB_StatModifier AdsSpreadMod;
			AdsSpreadMod.Key = ECCB_StatKey::Spread_Ads;
			AdsSpreadMod.Op = ECCB_StatModifierOp::Mul;
			AdsSpreadMod.Value = 0.88f;
			D->StatModifiers.Add(AdsSpreadMod);

			FCCB_StatModifier HipSpreadMod;
			HipSpreadMod.Key = ECCB_StatKey::Spread_Hip;
			HipSpreadMod.Op = ECCB_StatModifierOp::Mul;
			HipSpreadMod.Value = 0.82f;
			D->StatModifiers.Add(HipSpreadMod);
		});

	// --- 枪管槽 (Barrel) ---
	EnsureAttachment(TEXT("DA_CCB_HeavyBarrel"), CCB_Tags::Attachment_Slot_Barrel, TEXT("重型精密枪管 (散布优化 / 垂直后坐优化)"),
		[](UCCB_AttachmentDefinition* D)
		{
			FCCB_StatModifier AdsSpreadMod;
			AdsSpreadMod.Key = ECCB_StatKey::Spread_Ads;
			AdsSpreadMod.Op = ECCB_StatModifierOp::Mul;
			AdsSpreadMod.Value = 0.65f;
			D->StatModifiers.Add(AdsSpreadMod);

			FCCB_StatModifier HipSpreadMod;
			HipSpreadMod.Key = ECCB_StatKey::Spread_Hip;
			HipSpreadMod.Op = ECCB_StatModifierOp::Mul;
			HipSpreadMod.Value = 0.78f;
			D->StatModifiers.Add(HipSpreadMod);

			FCCB_StatModifier VertRecoilMod;
			VertRecoilMod.Key = ECCB_StatKey::Recoil_Vertical;
			VertRecoilMod.Op = ECCB_StatModifierOp::Mul;
			VertRecoilMod.Value = 0.88f;
			D->StatModifiers.Add(VertRecoilMod);
		});

	// --- 枪托槽 (Stock) ---
	EnsureAttachment(TEXT("DA_CCB_SkeletonStock"), CCB_Tags::Attachment_Slot_Stock, TEXT("轻量镂空枪托 (开镜移速+25% / 腰射移速+10%)"),
		[](UCCB_AttachmentDefinition* D)
		{
			FCCB_StatModifier AdsMoveMod;
			AdsMoveMod.Key = ECCB_StatKey::Move_AdsSpeedMult;
			AdsMoveMod.Op = ECCB_StatModifierOp::AddPct;
			AdsMoveMod.Value = 0.25f;
			D->StatModifiers.Add(AdsMoveMod);

			FCCB_StatModifier HipMoveMod;
			HipMoveMod.Key = ECCB_StatKey::Move_HipSpeedMult;
			HipMoveMod.Op = ECCB_StatModifierOp::AddPct;
			HipMoveMod.Value = 0.10f;
			D->StatModifiers.Add(HipMoveMod);
		});

	// 4. 武器多模式开火、火箭筒范围与近战重击补齐增强
	for (FCCB_WeaponCatalogEntry& Entry : WeaponEntries)
	{
		UCCB_WeaponDefinition* Def = Entry.WeaponDef;
		if (!Def) continue;

		// 4.1 枪械开火模式补齐 (Auto / Burst / Semi)
		if (Def->Archetype && Entry.CategoryGroup == TEXT("Firearm"))
		{
			if (!Def->Archetype->SupportedFireModes.Contains(CCB_Tags::FireMode_Auto)) Def->Archetype->SupportedFireModes.Add(CCB_Tags::FireMode_Auto);
			if (!Def->Archetype->SupportedFireModes.Contains(CCB_Tags::FireMode_Burst)) Def->Archetype->SupportedFireModes.Add(CCB_Tags::FireMode_Burst);
			if (!Def->Archetype->SupportedFireModes.Contains(CCB_Tags::FireMode_Semi)) Def->Archetype->SupportedFireModes.Add(CCB_Tags::FireMode_Semi);

			auto EnsureModeConfig = [Def](const FGameplayTag& Tag, ECCB_FireModeType Type, float RPM, int32 Burst = 3)
			{
				if (!Def->Archetype->FindFireModeConfig(Tag))
				{
					FCCB_FireModeConfig Cfg;
					Cfg.FireModeTag = Tag;
					Cfg.ModeType = Type;
					Cfg.RoundsPerMinute = RPM;
					Cfg.BurstCount = Burst;
					Def->Archetype->FireModeConfigurations.Add(Cfg);
				}
			};
			EnsureModeConfig(CCB_Tags::FireMode_Auto, ECCB_FireModeType::Auto, 600.0f);
			EnsureModeConfig(CCB_Tags::FireMode_Burst, ECCB_FireModeType::Burst, 750.0f, 3);
			EnsureModeConfig(CCB_Tags::FireMode_Semi, ECCB_FireModeType::Semi, 450.0f);
		}

		// 4.2 火箭筒爆炸范围与伤害模块补全
		if (Def->GetName().Contains(TEXT("RocketLauncher")) || Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_RocketLauncher))
		{
			for (FCCB_AttackBinding& Binding : Def->AttackBindings)
			{
				UCCB_AttackDefinition* AttacksToCheck[] = { Binding.AttackDefinition, Binding.AimedAttackDefinition };
				for (UCCB_AttackDefinition* Attack : AttacksToCheck)
				{
					if (!Attack) continue;
					Attack->BaseDamage = FMath::Max(Attack->BaseDamage, 150.0f);
					if (UCCB_ProjectileTargetingModule* ProjMod = Cast<UCCB_ProjectileTargetingModule>(Attack->TargetingModule))
					{
						ProjMod->ExplosionRadius = 600.0f;
						ProjMod->bExplosionRequiresLineOfSight = true;
					}

					bool bHasDirectDamage = false;
					for (UCCB_EffectModuleBase* Effect : Attack->EffectModules)
					{
						if (Cast<UCCB_DirectDamageEffectModule>(Effect))
						{
							bHasDirectDamage = true;
							break;
						}
					}
					if (!bHasDirectDamage)
					{
						UCCB_DirectDamageEffectModule* DirectDamage = NewObject<UCCB_DirectDamageEffectModule>(Attack, TEXT("DirectDamageModule"));
						Attack->EffectModules.Add(DirectDamage);
					}
				}
			}
		}

		// 4.3 近战武器右键重击绑定补全
		if (Entry.CategoryGroup == TEXT("Melee") || Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_FryingPan)
			|| Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_Torch) || Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_Unarmed))
		{
			if (!Def->FindAttackForInputTag(CCB_Tags::Input_Heavy))
			{
				UCCB_AttackDefinition* LightAttack = Def->FindAttackForInputTag(CCB_Tags::Input_Primary);
				if (LightAttack)
				{
					UCCB_AttackDefinition* HeavyAttack = DuplicateObject<UCCB_AttackDefinition>(LightAttack, Def, TEXT("HeavyAttack"));
					HeavyAttack->AttackTag = CCB_Tags::Attack_Melee_Heavy;
					HeavyAttack->BaseDamage = LightAttack->BaseDamage * 2.0f;
					HeavyAttack->PoiseDamage = LightAttack->PoiseDamage * 2.0f;
					HeavyAttack->CooldownSeconds = LightAttack->CooldownSeconds * 1.5f;

					FCCB_AttackBinding HeavyBinding;
					HeavyBinding.InputTag = CCB_Tags::Input_Heavy;
					HeavyBinding.AttackDefinition = HeavyAttack;
					HeavyBinding.AimRequirement = ECCB_AttackAimRequirement::Any;
					Def->AttackBindings.Add(HeavyBinding);
				}
			}
		}

		// 4.4 投掷物武器瞄准抛物线开启
		if (Def->GetName().Contains(TEXT("ThrowingKnife")) || Def->GetName().Contains(TEXT("ThrowingPlate"))
			|| Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_Thrown))
		{
			Def->AimConfiguration.bCanAim = true;
			Def->AimConfiguration.IndicatorType = ECCB_AimIndicatorType::ProjectileTrajectory;
		}

		// 4.5 非近战武器 Archetype 支持槽位补齐（适配 DATA-19 严格槽位兼容校验，纯瞬态克隆不污染磁盘）
		if (Entry.CategoryGroup != TEXT("Melee") && !Def->WeaponTag.MatchesTag(CCB_Tags::Weapon_Melee))
		{
			if (Def->Archetype && Def->Archetype->SupportedAttachmentSlots.IsEmpty())
			{
				for (const TPair<FGameplayTag, FText>& SlotPair : SlotDefinitions)
				{
					Def->Archetype->SupportedAttachmentSlots.AddUnique(SlotPair.Key);
				}
			}
		}
	}
}

const TArray<FCCB_WeaponCatalogEntry>& FCCB_ProvingGroundsCatalog::GetAllWeapons()
{
	EnsureInitialized();
	return WeaponEntries;
}

UCCB_WeaponDefinition* FCCB_ProvingGroundsCatalog::FindWeaponByName(FName WeaponObjName)
{
	EnsureInitialized();
	for (const FCCB_WeaponCatalogEntry& Entry : WeaponEntries)
	{
		if (Entry.WeaponDef && Entry.WeaponDef->GetFName() == WeaponObjName) return Entry.WeaponDef;
	}
	return nullptr;
}

const TArray<TObjectPtr<UCCB_AttachmentDefinition>>& FCCB_ProvingGroundsCatalog::GetAllAttachments()
{
	EnsureInitialized();
	return AttachmentEntries;
}

TArray<UCCB_AttachmentDefinition*> FCCB_ProvingGroundsCatalog::GetAttachmentsForSlot(const FGameplayTag& SlotTag)
{
	EnsureInitialized();
	TArray<UCCB_AttachmentDefinition*> Result;
	for (UCCB_AttachmentDefinition* Def : AttachmentEntries)
	{
		if (Def && Def->SlotTag.MatchesTagExact(SlotTag)) Result.Add(Def);
	}
	return Result;
}

const TArray<TPair<FGameplayTag, FText>>& FCCB_ProvingGroundsCatalog::GetStandardAttachmentSlots()
{
	EnsureInitialized();
	return SlotDefinitions;
}
