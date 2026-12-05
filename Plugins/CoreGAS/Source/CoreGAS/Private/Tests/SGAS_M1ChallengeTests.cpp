// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SGAS_NPCComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Tests/CGAS_TestDelegateTarget.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Types/CGAS_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

// -----------------------------------------------------------------------------
// Challenge 1: Dynamic promotion idempotency and delegate bridging
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_M1Challenge_PromotionIdempotencyTest,
	"CoreGAS.M1Challenge.DynamicPromotion.Idempotency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_M1Challenge_PromotionIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;

	AActor* OwnerActor = WorldScope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor spawned"), OwnerActor)) return false;
	OwnerActor->SetRole(ROLE_Authority);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(OwnerActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	OwnerActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(OwnerActor, OwnerActor);

	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(OwnerActor);
	if (!TestNotNull(TEXT("NPCComponent created"), Comp)) return false;

	const FGameplayTag HealthTag = CGAS_Tags::Sim::Stat::Health.GetTag();
	if (!TestTrue(TEXT("CGAS_Tags::Sim::Stat::Health valid"), HealthTag.IsValid())) return false;

	int32 BroadcastCount = 0;
	float LastBroadcastValue = 0.0f;
	Comp->GetOnAttributeChangedNative().AddLambda([&](const FGameplayTag& Tag, float Val)
	{
		(void)Tag;
		BroadcastCount++;
		LastBroadcastValue = Val;
	});

	// Step 1: Normal authority promotion
	TestFalse(TEXT("Initially not promoted"), Comp->IsPromotedToFullGAS());
	Comp->SetPromotedToFullGAS(true);
	TestTrue(TEXT("Promoted to FullGAS"), Comp->IsPromotedToFullGAS());

	// Step 2: Idempotency of SetPromotedToFullGAS
	Comp->SetPromotedToFullGAS(true);
	TestTrue(TEXT("Still promoted to FullGAS"), Comp->IsPromotedToFullGAS());

	// Verify single broadcast when promoted once
	ASC->GetOnAttributeChangedNative().Broadcast(HealthTag, 100.0f);
	TestEqual(TEXT("BroadcastCount is exactly 1 after SetPromotedToFullGAS idempotency"), BroadcastCount, 1);
	TestEqual(TEXT("LastBroadcastValue is 100.0f"), LastBroadcastValue, 100.0f);

	// Step 3: Test OnRep_IsPromotedToFullGAS idempotency on client proxy
	// Simulate client receiving bIsPromotedToFullGAS = true and calling OnRep multiple times
	BroadcastCount = 0;
	Comp->OnRep_IsPromotedToFullGAS(); // Duplicate RepNotify 1
	Comp->OnRep_IsPromotedToFullGAS(); // Duplicate RepNotify 2

	ASC->GetOnAttributeChangedNative().Broadcast(HealthTag, 80.0f);
	TestEqual(TEXT("OnRep_IsPromotedToFullGAS must be idempotent without registering duplicate delegate bindings"), BroadcastCount, 1);

	// Step 4: Demotion and unbinding verification
	Comp->SetPromotedToFullGAS(false);
	TestFalse(TEXT("Demoted to SimGAS"), Comp->IsPromotedToFullGAS());

	BroadcastCount = 0;
	ASC->GetOnAttributeChangedNative().Broadcast(HealthTag, 50.0f);
	TestEqual(TEXT("No broadcast after demotion (all handles cleanly removed)"), BroadcastCount, 0);

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 2: Delegate lifetime on component destruction
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_M1Challenge_DelegateLifetimeTest,
	"CoreGAS.M1Challenge.DynamicPromotion.DelegateLifetimeOnDestruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_M1Challenge_DelegateLifetimeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;

	AActor* OwnerActor = WorldScope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor spawned"), OwnerActor)) return false;
	OwnerActor->SetRole(ROLE_Authority);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(OwnerActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	OwnerActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(OwnerActor, OwnerActor);

	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(OwnerActor);
	if (!TestNotNull(TEXT("NPCComponent created"), Comp)) return false;

	const FGameplayTag HealthTag = CGAS_Tags::Sim::Stat::Health.GetTag();
	const FGameplayTag DeadTag = CGAS_Tags::State::Dead.GetTag();
	if (!TestTrue(TEXT("HealthTag valid"), HealthTag.IsValid())) return false;
	if (!TestTrue(TEXT("DeadTag valid"), DeadTag.IsValid())) return false;

	int32 ForwardedAttrCount = 0;
	int32 ForwardedTagCount = 0;
	Comp->GetOnAttributeChangedNative().AddLambda([&](const FGameplayTag&, float) { ++ForwardedAttrCount; });
	Comp->GetOnStateTagChangedNative().AddLambda([&](const FGameplayTag&, bool) { ++ForwardedTagCount; });

	Comp->SetPromotedToFullGAS(true);
	TestTrue(TEXT("Promoted to FullGAS"), Comp->IsPromotedToFullGAS());

	// Sanity check: before destruction, ASC broadcasts forward through Comp.
	ASC->GetOnAttributeChangedNative().Broadcast(HealthTag, 90.0f);
	ASC->GetOnStateTagChangedNative().Broadcast(DeadTag, true);
	TestEqual(TEXT("Attribute forwarded before destruction"), ForwardedAttrCount, 1);
	TestEqual(TEXT("State tag forwarded before destruction"), ForwardedTagCount, 1);

	// Destroy the NPC component while ASC and Actor remain alive.
	ForwardedAttrCount = 0;
	ForwardedTagCount = 0;
	Comp->DestroyComponent();
	TestFalse(TEXT("NPCComponent marked invalid after DestroyComponent"), IsValid(Comp));

	// Firing delegates on ASC must neither crash nor invoke stale callbacks on destroyed Comp.
	ASC->GetOnAttributeChangedNative().Broadcast(HealthTag, 42.0f);
	ASC->GetOnStateTagChangedNative().Broadcast(DeadTag, false);

	TestEqual(TEXT("No stale attribute broadcast delivered after destruction"), ForwardedAttrCount, 0);
	TestEqual(TEXT("No stale state tag broadcast delivered after destruction"), ForwardedTagCount, 0);

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 3: Push model replication properties configuration
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_M1Challenge_PushModelPropsTest,
	"CoreGAS.M1Challenge.PushModel.ReplicationProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_M1Challenge_PushModelPropsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;

	AActor* OwnerActor = WorldScope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor spawned"), OwnerActor)) return false;
	OwnerActor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(OwnerActor);
	if (!TestNotNull(TEXT("NPCComponent created"), Comp)) return false;

	TArray<FLifetimeProperty> LifetimeProps;
	static_cast<const UObject*>(Comp)->GetLifetimeReplicatedProps(LifetimeProps);

	auto FindProperty = [&](const FName& PropName) -> const FLifetimeProperty*
	{
		FProperty* ClassProp = Comp->GetClass()->FindPropertyByName(PropName);
		if (!ClassProp) return nullptr;
		for (const FLifetimeProperty& Prop : LifetimeProps)
		{
			if (Prop.RepIndex == ClassProp->RepIndex)
			{
				return &Prop;
			}
		}
		return nullptr;
	};

	auto VerifyPushBasedProperty = [&](const FName& PropName, ELifetimeCondition ExpectedCondition)
	{
		const FLifetimeProperty* Found = FindProperty(PropName);
		TestNotNull(FString::Printf(TEXT("%s is registered for replication"), *PropName.ToString()), Found);
		if (!Found) return;
		TestEqual(
			FString::Printf(TEXT("%s Condition matches expected"), *PropName.ToString()),
			static_cast<int32>(Found->Condition),
			static_cast<int32>(ExpectedCondition));
		TestTrue(
			FString::Printf(TEXT("%s uses Push Model (bIsPushBased == true)"), *PropName.ToString()),
			Found->bIsPushBased);
	};

	VerifyPushBasedProperty(TEXT("RuntimeStats"), COND_None);
	VerifyPushBasedProperty(TEXT("TagMask"), COND_None);
	VerifyPushBasedProperty(TEXT("ExtrapolatedStats"), COND_None);
	VerifyPushBasedProperty(TEXT("bIsPromotedToFullGAS"), COND_None);
	VerifyPushBasedProperty(TEXT("StatRegistry"), COND_None);
	VerifyPushBasedProperty(TEXT("TagRegistry"), COND_None);
	VerifyPushBasedProperty(TEXT("ThresholdRuleSets"), COND_None);
	VerifyPushBasedProperty(TEXT("ReplicatedInitData"), COND_None);

	return true;
}

// -----------------------------------------------------------------------------
// Challenge 4: Damage multicast on 100% shield block and critical hit flag propagation
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_M1Challenge_DamageMulticastShieldAndCritTest,
	"CoreGAS.M1Challenge.DamageMulticast.ShieldAndCritical",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_M1Challenge_DamageMulticastShieldAndCritTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;

	AActor* OwnerActor = WorldScope.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("OwnerActor spawned"), OwnerActor)) return false;
	OwnerActor->SetRole(ROLE_Authority);

	UCGAS_AbilitySystemComponent* ASC = NewObject<UCGAS_AbilitySystemComponent>(OwnerActor);
	if (!TestNotNull(TEXT("ASC created"), ASC)) return false;
	OwnerActor->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(OwnerActor, OwnerActor);

	UCGAS_TestDelegateTarget* TestTarget = NewObject<UCGAS_TestDelegateTarget>(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TestTarget created"), TestTarget)) return false;
	ASC->OnDamageReceived.AddDynamic(TestTarget, &UCGAS_TestDelegateTarget::OnDamageReceived);

	FCGAS_DamageResolvedData ResolvedCapture;
	int32 ResolvedCaptureCount = 0;
	ASC->OnDamageResolvedNative.AddLambda([&](const FCGAS_DamageResolvedData& Data)
	{
		ResolvedCapture = Data;
		ResolvedCaptureCount++;
	});

	// Scenario A: 100% Shield Absorbed (MitigatedDamage == 0.0f, ShieldAbsorbed == 80.0f)
	{
		TestTarget->DamageBroadcastCount = 0;
		ResolvedCaptureCount = 0;

		FCGAS_DamageResolvedData ShieldBlockData;
		ShieldBlockData.SourceASC = ASC;
		ShieldBlockData.TargetASC = ASC;
		ShieldBlockData.UnmitigatedDamage = 80.0f;
		ShieldBlockData.MitigatedDamage = 0.0f; // 100% absorbed by shield!
		ShieldBlockData.ShieldAbsorbed = 80.0f;
		ShieldBlockData.bIsCriticalHit = false;

		ASC->ReceiveDamage(ShieldBlockData);

		TestEqual(TEXT("OnDamageResolvedNative fired on 100% shield block"), ResolvedCaptureCount, 1);
		TestEqual(TEXT("OnDamageResolvedNative ShieldAbsorbed is 80.0f"), ResolvedCapture.ShieldAbsorbed, 80.0f);
		TestEqual(TEXT("OnDamageResolvedNative MitigatedDamage is 0.0f"), ResolvedCapture.MitigatedDamage, 0.0f);
		TestEqual(TEXT("OnDamageResolvedNative UnmitigatedDamage is 80.0f"), ResolvedCapture.UnmitigatedDamage, 80.0f);
		TestFalse(TEXT("OnDamageResolvedNative bIsCriticalHit is false"), ResolvedCapture.bIsCriticalHit);

		TestEqual(TEXT("Legacy OnDamageReceived fired via Multicast RPC on 100% shield block"), TestTarget->DamageBroadcastCount, 1);
		TestEqual(TEXT("Legacy OnDamageReceived received Unmitigated 80.0f"), TestTarget->LastUnmitigatedDamage, 80.0f);
		TestEqual(TEXT("Legacy OnDamageReceived received Mitigated 0.0f"), TestTarget->LastMitigatedDamage, 0.0f);
	}

	// Scenario B: Critical Hit Flag Propagation
	{
		TestTarget->DamageBroadcastCount = 0;
		ResolvedCaptureCount = 0;

		FCGAS_DamageResolvedData CritData;
		CritData.SourceASC = ASC;
		CritData.TargetASC = ASC;
		CritData.UnmitigatedDamage = 250.0f;
		CritData.MitigatedDamage = 180.0f;
		CritData.ShieldAbsorbed = 70.0f;
		CritData.bIsCriticalHit = true; // Critical hit!

		ASC->ReceiveDamage(CritData);

		TestEqual(TEXT("OnDamageResolvedNative fired on critical hit"), ResolvedCaptureCount, 1);
		TestTrue(TEXT("OnDamageResolvedNative bIsCriticalHit correctly propagated as true"), ResolvedCapture.bIsCriticalHit);
		TestEqual(TEXT("OnDamageResolvedNative ShieldAbsorbed is 70.0f"), ResolvedCapture.ShieldAbsorbed, 70.0f);
		TestEqual(TEXT("OnDamageResolvedNative MitigatedDamage is 180.0f"), ResolvedCapture.MitigatedDamage, 180.0f);
		TestEqual(TEXT("OnDamageResolvedNative UnmitigatedDamage is 250.0f"), ResolvedCapture.UnmitigatedDamage, 250.0f);

		TestEqual(TEXT("Legacy OnDamageReceived fired via Multicast on critical hit"), TestTarget->DamageBroadcastCount, 1);
	}

	// Scenario C: 0 Damage 0 Shield Absorbed (Must NOT fire multicast)
	{
		TestTarget->DamageBroadcastCount = 0;
		ResolvedCaptureCount = 0;

		FCGAS_DamageResolvedData ZeroData;
		ZeroData.SourceASC = ASC;
		ZeroData.TargetASC = ASC;
		ZeroData.UnmitigatedDamage = 0.0f;
		ZeroData.MitigatedDamage = 0.0f;
		ZeroData.ShieldAbsorbed = 0.0f;
		ZeroData.bIsCriticalHit = false;

		ASC->ReceiveDamage(ZeroData);

		TestEqual(TEXT("OnDamageResolvedNative fires for audit even on zero damage"), ResolvedCaptureCount, 1);
		TestEqual(TEXT("Legacy delegate does NOT fire via Multicast on zero damage (guard correctly suppressed RPC)"), TestTarget->DamageBroadcastCount, 0);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
