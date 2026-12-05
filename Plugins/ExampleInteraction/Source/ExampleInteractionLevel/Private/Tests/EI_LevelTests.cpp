// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/EI_LevelArenaBuilder.h"
#include "Actors/EI_LevelGuideSignActor.h"
#include "Actors/EI_LevelHybridInterfaceActor.h"
#include "Actors/EI_LevelInteractableActor.h"
#include "Actors/EI_LevelPureInterfaceActor.h"
#include "Actors/EI_LevelRivalBotPawn.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/BoxComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/EI_LevelCharacter.h"
#include "Framework/EI_LevelGameMode.h"
#include "Framework/EI_LevelPlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Types/EI_InteractableData.h"
#include "UI/EI_LevelControlCenterWidget.h"
#include "UI/EI_LevelTelemetryHUDWidget.h"
#include "Utils/EI_LevelFontUtils.h"
#include "Utils/EI_LevelTags.h"

// 1. Stack Order Verification Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_StackOrderTest,
	"ExampleInteraction.Level.StackOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_StackOrderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;

	AEI_LevelCharacter* CharActor = World->SpawnActor<AEI_LevelCharacter>();
	if (!TestNotNull(TEXT("CharActor"), CharActor)) return false;
	UEI_InteractorComponent* Interactor = CharActor->InteractorComponent.Get();
	if (!TestNotNull(TEXT("Interactor"), Interactor)) return false;

	// Normal valid sequence: Overlap true -> Hover true -> Hover false -> Overlap false
	Actor->HandleOverlapUpdated(true, Interactor, Actor->InteractableComponent.Get());
	Actor->HandleHoverUpdated(true, Interactor, Actor->InteractableComponent.Get());
	Actor->HandleHoverUpdated(false, Interactor, Actor->InteractableComponent.Get());
	Actor->HandleOverlapUpdated(false, Interactor, Actor->InteractableComponent.Get());

	TestFalse(TEXT("No order violation in normal flow"), Actor->HasOrderViolation());
	TestEqual(TEXT("Violation count zero"), Actor->GetOrderViolationCount(), 0);

	// Invalid sequence 1: Overlap false before Hover false
	Actor->HandleOverlapUpdated(true, Interactor, Actor->InteractableComponent.Get());
	Actor->HandleHoverUpdated(true, Interactor, Actor->InteractableComponent.Get());
	Actor->HandleOverlapUpdated(false, Interactor, Actor->InteractableComponent.Get());
	TestTrue(TEXT("Order violation caught on unoverlap before unhover"), Actor->HasOrderViolation());
	TestTrue(TEXT("Violation count >= 1"), Actor->GetOrderViolationCount() >= 1);

	// Invalid sequence 2: Hover true before Overlap true
	Actor->ResetOrderViolationState();
	TestFalse(TEXT("Violation state reset"), Actor->HasOrderViolation());
	Actor->HandleHoverUpdated(true, Interactor, Actor->InteractableComponent.Get());
	TestTrue(TEXT("Order violation caught on hover before overlap"), Actor->HasOrderViolation());
	TestTrue(TEXT("Violation count >= 1 after hover anomaly"), Actor->GetOrderViolationCount() >= 1);

	return true;
}

// 2. Pre-Held Anti-Tear Verification Test (TEST-P1-03 #1)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_PreHeldAntiTearTest,
	"ExampleInteraction.Level.PreHeldAntiTear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_PreHeldAntiTearTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsHold(1.5f, 1.0f);

	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(PawnActor);
	PawnActor->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	Key->bAutoInteractNewTargetsWhileHeld = false;
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	Actor->InteractableComponent->InteractableData.InteractionKey = Key;
	Actor->InteractableComponent->CacheInteractionKey(false);

	// 1) Player presses interaction key in air (not hovering any target)
	Interactor->InteractionInput(Key, true);
	TestNull(TEXT("ActiveHoldTarget is null while pressing in air"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());

	// 2) Player walks up and hovers target while keeping key held -> anti-tear must keep progress frozen at 0
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Actor->InteractableComponent;
	Actor->InteractableComponent->UpdateHover(true, Interactor);
	Interactor->HandleHoveringInteractableChanged(nullptr);
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("Anti-tear protected: hold time remains 0 while key pre-held"), Actor->InteractableComponent->GetInteractionTime(), 0.0f);
	TestEqual(TEXT("Current phase remains Idle while key pre-held"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Idle);
	TestNull(TEXT("ActiveHoldTarget remains null while key pre-held"), FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());

	// 3) Player releases key and presses cleanly while hovering -> real hold progresses
	Interactor->InteractionInput(Key, false);
	Interactor->InteractionInput(Key, true);
	TestEqual(TEXT("ActiveHoldTarget set after fresh press while hovering"),
		FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Actor->InteractableComponent.Get());
	Interactor->UpdateInteraction(0.5f);
	TestTrue(TEXT("Hold time advances after fresh press while hovering"), Actor->InteractableComponent->GetInteractionTime() >= 0.49f);
	TestTrue(TEXT("Actor reserved after legitimate initiation"), Actor->InteractableComponent->IsReserved());

	Interactor->ResetInteractionInputState();
	return true;
}

// 3. Press and Hold Deadzone Verification Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_PressAndHoldDeadzoneTest,
	"ExampleInteraction.Level.PressAndHoldDeadzone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_PressAndHoldDeadzoneTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsPressAndHold(0.3f, 1.8f);

	const FEI_InteractableData& Data = Actor->InteractableComponent->GetInteractableData();
	TestEqual(TEXT("Threshold is 0.3s"), Data.PressInteractionThreshold, 0.3f);
	TestEqual(TEXT("Duration is 1.8s"), Data.InteractionDuration, 1.8f);
	TestEqual(TEXT("Type is PressAndHold"), Data.InteractionType, EEI_InteractionType::EIT_PressAndHold);

	const float DeadzoneProgress = Actor->InteractableComponent->SetCurrentInteractionTime(0.15f, nullptr);
	TestEqual(TEXT("Deadzone (< 0.3s) suppresses progress strictly to 0"), DeadzoneProgress, 0.0f);

	const float BoundaryProgress = Actor->InteractableComponent->SetCurrentInteractionTime(0.3f, nullptr);
	TestEqual(TEXT("Threshold boundary (0.3s) progress is 0"), BoundaryProgress, 0.0f);

	const float MidProgress = Actor->InteractableComponent->SetCurrentInteractionTime(1.05f, nullptr);
	TestNearlyEqual(TEXT("Mid-hold progress remaps linearly to 0.5f"), MidProgress, 0.5f, 0.01f);

	const float FullProgress = Actor->InteractableComponent->SetCurrentInteractionTime(1.8f, nullptr);
	TestEqual(TEXT("Full duration reaches 1.0f completion"), FullProgress, 1.0f);

	return true;
}

// 4. Prompt Delay Immediate Press Test (TEST-P1-03 #3)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_PromptDelayImmediatePressTest,
	"ExampleInteraction.Level.PromptShowDelayImmediatePress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_PromptDelayImmediatePressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsPress(0.5f);
	Actor->BindDelegates();

	APlayerController* PC = World->SpawnActor<APlayerController>();
	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PC"), PC) || !TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(PawnActor);
	PawnActor->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);
	PC->Possess(PawnActor);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;
	Interactor->SetDetectionActive(true);

	TestEqual(TEXT("Prompt show delay defaults to 0.2s"), Interactor->GetInteractionPromptShowDelay(), 0.2f);

	// Hover target and arm the 0.2s prompt show delay timer (prompt not yet presented)
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Actor->InteractableComponent;
	Interactor->RequestInteractionPrompt(Actor->InteractableComponent);
	TestTrue(TEXT("Prompt show delay timer is active before delay elapses"),
		World->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::InteractionPromptShowTimerHandle(Interactor)));
	TestNull(TEXT("Prompt is not yet presented during delay window"),
		FEI_InteractionTestHelper::PresentedInteractionPromptTarget(Interactor).Get());

	// Press interact immediately BEFORE the 0.2s prompt delay expires -> must execute immediately!
	Interactor->InteractionInput(nullptr, true);
	Interactor->InteractionInput(nullptr, false);
	TestTrue(TEXT("Interaction executed immediately during prompt delay window"), Actor->IsVerifiedPass());

	return true;
}

