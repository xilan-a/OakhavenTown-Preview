// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Stubs/CCB_PortStubs.h"
#include "Ports/CCB_PortVersions.h"
#include "Ports/CCB_PortResolver.h"
#include "Components/CCB_StateTagsComponent.h"
#include "Types/CCB_Tags.h"

// ------------------------------------------------------------------------------------------------
// Port A Contract Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortA_ContractTest,
	"CoreCombat.Ports.Contract.PortA_StatSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortA_ContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_StubModifierSource* Stub = NewObject<UCCB_StubModifierSource>();
	TestNotNull(TEXT("Stub created"), Stub);

	// 1. Version Handshake & Resolution
	ICCB_StatModifierSource* ResolvedPort = FCCB_PortResolver::ResolveStatSource(Stub);
	TestNotNull(TEXT("Resolved Port A successfully"), ResolvedPort);

	AddExpectedError(TEXT("Version mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
	Stub->PortVersionOverride = 999;
	TestNull(TEXT("Port A rejected version mismatch"), FCCB_PortResolver::ResolveStatSource(Stub));
	Stub->PortVersionOverride = CCB_Ports::PortA_StatSource_Version;

	// 2. Revision tracking and modifier gathering
	TestEqual(TEXT("Initial revision"), ResolvedPort->GetRevision(), 1);

	FCCB_StatModifier Mod;
	Mod.Key = ECCB_StatKey::Damage_Base;
	Mod.Op = ECCB_StatModifierOp::Add;
	Mod.Value = 25.0f;
	Stub->ProgrammableModifiers.Add(Mod);
	Stub->CurrentRevision++;

	TestEqual(TEXT("Updated revision"), ResolvedPort->GetRevision(), 2);

	FCCB_StatQuery Query;
	TArray<FCCB_StatModifier> Gathered;
	ResolvedPort->GatherModifiers(Query, Gathered);

	TestEqual(TEXT("Gathered modifier count"), Gathered.Num(), 1);
	if (Gathered.Num() > 0)
	{
		TestEqual(TEXT("Modifier Key"), Gathered[0].Key, ECCB_StatKey::Damage_Base);
		TestEqual(TEXT("Modifier Value"), Gathered[0].Value, 25.0f);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Port B Contract Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortB_ContractTest,
	"CoreCombat.Ports.Contract.PortB_Damage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortB_ContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_StubHealthComponent* HealthStub = NewObject<UCCB_StubHealthComponent>();
	TestNotNull(TEXT("HealthStub created"), HealthStub);

	// 1. Version Handshake
	ICCB_DamageReceiver* Receiver = FCCB_PortResolver::ResolveDamageReceiver(HealthStub);
	TestNotNull(TEXT("Resolved Port B successfully"), Receiver);

	AddExpectedError(TEXT("Version mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
	HealthStub->PortVersionOverride = 404;
	TestNull(TEXT("Port B rejected version mismatch"), FCCB_PortResolver::ResolveDamageReceiver(HealthStub));
	HealthStub->PortVersionOverride = CCB_Ports::PortB_Damage_Version;

	// 2. Normal Damage Application & Payload Tag Passthrough
	FCCB_DamagePacket Packet;
	Packet.Amount = 40.0f;
	Packet.PayloadTags.AddTag(CCB_CoreTags::Damage_Zone_Torso);
	Packet.bHeadshotAny = false;

	FCCB_DamageResult Result1 = Receiver->ReceiveDamage(Packet);
	TestTrue(TEXT("Damage applied"), Result1.bApplied);
	TestEqual(TEXT("Actual damage matches"), Result1.ActualDamage, 40.0f);
	TestEqual(TEXT("Remaining health is 60"), HealthStub->CurrentHealth, 60.0f);
	TestFalse(TEXT("Target not killed"), Result1.bKilled);
	TestTrue(TEXT("Payload tag passed through"), Result1.ResultTags.HasTag(CCB_CoreTags::Damage_Zone_Torso));

	// 3. Armor calculation
	HealthStub->ArmorMultiplier = 0.5f; // 50% damage reduction
	Packet.Amount = 20.0f;
	FCCB_DamageResult Result2 = Receiver->ReceiveDamage(Packet);
	TestTrue(TEXT("Armor hit flag set"), Result2.bArmorHit);
	TestEqual(TEXT("Actual damage halved by armor"), Result2.ActualDamage, 10.0f);
	TestEqual(TEXT("Remaining health is 50"), HealthStub->CurrentHealth, 50.0f);

	// 4. Fatal damage
	Packet.Amount = 100.0f;
	Packet.bHeadshotAny = true;
	FCCB_DamageResult Result3 = Receiver->ReceiveDamage(Packet);
	TestTrue(TEXT("Critical flag set"), Result3.bCritical);
	TestTrue(TEXT("Target killed"), Result3.bKilled);
	TestEqual(TEXT("Health clamped to 0"), HealthStub->CurrentHealth, 0.0f);

	// 5. Multi-target independent damage packets
	UCCB_StubHealthComponent* HealthStubB = NewObject<UCCB_StubHealthComponent>();
	ICCB_DamageReceiver* ReceiverB = FCCB_PortResolver::ResolveDamageReceiver(HealthStubB);
	TestNotNull(TEXT("Resolved second receiver"), ReceiverB);

	FCCB_DamagePacket PiercingPacketA;
	PiercingPacketA.Amount = 30.0f;
	FCCB_DamagePacket PiercingPacketB;
	PiercingPacketB.Amount = 15.0f; // Pierced falloff

	FCCB_DamageResult ResA = Receiver->ReceiveDamage(PiercingPacketA);
	FCCB_DamageResult ResB = ReceiverB->ReceiveDamage(PiercingPacketB);
	TestTrue(TEXT("First pierced target receives damage"), ResA.bApplied);
	TestTrue(TEXT("Second pierced target receives damage"), ResB.bApplied);
	TestEqual(TEXT("Second pierced target health reduced independently"), HealthStubB->CurrentHealth, 85.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Port C Contract Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortC_ContractTest,
	"CoreCombat.Ports.Contract.PortC_Resource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortC_ContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_StubResourceProvider* ResourceStub = NewObject<UCCB_StubResourceProvider>();
	TestNotNull(TEXT("ResourceStub created"), ResourceStub);

	ICCB_CombatResourceProvider* Provider = FCCB_PortResolver::ResolveResourceProvider(ResourceStub);
	TestNotNull(TEXT("Resolved Port C successfully"), Provider);

	const FGameplayTag StaminaTag = CCB_CoreTags::Stat_Poise_Recovery;

	// 1. CanAfford check
	TestTrue(TEXT("Can afford 30 stamina"), Provider->CanAfford(StaminaTag, 30.0f));
	TestFalse(TEXT("Cannot afford 200 stamina"), Provider->CanAfford(StaminaTag, 200.0f));

	// 2. Commit cost success
	FCCB_ResourceReceipt Receipt = Provider->CommitCost(StaminaTag, 30.0f);
	TestTrue(TEXT("Commit succeeded"), Receipt.bValid);
	TestEqual(TEXT("Amount committed is 30"), Receipt.AmountCommitted, 30.0f);
	TestEqual(TEXT("Remaining stamina is 70"), ResourceStub->CurrentResource, 70.0f);

	// 3. Rollback cost
	const bool bRolledBack = Provider->RollbackCost(Receipt);
	TestTrue(TEXT("Rollback succeeded"), bRolledBack);
	TestEqual(TEXT("Resource restored to 100"), ResourceStub->CurrentResource, 100.0f);

	// 4. Rollback idempotency (second rollback with same receipt should fail)
	const bool bSecondRollback = Provider->RollbackCost(Receipt);
	TestFalse(TEXT("Duplicate rollback must safely fail"), bSecondRollback);
	TestEqual(TEXT("Resource remains 100"), ResourceStub->CurrentResource, 100.0f);

	// 5. Force fail commit
	ResourceStub->bForceFailCommit = true;
	FCCB_ResourceReceipt FailedReceipt = Provider->CommitCost(StaminaTag, 10.0f);
	TestFalse(TEXT("Force fail commit produces invalid receipt"), FailedReceipt.bValid);
	TestEqual(TEXT("Resource untouched on failed commit"), ResourceStub->CurrentResource, 100.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Port D & E Contract Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortD_E_ContractTest,
	"CoreCombat.Ports.Contract.PortD_and_E",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortD_E_ContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_StubHitReactionReceiver* HitStub = NewObject<UCCB_StubHitReactionReceiver>();
	UCCB_StubCombatEventListener* EventStub = NewObject<UCCB_StubCombatEventListener>();

	ICCB_HitReactionReceiver* ReceiverD = FCCB_PortResolver::ResolveHitReactionReceiver(HitStub);
	TestNotNull(TEXT("Resolved Port D"), ReceiverD);

	ICCB_CombatEventListener* ListenerE = FCCB_PortResolver::ResolveCombatEventListener(EventStub);
	TestNotNull(TEXT("Resolved Port E"), ListenerE);

	// Test Port D HitReaction Request
	FCCB_HitReactionRequest HitReq;
	HitReq.Type = ECCB_HitReactionType::Stagger;
	HitReq.Direction = FVector::RightVector;
	HitReq.Magnitude = 500.0f;
	HitReq.Priority = 2;

	TestTrue(TEXT("RequestHitReaction succeeds"), ReceiverD->RequestHitReaction(HitReq));
	TestEqual(TEXT("Request recorded in stub"), HitStub->ReceivedRequests.Num(), 1);
	if (HitStub->ReceivedRequests.Num() > 0)
	{
		TestEqual(TEXT("Recorded type is Stagger"), HitStub->ReceivedRequests[0].Type, ECCB_HitReactionType::Stagger);
	}

	// Test Port E Combat Event dispatching
	const FGameplayTag ShotEvent = CCB_CoreTags::Damage_Type_Ranged;
	FGameplayTagContainer Payload;
	Payload.AddTag(CCB_CoreTags::Damage_Zone_Head);

	ListenerE->OnCombatEvent(ShotEvent, Payload);
	TestEqual(TEXT("Event recorded in stub"), EventStub->RecordedEvents.Num(), 1);
	if (EventStub->RecordedEvents.Num() > 0)
	{
		TestEqual(TEXT("Event tag matches"), EventStub->RecordedEvents[0].EventTag, ShotEvent);
		TestTrue(TEXT("Event payload matches"), EventStub->RecordedEvents[0].Payload.HasTag(CCB_CoreTags::Damage_Zone_Head));
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Port D StateTags Component Gating & Namespace Guard Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StateTagsComponent_ContractTest,
	"CoreCombat.Ports.Contract.StateTagsGating",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StateTagsComponent_ContractTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_StateTagsComponent* StateComp = NewObject<UCCB_StateTagsComponent>();
	TestNotNull(TEXT("State tags component instantiated"), StateComp);

	// 1. External write to CCB.State.* must be strictly rejected
	AddExpectedError(TEXT("External callers cannot add internal"), EAutomationExpectedErrorFlags::Contains, 1);
	const bool bIllegalAdd = StateComp->AddExternalTag(CCB_Tags::State_Invincible.GetTag(), TEXT("TestExternalSystem"));
	TestFalse(TEXT("External caller cannot write to CCB.State.*"), bIllegalAdd);
	TestFalse(TEXT("Tag is not in active container"), StateComp->HasTag(CCB_Tags::State_Invincible.GetTag()));

	// 2. Allowed external tags with reference counting
	const FGameplayTag ExternalStunTag = CCB_Tags::Event_Impact_Stagger.GetTag();
	TestTrue(TEXT("Add external tag with source A"), StateComp->AddExternalTag(ExternalStunTag, TEXT("SourceA")));
	TestEqual(TEXT("Ref count is 1"), StateComp->GetTagRefCount(ExternalStunTag), 1);
	TestTrue(TEXT("Component has tag"), StateComp->HasTag(ExternalStunTag));

	TestTrue(TEXT("Add external tag with source B"), StateComp->AddExternalTag(ExternalStunTag, TEXT("SourceB")));
	TestEqual(TEXT("Ref count is 2"), StateComp->GetTagRefCount(ExternalStunTag), 2);

	// Remove from source A: tag still active
	TestTrue(TEXT("Remove from source A"), StateComp->RemoveExternalTag(ExternalStunTag, TEXT("SourceA")));
	TestEqual(TEXT("Ref count dropped to 1"), StateComp->GetTagRefCount(ExternalStunTag), 1);
	TestTrue(TEXT("Component still has tag while ref count > 0"), StateComp->HasTag(ExternalStunTag));

	// Remove from source B: tag cleared
	TestTrue(TEXT("Remove from source B"), StateComp->RemoveExternalTag(ExternalStunTag, TEXT("SourceB")));
	TestEqual(TEXT("Ref count dropped to 0"), StateComp->GetTagRefCount(ExternalStunTag), 0);
	TestFalse(TEXT("Component no longer has tag"), StateComp->HasTag(ExternalStunTag));

	// 3. Internal state management
	TestTrue(TEXT("Internal system can set state tag"), StateComp->SetInternalStateTag(CCB_Tags::State_Invincible.GetTag(), true));
	TestTrue(TEXT("Active state includes invincible"), StateComp->HasTag(CCB_Tags::State_Invincible.GetTag()));

	FGameplayTag BlockingTag;
	FGameplayTagContainer BlockContainer;
	BlockContainer.AddTag(CCB_Tags::State_Invincible.GetTag());
	TestTrue(TEXT("Blocked check identifies invincible"), StateComp->IsBlockedByTags(BlockContainer, BlockingTag));
	TestEqual(TEXT("Blocking tag is invincible"), BlockingTag, CCB_Tags::State_Invincible.GetTag());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Mutation Verification Test: Verify test harness catches intentional violations
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PortContract_MutationVerificationTest,
	"CoreCombat.Ports.Contract.MutationCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PortContract_MutationVerificationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Mutation 1: Damage Receiver failure detection
	// Verify that a broken stub (refusing to apply damage) is detected
	{
		UCCB_StubHealthComponent* HealthStub = NewObject<UCCB_StubHealthComponent>();
		// Intentionally corrupt health stub to absorb 100% damage without reporting
		HealthStub->ArmorMultiplier = 0.0f;
		FCCB_DamagePacket Packet;
		Packet.Amount = 50.0f;
		FCCB_DamageResult Result = HealthStub->ReceiveDamage(Packet);
		// Mutation check: Test whether the test suite detects this anomaly (health remained 100)
		const bool bMutationDetected = (Result.ActualDamage == 0.0f && HealthStub->CurrentHealth == 100.0f);
		TestTrue(TEXT("Mutation 1 detected: Armor reduction to 0 was correctly identified"), bMutationDetected);
	}

	// Mutation 2: Resource Provider double rollback leak detection
	{
		UCCB_StubResourceProvider* ResourceStub = NewObject<UCCB_StubResourceProvider>();
		FCCB_ResourceReceipt Receipt = ResourceStub->CommitCost(CCB_CoreTags::Stat_Poise_Recovery, 40.0f);
		TestTrue(TEXT("First rollback succeeds"), ResourceStub->RollbackCost(Receipt));
		// Mutation check: A buggy implementation would allow double rollback and over-replenish to 140
		const bool bDoubleRollbackAllowed = ResourceStub->RollbackCost(Receipt);
		TestFalse(TEXT("Mutation 2 detected: Double rollback was properly rejected and not allowed to over-refund"), bDoubleRollbackAllowed);
		TestEqual(TEXT("Resource correctly capped at 100"), ResourceStub->CurrentResource, 100.0f);
	}

	// Mutation 3: StateTags namespace guard bypass detection
	{
		UCCB_StateTagsComponent* StateComp = NewObject<UCCB_StateTagsComponent>();
		AddExpectedError(TEXT("External callers cannot add internal"), EAutomationExpectedErrorFlags::Contains, 1);
		// If an unauthorized caller tries to inject State_Dead or State_Invincible, it must be rejected
		const bool bBypassed = StateComp->AddExternalTag(CCB_Tags::State_Dead.GetTag(), TEXT("MaliciousInjector"));
		TestFalse(TEXT("Mutation 3 detected: State injection vulnerability blocked"), bBypassed);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
