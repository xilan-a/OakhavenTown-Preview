// Copyright Cooker. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"

namespace
{
	struct FCGAS_AttributeSetFixture
	{
		FCGAS_TestWorldScope WorldScope{ EWorldType::Game };
		UWorld* World = nullptr;
		AActor* SourceActor = nullptr;
		AActor* TargetActor = nullptr;
		UCGAS_AbilitySystemComponent* SourceASC = nullptr;
		UCGAS_AbilitySystemComponent* TargetASC = nullptr;
		UCGAS_AttributeSet* Attributes = nullptr;

		FCGAS_AttributeSetFixture()
		{
			World = WorldScope.GetWorld();
			if (!World) return;

			FCGAS_TestActorWithASC SourceCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
			FCGAS_TestActorWithASC TargetCtx = FCGAS_TestScaffold::CreateActorWithASC(World, true);
			SourceActor = SourceCtx.OwnerActor;
			SourceASC = SourceCtx.ASC;
			TargetActor = TargetCtx.OwnerActor;
			TargetASC = TargetCtx.ASC;
			Attributes = TargetCtx.AttributeSet;
		}

		bool IsValid() const
		{
			return World && SourceActor && TargetActor && SourceASC && TargetASC && Attributes;
		}
	};
}

/**
 * 1. 验证 MaxHealth 下限强制 >= 1.0f 及生命值钳制区间 [0, MaxHealth]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetMaxHealthLowerBoundTest,
	"CoreGAS.AttributeSet.MaxHealthLowerBound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetMaxHealthLowerBoundTest::RunTest(const FString& Parameters)
{
	FCGAS_AttributeSetFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AttributeSet* Attr = Fixture.Attributes;
	UAbilitySystemComponent* ASC = Fixture.TargetASC;

	// 尝试将 MaxHealth 设为负数与 0
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), -50.0f);
	TestTrue(TEXT("MaxHealth lower bound >= 1.0f on negative input"), Attr->GetMaxHealth() >= 1.0f);

	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 0.0f);
	TestTrue(TEXT("MaxHealth lower bound >= 1.0f on zero input"), Attr->GetMaxHealth() >= 1.0f);

	// 验证 Health 自动钳制在 [0, MaxHealth]
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 200.0f);
	TestEqual(TEXT("Health clamped to MaxHealth when over target"), Attr->GetHealth(), 100.0f);

	ASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), -50.0f);
	TestEqual(TEXT("Health clamped to 0 when negative"), Attr->GetHealth(), 0.0f);

	return true;
}

/**
 * 2. 验证 MaxHealth / MaxStamina 上限变化时的三种扩展策略：Keep, KeepRatio, FillDelta
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetMaxScalingPoliciesTest,
	"CoreGAS.AttributeSet.MaxScalingPolicies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetMaxScalingPoliciesTest::RunTest(const FString& Parameters)
{
	FCGAS_AttributeSetFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AttributeSet* Attr = Fixture.Attributes;
	UAbilitySystemComponent* ASC = Fixture.TargetASC;

	// --- 策略 A: Keep (保持当前绝对数值) ---
	Attr->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::Keep);
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 50.0f);

	// 上限从 100 增至 200
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 200.0f);
	TestEqual(TEXT("Keep policy: Health remains unchanged on MaxHealth increase"), Attr->GetHealth(), 50.0f);

	// --- 策略 B: KeepRatio (保持比例) ---
	Attr->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::KeepRatio);
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 50.0f); // 50%

	// 上限从 100 增至 200 -> 当前值应变为 100 (50%)
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 200.0f);
	TestEqual(TEXT("KeepRatio policy: Health scales proportionally on MaxHealth increase"), Attr->GetHealth(), 100.0f);

	// 上限从 200 降至 80 -> 当前值应变为 40 (50%)
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 80.0f);
	TestEqual(TEXT("KeepRatio policy: Health scales proportionally on MaxHealth decrease"), Attr->GetHealth(), 40.0f);

	// --- 策略 C: FillDelta (增加等量差值) ---
	Attr->SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy::FillDelta);
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	ASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 50.0f);

	// 上限从 100 增至 200 (+100) -> 当前值应为 50 + 100 = 150
	ASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 200.0f);
	TestEqual(TEXT("FillDelta policy: Health increases by exact delta"), Attr->GetHealth(), 150.0f);

	return true;
}

/**
 * 3. 验证 Meta 伤害管线 (IncomingDamage 结算、钳制与委托广播)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetDamagePipelineTest,
	"CoreGAS.AttributeSet.DamagePipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetDamagePipelineTest::RunTest(const FString& Parameters)
{
	FCGAS_AttributeSetFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AttributeSet* Attr = Fixture.Attributes;
	UAbilitySystemComponent* TargetASC = Fixture.TargetASC;
	UAbilitySystemComponent* SourceASC = Fixture.SourceASC;

	TargetASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	TargetASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 100.0f);

	struct FDamageObserver
	{
		int32 BroadcastCount = 0;
		float LastMagnitude = 0.0f;
		float LastOldHealth = 0.0f;
		float LastNewHealth = 0.0f;
		AActor* LastInstigator = nullptr;
	} Observer;

	Attr->OnHealthChanged.AddLambda([&Observer](AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldVal, float NewVal)
	{
		Observer.BroadcastCount++;
		Observer.LastMagnitude = Magnitude;
		Observer.LastOldHealth = OldVal;
		Observer.LastNewHealth = NewVal;
		Observer.LastInstigator = Instigator;
	});

	// 施加 35 点即时伤害
	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddInstigator(Fixture.SourceActor, Fixture.SourceActor);

	FGameplayEffectSpecHandle SpecHandle = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 35.0f, Context);
	if (!TestTrue(TEXT("Damage spec is valid"), SpecHandle.IsValid())) return false;

	TargetASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

	TestEqual(TEXT("Health reduced by 35"), Attr->GetHealth(), 65.0f);
	TestEqual(TEXT("IncomingDamage reset to 0"), Attr->GetIncomingDamage(), 0.0f);
	TestEqual(TEXT("OnHealthChanged fired once"), Observer.BroadcastCount, 1);
	TestEqual(TEXT("OnHealthChanged magnitude is 35"), Observer.LastMagnitude, 35.0f);
	TestEqual(TEXT("OnHealthChanged OldHealth is 100"), Observer.LastOldHealth, 100.0f);
	TestEqual(TEXT("OnHealthChanged NewHealth is 65"), Observer.LastNewHealth, 65.0f);
	TestEqual(TEXT("OnHealthChanged instigator matches"), Observer.LastInstigator, Fixture.SourceActor);

	// 施加过量致死伤害 150 点 -> Health 应截断至 0 而非负数
	FGameplayEffectSpecHandle LethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 150.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*LethalSpec.Data.Get());

	TestEqual(TEXT("Health clamped to 0 on lethal damage"), Attr->GetHealth(), 0.0f);
	TestEqual(TEXT("IncomingDamage reset to 0 after lethal damage"), Attr->GetIncomingDamage(), 0.0f);

	return true;
}

/**
 * 4. 验证 OnOutOfHealth 仅在致死击杀瞬间触发一次，死亡状态拦截普通治疗，显式复活后允许恢复并再次触发死亡
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetSingleOutOfHealthTriggerTest,
	"CoreGAS.AttributeSet.SingleOutOfHealthTrigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetSingleOutOfHealthTriggerTest::RunTest(const FString& Parameters)
{
	FCGAS_AttributeSetFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AttributeSet* Attr = Fixture.Attributes;
	UCGAS_AbilitySystemComponent* TargetASC = Fixture.TargetASC;
	UCGAS_AbilitySystemComponent* SourceASC = Fixture.SourceASC;

	TargetASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	TargetASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 50.0f);

	int32 OutOfHealthCount = 0;
	Attr->OnOutOfHealth.AddLambda([&OutOfHealthCount](AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float FatalMagnitude)
	{
		OutOfHealthCount++;
	});

	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddInstigator(Fixture.SourceActor, Fixture.SourceActor);

	// 第一次伤害 30 点 (非致死) -> 不应触发 OnOutOfHealth
	FGameplayEffectSpecHandle NonLethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 30.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*NonLethalSpec.Data.Get());
	TestEqual(TEXT("OnOutOfHealth not fired on non-lethal damage"), OutOfHealthCount, 0);

	// 第二次伤害 40 点 (致死，50-30=20血，造成40点伤害) -> 触发一次 OnOutOfHealth
	FGameplayEffectSpecHandle LethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 40.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*LethalSpec.Data.Get());
	TestEqual(TEXT("OnOutOfHealth fired exactly once on death"), OutOfHealthCount, 1);
	TestTrue(TEXT("Dead state tag granted"), TargetASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));

	// 第三次伤害 50 点 (已处于死亡状态) -> 禁止重复触发 OnOutOfHealth
	FGameplayEffectSpecHandle OverkillSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 50.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*OverkillSpec.Data.Get());
	TestEqual(TEXT("OnOutOfHealth NOT fired repeatedly while dead"), OutOfHealthCount, 1);

	// [CGAS-P1-05] 处于 State.Dead 时，普通治疗被拦截，防止残余 HoT/AoE 自动复活尸体
	FGameplayEffectSpecHandle BlockedHealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(SourceASC, 30.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*BlockedHealSpec.Data.Get());
	TestEqual(TEXT("Normal healing blocked while State.Dead is active"), Attr->GetHealth(), 0.0f);
	TestTrue(TEXT("State.Dead remains active after blocked healing"), TargetASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));
	TestTrue(TEXT("OutOfHealth flag remains set while dead"), Attr->HasBroadcastedOutOfHealth());

	// 显式复活流程：清除 State.Dead 并重置 OutOfHealth 状态后再施加治疗
	TargetASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
	Attr->ResetOutOfHealthState();
	TestFalse(TEXT("Dead state tag cleared on revive"), TargetASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));

	FGameplayEffectSpecHandle HealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(SourceASC, 30.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*HealSpec.Data.Get());
	TestEqual(TEXT("Health restored to 30 after explicit revive"), Attr->GetHealth(), 30.0f);
	TestFalse(TEXT("OutOfHealth state reset on recovery"), Attr->HasBroadcastedOutOfHealth());

	// 再次施加致死伤害 50 点 -> 应能再次触发 OnOutOfHealth
	FGameplayEffectSpecHandle SecondLethal = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceASC, 50.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*SecondLethal.Data.Get());
	TestEqual(TEXT("OnOutOfHealth fired again after recovery and re-death"), OutOfHealthCount, 2);

	return true;
}

/**
 * 5. 验证 Meta 治疗管线 (IncomingHealing 结算、MaxHealth 钳制与委托广播)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AttributeSetHealingPipelineTest,
	"CoreGAS.AttributeSet.HealingPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AttributeSetHealingPipelineTest::RunTest(const FString& Parameters)
{
	FCGAS_AttributeSetFixture Fixture;
	if (!TestTrue(TEXT("Fixture is valid"), Fixture.IsValid())) return false;

	UCGAS_AttributeSet* Attr = Fixture.Attributes;
	UAbilitySystemComponent* TargetASC = Fixture.TargetASC;
	UAbilitySystemComponent* SourceASC = Fixture.SourceASC;

	TargetASC->SetNumericAttributeBase(Attr->GetMaxHealthAttribute(), 100.0f);
	TargetASC->SetNumericAttributeBase(Attr->GetHealthAttribute(), 30.0f);

	struct FHealingObserver
	{
		int32 BroadcastCount = 0;
		float LastMagnitude = 0.0f;
		float LastOldHealth = 0.0f;
		float LastNewHealth = 0.0f;
	} Observer;

	Attr->OnHealthChanged.AddLambda([&Observer](AActor* Instigator, AActor* Causer, const FGameplayEffectSpec* Spec, float Magnitude, float OldVal, float NewVal)
	{
		Observer.BroadcastCount++;
		Observer.LastMagnitude = Magnitude;
		Observer.LastOldHealth = OldVal;
		Observer.LastNewHealth = NewVal;
	});

	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddInstigator(Fixture.SourceActor, Fixture.SourceActor);

	// 治疗 40 点
	FGameplayEffectSpecHandle HealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(SourceASC, 40.0f, Context);
	if (!TestTrue(TEXT("Heal spec is valid"), HealSpec.IsValid())) return false;

	TargetASC->ApplyGameplayEffectSpecToSelf(*HealSpec.Data.Get());

	TestEqual(TEXT("Health restored to 70"), Attr->GetHealth(), 70.0f);
	TestEqual(TEXT("IncomingHealing reset to 0"), Attr->GetIncomingHealing(), 0.0f);
	TestEqual(TEXT("OnHealthChanged broadcasted once"), Observer.BroadcastCount, 1);
	TestEqual(TEXT("OnHealthChanged magnitude is negative (-40)"), Observer.LastMagnitude, -40.0f);
	TestEqual(TEXT("OnHealthChanged OldHealth is 30"), Observer.LastOldHealth, 30.0f);
	TestEqual(TEXT("OnHealthChanged NewHealth is 70"), Observer.LastNewHealth, 70.0f);

	// 过量治疗 100 点 -> Health 应截断至 MaxHealth (100)
	FGameplayEffectSpecHandle OverhealSpec = UCGAS_GameplayEffect_Healing::MakeHealingSpec(SourceASC, 100.0f, Context);
	TargetASC->ApplyGameplayEffectSpecToSelf(*OverhealSpec.Data.Get());

	TestEqual(TEXT("Health clamped to MaxHealth on overheal"), Attr->GetHealth(), 100.0f);
	TestEqual(TEXT("IncomingHealing reset to 0 on overheal"), Attr->GetIncomingHealing(), 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
