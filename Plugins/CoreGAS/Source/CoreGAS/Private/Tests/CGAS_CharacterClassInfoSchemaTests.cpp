// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CGAS_CharacterClassInfo.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "Data/SGAS_TagRegistry.h"
#include "Modules/CGAS_CharacterInitializer.h"
#include "Components/SGAS_NPCComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Misc/ScopeExit.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "GameplayAbilitySpec.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_StatIdTagMappingTest,
	"CoreGAS.Character.SchemaMigration.StatIdTagMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_StatIdTagMappingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. FromLegacyEnum mapping check
	const FSGAS_StatId HungerId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
	TestTrue(TEXT("Hunger StatId is valid"), HungerId.IsValid());
	TestEqual(TEXT("Hunger tag name"), HungerId.GetTagName(), FName(TEXT("Sim.Stat.Hunger")));
	TestEqual(TEXT("Hunger roundtrip to enum"), HungerId.ToLegacyEnum(), ESGAS_Stat::Hunger);

	const FSGAS_StatId MoodId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood);
	TestTrue(TEXT("Mood StatId is valid"), MoodId.IsValid());
	TestEqual(TEXT("Mood tag name"), MoodId.GetTagName(), FName(TEXT("Sim.Stat.Mood")));
	TestEqual(TEXT("Mood roundtrip to enum"), MoodId.ToLegacyEnum(), ESGAS_Stat::Mood);

	const FSGAS_StatId Rel1Id = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::RelationshipPlayer1);
	TestEqual(TEXT("Rel1 tag name"), Rel1Id.GetTagName(), FName(TEXT("Sim.Stat.Relationship.Player1")));
	TestEqual(TEXT("Rel1 roundtrip to enum"), Rel1Id.ToLegacyEnum(), ESGAS_Stat::RelationshipPlayer1);

	// 2. Non-stat / empty tag to legacy enum
	const FSGAS_StatId NonStatId(CGAS_Tags::State::Dead.GetTag());
	TestEqual(TEXT("Non-stat tag maps to MAX_STATS"), NonStatId.ToLegacyEnum(), ESGAS_Stat::MAX_STATS);

	const FSGAS_StatId EmptyId;
	TestEqual(TEXT("Empty tag maps to MAX_STATS"), EmptyId.ToLegacyEnum(), ESGAS_Stat::MAX_STATS);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_FullGASMigrationTest,
	"CoreGAS.Character.SchemaMigration.FullGAS",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_FullGASMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);
	UCGAS_FullProfile* FullProfile = Info->GetFullProfile();
	if (!TestNotNull(TEXT("FullProfile cast valid"), FullProfile)) return false;

	FCGAS_InitialAttributeOverride Override;
	Override.Attribute = UCGAS_VitalSet::GetHealthAttribute();
	Override.InitialValue = FScalableFloat(250.f);
	FullProfile->InitialAttributeOverrides.Add(Override);

	FCGAS_GrantedAbility Ability;
	Ability.InputTag = CGAS_Tags::Input::Space.GetTag();
	TestTrue(TEXT("Input tag is valid native tag"), Ability.InputTag.IsValid());
	Ability.AbilityLevel = 3;
	FullProfile->DefaultAbilities.Add(Ability);

	TestTrue(TEXT("SchemaVersion is at least 4"), Info->SchemaVersion >= 4);
	TestNotNull(TEXT("Profile instantiated"), Info->Profile.Get());
	TestEqual(TEXT("Runtime mode is FullGAS"), Info->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::FullGAS);

	TestEqual(TEXT("Overrides stored"), FullProfile->InitialAttributeOverrides.Num(), 1);
	if (FullProfile->InitialAttributeOverrides.Num() > 0)
	{
		TestEqual(TEXT("Health override preserved"),
			FullProfile->InitialAttributeOverrides[0].InitialValue.GetValueAtLevel(1.f), 250.f);
	}

	TestEqual(TEXT("Abilities stored"), FullProfile->DefaultAbilities.Num(), 1);
	if (FullProfile->DefaultAbilities.Num() > 0)
	{
		TestEqual(TEXT("Ability level preserved"), FullProfile->DefaultAbilities[0].AbilityLevel, 3);
		TestEqual(TEXT("Ability input tag preserved"), FullProfile->DefaultAbilities[0].InputTag, Ability.InputTag);
	}

	// Verify split AttributeSets injected by default (WP1.2 split sets)
	TestTrue(TEXT("VitalSet included"), FullProfile->AttributeSets.Contains(UCGAS_VitalSet::StaticClass()));
	TestTrue(TEXT("ResourceSet included"), FullProfile->AttributeSets.Contains(UCGAS_ResourceSet::StaticClass()));
	TestTrue(TEXT("CombatSet included"), FullProfile->AttributeSets.Contains(UCGAS_CombatSet::StaticClass()));
	TestTrue(TEXT("MovementSet included"), FullProfile->AttributeSets.Contains(UCGAS_MovementSet::StaticClass()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SimNPCMigrationTest,
	"CoreGAS.Character.SchemaMigration.SimNPC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SimNPCMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile cast valid"), SimProfile)) return false;

	USGAS_StatRegistry* Reg = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	SimProfile->StatRegistryOverride = Reg;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	TestTrue(TEXT("HungryTag is valid native tag"), HungryTag.IsValid());
	SimProfile->InitialTags.AddTag(HungryTag);

	const FSGAS_StatId HungerStatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
	const FSGAS_StatId MoodStatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood);
	SimProfile->InitialStatOverrides.Add(HungerStatId, 80);
	SimProfile->InitialStatOverrides.Add(MoodStatId, 95);
	SimProfile->bAutoSimulate = true;

	TestTrue(TEXT("SchemaVersion is at least 4"), Info->SchemaVersion >= 4);
	TestNotNull(TEXT("Profile instantiated"), Info->Profile.Get());
	TestEqual(TEXT("Runtime mode is SimulatedNPC"), Info->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::SimulatedNPC);

	TestEqual(TEXT("Stat registry override stored"), SimProfile->StatRegistryOverride.Get(), Reg);
	TestTrue(TEXT("InitialTags stored"), SimProfile->InitialTags.HasTagExact(HungryTag));
	TestTrue(TEXT("bAutoSimulate stored"), SimProfile->bAutoSimulate);

	TestTrue(TEXT("Hunger StatId present in map"), SimProfile->InitialStatOverrides.Contains(HungerStatId));
	if (const uint8* HungerVal = SimProfile->InitialStatOverrides.Find(HungerStatId))
	{
		TestEqual(TEXT("Hunger override value is 80"), *HungerVal, static_cast<uint8>(80));
	}

	TestTrue(TEXT("Mood StatId present in map"), SimProfile->InitialStatOverrides.Contains(MoodStatId));
	if (const uint8* MoodVal = SimProfile->InitialStatOverrides.Find(MoodStatId))
	{
		TestEqual(TEXT("Mood override value is 95"), *MoodVal, static_cast<uint8>(95));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ProfileLegacySyncTest,
	"CoreGAS.Character.SchemaMigration.LegacyFieldSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ProfileLegacySyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	UCGAS_FullProfile* FullProfile = Info->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile created"), FullProfile)) return false;

	FCGAS_InitialAttributeOverride Override;
	Override.Attribute = UCGAS_VitalSet::GetHealthAttribute();
	Override.InitialValue = FScalableFloat(300.f);
	FullProfile->InitialAttributeOverrides.Add(Override);

	TestEqual(TEXT("FullProfile InitialAttributeOverrides populated"), FullProfile->InitialAttributeOverrides.Num(), 1);
	if (FullProfile->InitialAttributeOverrides.Num() > 0)
	{
		TestEqual(TEXT("FullProfile Health value matches"),
			FullProfile->InitialAttributeOverrides[0].InitialValue.GetValueAtLevel(1.f), 300.f);
	}
	TestEqual(TEXT("RuntimeMode is FullGAS"), Info->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::FullGAS);

	return true;
}

