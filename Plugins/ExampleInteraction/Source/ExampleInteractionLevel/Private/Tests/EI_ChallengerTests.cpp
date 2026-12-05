// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/EI_LevelInteractableActor.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Types/EI_InteractableData.h"

/**
 * Challenger Test 1: Occupancy Lock Isolation (F1 Dummy Scenario)
 * Unified under ExampleInteraction.Level.Challenger.* per TEST-P1-06.
 * Deduplicated tests (HoldAngle, Deadzone, D1 Shelf, C1 Alignment) are consolidated
 * in EI_LevelTests.cpp and EI_InteractionTests.cpp per TEST-P2-01.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Challenger_OccupancyLockIsolationTest,
	"ExampleInteraction.Level.Challenger.OccupancyLockIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Challenger_OccupancyLockIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>(
		AEI_LevelInteractableActor::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsHold(4.0f, 0.5f);
	Actor->BindDelegates();

	APawn* HolderPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("HolderPawn"), HolderPawn)) return false;
	USceneComponent* HolderRoot = NewObject<USceneComponent>(HolderPawn);
	HolderPawn->SetRootComponent(HolderRoot);
	HolderRoot->RegisterComponent();
	HolderPawn->SetActorLocation(FVector(100.f, 0.f, 100.f));

	UEI_InteractorComponent* Holder = NewObject<UEI_InteractorComponent>(HolderPawn);
	HolderPawn->AddInstanceComponent(Holder);
	Holder->RegisterComponent();

	APawn* BystanderPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("BystanderPawn"), BystanderPawn)) return false;
	USceneComponent* BystanderRoot = NewObject<USceneComponent>(BystanderPawn);
	BystanderPawn->SetRootComponent(BystanderRoot);
	BystanderRoot->RegisterComponent();
	BystanderPawn->SetActorLocation(FVector(100.f, 50.f, 100.f));

	UEI_InteractorComponent* Bystander = NewObject<UEI_InteractorComponent>(BystanderPawn);
	BystanderPawn->AddInstanceComponent(Bystander);
	Bystander->RegisterComponent();

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Holder);

	// 1. Holder starts hold interaction and establishes occupancy
	FEI_InteractionTestHelper::HoveringInteractable(Holder) = Actor->InteractableComponent;
	Actor->InteractableComponent->UpdateHover(true, Holder);
	Actor->InteractableComponent->BeginInteractionPhase(Holder);
	TestTrue(TEXT("Interactable reserved after BeginInteractionPhase"), Actor->InteractableComponent->IsReserved());
	TestEqual(TEXT("Occupant matches Holder"), Actor->InteractableComponent->GetOccupyingInteractor(), Holder);
	TestFalse(TEXT("Holder is not occupied by other"), Actor->InteractableComponent->IsOccupiedByOther(Holder));
	TestTrue(TEXT("Bystander is occupied by other"), Actor->InteractableComponent->IsOccupiedByOther(Bystander));

	// 2. Holder advances progress to 50% (2.0s / 4.0s)
	Actor->InteractableComponent->SetCurrentInteractionTime(2.0f, Holder);
	TestEqual(TEXT("Holder progress at 50% (2.0s)"), Actor->InteractableComponent->GetInteractionTime(), 2.0f);
	TestEqual(TEXT("Normalized progress at 0.5f"), Actor->InteractableComponent->GetNormalizedProgress(), 0.5f);

	// 3. Bystander hover, unhover, direct zeroing, and null zeroing cannot disturb holder progress
	Actor->InteractableComponent->UpdateHover(true, Bystander);
	TestEqual(TEXT("Holder progress intact after Bystander hover"), Actor->InteractableComponent->GetInteractionTime(), 2.0f);

	Actor->InteractableComponent->UpdateHover(false, Bystander);
	TestEqual(TEXT("Holder progress intact after Bystander unhover"), Actor->InteractableComponent->GetInteractionTime(), 2.0f);

	TestEqual(TEXT("SetCurrentInteractionTime(0.f, Bystander) returns unchanged normalized progress"),
		Actor->InteractableComponent->SetCurrentInteractionTime(0.f, Bystander), 0.5f);
	TestEqual(TEXT("Holder progress intact after Bystander zeroing"), Actor->InteractableComponent->GetInteractionTime(), 2.0f);

	TestEqual(TEXT("SetCurrentInteractionTime(0.f, nullptr) returns unchanged normalized progress"),
		Actor->InteractableComponent->SetCurrentInteractionTime(0.f, nullptr), 0.5f);
	TestEqual(TEXT("Holder progress intact after null zeroing"), Actor->InteractableComponent->GetInteractionTime(), 2.0f);

	// 4. At 99% progress, Bystander input triggers denial ("Target Occupied") and preserves holder lock
	Actor->InteractableComponent->SetCurrentInteractionTime(3.96f, Holder);
	TestTrue(TEXT("Normalized progress nearly 0.99f"), FMath::IsNearlyEqual(Actor->InteractableComponent->GetNormalizedProgress(), 0.99f, 0.01f));

	Actor->LastEventSummary = TEXT("等待操作...");
	FEI_InteractionTestHelper::HoveringInteractable(Bystander) = Actor->InteractableComponent;
	Actor->InteractableComponent->UpdateHover(true, Bystander);
	Bystander->InteractionInput(Key, true);

	TestTrue(TEXT("LastEventSummary indicates Target Occupied"), Actor->LastEventSummary.Contains(TEXT("Target Occupied")));
	TestEqual(TEXT("Holder progress untouched at 3.96s after Bystander input"), Actor->InteractableComponent->GetInteractionTime(), 3.96f);
	TestEqual(TEXT("Holder remains exclusive occupant"), Actor->InteractableComponent->GetOccupyingInteractor(), Holder);

	// 5. Bystander cannot steal or release reservation
	TestFalse(TEXT("Bystander cannot reserve occupied interactable"), Actor->InteractableComponent->ReserveInteractable(Bystander));
	Actor->InteractableComponent->ReleaseReservation(Bystander);
	TestEqual(TEXT("Holder reservation intact after Bystander release attempt"), Actor->InteractableComponent->GetOccupyingInteractor(), Holder);

	// 6. Holder releases -> Bystander legitimately takes over
	Actor->InteractableComponent->SetCurrentInteractionTime(0.f, Holder);
	Actor->InteractableComponent->ReleaseReservation(Holder);
	TestFalse(TEXT("Interactable unreserved after Holder release"), Actor->InteractableComponent->IsReserved());
	TestTrue(TEXT("Bystander can reserve once released"), Actor->InteractableComponent->ReserveInteractable(Bystander));
	TestEqual(TEXT("Bystander is now the occupant"), Actor->InteractableComponent->GetOccupyingInteractor(), Bystander);

	return true;
}

/**
 * Challenger Test 2: Simulated Notify QTE Replication & Value-Parameter Multicast Consistency
 * Adapted to LVL-P1-05 value-parameter Multicast_StartSimulatedNotifyQTE and shared-instance B4 Multicast_StartNotifyQTE.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Challenger_NotifyQTEReplicationTest,
	"ExampleInteraction.Level.Challenger.NotifyQTEReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Challenger_NotifyQTEReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->EnsureHumanReadableGuide();
	TestNotNull(TEXT("DummySkeletalMesh initialized"), Actor->DummySkeletalMesh.Get());

	// 1. Authority StartSimulatedNotifyQTE -> dispatches value-typed Multicast_StartSimulatedNotifyQTE
	Actor->SpecialRole = EEI_DemoStationSpecialRole::BulletTimeNotifyQTE;
	UEI_AnimNotifyState_QTEWindow* AuthNotify = NewObject<UEI_AnimNotifyState_QTEWindow>(Actor);
	AuthNotify->bEnableTimeDilation = true;
	AuthNotify->CustomTimeDilation = 0.25f;
	AuthNotify->TimedWindowStart = 0.35f;
	AuthNotify->TimedWindowEnd = 0.85f;
	AuthNotify->TimedSweetSpotStart = 0.55f;
	AuthNotify->TimedSweetSpotEnd = 0.70f;
	Actor->StartSimulatedNotifyQTE(AuthNotify, 2.5f);

	if (TestNotNull(TEXT("ActiveNotifyState created via value-typed multicast"), Actor->ActiveNotifyState.Get()))
	{
		TestTrue(TEXT("BulletTime enables time dilation"), Actor->ActiveNotifyState->bEnableTimeDilation);
		TestEqual(TEXT("Custom time dilation is 0.25x"), Actor->ActiveNotifyState->CustomTimeDilation, 0.25f);
		TestEqual(TEXT("SweetSpot start is 0.55f"), Actor->ActiveNotifyState->TimedSweetSpotStart, 0.55f);
		TestEqual(TEXT("SweetSpot end is 0.70f"), Actor->ActiveNotifyState->TimedSweetSpotEnd, 0.70f);
	}
	TestEqual(TEXT("Remaining notify time matches duration"), Actor->RemainingNotifyTime, 2.5f);
	TestTrue(TEXT("Global time dilation applied at 0.25x"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 0.25f, 0.01f));

	Actor->Tick(1.0f);
	TestTrue(TEXT("Remaining notify time decremented"), FMath::IsNearlyEqual(Actor->RemainingNotifyTime, 1.5f, 0.01f));

	Actor->Tick(2.0f);
	TestEqual(TEXT("Remaining notify time is zero after completion"), Actor->RemainingNotifyTime, 0.0f);
	TestNull(TEXT("ActiveNotifyState reset after completion"), Actor->ActiveNotifyState.Get());
	TestTrue(TEXT("Global time dilation restored to 1.0x after completion"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 1.0f, 0.01f));

	// 2. Direct value-typed Multicast_StartSimulatedNotifyQTE_Implementation (zero transient UObject RPC serialization)
	Actor->Multicast_StartSimulatedNotifyQTE_Implementation(
		false, 1.0f, 0.2f, 0.8f, 0.45f, 0.65f, FText::FromString(TEXT("Custom QTE")), 1.8f);
	if (TestNotNull(TEXT("Transient LocalNotify constructed on multicast receipt"), Actor->ActiveNotifyState.Get()))
	{
		TestFalse(TEXT("Time dilation disabled"), Actor->ActiveNotifyState->bEnableTimeDilation);
		TestEqual(TEXT("WindowStart matches 0.2f"), Actor->ActiveNotifyState->TimedWindowStart, 0.2f);
		TestEqual(TEXT("WindowEnd matches 0.8f"), Actor->ActiveNotifyState->TimedWindowEnd, 0.8f);
		TestEqual(TEXT("SweetSpotStart matches 0.45f"), Actor->ActiveNotifyState->TimedSweetSpotStart, 0.45f);
		TestEqual(TEXT("SweetSpotEnd matches 0.65f"), Actor->ActiveNotifyState->TimedSweetSpotEnd, 0.65f);
		TestEqual(TEXT("Effective prompt text matches override"),
			Actor->InteractableComponent->GetEffectiveDisplayText().ToString(), FString(TEXT("Custom QTE")));
	}
	TestEqual(TEXT("Remaining notify time is 1.8s"), Actor->RemainingNotifyTime, 1.8f);
	Actor->Tick(2.0f);
	TestNull(TEXT("Transient LocalNotify cleaned up after expiration"), Actor->ActiveNotifyState.Get());

	// 3. B4 SharedNotifyConcurrency: Multicast_StartNotifyQTE(false, 2.5f) shares one Notify instance with LinkedPartnerStation
	AEI_LevelInteractableActor* Partner = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Partner"), Partner)) return false;
	Actor->SpecialRole = EEI_DemoStationSpecialRole::SharedNotifyConcurrency;
	Actor->LinkedPartnerStation = Partner;

	Actor->Multicast_StartNotifyQTE_Implementation(false, 2.5f);
	TestNotNull(TEXT("Primary station ActiveNotifyState set"), Actor->ActiveNotifyState.Get());
	TestEqual(TEXT("Partner station strictly shares the exact same Notify instance"),
		Partner->ActiveNotifyState.Get(), Actor->ActiveNotifyState.Get());

	Actor->StopActiveSimulatedNotifyQTE();
	Partner->StopActiveSimulatedNotifyQTE();
	TestNull(TEXT("Primary ActiveNotifyState cleared"), Actor->ActiveNotifyState.Get());
	TestNull(TEXT("Partner ActiveNotifyState cleared"), Partner->ActiveNotifyState.Get());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
