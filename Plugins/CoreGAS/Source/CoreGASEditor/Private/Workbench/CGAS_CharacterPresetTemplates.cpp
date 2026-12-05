// Copyright Cooker. All Rights Reserved.

#include "Workbench/CGAS_CharacterPresetTemplates.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/CGAS_Tags.h"
#include "Localization/CGAS_EditorLoc.h"

FText FCGAS_PresetFeatureSummary::GetLocalizedLabel() const
{
	return LabelKey.IsNone() ? LabelFallback : FCGAS_EditorLoc::GetText(LabelKey, LabelFallback);
}

FText FCGAS_PresetFeatureSummary::GetLocalizedValue() const
{
	return ValueKey.IsNone() ? ValueFallback : FCGAS_EditorLoc::GetText(ValueKey, ValueFallback);
}

FText FCGAS_CharacterPresetDescription::GetLocalizedDisplayName() const
{
	return DisplayNameKey.IsNone() ? DisplayNameFallback : FCGAS_EditorLoc::GetText(DisplayNameKey, DisplayNameFallback);
}

FText FCGAS_CharacterPresetDescription::GetLocalizedCategory() const
{
	return CategoryKey.IsNone() ? CategoryFallback : FCGAS_EditorLoc::GetText(CategoryKey, CategoryFallback);
}

FText FCGAS_CharacterPresetDescription::GetLocalizedDescription() const
{
	return DescriptionKey.IsNone() ? DescriptionFallback : FCGAS_EditorLoc::GetText(DescriptionKey, DescriptionFallback);
}

void FCGAS_CharacterPresetDescription::RefreshLocalizedTexts()
{
	DisplayName = GetLocalizedDisplayName();
	Category = GetLocalizedCategory();
	Description = GetLocalizedDescription();
}

namespace UE::CoreGAS::PresetImpl
{
	static void SetupFullProfileCommon(
		UCGAS_FullProfile* FullProfile,
		float Health,
		float MaxHealth,
		float Stamina,
		float MaxStamina,
		float BaseDamage,
		float Armor,
		float MovementSpeed)
	{
		if (!FullProfile) return;

		FullProfile->Modify();

		// 1. 装载核心属性集 (包含 MetaSet)
		FullProfile->AttributeSets.Empty();
		FullProfile->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
		FullProfile->AttributeSets.Add(UCGAS_ResourceSet::StaticClass());
		FullProfile->AttributeSets.Add(UCGAS_CombatSet::StaticClass());
		FullProfile->AttributeSets.Add(UCGAS_MovementSet::StaticClass());
		FullProfile->AttributeSets.Add(UCGAS_MetaSet::StaticClass()); // [BUG-02 Fix] 伤害与治疗结算元属性集

		// 2. 配置初始属性覆盖 (Max* 上限属性优先于当前值注入，防止被默认 100 上限截断)
		FullProfile->InitialAttributeOverrides.Empty();

		auto AddOverride = [FullProfile](const FGameplayAttribute& Attr, float Val)
		{
			FCGAS_InitialAttributeOverride Override;
			Override.Attribute = Attr;
			Override.InitialValue = FScalableFloat(Val);
			FullProfile->InitialAttributeOverrides.Add(Override);
		};

		AddOverride(UCGAS_VitalSet::GetMaxHealthAttribute(), MaxHealth);
		AddOverride(UCGAS_VitalSet::GetHealthAttribute(), Health);
		AddOverride(UCGAS_ResourceSet::GetMaxStaminaAttribute(), MaxStamina);
		AddOverride(UCGAS_ResourceSet::GetStaminaAttribute(), Stamina);
		AddOverride(UCGAS_CombatSet::GetAttackPowerAttribute(), BaseDamage);
		AddOverride(UCGAS_CombatSet::GetArmorAttribute(), Armor);
		AddOverride(UCGAS_MovementSet::GetMoveSpeedAttribute(), MovementSpeed);

		FullProfile->PostEditChange();
	}

