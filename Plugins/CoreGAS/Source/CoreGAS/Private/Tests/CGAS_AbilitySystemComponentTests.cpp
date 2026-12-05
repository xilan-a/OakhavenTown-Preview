// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Modules/CGAS_GameplayAbility.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "GameplayEffect.h"
#include "GameplayPrediction.h"
#include "Tests/CGAS_TestDelegateTarget.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "Solvers/CGAS_BlueprintFunctionLibrary.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Actors/SGAS_NPCPawn.h"
#include "Modules/CGAS_WaitCooldownChange.h"
#include "Modules/CGAS_AsyncTaskCooldownChanged.h"
#include "UI/CGAS_ViewModelBase.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "AbilitySystemInterface.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

// -----------------------------------------------------------------------------
// Test 1: Verify Input Tag Press and Release state updates on Ability Specs
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCInputTagTest, "CoreGAS.ASC.InputTagState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCInputTagTest::RunTest(const FString& Parameters)
{
	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, true);
	if (!TestTrue(TEXT("ActorCtx valid"), ActorCtx.IsValid())) return false;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;

	// We need a default gameplay ability to grant
	UGameplayAbility* MockAbility = Cast<UGameplayAbility>(UGameplayAbility::StaticClass()->GetDefaultObject());
	if (!TestNotNull(TEXT("MockAbility"), MockAbility)) return false;

	FGameplayTag InputTag = CGAS_Tags::Input::LMB;

	// Set up ability spec with dynamic source tag matching our input tag
	FGameplayAbilitySpec Spec(MockAbility, 1);
	Spec.GetDynamicSpecSourceTags().AddTag(InputTag);

	FGameplayAbilitySpecHandle SpecHandle = ASC->GiveAbility(Spec);

	// Initially, InputPressed must be false
	FGameplayAbilitySpec* FoundSpec = ASC->FindAbilitySpecFromHandle(SpecHandle);
	if (!TestNotNull(TEXT("FoundSpec"), FoundSpec)) return false;
	TestFalse(TEXT("Spec initially not pressed"), FoundSpec->InputPressed);

	// Simulate Input Pressed
	ASC->AbilityInputTagPressed(InputTag);
	TestTrue(TEXT("Spec should be marked pressed"), FoundSpec->InputPressed);

	// Simulate Input Released
	ASC->AbilityInputTagReleased(InputTag);
	TestFalse(TEXT("Spec should be marked released"), FoundSpec->InputPressed);

	// Clean up
	ASC->ClearAbility(SpecHandle);

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: Verify ReceiveDamage handles null pointers and runs safely, triggering delegates
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCDamageSafetyTest, "CoreGAS.ASC.DamageSafety", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCDamageSafetyTest::RunTest(const FString& Parameters)
{
	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC TargetCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	FCGAS_TestActorWithASC SourceCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	if (!TestTrue(TEXT("TargetCtx"), TargetCtx.IsValid()) || !TestTrue(TEXT("SourceCtx"), SourceCtx.IsValid())) return false;

	UCGAS_AbilitySystemComponent* TargetASC = TargetCtx.ASC;
	UCGAS_AbilitySystemComponent* SourceASC = SourceCtx.ASC;

	// Test 1: Calling ReceiveDamage with null SourceASC should run safely (no crash)
	TargetASC->ReceiveDamage(nullptr, 100.f, 80.f);

	// Test 2: Verify OnDamageReceived is successfully broadcast when damage is received
	UCGAS_TestDelegateTarget* TestTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	if (!TestNotNull(TEXT("TestTarget"), TestTarget)) return false;

	TargetASC->OnDamageReceived.AddDynamic(TestTarget, &UCGAS_TestDelegateTarget::OnDamageReceived);

	// Call ReceiveDamage with a valid source ASC
	TargetASC->ReceiveDamage(SourceASC, 50.f, 40.f);

	TestEqual(TEXT("OnDamageReceived should broadcast once"), TestTarget->DamageBroadcastCount, 1);
	TestEqual(TEXT("Source ASC matches"), TestTarget->LastSourceASC.Get(), SourceASC);
	TestEqual(TEXT("Unmitigated damage matches"), TestTarget->LastUnmitigatedDamage, 50.f);
	TestEqual(TEXT("Mitigated damage matches"), TestTarget->LastMitigatedDamage, 40.f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: Verify Loose tag addition/removal and tag count querying, including delegates
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCTagCountTest, "CoreGAS.ASC.TagCount", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCTagCountTest::RunTest(const FString& Parameters)
{
	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	if (!TestTrue(TEXT("ActorCtx"), ActorCtx.IsValid())) return false;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;

	const FGameplayTag TestTag = CGAS_Tags::State::Dead.GetTag();

	TestEqual(TEXT("Initial tag count should be 0"), ASC->GetTagCount(TestTag), 0);

	UCGAS_TestDelegateTarget* TestTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	if (!TestNotNull(TEXT("TestTarget"), TestTarget)) return false;

	ASC->OnGameplayTagEvent.AddDynamic(TestTarget, &UCGAS_TestDelegateTarget::OnTagUpdated);

	// Add loose tag and verify it triggers broadcast
	ASC->AddLooseGameplayTag(TestTag);
	TestEqual(TEXT("Tag count should be 1 after add"), ASC->GetTagCount(TestTag), 1);
	TestEqual(TEXT("OnGameplayTagEvent should broadcast 1 time"), TestTarget->TagBroadcastCount, 1);
	TestEqual(TEXT("Broadcast tag matches"), TestTarget->LastBroadcastTag, TestTag);
	TestEqual(TEXT("Broadcast count matches"), TestTarget->LastBroadcastCount, 1);

	// Remove loose tag and verify it triggers broadcast again
	ASC->RemoveLooseGameplayTag(TestTag);
	TestEqual(TEXT("Tag count should return to 0 after remove"), ASC->GetTagCount(TestTag), 0);
	TestEqual(TEXT("OnGameplayTagEvent should broadcast 2 times total"), TestTarget->TagBroadcastCount, 2);
	TestEqual(TEXT("Broadcast count matches 0"), TestTarget->LastBroadcastCount, 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: InitializeCharacterClassInfo is idempotent for CoreGAS-owned grants
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCInitializeClassInfoIdempotentTest,
	"CoreGAS.ASC.InitializeClassInfoIdempotent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCInitializeClassInfoIdempotentTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, true);
	if (!TestTrue(TEXT("ActorCtx"), ActorCtx.IsValid()) || !TestNotNull(TEXT("AttributeSet"), ActorCtx.AttributeSet)) return false;
	AActor* OwnerActor = ActorCtx.OwnerActor;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;
	UCGAS_AttributeSet* AttributeSet = ActorCtx.AttributeSet;

	UCGAS_CharacterClassInfo* ClassInfo = NewObject<UCGAS_CharacterClassInfo>(World);
	if (!TestNotNull(TEXT("ClassInfo"), ClassInfo)) return false;

	UCGAS_FullProfile* FullProfile = ClassInfo->GetOrCreateFullProfile();
	if (!TestNotNull(TEXT("FullProfile"), FullProfile)) return false;

	FCGAS_GrantedAbility GrantedAbility;
	GrantedAbility.AbilityClass = UGameplayAbility::StaticClass();
	GrantedAbility.InputTag = CGAS_Tags::Input::LMB;
	GrantedAbility.AbilityLevel = 1;
	FullProfile->DefaultAbilities.Add(GrantedAbility);

	// Intentionally add current before max. Runtime initialization must still
	// apply Max* attributes first so Health=225 is not clamped by the old 100 cap.
	FCGAS_InitialAttributeOverride HealthOverride;
	HealthOverride.Attribute = UCGAS_AttributeSet::GetHealthAttribute();
	HealthOverride.InitialValue = FScalableFloat(225.f);
	FullProfile->InitialAttributeOverrides.Add(HealthOverride);
	FCGAS_InitialAttributeOverride MaxHealthOverride;
	MaxHealthOverride.Attribute = UCGAS_AttributeSet::GetMaxHealthAttribute();
	MaxHealthOverride.InitialValue = FScalableFloat(250.f);
	FullProfile->InitialAttributeOverrides.Add(MaxHealthOverride);

	UCGAS_BlueprintFunctionLibrary::InitializeCharacterClassInfo(OwnerActor, ASC, ClassInfo, 1);
	TestEqual(TEXT("One ability after first init"), ASC->GetActivatableAbilities().Num(), 1);
	TestEqual(TEXT("MaxHealth override applied before current Health"),
		AttributeSet->GetMaxHealth(), 250.f, 0.001f);
	TestEqual(TEXT("Health override is not clamped by the old maximum"),
		AttributeSet->GetHealth(), 225.f, 0.001f);

	UCGAS_BlueprintFunctionLibrary::InitializeCharacterClassInfo(OwnerActor, ASC, ClassInfo, 1);
	TestEqual(TEXT("Still one ability after repeated init"), ASC->GetActivatableAbilities().Num(), 1);
	TestEqual(TEXT("Repeated init keeps MaxHealth override"),
		AttributeSet->GetMaxHealth(), 250.f, 0.001f);
	TestEqual(TEXT("Repeated init keeps Health override"),
		AttributeSet->GetHealth(), 225.f, 0.001f);

	const FGameplayAbilitySpec& Spec = ASC->GetActivatableAbilities()[0];
	TestTrue(TEXT("Granted ability source is ClassInfo"),
		Spec.SourceObject.Get() == static_cast<UObject*>(ClassInfo));
	TestTrue(TEXT("Granted ability keeps input tag"),
		Spec.GetDynamicSpecSourceTags().HasTagExact(CGAS_Tags::Input::LMB));

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: Authority guards prevent client-side replicated state mutations
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCAuthorityGuardTest,
	"CoreGAS.ASC.AuthorityGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCAuthorityGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetRole(ROLE_SimulatedProxy);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(Actor);
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;
	Actor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Actor, Actor);

	UCGAS_TestDelegateTarget* TestTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	if (!TestNotNull(TEXT("TestTarget"), TestTarget)) return false;
	ASC->OnDamageReceived.AddDynamic(TestTarget, &UCGAS_TestDelegateTarget::OnDamageReceived);

	ASC->ReceiveDamage(nullptr, 25.f, 20.f);
	TestEqual(TEXT("Non-authority ReceiveDamage does not broadcast"), TestTarget->DamageBroadcastCount, 0);

	const FGameplayTag DeadTag = CGAS_Tags::State::Dead;
	ASC->SetReplicatedLooseTagCount(DeadTag, 1);
	TestEqual(TEXT("Non-authority replicated loose tag write is ignored"), ASC->GetTagCount(DeadTag), 0);

	Actor->SetRole(ROLE_Authority);
	ASC->SetReplicatedLooseTagCount(DeadTag, 1);
	TestEqual(TEXT("Authority replicated loose tag write succeeds"), ASC->GetTagCount(DeadTag), 1);

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: Verify Multi-Input Tag routing (Pressed, Held, Released) and iterator safety (WP2.5)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCMultiInputIteratorTest, "CoreGAS.CM.InputRouting.MultiInputIteratorSafety", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCMultiInputIteratorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	if (!TestTrue(TEXT("ActorCtx"), ActorCtx.IsValid())) return false;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;

	UGameplayAbility* MockAbility = Cast<UGameplayAbility>(UGameplayAbility::StaticClass()->GetDefaultObject());
	if (!TestNotNull(TEXT("MockAbility"), MockAbility)) return false;

	const FGameplayTag TagLMB = CGAS_Tags::Input::LMB;
	const FGameplayTag TagRMB = CGAS_Tags::Input::RMB;

	// Grant 2 abilities with different input tags
	FGameplayAbilitySpec SpecLMB(MockAbility, 1);
	SpecLMB.GetDynamicSpecSourceTags().AddTag(TagLMB);
	FGameplayAbilitySpecHandle HandleLMB = ASC->GiveAbility(SpecLMB);

	FGameplayAbilitySpec SpecRMB(MockAbility, 1);
	SpecRMB.GetDynamicSpecSourceTags().AddTag(TagRMB);
	FGameplayAbilitySpecHandle HandleRMB = ASC->GiveAbility(SpecRMB);

	FGameplayAbilitySpec* FoundSpecLMB = ASC->FindAbilitySpecFromHandle(HandleLMB);
	FGameplayAbilitySpec* FoundSpecRMB = ASC->FindAbilitySpecFromHandle(HandleRMB);
	if (!TestNotNull(TEXT("FoundSpecLMB"), FoundSpecLMB) || !TestNotNull(TEXT("FoundSpecRMB"), FoundSpecRMB)) return false;

	TestFalse(TEXT("LMB initially not pressed"), FoundSpecLMB->InputPressed);
	TestFalse(TEXT("RMB initially not pressed"), FoundSpecRMB->InputPressed);

	// 1. 同一帧先后按下两个输入标签，验证无锁竞争/迭代器崩溃
	ASC->AbilityInputTagPressed(TagLMB);
	ASC->AbilityInputTagPressed(TagRMB);
	TestTrue(TEXT("LMB marked pressed"), FoundSpecLMB->InputPressed);
	TestTrue(TEXT("RMB marked pressed"), FoundSpecRMB->InputPressed);

	// 2. 持续按住测试 Held
	ASC->AbilityInputTagHeld(TagLMB);
	TestTrue(TEXT("LMB remains pressed under Held"), FoundSpecLMB->InputPressed);

	// 3. 释放 LMB，RMB 保持 Pressed
	ASC->AbilityInputTagReleased(TagLMB);
	TestFalse(TEXT("LMB marked released"), FoundSpecLMB->InputPressed);
	TestTrue(TEXT("RMB still pressed"), FoundSpecRMB->InputPressed);

	// 4. 释放 RMB
	ASC->AbilityInputTagReleased(TagRMB);
	TestFalse(TEXT("RMB marked released"), FoundSpecRMB->InputPressed);

	// 5. 验证已激活 Spec 的输入事件转发重写逻辑健壮性 (无崩溃)
	ASC->AbilitySpecInputPressed(*FoundSpecLMB);
	ASC->AbilitySpecInputReleased(*FoundSpecLMB);

	// 清理
	ASC->ClearAbility(HandleLMB);
	ASC->ClearAbility(HandleRMB);

	return true;
}

// -----------------------------------------------------------------------------
// Test 7: Verify Dynamic ReplicationMode application from FullProfile (WP2.5)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ASCProfileReplicationModeTest, "CoreGAS.CM.Replication.ProfileReplicationMode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ASCProfileReplicationModeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* OwnerActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor"), OwnerActor)) return false;

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(OwnerActor);
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;

	UCGAS_FullProfile* FullProfile = NewObject<UCGAS_FullProfile>(OwnerActor);
	if (!TestNotNull(TEXT("FullProfile"), FullProfile)) return false;

	// 1. 测试 Minimal 模式
	FullProfile->ReplicationMode = EGameplayEffectReplicationMode::Minimal;
	ASC->ApplyProfileReplicationMode(FullProfile);
	TestEqual(TEXT("ASC replication mode switched to Minimal"), ASC->ReplicationMode, EGameplayEffectReplicationMode::Minimal);

	// 2. 测试 Mixed 模式
	FullProfile->ReplicationMode = EGameplayEffectReplicationMode::Mixed;
	ASC->ApplyProfileReplicationMode(FullProfile);
	TestEqual(TEXT("ASC replication mode switched to Mixed"), ASC->ReplicationMode, EGameplayEffectReplicationMode::Mixed);

	// 3. 测试 Full 模式
	FullProfile->ReplicationMode = EGameplayEffectReplicationMode::Full;
	ASC->ApplyProfileReplicationMode(FullProfile);
	TestEqual(TEXT("ASC replication mode switched to Full"), ASC->ReplicationMode, EGameplayEffectReplicationMode::Full);

	// 4. 空指针保护
	ASC->ApplyProfileReplicationMode(nullptr);
	TestEqual(TEXT("Null profile keeps current mode"), ASC->ReplicationMode, EGameplayEffectReplicationMode::Full);

	return true;
}

// -----------------------------------------------------------------------------
// Test 11: 3A 自定义 FCGAS_GameplayEffectContext 数据传递与精确生命值结算
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_GameplayEffectContextPropagationTest, "CoreGAS.ASC.GameplayEffectContextPropagation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_GameplayEffectContextPropagationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FCGAS_TestActorWithASC ActorCtx = FCGAS_TestScaffold::CreateActorWithASC(World, false);
	if (!TestTrue(TEXT("ActorCtx"), ActorCtx.IsValid())) return false;
	UCGAS_AbilitySystemComponent* ASC = ActorCtx.ASC;

	// 1. 验证 ASC->MakeEffectContext 生成的是 FCGAS_GameplayEffectContext
	FGameplayEffectContextHandle ContextHandle = ASC->MakeEffectContext();
	FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(ContextHandle);
	if (!TestNotNull(TEXT("MakeEffectContext produces FCGAS_GameplayEffectContext"), CGASCtx)) return false;

	// 2. 字段存取与克隆验证
	CGASCtx->SetIsCriticalHit(true);
	CGASCtx->SetUnmitigatedDamage(150.f);
	CGASCtx->SetMitigatedDamage(100.f);
	CGASCtx->SetShieldAbsorbed(50.f);
	CGASCtx->SetOldHealth(30.f);
	CGASCtx->SetNewHealth(30.f);

	TestTrue(TEXT("CriticalHit is true"), CGASCtx->IsCriticalHit());
	TestEqual(TEXT("UnmitigatedDamage == 150"), CGASCtx->GetUnmitigatedDamage(), 150.f);
	TestEqual(TEXT("MitigatedDamage == 100"), CGASCtx->GetMitigatedDamage(), 100.f);
	TestEqual(TEXT("ShieldAbsorbed == 50"), CGASCtx->GetShieldAbsorbed(), 50.f);
	TestEqual(TEXT("OldHealth == 30"), CGASCtx->GetOldHealth(), 30.f);
	TestEqual(TEXT("NewHealth == 30"), CGASCtx->GetNewHealth(), 30.f);

	FCGAS_GameplayEffectContext* Dup = CGASCtx->Duplicate();
	TestNotNull(TEXT("Duplicate succeeds"), Dup);
	if (Dup)
	{
		TestTrue(TEXT("Duplicate retains critical"), Dup->IsCriticalHit());
		TestEqual(TEXT("Duplicate retains OldHealth"), Dup->GetOldHealth(), 30.f);
		delete Dup;
	}

	// 3. 验证 HandleDamageGameplayEvent 读取 Context 后的精准落地 (杜绝护盾全额吸收时生命值误逆算为 80 的缺陷)
	FCGAS_DamageResolvedData CapturedData;
	bool bBroadcastFired = false;
	ASC->OnDamageResolvedNative.AddLambda([&](const FCGAS_DamageResolvedData& Data)
	{
		CapturedData = Data;
		bBroadcastFired = true;
	});

	FGameplayEventData EventData;
	EventData.EventTag = CGAS_Tags::Event::Damage::Received;
	EventData.ContextHandle = ContextHandle;
	EventData.EventMagnitude = 100.f;

	ASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Received, &EventData);

	TestTrue(TEXT("DamageResolvedNative broadcast fired"), bBroadcastFired);
	TestEqual(TEXT("OldHealth is exactly 30 (not falsely 80 or 100)"), CapturedData.OldHealth, 30.f);
	TestEqual(TEXT("NewHealth is exactly 30"), CapturedData.NewHealth, 30.f);
	TestEqual(TEXT("UnmitigatedDamage is 150"), CapturedData.UnmitigatedDamage, 150.f);
	TestEqual(TEXT("MitigatedDamage is 100"), CapturedData.MitigatedDamage, 100.f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 12: ASGAS_NPCPawn 对 IAbilitySystemInterface 的规范实现验证
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_NPCPawnAbilityInterfaceTest, "CoreGAS.SimGAS.NPCPawn.AbilitySystemInterface", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_NPCPawnAbilityInterfaceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	ASGAS_NPCPawn* Pawn = World->SpawnActor<ASGAS_NPCPawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Pawn);
	if (!TestNotNull(TEXT("Pawn successfully casts to IAbilitySystemInterface"), ASI)) return false;

	TestNull(TEXT("Pawn has no ASC before promotion"), ASI->GetAbilitySystemComponent());

	UCGAS_AbilitySystemComponent* DynamicASC = NewObject<UCGAS_AbilitySystemComponent>(Pawn);
	Pawn->AddOwnedComponent(DynamicASC);
	DynamicASC->RegisterComponent();

	TestEqual(TEXT("ASI resolves dynamically added ASC"), ASI->GetAbilitySystemComponent(), static_cast<UAbilitySystemComponent*>(DynamicASC));

	return true;
}

