// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_DailyEnergyAttributeSet.h"
#include "Components/Submodules/CGAS_SurvivalAttributeSet.h"
#include "Actors/CGAS_NPCCharacter.h"
#include "GameFramework/PlayerController.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "SaveGame/CGAS_SaveGame.h"
#include "Tests/CGAS_TestDelegateTarget.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "GameplayEffect.h"
#include <limits>

namespace CGAS_SaveTest
{
	/**
	 * Build a spawned ACGAS_NPCCharacter and initialize its ASC/AttributeSet
	 * enough for SetNumericAttributeBase and authority checks to match runtime.
	 */
	struct FFixture
	{
		FCGAS_TestWorldScope WorldScope{ EWorldType::Game };
		UWorld* World = nullptr;
		ACGAS_NPCCharacter* NPC = nullptr;
		UAbilitySystemComponent* ASC = nullptr;
		UCGAS_AttributeSet* AttrSet = nullptr;

		~FFixture()
		{
			if (NPC && World)
			{
				World->DestroyActor(NPC);
				NPC = nullptr;
			}
		}

		bool Build()
		{
			World = WorldScope.GetWorld();
			if (!World) return false;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			NPC = World->SpawnActor<ACGAS_NPCCharacter>(SpawnParams);
			if (!NPC) return false;

			ASC = NPC->GetAbilitySystemComponent();
			if (!ASC) return false;

			AttrSet = NPC->GetAttributeSetBase();
			if (!AttrSet)
			{
				AttrSet = NewObject<UCGAS_AttributeSet>(NPC);
				if (!AttrSet) return false;
			}

			// Wire up the AttributeSet on the ASC so attribute lookups succeed.
			if (!ASC->GetSet<UCGAS_AttributeSet>()) ASC->AddSpawnedAttribute(AttrSet);

			// Initialize AbilityActorInfo so that IsValid() checks on ActorInfo pass.
			ASC->InitAbilityActorInfo(NPC, NPC);
			return true;
		}

		void Seed(float Health, float MaxHealth, float Stamina, float MaxStamina)
		{
			AttrSet->InitMaxHealth(MaxHealth);
			AttrSet->InitMaxStamina(MaxStamina);
			AttrSet->InitHealth(Health);
			AttrSet->InitStamina(Stamina);
		}
	};
}