// 5. Completing Phase Protection Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_CompletingPhaseProtectionTest,
	"ExampleInteraction.Level.CompletingPhaseProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_CompletingPhaseProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupSixPhaseLifecycle(0.8f, 0.7f, 1.5f, 1.2f, 1.0f, 2.0f);

	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	Actor->InteractableComponent->SetCurrentPhase(EEI_InteractionPhase::Completing);
	Actor->InteractableComponent->ReserveInteractable(Interactor);
	TestEqual(TEXT("Phase is Completing"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Completing);
	TestTrue(TEXT("Actor is reserved during Completing"), Actor->InteractableComponent->IsReserved());

	const FEI_InteractionQueryResult Result = Actor->InteractableComponent->QueryCanInteract(Interactor);
	TestFalse(TEXT("Cannot interact while in completing phase"), Result.bCanInteract);

	Interactor->Server_CancelInteractTarget(Actor, Actor->InteractableComponent);
	TestEqual(TEXT("Completing phase protected from premature cancellation"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Completing);

	return true;
}

// 6. Aligning / Starting Progress Freeze Test (TEST-P1-03 #2)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_AligningStartingProgressFreezeTest,
	"ExampleInteraction.Level.AligningStartingProgressFreeze",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_AligningStartingProgressFreezeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupSixPhaseLifecycle(0.8f, 0.7f, 1.5f, 1.2f, 1.0f, 2.0f);

	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(PawnActor);
	PawnActor->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = false;

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;
	Actor->InteractableComponent->InteractableData.InteractionKey = Key;
	Actor->InteractableComponent->CacheInteractionKey(false);

	// Press real input while hovering so ActiveKeys, ActiveHoldTarget, and Aligning phase are all genuinely active
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Actor->InteractableComponent;
	Interactor->InteractionInput(Key, true);
	TestEqual(TEXT("ActiveHoldTarget set on input press"),
		FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Actor->InteractableComponent.Get());
	TestTrue(TEXT("ActiveKeys contains held key"), FEI_InteractionTestHelper::ActiveKeys(Interactor).Contains(Key));
	TestEqual(TEXT("Phase starts in Aligning"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Aligning);

	// 1. Aligning Phase: UpdateInteraction with held key must keep progress frozen at 0.0f
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("Progress remains frozen at 0 during Aligning updates"), Actor->InteractableComponent->GetInteractionTime(), 0.0f);

	// 2. Starting Phase: UpdateInteraction with held key must still keep progress frozen at 0.0f
	Actor->InteractableComponent->AdvanceToStartingPhase(Interactor);
	TestEqual(TEXT("Phase is Starting"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Starting);
	Interactor->UpdateInteraction(0.5f);
	TestEqual(TEXT("Progress remains frozen at 0 during Starting updates"), Actor->InteractableComponent->GetInteractionTime(), 0.0f);

	// 3. ActiveLoop Phase: UpdateInteraction with the exact same held key now genuinely advances progress
	Actor->InteractableComponent->AdvanceToActiveLoopPhase(Interactor);
	TestEqual(TEXT("Phase is ActiveLoop"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::ActiveLoop);
	Interactor->UpdateInteraction(0.5f);
	TestTrue(TEXT("Progress advances cleanly once phase enters ActiveLoop"), Actor->InteractableComponent->GetInteractionTime() >= 0.49f);

	return true;
}

// 7. Dual Endpoint LoS Fallback Test (TEST-P1-03 #4)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_DualEndpointLoSFallbackTest,
	"ExampleInteraction.Level.DualEndpointLoSFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_DualEndpointLoSFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("Actor"), Actor) || !TestNotNull(TEXT("PawnActor"), PawnActor)) return false;

	USceneComponent* PawnRoot = NewObject<USceneComponent>(PawnActor);
	PawnActor->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PawnActor->SetActorLocation(FVector(0.f, 0.f, 100.f));
	Actor->SetActorLocation(FVector(200.f, 0.f, 0.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	Interactor->bCheckLineOfSight = true;
	Interactor->LineOfSightChannel = ECC_Visibility;

	// 1. Clear line of sight succeeds
	TestTrue(TEXT("LoS trace succeeds when clear"), Interactor->PerformLineOfSightTrace(Actor, Actor->InteractableComponent));

	// 2. Spawn thin horizontal blocker directly on the primary Eye->Component ray while leaving bounded +35cm fallback clear
	FVector EyeLoc;
	FRotator EyeRot;
	PawnActor->GetActorEyesViewPoint(EyeLoc, EyeRot);
	const FVector CompLoc = Actor->InteractableComponent->GetComponentLocation();
	const FVector MidPoint = (EyeLoc + CompLoc) * 0.5f;

	AActor* BlockerActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("BlockerActor"), BlockerActor)) return false;
	UBoxComponent* BlockerBox = NewObject<UBoxComponent>(BlockerActor);
	BlockerBox->InitBoxExtent(FVector(5.f, 60.f, 6.f));
	BlockerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	BlockerBox->SetCollisionResponseToAllChannels(ECR_Block);
	BlockerActor->SetRootComponent(BlockerBox);
	BlockerBox->RegisterComponent();
	BlockerActor->SetActorLocation(MidPoint);

	// Confirm the direct primary ray is genuinely blocked by BlockerActor
	FHitResult DirectHit;
	FCollisionQueryParams DirectParams(SCENE_QUERY_STAT(TestDirectLoS), false);
	DirectParams.AddIgnoredActor(PawnActor);
	DirectParams.AddIgnoredActor(Actor);
	TestTrue(TEXT("Primary direct ray is genuinely blocked by thin barrier"),
		World->LineTraceSingleByChannel(DirectHit, EyeLoc, CompLoc, ECC_Visibility, DirectParams));

	// PerformLineOfSightTrace must succeed via its bounded fallback endpoint!
	TestTrue(TEXT("Dual-endpoint LoS fallback succeeds over thin mid-ray barrier"),
		Interactor->PerformLineOfSightTrace(Actor, Actor->InteractableComponent));

	// 3. Expand barrier into a tall solid wall blocking primary AND all fallback endpoints -> must fail
	BlockerBox->SetBoxExtent(FVector(10.f, 300.f, 300.f));
	TestFalse(TEXT("Tall solid wall blocks both primary and fallback LoS traces"),
		Interactor->PerformLineOfSightTrace(Actor, Actor->InteractableComponent));

	return true;
}

// 8. Shared Notify Zero Pollution Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_SharedNotifyZeroPollutionTest,
	"ExampleInteraction.Level.SharedNotifyZeroPollution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_SharedNotifyZeroPollutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* DummyA = World->SpawnActor<AEI_LevelInteractableActor>();
	AEI_LevelInteractableActor* DummyB = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("DummyA"), DummyA) || !TestNotNull(TEXT("DummyB"), DummyB)) return false;

	DummyA->SetupAsTimedWindow(2.0f, 0.4f, 0.85f, 0.6f, 0.7f, 0.5f);
	DummyB->SetupAsTimedWindow(2.0f, 0.4f, 0.85f, 0.6f, 0.7f, 0.5f);

	USkeletalMeshComponent* MeshA = NewObject<USkeletalMeshComponent>(DummyA);
	MeshA->RegisterComponent();
	USkeletalMeshComponent* MeshB = NewObject<USkeletalMeshComponent>(DummyB);
	MeshB->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* SharedNotify = NewObject<UEI_AnimNotifyState_QTEWindow>(World);
	SharedNotify->TimedWindowStart = 0.4f;
	SharedNotify->TimedWindowEnd = 0.85f;
	SharedNotify->TimedSweetSpotStart = 0.6f;
	SharedNotify->TimedSweetSpotEnd = 0.7f;

	FAnimNotifyEventReference EventRef;
	SharedNotify->NotifyBegin(MeshA, nullptr, 2.0f, EventRef);
	SharedNotify->NotifyBegin(MeshB, nullptr, 2.0f, EventRef);

	TestFalse(TEXT("MeshA QTE initially not completed"), SharedNotify->IsQTECompleted(MeshA));
	TestFalse(TEXT("MeshB QTE initially not completed"), SharedNotify->IsQTECompleted(MeshB));

	SharedNotify->NotifyTick(MeshA, nullptr, 0.65f, EventRef);

	DummyA->InteractableComponent->SetNotifyDrivenQTEActive(true);
	DummyA->InteractableComponent->SetNotifyQTECompleted(true);

	TestTrue(TEXT("MeshA QTE completed"), SharedNotify->IsQTECompleted(MeshA));
	TestFalse(TEXT("MeshB strictly unpolluted by MeshA"), SharedNotify->IsQTECompleted(MeshB));

	SharedNotify->NotifyEnd(MeshA, nullptr, EventRef);
	SharedNotify->NotifyEnd(MeshB, nullptr, EventRef);

	return true;
}