// -----------------------------------------------------------------------------
// Test: FullGAS AttributeSets Validation (WP-4.3)
// -----------------------------------------------------------------------------
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ClassInfoFullGASValidationTest,
	"CoreGAS.Character.Validation.FullGASAttributeSets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ClassInfoFullGASValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	UCGAS_FullProfile* FullProfile = Info->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile exists"), FullProfile)) return false;

	// 1. 未配置任何 AttributeSets 时应校验失败并报错
	FullProfile->AttributeSets.Empty();
	FDataValidationContext ContextEmpty;
	const EDataValidationResult EmptyResult = Info->IsDataValid(ContextEmpty);
	TestEqual(TEXT("Empty AttributeSets should be Invalid"), EmptyResult, EDataValidationResult::Invalid);
	TestTrue(TEXT("Empty AttributeSets reports errors"), ContextEmpty.GetNumErrors() > 0);

	// 2. 配置 VitalSet 后消除空属性集报错
	FullProfile->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
	FDataValidationContext ContextValid;
	Info->IsDataValid(ContextValid);
	bool bHasEmptySetsError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextValid.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("必须至少配置一个 AttributeSet")))
		{
			bHasEmptySetsError = true;
			break;
		}
	}
	TestFalse(TEXT("Empty AttributeSet error is resolved"), bHasEmptySetsError);

	return true;
}

// -----------------------------------------------------------------------------
// Test: SimulatedNPC Hysteresis Deadlock Detection (WP-4.3)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ClassInfoHysteresisDeadlockTest,
	"CoreGAS.Character.Validation.HysteresisDeadlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ClassInfoHysteresisDeadlockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	UCGAS_SimProfile* SimProfile = Info->GetOrCreateSimProfile();
	if (!TestNotNull(TEXT("SimProfile exists"), SimProfile)) return false;

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());
	if (!TestNotNull(TEXT("RuleSet exists"), RuleSet)) return false;

	// 配置死锁反转规则：GTE 且 Exit > Enter (50 进入, 60 退出 -> 进入即退出死锁)
	FSGAS_StatThreshold DeadlockRule;
	DeadlockRule.Stat = ESGAS_Stat::Energy;
	DeadlockRule.Comparison = ESGAS_ThresholdComparison::GreaterOrEqual;
	DeadlockRule.EnterThreshold = 50;
	DeadlockRule.ExitThreshold = 60; // 错误：Exit > Enter
	DeadlockRule.TagToApply = CGAS_Tags::Sim::Trait::Brave.GetTag();
	TestTrue(TEXT("DeadlockRule TagToApply is valid native tag"), DeadlockRule.TagToApply.IsValid());
	RuleSet->ThresholdRules.Add(DeadlockRule);

	SimProfile->ThresholdRuleSets.Add(RuleSet);

	// 1. 验证反转死锁被检出并报错
	FDataValidationContext ContextDeadlock;
	const EDataValidationResult DeadlockResult = Info->IsDataValid(ContextDeadlock);
	TestEqual(TEXT("Inversion deadlock should be Invalid"), DeadlockResult, EDataValidationResult::Invalid);

	bool bFoundDeadlockError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextDeadlock.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("逻辑颠倒死锁")))
		{
			bFoundDeadlockError = true;
			break;
		}
	}
	TestTrue(TEXT("Detected hysteresis inversion deadlock error"), bFoundDeadlockError);

	// 2. 修正为正常迟滞死区 (Exit = 40 < Enter = 50)
	RuleSet->ThresholdRules[0].ExitThreshold = 40;
	FDataValidationContext ContextFixed;
	Info->IsDataValid(ContextFixed);

	bool bStillHasDeadlockError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextFixed.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("逻辑颠倒死锁")))
		{
			bStillHasDeadlockError = true;
			break;
		}
	}
	TestFalse(TEXT("Deadlock error is resolved after fixing hysteresis threshold"), bStillHasDeadlockError);

	return true;
}