	static FText JoinNativeTags(std::initializer_list<const FNativeGameplayTag*> Tags)
	{
		TArray<FString> Names;
		for (const FNativeGameplayTag* TagPtr : Tags)
		{
			if (TagPtr && TagPtr->GetTag().IsValid()) Names.Add(TagPtr->GetTag().ToString());
		}
		return FText::FromString(FString::Join(Names, TEXT(", ")));
	}
}

const TArray<FCGAS_CharacterPresetDescription>& FCGAS_CharacterPresetRegistry::GetAvailablePresets()
{
	static TArray<FCGAS_CharacterPresetDescription> Presets = []()
	{
		TArray<FCGAS_CharacterPresetDescription> List;

		const FText FullSetsText = INVTEXT("VitalSet, ResourceSet, CombatSet, MovementSet, MetaSet");

		// 1. FullGAS: 标准玩家原型 (Standard Player)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("Player_Standard"),
			TEXT("Preset_PlayerStd_Name"), INVTEXT("Standard Player Character"),
			TEXT("Preset_Cat_FullGAS"), INVTEXT("FullGAS (Core Archetypes)"),
			TEXT("Preset_PlayerStd_Desc"), INVTEXT("Balanced player character with standard health (100), stamina (100), combat armor (5), and movement speed (600)."),
			ECGAS_CharacterRuntimeMode::FullGAS,
			{
				{ TEXT("Preset_F_Sets"), INVTEXT("Attribute Sets:"), NAME_None, FullSetsText },
				{ TEXT("Preset_F_Overrides"), INVTEXT("Key Attributes:"), NAME_None, INVTEXT("Health=100, Stamina=100, AttackPower=15, Armor=5, MoveSpeed=600") },
				{ TEXT("Preset_F_Validation"), INVTEXT("Data Validation:"), TEXT("Preset_F_ValDesc"), INVTEXT("100% compliant with FullGAS schema (5 core sets incl. MetaSet)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_FullProfile* Full = Info->GetOrCreateFullProfile();
				UE::CoreGAS::PresetImpl::SetupFullProfileCommon(Full, 100.0f, 100.0f, 100.0f, 100.0f, 15.0f, 5.0f, 600.0f);
			}));

		// 2. FullGAS: 重装守卫 / 坦克 (Heavy Tank)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("Player_Tank"),
			TEXT("Preset_PlayerTank_Name"), INVTEXT("Heavy Defender (Tank)"),
			TEXT("Preset_Cat_FullGAS"), INVTEXT("FullGAS (Core Archetypes)"),
			TEXT("Preset_PlayerTank_Desc"), INVTEXT("High survivability character with elevated health (350), fortified armor (30), higher damage (25), but lower movement speed (450)."),
			ECGAS_CharacterRuntimeMode::FullGAS,
			{
				{ TEXT("Preset_F_Sets"), INVTEXT("Attribute Sets:"), NAME_None, FullSetsText },
				{ TEXT("Preset_F_Overrides"), INVTEXT("Key Attributes:"), NAME_None, INVTEXT("Health=350, Stamina=80, AttackPower=25, Armor=30, MoveSpeed=450") },
				{ TEXT("Preset_F_Validation"), INVTEXT("Data Validation:"), TEXT("Preset_F_ValDesc"), INVTEXT("100% compliant with FullGAS schema (5 core sets incl. MetaSet)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_FullProfile* Full = Info->GetOrCreateFullProfile();
				UE::CoreGAS::PresetImpl::SetupFullProfileCommon(Full, 350.0f, 350.0f, 80.0f, 80.0f, 25.0f, 30.0f, 450.0f);
			}));

		// 3. FullGAS: 敏捷刺客 / 游侠 (Agile Scout)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("Player_Scout"),
			TEXT("Preset_PlayerScout_Name"), INVTEXT("Agile Scout (Ranger)"),
			TEXT("Preset_Cat_FullGAS"), INVTEXT("FullGAS (Core Archetypes)"),
			TEXT("Preset_PlayerScout_Desc"), INVTEXT("Fast and lethal archetype with lower health (80), expansive stamina (220), high burst damage (40), and agile movement (800)."),
			ECGAS_CharacterRuntimeMode::FullGAS,
			{
				{ TEXT("Preset_F_Sets"), INVTEXT("Attribute Sets:"), NAME_None, FullSetsText },
				{ TEXT("Preset_F_Overrides"), INVTEXT("Key Attributes:"), NAME_None, INVTEXT("Health=80, Stamina=220, AttackPower=40, Armor=2, MoveSpeed=800") },
				{ TEXT("Preset_F_Validation"), INVTEXT("Data Validation:"), TEXT("Preset_F_ValDesc"), INVTEXT("100% compliant with FullGAS schema (5 core sets incl. MetaSet)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_FullProfile* Full = Info->GetOrCreateFullProfile();
				UE::CoreGAS::PresetImpl::SetupFullProfileCommon(Full, 80.0f, 80.0f, 220.0f, 220.0f, 40.0f, 2.0f, 800.0f);
			}));

		// 4. SimulatedNPC: 城镇平民 / 村民 (Town Citizen)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("NPC_Citizen"),
			TEXT("Preset_NPCCitizen_Name"), INVTEXT("Town Citizen (Peaceful NPC)"),
			TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"),
			TEXT("Preset_NPCCitizen_Desc"), INVTEXT("Standard civilian NPC driven by Hunger, Energy, and Mood needs. Pre-configured with active simulation enabled."),
			ECGAS_CharacterRuntimeMode::SimulatedNPC,
			{
				{ TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), NAME_None, INVTEXT("Hunger=100, Energy=100, Mood=80") },
				{ TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), NAME_None, UE::CoreGAS::PresetImpl::JoinNativeTags({ &CGAS_Tags::Sim::Identity::Villager, &CGAS_Tags::Sim::Trait::Friendly }) },
				{ TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), TEXT("Preset_F_AutoSimOn"), INVTEXT("Enabled (bAutoSimulate = true)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_SimProfile* Sim = Info->GetOrCreateSimProfile();
				if (!Sim) return;
				Sim->Modify();
				Sim->InitialStatOverrides.Empty();
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 80);
				Sim->InitialTags.Reset();
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Identity::Villager.GetTag());
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Trait::Friendly.GetTag());
				Sim->bAutoSimulate = true;
				Sim->bSupportsPromotionToFullGAS = false;
				Sim->PostEditChange();
			}));

		// 5. SimulatedNPC: 城镇卫兵 / 哨兵 (Town Guard)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("NPC_Guard"),
			TEXT("Preset_NPCGuard_Name"), INVTEXT("Town Sentinel (Guard)"),
			TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"),
			TEXT("Preset_NPCGuard_Desc"), INVTEXT("Armed city defender with maximum energy and courage traits, monitoring perimeter security."),
			ECGAS_CharacterRuntimeMode::SimulatedNPC,
			{
				{ TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), NAME_None, INVTEXT("Hunger=100, Energy=100, Mood=100") },
				{ TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), NAME_None, UE::CoreGAS::PresetImpl::JoinNativeTags({ &CGAS_Tags::Sim::Identity::Guard, &CGAS_Tags::Sim::Trait::Brave }) },
				{ TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), TEXT("Preset_F_AutoSimOn"), INVTEXT("Enabled (bAutoSimulate = true)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_SimProfile* Sim = Info->GetOrCreateSimProfile();
				if (!Sim) return;
				Sim->Modify();
				Sim->InitialStatOverrides.Empty();
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 100);
				Sim->InitialTags.Reset();
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Identity::Guard.GetTag());
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Trait::Brave.GetTag());
				Sim->bAutoSimulate = true;
				Sim->bSupportsPromotionToFullGAS = false;
				Sim->PostEditChange();
			}));

		// 6. SimulatedNPC: 胆小动物 / 猎物 (Wild Prey)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("NPC_WildPrey"),
			TEXT("Preset_NPCWildPrey_Name"), INVTEXT("Wild Animal (Prey)"),
			TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"),
			TEXT("Preset_NPCWildPrey_Desc"), INVTEXT("Docile wildlife sensitive to environment, with natural hunger/energy decay and skittish temperament."),
			ECGAS_CharacterRuntimeMode::SimulatedNPC,
			{
				{ TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), NAME_None, INVTEXT("Hunger=70, Energy=80, Mood=50") },
				{ TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), NAME_None, UE::CoreGAS::PresetImpl::JoinNativeTags({ &CGAS_Tags::Sim::Trait::Shy }) },
				{ TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), TEXT("Preset_F_AutoSimOn"), INVTEXT("Enabled (bAutoSimulate = true)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_SimProfile* Sim = Info->GetOrCreateSimProfile();
				if (!Sim) return;
				Sim->Modify();
				Sim->InitialStatOverrides.Empty();
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 70);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 80);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 50);
				Sim->InitialTags.Reset();
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Trait::Shy.GetTag());
				Sim->bAutoSimulate = true;
				Sim->bSupportsPromotionToFullGAS = false;
				Sim->PostEditChange();
			}));

		// 7. SimulatedNPC: 城镇商人模板 (Merchant)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("NPC_Merchant"),
			TEXT("Preset_NPCMerchant_Name"), INVTEXT("Town Merchant"),
			TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"),
			TEXT("Preset_NPCMerchant_Desc"), INVTEXT("Town merchant with fixed daily presence, disabled automatic decay, and merchant identity tags."),
			ECGAS_CharacterRuntimeMode::SimulatedNPC,
			{
				{ TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), NAME_None, INVTEXT("Hunger=100, Energy=100, Mood=100") },
				{ TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), NAME_None, UE::CoreGAS::PresetImpl::JoinNativeTags({ &CGAS_Tags::Sim::Identity::Merchant }) },
				{ TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), TEXT("Preset_F_AutoSimOff"), INVTEXT("Disabled (bAutoSimulate = false)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_SimProfile* Sim = Info->GetOrCreateSimProfile();
				if (!Sim) return;
				Sim->Modify();
				Sim->InitialStatOverrides.Empty();
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 100);
				Sim->InitialTags.Reset();
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Identity::Merchant.GetTag());
				Sim->bAutoSimulate = false;
				Sim->bSupportsPromotionToFullGAS = false;
				Sim->PostEditChange();
			}));

		// 8. SimulatedNPC: 可动态晋升战斗的卫兵模板 (Promotable Guard)
		List.Add(FCGAS_CharacterPresetDescription(
			TEXT("NPC_PromotableGuard"),
			TEXT("Preset_NPCPromotableGuard_Name"), INVTEXT("Promotable Guard (Sim + FullGAS Combat)"),
			TEXT("Preset_Cat_SimNPC"), INVTEXT("SimulatedNPC (Lightweight)"),
			TEXT("Preset_NPCPromotableGuard_Desc"), INVTEXT("Patrols at lightweight SimNPC 2Hz by default; instantly promotes to 66Hz FullGAS with pre-equipped combat attributes upon attack."),
			ECGAS_CharacterRuntimeMode::SimulatedNPC,
			{
				{ TEXT("Preset_F_SimNeeds"), INVTEXT("Initial Stats:"), NAME_None, INVTEXT("Hunger=100, Energy=100, Mood=100") },
				{ TEXT("Preset_F_SimTags"), INVTEXT("Initial Tags:"), NAME_None, UE::CoreGAS::PresetImpl::JoinNativeTags({ &CGAS_Tags::Sim::Identity::Guard, &CGAS_Tags::Sim::Trait::Brave }) },
				{ TEXT("Preset_F_SimEngine"), INVTEXT("Auto-Simulate:"), TEXT("Preset_F_AutoSimOn"), INVTEXT("Enabled (bAutoSimulate = true)") },
				{ TEXT("Preset_F_Promotion"), INVTEXT("FullGAS Promotion:"), NAME_None, INVTEXT("Enabled (5 sets incl. MetaSet | HP=500, Stamina=150, ATK=40, Armor=25, Speed=600)") }
			},
			[](UCGAS_CharacterClassInfo* Info)
			{
				if (!Info) return;
				UCGAS_SimProfile* Sim = Info->GetOrCreateSimProfile();
				if (!Sim) return;
				Sim->Modify();
				if (Sim->PromotionFullProfile) Sim->PromotionFullProfile->Modify();

				Sim->InitialStatOverrides.Empty();
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy), 100);
				Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood), 100);
				Sim->InitialTags.Reset();
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Identity::Guard.GetTag());
				Sim->InitialTags.AddTag(CGAS_Tags::Sim::Trait::Brave.GetTag());
				Sim->bAutoSimulate = true;

				// 配置动态晋升 FullGAS 战斗模板
				Sim->bSupportsPromotionToFullGAS = true;
				if (!Sim->PromotionFullProfile)
				{
					Sim->PromotionFullProfile = NewObject<UCGAS_FullProfile>(Sim, UCGAS_FullProfile::StaticClass(), NAME_None, RF_Public | RF_Transactional);
				}
				UE::CoreGAS::PresetImpl::SetupFullProfileCommon(
					Sim->PromotionFullProfile,
					500.0f, 500.0f,  // Health
					150.0f, 150.0f,  // Stamina
					40.0f,           // BaseDamage
					25.0f,           // Armor
					600.0f           // MovementSpeed
				);
				Sim->PostEditChange();
			}));

		return List;
	}();

	// Keep cached DisplayName/Category/Description fields synchronized with live editor language
	for (FCGAS_CharacterPresetDescription& Preset : Presets)
	{
		Preset.RefreshLocalizedTexts();
	}

	return Presets;
}