// 9. Bullet Time Time Dilation Sync Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_BulletTimeTimeDilationSyncTest,
	"ExampleInteraction.Level.BulletTimeTimeDilationSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_BulletTimeTimeDilationSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsTimedWindow(2.0f, 0.4f, 0.85f, 0.6f, 0.7f, 0.5f);

	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor);
	Mesh->RegisterComponent();

	UEI_AnimNotifyState_QTEWindow* QTENotify = NewObject<UEI_AnimNotifyState_QTEWindow>(World);
	QTENotify->bEnableTimeDilation = true;
	QTENotify->CustomTimeDilation = 0.25f;

	FAnimNotifyEventReference EventRef;
	QTENotify->NotifyBegin(Mesh, nullptr, 2.0f, EventRef);
	TestTrue(TEXT("Time dilation applied (0.25x)"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 0.25f, 0.01f));

	QTENotify->NotifyEnd(Mesh, nullptr, EventRef);
	TestTrue(TEXT("Time dilation restored to 1.0x"), FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 1.0f, 0.01f));

	return true;
}

// 10. Hybrid Interface Component Isolation Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_HybridInterfaceComponentIsolationTest,
	"ExampleInteraction.Level.HybridInterfaceComponentIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_HybridInterfaceComponentIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelHybridInterfaceActor* Hybrid = World->SpawnActor<AEI_LevelHybridInterfaceActor>();
	if (!TestNotNull(TEXT("Hybrid Actor"), Hybrid)) return false;

	TestNotNull(TEXT("Has real interactable component"), Hybrid->InteractableComponent.Get());
	TestEqual(TEXT("Component Text is Real"), Hybrid->InteractableComponent->GetInteractableData().DisplayText.ToString(), TEXT("Real Component Text"));
	TestEqual(TEXT("Component Priority is 10"), Hybrid->InteractableComponent->GetInteractionPriority(), 10);
	TestEqual(TEXT("Interface returns fake text"), Hybrid->EI_GetInteractionData_Implementation().DisplayText.ToString(), TEXT("Interface Fake Text"));

	TArray<UEI_InteractableComponent*> Comps;
	Hybrid->GetComponents(Comps);
	TestEqual(TEXT("Exactly 1 component exists (no duplicate AutoBridge)"), Comps.Num(), 1);
	if (Comps.Num() > 0) TestFalse(TEXT("Component is real, not an AutoBridge"), Comps[0]->IsAutoBridgeComponent());

	return true;
}

// 11. Rival Bot Disconnect Lock Release Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_RivalBotDisconnectLockReleaseTest,
	"ExampleInteraction.Level.RivalBotDisconnectLockRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_RivalBotDisconnectLockReleaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		if (World) World->DestroyWorld(false);
	};

	// Initialize world actors and mark world begun play (bare UWorld has no GameMode to call NotifyBeginPlay),
	// so SpawnActor sets bActorInitialized=true and dispatches BeginPlay, ensuring Destroy() genuinely routes
	// RouteEndPlay() -> UEI_InteractorComponent::EndPlay().
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	if (AWorldSettings* WS = World->GetWorldSettings()) WS->NotifyBeginPlay();

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetupAsHold(5.0f, 1.0f);

	FActorSpawnParameters BotSpawnParams;
	BotSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelRivalBotPawn* Bot = World->SpawnActor<AEI_LevelRivalBotPawn>(
		AEI_LevelRivalBotPawn::StaticClass(), FVector(120.f, 0.f, 0.f), FRotator::ZeroRotator, BotSpawnParams);
	if (!TestNotNull(TEXT("Bot"), Bot)) return false;
	TestTrue(TEXT("Bot is initialized and has begun play"), Bot->IsActorInitialized() && Bot->HasActorBegunPlay());

	Bot->CommandStartHold(Actor->InteractableComponent);
	TestTrue(TEXT("Actor is reserved by Bot"), Actor->InteractableComponent->IsReserved());
	TestEqual(TEXT("Occupier is Bot Interactor"), Actor->InteractableComponent->GetOccupyingInteractor(), Bot->InteractorComponent.Get());

	Bot->CommandSimulateDisconnectDestroy();

	TestFalse(TEXT("Actor released from reservation automatically via EndPlay"), Actor->InteractableComponent->IsReserved());
	TestEqual(TEXT("Actor phase reset to Idle"), Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Idle);

	return true;
}

// 12. Arena Builder Full Coverage Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ArenaBuilderCoverageTest,
	"ExampleInteraction.Level.ArenaBuilderCoverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ArenaBuilderCoverageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;

	Builder->BuildEntireLab();
	TestTrue(TEXT("Spawned arena actors > 20"), Builder->SpawnedArenaActors.Num() > 20);
	TestNotNull(TEXT("Rival Bot instance spawned in Zone F"), Builder->RivalBotInstance.Get());

	Builder->ClearBuiltLab();
	TestEqual(TEXT("Clear cleans all actors"), Builder->SpawnedArenaActors.Num(), 0);

	return true;
}

// 13. Asset and Interaction Integrity Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_AssetAndInteractionIntegrityTest,
	"ExampleInteraction.Level.AssetAndInteractionIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_AssetAndInteractionIntegrityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelGuideSignActor* SignActor = World->SpawnActor<AEI_LevelGuideSignActor>();
	if (TestNotNull(TEXT("GuideSignActor spawned"), SignActor) && SignActor->SignText)
	{
		TestTrue(TEXT("SignText has Chinese characters"), SignActor->SignText->Text.ToString().Contains(TEXT("中央枢纽操作指引")));
		TestEqual(TEXT("SignText alignment is center"), SignActor->SignText->HorizontalAlignment, EHorizTextAligment::EHTA_Center);
	}

	UFont* ResolvedFont = FEI_LevelFontUtils::GetChineseFont();
	TestNotNull(TEXT("Resolved Chinese Font is not null"), ResolvedFont);
	const FSlateFontInfo SlateFont = FEI_LevelFontUtils::GetChineseSlateFont(14);
	TestEqual(TEXT("Slate font size is 14"), SlateFont.Size, 14.0f);

	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>();
	if (TestNotNull(TEXT("LevelCharacter spawned"), Char) && Char->InteractorComponent)
	{
		Char->OnInteractPressed();
		Char->OnInteractReleased();
	}

	AEI_LevelGameMode* GM = World->SpawnActor<AEI_LevelGameMode>();
	if (TestNotNull(TEXT("GameMode spawned"), GM))
	{
		TestNotNull(TEXT("DefaultPawnClass is assigned"), GM->DefaultPawnClass.Get());
		TestNotNull(TEXT("PlayerControllerClass is assigned"), GM->PlayerControllerClass.Get());
		if (GM->DefaultPawnClass) TestTrue(TEXT("DefaultPawnClass derives from AEI_LevelCharacter"), GM->DefaultPawnClass->IsChildOf(AEI_LevelCharacter::StaticClass()));
		if (GM->PlayerControllerClass) TestTrue(TEXT("PlayerControllerClass derives from AEI_LevelPlayerController"), GM->PlayerControllerClass->IsChildOf(AEI_LevelPlayerController::StaticClass()));
	}

	return true;
}