// -----------------------------------------------------------------------------
// Test: Validation of RuleSet->ThresholdRules in ClassInfo (Edge Case 3)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ClassInfoThresholdRulesValidationTest,
	"CoreGAS.Character.Validation.ThresholdRulesFieldValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ClassInfoThresholdRulesValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(GetTransientPackage());
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	UCGAS_SimProfile* SimProfile = Info->GetOrCreateSimProfile();
	if (!TestNotNull(TEXT("SimProfile exists"), SimProfile)) return false;

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());
	if (!TestNotNull(TEXT("RuleSet exists"), RuleSet)) return false;

	// 在 ThresholdRules 中配置死锁反转规则
	FSGAS_StatThreshold DeadlockRule;
	DeadlockRule.Stat = ESGAS_Stat::Energy;
	DeadlockRule.Comparison = ESGAS_ThresholdComparison::GreaterOrEqual;
	DeadlockRule.EnterThreshold = 50;
	DeadlockRule.ExitThreshold = 60; // 错误：Exit > Enter
	DeadlockRule.TagToApply = CGAS_Tags::Sim::Trait::Brave.GetTag();
	TestTrue(TEXT("DeadlockRule TagToApply is valid native tag"), DeadlockRule.TagToApply.IsValid());
	RuleSet->ThresholdRules.Add(DeadlockRule);
	TestEqual(TEXT("ThresholdRules has 1 item"), RuleSet->ThresholdRules.Num(), 1);

	SimProfile->ThresholdRuleSets.Add(RuleSet);

	// 1. 验证新字段 ThresholdRules 中的规则能被 IsDataValid 检出
	FDataValidationContext ContextDeadlock;
	const EDataValidationResult DeadlockResult = Info->IsDataValid(ContextDeadlock);
	TestEqual(TEXT("Inversion deadlock in ThresholdRules should be Invalid"), DeadlockResult, EDataValidationResult::Invalid);

	bool bFoundDeadlockError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextDeadlock.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("逻辑颠倒死锁")))
		{
			bFoundDeadlockError = true;
			break;
		}
	}
	TestTrue(TEXT("Detected hysteresis inversion deadlock error from ThresholdRules"), bFoundDeadlockError);

	// 2. 修正 ThresholdRules 中的迟滞死区
	RuleSet->ThresholdRules[0].ExitThreshold = 40;
	FDataValidationContext ContextFixed;
	Info->IsDataValid(ContextFixed);

	bool bStillHasDeadlockError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextFixed.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("逻辑颠倒死锁")))
		{
			bStillHasDeadlockError = true;
			break;
		}
	}
	TestFalse(TEXT("Deadlock error in ThresholdRules is resolved"), bStillHasDeadlockError);

	return true;
}
#endif // WITH_EDITOR

// -----------------------------------------------------------------------------
// Test 9: Schema V3 Identity, Searchable Tags and Bundles
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_IdentityTest,
	"CoreGAS.Character.SchemaV3.IdentityAndAssetRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_IdentityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_SchemaV3_IdentityTest")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_Hero_Knight"));
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	// 1. 验证 SchemaVersion 为 4 (Schema V4)
	TestEqual(TEXT("SchemaVersion is 4"), Info->SchemaVersion, 4);

	// 2. 身份字段与显示信息 (使用已注册原生 Tag 避免静默空 Tag)
	const FGameplayTag IdentityTag = CGAS_Tags::Sim::Identity::Guard.GetTag();
	const FGameplayTag FactionTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	TestTrue(TEXT("IdentityTag is valid native tag"), IdentityTag.IsValid());
	TestTrue(TEXT("FactionTag is valid native tag"), FactionTag.IsValid());

	Info->CharacterTag = IdentityTag;
	Info->CharacterDisplayName = FText::FromString(TEXT("圣骑士亚瑟"));
	Info->CharacterTitle = FText::FromString(TEXT("光明先驱"));
	Info->FactionTag = FactionTag;

	TestEqual(TEXT("CharacterTag preserved"), Info->CharacterTag, IdentityTag);
	TestEqual(TEXT("FactionTag preserved"), Info->FactionTag, FactionTag);
	TestEqual(TEXT("CharacterDisplayName set"), Info->CharacterDisplayName.ToString(), TEXT("圣骑士亚瑟"));
	TestEqual(TEXT("CharacterTitle set"), Info->CharacterTitle.ToString(), TEXT("光明先驱"));

	// 3. 验证 RuntimeMode 默认为 FullGAS
	TestEqual(TEXT("Default runtime mode is FullGAS"), Info->GetRuntimeMode(), ECGAS_CharacterRuntimeMode::FullGAS);

	// 4. 验证 AssetRegistry 导出的静态标签常量
	TestEqual(TEXT("CharacterTag AssetRegistry Tag Name"), UCGAS_CharacterClassInfo::CharacterTagAssetRegistryTag, FName(TEXT("CharacterTag")));
	TestEqual(TEXT("RuntimeMode AssetRegistry Tag Name"), UCGAS_CharacterClassInfo::RuntimeModeAssetRegistryTag, FName(TEXT("RuntimeMode")));

	return true;
}

