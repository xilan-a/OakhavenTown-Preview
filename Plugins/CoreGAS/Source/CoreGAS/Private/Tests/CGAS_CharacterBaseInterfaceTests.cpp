// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Actors/CGAS_NPCCharacter.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_TagRegistry.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_NPCCharacterTagDispatchTest,
	"CoreGAS.NPCCharacter.GameplayTagInterfaceDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_NPCCharacterTagDispatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACGAS_NPCCharacter* NPC = World->SpawnActor<ACGAS_NPCCharacter>(SpawnParams);
	if (!TestNotNull(TEXT("NPC"), NPC)) return false;

	UAbilitySystemComponent* ASC = NPC->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;

	const FGameplayTag DeadTag = CGAS_Tags::State::Dead.GetTag();
	const FGameplayTag InvincTag = CGAS_Tags::State::Invincible.GetTag();
	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();

	ASC->AddLooseGameplayTag(DeadTag);

	// No SGAS component yet — dispatch must go through ASC.
	TestTrue(TEXT("State.Dead via ASC"), NPC->HasMatchingGameplayTag(DeadTag));
	TestFalse(TEXT("Sim.Trait.Brave via ASC"), NPC->HasMatchingGameplayTag(BraveTag));
	TestFalse(TEXT("State.Invincible via ASC"), NPC->HasMatchingGameplayTag(InvincTag));

	// Now attach an SGAS component dynamically (mimics a Boss/special NPC opting into traits).
	USGAS_NPCComponent* SGAS = FCGAS_TestScaffold::AddSimNPCComponent(NPC);
	if (!TestNotNull(TEXT("SGAS"), SGAS)) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry();
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root);
	TagReg->RebuildFromScannedRoots();
	TestTrue(TEXT("BraveTag registered in TagRegistry"), TagReg->GetBitIndex(BraveTag) != INDEX_NONE);

	SGAS->TagRegistry = TagReg;
	SGAS->AddTag(BraveTag);

	// Sim.* tag goes through SGAS bitmap; non-Sim tags still hit ASC.
	TestTrue(TEXT("Sim.Trait.Brave via SGAS"), NPC->HasMatchingGameplayTag(BraveTag));
	TestFalse(TEXT("Sim.Trait.Friendly absent"), NPC->HasMatchingGameplayTag(FriendlyTag));
	TestTrue(TEXT("State.Dead still via ASC"), NPC->HasMatchingGameplayTag(DeadTag));

	// Container variants.
	FGameplayTagContainer Mixed;
	Mixed.AddTag(BraveTag);
	Mixed.AddTag(DeadTag);
	TestTrue(TEXT("HasAll(Brave + Dead)"), NPC->HasAllMatchingGameplayTags(Mixed));

	Mixed.AddTag(FriendlyTag);
	TestFalse(TEXT("HasAll fails when Friendly missing"), NPC->HasAllMatchingGameplayTags(Mixed));
	TestTrue(TEXT("HasAny still hits Brave/Dead"), NPC->HasAnyMatchingGameplayTags(Mixed));

	// GetOwnedGameplayTags merges both sources.
	FGameplayTagContainer Owned;
	NPC->GetOwnedGameplayTags(Owned);
	TestTrue(TEXT("Owned contains Brave"), Owned.HasTagExact(BraveTag));
	TestTrue(TEXT("Owned contains Dead"), Owned.HasTagExact(DeadTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: Verify fallback to ASC when tag is in TagRegistry but not in bitmap (Edge Case 4)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_NPCCharacterTagFallbackToASCTest,
	"CoreGAS.NPCCharacter.GameplayTagFallbackToASC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_NPCCharacterTagFallbackToASCTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope(EWorldType::Game);
	UWorld* World = WorldScope.GetWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACGAS_NPCCharacter* NPC = World->SpawnActor<ACGAS_NPCCharacter>(SpawnParams);
	if (!TestNotNull(TEXT("NPC"), NPC)) return false;

	UAbilitySystemComponent* ASC = NPC->GetAbilitySystemComponent();
	if (!TestNotNull(TEXT("ASC"), ASC)) return false;

	USGAS_NPCComponent* SGAS = FCGAS_TestScaffold::AddSimNPCComponent(NPC);
	if (!TestNotNull(TEXT("SGAS"), SGAS)) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry();
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root);
	TagReg->RebuildFromScannedRoots();

	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	TestTrue(TEXT("FriendlyTag registered in TagRegistry"), TagReg->GetBitIndex(FriendlyTag) != INDEX_NONE);
	SGAS->TagRegistry = TagReg;

	// 1. Tag 在 TagRegistry 中，但未置于 SGAS 位图中，ASC 上也没有
	TestFalse(TEXT("FriendlyTag initially absent from both"), NPC->HasMatchingGameplayTag(FriendlyTag));

	// 2. 将 FriendlyTag 添加到 ASC（例如晋升或 GE 赋予）
	ASC->AddLooseGameplayTag(FriendlyTag);

	// 3. 验证回退到 ASC：即使 SGASComponent 位图未置位，依然能够返回 true [终审边缘细节4]
	TestTrue(TEXT("FriendlyTag matches via fallback to ASC"), NPC->HasMatchingGameplayTag(FriendlyTag));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
