// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Types/EI_InteractableData.h"
#include "Ports/EI_InteractableInterface.h"
#include "Data/EI_InteractionKey.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Misc/ScopeExit.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"
#include <limits>

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Test_RegressionGear, "Interaction.Action.TestRegressionGear");

// =============================================================================
// Test 1: Issue 1 - Notify QTE ActiveLoop Commit Protection
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue1_NotifyQTECommitProtectionTest,
	"ExampleInteraction.Regression.Issue1_NotifyQTECommitProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue1_NotifyQTECommitProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.DelayBetweenInteraction = 0.2f;
	Interactable->SetInteractableData(Data);

	// Simulate Notify-driven QTE active in ActiveLoop
	FEI_InteractionTestHelper::bIsNotifyDrivenQTE(Interactable) = true;
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	Interactable->ReserveInteractable(Interactor);

	// CommitInteraction must keep Notify QTE active without overwriting phase or setting cooldown
	const bool bCommitted = Interactable->CommitInteraction(Interactor);
	TestTrue(TEXT("CommitInteraction returns true for Notify QTE in ActiveLoop"), bCommitted);
	TestEqual(TEXT("Phase remains ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	TestTrue(TEXT("Interactable remains reserved"), Interactable->IsReserved());
	TestEqual(TEXT("Occupant remains Interactor"), Interactable->GetOccupyingInteractor(), Interactor);
	TestFalse(TEXT("CooldownTimerHandle was not set"), FEI_InteractionTestHelper::CooldownTimerHandle(Interactable).IsValid());

	// Control: normal Press transitions to Cooldown
	FEI_InteractionTestHelper::bIsNotifyDrivenQTE(Interactable) = false;
	Interactable->SetCurrentPhase(EEI_InteractionPhase::Idle);
	const bool bNormalCommitted = Interactable->CommitInteraction(Interactor);
	TestTrue(TEXT("CommitInteraction returns true for normal Press"), bNormalCommitted);
	TestEqual(TEXT("Phase transitions to Cooldown"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::Cooldown);

	return true;
}

// =============================================================================
// Test 2: Issue 2 - Presenter Widget Space Dynamic Switch & Reregister
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue2_PresenterWorldSpaceReregisterTest,
	"ExampleInteraction.Regression.Issue2_PresenterWorldSpaceReregister",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue2_PresenterWorldSpaceReregisterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	UWidgetComponent* Presenter = NewObject<UWidgetComponent>(Pawn);
	Presenter->SetWidgetSpace(EWidgetSpace::Screen);
	Presenter->RegisterComponent();
	FEI_InteractionTestHelper::InteractionPromptPresenter(Interactor) = Presenter;

	TestEqual(TEXT("Initial space is Screen"), Presenter->GetWidgetSpace(), EWidgetSpace::Screen);

	AActor* WorldTarget = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("WorldTarget"), WorldTarget)) return false;

	UEI_InteractableComponent* WorldInteractable = NewObject<UEI_InteractableComponent>(WorldTarget);
	WorldTarget->AddInstanceComponent(WorldInteractable);
	WorldInteractable->SetWidgetSpace(EWidgetSpace::World);
	WorldInteractable->RegisterComponent();

	Interactor->ConfigureInteractionPromptPresenter(WorldInteractable);

	TestEqual(TEXT("Presenter space switched to World"), Presenter->GetWidgetSpace(), EWidgetSpace::World);
	TestEqual(TEXT("Presenter blend mode is Transparent"), Presenter->GetBlendMode(), EWidgetBlendMode::Transparent);
	TestTrue(TEXT("Presenter is registered after World switch"), Presenter->IsRegistered());

	WorldInteractable->SetWidgetSpace(EWidgetSpace::Screen);
	Interactor->ConfigureInteractionPromptPresenter(WorldInteractable);

	TestEqual(TEXT("Presenter space switched back to Screen"), Presenter->GetWidgetSpace(), EWidgetSpace::Screen);
	TestTrue(TEXT("Presenter is registered after Screen switch"), Presenter->IsRegistered());

	return true;
}