// 14. Server Anti-Cheat Exploit Injection Telemetry Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_AntiCheatExploitInjectionsTest,
	"ExampleInteraction.Level.AntiCheatExploitInjections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_AntiCheatExploitInjectionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };
	World->TimeSeconds = 100.0;

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;
	Builder->BuildEntireLab();

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;
	World->AddController(PC); // Bare UWorld (bActorsInitialized==false) needs AddController for GetOwningPlayer/GetFirstPlayerController

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Character"), Char)) return false;

	PC->Possess(Char);
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	UEI_LevelControlCenterWidget* CC = CreateWidget<UEI_LevelControlCenterWidget>(PC, UEI_LevelControlCenterWidget::StaticClass());
	if (!TestNotNull(TEXT("ControlCenterWidget"), CC)) return false;

	UEI_LevelTelemetryHUDWidget* HUD = CreateWidget<UEI_LevelTelemetryHUDWidget>(PC, UEI_LevelTelemetryHUDWidget::StaticClass());
	if (!TestNotNull(TEXT("TelemetryHUDWidget"), HUD)) return false;

	PC->SetTelemetryHUDWidget(HUD);
	PC->SetControlCenterWidget(CC);
	Builder->EnsureRivalBotSpawned();

	auto CheckLogContains = [&](const FString& ExpectedSubstring) -> bool
	{
		for (const FString& Log : HUD->GetRecentLogs())
		{
			if (Log.Contains(ExpectedSubstring)) return true;
		}
		return false;
	};

	CC->InjectOwnerMismatchExploit();
	TestTrue(TEXT("Exploit 1: Owner Mismatch caught"), CheckLogContains(TEXT("Interactable Owner Mismatch")));

	CC->InjectDistanceExploit();
	TestTrue(TEXT("Exploit 2: Distance caught"), CheckLogContains(TEXT("Distance Validation Failed")));

	CC->InjectLoSExploit();
	TestTrue(TEXT("Exploit 3: LoS caught"), CheckLogContains(TEXT("Line of Sight Blocked")));

	CC->InjectConeExploit();
	TestTrue(TEXT("Exploit 4: Directional Cone caught"), CheckLogContains(TEXT("Directional Cone Validation Failed")));

	CC->InjectHoldNotInitiatedExploit();
	TestTrue(TEXT("Exploit 5: Hold Not Initiated caught"), CheckLogContains(TEXT("Hold Not Initiated")));

	CC->InjectHoldDurationExploit();
	TestTrue(TEXT("Exploit 6: Hold Duration caught"), CheckLogContains(TEXT("Hold Duration Validation Failed")));

	CC->InjectMashTimedExploit();
	TestTrue(TEXT("Exploit 7: Timed Window caught"), CheckLogContains(TEXT("Timed Window Validation Failed")));

	CC->InjectCrossPlayerFailExploit();
	TestTrue(TEXT("Exploit 8: Cross Player Fail caught"), CheckLogContains(TEXT("Interactable Occupied")));

	return true;
}

// 15. Option Cycling & UI Prompt Real-Time Sync Test (TEST-P2-03: uses unified FEI_InteractionTestHelper)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_OptionCyclingPromptSyncTest,
	"ExampleInteraction.Level.OptionCyclingPromptSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_OptionCyclingPromptSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;

	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	FEI_InteractableData Data = Actor->InteractableComponent->GetInteractableData();
	FEI_InteractionOption Opt1;
	Opt1.OptionTag = EI_LevelTags::Interaction_Action_Lockpick;
	UEI_InteractionKey* OptKey = NewObject<UEI_InteractionKey>(Actor);
	Opt1.InteractionKey = OptKey;
	Opt1.InteractionType = EEI_InteractionType::EIT_Hold;
	Data.InteractionOptions.Add(Opt1);
	Actor->InteractableComponent->InteractableData = Data;

	Actor->InteractableComponent->UpdateHover(true, Interactor);
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Actor->InteractableComponent;

	TestEqual(TEXT("Initial option index 0"), Interactor->GetSelectedOptionIndex(), 0);
	TestFalse(TEXT("Active option tag invalid"), Actor->InteractableComponent->GetActiveInteractionOptionTag().IsValid());

	Interactor->CycleInteractionOption(true);
	TestEqual(TEXT("Selected option index 1"), Interactor->GetSelectedOptionIndex(), 1);
	TestTrue(TEXT("Active option tag valid after cycling"), Actor->InteractableComponent->GetActiveInteractionOptionTag().IsValid());
	TestEqual(TEXT("Active option tag matches Opt1"), Actor->InteractableComponent->GetActiveInteractionOptionTag(), Opt1.OptionTag);
	TestEqual(TEXT("GetResolvedInteractionKey returns OptKey"), Actor->InteractableComponent->GetResolvedInteractionKey(), OptKey);

	Interactor->CycleInteractionOption(true);
	TestEqual(TEXT("Cycled back to 0"), Interactor->GetSelectedOptionIndex(), 0);
	TestFalse(TEXT("Active option tag cleared"), Actor->InteractableComponent->GetActiveInteractionOptionTag().IsValid());

	Interactor->CycleInteractionOption(false);
	TestEqual(TEXT("Reverse cycled to 1"), Interactor->GetSelectedOptionIndex(), 1);
	TestEqual(TEXT("Active option tag matches Opt1 on reverse"), Actor->InteractableComponent->GetActiveInteractionOptionTag(), Opt1.OptionTag);

	Interactor->CycleInteractionOption(false);
	TestEqual(TEXT("Reverse cycled back to 0"), Interactor->GetSelectedOptionIndex(), 0);
	TestFalse(TEXT("Active option tag cleared on reverse"), Actor->InteractableComponent->GetActiveInteractionOptionTag().IsValid());

	return true;
}

// 16. InitializeInteractionPromptWidget Non-Null Interactor Retention Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_PromptPresenterNonZeroInteractorTest,
	"ExampleInteraction.Level.PromptPresenterNonZeroInteractor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_PromptPresenterNonZeroInteractorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;

	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor"), PawnActor)) return false;
	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	Actor->BindDelegates();

	Actor->InteractableComponent->UpdateOverlap(true, Interactor);
	Actor->InteractableComponent->UpdateHover(true, Interactor);

	TestEqual(TEXT("Initial Hover Interactor matches current interactor"), Actor->LastReceivedHoverInteractor.Get(), Interactor);
	TestEqual(TEXT("Initial Overlap Interactor matches current interactor"), Actor->LastReceivedOverlapInteractor.Get(), Interactor);

	UUserWidget* DummyWidget = NewObject<UEI_LevelTelemetryHUDWidget>(World);
	Actor->InteractableComponent->InitializeInteractionPromptWidget(DummyWidget, Interactor);

	TestEqual(TEXT("CurrentHoveringInteractor stored on component"),
		FEI_InteractionTestHelper::CurrentHoveringInteractor(Actor->InteractableComponent).Get(), Interactor);
	TestEqual(TEXT("Hover Interactor remains valid and non-null"), Actor->LastReceivedHoverInteractor.Get(), Interactor);
	TestEqual(TEXT("Overlap Interactor remains valid and non-null"), Actor->LastReceivedOverlapInteractor.Get(), Interactor);

	return true;
}