// -----------------------------------------------------------------------------
// Test 1: ResolvePlayerSaveID null-safety + fallback chain
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameResolveIDTest,
	"CoreGAS.SaveGame.ResolvePlayerSaveID",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameResolveIDTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Null PC -> safe fallback string (must NOT be empty so we never write
	// an entry keyed by empty string).
	const FString NullId = UCGAS_SaveGame::ResolvePlayerSaveID(nullptr);
	TestEqual(TEXT("null PC fallback"), NullId, FString(TEXT("UnknownPlayer")));

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: CaptureFromASC reads the live AttributeSet values
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameCaptureFromASCTest,
	"CoreGAS.SaveGame.CaptureFromASC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameCaptureFromASCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CGAS_SaveTest::FFixture F;
	if (!F.Build())
	{
		AddError(TEXT("Failed to build CGAS NPC fixture."));
		return false;
	}

	F.Seed(/*Health=*/75, /*MaxHealth=*/120, /*Stamina=*/40, /*MaxStamina=*/80);

	FCGAS_AttributeSnapshot Snap;
	const bool bOk = UCGAS_SaveGame::CaptureFromASC(F.ASC, Snap);
	TestTrue(TEXT("CaptureFromASC returns true"), bOk);

	TestEqual(TEXT("Captured Health"),     Snap.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Vital::Health),     75.f);
	TestEqual(TEXT("Captured MaxHealth"),  Snap.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Vital::MaxHealth),  120.f);
	TestEqual(TEXT("Captured Stamina"),    Snap.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Resource::Stamina),    40.f);
	TestEqual(TEXT("Captured MaxStamina"), Snap.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Resource::MaxStamina), 80.f);

	FCGAS_AttributeSnapshot Untouched;
	const bool bNull = UCGAS_SaveGame::CaptureFromASC(nullptr, Untouched);
	TestFalse(TEXT("CaptureFromASC(null) returns false"), bNull);

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: ApplyToASC writes Max-then-clamped-Current
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameApplyToASCTest,
	"CoreGAS.SaveGame.ApplyToASC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameApplyToASCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CGAS_SaveTest::FFixture F;
	if (!F.Build())
	{
		AddError(TEXT("Failed to build CGAS NPC fixture."));
		return false;
	}

	// Seed with default values, then apply a saved snapshot with a higher Max.
	F.Seed(100, 100, 100, 100);

	FCGAS_AttributeSnapshot Snap;
	Snap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 60.f);
	Snap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 150.f);   // permanent +50 upgrade
	Snap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 30.f);
	Snap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::MaxStamina, 90.f);

	// 注册并测试属性更改 Delegate 的刷新
	bool bHealthDelegateFired = false;
	bool bMaxHealthDelegateFired = false;

	FDelegateHandle HealthHandle = F.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_AttributeSet::GetHealthAttribute()).AddLambda(
		[&bHealthDelegateFired](const FOnAttributeChangeData& Data)
		{
			if (FMath::IsNearlyEqual(Data.NewValue, 60.f))
			{
				bHealthDelegateFired = true;
			}
		});

	FDelegateHandle MaxHealthHandle = F.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_AttributeSet::GetMaxHealthAttribute()).AddLambda(
		[&bMaxHealthDelegateFired](const FOnAttributeChangeData& Data)
		{
			if (FMath::IsNearlyEqual(Data.NewValue, 150.f))
			{
				bMaxHealthDelegateFired = true;
			}
		});

	const bool bOk = UCGAS_SaveGame::ApplyToASC(F.ASC, Snap);
	TestTrue(TEXT("ApplyToASC returns true"), bOk);

	TestTrue(TEXT("Health change delegate fired with correct value"), bHealthDelegateFired);
	TestTrue(TEXT("MaxHealth change delegate fired with correct value"), bMaxHealthDelegateFired);

	// 清理监听绑定
	F.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_AttributeSet::GetHealthAttribute()).Remove(HealthHandle);
	F.ASC->GetGameplayAttributeValueChangeDelegate(UCGAS_AttributeSet::GetMaxHealthAttribute()).Remove(MaxHealthHandle);

	// Verify the ASC's live values match what we wrote.
	const float Health     = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute());
	const float MaxHealth  = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetMaxHealthAttribute());
	const float Stamina    = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetStaminaAttribute());
	const float MaxStamina = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetMaxStaminaAttribute());

	TestEqual(TEXT("Applied Health"),     Health,     60.f);
	TestEqual(TEXT("Applied MaxHealth"),  MaxHealth,  150.f);
	TestEqual(TEXT("Applied Stamina"),    Stamina,    30.f);
	TestEqual(TEXT("Applied MaxStamina"), MaxStamina, 90.f);

	// Apply a snapshot whose Current > Max — must be clamped.
	FCGAS_AttributeSnapshot Bad;
	Bad.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 999.f);   // way above Max
	Bad.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 100.f);
	Bad.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 200.f);
	Bad.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::MaxStamina, 100.f);

	const bool bClampOk = UCGAS_SaveGame::ApplyToASC(F.ASC, Bad);
	TestTrue(TEXT("ApplyToASC clamp path returns true"), bClampOk);

	const float HealthClamped  = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute());
	const float StaminaClamped = F.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetStaminaAttribute());
	TestEqual(TEXT("Health clamped to MaxHealth"),  HealthClamped,  100.f);
	TestEqual(TEXT("Stamina clamped to MaxStamina"), StaminaClamped, 100.f);

	// Client/non-authority restore must not mutate authoritative character state.
	CGAS_SaveTest::FFixture FClient;
	if (!FClient.Build())
	{
		AddError(TEXT("Failed to build non-authority CGAS NPC fixture."));
		return false;
	}

	FClient.NPC->SetRole(ROLE_SimulatedProxy);
	FClient.Seed(20, 80, 25, 90);

	FCGAS_AttributeSnapshot ClientSnap;
	ClientSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 70.f);
	ClientSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 200.f);
	ClientSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 60.f);
	ClientSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::MaxStamina, 180.f);

	const bool bClientApply = UCGAS_SaveGame::ApplyToASC(FClient.ASC, ClientSnap);
	TestFalse(TEXT("ApplyToASC on non-authority ASC must return false"), bClientApply);
	TestEqual(TEXT("Non-authority Health remains unchanged"),
		FClient.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute()), 20.f);
	TestEqual(TEXT("Non-authority MaxHealth remains unchanged"),
		FClient.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetMaxHealthAttribute()), 80.f);

	// Verify that ApplyToASC on an uninitialized ASC (AbilityActorInfo->OwnerActor not set) returns false
	AActor* UninitActor = F.World->SpawnActor<AActor>();
	if (TestNotNull(TEXT("UninitActor spawned"), UninitActor))
	{
		UninitActor->SetRole(ROLE_Authority);
		UCGAS_AbilitySystemComponent* UninitASC = NewObject<UCGAS_AbilitySystemComponent>(UninitActor);
		UCGAS_AttributeSet* UninitAttr = NewObject<UCGAS_AttributeSet>(UninitActor);
		if (TestNotNull(TEXT("UninitASC created"), UninitASC) && TestNotNull(TEXT("UninitAttr created"), UninitAttr))
		{
			UninitActor->AddOwnedComponent(UninitASC);
			UninitASC->RegisterComponent();
			UninitASC->AddSpawnedAttribute(UninitAttr);
			// Intentionally skip InitAbilityActorInfo
			FCGAS_AttributeSnapshot DummySnap;
			const bool bFailOk = UCGAS_SaveGame::ApplyToASC(UninitASC, DummySnap);
			TestFalse(TEXT("ApplyToASC on uninitialized ASC must return false"), bFailOk);
		}
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: Entry container helpers — Add via Capture / Find / Remove / Reset
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameEntryContainerTest,
	"CoreGAS.SaveGame.EntryContainer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameEntryContainerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCGAS_SaveGame* Save = NewObject<UCGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame instance"), Save)) return false;

	// Direct manipulation (avoids needing live PlayerControllers).
	FCGAS_SaveEntry A; A.Identifier = TEXT("Player_A"); A.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 50.f);
	FCGAS_SaveEntry B; B.Identifier = TEXT("Player_B"); B.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 99.f);
	Save->Entries.Add(A);
	Save->Entries.Add(B);

	// FindEntry hit / miss.
	FCGAS_SaveEntry FoundA;
	TestTrue(TEXT("FindEntry hit"), Save->FindEntry(TEXT("Player_A"), FoundA));
	TestEqual(TEXT("Found A health"), FoundA.Snapshot.BaseAttributeValues.FindRef(CGAS_Tags::Attribute::Vital::Health), 50.f);

	FCGAS_SaveEntry Missing;
	TestFalse(TEXT("FindEntry miss"), Save->FindEntry(TEXT("DoesNotExist"), Missing));

	// RemoveEntry.
	TestTrue(TEXT("RemoveEntry hit"), Save->RemoveEntry(TEXT("Player_A")));
	TestFalse(TEXT("RemoveEntry already gone"), Save->RemoveEntry(TEXT("Player_A")));
	TestEqual(TEXT("Entries count after remove"), Save->Entries.Num(), 1);
	TestEqual(TEXT("Remaining identifier is B"),
		Save->Entries[0].Identifier, FString(TEXT("Player_B")));

	// ResetEntries clears.
	Save->ResetEntries();
	TestEqual(TEXT("Entries empty after reset"), Save->Entries.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameCaptureFromWorldClearsStaleEntriesTest,
	"CoreGAS.SaveGame.CaptureFromWorldClearsStaleEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameCaptureFromWorldClearsStaleEntriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UCGAS_SaveGame* Save = NewObject<UCGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FCGAS_SaveEntry StaleEntry;
	StaleEntry.Identifier = TEXT("StalePlayer");
	Save->Entries.Add(StaleEntry);

	const int32 CapturedCount = Save->CaptureFromWorld(World);
	TestEqual(TEXT("No CGAS controllers captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale CGAS entries cleared"), Save->Entries.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameSingleEntryFallbackTest,
	"CoreGAS.SaveGame.SingleEntryFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameSingleEntryFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	APlayerController* PC = World->SpawnActor<APlayerController>();
	ACGAS_NPCCharacter* NPC = World->SpawnActor<ACGAS_NPCCharacter>();
	if (!TestNotNull(TEXT("PlayerController"), PC) || !TestNotNull(TEXT("NPC"), NPC)) return false;

	PC->Possess(NPC);
	UAbilitySystemComponent* ASC = NPC->GetAbilitySystemComponent();
	UCGAS_AttributeSet* AttrSet = NPC->GetAttributeSetBase();
	if (!AttrSet && ASC)
	{
		AttrSet = NewObject<UCGAS_AttributeSet>(NPC);
	}
	if (!TestNotNull(TEXT("ASC"), ASC) || !TestNotNull(TEXT("AttributeSet"), AttrSet)) return false;

	if (!ASC->GetSet<UCGAS_AttributeSet>()) ASC->AddSpawnedAttribute(AttrSet);
	ASC->InitAbilityActorInfo(NPC, NPC);
	AttrSet->InitMaxHealth(100.f);
	AttrSet->InitHealth(100.f);
	AttrSet->InitMaxStamina(100.f);
	AttrSet->InitStamina(100.f);

	UCGAS_SaveGame* Save = NewObject<UCGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FCGAS_SaveEntry LegacyEntry;
	LegacyEntry.Identifier = TEXT("LegacyCoreGASPlayerId");
	LegacyEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 35.f);
	LegacyEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 140.f);
	LegacyEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 45.f);
	LegacyEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::MaxStamina, 110.f);
	Save->Entries.Add(LegacyEntry);

	FCGAS_SaveEntry OtherEntry;
	OtherEntry.Identifier = TEXT("AnotherPlayer");
	OtherEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 5.f);
	OtherEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 5.f);
	OtherEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 5.f);
	OtherEntry.Snapshot.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::MaxStamina, 5.f);
	Save->Entries.Add(OtherEntry);

	TestFalse(TEXT("Fallback does not apply when multiple entries exist"),
		Save->ApplyToPlayerController(PC, true));
	TestEqual(TEXT("Health unchanged after multi-entry miss"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute()),
		100.f);

	Save->Entries.RemoveAt(1);

	TestFalse(TEXT("Single entry mismatch does not apply without fallback flag"),
		Save->ApplyToPlayerController(PC, false));
	TestEqual(TEXT("Health unchanged without fallback flag"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute()),
		100.f);

	TestTrue(TEXT("Single entry fallback applies legacy row"),
		Save->ApplyToPlayerController(PC, true));
	TestEqual(TEXT("Fallback restored Health"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute()),
		35.f);
	TestEqual(TEXT("Fallback restored MaxHealth"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetMaxHealthAttribute()),
		140.f);
	TestEqual(TEXT("Fallback restored Stamina"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetStaminaAttribute()),
		45.f);
	TestEqual(TEXT("Fallback restored MaxStamina"),
		ASC->GetNumericAttribute(UCGAS_AttributeSet::GetMaxStaminaAttribute()),
		110.f);

	PC->UnPossess();
	World->DestroyActor(NPC);
	World->DestroyActor(PC);
	return true;
}