// =============================================================================
// Test 3: Issue 3 - Prompt Layout Prepass & Tick Deferral
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue3_PromptLayoutPrepassAndTickDeferralTest,
	"ExampleInteraction.Regression.Issue3_PromptLayoutPrepassAndTickDeferral",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue3_PromptLayoutPrepassAndTickDeferralTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractionTestHelper::bDetectionActive(Interactor) = true;
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Interactable) = Interactor;
	Interactable->SetWidgetClass(UEI_TestPromptWidget::StaticClass());
	Interactable->InteractableData.OverrideWidgetClass = UEI_TestPromptWidget::StaticClass();
	Interactable->OnReplicated_InteractableData();

	FEI_InteractionTestHelper::PendingInteractionPromptTarget(Interactor) = Interactable;
	Interactor->HandleInteractionPromptShowDelayElapsed();

	TestTrue(TEXT("bPendingPresentPromptNextTick set on delay elapsed"),
		FEI_InteractionTestHelper::bPendingPresentPromptNextTick(Interactor));

	Interactor->CancelPendingInteractionPrompt();
	TestFalse(TEXT("CancelPendingInteractionPrompt clears pending tick flag"),
		FEI_InteractionTestHelper::bPendingPresentPromptNextTick(Interactor));

	FEI_InteractionTestHelper::PendingInteractionPromptTarget(Interactor) = Interactable;
	Interactor->HandleInteractionPromptShowDelayElapsed();
	TestTrue(TEXT("Flag set again"), FEI_InteractionTestHelper::bPendingPresentPromptNextTick(Interactor));

	Interactor->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestFalse(TEXT("Flag consumed on TickComponent"),
		FEI_InteractionTestHelper::bPendingPresentPromptNextTick(Interactor));

	return true;
}

// =============================================================================
// Test 4: Issue 4 - Hold Cancel Progress Zero Sync & Authority Guard (CORE-P0-10)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue4_HoldCancelProgressZeroSyncTest,
	"ExampleInteraction.Regression.Issue4_HoldCancelProgressZeroSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue4_HoldCancelProgressZeroSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* PawnA = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnA"), PawnA)) return false;
	UEI_InteractorComponent* InteractorA = NewObject<UEI_InteractorComponent>(PawnA);
	PawnA->AddInstanceComponent(InteractorA);
	InteractorA->RegisterComponent();

	APawn* PawnB = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnB"), PawnB)) return false;
	UEI_InteractorComponent* InteractorB = NewObject<UEI_InteractorComponent>(PawnB);
	PawnB->AddInstanceComponent(InteractorB);
	InteractorB->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 4.0f;
	Interactable->SetInteractableData(Data);

	// SimulatedProxy client: local driver reset clears local progress without mutating replicated server byte
	TargetActor->SetRole(ROLE_SimulatedProxy);
	Interactable->ReserveInteractable(InteractorA);
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Interactable) = InteractorA;
	Interactable->SetCurrentInteractionTime(2.0f, InteractorA);
	Interactable->ReplicatedInteractionPercentage = 128; // 50%

	Interactable->SetCurrentInteractionTime(0.0f, InteractorA);
	TestEqual(TEXT("Client must not overwrite server-replicated percentage without HasAuthority"),
		Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(128));
	TestEqual(TEXT("Local driver CurrentInteractionTime resets to 0.0f"),
		Interactable->GetInteractionTime(), 0.0f);
	TestEqual(TEXT("Local driver GetNormalizedProgress returns 0.0f"),
		Interactable->GetNormalizedProgress(), 0.0f);

	// Bystander on SimulatedProxy reads replicated percentage while occupant A holds
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Interactable) = InteractorB;
	TestTrue(TEXT("Target is occupied by other relative to InteractorB"),
		Interactable->IsOccupiedByOther(InteractorB));
	TestTrue(TEXT("Bystander reads replicated percentage (approx 0.5f)"),
		FMath::IsNearlyEqual(Interactable->GetNormalizedProgress(), 128.f / 255.f, 0.02f));

	// Server Authority clears ReplicatedInteractionPercentage to 0 on cancel
	TargetActor->SetRole(ROLE_Authority);
	Interactable->SetCurrentInteractionTime(2.0f, InteractorA);
	TestTrue(TEXT("Authority sets ReplicatedInteractionPercentage > 0"), Interactable->ReplicatedInteractionPercentage > 0);
	Interactable->SetCurrentInteractionTime(0.0f, InteractorA);
	TestEqual(TEXT("Authority zeroes ReplicatedInteractionPercentage on cancel"),
		Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));

	return true;
}

