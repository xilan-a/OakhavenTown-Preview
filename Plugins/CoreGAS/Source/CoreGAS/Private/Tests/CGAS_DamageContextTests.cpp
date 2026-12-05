// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Modules/CGAS_AbilitySystemGlobals.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "GameplayEffect.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace CGAS_DamageContextTests
{
	struct FScopedFixture
	{
		FCGAS_TestWorldScope WorldScope{ EWorldType::Game };
		UWorld* World = nullptr;
		AActor* SourceActor = nullptr;
		AActor* TargetActor = nullptr;
		UCGAS_AbilitySystemComponent* SourceASC = nullptr;
		UCGAS_AbilitySystemComponent* TargetASC = nullptr;
		UCGAS_AttributeSet* TargetAttributes = nullptr;

		bool Initialize()
		{
			World = WorldScope.GetWorld();
			if (!World) return false;

			SourceActor = World->SpawnActor<AActor>();
			TargetActor = World->SpawnActor<AActor>();
			if (!SourceActor || !TargetActor) return false;
			SourceActor->SetRole(ROLE_Authority);
			TargetActor->SetRole(ROLE_Authority);

			SourceASC = NewObject<UCGAS_AbilitySystemComponent>(SourceActor);
			TargetASC = NewObject<UCGAS_AbilitySystemComponent>(TargetActor);
			TargetAttributes = NewObject<UCGAS_AttributeSet>(TargetActor);
			if (!SourceASC || !TargetASC || !TargetAttributes) return false;

			SourceActor->AddOwnedComponent(SourceASC);
			TargetActor->AddOwnedComponent(TargetASC);
			SourceASC->RegisterComponent();
			TargetASC->RegisterComponent();
			TargetASC->AddSpawnedAttribute(TargetAttributes);
			SourceASC->InitAbilityActorInfo(SourceActor, SourceActor);
			TargetASC->InitAbilityActorInfo(TargetActor, TargetActor);
			TargetAttributes->InitMaxHealth(100.f);
			TargetAttributes->InitHealth(100.f);
			return true;
		}
	};

	struct FCapturedEvent
	{
		int32 Count = 0;
		FGameplayEventData Payload;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_DamageContextPropagationTest,
	"CoreGAS.Damage.ContextPropagation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_DamageContextPropagationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace CGAS_DamageContextTests;

	FScopedFixture Fixture;
	if (!TestTrue(TEXT("Damage context fixture initializes"), Fixture.Initialize()))
	{
		return false;
	}

	FCapturedEvent ReceivedEvent;
	FCapturedEvent DeathEvent;
	FGameplayTagContainer DamageEventTags;
	DamageEventTags.AddTag(CGAS_Tags::Event::Damage::Received);
	DamageEventTags.AddTag(CGAS_Tags::Event::Damage::Death);
	const FDelegateHandle EventHandle = Fixture.TargetASC->AddGameplayEventTagContainerDelegate(
		DamageEventTags,
		FGameplayEventTagMulticastDelegate::FDelegate::CreateLambda(
			[&ReceivedEvent, &DeathEvent](const FGameplayTag EventTag, const FGameplayEventData* Payload)
			{
				if (!Payload)
				{
					return;
				}
				FCapturedEvent& Captured = EventTag == CGAS_Tags::Event::Damage::Death ? DeathEvent : ReceivedEvent;
				Captured.Count++;
				Captured.Payload = *Payload;
			}));

	int32 NativeBroadcastCount = 0;
	FCGAS_DamageResolvedData NativePayload;
	const FDelegateHandle NativeHandle = Fixture.TargetASC->OnDamageResolvedNative.AddLambda(
		[&NativeBroadcastCount, &NativePayload](const FCGAS_DamageResolvedData& DamageData)
		{
			NativeBroadcastCount++;
			NativePayload = DamageData;
		});

	const FVector HitLocation(150.f, 25.f, 75.f);
	FHitResult HitResult(Fixture.TargetActor, nullptr, HitLocation, FVector::BackwardVector);
	HitResult.TraceStart = FVector::ZeroVector;
	HitResult.TraceEnd = HitLocation;
	HitResult.Location = HitLocation;
	HitResult.ImpactPoint = HitLocation;

	FGameplayEffectContextHandle Context = Fixture.SourceASC->MakeEffectContext();
	Context.AddInstigator(Fixture.SourceActor, Fixture.SourceActor);
	Context.AddHitResult(HitResult, true);

	UGameplayEffect* DamageEffect = NewObject<UGameplayEffect>(GetTransientPackage());
	if (!TestNotNull(TEXT("Transient damage effect"), DamageEffect))
	{
		return false;
	}
	DamageEffect->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo DamageModifier;
	DamageModifier.Attribute = UCGAS_AttributeSet::GetDamageAttribute();
	DamageModifier.ModifierOp = EGameplayModOp::Additive;
	DamageModifier.ModifierMagnitude = FScalableFloat(125.f);
	DamageEffect->Modifiers.Add(DamageModifier);

	const FGameplayEffectSpec DamageSpec(DamageEffect, Context, 1.f);
	Fixture.TargetASC->ApplyGameplayEffectSpecToSelf(DamageSpec);

	TestEqual(TEXT("Damage received event fires once"), ReceivedEvent.Count, 1);
	TestEqual(TEXT("Death event fires once"), DeathEvent.Count, 1);
	TestEqual(TEXT("Native damage event fires once"), NativeBroadcastCount, 1);
	TestEqual(TEXT("Lethal damage clamps health to zero"), Fixture.TargetAttributes->GetHealth(), 0.f);

	const FHitResult* ReceivedContextHit = ReceivedEvent.Payload.ContextHandle.GetHitResult();
	TestNotNull(TEXT("Damage event carries effect context hit"), ReceivedContextHit);
	if (ReceivedContextHit)
	{
		TestEqual(TEXT("Damage event context preserves impact point"), ReceivedContextHit->ImpactPoint, HitLocation);
	}
	TestEqual(TEXT("Damage event carries one target-data entry"), ReceivedEvent.Payload.TargetData.Num(), 1);
	const FHitResult* ReceivedTargetHit = ReceivedEvent.Payload.TargetData.Num() > 0
		? ReceivedEvent.Payload.TargetData.Get(0)->GetHitResult()
		: nullptr;
	TestNotNull(TEXT("Damage target data exposes hit result"), ReceivedTargetHit);
	if (ReceivedTargetHit)
	{
		TestEqual(TEXT("Damage target data preserves hit actor"), ReceivedTargetHit->GetActor(), Fixture.TargetActor);
	}

	TestNotNull(TEXT("Death event carries effect context hit"), DeathEvent.Payload.ContextHandle.GetHitResult());
	TestEqual(TEXT("Death event carries target data"), DeathEvent.Payload.TargetData.Num(), 1);

	TestEqual(TEXT("Structured payload source ASC"), NativePayload.SourceASC.Get(), Fixture.SourceASC);
	TestEqual(TEXT("Structured payload target ASC"), NativePayload.TargetASC.Get(), Fixture.TargetASC);
	TestEqual(TEXT("Structured payload old health"), NativePayload.OldHealth, 100.f);
	TestEqual(TEXT("Structured payload new health"), NativePayload.NewHealth, 0.f);
	TestEqual(TEXT("Structured payload damage"), NativePayload.MitigatedDamage, 125.f);
	TestTrue(TEXT("Structured payload marks hit result"), NativePayload.bHasHitResult);
	TestNotNull(TEXT("Structured payload exposes hit result"), NativePayload.GetHitResult());
	TestEqual(TEXT("Structured payload carries target data"), NativePayload.TargetData.Num(), 1);

	Fixture.TargetASC->RemoveGameplayEventTagContainerDelegate(DamageEventTags, EventHandle);
	Fixture.TargetASC->OnDamageResolvedNative.Remove(NativeHandle);
	return true;
}

/**
 * 验证 FCGAS_GameplayEffectContext 的克隆防重入与 NetSerialize 位域序列化 [二轮审计-问题6]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_DamageContextDuplicateAndSerializationTest,
	"CoreGAS.Damage.ContextDuplicateAndSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_DamageContextDuplicateAndSerializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace CGAS_DamageContextTests;

	FScopedFixture Fixture;
	if (!TestTrue(TEXT("Damage context fixture initializes"), Fixture.Initialize())) return false;

	// 1. 验证 Duplicate 不会二次追加 Actors
	FCGAS_GameplayEffectContext OriginalContext;
	OriginalContext.AddInstigator(Fixture.SourceActor, Fixture.SourceActor);
	TArray<TWeakObjectPtr<AActor>> TargetActors;
	TargetActors.Add(Fixture.SourceActor);
	OriginalContext.AddActors(TargetActors);
	TestEqual(TEXT("Original context has 1 actor"), OriginalContext.GetActors().Num(), 1);

	TUniquePtr<FCGAS_GameplayEffectContext> ClonedContext(OriginalContext.Duplicate());
	if (!TestNotNull(TEXT("Cloned context valid"), ClonedContext.Get())) return false;
	TestEqual(TEXT("Cloned context preserves exactly 1 actor (no duplicate append)"), ClonedContext->GetActors().Num(), 1);

	// 2. 验证 NetSerialize 位掩码紧凑序列化与反序列化
	FCGAS_GameplayEffectContext NetContext;
	NetContext.SetIsCriticalHit(true);
	NetContext.SetUnmitigatedDamage(70.0f);
	NetContext.SetOldHealth(100.0f);
	NetContext.SetNewHealth(45.0f);
	NetContext.SetMitigatedDamage(55.0f);
	NetContext.SetShieldAbsorbed(15.0f);

	TArray<uint8> Buffer;
	FMemoryWriter Writer(Buffer);
	bool bWriteSuccess = false;
	const bool bWriteRet = NetContext.NetSerialize(Writer, nullptr, bWriteSuccess);
	TestTrue(TEXT("NetSerialize write returned true"), bWriteRet);
	TestTrue(TEXT("NetSerialize write succeeded"), bWriteSuccess);

	FCGAS_GameplayEffectContext DeserializedContext;
	FMemoryReader Reader(Buffer);
	bool bReadSuccess = false;
	const bool bReadRet = DeserializedContext.NetSerialize(Reader, nullptr, bReadSuccess);
	TestTrue(TEXT("NetSerialize read returned true"), bReadRet);
	TestTrue(TEXT("NetSerialize read succeeded"), bReadSuccess);

	TestTrue(TEXT("Critical hit preserved via bitmask"), DeserializedContext.IsCriticalHit());
	TestEqual(TEXT("UnmitigatedDamage preserved"), DeserializedContext.GetUnmitigatedDamage(), 70.0f);
	TestEqual(TEXT("OldHealth preserved"), DeserializedContext.GetOldHealth(), 100.0f);
	TestEqual(TEXT("NewHealth preserved"), DeserializedContext.GetNewHealth(), 45.0f);
	TestEqual(TEXT("MitigatedDamage preserved"), DeserializedContext.GetMitigatedDamage(), 55.0f);
	TestEqual(TEXT("ShieldAbsorbed preserved"), DeserializedContext.GetShieldAbsorbed(), 15.0f);

	// 3. 验证非暴击及各数值字段为 0 时正确清零（结构复用安全性）
	NetContext.SetIsCriticalHit(false);
	NetContext.SetUnmitigatedDamage(0.0f);
	NetContext.SetOldHealth(0.0f);
	NetContext.SetNewHealth(0.0f);
	NetContext.SetMitigatedDamage(0.0f);
	NetContext.SetShieldAbsorbed(0.0f);
	Buffer.Reset();
	FMemoryWriter Writer2(Buffer);
	bWriteSuccess = false;
	const bool bWriteRet2 = NetContext.NetSerialize(Writer2, nullptr, bWriteSuccess);
	TestTrue(TEXT("Second NetSerialize write returned true"), bWriteRet2);
	TestTrue(TEXT("Second NetSerialize write succeeded"), bWriteSuccess);

	FCGAS_GameplayEffectContext ReusedContext;
	ReusedContext.SetIsCriticalHit(true); // 预置为非零脏值
	ReusedContext.SetUnmitigatedDamage(555.0f);
	ReusedContext.SetOldHealth(999.0f);
	ReusedContext.SetNewHealth(888.0f);
	ReusedContext.SetMitigatedDamage(777.0f);
	ReusedContext.SetShieldAbsorbed(666.0f);

	FMemoryReader Reader2(Buffer);
	bReadSuccess = false;
	const bool bReadRet2 = ReusedContext.NetSerialize(Reader2, nullptr, bReadSuccess);
	TestTrue(TEXT("Second NetSerialize read returned true"), bReadRet2);
	TestTrue(TEXT("Second NetSerialize read succeeded"), bReadSuccess);
	TestFalse(TEXT("Critical hit cleanly reset to false on reuse"), ReusedContext.IsCriticalHit());
	TestEqual(TEXT("UnmitigatedDamage cleanly reset to 0 on reuse"), ReusedContext.GetUnmitigatedDamage(), 0.0f);
	TestEqual(TEXT("OldHealth cleanly reset to 0 on reuse"), ReusedContext.GetOldHealth(), 0.0f);
	TestEqual(TEXT("NewHealth cleanly reset to 0 on reuse"), ReusedContext.GetNewHealth(), 0.0f);
	TestEqual(TEXT("MitigatedDamage cleanly reset to 0 on reuse"), ReusedContext.GetMitigatedDamage(), 0.0f);
	TestEqual(TEXT("ShieldAbsorbed cleanly reset to 0 on reuse"), ReusedContext.GetShieldAbsorbed(), 0.0f);

	return true;
}

/**
 * 4. 验证全局 UCGAS_AbilitySystemGlobals 分配与 Context 提取 (P1-6 验收)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCGAS_AbilitySystemGlobalsContextTest,
	"CoreGAS.Damage.AbilitySystemGlobalsAllocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_AbilitySystemGlobalsContextTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证 UCGAS_AbilitySystemGlobals 实例能够分配派生类 FCGAS_GameplayEffectContext
	UCGAS_AbilitySystemGlobals* Globals = NewObject<UCGAS_AbilitySystemGlobals>(GetTransientPackage());
	if (!TestNotNull(TEXT("Globals instance valid"), Globals)) return false;

	TUniquePtr<FGameplayEffectContext> AllocatedContext(Globals->AllocGameplayEffectContext());
	if (!TestNotNull(TEXT("AllocatedContext valid"), AllocatedContext.Get())) return false;

	// 2. 验证 ScriptStruct 识别与向下转型 ExtractEffectContext
	TestEqual(TEXT("ScriptStruct is FCGAS_GameplayEffectContext"), AllocatedContext->GetScriptStruct(), FCGAS_GameplayEffectContext::StaticStruct());

	FGameplayEffectContextHandle Handle(AllocatedContext.Release());
	FCGAS_GameplayEffectContext* Extracted = FCGAS_GameplayEffectContext::ExtractEffectContext(Handle);
	if (!TestNotNull(TEXT("ExtractEffectContext succeeds on globals-allocated context"), Extracted)) return false;

	Extracted->SetIsCriticalHit(true);
	Extracted->SetUnmitigatedDamage(150.0f);
	Extracted->SetMitigatedDamage(120.0f);
	Extracted->SetShieldAbsorbed(30.0f);

	TestTrue(TEXT("Critical hit set correctly"), Extracted->IsCriticalHit());
	TestEqual(TEXT("UnmitigatedDamage correct"), Extracted->GetUnmitigatedDamage(), 150.0f);
	TestEqual(TEXT("MitigatedDamage correct"), Extracted->GetMitigatedDamage(), 120.0f);
	TestEqual(TEXT("ShieldAbsorbed correct"), Extracted->GetShieldAbsorbed(), 30.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