// 17. Server-Authoritative Control Center & Guide Sign Sync Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ServerAuthoritativeControlCenterTest,
	"ExampleInteraction.Level.ServerAuthoritativeControlCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ServerAuthoritativeControlCenterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };
	World->TimeSeconds = 100.0;

	AEI_LevelGuideSignActor* Sign = World->SpawnActor<AEI_LevelGuideSignActor>();
	if (TestNotNull(TEXT("GuideSign"), Sign))
	{
		Sign->BannerText = FText::FromString(TEXT("测试自定义中央标牌文案"));
		Sign->BannerColor = FColor::Green;
		Sign->OnConstruction(Sign->GetTransform());
		TestEqual(TEXT("SignText Text matches BannerText after OnConstruction"), Sign->SignText->Text.ToString(), TEXT("测试自定义中央标牌文案"));
		TestEqual(TEXT("SignText Color matches BannerColor after OnConstruction"), Sign->SignText->TextRenderColor, FColor::Green);
	}

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;
	Builder->BuildEntireLab();

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Character"), Char)) return false;

	PC->Possess(Char);
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	const FVector TargetLoc(2000.0f, -1800.0f, 100.0f);
	PC->Server_TeleportPlayer(TargetLoc, FRotator::ZeroRotator);
	TestEqual(TEXT("Character location after Server_TeleportPlayer"), Char->GetActorLocation(), TargetLoc);

	const FGameplayTag TestTag = EI_LevelTags::Ability_Clearance_Level3;
	TestFalse(TEXT("Character initially does not have clearance tag"), Char->HasMatchingGameplayTag(TestTag));
	PC->Server_TogglePlayerTag(TestTag);
	TestTrue(TEXT("Character has clearance tag after Server_TogglePlayerTag"), Char->HasMatchingGameplayTag(TestTag));
	PC->Server_TogglePlayerTag(TestTag);
	TestFalse(TEXT("Character does not have clearance tag after second Server_TogglePlayerTag"), Char->HasMatchingGameplayTag(TestTag));

	PC->Server_CommandBotOccupyF1();
	TestNotNull(TEXT("RivalBotInstance spawned on server"), Builder->RivalBotInstance.Get());
	if (Builder->StationF1_Exclusive && Builder->StationF1_Exclusive->InteractableComponent)
	{
		TestEqual(TEXT("F1 is occupied after Server_CommandBotOccupyF1"),
			Builder->StationF1_Exclusive->InteractableComponent->GetOccupyingInteractor(),
			Builder->RivalBotInstance ? Builder->RivalBotInstance->InteractorComponent.Get() : nullptr);
	}

	PC->Server_CommandBotDisconnectDestroy();
	TestNull(TEXT("RivalBotInstance destroyed after Server_CommandBotDisconnectDestroy"), Builder->RivalBotInstance.Get());
	if (Builder->StationF1_Exclusive && Builder->StationF1_Exclusive->InteractableComponent)
	{
		TestNull(TEXT("F1 lock released after bot disconnect"), Builder->StationF1_Exclusive->InteractableComponent->GetOccupyingInteractor());
	}

	if (Builder->StationA1_Press)
	{
		UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(Char);
		Interactor->RegisterComponent();
		Builder->StationA1_Press->HandleHoverUpdated(true, Interactor, Builder->StationA1_Press->InteractableComponent);
		TestTrue(TEXT("Station detected violation"), Builder->StationA1_Press->HasOrderViolation());
	}
	PC->Server_ResetAllWorldStates();
	if (Builder->StationA1_Press)
	{
		TestEqual(TEXT("Station violation count reset to 0"), Builder->StationA1_Press->GetOrderViolationCount(), 0);
		TestFalse(TEXT("Station violation detected reset to false"), Builder->StationA1_Press->HasOrderViolation());
	}

	return true;
}

// 18. Character Input Binding Deduplication & bInteractionInputBound Fallback Guard Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_InputBindingDeduplicationTest,
	"ExampleInteraction.Level.InputBindingDeduplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_InputBindingDeduplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(
		AEI_LevelCharacter::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Character"), Char)) return false;

	PC->Possess(Char);
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	UEI_InteractorComponent* Interactor = Char->InteractorComponent.Get();
	if (!TestNotNull(TEXT("InteractorComponent"), Interactor)) return false;

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	FEI_InteractionTestHelper::DefaultInteractionKey(Interactor) = Key;

	FEI_InteractionTestHelper::bInteractionInputBound(Interactor) = false;
	Char->OnInteractPressed();
	TestEqual(TEXT("ActiveKeys has 1 key when bInteractionInputBound is false"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).Num(), 1);

	Char->OnInteractReleased();
	TestTrue(TEXT("ActiveKeys is empty after release when bInteractionInputBound is false"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).IsEmpty());

	FEI_InteractionTestHelper::bInteractionInputBound(Interactor) = true;
	Char->OnInteractPressed();
	TestTrue(TEXT("ActiveKeys remains empty because OnInteractPressed early-exited"),
		FEI_InteractionTestHelper::ActiveKeys(Interactor).IsEmpty());

	Char->OnInteractReleased();
	TestTrue(TEXT("TriggeredKeys remains empty because OnInteractReleased early-exited"),
		FEI_InteractionTestHelper::TriggeredKeys(Interactor).IsEmpty());

	return true;
}

// 19. Hold-Type Angle Admission Test (D3 Side-Cone Scenario)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_HoldTypeAngleAdmissionTest,
	"ExampleInteraction.Level.HoldTypeAngleAdmission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_HoldTypeAngleAdmissionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>(
		AEI_LevelInteractableActor::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Actor spawn"), Actor)) return false;

	Actor->InteractableComponent->SetMaxInteractionAngle(45.0f);
	Actor->BindDelegates();

	const FVector SideLocation(100.f, 200.f, 100.f);
	APawn* PawnActor = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PawnActor spawn"), PawnActor)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(PawnActor);
	PawnActor->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();
	PawnActor->SetActorLocation(SideLocation);

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PawnActor);
	PawnActor->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();
	FEI_InteractionTestHelper::HoveringInteractable(Interactor) = Actor->InteractableComponent;

	UEI_InteractionKey* Key = NewObject<UEI_InteractionKey>(Interactor);
	TestFalse(TEXT("Side location is strictly outside 45 deg cone"),
		Actor->InteractableComponent->IsLocationWithinInteractionCone(SideLocation));

	const EEI_InteractionType HoldTypesToTest[] = {
		EEI_InteractionType::EIT_Hold,
		EEI_InteractionType::EIT_PressAndHold,
		EEI_InteractionType::EIT_HoldWithDecay
	};

	for (const EEI_InteractionType Type : HoldTypesToTest)
	{
		FEI_InteractableData Data = Actor->InteractableComponent->GetInteractableData();
		Data.InteractionType = Type;
		Data.InteractionDuration = 3.0f;
		Data.PressInteractionThreshold = 0.3f;
		Data.DelayBetweenInteraction = 0.0f;
		Actor->InteractableComponent->InteractableData = Data;
		Actor->InteractableComponent->SetCurrentPhase(EEI_InteractionPhase::Idle);
		Actor->InteractableComponent->SetCurrentInteractionTime(0.f, nullptr);

		const FEI_InteractionQueryResult SideQuery = Actor->InteractableComponent->QueryCanInteract(Interactor);
		TestFalse(TEXT("QueryCanInteract denies hold-type interaction outside cone"), SideQuery.bCanInteract);
		TestEqual(TEXT("Deny reason matches Outside Interaction Cone"), SideQuery.DenyReasonText.ToString(), TEXT("Outside Interaction Cone"));

		Actor->FloatingStatusText->SetText(FText::FromString(TEXT("等待操作...")));
		Actor->InteractableComponent->UpdateHover(true, Interactor);
		Interactor->InteractionInput(Key, true);

		TestTrue(TEXT("OnInteractionDenied broadcast received via FloatingStatusText"),
			Actor->FloatingStatusText->Text.ToString().Contains(TEXT("Outside Interaction Cone")));
		TestEqual(TEXT("Component phase remains Idle outside cone"),
			Actor->InteractableComponent->GetCurrentPhase(), EEI_InteractionPhase::Idle);
		TestNull(TEXT("ActiveHoldTarget not set outside cone"),
			FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get());
		TestEqual(TEXT("Interaction progress stays 0.0f"),
			Actor->InteractableComponent->GetInteractionTime(), 0.0f);
		TestFalse(TEXT("Interactable not reserved"), Actor->InteractableComponent->IsReserved());

		Interactor->InteractionInput(Key, false);
		Interactor->ResetInteractionInputState();
		Actor->InteractableComponent->UpdateHover(false, Interactor);
	}

	const FVector FrontLocation(150.f, 0.f, 100.f);
	PawnActor->SetActorLocation(FrontLocation);
	TestTrue(TEXT("Front location is inside 45 deg cone"),
		Actor->InteractableComponent->IsLocationWithinInteractionCone(FrontLocation));

	for (const EEI_InteractionType Type : HoldTypesToTest)
	{
		FEI_InteractableData Data = Actor->InteractableComponent->GetInteractableData();
		Data.InteractionType = Type;
		Data.InteractionDuration = 3.0f;
		Data.DelayBetweenInteraction = 0.0f;
		Actor->InteractableComponent->InteractableData = Data;
		Actor->InteractableComponent->SetCurrentPhase(EEI_InteractionPhase::Idle);
		Actor->InteractableComponent->SetCurrentInteractionTime(0.f, nullptr);

		const FEI_InteractionQueryResult FrontQuery = Actor->InteractableComponent->QueryCanInteract(Interactor);
		TestTrue(TEXT("QueryCanInteract permits hold-type interaction inside cone"), FrontQuery.bCanInteract);

		Actor->FloatingStatusText->SetText(FText::FromString(TEXT("等待操作...")));
		Actor->InteractableComponent->UpdateHover(true, Interactor);
		Interactor->InteractionInput(Key, true);

		TestTrue(TEXT("Component transitions out of Idle inside cone"),
			Actor->InteractableComponent->GetCurrentPhase() != EEI_InteractionPhase::Idle);
		TestEqual(TEXT("ActiveHoldTarget set inside cone"),
			FEI_InteractionTestHelper::ActiveHoldTarget(Interactor).Get(), Actor->InteractableComponent.Get());
		TestTrue(TEXT("Interactable reserved inside cone"), Actor->InteractableComponent->IsReserved());

		Interactor->InteractionInput(Key, false);
		Actor->InteractableComponent->ReleaseReservation(Interactor);
		Actor->InteractableComponent->SetCurrentPhase(EEI_InteractionPhase::Idle);
		Actor->InteractableComponent->SetCurrentInteractionTime(0.f, Interactor);
		Interactor->ResetInteractionInputState();
		Actor->InteractableComponent->UpdateHover(false, Interactor);
	}

	return true;
}