// =============================================================================
// Test 5: Issue 5 - HoldWithDecay FinalizeCommit Cleanup & Timer Reset
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue5_HoldWithDecayFinalizeCommitCleanupTest,
	"ExampleInteraction.Regression.Issue5_HoldWithDecayFinalizeCommitCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue5_HoldWithDecayFinalizeCommitCleanupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	Data.InteractionDuration = 2.5f;
	Data.DecayRate = 0.4f;
	Interactable->SetInteractableData(Data);

	Interactable->SetCurrentInteractionTime(2.475f, Interactor);
	Interactable->ReplicatedInteractionPercentage = 252;
	TestWorld->GetTimerManager().SetTimer(
		FEI_InteractionTestHelper::ServerProgressTimerHandle(Interactable),
		1.0f,
		true);
	TestTrue(TEXT("Server progress timer active"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::ServerProgressTimerHandle(Interactable)));

	Interactable->FinalizeCommitInteraction(Interactor);

	TestEqual(TEXT("CurrentInteractionTime reset to 0.0f"), Interactable->GetInteractionTime(), 0.0f);
	TestEqual(TEXT("ReplicatedInteractionPercentage reset to 0"), Interactable->ReplicatedInteractionPercentage, static_cast<uint8>(0));
	TestFalse(TEXT("ServerProgressTimerHandle cleared"),
		TestWorld->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::ServerProgressTimerHandle(Interactable)));

	return true;
}

// =============================================================================
// Test 6: Issue 6 - B2 Normalized Progress Dimension & Bystander Guard (TEST-P1-03 #12)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue6_B2NormalizedProgressDimensionAndBystanderGuardTest,
	"ExampleInteraction.Regression.Issue6_B2NormalizedProgressDimensionAndBystanderGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue6_B2NormalizedProgressDimensionAndBystanderGuardTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* HolderPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("HolderPawn"), HolderPawn)) return false;
	UEI_InteractorComponent* HolderInteractor = NewObject<UEI_InteractorComponent>(HolderPawn);
	HolderPawn->AddInstanceComponent(HolderInteractor);
	HolderInteractor->RegisterComponent();

	APawn* BystanderPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("BystanderPawn"), BystanderPawn)) return false;
	UEI_InteractorComponent* BystanderInteractor = NewObject<UEI_InteractorComponent>(BystanderPawn);
	BystanderPawn->AddInstanceComponent(BystanderInteractor);
	BystanderInteractor->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	Data.InteractionDuration = 2.5f;
	Data.TimedWindowStart = 0.40f;
	Data.AbortPhaseDuration = 0.5f;
	Interactable->SetInteractableData(Data);

	UEI_TestFailListener* FailListener = NewObject<UEI_TestFailListener>(TestWorld);
	Interactable->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnComponentFailed);
	BystanderInteractor->OnInteractionFailed.AddDynamic(FailListener, &UEI_TestFailListener::OnPlayerFailed);

	// Holder occupies target and advances to 1.0s (normalized 0.40f)
	Interactable->ReserveInteractable(HolderInteractor);
	Interactable->SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	Interactable->SetCurrentInteractionTime(1.0f, HolderInteractor);
	TestEqual(TEXT("Holder normalized progress is 0.4f"), Interactable->GetNormalizedProgress(), 0.4f);

	// Bystander SetCurrentInteractionTime returns normalized 0.4f (not raw 1.0s) and does not mutate holder time
	const float RetBystander = Interactable->SetCurrentInteractionTime(1.1f, BystanderInteractor);
	TestEqual(TEXT("SetCurrentInteractionTime for bystander returns normalized 0.4f"), RetBystander, 0.4f);
	TestTrue(TEXT("Progress is less than 1.0f"), RetBystander < 1.0f);
	TestEqual(TEXT("Holder time intact at 1.0s"), Interactable->GetInteractionTime(), 1.0f);

	// Advance holder near timeout (2.4s / 2.5s) and give bystander BOTH HoveringInteractable and ActiveHoldTarget
	// so UpdateInteraction reaches the !IsOccupiedByOther guard (2.4 + 0.2 > 2.5 would trigger TimedFail if unguarded!)
	Interactable->SetCurrentInteractionTime(2.4f, HolderInteractor);
	FEI_InteractionTestHelper::HoveringInteractable(BystanderInteractor) = Interactable;
	FEI_InteractionTestHelper::ActiveHoldTarget(BystanderInteractor) = Interactable;
	BystanderInteractor->UpdateInteraction(0.2f);

	TestEqual(TEXT("Bystander UpdateInteraction must not fire Component OnInteractionFailed"), FailListener->ComponentFailCount, 0);
	TestEqual(TEXT("Bystander UpdateInteraction must not fire Player OnInteractionFailed"), FailListener->PlayerFailCount, 0);
	TestEqual(TEXT("Interactable remains ActiveLoop (not Aborting)"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	TestEqual(TEXT("Holder time intact at 2.4s despite bystander overshoot tick"), Interactable->GetInteractionTime(), 2.4f);

	return true;
}

// =============================================================================
// Test 7: Issue 7 - Action Option Damping Tag Retention on Cancel (TEST-P1-04)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue7_SubOptionActionTagDecayRetentionTest,
	"ExampleInteraction.Regression.Issue7_SubOptionActionTagDecayRetention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue7_SubOptionActionTagDecayRetentionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	const FGameplayTag GearTag = TAG_EI_Test_RegressionGear.GetTag();
	if (!TestTrue(TEXT("Native regression GearTag is valid"), GearTag.IsValid())) return false;

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.DecayRate = 0.5f;
	FEI_InteractionOption SubOption;
	SubOption.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	SubOption.InteractionDuration = 3.0f;
	SubOption.OptionTag = GearTag;
	Data.InteractionOptions.Add(SubOption);
	Interactable->SetInteractableData(Data);

	FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor) = GearTag;
	FEI_InteractionTestHelper::ServerHoldTarget(Interactor) = Interactable;
	FEI_InteractionTestHelper::ServerHoldStartTime(Interactor) = 1.0;
	Interactable->SetCurrentInteractionTime(1.5f, Interactor);

	Interactor->Server_CancelInteractTarget_Implementation(TargetActor, Interactable, GearTag);

	TestTrue(TEXT("ActiveHoldActionOptionTag retained on LS while damping"),
		FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor).IsValid());
	TestEqual(TEXT("ActiveHoldActionOptionTag equals GearTag"),
		FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor), GearTag);

	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Interactable;
	Interactor->UpdateInteraction(0.1f);

	TestTrue(TEXT("InteractionTime decreased via decay"), Interactable->GetInteractionTime() < 1.5f);

	FEI_InteractionTestHelper::ActiveHoldActionOptionTag(Interactor) = FGameplayTag();
	Interactable->SetActiveInteractionOptionTag(GearTag);
	const float PreFallbackTime = Interactable->GetInteractionTime();

	Interactor->UpdateInteraction(0.1f);
	TestTrue(TEXT("Decay continues via fallback to Interactable active option tag"),
		Interactable->GetInteractionTime() < PreFallbackTime);

	return true;
}

