// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Modules/CGAS_CharacterInitializer.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Actors/CGAS_CharacterBase.h"
#include "Actors/CGAS_PlayerCharacter.h"
#include "Actors/CGAS_PlayerState.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Types/CGAS_Tags.h"
#include "Abilities/GameplayAbility.h"
#include "Tests/CGAS_TestScaffold.h"

// -----------------------------------------------------------------------------
// Test 1: FullGAS Character Basic Initialization (AttributeSets, Abilities, ReplicationMode)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_InitFullGASBasicTest, "CoreGAS.CM.Initializer.FullGAS_Basic", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitFullGASBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* TestActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TestActor"), TestActor)) return false;
	TestActor->SetRole(ROLE_Authority);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(TestActor);
	TestActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(TestActor, TestActor);

	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(TestActor);
	UCGAS_FullProfile* Full = ClassInfo->GetOrCreateFullProfile();
	Full->ReplicationMode = EGameplayEffectReplicationMode::Mixed;
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_ResourceSet::StaticClass()));

	Full->DefaultAbilities.Add(FCGAS_GrantedAbility(TSoftClassPtr<UGameplayAbility>(UGameplayAbility::StaticClass()), CGAS_Tags::Input::LMB, 1));

	// 执行初始化管线
	const ECGAS_InitResult Result = UCGAS_CharacterInitializer::InitializeCharacter(TestActor, ClassInfo, true);
	TestEqual(TEXT("Init result Success"), Result, ECGAS_InitResult::Success);

	// 验证 ReplicationMode
	TestEqual(TEXT("ReplicationMode applied"), ASC->ReplicationMode, EGameplayEffectReplicationMode::Mixed);

	// 验证 AttributeSet 已授予
	TestNotNull(TEXT("VitalSet granted"), ASC->GetSet<UCGAS_VitalSet>());
	TestNotNull(TEXT("ResourceSet granted"), ASC->GetSet<UCGAS_ResourceSet>());

	// 验证能力已授予且携带 Tag
	bool bFoundAbility = false;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.Ability && Spec.Ability->GetClass() == UGameplayAbility::StaticClass())
		{
			if (Spec.GetDynamicSpecSourceTags().HasTagExact(CGAS_Tags::Input::LMB))
			{
				bFoundAbility = true;
				break;
			}
		}
	}
	TestTrue(TEXT("DefaultAbility granted with Input Tag"), bFoundAbility);

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: FullGAS Player Respawn Idempotency (No duplicate sets, no duplicate abilities)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_InitIdempotencyTest, "CoreGAS.CM.Initializer.FullGAS_Idempotency", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	ACGAS_PlayerState* PS = Scope.GetWorld()->SpawnActor<ACGAS_PlayerState>();
	if (!TestNotNull(TEXT("PlayerState"), PS)) return false;

	ACGAS_PlayerCharacter* PawnA = Scope.GetWorld()->SpawnActor<ACGAS_PlayerCharacter>();
	if (!TestNotNull(TEXT("PawnA"), PawnA)) return false;

	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(PS);
	UCGAS_FullProfile* Full = ClassInfo->GetOrCreateFullProfile();
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));

	Full->DefaultAbilities.Add(FCGAS_GrantedAbility(TSoftClassPtr<UGameplayAbility>(UGameplayAbility::StaticClass()), CGAS_Tags::Input::LMB, 1));

	// 1. 首次初始化 PawnA
	ECGAS_InitResult Res1 = UCGAS_CharacterInitializer::InitializePlayer(nullptr, PS, PawnA, ClassInfo, true);
	TestEqual(TEXT("First init succeeds"), Res1, ECGAS_InitResult::Success);

	UAbilitySystemComponent* ASC = PS->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("PlayerState ASC valid"), ASC)) return false;
	const int32 InitialSetCount = ASC->GetSpawnedAttributes().Num();
	const int32 InitialAbilityCount = ASC->GetActivatableAbilities().Num();
	TestTrue(TEXT("Initial set count > 0"), InitialSetCount > 0);
	TestTrue(TEXT("Initial ability count > 0"), InitialAbilityCount > 0);

	// 2. 模拟 Pawn 死亡销毁，生成重生的 PawnB
	ACGAS_PlayerCharacter* PawnB = Scope.GetWorld()->SpawnActor<ACGAS_PlayerCharacter>();
	if (!TestNotNull(TEXT("PawnB"), PawnB)) return false;

	// 再次调用 InitializePlayer 模拟重生触发：返回 AlreadyInitialized 并完成新 Avatar 重绑 [CGAS-P1-27]
	ECGAS_InitResult Res2 = UCGAS_CharacterInitializer::InitializePlayer(nullptr, PS, PawnB, ClassInfo, true);
	TestEqual(TEXT("Respawn init returns AlreadyInitialized"), Res2, ECGAS_InitResult::AlreadyInitialized);
	TestEqual(TEXT("Respawn rebinds ASC AvatarActor to PawnB"), ASC->GetAvatarActor(), static_cast<AActor*>(PawnB));
	TestTrue(TEXT("Respawned PawnB marked ready"), PawnB->IsCharacterReady());

	// 3. 幂等性断言：属性集数量与能力数量完全不变，不发生重复授予
	TestEqual(TEXT("Spawned attributes count unchanged"), ASC->GetSpawnedAttributes().Num(), InitialSetCount);
	TestEqual(TEXT("Activatable abilities count unchanged"), ASC->GetActivatableAbilities().Num(), InitialAbilityCount);

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: SimGAS NPC Basic Initialization (NPCComponent auto-mount, stats, tags, rules)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_InitSimGASBasicTest, "CoreGAS.CM.Initializer.SimGAS_Basic", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitSimGASBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* NPCActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("NPCActor"), NPCActor)) return false;
	NPCActor->SetRole(ROLE_Authority);

	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(NPCActor);
	FSGAS_StatConfig HungerConfig;
	HungerConfig.MaxValue = 200;
	HungerConfig.DefaultValue = 80;
	StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(NPCActor);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::State::Root);
	TagReg->RebuildFromScannedRoots();
	TestTrue(TEXT("Hungry tag registered in TagRegistry"), TagReg->GetBitIndex(CGAS_Tags::Sim::State::Hungry) != INDEX_NONE);

	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_SimProfile* Sim = ClassInfo->GetOrCreateSimProfile();
	Sim->StatRegistryOverride = StatReg;
	Sim->InitialStatOverrides.Add(FSGAS_StatId(CGAS_Tags::Sim::Stat::Hunger), 135);
	Sim->InitialTags.AddTag(CGAS_Tags::Sim::State::Hungry);
	Sim->bAutoSimulate = false;

	// 1. 执行初始化管线，验证 NPCComponent 自动挂载与属性覆盖
	ECGAS_InitResult Result = UCGAS_CharacterInitializer::InitializeCharacter(NPCActor, ClassInfo, true);
	TestEqual(TEXT("SimGAS init Success"), Result, ECGAS_InitResult::Success);

	USGAS_NPCComponent* Comp = NPCActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!TestNotNull(TEXT("NPCComponent auto mounted"), Comp)) return false;
	TestEqual(TEXT("StatRegistry matches override"), Comp->StatRegistry.Get(), StatReg);
	TestEqual(TEXT("Initial stat override applied"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(135));
	TestFalse(TEXT("AutoSimulate correctly set to false"), Comp->bAutoSimulate);

	// 2. 验证预先配置 TagRegistry 时，InitialTags 在初始化阶段被真实写入位图
	AActor* TaggedNPCActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TaggedNPCActor"), TaggedNPCActor)) return false;
	TaggedNPCActor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* PreComp = FCGAS_TestScaffold::AddSimNPCComponent(TaggedNPCActor);
	if (!TestNotNull(TEXT("PreComp"), PreComp)) return false;
	PreComp->TagRegistry = TagReg;

	const ECGAS_InitResult TaggedResult = UCGAS_CharacterInitializer::InitializeCharacter(TaggedNPCActor, ClassInfo, true);
	TestEqual(TEXT("SimGAS init with TagRegistry Success"), TaggedResult, ECGAS_InitResult::Success);
	TestTrue(TEXT("InitialTags applied into SimNPC bitmap"), PreComp->HasTag(CGAS_Tags::Sim::State::Hungry));
	TestEqual(TEXT("Tagged NPC stat override applied"), PreComp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(135));

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: SimGAS NPC Dynamic Reinitialization (ReinitializeNPC)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_InitNPCReinitTest, "CoreGAS.CM.Initializer.NPC_Reinitialize", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitNPCReinitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* NPCActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("NPCActor"), NPCActor)) return false;
	NPCActor->SetRole(ROLE_Authority);

	USGAS_StatRegistry* StatReg1 = NewObject<USGAS_StatRegistry>(NPCActor);
	FSGAS_StatConfig HungerConfig1;
	HungerConfig1.MaxValue = 200;
	HungerConfig1.DefaultValue = 50;
	StatReg1->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig1);

	UCGAS_CharacterClassInfo* ClassInfo1 = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_SimProfile* Sim1 = ClassInfo1->GetOrCreateSimProfile();
	Sim1->StatRegistryOverride = StatReg1;
	Sim1->InitialStatOverrides.Add(FSGAS_StatId(CGAS_Tags::Sim::Stat::Hunger), 60);

	// 初始为 ClassInfo1
	UCGAS_CharacterInitializer::InitializeCharacter(NPCActor, ClassInfo1, true);
	USGAS_NPCComponent* Comp = NPCActor->FindComponentByClass<USGAS_NPCComponent>();
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;
	TestEqual(TEXT("Hunger is 60 initially"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));

	// 动态切换到 ClassInfo2
	USGAS_StatRegistry* StatReg2 = NewObject<USGAS_StatRegistry>(NPCActor);
	FSGAS_StatConfig HungerConfig2;
	HungerConfig2.MaxValue = 200;
	HungerConfig2.DefaultValue = 100;
	StatReg2->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig2);

	UCGAS_CharacterClassInfo* ClassInfo2 = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_SimProfile* Sim2 = ClassInfo2->GetOrCreateSimProfile();
	Sim2->StatRegistryOverride = StatReg2;
	Sim2->InitialStatOverrides.Add(FSGAS_StatId(CGAS_Tags::Sim::Stat::Hunger), 180);

	// 执行重新初始化
	ECGAS_InitResult ReinitResult = UCGAS_CharacterInitializer::ReinitializeNPC(NPCActor, ClassInfo2);
	TestEqual(TEXT("Reinit Success"), ReinitResult, ECGAS_InitResult::Success);

	// 验证属性表与数值已成功切换至新资产
	TestEqual(TEXT("StatRegistry updated"), Comp->StatRegistry.Get(), StatReg2);
	TestEqual(TEXT("Hunger updated to 180"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(180));

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: PromoteSimToFull Missing Health/Energy Safety (Edge Case 2)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_InitPromoteMissingHealthSafetyTest,
	"CoreGAS.CM.Initializer.PromoteSimToFull_MissingHealthSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitPromoteMissingHealthSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* NPCActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("NPCActor"), NPCActor)) return false;
	NPCActor->SetRole(ROLE_Authority);

	// SimGAS NPC 只配置了 Hunger 与 Mood，未配置 Health 与 Energy
	USGAS_NPCComponent* Comp = NewObject<USGAS_NPCComponent>(NPCActor);
	NPCActor->AddOwnedComponent(Comp);
	Comp->RegisterComponent();

	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(NPCActor);
	FSGAS_StatConfig HungerConfig;
	HungerConfig.MaxValue = 100;
	HungerConfig.DefaultValue = 80;
	StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);
	Comp->StatRegistry = StatReg;
	Comp->InitializeFromRegistry();

	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_FullProfile* Full = ClassInfo->GetOrCreateFullProfile();
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_ResourceSet::StaticClass()));

	// 执行晋升
	const ECGAS_InitResult Result = UCGAS_CharacterInitializer::PromoteSimToFull(NPCActor, ClassInfo);
	TestEqual(TEXT("Promote result Success"), Result, ECGAS_InitResult::Success);

	UCGAS_AbilitySystemComponent* ASC = NPCActor->FindComponentByClass<UCGAS_AbilitySystemComponent>();
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;

	const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>();
	if (!TestNotNull(TEXT("VitalSet exists"), VitalSet)) return false;

	// 核心验证：未配置 Sim Health 时，FullGAS 的初始生命值绝不能被强制抹成 0.0f
	TestTrue(TEXT("Health is preserved (> 0.0f, not wiped to 0)"), VitalSet->GetHealth() > 0.f);

	const UCGAS_ResourceSet* ResourceSet = ASC->GetSet<UCGAS_ResourceSet>();
	if (!TestNotNull(TEXT("ResourceSet exists"), ResourceSet)) return false;
	TestTrue(TEXT("Stamina is preserved (> 0.0f, not wiped to 0)"), ResourceSet->GetStamina() > 0.f);

	// 验证降级回 SimGAS 对称性及状态位恢复与安全重调度
	const ECGAS_InitResult DemoteResult = UCGAS_CharacterInitializer::DemoteFullToSim(NPCActor, ClassInfo);
	TestEqual(TEXT("Demote result Success"), DemoteResult, ECGAS_InitResult::Success);
	TestFalse(TEXT("Promoted flag cleared"), Comp->IsPromotedToFullGAS());
	TestTrue(TEXT("Sim Health remains untouched (0 when unconfigured)"), Comp->GetStat(ESGAS_Stat::Health) == 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: FullGAS Character Dynamic Reinitialization (ReinitializeNPC)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_InitFullGASReinitializeTest,
	"CoreGAS.CM.Initializer.FullGAS_Reinitialize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitFullGASReinitializeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* FullActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("FullActor"), FullActor)) return false;
	FullActor->SetRole(ROLE_Authority);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(FullActor);
	FullActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(FullActor, FullActor);

	// 1. 初始为 ClassInfo1 (Health = 100)
	UCGAS_CharacterClassInfo* ClassInfo1 = NewObject<UCGAS_CharacterClassInfo>(FullActor);
	UCGAS_FullProfile* Full1 = ClassInfo1->GetOrCreateFullProfile();
	Full1->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));
	FCGAS_InitialAttributeOverride Override1;
	Override1.Attribute = UCGAS_VitalSet::GetHealthAttribute();
	Override1.InitialValue = FScalableFloat(100.0f);
	Full1->InitialAttributeOverrides.Add(Override1);

	const ECGAS_InitResult InitResult1 = UCGAS_CharacterInitializer::InitializeCharacter(FullActor, ClassInfo1, true);
	TestEqual(TEXT("Initial Init Success"), InitResult1, ECGAS_InitResult::Success);

	const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>();
	if (!TestNotNull(TEXT("VitalSet exists"), VitalSet)) return false;
	TestEqual(TEXT("Initial Health is 100"), VitalSet->GetHealth(), 100.0f);

	const FGameplayTag InitializedTag = CGAS_Tags::State::Initialized.GetTag();
	TestTrue(TEXT("ASC has Initialized tag"), InitializedTag.IsValid() && ASC->HasMatchingGameplayTag(InitializedTag));

	// 2. 动态换表为 ClassInfo2 (MaxHealth = 300, Health = 250)
	UCGAS_CharacterClassInfo* ClassInfo2 = NewObject<UCGAS_CharacterClassInfo>(FullActor);
	UCGAS_FullProfile* Full2 = ClassInfo2->GetOrCreateFullProfile();
	Full2->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));
	FCGAS_InitialAttributeOverride MaxOverride2;
	MaxOverride2.Attribute = UCGAS_VitalSet::GetMaxHealthAttribute();
	MaxOverride2.InitialValue = FScalableFloat(300.0f);
	Full2->InitialAttributeOverrides.Add(MaxOverride2);
	FCGAS_InitialAttributeOverride Override2;
	Override2.Attribute = UCGAS_VitalSet::GetHealthAttribute();
	Override2.InitialValue = FScalableFloat(250.0f);
	Full2->InitialAttributeOverrides.Add(Override2);

	const ECGAS_InitResult ReinitResult = UCGAS_CharacterInitializer::ReinitializeNPC(FullActor, ClassInfo2);
	TestEqual(TEXT("ReinitializeNPC Success"), ReinitResult, ECGAS_InitResult::Success);

	// 核心断言：换表后 MaxHealth 成功更新为 300.0f，Health 成功更新为 250.0f
	TestEqual(TEXT("Reinitialized MaxHealth updated to 300"), VitalSet->GetMaxHealth(), 300.0f);
	TestEqual(TEXT("Reinitialized Health updated to 250"), VitalSet->GetHealth(), 250.0f);
	TestTrue(TEXT("ASC still has Initialized tag after re-init"), InitializedTag.IsValid() && ASC->HasMatchingGameplayTag(InitializedTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 7: Promoted NPC Reinitialization & Demotion Recovery
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_InitPromotedNPCReinitializeTest,
	"CoreGAS.CM.Initializer.PromotedNPC_Reinitialize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_InitPromotedNPCReinitializeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FCGAS_TestWorldScope Scope(EWorldType::Game);
	if (!TestTrue(TEXT("World created"), Scope.IsValid())) return false;

	AActor* NPCActor = Scope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("NPCActor"), NPCActor)) return false;
	NPCActor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* Comp = NewObject<USGAS_NPCComponent>(NPCActor);
	NPCActor->AddOwnedComponent(Comp);
	Comp->RegisterComponent();

	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(NPCActor);
	FSGAS_StatConfig HealthConfig;
	HealthConfig.MaxValue = 100;
	HealthConfig.DefaultValue = 100;
	StatReg->StatConfigs.Add(ESGAS_Stat::Health, HealthConfig);
	Comp->StatRegistry = StatReg;
	Comp->InitializeFromRegistry();

	// 1. 先晋升为 FullGAS
	UCGAS_CharacterClassInfo* CombatClassInfo = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_FullProfile* Full = CombatClassInfo->GetOrCreateFullProfile();
	Full->AttributeSets.Add(TSoftClassPtr<UAttributeSet>(UCGAS_VitalSet::StaticClass()));
	const ECGAS_InitResult PromoteResult = UCGAS_CharacterInitializer::PromoteSimToFull(NPCActor, CombatClassInfo);
	TestEqual(TEXT("Promote Success"), PromoteResult, ECGAS_InitResult::Success);
	TestTrue(TEXT("Promoted flag true"), Comp->IsPromotedToFullGAS());

	// 2. 调用 ReinitializeNPC 换表为纯 SimGAS 角色 (PeacefulNPC)
	UCGAS_CharacterClassInfo* SimClassInfo = NewObject<UCGAS_CharacterClassInfo>(NPCActor);
	UCGAS_SimProfile* Sim = SimClassInfo->GetOrCreateSimProfile();
	Sim->InitialStatOverrides.Add(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Health), 60);

	const ECGAS_InitResult ReinitResult = UCGAS_CharacterInitializer::ReinitializeNPC(NPCActor, SimClassInfo);
	TestEqual(TEXT("ReinitializeNPC to Sim Success"), ReinitResult, ECGAS_InitResult::Success);

	// 3. 验证 Promoted 标记已自动复位，Sim 状态与生命值正确更新
	TestFalse(TEXT("Promoted flag reset to false"), Comp->IsPromotedToFullGAS());
	TestEqual(TEXT("Sim Health reset to 60"), Comp->GetStat(ESGAS_Stat::Health), static_cast<uint8>(60));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