// -----------------------------------------------------------------------------
// Test 7: FullBaseValueRoundtrip — 确保临时 GameplayEffect Buff 不会被烘焙进存档快照中
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameFullBaseValueRoundtripTest,
	"CoreGAS.SaveGame.FullBaseValueRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameFullBaseValueRoundtripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CGAS_SaveTest::FFixture FSource;
	if (!FSource.Build()) return false;

	// 1. 设置基础属性：Health=75, MaxHealth=200, Stamina=40, MaxStamina=80
	FSource.Seed(/*Health=*/75.f, /*MaxHealth=*/200.f, /*Stamina=*/40.f, /*MaxStamina=*/80.f);

	// 2. 施加临时 GameplayEffect Buff (Infinite Additive +50 Health)
	UGameplayEffect* BuffGE = NewObject<UGameplayEffect>(GetTransientPackage());
	BuffGE->DurationPolicy = EGameplayEffectDurationType::Infinite;
	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = UCGAS_AttributeSet::GetHealthAttribute();
	ModInfo.ModifierOp = EGameplayModOp::Additive;
	ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(50.f));
	BuffGE->Modifiers.Add(ModInfo);

	FGameplayEffectContextHandle Context = FSource.ASC->MakeEffectContext();
	FSource.ASC->ApplyGameplayEffectToSelf(BuffGE, 1.f, Context);

	// 3. 验证当前值受 Buff 影响增至 125，而 BaseValue 仍为 75
	const float CurrentHealth = FSource.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute());
	const float BaseHealth = FSource.ASC->GetNumericAttributeBase(UCGAS_AttributeSet::GetHealthAttribute());
	TestEqual(TEXT("Live CurrentHealth includes Buff"), CurrentHealth, 125.f);
	TestEqual(TEXT("Live BaseHealth remains unbuffed"), BaseHealth, 75.f);

	// 4. 捕获快照
	FCGAS_AttributeSnapshot Snap;
	const bool bCapOk = UCGAS_SaveGame::CaptureFromASC(FSource.ASC, Snap);
	TestTrue(TEXT("CaptureFromASC succeeded"), bCapOk);

	// 5. 校验快照中只记录 BaseValue (75.f)，决不能记录 125.f
	if (const float* TagHealth = Snap.BaseAttributeValues.Find(CGAS_Tags::Attribute::Vital::Health))
	{
		TestEqual(TEXT("Snapshot BaseAttributeValues Health is BaseValue"), *TagHealth, 75.f);
	}
	else
	{
		AddError(TEXT("Snapshot BaseAttributeValues does not contain Vital.Health"));
	}

	// 6. 还原到全新的目标 Actor (初始生命值为 100)
	CGAS_SaveTest::FFixture FTarget;
	if (!FTarget.Build()) return false;
	FTarget.Seed(/*Health=*/100.f, /*MaxHealth=*/200.f, /*Stamina=*/100.f, /*MaxStamina=*/100.f);

	const bool bApplyOk = UCGAS_SaveGame::ApplyToASC(FTarget.ASC, Snap);
	TestTrue(TEXT("ApplyToASC succeeded on target"), bApplyOk);

	// 7. 验证目标 Actor 仅还原纯净基础值，未被施加的临时 Buff 污染
	const float RestoredCurrentHealth = FTarget.ASC->GetNumericAttribute(UCGAS_AttributeSet::GetHealthAttribute());
	const float RestoredBaseHealth = FTarget.ASC->GetNumericAttributeBase(UCGAS_AttributeSet::GetHealthAttribute());
	TestEqual(TEXT("Target CurrentHealth restored to base value"), RestoredCurrentHealth, 75.f);
	TestEqual(TEXT("Target BaseHealth restored to base value"), RestoredBaseHealth, 75.f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 8: PersistentEffectSaveEffectTagQuery — 验证真实非 Instant 持久化 GE 的捕获、恢复 (等级/层数)、清理与 Instant GE 拒绝 [CGAS-P2-40]
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGamePersistentEffectSaveEffectTagQueryTest,
	"CoreGAS.SaveGame.PersistentEffectSaveEffectTagQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGamePersistentEffectSaveEffectTagQueryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CGAS_SaveTest::FFixture FSource;
	if (!FSource.Build()) return false;
	FSource.Seed(100.f, 200.f, 100.f, 100.f);

	// 1. 在 Source ASC 上施加真实非 Instant UClass 持久 GE (Level = 3.0, StackCount = 2, 带 SaveEffect 标签)
	FGameplayEffectContextHandle Context1 = FSource.ASC->MakeEffectContext();
	Context1.AddSourceObject(FSource.ASC->GetOwnerActor());
	FGameplayEffectSpecHandle Spec1 = FSource.ASC->MakeOutgoingSpec(UCGAS_TestPersistentGameplayEffect::StaticClass(), 3.0f, Context1);
	if (!TestTrue(TEXT("Spec1 valid"), Spec1.IsValid())) return false;
	Spec1.Data->AddDynamicAssetTag(CGAS_Tags::Persistence::SaveEffect);
	Spec1.Data->SetStackCount(2);
	const FActiveGameplayEffectHandle SourcePersistentHandle = FSource.ASC->ApplyGameplayEffectSpecToSelf(*Spec1.Data.Get());
	TestTrue(TEXT("Source persistent GE applied"), SourcePersistentHandle.IsValid());

	// 2. 施加一个不带 SaveEffect 标签的普通 Infinite GE
	UGameplayEffect* TransientGE = NewObject<UGameplayEffect>(GetTransientPackage());
	TransientGE->DurationPolicy = EGameplayEffectDurationType::Infinite;
	FGameplayEffectContextHandle Context2 = FSource.ASC->MakeEffectContext();
	Context2.AddSourceObject(FSource.ASC->GetOwnerActor());
	FSource.ASC->ApplyGameplayEffectToSelf(TransientGE, 1.0f, Context2);

	// 3. 捕获快照，验证仅捕获带有 SaveEffect 的持久 GE 且完整保留类路径/等级/层数
	FCGAS_AttributeSnapshot Snap;
	const bool bCapOk = UCGAS_SaveGame::CaptureFromASC(FSource.ASC, Snap);
	TestTrue(TEXT("CaptureFromASC succeeded"), bCapOk);
	TestEqual(TEXT("Only GE with SaveEffect tag is captured"), Snap.PersistentEffects.Num(), 1);
	if (Snap.PersistentEffects.Num() == 1)
	{
		TestEqual(TEXT("Captured class path matches UCGAS_TestPersistentGameplayEffect"),
			Snap.PersistentEffects[0].EffectClassPath,
			UCGAS_TestPersistentGameplayEffect::StaticClass()->GetPathName());
		TestEqual(TEXT("Captured EffectLevel is 3.0"), Snap.PersistentEffects[0].EffectLevel, 3.0f);
		TestEqual(TEXT("Captured StackCount is 2"), Snap.PersistentEffects[0].StackCount, 2);
	}

	// 4. 在 Target ASC 上预先挂载：
	//    A) 旧持久化效果 (Level=1, Stack=1，预期被清理并替换为 Level=3, Stack=2)
	//    B) 无 SaveEffect 标签的普通临时效果 (预期保持存活)
	CGAS_SaveTest::FFixture FTarget;
	if (!FTarget.Build()) return false;
	FTarget.Seed(100.f, 200.f, 100.f, 100.f);

	FGameplayEffectContextHandle TargetCtx = FTarget.ASC->MakeEffectContext();
	TargetCtx.AddSourceObject(FTarget.ASC->GetOwnerActor());

	FGameplayEffectSpecHandle OldPersistentSpec = FTarget.ASC->MakeOutgoingSpec(UCGAS_TestPersistentGameplayEffect::StaticClass(), 1.0f, TargetCtx);
	if (!TestTrue(TEXT("OldPersistentSpec valid"), OldPersistentSpec.IsValid())) return false;
	OldPersistentSpec.Data->AddDynamicAssetTag(CGAS_Tags::Persistence::SaveEffect);
	const FActiveGameplayEffectHandle OldPersistentHandle = FTarget.ASC->ApplyGameplayEffectSpecToSelf(*OldPersistentSpec.Data.Get());
	TestTrue(TEXT("OldPersistentHandle is valid"), OldPersistentHandle.IsValid());

	UGameplayEffect* UnrelatedGE = NewObject<UGameplayEffect>(GetTransientPackage());
	UnrelatedGE->DurationPolicy = EGameplayEffectDurationType::Infinite;
	const FActiveGameplayEffectHandle UnrelatedHandle = FTarget.ASC->ApplyGameplayEffectToSelf(UnrelatedGE, 1.0f, TargetCtx);
	TestTrue(TEXT("UnrelatedHandle is valid"), UnrelatedHandle.IsValid());

	TestEqual(TEXT("Target ASC has 2 active effects before ApplyToASC"), FTarget.ASC->GetActiveGameplayEffects().GetAllActiveEffectHandles().Num(), 2);

	// 5. 执行 ApplyToASC：旧 SaveEffect 被精准清理，UnrelatedGE 保留，同时新持久 GE 真实恢复到 Target ASC
	const bool bApplyOk1 = UCGAS_SaveGame::ApplyToASC(FTarget.ASC, Snap);
	TestTrue(TEXT("ApplyToASC succeeded"), bApplyOk1);
	TestNull(TEXT("Old persistent GE was removed by EffectTagQuery"), FTarget.ASC->GetActiveGameplayEffect(OldPersistentHandle));
	TestNotNull(TEXT("Unrelated GE without SaveEffect tag was preserved"), FTarget.ASC->GetActiveGameplayEffect(UnrelatedHandle));

	auto CountAndInspectRestoredSaveEffects = [&](int32& OutCount, float& OutLevel, int32& OutStacks, UClass*& OutClass)
	{
		OutCount = 0;
		OutLevel = 0.0f;
		OutStacks = 0;
		OutClass = nullptr;
		for (const FActiveGameplayEffectHandle& Handle : FTarget.ASC->GetActiveGameplayEffects().GetAllActiveEffectHandles())
		{
			const FActiveGameplayEffect* ActiveGE = FTarget.ASC->GetActiveGameplayEffect(Handle);
			if (!ActiveGE || ActiveGE->IsPendingRemove || !ActiveGE->Spec.Def) continue;
			const bool bIsSaveEffect = ActiveGE->Spec.Def->GetAssetTags().HasTag(CGAS_Tags::Persistence::SaveEffect) ||
				ActiveGE->Spec.GetDynamicAssetTags().HasTag(CGAS_Tags::Persistence::SaveEffect);
			if (bIsSaveEffect)
			{
				OutCount++;
				OutLevel = ActiveGE->Spec.GetLevel();
				OutStacks = ActiveGE->Spec.GetStackCount();
				OutClass = ActiveGE->Spec.Def->GetClass();
			}
		}
	};

	int32 RestoredCount = 0;
	float RestoredLevel = 0.0f;
	int32 RestoredStacks = 0;
	UClass* RestoredClass = nullptr;
	CountAndInspectRestoredSaveEffects(RestoredCount, RestoredLevel, RestoredStacks, RestoredClass);
	TestEqual(TEXT("Exactly 1 persistent SaveEffect restored onto Target ASC"), RestoredCount, 1);
	TestEqual(TEXT("Restored GE class matches UCGAS_TestPersistentGameplayEffect"), RestoredClass, UCGAS_TestPersistentGameplayEffect::StaticClass());
	TestEqual(TEXT("Restored GE level matches 3.0"), RestoredLevel, 3.0f);
	TestEqual(TEXT("Restored GE stack count matches 2"), RestoredStacks, 2);

	// 6. 再次以相同快照还原，验证连续还原幂等性（不会堆叠重复实例）
	const bool bApplyOk2 = UCGAS_SaveGame::ApplyToASC(FTarget.ASC, Snap);
	TestTrue(TEXT("Second ApplyToASC succeeded"), bApplyOk2);
	TestNotNull(TEXT("Unrelated GE still preserved after second apply"), FTarget.ASC->GetActiveGameplayEffect(UnrelatedHandle));
	CountAndInspectRestoredSaveEffects(RestoredCount, RestoredLevel, RestoredStacks, RestoredClass);
	TestEqual(TEXT("Still exactly 1 persistent SaveEffect after second apply"), RestoredCount, 1);
	TestEqual(TEXT("Restored GE level remains 3.0"), RestoredLevel, 3.0f);
	TestEqual(TEXT("Restored GE stack count remains 2"), RestoredStacks, 2);

	// 7. 注入 Instant 类型 GE 路径 -> ApplyPersistentEffectsToASC 必须拒绝恢复
	FCGAS_PersistentEffectEntry InstantEntry;
	InstantEntry.EffectClassPath = UCGAS_GameplayEffect_Damage::StaticClass()->GetPathName();
	InstantEntry.EffectLevel = 1.0f;
	InstantEntry.StackCount = 1;
	UCGAS_SaveGame::ApplyPersistentEffectsToASC(FTarget.ASC, { InstantEntry }, true);
	CountAndInspectRestoredSaveEffects(RestoredCount, RestoredLevel, RestoredStacks, RestoredClass);
	TestEqual(TEXT("Instant GE entry strictly rejected by ApplyPersistentEffectsToASC"), RestoredCount, 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 9: [CGAS-P1-23/P1-24 回归测试] 全属性集往返、局部快照不覆写上限、损坏数值防御、版本号校验与复活清零
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SaveGameExtendedAttributesAndCorruptionDefenseTest,
	"CoreGAS.SaveGame.ExtendedAttributesAndCorruptionDefense",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SaveGameExtendedAttributesAndCorruptionDefenseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	auto BuildFullModularActor = [&]() -> FCGAS_TestModularActorWithASC
	{
		FCGAS_TestModularActorWithASC Ctx = FCGAS_TestScaffold::CreateActorWithModularSets(World, true, true, true);
		if (Ctx.IsValid())
		{
			UCGAS_DailyEnergyAttributeSet* DESet = NewObject<UCGAS_DailyEnergyAttributeSet>(Ctx.OwnerActor);
			UCGAS_SurvivalAttributeSet* SurvSet = NewObject<UCGAS_SurvivalAttributeSet>(Ctx.OwnerActor);
			if (DESet) Ctx.ASC->AddAttributeSetSubobject(DESet);
			if (SurvSet) Ctx.ASC->AddAttributeSetSubobject(SurvSet);
		}
		return Ctx;
	};

	FCGAS_TestModularActorWithASC SourceCtx = BuildFullModularActor();
	FCGAS_TestModularActorWithASC TargetCtx = BuildFullModularActor();
	if (!TestTrue(TEXT("Source modular actor valid"), SourceCtx.IsValid()) ||
		!TestTrue(TEXT("Target modular actor valid"), TargetCtx.IsValid()))
	{
		return false;
	}

	const UCGAS_DailyEnergyAttributeSet* SourceDE = SourceCtx.ASC->GetSet<UCGAS_DailyEnergyAttributeSet>();
	const UCGAS_SurvivalAttributeSet* SourceSurv = SourceCtx.ASC->GetSet<UCGAS_SurvivalAttributeSet>();
	const UCGAS_DailyEnergyAttributeSet* TargetDE = TargetCtx.ASC->GetSet<UCGAS_DailyEnergyAttributeSet>();
	const UCGAS_SurvivalAttributeSet* TargetSurv = TargetCtx.ASC->GetSet<UCGAS_SurvivalAttributeSet>();
	if (!TestNotNull(TEXT("SourceDE"), SourceDE) || !TestNotNull(TEXT("SourceSurv"), SourceSurv) ||
		!TestNotNull(TEXT("TargetDE"), TargetDE) || !TestNotNull(TEXT("TargetSurv"), TargetSurv))
	{
		return false;
	}

	// 1. 完整扩展属性集往返 (Vital / Resource / Movement / Combat / DailyEnergy / Survival)
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.VitalSet->GetMaxHealthAttribute(), 160.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.VitalSet->GetHealthAttribute(), 85.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.VitalSet->GetMaxShieldAttribute(), 70.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.VitalSet->GetShieldAttribute(), 35.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.ResourceSet->GetMaxStaminaAttribute(), 130.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.ResourceSet->GetStaminaAttribute(), 55.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.ResourceSet->GetStaminaRegenRateAttribute(), 18.5f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.MovementSet->GetMoveSpeedAttribute(), 520.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.CombatSet->GetArmorAttribute(), 45.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.CombatSet->GetAttackPowerAttribute(), 75.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.CombatSet->GetCriticalRateAttribute(), 0.35f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceCtx.CombatSet->GetCriticalDamageMultiplierAttribute(), 2.25f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceDE->GetMaxDailyEnergyAttribute(), 150.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceDE->GetDailyEnergyAttribute(), 65.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceSurv->GetTemperatureAttribute(), 28.5f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceSurv->GetHumidityAttribute(), 42.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceSurv->GetHungerAttribute(), 33.0f);
	SourceCtx.ASC->SetNumericAttributeBase(SourceSurv->GetEffectiveMaxStaminaAttribute(), 115.0f);

	FCGAS_AttributeSnapshot FullSnap;
	TestTrue(TEXT("CaptureFromASC captures all 6 sets"), UCGAS_SaveGame::CaptureFromASC(SourceCtx.ASC, FullSnap));
	TestTrue(TEXT("ApplyToASC restores all 6 sets"), UCGAS_SaveGame::ApplyToASC(TargetCtx.ASC, FullSnap));

	TestEqual(TEXT("Restored MaxHealth"), TargetCtx.VitalSet->GetMaxHealth(), 160.0f);
	TestEqual(TEXT("Restored Health"), TargetCtx.VitalSet->GetHealth(), 85.0f);
	TestEqual(TEXT("Restored MaxShield"), TargetCtx.VitalSet->GetMaxShield(), 70.0f);
	TestEqual(TEXT("Restored Shield"), TargetCtx.VitalSet->GetShield(), 35.0f);
	TestEqual(TEXT("Restored MaxStamina"), TargetCtx.ResourceSet->GetMaxStamina(), 130.0f);
	TestEqual(TEXT("Restored Stamina"), TargetCtx.ResourceSet->GetStamina(), 55.0f);
	TestEqual(TEXT("Restored StaminaRegenRate"), TargetCtx.ResourceSet->GetStaminaRegenRate(), 18.5f);
	TestEqual(TEXT("Restored MoveSpeed"), TargetCtx.MovementSet->GetMoveSpeed(), 520.0f);
	TestEqual(TEXT("Restored Armor"), TargetCtx.CombatSet->GetArmor(), 45.0f);
	TestEqual(TEXT("Restored AttackPower"), TargetCtx.CombatSet->GetAttackPower(), 75.0f);
	TestNearlyEqual(TEXT("Restored CriticalRate"), TargetCtx.CombatSet->GetCriticalRate(), 0.35f, 0.001f);
	TestEqual(TEXT("Restored CriticalDamageMultiplier"), TargetCtx.CombatSet->GetCriticalDamageMultiplier(), 2.25f);
	TestEqual(TEXT("Restored MaxDailyEnergy"), TargetDE->GetMaxDailyEnergy(), 150.0f);
	TestEqual(TEXT("Restored DailyEnergy"), TargetDE->GetDailyEnergy(), 65.0f);
	TestEqual(TEXT("Restored Temperature"), TargetSurv->GetTemperature(), 28.5f);
	TestEqual(TEXT("Restored Humidity"), TargetSurv->GetHumidity(), 42.0f);
	TestEqual(TEXT("Restored Hunger"), TargetSurv->GetHunger(), 33.0f);
	TestEqual(TEXT("Restored EffectiveMaxStamina"), TargetSurv->GetEffectiveMaxStamina(), 115.0f);

	// 2. 局部快照未包含 MaxHealth / MaxStamina 时，严禁抹掉角色已有上限
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.VitalSet->GetMaxHealthAttribute(), 240.0f);
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.VitalSet->GetHealthAttribute(), 120.0f);
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.ResourceSet->GetMaxStaminaAttribute(), 180.0f);
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.ResourceSet->GetStaminaAttribute(), 90.0f);

	FCGAS_AttributeSnapshot PartialSnap;
	PartialSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 150.0f);
	PartialSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Resource::Stamina, 110.0f);
	TestTrue(TEXT("ApplyToASC succeeds for partial snapshot"), UCGAS_SaveGame::ApplyToASC(TargetCtx.ASC, PartialSnap));
	TestEqual(TEXT("Omitted MaxHealth preserved at 240"), TargetCtx.VitalSet->GetMaxHealth(), 240.0f);
	TestEqual(TEXT("Partial Health updated to 150"), TargetCtx.VitalSet->GetHealth(), 150.0f);
	TestEqual(TEXT("Omitted MaxStamina preserved at 180"), TargetCtx.ResourceSet->GetMaxStamina(), 180.0f);
	TestEqual(TEXT("Partial Stamina updated to 110"), TargetCtx.ResourceSet->GetStamina(), 110.0f);

	// 3. 损坏存档数值防御 (NaN / +Inf / -Inf / 负数上限 / 越界比例)
	const float NaNVal = std::numeric_limits<float>::quiet_NaN();
	const float PosInf = std::numeric_limits<float>::infinity();
	const float NegInf = -std::numeric_limits<float>::infinity();

	FCGAS_AttributeSnapshot CorruptedSnap;
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, -20.0f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, NaNVal);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxShield, -50.0f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Movement::MoveSpeed, -300.0f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Combat::AttackPower, PosInf);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Combat::CriticalRate, 9.0f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Combat::CriticalDamageMultiplier, 0.1f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::DailyEnergy::DailyEnergy, NegInf);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Survival::Humidity, 999.0f);
	CorruptedSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Survival::Hunger, -40.0f);

	TestTrue(TEXT("ApplyToASC handles corrupted snapshot safely"), UCGAS_SaveGame::ApplyToASC(TargetCtx.ASC, CorruptedSnap));
	TestTrue(TEXT("MaxHealth clamped >= 1 and finite"), FMath::IsFinite(TargetCtx.VitalSet->GetMaxHealth()) && TargetCtx.VitalSet->GetMaxHealth() >= 1.0f);
	TestTrue(TEXT("Health remains finite after NaN input"), FMath::IsFinite(TargetCtx.VitalSet->GetHealth()));
	TestTrue(TEXT("MaxShield clamped >= 0 and finite"), FMath::IsFinite(TargetCtx.VitalSet->GetMaxShield()) && TargetCtx.VitalSet->GetMaxShield() >= 0.0f);
	TestEqual(TEXT("MoveSpeed clamped to 0"), TargetCtx.MovementSet->GetMoveSpeed(), 0.0f);
	TestTrue(TEXT("AttackPower ignores +Inf and remains finite"), FMath::IsFinite(TargetCtx.CombatSet->GetAttackPower()) && FMath::IsNearlyEqual(TargetCtx.CombatSet->GetAttackPower(), 75.0f));
	TestEqual(TEXT("CriticalRate clamped to 1.0"), TargetCtx.CombatSet->GetCriticalRate(), 1.0f);
	TestEqual(TEXT("CriticalDamageMultiplier clamped to 1.0"), TargetCtx.CombatSet->GetCriticalDamageMultiplier(), 1.0f);
	TestTrue(TEXT("DailyEnergy ignores -Inf and remains finite"), FMath::IsFinite(TargetDE->GetDailyEnergy()) && FMath::IsNearlyEqual(TargetDE->GetDailyEnergy(), 65.0f));
	TestEqual(TEXT("Humidity clamped to 100"), TargetSurv->GetHumidity(), 100.0f);
	TestEqual(TEXT("Hunger clamped to 0"), TargetSurv->GetHunger(), 0.0f);

	// 4. SaveVersion 版本号校验
	UCGAS_SaveGame* VersionSave = NewObject<UCGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("VersionSave created"), VersionSave)) return false;
	TestEqual(TEXT("Default SaveVersion equals LatestSaveVersion"), VersionSave->SaveVersion, UCGAS_SaveGame::LatestSaveVersion);
	TestTrue(TEXT("Default SaveVersion is valid"), VersionSave->IsSaveVersionValid());

	VersionSave->SaveVersion = 0;
	TestFalse(TEXT("SaveVersion 0 is invalid"), VersionSave->IsSaveVersionValid());
	VersionSave->SaveVersion = -1;
	TestFalse(TEXT("Negative SaveVersion is invalid"), VersionSave->IsSaveVersionValid());
	VersionSave->SaveVersion = UCGAS_SaveGame::LatestSaveVersion + 1;
	TestFalse(TEXT("Future SaveVersion > LatestSaveVersion is invalid"), VersionSave->IsSaveVersionValid());

	// 5. 读档恢复 Health > 0 时自动清除 State.Dead 并复位 OutOfHealth 状态
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.VitalSet->GetMaxHealthAttribute(), 100.0f);
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.VitalSet->GetHealthAttribute(), 50.0f);
	TargetCtx.ASC->SetNumericAttributeBase(TargetCtx.VitalSet->GetShieldAttribute(), 0.0f);

	FGameplayEffectContextHandle LethalCtx = SourceCtx.ASC->MakeEffectContext();
	LethalCtx.AddInstigator(SourceCtx.OwnerActor, SourceCtx.OwnerActor);
	FGameplayEffectSpecHandle LethalSpec = UCGAS_GameplayEffect_Damage::MakeDamageSpec(SourceCtx.ASC, 500.0f, LethalCtx);
	if (!TestTrue(TEXT("LethalSpec valid"), LethalSpec.IsValid())) return false;
	TargetCtx.ASC->ApplyGameplayEffectSpecToSelf(*LethalSpec.Data.Get());
	TestEqual(TEXT("Target killed to 0 Health"), TargetCtx.VitalSet->GetHealth(), 0.0f);
	TestTrue(TEXT("Target has State.Dead tag"), TargetCtx.ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));
	TestTrue(TEXT("Target VitalSet marked OutOfHealth"), TargetCtx.VitalSet->HasBroadcastedOutOfHealth());

	FCGAS_AttributeSnapshot ReviveSnap;
	ReviveSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::MaxHealth, 100.0f);
	ReviveSnap.BaseAttributeValues.Add(CGAS_Tags::Attribute::Vital::Health, 50.0f);
	TestTrue(TEXT("ApplyToASC revives dead actor"), UCGAS_SaveGame::ApplyToASC(TargetCtx.ASC, ReviveSnap));
	TestEqual(TEXT("Revived Health is 50"), TargetCtx.VitalSet->GetHealth(), 50.0f);
	TestFalse(TEXT("State.Dead cleared when restoring Health > 0"), TargetCtx.ASC->HasMatchingGameplayTag(CGAS_Tags::State::Dead));
	TestFalse(TEXT("VitalSet OutOfHealth flag reset on restore"), TargetCtx.VitalSet->HasBroadcastedOutOfHealth());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