// =============================================================================
// Test 8: Issue 8 - Prompt Initial Warmup Frame Zero Opacity Anti-Flicker
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue8_PromptInitialWarmupFrameZeroOpacityTest,
	"ExampleInteraction.Regression.Issue8_PromptInitialWarmupFrameZeroOpacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue8_PromptInitialWarmupFrameZeroOpacityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	APawn* Pawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Pawn"), Pawn)) return false;

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Pawn);
	Pawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	FEI_InteractionTestHelper::InteractionPromptOpacity(Interactor) = 0.f;
	FEI_InteractionTestHelper::bSkipNextInteractionPromptFadeTick(Interactor) = true;
	FEI_InteractionTestHelper::CallStartInteractionPromptFade(Interactor, 1.f, 0.2f);

	FEI_InteractionTestHelper::CallUpdateInteractionPromptFade(Interactor, 0.05f);
	TestFalse(TEXT("bSkipNextInteractionPromptFadeTick consumed on warmup tick"),
		FEI_InteractionTestHelper::bSkipNextInteractionPromptFadeTick(Interactor));
	TestEqual(TEXT("Opacity remains 0.0f on presentation warmup frame"),
		FEI_InteractionTestHelper::InteractionPromptOpacity(Interactor), 0.f);

	FEI_InteractionTestHelper::CallUpdateInteractionPromptFade(Interactor, 0.1f);
	TestTrue(TEXT("Opacity advances smoothly on subsequent frame"),
		FEI_InteractionTestHelper::InteractionPromptOpacity(Interactor) > 0.4f);

	return true;
}