const FCGAS_CharacterPresetDescription* FCGAS_CharacterPresetRegistry::FindPreset(FName PresetId)
{
	const TArray<FCGAS_CharacterPresetDescription>& Presets = GetAvailablePresets();
	for (const FCGAS_CharacterPresetDescription& Preset : Presets)
	{
		if (Preset.PresetId == PresetId) return &Preset;
	}
	return nullptr;
}

bool FCGAS_CharacterPresetRegistry::ApplyPreset(FName PresetId, UCGAS_CharacterClassInfo* TargetInfo)
{
	if (!TargetInfo) return false;

	const FCGAS_CharacterPresetDescription* Desc = FindPreset(PresetId);
	if (!Desc || !Desc->ApplyFunc) return false;

	TargetInfo->Modify();
	if (UCGAS_BackendProfile* ExistingProfile = TargetInfo->Profile)
	{
		ExistingProfile->Modify();
		if (UCGAS_SimProfile* ExistingSim = Cast<UCGAS_SimProfile>(ExistingProfile))
		{
			if (ExistingSim->PromotionFullProfile) ExistingSim->PromotionFullProfile->Modify();
		}
	}

	Desc->ApplyFunc(TargetInfo);

	if (UCGAS_BackendProfile* ActiveProfile = TargetInfo->Profile)
	{
		ActiveProfile->PostEditChange();
		if (UCGAS_SimProfile* ActiveSim = Cast<UCGAS_SimProfile>(ActiveProfile))
		{
			if (ActiveSim->PromotionFullProfile) ActiveSim->PromotionFullProfile->PostEditChange();
		}
	}

	TargetInfo->PostEditChange();
	TargetInfo->MarkPackageDirty();

	return true;
}