// -----------------------------------------------------------------------------
// Test 10: Schema V3 Associated DataAssets and Scope Filtering
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_AssociatedAssetsTest,
	"CoreGAS.Character.SchemaV3.AssociatedAssetsAndScopes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_AssociatedAssetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_SchemaV3_AssocTest")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_Character_Assoc"));
	if (!TestNotNull(TEXT("CharacterClassInfo exists"), Info)) return false;

	USGAS_StatRegistry* StatRegistryAsset = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_TestStatRegistry"));
	if (!TestNotNull(TEXT("StatRegistry exists"), StatRegistryAsset)) return false;

	// 1. 添加并关联 DataAsset
	Info->AddOrUpdateAssociatedDataAssetForEditor(
		USGAS_StatRegistry::StaticClass(),
		StatRegistryAsset,
		ECGAS_AssociatedAssetScope::FullGASOnly);

	TestEqual(TEXT("AssociatedDataAssets count is 1"), Info->AssociatedDataAssets.Num(), 1);

	// 2. 泛型查找 FindAssociatedDataAsset<T>()
	USGAS_StatRegistry* FoundRegistry = Info->FindAssociatedDataAsset<USGAS_StatRegistry>(false);
	TestEqual(TEXT("FindAssociatedDataAsset resolves correctly"), FoundRegistry, StatRegistryAsset);

	// 3. 重复添加同类型，验证幂等更新（不增加重复项）
	Info->AddOrUpdateAssociatedDataAssetForEditor(
		USGAS_StatRegistry::StaticClass(),
		StatRegistryAsset,
		ECGAS_AssociatedAssetScope::SimNPCOnly);

	TestEqual(TEXT("AssociatedDataAssets count still 1 after update"), Info->AssociatedDataAssets.Num(), 1);
	TestEqual(TEXT("Scope updated to SimNPCOnly"), Info->AssociatedDataAssets[0].Scope, ECGAS_AssociatedAssetScope::SimNPCOnly);

	// 4. 切换为 Always 并更新 AssetBundle
	Info->AddOrUpdateAssociatedDataAssetForEditor(
		USGAS_StatRegistry::StaticClass(),
		StatRegistryAsset,
		ECGAS_AssociatedAssetScope::Always);

#if WITH_EDITORONLY_DATA
	Info->UpdateAssetBundleData();
#endif
	TArray<FSoftObjectPath> SimPaths;
	Info->GetAssetPathsForBundles(SimPaths, { UCGAS_CharacterClassInfo::Bundle_Sim });
	TestTrue(TEXT("Sim bundle contains associated StatRegistry when Always"), SimPaths.Contains(FSoftObjectPath(StatRegistryAsset)));

	TArray<FSoftObjectPath> ServerPaths;
	Info->GetAssetPathsForBundles(ServerPaths, { UCGAS_CharacterClassInfo::Bundle_Server });
	TestTrue(TEXT("Server bundle contains associated StatRegistry when Always"), ServerPaths.Contains(FSoftObjectPath(StatRegistryAsset)));

	// 5. 移除关联
	Info->RemoveAssociatedDataAssetForEditor(USGAS_StatRegistry::StaticClass());
	TestEqual(TEXT("AssociatedDataAssets empty after removal"), Info->AssociatedDataAssets.Num(), 0);
	TestNull(TEXT("FindAssociatedDataAsset returns null after removal"), Info->FindAssociatedDataAsset<USGAS_StatRegistry>(false));

	return true;
}