// =============================================================================
// Test 9: Issue 9 - F1 Persistent Exclusive Occupancy Both Directions (Client <-> LS)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue9_F1PersistentExclusiveOccupancyBothDirectionsTest,
	"ExampleInteraction.Regression.Issue9_F1PersistentExclusiveOccupancyBothDirections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue9_F1PersistentExclusiveOccupancyBothDirectionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 10.0;

	AActor* StationF1 = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("StationF1"), StationF1)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(StationF1);
	StationF1->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 5.0f;
	Data.DelayBetweenInteraction = 0.0f;
	Data.CompletionPhaseDuration = 0.0f;
	Interactable->SetInteractableData(Data);
	Interactable->SetAllowConcurrentInteractors(false);
	Interactable->SetPersistOccupancyAfterCommit(true);

	APawn* ClientPawn = TestWorld->SpawnActor<APawn>();
	APawn* LSPawn = TestWorld->SpawnActor<APawn>();
	APlayerController* RemoteClientPC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("ClientPawn"), ClientPawn) || !TestNotNull(TEXT("LSPawn"), LSPawn) || !TestNotNull(TEXT("RemoteClientPC"), RemoteClientPC)) return false;
	RemoteClientPC->Possess(ClientPawn); // Non-local controller -> bIsRemoteClient == true

	UEI_InteractorComponent* ClientInteractor = NewObject<UEI_InteractorComponent>(ClientPawn);
	ClientPawn->AddInstanceComponent(ClientInteractor);
	ClientInteractor->RegisterComponent();
	ClientInteractor->bCheckLineOfSight = false;

	UEI_InteractorComponent* LSInteractor = NewObject<UEI_InteractorComponent>(LSPawn);
	LSPawn->AddInstanceComponent(LSInteractor);
	LSInteractor->RegisterComponent();
	LSInteractor->bCheckLineOfSight = false;

	// 1. Remote client performs full 5s hold and commits, then sends Cancel on key release
	ClientInteractor->Server_BeginInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());
	TestEqual(TEXT("Client reserved F1 on BeginInteract"), Interactable->GetOccupyingInteractor(), ClientInteractor);
	TestTrue(TEXT("bIsExclusivelyOccupied set true on reservation"), Interactable->bIsExclusivelyOccupied);

	TestWorld->TimeSeconds = 15.5;
	ClientInteractor->Server_InteractTarget_Implementation(StationF1, Interactable, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
	ClientInteractor->Server_CancelInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());

	TestEqual(TEXT("F1 remains occupied by Client after commit and key release"),
		Interactable->GetOccupyingInteractor(), ClientInteractor);
	TestTrue(TEXT("bIsExclusivelyOccupied remains true while persisted"), Interactable->bIsExclusivelyOccupied);
	TestFalse(TEXT("ListenServer CanInteract is false while F1 occupied by Client"),
		Interactable->CanInteract(LSInteractor));
	TestEqual(TEXT("ListenServer QueryCanInteract deny reason is Target Occupied"),
		Interactable->QueryCanInteract(LSInteractor).DenyReasonText.ToString(), FString(TEXT("Target Occupied")));

	LSInteractor->Server_BeginInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());
	LSInteractor->Server_CancelInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());
	TestEqual(TEXT("F1 still occupied by Client after LS attempt"),
		Interactable->GetOccupyingInteractor(), ClientInteractor);

	// 2. ClearPersistedOccupancy unlocks, then ListenServer occupies F1
	Interactable->ClearPersistedOccupancy();
	TestNull(TEXT("F1 occupancy cleared after ClearPersistedOccupancy"), Interactable->GetOccupyingInteractor());
	TestFalse(TEXT("bIsExclusivelyOccupied cleared after ClearPersistedOccupancy"), Interactable->bIsExclusivelyOccupied);
	TestTrue(TEXT("ListenServer can now interact with F1"), Interactable->CanInteract(LSInteractor));

	TestWorld->TimeSeconds = 20.0;
	LSInteractor->Server_BeginInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());
	TestWorld->TimeSeconds = 25.5;
	LSInteractor->Server_InteractTarget_Implementation(StationF1, Interactable, EEI_InteractionTriggerType::EITT_Hold, FGameplayTag());
	LSInteractor->Server_CancelInteractTarget_Implementation(StationF1, Interactable, FGameplayTag());

	TestEqual(TEXT("F1 remains occupied by ListenServer after commit and key release"),
		Interactable->GetOccupyingInteractor(), LSInteractor);
	TestFalse(TEXT("Client CanInteract is false while F1 occupied by ListenServer"),
		Interactable->CanInteract(ClientInteractor));

	return true;
}