// 20. D1 Multi-Tier Shelf Occlusion, CameraProximity Aiming & C1 Alignment Grounding Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_D1_ShelfOcclusionAndSyncTransformTest,
	"ExampleInteraction.Level.D1_ShelfOcclusionAndSyncTransform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_D1_ShelfOcclusionAndSyncTransformTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder spawn"), Builder)) return false;
	Builder->BuildEntireLab();
	ON_SCOPE_EXIT { if (IsValid(Builder)) Builder->ClearBuiltLab(); };

	AEI_LevelInteractableActor* D1Lower = nullptr;
	AEI_LevelInteractableActor* D1Middle = nullptr;
	AEI_LevelInteractableActor* D1Upper = nullptr;

	for (AActor* ArenaActor : Builder->SpawnedArenaActors)
	{
		AEI_LevelInteractableActor* Ped = Cast<AEI_LevelInteractableActor>(ArenaActor);
		if (!Ped) continue;
		const FVector Loc = Ped->GetActorLocation();
		if (FMath::IsNearlyEqual(Loc.X, 1400.0f, 1.0f) && FMath::IsNearlyEqual(Loc.Y, 2300.0f, 1.0f))
		{
			if (FMath::IsNearlyEqual(Loc.Z, 55.0f, 2.0f)) D1Lower = Ped;
			else if (FMath::IsNearlyEqual(Loc.Z, 155.0f, 2.0f)) D1Middle = Ped;
			else if (FMath::IsNearlyEqual(Loc.Z, 255.0f, 2.0f)) D1Upper = Ped;
		}
	}

	if (!TestNotNull(TEXT("D1Lower spawned"), D1Lower) ||
		!TestNotNull(TEXT("D1Middle spawned"), D1Middle) ||
		!TestNotNull(TEXT("D1Upper spawned"), D1Upper))
	{
		return false;
	}

	const FBox BoxLower = D1Lower->BasePedestalMesh->Bounds.GetBox();
	const FBox BoxMiddle = D1Middle->BasePedestalMesh->Bounds.GetBox();
	const FBox BoxUpper = D1Upper->BasePedestalMesh->Bounds.GetBox();

	TestFalse(TEXT("Upper collision box does not intersect Middle"), BoxUpper.Intersect(BoxMiddle));
	TestFalse(TEXT("Upper collision box does not intersect Lower"), BoxUpper.Intersect(BoxLower));
	TestFalse(TEXT("Middle collision box does not intersect Lower"), BoxMiddle.Intersect(BoxLower));

	TestFalse(TEXT("Upper box does not enclose Middle interactable"), BoxUpper.IsInside(D1Middle->InteractableComponent->GetComponentLocation()));
	TestFalse(TEXT("Upper box does not enclose Lower interactable"), BoxUpper.IsInside(D1Lower->InteractableComponent->GetComponentLocation()));
	TestFalse(TEXT("Middle box does not enclose Lower interactable"), BoxMiddle.IsInside(D1Lower->InteractableComponent->GetComponentLocation()));

	TestTrue(TEXT("D1Lower relative offset (+45, 0, 20)"), D1Lower->InteractableComponent->GetRelativeLocation().Equals(FVector(45.0f, 0.0f, 20.0f), 0.1f));
	TestTrue(TEXT("D1Middle relative offset (+45, 0, 20)"), D1Middle->InteractableComponent->GetRelativeLocation().Equals(FVector(45.0f, 0.0f, 20.0f), 0.1f));
	TestTrue(TEXT("D1Upper relative offset (+45, 0, 20)"), D1Upper->InteractableComponent->GetRelativeLocation().Equals(FVector(45.0f, 0.0f, 20.0f), 0.1f));

	APawn* PlayerPawn = World->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("PlayerPawn spawn"), PlayerPawn)) return false;
	USceneComponent* PawnRoot = NewObject<USceneComponent>(PlayerPawn);
	PlayerPawn->SetRootComponent(PawnRoot);
	PawnRoot->RegisterComponent();

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(PlayerPawn);
	PlayerPawn->AddInstanceComponent(Interactor);
	Interactor->DetectionBoxForwardOffset = 130.0f;
	Interactor->DetectionBoxHalfExtent = FVector(110.0f, 110.0f, 120.0f);
	Interactor->bCheckLineOfSight = true;
	Interactor->LineOfSightChannel = ECC_Visibility;
	Interactor->RegisterComponent();
	FEI_InteractionTestHelper::bDetectionActive(Interactor) = true;

	PlayerPawn->SetActorLocation(FVector(1400.0f, 2100.0f, 90.0f));
	PlayerPawn->SetActorRotation(FRotator(0.0f, 90.0f, 0.0f));
	TestTrue(TEXT("Standard viewpoint LoS to D1Lower clear"), Interactor->PerformLineOfSightTrace(D1Lower, D1Lower->InteractableComponent));
	TestTrue(TEXT("Standard viewpoint LoS to D1Middle clear"), Interactor->PerformLineOfSightTrace(D1Middle, D1Middle->InteractableComponent));
	TestTrue(TEXT("Standard viewpoint LoS to D1Upper clear"), Interactor->PerformLineOfSightTrace(D1Upper, D1Upper->InteractableComponent));

	PlayerPawn->SetActorLocation(FVector(1400.0f, 2100.0f, 20.0f));
	TestTrue(TEXT("Low viewpoint LoS to D1Lower clear"), Interactor->PerformLineOfSightTrace(D1Lower, D1Lower->InteractableComponent));
	TestTrue(TEXT("Low viewpoint LoS to D1Middle clear"), Interactor->PerformLineOfSightTrace(D1Middle, D1Middle->InteractableComponent));
	TestTrue(TEXT("Low viewpoint LoS to D1Upper clear"), Interactor->PerformLineOfSightTrace(D1Upper, D1Upper->InteractableComponent));

	PlayerPawn->SetActorLocation(FVector(1400.0f, 2100.0f, 320.0f));
	TestTrue(TEXT("High viewpoint LoS to D1Lower clear"), Interactor->PerformLineOfSightTrace(D1Lower, D1Lower->InteractableComponent));
	TestTrue(TEXT("High viewpoint LoS to D1Middle clear"), Interactor->PerformLineOfSightTrace(D1Middle, D1Middle->InteractableComponent));
	TestTrue(TEXT("High viewpoint LoS to D1Upper clear"), Interactor->PerformLineOfSightTrace(D1Upper, D1Upper->InteractableComponent));

	// Independent targetability in DM_CameraProximity mode (consolidated from EI_ChallengerTests per TEST-P2-01)
	PlayerPawn->SetActorLocation(FVector(1400.0f, 2180.0f, 90.0f));
	Interactor->SetDetectionMode(EEI_DetectionMode::DM_CameraProximity);
	FVector EyeLocation;
	FRotator EyeRotation;
	PlayerPawn->GetActorEyesViewPoint(EyeLocation, EyeRotation);

	PlayerPawn->SetActorRotation((D1Upper->InteractableComponent->GetComponentLocation() - EyeLocation).Rotation());
	TestEqual(TEXT("Aiming at Upper selects D1Upper"), Interactor->SelectHoveringInteractable(), D1Upper->InteractableComponent.Get());

	PlayerPawn->SetActorRotation((D1Middle->InteractableComponent->GetComponentLocation() - EyeLocation).Rotation());
	TestEqual(TEXT("Aiming at Middle selects D1Middle"), Interactor->SelectHoveringInteractable(), D1Middle->InteractableComponent.Get());

	PlayerPawn->SetActorRotation((D1Lower->InteractableComponent->GetComponentLocation() - EyeLocation).Rotation());
	TestEqual(TEXT("Aiming at Lower selects D1Lower"), Interactor->SelectHoveringInteractable(), D1Lower->InteractableComponent.Get());

	// Part B: GetInteractionSyncTransform Forward Fallback & Ground Clamping
	AEI_LevelInteractableActor* StandActor = World->SpawnActor<AEI_LevelInteractableActor>(
		AEI_LevelInteractableActor::StaticClass(),
		FVector(1000.0f, 2000.0f, 45.0f),
		FRotator(0.0f, -90.0f, 0.0f));
	if (!TestNotNull(TEXT("StandActor spawn"), StandActor)) return false;

	StandActor->InteractableComponent->InteractableData.AligningPhaseDuration = 0.8f;
	const FTransform SyncTransform = StandActor->InteractableComponent->GetInteractionSyncTransform();
	const FVector StandLoc = SyncTransform.GetLocation();
	const FRotator StandRot = SyncTransform.GetRotation().Rotator();

	const FVector Forward = StandActor->GetActorForwardVector();
	const FVector CompLoc = StandActor->InteractableComponent->GetComponentLocation();
	TestTrue(TEXT("Stand location matches CompLoc + Forward * 110cm"), StandLoc.Equals(CompLoc + Forward * 110.0f, 0.1f));
	TestTrue(TEXT("Stand rotation faces interactable"), StandRot.Equals((-Forward).Rotation(), 0.1f));
	TestTrue(TEXT("2D distance is 110cm"), FMath::IsNearlyEqual(FVector::Dist2D(StandLoc, CompLoc), 110.0f, 0.1f));
	TestTrue(TEXT("Facing aligns with vector toward interactable"),
		FMath::IsNearlyEqual(FVector::DotProduct(StandRot.Vector().GetSafeNormal2D(), (CompLoc - StandLoc).GetSafeNormal2D()), 1.0f, 0.01f));

	StandActor->InteractableComponent->InteractableData.AligningPhaseDuration = 0.0f;
	TestTrue(TEXT("Returns GetComponentTransform() when AligningPhaseDuration is 0"),
		StandActor->InteractableComponent->GetInteractionSyncTransform().Equals(StandActor->InteractableComponent->GetComponentTransform()));

	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(
		AEI_LevelCharacter::StaticClass(),
		FVector(1000.0f, 1850.0f, 90.0f),
		FRotator(0.0f, 0.0f, 0.0f));
	if (TestNotNull(TEXT("Char spawn"), Char))
	{
		const double FloorZ = 90.0;
		Char->SetActorLocation(FVector(1000.0, 1850.0, FloorZ));

		FTransform ElevatedTargetTransform;
		ElevatedTargetTransform.SetLocation(FVector(1000.0, 1890.0, 165.0));
		ElevatedTargetTransform.SetRotation(FRotator(35.0f, 90.0f, -20.0f).Quaternion());

		Char->StartAligningToTarget(ElevatedTargetTransform, 0.8f);
		for (int32 Step = 1; Step <= 20; ++Step)
		{
			Char->Tick(0.05f);
			TestEqual(TEXT("Character Z strictly preserved at ground level"), static_cast<double>(Char->GetActorLocation().Z), FloorZ);
			TestEqual(TEXT("Character Pitch leveled to 0.0"), static_cast<double>(Char->GetActorRotation().Pitch), 0.0);
			TestEqual(TEXT("Character Roll leveled to 0.0"), static_cast<double>(Char->GetActorRotation().Roll), 0.0);
		}
		TestTrue(TEXT("Character Y approached target Y"), FMath::IsNearlyEqual(static_cast<float>(Char->GetActorLocation().Y), 1890.0f, 5.0f));
		TestTrue(TEXT("Character Yaw approached target Yaw"), FMath::IsNearlyEqual(static_cast<float>(Char->GetActorRotation().Yaw), 90.0f, 5.0f));
	}

	return true;
}

