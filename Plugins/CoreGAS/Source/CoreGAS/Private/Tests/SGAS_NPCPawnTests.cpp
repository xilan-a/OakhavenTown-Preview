// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/SGAS_NPCPawn.h"
#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_TagRegistry.h"
#include "AbilitySystemComponent.h"
#include "Solvers/CGAS_StateTreePromotionLibrary.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "GameplayTagAssetInterface.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCPawnInterfaceTest,
	"CoreGAS.SimGAS.NPCPawn.GameplayTagInterface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCPawnInterfaceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;

	ASGAS_NPCPawn* Pawn = WorldScope.GetWorld()->SpawnActor<ASGAS_NPCPawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;
	Pawn->SetRole(ROLE_Authority);

	USGAS_NPCComponent* SGAS = Pawn->GetSGASComponent();
	if (!TestNotNull(TEXT("SGAS component"), SGAS)) return false;

	// Build a transient TagRegistry restricted to Sim.Trait scope via RebuildFromScannedRoots.
	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagRegistry"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	SGAS->TagRegistry = TagReg;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestTrue(TEXT("FriendlyTag valid"), FriendlyTag.IsValid())) return false;
	if (!TestTrue(TEXT("ShyTag valid"), ShyTag.IsValid())) return false;

	SGAS->AddTag(BraveTag);
	SGAS->AddTag(FriendlyTag);

	// Single-tag interface.
	TestTrue(TEXT("HasMatchingGameplayTag(Brave)"), Pawn->HasMatchingGameplayTag(BraveTag));
	TestTrue(TEXT("HasMatchingGameplayTag(Friendly)"), Pawn->HasMatchingGameplayTag(FriendlyTag));
	TestFalse(TEXT("HasMatchingGameplayTag(Shy)"), Pawn->HasMatchingGameplayTag(ShyTag));

	// Container-of-tags interface.
	FGameplayTagContainer Both;
	Both.AddTag(BraveTag);
	Both.AddTag(FriendlyTag);
	TestTrue(TEXT("HasAllMatching(Brave+Friendly)"), Pawn->HasAllMatchingGameplayTags(Both));
	Both.AddTag(ShyTag);
	TestFalse(TEXT("HasAllMatching with Shy mixed in"), Pawn->HasAllMatchingGameplayTags(Both));
	TestTrue(TEXT("HasAnyMatching with Shy mixed in"), Pawn->HasAnyMatchingGameplayTags(Both));

	// GetOwnedGameplayTags reflects bitmap.
	FGameplayTagContainer Owned;
	Pawn->GetOwnedGameplayTags(Owned);
	TestEqual(TEXT("Owned count"), Owned.Num(), 2);
	TestTrue(TEXT("Owned has Brave"), Owned.HasTagExact(BraveTag));
	TestTrue(TEXT("Owned has Friendly"), Owned.HasTagExact(FriendlyTag));

	// Cast through interface — same dispatch path BehaviorTree decorators take.
	IGameplayTagAssetInterface* Iface = Cast<IGameplayTagAssetInterface>(Pawn);
	if (!TestNotNull(TEXT("IGameplayTagAssetInterface cast"), Iface)) return false;
	TestTrue(TEXT("Iface HasMatching(Brave)"), Iface->HasMatchingGameplayTag(BraveTag));

	// Tag outside the SGAS registry — Pawn returns false (no ASC on this lightweight base).
	const FGameplayTag UnrelatedTag = CGAS_Tags::State::Dead.GetTag();
	if (!TestTrue(TEXT("Native State.Dead tag must be valid"), UnrelatedTag.IsValid())) return false;
	TestFalse(TEXT("Tag outside SGAS registry returns false"), Pawn->HasMatchingGameplayTag(UnrelatedTag));

	return true;
}

/**
 * 验证 ASGAS_NPCPawn 动态挂载 ASC 后的标签查询与 UCGAS_StateTreePromotionLibrary 的正交判定 [二轮审计-问题4 & 问题5]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCPawnPromotedTagAndLibraryTest,
	"CoreGAS.SimGAS.NPCPawn.PromotedTagAndLibrary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCPawnPromotedTagAndLibraryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World"), WorldScope.IsValid())) return false;

	ASGAS_NPCPawn* Pawn = WorldScope.GetWorld()->SpawnActor<ASGAS_NPCPawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;
	Pawn->SetRole(ROLE_Authority);

	USGAS_NPCComponent* SGAS = Pawn->GetSGASComponent();
	if (!TestNotNull(TEXT("SGAS component"), SGAS)) return false;

	// 1. 验证未晋升状态下 StateTreePromotionLibrary 的判定
	TestFalse(TEXT("Pure Sim Pawn is NOT FullGAS"), UCGAS_StateTreePromotionLibrary::IsFullGAS(Pawn));
	TestTrue(TEXT("Pure Sim Pawn is SimGAS"), UCGAS_StateTreePromotionLibrary::IsSimGAS(Pawn));

	// 即使 bAutoSimulate = false（例如静态商贩），也不应误判为 FullGAS
	SGAS->bAutoSimulate = false;
	TestFalse(TEXT("Static Sim Pawn is NOT FullGAS"), UCGAS_StateTreePromotionLibrary::IsFullGAS(Pawn));
	TestTrue(TEXT("Static Sim Pawn is SimGAS"), UCGAS_StateTreePromotionLibrary::IsSimGAS(Pawn));
	SGAS->bAutoSimulate = true;

	// 2. 动态挂载 ASC
	UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>(Pawn);
	if (!TestNotNull(TEXT("Dynamic ASC"), ASC)) return false;
	Pawn->AddOwnedComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Pawn, Pawn);

	// 挂载了 ASC 但尚未晋升 (bIsPromotedToFullGAS == false)
	TestFalse(TEXT("Pawn with unpromoted ASC is NOT FullGAS"), UCGAS_StateTreePromotionLibrary::IsFullGAS(Pawn));
	TestTrue(TEXT("Pawn with unpromoted ASC is SimGAS"), UCGAS_StateTreePromotionLibrary::IsSimGAS(Pawn));

	// 3. 标记晋升 (bIsPromotedToFullGAS == true)
	SGAS->SetPromotedToFullGAS(true);
	TestTrue(TEXT("Promoted Pawn is FullGAS"), UCGAS_StateTreePromotionLibrary::IsFullGAS(Pawn));
	TestFalse(TEXT("Promoted Pawn is NOT SimGAS"), UCGAS_StateTreePromotionLibrary::IsSimGAS(Pawn));

	// 4. 验证 IGameplayTagAssetInterface 对动态 ASC 标签的透传与合并
	const FGameplayTag NativeDeadTag = CGAS_Tags::State::Dead.GetTag();
	if (!TestTrue(TEXT("Native State.Dead tag must be valid"), NativeDeadTag.IsValid())) return false;

	ASC->AddLooseGameplayTag(NativeDeadTag);

	// HasMatchingGameplayTag 查询到动态 ASC 上的标签
	TestTrue(TEXT("Pawn HasMatchingGameplayTag finds ASC tag"), Pawn->HasMatchingGameplayTag(NativeDeadTag));

	// GetOwnedGameplayTags 合并了 ASC 上的标签
	FGameplayTagContainer OwnedTags;
	Pawn->GetOwnedGameplayTags(OwnedTags);
	TestTrue(TEXT("Owned tags container contains ASC tag"), OwnedTags.HasTagExact(NativeDeadTag));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