// =============================================================================
// Test 10: Issue 10 - High-FPS Server Progress Stepping & Mash Progress Sync + Anti-Cheat
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Regression_Issue10_HighFrequencyServerProgressAndMashSyncTest,
	"ExampleInteraction.Regression.Issue10_HighFrequencyServerProgressAndMashSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Regression_Issue10_HighFrequencyServerProgressAndMashSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };
	TestWorld->TimeSeconds = 100.0;

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Interactable = NewObject<UEI_InteractableComponent>(TargetActor);
	TargetActor->AddInstanceComponent(Interactable);
	Interactable->RegisterComponent();

	APawn* ClientPawn = TestWorld->SpawnActor<APawn>();
	APawn* OtherPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("ClientPawn"), ClientPawn) || !TestNotNull(TEXT("OtherPawn"), OtherPawn)) return false;

	UEI_InteractorComponent* ClientInteractor = NewObject<UEI_InteractorComponent>(ClientPawn);
	ClientPawn->AddInstanceComponent(ClientInteractor);
	ClientInteractor->RegisterComponent();
	ClientInteractor->bCheckLineOfSight = false;

	UEI_InteractorComponent* OtherInteractor = NewObject<UEI_InteractorComponent>(OtherPawn);
	OtherPawn->AddInstanceComponent(OtherInteractor);
	OtherInteractor->RegisterComponent();
	OtherInteractor->bCheckLineOfSight = false;

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionDuration = 1.0f;
	Data.AligningPhaseDuration = 0.0f;
	Data.StartingPhaseDuration = 0.0f;
	Interactable->SetInteractableData(Data);

	// 1. Verify high-FPS UpdateServerInteractionProgress tracks real delta time
	Interactable->ReserveInteractable(ClientInteractor);
	Interactable->BeginInteractionPhase(ClientInteractor);
	TestEqual(TEXT("Phase is ActiveLoop"), Interactable->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);

	TestWorld->TimeSeconds = 100.01;
	Interactable->UpdateServerInteractionProgress();
	const float FirstStepTime = Interactable->GetInteractionTime();
	TestTrue(TEXT("First 10ms frame advances progress by ~0.01s instead of fixed 0.05s"),
		FMath::IsNearlyEqual(FirstStepTime, 0.01f, 0.002f));

	for (int32 FrameIndex = 0; FrameIndex < 24; ++FrameIndex)
	{
		TestWorld->TimeSeconds += 0.01;
		Interactable->UpdateServerInteractionProgress();
	}
	TestTrue(TEXT("Progress matches elapsed world time 0.25s"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.25f, 0.005f));
	TestTrue(TEXT("ReplicatedInteractionPercentage updated for 25% progress"),
		Interactable->ReplicatedInteractionPercentage >= 62 && Interactable->ReplicatedInteractionPercentage <= 65);

	// 2. Verify Mash Server_SyncInteractionProgress requires valid ServerHoldTarget and rejects spoofed inputs
	Data.InteractionType = EEI_InteractionType::EIT_Mash;
	Interactable->SetInteractableData(Data);

	// Uninitiated sync without Server_BeginInteractTarget must be ignored
	ClientInteractor->Server_SyncInteractionProgress_Implementation(Interactable, 0.6f);
	TestEqual(TEXT("Uninitiated Mash sync ignored before BeginInteract"), Interactable->GetInteractionTime(), 0.0f);

	// Initiate valid Mash session, then sync
	ClientInteractor->Server_BeginInteractTarget_Implementation(TargetActor, Interactable, FGameplayTag());
	ClientInteractor->Server_SyncInteractionProgress_Implementation(Interactable, 0.6f);
	TestTrue(TEXT("Server Mash progress synced to 0.6f for valid holder"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.6f, 0.01f));

	// Anti-cheat: non-holder, negative, and NaN values must be rejected without mutating progress
	OtherInteractor->Server_SyncInteractionProgress_Implementation(Interactable, 0.1f);
	TestTrue(TEXT("Non-holder cannot spoof Mash progress"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.6f, 0.01f));

	ClientInteractor->Server_SyncInteractionProgress_Implementation(Interactable, -5.0f);
	TestTrue(TEXT("Negative Mash progress rejected"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.6f, 0.01f));

	ClientInteractor->Server_SyncInteractionProgress_Implementation(Interactable, std::numeric_limits<float>::quiet_NaN());
	TestTrue(TEXT("NaN Mash progress rejected"),
		FMath::IsNearlyEqual(Interactable->GetInteractionTime(), 0.6f, 0.01f));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