// 21. F1 Bidirectional Persistent Exclusive Occupancy & Prompt Anti-Blink + Font Integrity Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_F1BidirectionalOccupancyAndPromptNoBlinkTest,
	"ExampleInteraction.Level.F1BidirectionalOccupancyAndPromptNoBlink",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_F1BidirectionalOccupancyAndPromptNoBlinkTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World creation"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };
	World->TimeSeconds = 100.0;

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder spawn"), Builder)) return false;
	Builder->BuildEntireLab();
	ON_SCOPE_EXIT { if (IsValid(Builder)) Builder->ClearBuiltLab(); };

	AEI_LevelInteractableActor* F1 = Builder->StationF1_Exclusive;
	if (!TestNotNull(TEXT("StationF1_Exclusive spawned"), F1) || !TestNotNull(TEXT("F1 InteractableComponent"), F1->InteractableComponent.Get())) return false;

	UEI_InteractableComponent* F1Comp = F1->InteractableComponent.Get();
	TestTrue(TEXT("F1 has bPersistOccupancyAfterCommit enabled"), F1Comp->GetPersistOccupancyAfterCommit());
	TestFalse(TEXT("F1 has bAllowConcurrentInteractors disabled"), F1Comp->GetAllowConcurrentInteractors());

	const FVector StandLoc = F1Comp->GetComponentLocation() + F1->GetActorForwardVector() * 100.0f;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AEI_LevelCharacter* LSChar = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), StandLoc, (-F1->GetActorForwardVector()).Rotation(), SpawnParams);
	AEI_LevelCharacter* ClientChar = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), StandLoc, (-F1->GetActorForwardVector()).Rotation(), SpawnParams);
	if (!TestNotNull(TEXT("LSChar"), LSChar) || !TestNotNull(TEXT("ClientChar"), ClientChar)) return false;

	UEI_InteractorComponent* LSInteractor = LSChar->InteractorComponent.Get();
	UEI_InteractorComponent* ClientInteractor = ClientChar->InteractorComponent.Get();

	FEI_InteractionTestHelper::HoveringInteractable(LSInteractor) = F1Comp;
	FEI_InteractionTestHelper::bIsPresentingInteractionPrompt(LSInteractor) = true;
	F1Comp->OnUpdateWidgetInfo.Broadcast(F1Comp);
	TestFalse(TEXT("OnUpdateWidgetInfo during PresentInteractionPrompt must NOT re-arm show timer"),
		World->GetTimerManager().IsTimerActive(FEI_InteractionTestHelper::InteractionPromptShowTimerHandle(LSInteractor)));
	FEI_InteractionTestHelper::bIsPresentingInteractionPrompt(LSInteractor) = false;

	World->TimeSeconds = 100.0;
	ClientInteractor->Server_BeginInteractTarget(F1, F1Comp);
	TestEqual(TEXT("Client reserved F1 on BeginInteract"), F1Comp->GetOccupyingInteractor(), ClientInteractor);
	TestFalse(TEXT("ListenServer cannot interact while Client holds F1"), F1Comp->CanInteract(LSInteractor));

	World->TimeSeconds = 105.5;
	ClientInteractor->Server_InteractTarget(F1, F1Comp, EEI_InteractionTriggerType::EITT_Hold);
	TestEqual(TEXT("Client persists as occupant after commit"), F1Comp->GetOccupyingInteractor(), ClientInteractor);
	TestTrue(TEXT("bHasPersistedCommitOccupancy is true after Client commit"), F1Comp->bHasPersistedCommitOccupancy);

	ClientInteractor->Server_CancelInteractTarget(F1, F1Comp);
	TestEqual(TEXT("Client occupancy lock persists after CancelInteract"), F1Comp->GetOccupyingInteractor(), ClientInteractor);

	World->TimeSeconds = 107.0;
	F1Comp->ResetInteractionCooldown();
	const FEI_InteractionQueryResult LSQueryAfterClient = F1Comp->QueryCanInteract(LSInteractor);
	const FEI_InteractionQueryResult ClientQueryAfterClient = F1Comp->QueryCanInteract(ClientInteractor);
	TestFalse(TEXT("ListenServer cannot re-interact after Client occupied F1"), LSQueryAfterClient.bCanInteract);
	TestEqual(TEXT("ListenServer deny reason is Target Occupied"), LSQueryAfterClient.DenyReasonText.ToString(), TEXT("Target Occupied"));
	TestFalse(TEXT("Client also cannot re-interact while F1 persisted-locked"), ClientQueryAfterClient.bCanInteract);
	TestEqual(TEXT("Client deny reason is Target Occupied"), ClientQueryAfterClient.DenyReasonText.ToString(), TEXT("Target Occupied"));

	F1Comp->ClearPersistedOccupancy();
	TestNull(TEXT("F1 occupant cleared after ClearPersistedOccupancy"), F1Comp->GetOccupyingInteractor());
	TestFalse(TEXT("bHasPersistedCommitOccupancy cleared"), F1Comp->bHasPersistedCommitOccupancy);
	TestTrue(TEXT("ListenServer can interact after unlock"), F1Comp->CanInteract(LSInteractor));

	World->TimeSeconds = 110.0;
	LSInteractor->Server_BeginInteractTarget(F1, F1Comp);
	World->TimeSeconds = 115.5;
	LSInteractor->Server_InteractTarget(F1, F1Comp, EEI_InteractionTriggerType::EITT_Hold);
	LSInteractor->Server_CancelInteractTarget(F1, F1Comp);
	World->TimeSeconds = 117.0;
	F1Comp->ResetInteractionCooldown();

	const FEI_InteractionQueryResult ClientQueryAfterLS = F1Comp->QueryCanInteract(ClientInteractor);
	const FEI_InteractionQueryResult LSQueryAfterLS = F1Comp->QueryCanInteract(LSInteractor);
	TestFalse(TEXT("Client cannot interact after ListenServer occupied F1"), ClientQueryAfterLS.bCanInteract);
	TestEqual(TEXT("Client deny reason is Target Occupied"), ClientQueryAfterLS.DenyReasonText.ToString(), TEXT("Target Occupied"));
	TestFalse(TEXT("ListenServer cannot re-interact while F1 persisted-locked"), LSQueryAfterLS.bCanInteract);

	UFont* ChineseFont = FEI_LevelFontUtils::GetChineseFont();
	if (TestNotNull(TEXT("GetChineseFont returns valid UFont"), ChineseFont))
	{
		TestEqual(TEXT("ChineseFont is Runtime font"), ChineseFont->FontCacheType, EFontCacheType::Runtime);
		const FCompositeFont& Composite = ChineseFont->GetInternalCompositeFont();
		TestTrue(TEXT("ChineseFont has DefaultTypeface entries"), Composite.DefaultTypeface.Fonts.Num() > 0);
		if (Composite.DefaultTypeface.Fonts.Num() > 0)
		{
			TestNotNull(TEXT("ChineseFont DefaultTypeface has valid UFontFace asset"),
				Composite.DefaultTypeface.Fonts[0].Font.GetFontFaceAsset());
		}
	}

	return true;
}