// -----------------------------------------------------------------------------
// Test 11: Seamless Promotion with SimProfile.PromotionFullProfile
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_PromotionProfileTest,
	"CoreGAS.Character.SchemaV3.PromotionWithFullProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_PromotionProfileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	FActorSpawnParameters SpawnParams;
	AActor* DummyActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("DummyActor spawned"), DummyActor)) return false;
	DummyActor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* SimComp = FCGAS_TestScaffold::AddSimNPCComponent(DummyActor);
	if (!TestNotNull(TEXT("SimComp attached"), SimComp)) return false;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_SchemaV3_PromotionTest")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_SimGuard"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile exists"), SimProfile)) return false;
	SimProfile->bSupportsPromotionToFullGAS = true;

	UCGAS_FullProfile* PromotionProfile = NewObject<UCGAS_FullProfile>(Info, TEXT("PromotionCombatProfile"));
	PromotionProfile->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
	SimProfile->PromotionFullProfile = PromotionProfile;

	const ECGAS_InitResult Result = UCGAS_CharacterInitializer::PromoteSimToFull(DummyActor, Info);
	TestEqual(TEXT("PromoteSimToFull succeeded via PromotionFullProfile"), Result, ECGAS_InitResult::Success);

	UAbilitySystemComponent* ASC = DummyActor->FindComponentByClass<UAbilitySystemComponent>();
	TestNotNull(TEXT("ASC was created and attached to promoted actor"), ASC);

	if (ASC)
	{
		const UCGAS_VitalSet* VitalSet = ASC->GetSet<UCGAS_VitalSet>();
		TestNotNull(TEXT("VitalSet from PromotionFullProfile was registered to ASC"), VitalSet);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 12: Feature Installer Extensibility and Priority Ordering
// -----------------------------------------------------------------------------
namespace CGAS_TestInstallers
{
	class FMockInstaller final : public ICGAS_CharacterFeatureInstaller
	{
	public:
		FMockInstaller(FName InName, int32 InOrder, TArray<FName>& InExecutionLog)
			: Name(InName), ExecutionOrder(InOrder), ExecutionLog(InExecutionLog)
		{}

		virtual FName GetInstallerName() const override { return Name; }
		virtual int32 GetExecutionOrder() const override { return ExecutionOrder; }

		virtual void OnCharacterInitialized(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer) override
		{
			ExecutionLog.Add(FName(*FString::Printf(TEXT("%s_Init"), *Name.ToString())));
		}

		virtual void OnCharacterPromotedToFull(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) override
		{
			ExecutionLog.Add(FName(*FString::Printf(TEXT("%s_Promote"), *Name.ToString())));
		}

		virtual void OnCharacterDemotedToSim(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo) override
		{
			ExecutionLog.Add(FName(*FString::Printf(TEXT("%s_Demote"), *Name.ToString())));
		}

	private:
		FName Name;
		int32 ExecutionOrder = 0;
		TArray<FName>& ExecutionLog;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_FeatureInstallerTest,
	"CoreGAS.Character.SchemaV3.FeatureInstallerOrdering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_FeatureInstallerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TArray<FName> ExecutionOrder;
	TSharedRef<CGAS_TestInstallers::FMockInstaller> HighPriInstaller =
		MakeShared<CGAS_TestInstallers::FMockInstaller>(FName(TEXT("AppearanceModule")), 10, ExecutionOrder);
	TSharedRef<CGAS_TestInstallers::FMockInstaller> LowPriInstaller =
		MakeShared<CGAS_TestInstallers::FMockInstaller>(FName(TEXT("InventoryModule")), 50, ExecutionOrder);

	UCGAS_CharacterInitializer::RegisterFeatureInstaller(LowPriInstaller);
	UCGAS_CharacterInitializer::RegisterFeatureInstaller(HighPriInstaller);
	ON_SCOPE_EXIT
	{
		UCGAS_CharacterInitializer::UnregisterFeatureInstaller(HighPriInstaller->GetInstallerName());
		UCGAS_CharacterInitializer::UnregisterFeatureInstaller(LowPriInstaller->GetInstallerName());
	};

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AActor* DummyActor = World->SpawnActor<AActor>(AActor::StaticClass());
	if (!TestNotNull(TEXT("DummyActor spawned"), DummyActor)) return false;
	DummyActor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* SimComp = FCGAS_TestScaffold::AddSimNPCComponent(DummyActor);
	if (!TestNotNull(TEXT("SimComp attached"), SimComp)) return false;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_InstallerTestPkg")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_InstallerChar"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);
	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (SimProfile)
	{
		SimProfile->bSupportsPromotionToFullGAS = true;
		UCGAS_FullProfile* PromotionProfile = NewObject<UCGAS_FullProfile>(Info, TEXT("PromotionProfile"));
		PromotionProfile->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
		SimProfile->PromotionFullProfile = PromotionProfile;
	}

	// 1. 初次初始化测试
	const ECGAS_InitResult InitResult = UCGAS_CharacterInitializer::InitializeCharacter(DummyActor, Info, true);
	TestEqual(TEXT("InitializeCharacter succeeded"), InitResult, ECGAS_InitResult::Success);

	TestEqual(TEXT("Two installers initialized in order"), ExecutionOrder.Num(), 2);
	if (ExecutionOrder.Num() >= 2)
	{
		TestEqual(TEXT("AppearanceModule initialized first (order 10)"), ExecutionOrder[0], FName(TEXT("AppearanceModule_Init")));
		TestEqual(TEXT("InventoryModule initialized second (order 50)"), ExecutionOrder[1], FName(TEXT("InventoryModule_Init")));
	}

	// 2. 动态晋升测试 (验证不重复调用 OnCharacterInitialized)
	ExecutionOrder.Reset();
	const ECGAS_InitResult PromoteResult = UCGAS_CharacterInitializer::PromoteSimToFull(DummyActor, Info);
	TestEqual(TEXT("PromoteSimToFull succeeded"), PromoteResult, ECGAS_InitResult::Success);

	TestEqual(TEXT("Two installers promoted in order"), ExecutionOrder.Num(), 2);
	if (ExecutionOrder.Num() >= 2)
	{
		TestEqual(TEXT("AppearanceModule promoted first"), ExecutionOrder[0], FName(TEXT("AppearanceModule_Promote")));
		TestEqual(TEXT("InventoryModule promoted second"), ExecutionOrder[1], FName(TEXT("InventoryModule_Promote")));
	}
	TestFalse(TEXT("Promotion must NOT trigger OnCharacterInitialized"), ExecutionOrder.Contains(FName(TEXT("AppearanceModule_Init"))));
	TestFalse(TEXT("Promotion must NOT trigger OnCharacterInitialized"), ExecutionOrder.Contains(FName(TEXT("InventoryModule_Init"))));

	// 3. 动态降级测试 (验证不重复调用 OnCharacterInitialized)
	ExecutionOrder.Reset();
	const ECGAS_InitResult DemoteResult = UCGAS_CharacterInitializer::DemoteFullToSim(DummyActor, Info);
	TestEqual(TEXT("DemoteFullToSim succeeded"), DemoteResult, ECGAS_InitResult::Success);

	TestEqual(TEXT("Two installers demoted in order"), ExecutionOrder.Num(), 2);
	if (ExecutionOrder.Num() >= 2)
	{
		TestEqual(TEXT("AppearanceModule demoted first"), ExecutionOrder[0], FName(TEXT("AppearanceModule_Demote")));
		TestEqual(TEXT("InventoryModule demoted second"), ExecutionOrder[1], FName(TEXT("InventoryModule_Demote")));
	}
	TestFalse(TEXT("Demotion must NOT trigger OnCharacterInitialized"), ExecutionOrder.Contains(FName(TEXT("AppearanceModule_Init"))));
	TestFalse(TEXT("Demotion must NOT trigger OnCharacterInitialized"), ExecutionOrder.Contains(FName(TEXT("InventoryModule_Init"))));

	return true;
}

// -----------------------------------------------------------------------------
// Test 13: PromotionFullProfile Data Validation
// -----------------------------------------------------------------------------
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_PromotionValidationTest,
	"CoreGAS.Character.SchemaV3.PromotionFullProfileValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_PromotionValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_PromotionValTest")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_ValGuard"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile exists"), SimProfile)) return false;

	// 1. 开启晋升但未配置 PromotionFullProfile 应报错
	SimProfile->bSupportsPromotionToFullGAS = true;
	SimProfile->PromotionFullProfile = nullptr;

	FDataValidationContext ContextMissing;
	Info->IsDataValid(ContextMissing);
	bool bFoundMissingProfileError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextMissing.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("MissingPromotionFullProfile")) || Issue.Message.ToString().Contains(TEXT("未配置 PromotionFullProfile")))
		{
			bFoundMissingProfileError = true;
			break;
		}
	}
	TestTrue(TEXT("Missing PromotionFullProfile reports error"), bFoundMissingProfileError);

	// 2. 配置了 PromotionFullProfile 但 AttributeSets 为空应报错
	UCGAS_FullProfile* EmptySetsProfile = NewObject<UCGAS_FullProfile>(Info, TEXT("EmptySetsProfile"));
	SimProfile->PromotionFullProfile = EmptySetsProfile;

	FDataValidationContext ContextEmptySets;
	Info->IsDataValid(ContextEmptySets);
	bool bFoundEmptySetsError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextEmptySets.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("EmptyPromotionAttributeSets")) || Issue.Message.ToString().Contains(TEXT("PromotionFullProfile 必须至少配置一个 AttributeSet")))
		{
			bFoundEmptySetsError = true;
			break;
		}
	}
	TestTrue(TEXT("Empty Promotion AttributeSets reports error"), bFoundEmptySetsError);

	// 3. 配置 VitalSet 后消除报错
	EmptySetsProfile->AttributeSets.Add(UCGAS_VitalSet::StaticClass());
	FDataValidationContext ContextValid;
	Info->IsDataValid(ContextValid);
	bool bStillHasPromotionError = false;
	for (const FDataValidationContext::FIssue& Issue : ContextValid.GetIssues())
	{
		if (Issue.Message.ToString().Contains(TEXT("PromotionFullProfile")))
		{
			bStillHasPromotionError = true;
			break;
		}
	}
	TestFalse(TEXT("PromotionFullProfile error resolved after adding VitalSet"), bStillHasPromotionError);

	return true;
}
#endif // WITH_EDITOR