// -----------------------------------------------------------------------------
// Test 13: UCGAS_WaitCooldownChange 冷却监听与真实 HasDuration GE 去重/刷新/结束验证 [CGAS-P1-04 / CGAS-P2-40]
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_WaitCooldownChangeTest, "CoreGAS.Tasks.WaitCooldownChange.Deduplication", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_WaitCooldownChangeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Avatar = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Avatar"), Avatar)) return false;
	// 模拟非权威客户端 (Autonomous Proxy)
	Avatar->SetRole(ROLE_AutonomousProxy);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(Avatar);
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;
	Avatar->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Avatar, Avatar);

	const FGameplayTag CooldownTag = CGAS_Tags::State::Invincible.GetTag();
	FGameplayTagContainer WatchTags(CooldownTag);

	UCGAS_WaitCooldownChange* Task = UCGAS_WaitCooldownChange::WaitCooldownChange(nullptr, FName("TestCooldownTask"), WatchTags, ASC);
	if (!TestNotNull(TEXT("Task created"), Task)) return false;

	UCGAS_TestDelegateTarget* DelegateTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	if (!TestNotNull(TEXT("DelegateTarget"), DelegateTarget)) return false;
	Task->OnCooldownBegin.AddDynamic(DelegateTarget, &UCGAS_TestDelegateTarget::OnCooldownBegin);
	Task->OnCooldownEnd.AddDynamic(DelegateTarget, &UCGAS_TestDelegateTarget::OnCooldownEnd);

	Task->Activate();
	TestEqual(TEXT("No initial begin before cooldown GE applied"), DelegateTarget->CooldownBeginCount, 0);

	auto ApplyPredictedCooldownGE = [&](float DurationSeconds) -> FActiveGameplayEffectHandle
	{
		UGameplayEffect* CooldownGE = NewObject<UGameplayEffect>(GetTransientPackage());
		CooldownGE->DurationPolicy = EGameplayEffectDurationType::HasDuration;
		CooldownGE->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(DurationSeconds));
		FGameplayEffectSpec Spec(CooldownGE, ASC->MakeEffectContext(), 1.0f);
		Spec.DynamicGrantedTags.AddTag(CooldownTag);
		return ASC->ApplyGameplayEffectSpecToSelf(Spec, FPredictionKey::CreateNewPredictionKey(ASC));
	};

	// 1. 通过真实 HasDuration GE 触发首次本地预测冷却 (5.0s)
	const FActiveGameplayEffectHandle Handle1 = ApplyPredictedCooldownGE(5.0f);
	if (!TestTrue(TEXT("First 5s cooldown GE applied"), Handle1.IsValid())) return false;
	TestEqual(TEXT("First local prediction fired OnCooldownBegin"), DelegateTarget->CooldownBeginCount, 1);
	TestTrue(TEXT("Reported remaining time reflects 5s cooldown"), DelegateTarget->LastCooldownTimeRemaining > 4.5f);

	// 2. 非权威端再次到达相同或更短结束时间的冷却 GE (5.0s) -> 应按预计结束时间去重，不重复触发
	const FActiveGameplayEffectHandle Handle2 = ApplyPredictedCooldownGE(5.0f);
	if (!TestTrue(TEXT("Second 5s cooldown GE applied"), Handle2.IsValid())) return false;
	TestEqual(TEXT("Same-end-time GE deduplicated without re-broadcast"), DelegateTarget->CooldownBeginCount, 1);

	// 3. 冷却被真实延长至 10.0s -> 预计结束时间延后 > 0.05s，必须触发 OnCooldownBegin 刷新 UI
	const FActiveGameplayEffectHandle Handle3 = ApplyPredictedCooldownGE(10.0f);
	if (!TestTrue(TEXT("Extended 10s cooldown GE applied"), Handle3.IsValid())) return false;
	TestEqual(TEXT("Extended cooldown triggers OnCooldownBegin refresh"), DelegateTarget->CooldownBeginCount, 2);
	TestTrue(TEXT("Refreshed remaining time reflects 10s cooldown"), DelegateTarget->LastCooldownTimeRemaining > 9.5f);

	// 4. 移除所有活跃冷却 GE -> 冷却标签计数归零，触发 OnCooldownEnd
	Avatar->SetRole(ROLE_Authority);
	ASC->CacheIsNetSimulated();
	ASC->InitAbilityActorInfo(Avatar, Avatar);
	ASC->RemoveActiveGameplayEffect(Handle1);
	ASC->RemoveActiveGameplayEffect(Handle2);
	ASC->RemoveActiveGameplayEffect(Handle3);
	TestEqual(TEXT("Cooldown tag count returned to 0"), ASC->GetTagCount(CooldownTag), 0);
	TestEqual(TEXT("OnCooldownEnd fired once on tag count 0"), DelegateTarget->CooldownEndCount, 1);

	Task->EndTask();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_AsyncTaskCooldownChangedTest, "CoreGAS.Tasks.AsyncTaskCooldownChanged.DeduplicationAndLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AsyncTaskCooldownChangedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* Avatar = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Avatar"), Avatar)) return false;
	Avatar->SetRole(ROLE_AutonomousProxy);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(Avatar);
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;
	Avatar->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Avatar, Avatar);

	const FGameplayTag CooldownTag = CGAS_Tags::State::Invincible.GetTag();
	FGameplayTagContainer WatchTags(CooldownTag);

	// 同时创建客户端预测感知监听 (bUseServerCooldown=false) 与仅服务端权威监听 (bUseServerCooldown=true)
	UCGAS_AsyncTaskCooldownChanged* ClientTask = UCGAS_AsyncTaskCooldownChanged::ListenForCooldownChange(ASC, WatchTags, false);
	UCGAS_AsyncTaskCooldownChanged* ServerOnlyTask = UCGAS_AsyncTaskCooldownChanged::ListenForCooldownChange(ASC, WatchTags, true);
	if (!TestNotNull(TEXT("ClientTask created"), ClientTask) || !TestNotNull(TEXT("ServerOnlyTask created"), ServerOnlyTask)) return false;

	UCGAS_TestDelegateTarget* ClientTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	UCGAS_TestDelegateTarget* ServerTarget = NewObject<UCGAS_TestDelegateTarget>(World);
	if (!TestNotNull(TEXT("ClientTarget"), ClientTarget) || !TestNotNull(TEXT("ServerTarget"), ServerTarget)) return false;

	ClientTask->OnCooldownBegin.AddDynamic(ClientTarget, &UCGAS_TestDelegateTarget::OnAsyncCooldownBegin);
	ClientTask->OnCooldownEnd.AddDynamic(ClientTarget, &UCGAS_TestDelegateTarget::OnAsyncCooldownEnd);
	ServerOnlyTask->OnCooldownBegin.AddDynamic(ServerTarget, &UCGAS_TestDelegateTarget::OnAsyncCooldownBegin);
	ServerOnlyTask->OnCooldownEnd.AddDynamic(ServerTarget, &UCGAS_TestDelegateTarget::OnAsyncCooldownEnd);

	ClientTask->Activate();
	ServerOnlyTask->Activate();
	TestEqual(TEXT("ClientTask no initial begin"), ClientTarget->AsyncCooldownBeginCount, 0);
	TestEqual(TEXT("ServerOnlyTask no initial begin"), ServerTarget->AsyncCooldownBeginCount, 0);

	auto MakeCooldownSpec = [&](float DurationSeconds) -> FGameplayEffectSpec
	{
		UGameplayEffect* CooldownGE = NewObject<UGameplayEffect>(GetTransientPackage());
		CooldownGE->DurationPolicy = EGameplayEffectDurationType::HasDuration;
		CooldownGE->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(DurationSeconds));
		FGameplayEffectSpec Spec(CooldownGE, ASC->MakeEffectContext(), 1.0f);
		Spec.DynamicGrantedTags.AddTag(CooldownTag);
		return Spec;
	};

	// 1. 本地预测 5.0s 冷却 GE (携带 LocalClient PredictionKey)
	const FActiveGameplayEffectHandle Handle1 = ASC->ApplyGameplayEffectSpecToSelf(
		MakeCooldownSpec(5.0f), FPredictionKey::CreateNewPredictionKey(ASC));
	if (!TestTrue(TEXT("Local predicted 5s GE applied"), Handle1.IsValid())) return false;
	TestEqual(TEXT("ClientTask received first local prediction begin"), ClientTarget->AsyncCooldownBeginCount, 1);
	TestTrue(TEXT("ClientTask reported 5s duration"), ClientTarget->LastAsyncDuration > 4.5f);
	TestEqual(TEXT("ServerOnlyTask ignored local client prediction key"), ServerTarget->AsyncCooldownBeginCount, 0);

	// 2. 非权威端相同结束时间 5.0s GE -> ClientTask 应去重拦截
	const FActiveGameplayEffectHandle Handle2 = ASC->ApplyGameplayEffectSpecToSelf(
		MakeCooldownSpec(5.0f), FPredictionKey::CreateNewPredictionKey(ASC));
	if (!TestTrue(TEXT("Duplicate 5s GE applied"), Handle2.IsValid())) return false;
	TestEqual(TEXT("ClientTask deduplicated same-end-time GE"), ClientTarget->AsyncCooldownBeginCount, 1);

	// 3. 冷却延长至 10.0s -> ClientTask 放行刷新广播
	const FActiveGameplayEffectHandle Handle3 = ASC->ApplyGameplayEffectSpecToSelf(
		MakeCooldownSpec(10.0f), FPredictionKey::CreateNewPredictionKey(ASC));
	if (!TestTrue(TEXT("Extended 10s GE applied"), Handle3.IsValid())) return false;
	TestEqual(TEXT("ClientTask broadcast on extended 10s cooldown"), ClientTarget->AsyncCooldownBeginCount, 2);
	TestTrue(TEXT("ClientTask updated duration to 10s"), ClientTarget->LastAsyncDuration > 9.5f);

	// 4. 清除本地预测 GE -> ClientTask 收到 OnCooldownEnd
	Avatar->SetRole(ROLE_Authority);
	ASC->CacheIsNetSimulated();
	ASC->InitAbilityActorInfo(Avatar, Avatar);
	ASC->RemoveActiveGameplayEffect(Handle1);
	ASC->RemoveActiveGameplayEffect(Handle2);
	ASC->RemoveActiveGameplayEffect(Handle3);
	TestEqual(TEXT("ClientTask OnCooldownEnd fired on tag count 0"), ClientTarget->AsyncCooldownEndCount, 1);

	// 5. 服务端权威冷却 GE (非 LocalClientKey) -> bUseServerCooldown=true 正常广播 Begin 与 End [CGAS-P1-04]
	const int32 EndCountBeforeServerGE = ServerTarget->AsyncCooldownEndCount;
	const FActiveGameplayEffectHandle ServerHandle = ASC->ApplyGameplayEffectSpecToSelf(MakeCooldownSpec(6.0f));
	if (!TestTrue(TEXT("Authoritative server 6s GE applied"), ServerHandle.IsValid())) return false;
	TestEqual(TEXT("ServerOnlyTask broadcast for authoritative GE"), ServerTarget->AsyncCooldownBeginCount, 1);
	TestTrue(TEXT("ServerOnlyTask reported 6s duration"), ServerTarget->LastAsyncDuration > 5.5f);

	ASC->RemoveActiveGameplayEffect(ServerHandle);
	TestEqual(TEXT("ServerOnlyTask OnCooldownEnd fired when authoritative GE removed"), ServerTarget->AsyncCooldownEndCount, EndCountBeforeServerGE + 1);

	ClientTask->EndTask();
	ServerOnlyTask->EndTask();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ViewModelBaseAttributeSourceTest, "CoreGAS.UI.ViewModelBase.AttributeSourceAndVitalSet", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ViewModelBaseAttributeSourceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	// 1. 测试从 SimGAS (USGAS_NPCComponent) 统一门面初始化并响应数值变化
	AActor* SimActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("SimActor"), SimActor)) return false;
	SimActor->SetRole(ROLE_Authority);
	USGAS_NPCComponent* NPCComp = NewObject<USGAS_NPCComponent>(SimActor);
	SimActor->AddOwnedComponent(NPCComp);

	USGAS_StatRegistry* StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(SimActor);
	FSGAS_StatConfig HealthCfg;
	HealthCfg.DefaultValue = 80;
	HealthCfg.MaxValue = 100;
	StatReg->StatConfigs.Add(ESGAS_Stat::Health, HealthCfg);

	NPCComp->StatRegistry = StatReg;
	NPCComp->InitializeFromRegistry();

	UCGAS_ViewModelBase* ViewModel = NewObject<UCGAS_ViewModelBase>(GetTransientPackage());
	if (!TestNotNull(TEXT("ViewModel"), ViewModel)) return false;
	ViewModel->InitializeFromActor(SimActor);

	TestEqual(TEXT("ViewModel Initial Health"), ViewModel->GetHealth(), 80.0f);
	TestEqual(TEXT("ViewModel Initial MaxHealth"), ViewModel->GetMaxHealth(), 100.0f);
	TestEqual(TEXT("ViewModel Initial HealthPercent"), ViewModel->GetHealthPercent(), 0.8f);

	// 改变 SimGAS 属性，验证门面委托通知 ViewModel 更新
	NPCComp->SetStat(ESGAS_Stat::Health, 50);
	TestEqual(TEXT("ViewModel Updated Health"), ViewModel->GetHealth(), 50.0f);
	TestEqual(TEXT("ViewModel Updated HealthPercent"), ViewModel->GetHealthPercent(), 0.5f);

	// 2. 测试从 FullGAS (UCGAS_AbilitySystemComponent + UCGAS_VitalSet) 初始化并支持 Shield
	AActor* FullActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("FullActor"), FullActor)) return false;
	FullActor->SetRole(ROLE_Authority);
	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(FullActor);
	FullActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(FullActor, FullActor);

	UCGAS_VitalSet* VitalSet = NewObject<UCGAS_VitalSet>(FullActor);
	ASC->AddAttributeSetSubobject(VitalSet);
	VitalSet->SetMaxHealth(100.0f);
	VitalSet->SetHealth(90.0f);
	VitalSet->SetMaxShield(80.0f);
	VitalSet->SetShield(40.0f);

	ViewModel->InitializeViewModel(ASC);
	TestEqual(TEXT("ViewModel FullGAS Health"), ViewModel->GetHealth(), 90.0f);
	TestEqual(TEXT("ViewModel FullGAS Shield"), ViewModel->GetShield(), 40.0f);
	TestEqual(TEXT("ViewModel FullGAS MaxShield"), ViewModel->GetMaxShield(), 80.0f);
	TestEqual(TEXT("ViewModel FullGAS ShieldPercent"), ViewModel->GetShieldPercent(), 0.5f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 15: [CGAS-P0-11 回归测试] ViewModelBase 绑定目标被 GC 回收后重绑与析构无悬垂 UAF
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_ViewModelBaseTargetGCTest, "CoreGAS.UI.ViewModelBase.TargetGCNoUAF", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_ViewModelBaseTargetGCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Case A: 绑定权威 AttributeSource 后销毁其所属 World 并触发 GC 回收目标，
	//         再通过 InitializeFromAttributeSource(nullptr) 触发 DeinitializeViewModel() 无悬垂 UAF
	TStrongObjectPtr<UCGAS_ViewModelBase> ViewModelA(NewObject<UCGAS_ViewModelBase>(GetTransientPackage()));
	if (!TestTrue(TEXT("ViewModelA created"), ViewModelA.IsValid())) return false;

	TWeakObjectPtr<USGAS_NPCComponent> WeakSourceA;
	{
		FCGAS_TestWorldScope TempWorldScope(EWorldType::Game);
		UWorld* TempWorld = TempWorldScope.GetWorld();
		if (!TestNotNull(TEXT("TempWorld A"), TempWorld)) return false;

		AActor* TempActor = TempWorld->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("TempActor A"), TempActor)) return false;
		TempActor->SetRole(ROLE_Authority);

		USGAS_NPCComponent* TransientSource = FCGAS_TestScaffold::AddSimNPCComponent(TempActor);
		if (!TestNotNull(TEXT("TransientSource A created"), TransientSource)) return false;
		TransientSource->SetStat(ESGAS_Stat::Health, 64);
		WeakSourceA = TransientSource;

		ViewModelA->InitializeFromActor(TempActor);
		TestEqual(TEXT("ViewModelA read Health from transient source"), ViewModelA->GetHealth(), 64.0f);
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Destroyed AttributeSource A collected by GC"), WeakSourceA.IsValid());

	// 通过公开入口触发 DeinitializeViewModel() 解绑已失效弱接口指针，严禁 UAF
	ViewModelA->InitializeFromAttributeSource(TScriptInterface<ICGAS_AttributeSource>());

	// Case B: 目标先被 GC 回收，随后 ViewModel 自身释放并经由 GC BeginDestroy() -> DeinitializeViewModel() 析构无 UAF
	TStrongObjectPtr<UCGAS_ViewModelBase> ViewModelB(NewObject<UCGAS_ViewModelBase>(GetTransientPackage()));
	if (!TestTrue(TEXT("ViewModelB created"), ViewModelB.IsValid())) return false;
	TWeakObjectPtr<UCGAS_ViewModelBase> WeakVMB = ViewModelB.Get();
	TWeakObjectPtr<USGAS_NPCComponent> WeakSourceB;
	{
		FCGAS_TestWorldScope TempWorldScopeB(EWorldType::Game);
		UWorld* TempWorldB = TempWorldScopeB.GetWorld();
		if (!TestNotNull(TEXT("TempWorld B"), TempWorldB)) return false;

		AActor* TempActorB = TempWorldB->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("TempActor B"), TempActorB)) return false;
		TempActorB->SetRole(ROLE_Authority);

		USGAS_NPCComponent* TransientSourceB = FCGAS_TestScaffold::AddSimNPCComponent(TempActorB);
		if (!TestNotNull(TEXT("TransientSource B created"), TransientSourceB)) return false;
		TransientSourceB->SetStat(ESGAS_Stat::Health, 42);
		WeakSourceB = TransientSourceB;

		ViewModelB->InitializeFromActor(TempActorB);
		TestEqual(TEXT("ViewModelB read Health from transient source"), ViewModelB->GetHealth(), 42.0f);
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Destroyed AttributeSource B collected by GC"), WeakSourceB.IsValid());

	ViewModelB.Reset();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("ViewModelB safely destroyed via BeginDestroy after target GC"), WeakVMB.IsValid());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
