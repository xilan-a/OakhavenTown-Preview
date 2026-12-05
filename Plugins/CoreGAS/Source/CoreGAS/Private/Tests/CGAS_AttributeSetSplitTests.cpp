// Copyright Cooker. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AbilitySystemComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_DailyEnergyAttributeSet.h"
#include "Components/Submodules/CGAS_SurvivalAttributeSet.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "UObject/CoreNet.h"
#include <limits>

namespace
{
	struct FCGAS_SplitTestFixture
	{
		FCGAS_TestWorldScope WorldScope{ EWorldType::Game };
		UWorld* World = nullptr;
		ACharacter* Character = nullptr;
		UCGAS_AbilitySystemComponent* ASC = nullptr;

		FCGAS_SplitTestFixture()
		{
			World = WorldScope.GetWorld();
			if (!World) return;

			Character = World->SpawnActor<ACharacter>();
			if (!Character) return;
			Character->SetRole(ROLE_Authority);

			ASC = NewObject<UCGAS_AbilitySystemComponent>(Character);
			if (!ASC) return;
			Character->AddOwnedComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Character, Character);
		}

		bool IsValid() const
		{
			return World && Character && ASC;
		}
	};
}

/**
 * 1. 验证各集合可独立授予，互不干扰
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetIndividualGrantTest,
	"CoreGAS.AttributeSetSplit.IndividualGrant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetIndividualGrantTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;

	// 初始状态：无任何属性集
	TestNull(TEXT("No VitalSet initially"), ASC->GetSet<UCGAS_VitalSet>());
	TestNull(TEXT("No ResourceSet initially"), ASC->GetSet<UCGAS_ResourceSet>());
	TestNull(TEXT("No CombatSet initially"), ASC->GetSet<UCGAS_CombatSet>());
	TestNull(TEXT("No MovementSet initially"), ASC->GetSet<UCGAS_MovementSet>());
	TestNull(TEXT("No MetaSet initially"), ASC->GetSet<UCGAS_MetaSet>());

	// 仅授予 VitalSet
	UCGAS_VitalSet* Vital = NewObject<UCGAS_VitalSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Vital);

	TestNotNull(TEXT("VitalSet granted"), ASC->GetSet<UCGAS_VitalSet>());
	TestNull(TEXT("ResourceSet still null"), ASC->GetSet<UCGAS_ResourceSet>());
	TestTrue(TEXT("Has Health attribute"), ASC->HasAttributeSetForAttribute(UCGAS_VitalSet::GetHealthAttribute()));
	TestFalse(TEXT("Does NOT have Stamina attribute"), ASC->HasAttributeSetForAttribute(UCGAS_ResourceSet::GetStaminaAttribute()));

	// 仅再授予 MovementSet
	UCGAS_MovementSet* Movement = NewObject<UCGAS_MovementSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Movement);

	TestNotNull(TEXT("MovementSet granted"), ASC->GetSet<UCGAS_MovementSet>());
	TestTrue(TEXT("Has MoveSpeed attribute"), ASC->HasAttributeSetForAttribute(UCGAS_MovementSet::GetMoveSpeedAttribute()));
	TestFalse(TEXT("Still does NOT have Armor attribute"), ASC->HasAttributeSetForAttribute(UCGAS_CombatSet::GetArmorAttribute()));

	return true;
}

/**
 * 2. 验证 VitalSet 与 MetaSet 联动：护盾优先抵扣、溢出扣血与治疗
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetVitalAndMetaPipelineTest,
	"CoreGAS.AttributeSetSplit.VitalAndMetaPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetVitalAndMetaPipelineTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;

	UCGAS_VitalSet* Vital = NewObject<UCGAS_VitalSet>(Fixture.Character);
	UCGAS_MetaSet* Meta = NewObject<UCGAS_MetaSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Vital);
	ASC->AddAttributeSetSubobject(Meta);

	ASC->SetNumericAttributeBase(Vital->GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Vital->GetHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Vital->GetMaxShieldAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Vital->GetShieldAttribute(), 50.0f);

	// 第一波伤害 30 点：护盾从 50 降至 20，生命仍为 100
	UGameplayEffect* DamageGE1 = NewObject<UGameplayEffect>(GetTransientPackage());
	DamageGE1->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo Mod1;
	Mod1.Attribute = UCGAS_MetaSet::GetIncomingDamageAttribute();
	Mod1.ModifierOp = EGameplayModOp::Additive;
	Mod1.ModifierMagnitude = FScalableFloat(30.f);
	DamageGE1->Modifiers.Add(Mod1);

	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(DamageGE1, Context, 1.0f));

	TestEqual(TEXT("Shield absorbed 30 damage"), Vital->GetShield(), 20.0f);
	TestEqual(TEXT("Health undamaged when shield holds"), Vital->GetHealth(), 100.0f);

	// 第二波伤害 40 点：护盾抵扣 20 (归零)，剩余 20 穿透至生命 (100 -> 80)
	UGameplayEffect* DamageGE2 = NewObject<UGameplayEffect>(GetTransientPackage());
	DamageGE2->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo Mod2;
	Mod2.Attribute = UCGAS_MetaSet::GetIncomingDamageAttribute();
	Mod2.ModifierOp = EGameplayModOp::Additive;
	Mod2.ModifierMagnitude = FScalableFloat(40.f);
	DamageGE2->Modifiers.Add(Mod2);

	ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(DamageGE2, Context, 1.0f));

	TestEqual(TEXT("Shield depleted to 0"), Vital->GetShield(), 0.0f);
	TestEqual(TEXT("Remaining 20 damage subtracted from Health"), Vital->GetHealth(), 80.0f);

	// 治疗 15 点：生命恢复至 95
	UGameplayEffect* HealGE = NewObject<UGameplayEffect>(GetTransientPackage());
	HealGE->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo HealMod;
	HealMod.Attribute = UCGAS_MetaSet::GetIncomingHealingAttribute();
	HealMod.ModifierOp = EGameplayModOp::Additive;
	HealMod.ModifierMagnitude = FScalableFloat(15.f);
	HealGE->Modifiers.Add(HealMod);

	ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(HealGE, Context, 1.0f));

	TestEqual(TEXT("Health restored by 15 to 95"), Vital->GetHealth(), 95.0f);

	return true;
}

/**
 * 3. 验证 MovementSet 与 CharacterMovementComponent 的联动机制
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetMovementSpeedLinkageTest,
	"CoreGAS.AttributeSetSplit.MovementSpeedLinkage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetMovementSpeedLinkageTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;
	UCharacterMovementComponent* MoveComp = Fixture.Character->GetCharacterMovement();
	if (!TestNotNull(TEXT("CharacterMovement exists"), MoveComp)) return false;

	UCGAS_MovementSet* Movement = NewObject<UCGAS_MovementSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Movement);

	// 设置移速属性为 850 -> CharacterMovement::MaxWalkSpeed 自动同步为 850
	ASC->SetNumericAttributeBase(Movement->GetMoveSpeedAttribute(), 850.0f);
	TestEqual(TEXT("MaxWalkSpeed updated to 850"), MoveComp->MaxWalkSpeed, 850.0f);

	// 设置移速属性为 320 -> CharacterMovement::MaxWalkSpeed 自动同步为 320
	ASC->SetNumericAttributeBase(Movement->GetMoveSpeedAttribute(), 320.0f);
	TestEqual(TEXT("MaxWalkSpeed updated to 320"), MoveComp->MaxWalkSpeed, 320.0f);

	// 负数移速截断至 0
	ASC->SetNumericAttributeBase(Movement->GetMoveSpeedAttribute(), -50.0f);
	TestEqual(TEXT("MoveSpeed attribute clamped to 0"), Movement->GetMoveSpeed(), 0.0f);
	TestEqual(TEXT("MaxWalkSpeed clamped to 0"), MoveComp->MaxWalkSpeed, 0.0f);

	return true;
}

/**
 * 4. 验证 ResourceSet 属性仅 OwnerOnly 复制
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetResourceOwnerOnlyTest,
	"CoreGAS.AttributeSetSplit.ResourceOwnerOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetResourceOwnerOnlyTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_ResourceSet* ResourceSet = NewObject<UCGAS_ResourceSet>(Fixture.Character);

	TArray<FLifetimeProperty> LifetimeProps;
	ResourceSet->GetLifetimeReplicatedProps(LifetimeProps);

	TestTrue(TEXT("ResourceSet has replicated props"), LifetimeProps.Num() > 0);

	for (const FLifetimeProperty& Prop : LifetimeProps)
	{
		TestEqual(TEXT("Replication condition is COND_OwnerOnly"), Prop.Condition, COND_OwnerOnly);
	}

	return true;
}

/**
 * 5. 验证 CombatSet 属性范围与边界保护
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetCombatSetCalculationsTest,
	"CoreGAS.AttributeSetSplit.CombatCalculations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetCombatSetCalculationsTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;
	UCGAS_CombatSet* Combat = NewObject<UCGAS_CombatSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Combat);

	// Armor 截断 >= 0
	ASC->SetNumericAttributeBase(Combat->GetArmorAttribute(), -20.0f);
	TestEqual(TEXT("Armor clamped >= 0"), Combat->GetArmor(), 0.0f);

	// AttackPower 截断 >= 0
	ASC->SetNumericAttributeBase(Combat->GetAttackPowerAttribute(), -50.0f);
	TestEqual(TEXT("AttackPower clamped >= 0"), Combat->GetAttackPower(), 0.0f);

	// CriticalRate 截断在 [0, 1]
	ASC->SetNumericAttributeBase(Combat->GetCriticalRateAttribute(), 1.5f);
	TestEqual(TEXT("CriticalRate clamped to 1.0"), Combat->GetCriticalRate(), 1.0f);

	ASC->SetNumericAttributeBase(Combat->GetCriticalRateAttribute(), -0.2f);
	TestEqual(TEXT("CriticalRate clamped to 0.0"), Combat->GetCriticalRate(), 0.0f);

	// CriticalDamageMultiplier 截断 >= 1.0 (最少 100% 基础伤害)
	ASC->SetNumericAttributeBase(Combat->GetCriticalDamageMultiplierAttribute(), 0.5f);
	TestEqual(TEXT("CriticalDamageMultiplier clamped >= 1.0"), Combat->GetCriticalDamageMultiplier(), 1.0f);

	return true;
}

/**
 * 6. 验证新旧属性集并存时受击无二次扣血且元属性正确归零 [BUG-10 深度验证]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetCoexistenceTest,
	"CoreGAS.AttributeSetSplit.CoexistenceNoDoubleDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetCoexistenceTest::RunTest(const FString& Parameters)
{
	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;

	// 同时挂载旧版 AttributeSet 与新版 VitalSet + MetaSet
	UCGAS_AttributeSet* LegacySet = NewObject<UCGAS_AttributeSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(LegacySet);
	ASC->SetNumericAttributeBase(LegacySet->GetHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(LegacySet->GetMaxHealthAttribute(), 100.0f);

	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(VitalSet);
	ASC->SetNumericAttributeBase(VitalSet->GetHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(VitalSet->GetMaxHealthAttribute(), 100.0f);

	UCGAS_MetaSet* MetaSet = NewObject<UCGAS_MetaSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(MetaSet);

	// 施加 25 点伤害
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddInstigator(Fixture.Character, Fixture.Character);
	FGameplayEffectSpecHandle DamageSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(ASC, 25.0f, Context);
	if (!TestTrue(TEXT("Damage spec valid"), DamageSpec.IsValid())) return false;

	ASC->ApplyGameplayEffectSpecToSelf(*DamageSpec.Data.Get());

	// 1. VitalSet 应当扣减 25 点生命值 -> 75
	TestEqual(TEXT("VitalSet health reduced by 25"), VitalSet->GetHealth(), 75.0f);

	// 2. 旧版 LegacySet 生命值应当保持 100，未被二次扣减
	TestEqual(TEXT("LegacySet health untouched (no duplicate damage)"), LegacySet->GetHealth(), 100.0f);

	// 3. 旧版 LegacySet 与 MetaSet 的 IncomingDamage 均被重置为 0，无脏数据残留
	TestEqual(TEXT("LegacySet IncomingDamage cleanly reset to 0"), LegacySet->GetIncomingDamage(), 0.0f);
	TestEqual(TEXT("MetaSet IncomingDamage cleanly reset to 0"), MetaSet->GetIncomingDamage(), 0.0f);

	return true;
}

/**
 * 7. 验证真实 DamageExecutionCalculation 管线的正护甲减伤、负护甲破甲易伤与极端负护甲除零保护 [SEC-05 / CGAS-P1-51]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetNegativeArmorTest,
	"CoreGAS.AttributeSetSplit.NegativeArmorVulnerabilityAndSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetNegativeArmorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AbilitySystemComponent* ASC = Fixture.ASC;
	UCGAS_VitalSet* Vital = NewObject<UCGAS_VitalSet>(Fixture.Character);
	UCGAS_MetaSet* Meta = NewObject<UCGAS_MetaSet>(Fixture.Character);
	UCGAS_CombatSet* Combat = NewObject<UCGAS_CombatSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Vital);
	ASC->AddAttributeSetSubobject(Meta);
	ASC->AddAttributeSetSubobject(Combat);

	Vital->InitMaxHealth(1000.0f);
	Vital->InitHealth(1000.0f);
	Vital->InitMaxShield(0.0f);
	Vital->InitShield(0.0f);
	Combat->InitAttackPower(0.0f);
	Combat->InitCriticalRate(0.0f);
	Combat->InitArmor(100.0f);

	auto ApplyRealDamage = [&](float RawDamage)
	{
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		Context.AddInstigator(Fixture.Character, Fixture.Character);
		FGameplayEffectSpecHandle DamageSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(ASC, RawDamage, Context);
		if (TestTrue(TEXT("DamageSpec valid"), DamageSpec.IsValid()))
		{
			ASC->ApplyGameplayEffectSpecToSelf(*DamageSpec.Data.Get());
		}
	};

	auto ApplyArmorDebuff = [&](float DeltaArmor) -> FActiveGameplayEffectHandle
	{
		UGameplayEffect* DebuffGE = NewObject<UGameplayEffect>(GetTransientPackage());
		DebuffGE->DurationPolicy = EGameplayEffectDurationType::Infinite;
		FGameplayModifierInfo ArmorMod;
		ArmorMod.Attribute = UCGAS_CombatSet::GetArmorAttribute();
		ArmorMod.ModifierOp = EGameplayModOp::Additive;
		ArmorMod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(DeltaArmor));
		DebuffGE->Modifiers.Add(ArmorMod);
		return ASC->ApplyGameplayEffectToSelf(DebuffGE, 1.0f, ASC->MakeEffectContext());
	};

	// 1. 正常护甲 (Armor = 100): 100 * (100 / (100 + 100)) = 50 -> Health: 1000 -> 950
	ApplyRealDamage(100.0f);
	TestNearlyEqual(TEXT("100 Armor mitigates 100 damage to 50 (Health=950)"), Vital->GetHealth(), 950.0f, 0.01f);

	// 2. 破甲状态 (Base Armor = 0 + Infinite Additive -50 -> Current Armor = -50):
	//    100 * (100 / (100 - 50)) = 200 -> Health: 950 -> 750
	ASC->SetNumericAttributeBase(Combat->GetArmorAttribute(), 0.0f);
	const FActiveGameplayEffectHandle ShredHandle = ApplyArmorDebuff(-50.0f);
	TestTrue(TEXT("Armor shred GE applied"), ShredHandle.IsValid());
	TestNearlyEqual(TEXT("Current Armor lowered to -50 by debuff GE"), Combat->GetArmor(), -50.0f, 0.01f);
	ApplyRealDamage(100.0f);
	TestNearlyEqual(TEXT("-50 Armor amplifies 100 damage to 200 (Health=750)"), Vital->GetHealth(), 750.0f, 0.01f);
	ASC->RemoveActiveGameplayEffect(ShredHandle);

	// 3. 极端破甲状态 (Infinite Additive -500 -> PreAttributeChange 钳制 Current Armor 至 -90):
	//    分母保底 10.0，50 * (100 / 10) = 500 (10x 上限)，Health: 750 -> 250，无除零/NaN/Inf
	const FActiveGameplayEffectHandle ExtremeShredHandle = ApplyArmorDebuff(-500.0f);
	TestTrue(TEXT("Extreme armor shred GE applied"), ExtremeShredHandle.IsValid());
	TestNearlyEqual(TEXT("Extreme negative Armor clamped to -90"), Combat->GetArmor(), -90.0f, 0.01f);
	ApplyRealDamage(50.0f);
	TestTrue(TEXT("Health remains finite under extreme negative armor"), FMath::IsFinite(Vital->GetHealth()));
	TestNearlyEqual(TEXT("Extreme negative armor capped at 10x amplification (Health=250)"), Vital->GetHealth(), 250.0f, 0.01f);
	ASC->RemoveActiveGameplayEffect(ExtremeShredHandle);

	return true;
}

/**
 * 8. 验证 MetaSet 对 LegacySet (UCGAS_AttributeSet) 的治疗结算与状态重置 [二轮审计-问题3]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetLegacyHealingTest,
	"CoreGAS.AttributeSetSplit.LegacyHealingResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetLegacyHealingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UAbilitySystemComponent* ASC = Fixture.ASC;

	// 仅挂载 LegacySet + MetaSet（不挂载 VitalSet）
	UCGAS_AttributeSet* LegacySet = NewObject<UCGAS_AttributeSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(LegacySet);
	LegacySet->InitMaxHealth(100.0f);
	LegacySet->InitHealth(40.0f);
	LegacySet->SetOutOfHealthBroadcasted(true);

	UCGAS_MetaSet* MetaSet = NewObject<UCGAS_MetaSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(MetaSet);

	// 施加 35 点治疗
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddInstigator(Fixture.Character, Fixture.Character);
	FGameplayEffectSpecHandle HealingSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(ASC, 35.0f, Context);
	if (!TestTrue(TEXT("Healing spec valid"), HealingSpec.IsValid())) return false;

	ASC->ApplyGameplayEffectSpecToSelf(*HealingSpec.Data.Get());

	// 1. 生命值应提升至 75.0
	TestEqual(TEXT("LegacySet health increased to 75"), LegacySet->GetHealth(), 75.0f);

	// 2. 濒死广播标记已重置
	TestFalse(TEXT("LegacySet OutOfHealth flag reset"), LegacySet->HasBroadcastedOutOfHealth());

	// 3. MetaSet IncomingHealing 归零
	TestEqual(TEXT("MetaSet IncomingHealing reset to 0"), MetaSet->GetIncomingHealing(), 0.0f);

	// 4. 再次过量治疗 50 点，应被 Clamp 至 MaxHealth (100.0)
	FGameplayEffectSpecHandle OverhealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(ASC, 50.0f, Context);
	ASC->ApplyGameplayEffectSpecToSelf(*OverhealSpec.Data.Get());
	TestEqual(TEXT("LegacySet health clamped to MaxHealth 100"), LegacySet->GetHealth(), 100.0f);

	return true;
}

/**
 * 9. 验证多人网络复制初次同步时 OnRep 回调在无 ASC / PlayerState 尚未到达时的安全降级与正常同步 [CGAS-P2-42]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetReplicationGracefulFallbackTest,
	"CoreGAS.AttributeSetSplit.ReplicationGracefulFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetReplicationGracefulFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	// Case 1: 模拟客户端初次同步到达时，Outer 为尚未挂载 ASC / PlayerState 的普通 Actor
	AActor* DummyActor = Fixture.World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor spawned"), DummyActor)) return false;

	UCGAS_VitalSet* OrphanVitalSet = NewObject<UCGAS_VitalSet>(DummyActor);
	if (!TestNotNull(TEXT("OrphanVitalSet created"), OrphanVitalSet)) return false;

	// 在没有 ASC 的情况下触发 OnRep_Shield 和 OnRep_Health (防 GetOwningAbilitySystemComponentChecked 崩溃)
	FGameplayAttributeData OldShield(0.0f);
	OrphanVitalSet->InitShield(50.0f);
	OrphanVitalSet->OnRep_Shield(OldShield);

	FGameplayAttributeData OldHealth(0.0f);
	OrphanVitalSet->InitHealth(80.0f);
	OrphanVitalSet->OnRep_Health(OldHealth);

	TestEqual(TEXT("Shield value retained without ASC"), OrphanVitalSet->GetShield(), 50.0f);
	TestEqual(TEXT("Health value retained without ASC"), OrphanVitalSet->GetHealth(), 80.0f);

	// Case 2: 挂载到具有 ASC 的有效角色上，通过 InitShield + OnRep_Shield 真实触发 ASC 复制写回与属性变化委托
	UCGAS_VitalSet* BoundVitalSet = NewObject<UCGAS_VitalSet>(Fixture.Character);
	Fixture.ASC->AddAttributeSetSubobject(BoundVitalSet);
	BoundVitalSet->InitMaxShield(100.0f);
	BoundVitalSet->InitShield(0.0f);

	bool bShieldRepDelegateFired = false;
	float ShieldRepDelegateNewValue = 0.0f;
	const FDelegateHandle ShieldRepHandle = Fixture.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_VitalSet::GetShieldAttribute()).AddLambda(
		[&](const FOnAttributeChangeData& Data)
		{
			bShieldRepDelegateFired = true;
			ShieldRepDelegateNewValue = Data.NewValue;
		});

	FGameplayAttributeData PreviousShield(0.0f);
	BoundVitalSet->InitShield(60.0f);
	BoundVitalSet->OnRep_Shield(PreviousShield);
	Fixture.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_VitalSet::GetShieldAttribute()).Remove(ShieldRepHandle);

	TestEqual(TEXT("Shield replicated value on VitalSet"), BoundVitalSet->GetShield(), 60.0f);
	TestEqual(TEXT("Shield replicated base value written back to ASC"), Fixture.ASC->GetNumericAttributeBase(UCGAS_VitalSet::GetShieldAttribute()), 60.0f);
	TestTrue(TEXT("OnRep_Shield triggered ASC attribute change delegate"), bShieldRepDelegateFired);
	TestEqual(TEXT("ASC delegate reported replicated Shield value 60"), ShieldRepDelegateNewValue, 60.0f);

	// Case 3: Outer 为非 Actor（如 TransientPackage），引擎原生 GetOwningActor() 会触发 CastChecked 崩溃，此处安全降级不崩溃
	UCGAS_VitalSet* PackageVitalSet = NewObject<UCGAS_VitalSet>(GetTransientPackage());
	if (TestNotNull(TEXT("PackageVitalSet created"), PackageVitalSet))
	{
		PackageVitalSet->InitShield(25.0f);
		PackageVitalSet->OnRep_Shield(PreviousShield);
		TestEqual(TEXT("PackageVitalSet retained value"), PackageVitalSet->GetShield(), 25.0f);
	}

	// Case 4: Outer 为 Component（独立 Actor/ASC 避免与 Case 2 冲突），安全向上查找到 OwningActor 并正确回写 ASC 与广播委托
	ACharacter* CompCharacter = Fixture.World->SpawnActor<ACharacter>();
	if (!TestNotNull(TEXT("CompCharacter spawned"), CompCharacter)) return false;
	CompCharacter->SetRole(ROLE_Authority);
	UCGAS_AbilitySystemComponent* CompASC = NewObject<UCGAS_AbilitySystemComponent>(CompCharacter);
	if (!TestNotNull(TEXT("CompASC created"), CompASC)) return false;
	CompCharacter->AddOwnedComponent(CompASC);
	CompASC->RegisterComponent();
	CompASC->InitAbilityActorInfo(CompCharacter, CompCharacter);

	UCGAS_VitalSet* CompVitalSet = NewObject<UCGAS_VitalSet>(CompASC);
	if (TestNotNull(TEXT("CompVitalSet created with Component outer"), CompVitalSet))
	{
		CompASC->AddAttributeSetSubobject(CompVitalSet);
		CompVitalSet->InitMaxShield(100.0f);
		CompVitalSet->InitShield(0.0f);

		bool bCompDelegateFired = false;
		float CompDelegateNewValue = 0.0f;
		const FDelegateHandle CompHandle = CompASC->GetGameplayAttributeValueChangeDelegate(UCGAS_VitalSet::GetShieldAttribute()).AddLambda(
			[&](const FOnAttributeChangeData& Data)
			{
				bCompDelegateFired = true;
				CompDelegateNewValue = Data.NewValue;
			});

		CompVitalSet->InitShield(75.0f);
		CompVitalSet->OnRep_Shield(PreviousShield);
		CompASC->GetGameplayAttributeValueChangeDelegate(UCGAS_VitalSet::GetShieldAttribute()).Remove(CompHandle);

		TestEqual(TEXT("CompVitalSet replicated value on ASC via Component outer"), CompVitalSet->GetShield(), 75.0f);
		TestEqual(TEXT("CompASC numeric base value updated to 75"), CompASC->GetNumericAttributeBase(UCGAS_VitalSet::GetShieldAttribute()), 75.0f);
		TestTrue(TEXT("Component-outer OnRep_Shield triggered CompASC delegate"), bCompDelegateFired);
		TestEqual(TEXT("CompASC delegate reported replicated Shield value 75"), CompDelegateNewValue, 75.0f);
	}

	DummyActor->Destroy();
	return true;
}

/**
 * 10. [CGAS-P0-03 & CGAS-P1-05 回归测试] 验证 State.Dead 经由单次复制通道正确进入 GameplayTagCountContainer 网络增量序列化，
 *     普通治疗在 State.Dead 下被拦截，显式复活后清除 State.Dead 并允许恢复与再次触发死亡
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_VitalSetDeadTagReplicationAndHealBlockTest,
	"CoreGAS.AttributeSetSplit.DeadTagReplicationAndHealBlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_VitalSetDeadTagReplicationAndHealBlockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AbilitySystemComponent* ASC = Fixture.ASC;
	UCGAS_VitalSet* Vital = NewObject<UCGAS_VitalSet>(Fixture.Character);
	UCGAS_MetaSet* Meta = NewObject<UCGAS_MetaSet>(Fixture.Character);
	ASC->AddAttributeSetSubobject(Vital);
	ASC->AddAttributeSetSubobject(Meta);

	Vital->InitMaxHealth(100.0f);
	Vital->InitHealth(50.0f);
	Vital->InitMaxShield(0.0f);
	Vital->InitShield(0.0f);

	int32 OutOfHealthCount = 0;
	Vital->OnOutOfHealth.AddLambda([&OutOfHealthCount](AActor*, AActor*, const FGameplayEffectSpec*, float)
	{
		OutOfHealthCount++;
	});

	FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
	Ctx.AddInstigator(Fixture.Character, Fixture.Character);

	// 1. 致死伤害 -> 生命归零，OutOfHealth 触发一次，State.Dead 计数为 1
	FGameplayEffectSpecHandle LethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(ASC, 80.0f, Ctx);
	if (!TestTrue(TEXT("LethalSpec valid"), LethalSpec.IsValid())) return false;
	ASC->ApplyGameplayEffectSpecToSelf(*LethalSpec.Data.Get());

	TestEqual(TEXT("VitalSet Health clamped to 0"), Vital->GetHealth(), 0.0f);
	TestEqual(TEXT("OutOfHealth broadcast once"), OutOfHealthCount, 1);
	TestEqual(TEXT("Server ASC has State.Dead tag count == 1"), ASC->GetTagCount(CGAS_Tags::State::Dead), 1);

	// 2. [CGAS-P0-03] 直接序列化 UAbilitySystemComponent::GameplayTagCountContainer，
	//    证明 State.Dead 的 ReplicationState != None 且可被远端客户端反序列化收到（拦截双重写入导致 CountDelta==0 吞复制的回归）
	FStructProperty* TagContainerProp = FindFProperty<FStructProperty>(UAbilitySystemComponent::StaticClass(), TEXT("GameplayTagCountContainer"));
	if (!TestNotNull(TEXT("GameplayTagCountContainer property found on ASC"), TagContainerProp)) return false;

	UScriptStruct::ICppStructOps* TagContainerOps = TagContainerProp->Struct ? TagContainerProp->Struct->GetCppStructOps() : nullptr;
	if (!TestNotNull(TEXT("GameplayTagCountContainer CppStructOps valid"), TagContainerOps)) return false;

	FGameplayTagCountContainer* ServerTags = TagContainerProp->ContainerPtrToValuePtr<FGameplayTagCountContainer>(ASC);
	if (!TestNotNull(TEXT("Server GameplayTagCountContainer pointer valid"), ServerTags)) return false;

	FNetBitWriter DeadWriter(nullptr, 4096);
	TSharedPtr<INetDeltaBaseState> ServerStateAfterDeath;
	FNetDeltaSerializeInfo WriteDeadParams;
	WriteDeadParams.Writer = &DeadWriter;
	WriteDeadParams.OldState = nullptr;
	WriteDeadParams.NewState = &ServerStateAfterDeath;
	const bool bWroteDeadDelta = TagContainerOps->NetDeltaSerialize(WriteDeadParams, ServerTags);
	TestTrue(TEXT("NetDeltaSerialize emitted replication delta for State.Dead"), bWroteDeadDelta);
	TestTrue(TEXT("Serialized delta payload is non-empty"), DeadWriter.GetNumBits() > 0);

	FGameplayTagCountContainer ClientTags;
	FNetBitReader DeadReader(nullptr, DeadWriter.GetData(), DeadWriter.GetNumBits());
	FNetDeltaSerializeInfo ReadDeadParams;
	ReadDeadParams.Reader = &DeadReader;
	TestTrue(TEXT("Client deserialized State.Dead delta"), TagContainerOps->NetDeltaSerialize(ReadDeadParams, &ClientTags));
	TestTrue(TEXT("Client GameplayTagCountContainer received State.Dead"), ClientTags.HasMatchingGameplayTag(CGAS_Tags::State::Dead));

	// 3. [CGAS-P1-05] 死亡状态下普通治疗必须被拦截，不得复活尸体
	FGameplayEffectSpecHandle BlockedHealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(ASC, 40.0f, Ctx);
	if (!TestTrue(TEXT("BlockedHealSpec valid"), BlockedHealSpec.IsValid())) return false;
	ASC->ApplyGameplayEffectSpecToSelf(*BlockedHealSpec.Data.Get());
	TestEqual(TEXT("Normal healing blocked while State.Dead is active"), Vital->GetHealth(), 0.0f);
	TestTrue(TEXT("State.Dead remains active after blocked healing"), ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));
	TestTrue(TEXT("VitalSet OutOfHealth flag remains set"), Vital->HasBroadcastedOutOfHealth());

	// 4. 显式复活流程：清除复制 State.Dead + ResetOutOfHealthState -> 客户端增量同步同步清除 State.Dead
	ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
	Vital->ResetOutOfHealthState();

	FNetBitWriter ClearWriter(nullptr, 4096);
	TSharedPtr<INetDeltaBaseState> ServerStateAfterRevive;
	FNetDeltaSerializeInfo WriteClearParams;
	WriteClearParams.Writer = &ClearWriter;
	WriteClearParams.OldState = ServerStateAfterDeath.Get();
	WriteClearParams.NewState = &ServerStateAfterRevive;
	const bool bWroteClearDelta = TagContainerOps->NetDeltaSerialize(WriteClearParams, ServerTags);
	TestTrue(TEXT("NetDeltaSerialize emitted removal delta for State.Dead"), bWroteClearDelta);

	FNetBitReader ClearReader(nullptr, ClearWriter.GetData(), ClearWriter.GetNumBits());
	FNetDeltaSerializeInfo ReadClearParams;
	ReadClearParams.Reader = &ClearReader;
	TestTrue(TEXT("Client deserialized State.Dead removal delta"), TagContainerOps->NetDeltaSerialize(ReadClearParams, &ClientTags));
	TestFalse(TEXT("Client GameplayTagCountContainer cleared State.Dead"), ClientTags.HasMatchingGameplayTag(CGAS_Tags::State::Dead));

	// 5. 复活后普通治疗生效，且再次致死时重新触发 OnOutOfHealth
	FGameplayEffectSpecHandle ReviveHealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(ASC, 40.0f, Ctx);
	ASC->ApplyGameplayEffectSpecToSelf(*ReviveHealSpec.Data.Get());
	TestEqual(TEXT("Health restored to 40 after revive"), Vital->GetHealth(), 40.0f);
	TestFalse(TEXT("OutOfHealth flag cleared after recovery"), Vital->HasBroadcastedOutOfHealth());

	FGameplayEffectSpecHandle SecondLethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(ASC, 60.0f, Ctx);
	ASC->ApplyGameplayEffectSpecToSelf(*SecondLethalSpec.Data.Get());
	TestEqual(TEXT("OnOutOfHealth fired a second time after revive and re-death"), OutOfHealthCount, 2);

	return true;
}

/**
 * 11. [CGAS-P1-11 回归测试] 验证 DailyEnergyAttributeSet 与 SurvivalAttributeSet 的 COND_OwnerOnly 复制条件、
 *     PreAttributeBaseChange 钳制及全属性 NaN / Inf 注入免疫保护
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_DailyEnergyAndSurvivalNaNGuardAndOwnerOnlyTest,
	"CoreGAS.AttributeSetSplit.DailyEnergyAndSurvivalNaNGuardAndOwnerOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_DailyEnergyAndSurvivalNaNGuardAndOwnerOnlyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_SplitTestFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AbilitySystemComponent* ASC = Fixture.ASC;
	UCGAS_DailyEnergyAttributeSet* DailyEnergySet = NewObject<UCGAS_DailyEnergyAttributeSet>(Fixture.Character);
	UCGAS_SurvivalAttributeSet* SurvivalSet = NewObject<UCGAS_SurvivalAttributeSet>(Fixture.Character);
	if (!TestNotNull(TEXT("DailyEnergySet"), DailyEnergySet) || !TestNotNull(TEXT("SurvivalSet"), SurvivalSet)) return false;

	ASC->AddAttributeSetSubobject(DailyEnergySet);
	ASC->AddAttributeSetSubobject(SurvivalSet);

	// 1. 验证两套属性集所有复制属性均严格采用 COND_OwnerOnly
	DailyEnergySet->GetClass()->SetUpRuntimeReplicationData();
	TArray<FLifetimeProperty> DailyEnergyProps;
	DailyEnergySet->GetLifetimeReplicatedProps(DailyEnergyProps);
	TestTrue(TEXT("DailyEnergySet has at least 2 replicated properties"), DailyEnergyProps.Num() >= 2);
	for (const FLifetimeProperty& Prop : DailyEnergyProps)
	{
		TestEqual(TEXT("DailyEnergySet prop condition is COND_OwnerOnly"), Prop.Condition, COND_OwnerOnly);
	}

	SurvivalSet->GetClass()->SetUpRuntimeReplicationData();
	TArray<FLifetimeProperty> SurvivalProps;
	SurvivalSet->GetLifetimeReplicatedProps(SurvivalProps);
	TestTrue(TEXT("SurvivalSet has at least 4 replicated properties"), SurvivalProps.Num() >= 4);
	for (const FLifetimeProperty& Prop : SurvivalProps)
	{
		TestEqual(TEXT("SurvivalSet prop condition is COND_OwnerOnly"), Prop.Condition, COND_OwnerOnly);
	}

	// 2. 验证 DailyEnergy PreAttributeBaseChange 上下界钳制
	ASC->SetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute(), 120.0f);
	ASC->SetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute(), 250.0f);
	TestEqual(TEXT("DailyEnergy clamped to MaxDailyEnergy (120)"), DailyEnergySet->GetDailyEnergy(), 120.0f);

	ASC->SetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute(), -30.0f);
	TestEqual(TEXT("DailyEnergy clamped to 0 on negative input"), DailyEnergySet->GetDailyEnergy(), 0.0f);

	ASC->SetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute(), -10.0f);
	TestEqual(TEXT("MaxDailyEnergy clamped >= 0 on negative input"), DailyEnergySet->GetMaxDailyEnergy(), 0.0f);

	ASC->SetNumericAttributeBase(DailyEnergySet->GetMaxDailyEnergyAttribute(), 120.0f);
	ASC->SetNumericAttributeBase(DailyEnergySet->GetDailyEnergyAttribute(), 80.0f);

	// 3. 验证 SurvivalAttributeSet 上下界钳制
	const FCGAS_FeatureConfig& Config = UCGAS_DeveloperSettings::GetActiveConfig();
	const float MinTemp = FMath::Min(Config.MinPlayerTemperatureCelsius, Config.MaxPlayerTemperatureCelsius);
	const float MaxTemp = FMath::Max(Config.MinPlayerTemperatureCelsius, Config.MaxPlayerTemperatureCelsius);

	ASC->SetNumericAttributeBase(SurvivalSet->GetHumidityAttribute(), 150.0f);
	TestEqual(TEXT("Humidity clamped to 100"), SurvivalSet->GetHumidity(), 100.0f);
	ASC->SetNumericAttributeBase(SurvivalSet->GetHumidityAttribute(), -20.0f);
	TestEqual(TEXT("Humidity clamped to 0"), SurvivalSet->GetHumidity(), 0.0f);

	ASC->SetNumericAttributeBase(SurvivalSet->GetHungerAttribute(), 200.0f);
	TestEqual(TEXT("Hunger clamped to 100"), SurvivalSet->GetHunger(), 100.0f);
	ASC->SetNumericAttributeBase(SurvivalSet->GetHungerAttribute(), -5.0f);
	TestEqual(TEXT("Hunger clamped to 0"), SurvivalSet->GetHunger(), 0.0f);

	ASC->SetNumericAttributeBase(SurvivalSet->GetEffectiveMaxStaminaAttribute(), -50.0f);
	TestEqual(TEXT("EffectiveMaxStamina clamped to 0"), SurvivalSet->GetEffectiveMaxStamina(), 0.0f);

	ASC->SetNumericAttributeBase(SurvivalSet->GetTemperatureAttribute(), MaxTemp + 500.0f);
	TestEqual(TEXT("Temperature clamped to MaxTemp"), SurvivalSet->GetTemperature(), MaxTemp);
	ASC->SetNumericAttributeBase(SurvivalSet->GetTemperatureAttribute(), MinTemp - 500.0f);
	TestEqual(TEXT("Temperature clamped to MinTemp"), SurvivalSet->GetTemperature(), MinTemp);

	// 4. NaN / +Inf / -Inf 注入免疫测试 (覆盖 SetNumericAttributeBase 与 Instant GE 两条写路径)
	const float NonFiniteValues[] = {
		std::numeric_limits<float>::quiet_NaN(),
		std::numeric_limits<float>::infinity(),
		-std::numeric_limits<float>::infinity()
	};

	const FGameplayAttribute AllGuardedAttrs[] = {
		DailyEnergySet->GetMaxDailyEnergyAttribute(),
		DailyEnergySet->GetDailyEnergyAttribute(),
		SurvivalSet->GetTemperatureAttribute(),
		SurvivalSet->GetHumidityAttribute(),
		SurvivalSet->GetHungerAttribute(),
		SurvivalSet->GetEffectiveMaxStaminaAttribute()
	};

	auto ApplyInstantModGE = [&](const FGameplayAttribute& Attr, EGameplayModOp::Type Op, float Mag)
	{
		UGameplayEffect* GE = NewObject<UGameplayEffect>(GetTransientPackage());
		GE->DurationPolicy = EGameplayEffectDurationType::Instant;
		FGameplayModifierInfo Mod;
		Mod.Attribute = Attr;
		Mod.ModifierOp = Op;
		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Mag));
		GE->Modifiers.Add(Mod);
		ASC->ApplyGameplayEffectToSelf(GE, 1.0f, ASC->MakeEffectContext());
	};

	for (const float BadVal : NonFiniteValues)
	{
		for (const FGameplayAttribute& Attr : AllGuardedAttrs)
		{
			ASC->SetNumericAttributeBase(Attr, BadVal);
			TestTrue(FString::Printf(TEXT("%s finite after SetNumericAttributeBase non-finite injection"), *Attr.GetName()),
				FMath::IsFinite(ASC->GetNumericAttribute(Attr)) && FMath::IsFinite(ASC->GetNumericAttributeBase(Attr)));

			ApplyInstantModGE(Attr, EGameplayModOp::Override, BadVal);
			TestTrue(FString::Printf(TEXT("%s finite after Instant Override GE non-finite injection"), *Attr.GetName()),
				FMath::IsFinite(ASC->GetNumericAttribute(Attr)) && FMath::IsFinite(ASC->GetNumericAttributeBase(Attr)));

			ApplyInstantModGE(Attr, EGameplayModOp::Additive, BadVal);
			TestTrue(FString::Printf(TEXT("%s finite after Instant Additive GE non-finite injection"), *Attr.GetName()),
				FMath::IsFinite(ASC->GetNumericAttribute(Attr)) && FMath::IsFinite(ASC->GetNumericAttributeBase(Attr)));
		}
	}

	// 验证最终全部属性仍处于安全有效区间
	TestTrue(TEXT("Final DailyEnergy in [0, MaxDailyEnergy]"),
		DailyEnergySet->GetDailyEnergy() >= 0.0f && DailyEnergySet->GetDailyEnergy() <= DailyEnergySet->GetMaxDailyEnergy());
	TestTrue(TEXT("Final Temperature in [MinTemp, MaxTemp]"),
		SurvivalSet->GetTemperature() >= MinTemp && SurvivalSet->GetTemperature() <= MaxTemp);
	TestTrue(TEXT("Final Humidity in [0, 100]"),
		SurvivalSet->GetHumidity() >= 0.0f && SurvivalSet->GetHumidity() <= 100.0f);
	TestTrue(TEXT("Final Hunger in [0, 100]"),
		SurvivalSet->GetHunger() >= 0.0f && SurvivalSet->GetHunger() <= 100.0f);
	TestTrue(TEXT("Final EffectiveMaxStamina >= 0"),
		SurvivalSet->GetEffectiveMaxStamina() >= 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