// -----------------------------------------------------------------------------
// Test 14: CharacterFragments Instanced Struct Query API
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_CharacterFragmentsTest,
	"CoreGAS.Character.SchemaV3.CharacterFragmentsQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_CharacterFragmentsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_FragmentTest")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_FragmentChar"));
	if (!TestNotNull(TEXT("ClassInfo exists"), Info)) return false;

	// 1. 初始状态下无片段
	TestFalse(TEXT("Initially HasFragment is false"), Info->HasFragment<FCGAS_NameplateOffsetFragment>());
	TestNull(TEXT("Initially FindFragment returns null"), Info->FindFragment<FCGAS_NameplateOffsetFragment>());

	// 2. 注入具体片段 (注意显式模板参数避免切片)
	FCGAS_NameplateOffsetFragment FragmentData;
	FragmentData.Offset = FVector(0.f, 0.f, 135.f);

	Info->CharacterFragments.Add(TInstancedStruct<FCGAS_CharacterFragment>::Make<FCGAS_NameplateOffsetFragment>(FragmentData));

	TestTrue(TEXT("HasFragment is true after adding"), Info->HasFragment<FCGAS_NameplateOffsetFragment>());
	const FCGAS_NameplateOffsetFragment* FoundPtr = Info->FindFragment<FCGAS_NameplateOffsetFragment>();
	if (TestNotNull(TEXT("FindFragment returns valid pointer"), FoundPtr))
	{
		TestEqual(TEXT("Fragment offset matches expected value"), FoundPtr->Offset.Z, 135.0);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 15: Player Avatar Resolution in Stage_Finalize (Passes Pawn instead of PS)
// -----------------------------------------------------------------------------
namespace CGAS_TestAvatarResolution
{
	class FAvatarCaptureInstaller final : public ICGAS_CharacterFeatureInstaller
	{
	public:
		virtual FName GetInstallerName() const override { return TEXT("AvatarCaptureInstaller"); }
		virtual int32 GetExecutionOrder() const override { return 10; }

		virtual void OnCharacterInitialized(AActor* TargetActor, const UCGAS_CharacterClassInfo* ClassInfo, bool bIsServer) override
		{
			CapturedActor = TargetActor;
		}

		TWeakObjectPtr<AActor> CapturedActor;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_PlayerAvatarResolutionTest,
	"CoreGAS.Character.SchemaV3.PlayerAvatarResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_PlayerAvatarResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TSharedRef<CGAS_TestAvatarResolution::FAvatarCaptureInstaller> Installer =
		MakeShared<CGAS_TestAvatarResolution::FAvatarCaptureInstaller>();
	UCGAS_CharacterInitializer::RegisterFeatureInstaller(Installer);
	ON_SCOPE_EXIT
	{
		UCGAS_CharacterInitializer::UnregisterFeatureInstaller(Installer->GetInstallerName());
	};

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	APawn* DummyPawn = World->SpawnActor<APawn>(APawn::StaticClass());
	APlayerState* DummyPS = World->SpawnActor<APlayerState>(APlayerState::StaticClass());
	if (!TestNotNull(TEXT("DummyPawn spawned"), DummyPawn) || !TestNotNull(TEXT("DummyPS spawned"), DummyPS)) return false;
	DummyPawn->SetPlayerState(DummyPS);

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_AvatarTestPkg")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_AvatarChar"));
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	// Directly invoke Stage_Finalize with PlayerState as TargetActor
	// The implementation should resolve PS->GetPawn() as EffectiveAvatar
	UCGAS_CharacterInitializer::Stage_Finalize(DummyPS, Info, true);

	TestNotNull(TEXT("Installer captured an actor"), Installer->CapturedActor.Get());
	TestEqual(TEXT("TargetActor passed to installer is Pawn, not PlayerState"),
		Installer->CapturedActor.Get(), static_cast<AActor*>(DummyPawn));

	// 2. 边界断言：当 PS->GetPawn() 为 null 时（如远端客户端 SimulatedProxy 或尚未 Possess），
	// 从 TargetActor 上的 ASC->GetAvatarActor() 依然能精准解析到 Avatar Pawn！
	APlayerState* UnboundPS = World->SpawnActor<APlayerState>(APlayerState::StaticClass());
	APawn* AvatarPawn = World->SpawnActor<APawn>(APawn::StaticClass());
	if (!TestNotNull(TEXT("UnboundPS spawned"), UnboundPS) || !TestNotNull(TEXT("AvatarPawn spawned"), AvatarPawn)) return false;

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(UnboundPS, TEXT("TestASC"));
	if (!TestNotNull(TEXT("TestASC created"), ASC)) return false;
	UnboundPS->AddInstanceComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(UnboundPS, AvatarPawn);

	TestNull(TEXT("UnboundPS GetPawn is null"), UnboundPS->GetPawn());
	TestEqual(TEXT("ASC AvatarActor is AvatarPawn"), ASC->GetAvatarActor(), static_cast<AActor*>(AvatarPawn));

	Installer->CapturedActor.Reset();
	UCGAS_CharacterInitializer::Stage_Finalize(UnboundPS, Info, true);
	TestEqual(TEXT("Resolved AvatarActor from ASC even when PS->GetPawn() is null"),
		Installer->CapturedActor.Get(), static_cast<AActor*>(AvatarPawn));

	return true;
}