// 22. Level Fixes Regression: ControlCenter Non-Self-Canceling (LVL-P0-01),
//     QTE Failure Never Turns Green (LVL-P1-04), QTE Destroy Restores TimeDilation (LVL-P1-05)
//     & ManagedRivalBotPC Zero Leak (LVL-P1-03)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ControlCenterAndQTEFailureRegressionTest,
	"ExampleInteraction.Level.ControlCenterNoSelfCancelAndQTEFailGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ControlCenterAndQTEFailureRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PC"), PC)) return false;
	World->AddController(PC); // Bare UWorld (bActorsInitialized==false) needs AddController for UUserWidget::GetOwningPlayer

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Char"), Char)) return false;

	PC->Possess(Char);
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	UEI_LevelControlCenterWidget* CC = CreateWidget<UEI_LevelControlCenterWidget>(PC, UEI_LevelControlCenterWidget::StaticClass());
	if (!TestNotNull(TEXT("ControlCenterWidget"), CC)) return false;
	PC->SetControlCenterWidget(CC);

	// 1. LVL-P0-01: ControlCenter tag toggle on ListenServer must NOT self-cancel
	TestFalse(TEXT("Clearance tag initially absent"), Char->HasMatchingGameplayTag(EI_LevelTags::Ability_Clearance_Level3));
	TestFalse(TEXT("Tool tag initially absent"), Char->HasMatchingGameplayTag(EI_LevelTags::State_Equipped_Tool));

	CC->ToggleClearanceAndToolTags();
	TestTrue(TEXT("Clearance tag added after 1 click (not self-canceled)"), Char->HasMatchingGameplayTag(EI_LevelTags::Ability_Clearance_Level3));
	TestTrue(TEXT("Tool tag added after 1 click (not self-canceled)"), Char->HasMatchingGameplayTag(EI_LevelTags::State_Equipped_Tool));

	CC->ToggleClearanceAndToolTags();
	TestFalse(TEXT("Clearance tag removed after 2nd click"), Char->HasMatchingGameplayTag(EI_LevelTags::Ability_Clearance_Level3));
	TestFalse(TEXT("Tool tag removed after 2nd click"), Char->HasMatchingGameplayTag(EI_LevelTags::State_Equipped_Tool));

	CC->ToggleStunnedBlockTag();
	TestTrue(TEXT("Stunned tag added after 1 click"), Char->HasMatchingGameplayTag(EI_LevelTags::Status_Debuff_Stunned));
	CC->ToggleStunnedBlockTag();
	TestFalse(TEXT("Stunned tag removed after 2nd click"), Char->HasMatchingGameplayTag(EI_LevelTags::Status_Debuff_Stunned));

	// 2. LVL-P1-04: QTE TimedFail and MashFail must NOT mark station as verified pass (green)
	AEI_LevelInteractableActor* QTEStation = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("QTEStation"), QTEStation)) return false;
	QTEStation->SetupAsTimedWindow(2.0f, 0.4f, 0.85f, 0.6f, 0.7f, 0.5f);
	QTEStation->BindDelegates();

	QTEStation->InteractableComponent->Interact(Char->InteractorComponent, false, EEI_InteractionTriggerType::EITT_TimedFail);
	TestFalse(TEXT("EITT_TimedFail must NOT mark station IsVerifiedPass=true"), QTEStation->IsVerifiedPass());

	QTEStation->InteractableComponent->Interact(Char->InteractorComponent, false, EEI_InteractionTriggerType::EITT_MashFail);
	TestFalse(TEXT("EITT_MashFail must NOT mark station IsVerifiedPass=true"), QTEStation->IsVerifiedPass());

	QTEStation->InteractableComponent->Interact(Char->InteractorComponent, false, EEI_InteractionTriggerType::EITT_TimedSuccess);
	TestTrue(TEXT("EITT_TimedSuccess marks station IsVerifiedPass=true"), QTEStation->IsVerifiedPass());

	// 3. LVL-P1-05: Destroying station mid-BulletTime QTE restores global TimeDilation to 1.0x
	QTEStation->Multicast_StartNotifyQTE_Implementation(true, 2.0f);
	TestTrue(TEXT("BulletTime QTE applied 0.25x dilation"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 0.25f, 0.01f));
	QTEStation->Destroy();
	TestTrue(TEXT("Destroying QTE station mid-window restores TimeDilation to 1.0x"),
		FMath::IsNearlyEqual(UGameplayStatics::GetGlobalTimeDilation(World), 1.0f, 0.01f));

	// 4. LVL-P1-03: Repeated ArenaBuilder bot spawn + clear cycles must not leak PlayerControllers
	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("Builder"), Builder)) return false;
	const int32 BasePCCount = World->GetNumPlayerControllers();
	for (int32 Cycle = 0; Cycle < 3; ++Cycle)
	{
		Builder->EnsureRivalBotSpawned();
		Builder->ClearBuiltLab();
	}
	TestEqual(TEXT("No PlayerController leaked across RivalBot spawn/clear cycles"),
		World->GetNumPlayerControllers(), BasePCCount);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