// -----------------------------------------------------------------------------
// Test 16: PostLoad / Bundle / Mode operations do NOT trigger synchronous load
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_NonBlockingSyncProfileTest,
	"CoreGAS.Character.SchemaV3.NonBlockingSyncProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_NonBlockingSyncProfileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_NonBlockingSyncPkg")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_NonBlockingChar"));
	if (!TestNotNull(TEXT("ClassInfo exists"), Info)) return false;
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::SimulatedNPC);

	UCGAS_SimProfile* SimProfile = Info->GetSimProfile();
	if (!TestNotNull(TEXT("SimProfile exists"), SimProfile)) return false;

	// Assign an unloaded soft object path to both SimProfile and AssociatedDataAssets
	const FSoftObjectPath DummyPath(TEXT("/Game/NonExistent/SGAS_NonExistentRegistry.SGAS_NonExistentRegistry"));
	SimProfile->StatRegistryOverride = TSoftObjectPtr<USGAS_StatRegistry>(DummyPath);

	FCGAS_AssociatedDataAssetEntry UnloadedAssoc;
	UnloadedAssoc.AssetClass = USGAS_StatRegistry::StaticClass();
	UnloadedAssoc.AssociatedAsset = TSoftObjectPtr<UDataAsset>(DummyPath);
	UnloadedAssoc.Scope = ECGAS_AssociatedAssetScope::Always;
	Info->AssociatedDataAssets.Add(UnloadedAssoc);

	// 真实执行被测方法：PostLoad、GetAssetPathsForBundles、非阻塞 FindAssociatedDataAsset(false) 及 SetArchetypeMode
	Info->PostLoad();

	TArray<FSoftObjectPath> SimPaths;
	Info->GetAssetPathsForBundles(SimPaths, { UCGAS_CharacterClassInfo::Bundle_Sim });
	TestTrue(TEXT("Bundle path resolution includes unloaded soft path"), SimPaths.Contains(DummyPath));

	USGAS_StatRegistry* NonBlockingLookup = Info->FindAssociatedDataAsset<USGAS_StatRegistry>(false);
	TestNull(TEXT("Non-blocking FindAssociatedDataAsset(false) returns nullptr for unloaded soft ref"), NonBlockingLookup);

	Info->SetArchetypeMode(ECGAS_CharacterArchetypeMode::RandomTemplate);
	TestTrue(TEXT("ArchetypeMode switched to RandomTemplate"), Info->IsRandomTemplate());
	Info->SetArchetypeMode(ECGAS_CharacterArchetypeMode::ConcreteCharacter);
	TestFalse(TEXT("ArchetypeMode restored to ConcreteCharacter"), Info->IsRandomTemplate());

	TestTrue(TEXT("Soft pointer path preserved and non-null"), !SimProfile->StatRegistryOverride.IsNull());
	TestFalse(TEXT("Soft pointer remains unloaded in memory after profile operations"), SimProfile->StatRegistryOverride.IsValid());

	return true;
}

// -----------------------------------------------------------------------------
// Test 17: CharacterTag Categories Metadata Compatibility
// -----------------------------------------------------------------------------
#if WITH_EDITOR && WITH_METADATA
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_CharacterTagCategoriesTest,
	"CoreGAS.Character.SchemaV3.CharacterTagCategories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_CharacterTagCategoriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FProperty* Prop = UCGAS_CharacterClassInfo::StaticClass()->FindPropertyByName(TEXT("CharacterTag"));
	if (!TestNotNull(TEXT("CharacterTag property found"), Prop)) return false;

	const FString CategoriesMeta = Prop->GetMetaData(TEXT("Categories"));
	TestTrue(TEXT("Categories meta contains 'Character'"), CategoriesMeta.Contains(TEXT("Character")));
	TestTrue(TEXT("Categories meta contains 'Characters'"), CategoriesMeta.Contains(TEXT("Characters")));

	return true;
}
#endif // WITH_EDITOR && WITH_METADATA

// -----------------------------------------------------------------------------
// Test 18: BundleGroup Fine-Grained Filtering for Associated DataAssets
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_BundleGroupFilteringTest,
	"CoreGAS.Character.SchemaV3.BundleGroupFiltering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_BundleGroupFilteringTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* TestPackage = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_BundleGroupPkg")));
	UCGAS_CharacterClassInfo* Info = NewObject<UCGAS_CharacterClassInfo>(TestPackage, TEXT("DA_BundleGroupChar"));
	if (!TestNotNull(TEXT("ClassInfo exists"), Info)) return false;
	Info->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);

	// 创建 3 个临时 DataAsset 作为测试资产
	USGAS_StatRegistry* DA_Default = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_DefaultAssoc"));
	USGAS_StatRegistry* DA_Server = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_ServerAssoc"));
	USGAS_StatRegistry* DA_Client = NewObject<USGAS_StatRegistry>(TestPackage, TEXT("DA_ClientAssoc"));

	// 1. Default (全端)
	FCGAS_AssociatedDataAssetEntry EntryDefault;
	EntryDefault.AssetClass = USGAS_StatRegistry::StaticClass();
	EntryDefault.AssociatedAsset = DA_Default;
	EntryDefault.Scope = ECGAS_AssociatedAssetScope::Always;
	EntryDefault.BundleGroup = TEXT("Default");
	Info->AssociatedDataAssets.Add(EntryDefault);

	// 2. Server 专属
	FCGAS_AssociatedDataAssetEntry EntryServer;
	EntryServer.AssetClass = USGAS_StatRegistry::StaticClass();
	EntryServer.AssociatedAsset = DA_Server;
	EntryServer.Scope = ECGAS_AssociatedAssetScope::Always;
	EntryServer.BundleGroup = UCGAS_CharacterClassInfo::Bundle_Server;
	Info->AssociatedDataAssets.Add(EntryServer);

	// 3. Client 专属
	FCGAS_AssociatedDataAssetEntry EntryClient;
	EntryClient.AssetClass = USGAS_StatRegistry::StaticClass();
	EntryClient.AssociatedAsset = DA_Client;
	EntryClient.Scope = ECGAS_AssociatedAssetScope::Always;
	EntryClient.BundleGroup = UCGAS_CharacterClassInfo::Bundle_Client;
	Info->AssociatedDataAssets.Add(EntryClient);

	// 验证 Server Bundle 过滤
	TArray<FSoftObjectPath> ServerPaths;
	Info->GetAssetPathsForBundles(ServerPaths, { UCGAS_CharacterClassInfo::Bundle_Server });
	TestTrue(TEXT("Server bundle contains DA_Default"), ServerPaths.Contains(DA_Default));
	TestTrue(TEXT("Server bundle contains DA_Server"), ServerPaths.Contains(DA_Server));
	TestFalse(TEXT("Server bundle does NOT contain DA_Client"), ServerPaths.Contains(DA_Client));

	// 验证 Client Bundle 过滤
	TArray<FSoftObjectPath> ClientPaths;
	Info->GetAssetPathsForBundles(ClientPaths, { UCGAS_CharacterClassInfo::Bundle_Client });
	TestTrue(TEXT("Client bundle contains DA_Default"), ClientPaths.Contains(DA_Default));
	TestFalse(TEXT("Client bundle does NOT contain DA_Server"), ClientPaths.Contains(DA_Server));
	TestTrue(TEXT("Client bundle contains DA_Client"), ClientPaths.Contains(DA_Client));

	return true;
}

// -----------------------------------------------------------------------------
// Test 19: Unsaved Memory Asset CharacterTag Conflict Validation
// -----------------------------------------------------------------------------
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_CharacterSchemaV3_MemoryTagConflictTest,
	"CoreGAS.Character.SchemaV3.MemoryTagConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_CharacterSchemaV3_MemoryTagConflictTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UPackage* PkgA = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_MemTagPkgA")));
	UCGAS_CharacterClassInfo* InfoA = NewObject<UCGAS_CharacterClassInfo>(PkgA, TEXT("DA_CharA"), RF_Public | RF_Standalone);
	if (!TestNotNull(TEXT("InfoA created"), InfoA)) return false;
	InfoA->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);
	InfoA->CharacterTag = CGAS_Tags::State::Initialized;

	UPackage* PkgB = CreatePackage(*FCGAS_TestScaffold::MakeUniqueTransientPackageName(TEXT("CGAS_MemTagPkgB")));
	UCGAS_CharacterClassInfo* InfoB = NewObject<UCGAS_CharacterClassInfo>(PkgB, TEXT("DA_CharB"), RF_Public | RF_Standalone);
	if (!TestNotNull(TEXT("InfoB created"), InfoB))
	{
		InfoA->ClearFlags(RF_Standalone);
		InfoA->MarkAsGarbage();
		return false;
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AssetRegistry.AssetCreated(InfoA);
	ON_SCOPE_EXIT
	{
		AssetRegistry.AssetDeleted(InfoA);
		InfoA->ClearFlags(RF_Standalone);
		InfoA->MarkAsGarbage();
		InfoB->ClearFlags(RF_Standalone);
		InfoB->MarkAsGarbage();
	};

	InfoB->ResetProfileForMode(ECGAS_CharacterRuntimeMode::FullGAS);
	InfoB->CharacterTag = InfoA->CharacterTag;

	FDataValidationContext Context;
	InfoB->IsDataValid(Context);

	// 核心断言：未保存到磁盘的两个内存实例也能被 FastGetAsset 实时捕获冲突
	TestTrue(TEXT("Memory conflict caught by IsDataValid"), Context.GetNumErrors() > 0);

	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
