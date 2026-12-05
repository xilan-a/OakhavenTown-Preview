// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"
#include "Tests/NetTestHelpers.h"
#include "Types/EI_InteractableData.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Net_ValidOption, "Interaction.Action.NetValidOption");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EI_Net_ForgedOption, "Interaction.Action.NetForgedOption");

namespace
{
	struct FEI_RealNetClientRig
	{
		APawn* ServerPawn = nullptr;
		UEI_InteractorComponent* ServerInteractor = nullptr;
		APawn* ClientPawn = nullptr;
		UEI_InteractorComponent* ClientInteractor = nullptr;
	};

	bool SpawnReplicatedClientRig(
		UE::Net::FTestWorlds& TestWorlds,
		int32 ClientIndex,
		const FVector& SpawnLocation,
		FEI_RealNetClientRig& OutRig)
	{
		UWorld* ServerWorld = TestWorlds.Server.GetWorld();
		APlayerController* ServerPC = TestWorlds.GetServerPlayerControllerOfClient(ClientIndex);
		if (!ServerWorld || !ServerPC) return false;

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APawn* ServerPawn = ServerWorld->SpawnActor<APawn>(APawn::StaticClass(), SpawnLocation, FRotator::ZeroRotator, Params);
		if (!ServerPawn) return false;
		ServerPawn->SetReplicates(true);
		ServerPawn->SetReplicateMovement(true);
		ServerPC->Possess(ServerPawn);

		UEI_InteractorComponent* ServerInteractor = NewObject<UEI_InteractorComponent>(ServerPawn);
		if (!ServerInteractor) return false;
		ServerInteractor->SetIsReplicated(true);
		ServerInteractor->bCheckLineOfSight = false;
		ServerPawn->AddInstanceComponent(ServerInteractor);
		ServerInteractor->RegisterComponent();

		OutRig.ServerPawn = ServerPawn;
		OutRig.ServerInteractor = ServerInteractor;
		return true;
	}

	bool ResolveReplicatedClientRig(
		UE::Net::FTestWorlds& TestWorlds,
		int32 ClientIndex,
		FEI_RealNetClientRig& InOutRig)
	{
		InOutRig.ClientPawn = TestWorlds.FindReplicatedObjectOnClient<APawn>(InOutRig.ServerPawn, ClientIndex);
		if (!InOutRig.ClientPawn) return false;
		InOutRig.ClientInteractor = InOutRig.ClientPawn->FindComponentByClass<UEI_InteractorComponent>();
		if (!InOutRig.ClientInteractor) return false;
		InOutRig.ClientInteractor->bCheckLineOfSight = false;
		return true;
	}
}

// =============================================================================
// Real Multiplayer Test 1: Owning Client Rejection, Non-Owner Isolation & Cooldown Preservation
// (Moved from EI_InteractionTests.cpp under #if WITH_EDITOR per TEST-P0-01 & TEST-P2-04)
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_RealClientRejectionTest,
	"ExampleInteraction.Network.RealClientRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_RealClientRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	using namespace UE::Net;

	FTestWorlds TestWorlds(TEXT("/Engine/Maps/Entry?listen?Game=/Script/Engine.GameMode"));
	TestWorlds.SetTickInSeconds(0.0166f);

	if (!TestTrue(TEXT("Owning client should connect"), TestWorlds.CreateAndConnectClient())) return false;
	if (!TestTrue(TEXT("Non-owner client should connect"), TestWorlds.CreateAndConnectClient())) return false;

	UWorld* ServerWorld = TestWorlds.Server.GetWorld();
	if (!TestNotNull(TEXT("Server world"), ServerWorld)) return false;

	FEI_RealNetClientRig OwningRig;
	if (!TestTrue(TEXT("Spawn owning client rig"), SpawnReplicatedClientRig(TestWorlds, 0, FVector::ZeroVector, OwningRig))) return false;

	AActor* ServerInteractableActor = ServerWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Server interactable actor"), ServerInteractableActor)) return false;
	ServerInteractableActor->SetReplicates(true);
	ServerInteractableActor->SetReplicateMovement(true);

	UEI_InteractableComponent* ServerInteractable = NewObject<UEI_InteractableComponent>(ServerInteractableActor, TEXT("EI_TestInteractable"));
	if (!TestNotNull(TEXT("Server interactable component"), ServerInteractable)) return false;
	ServerInteractable->SetIsReplicated(true);
	ServerInteractableActor->AddInstanceComponent(ServerInteractable);
	ServerInteractableActor->SetRootComponent(ServerInteractable);
	ServerInteractable->RegisterComponent();

	ServerInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	ServerInteractable->InteractableData.DelayBetweenInteraction = 3.0f;
	ServerInteractable->OnReplicated_InteractableData();
	ServerInteractableActor->SetActorLocation(FVector::ZeroVector);

	TestWorlds.TickAll(60);

	if (!TestTrue(TEXT("Resolve owning client rig"), ResolveReplicatedClientRig(TestWorlds, 0, OwningRig))) return false;
	APawn* NonOwnerClientPawn = TestWorlds.FindReplicatedObjectOnClient<APawn>(OwningRig.ServerPawn, 1);
	AActor* OwningClientInteractableActor = TestWorlds.FindReplicatedObjectOnClient<AActor>(ServerInteractableActor, 0);
	AActor* NonOwnerClientInteractableActor = TestWorlds.FindReplicatedObjectOnClient<AActor>(ServerInteractableActor, 1);
	if (!TestNotNull(TEXT("Non-owner client pawn"), NonOwnerClientPawn) ||
		!TestNotNull(TEXT("Owning client interactable actor"), OwningClientInteractableActor) ||
		!TestNotNull(TEXT("Non-owner client interactable actor"), NonOwnerClientInteractableActor))
	{
		return false;
	}

	UEI_InteractableComponent* OwningClientInteractable = OwningClientInteractableActor->FindComponentByClass<UEI_InteractableComponent>();
	UEI_InteractableComponent* NonOwnerClientInteractable = NonOwnerClientInteractableActor->FindComponentByClass<UEI_InteractableComponent>();
	if (!TestNotNull(TEXT("Owning client interactable"), OwningClientInteractable) ||
		!TestNotNull(TEXT("Non-owner client interactable"), NonOwnerClientInteractable))
	{
		return false;
	}

	UEI_TestInteractionListener* OwnerValidationListener = NewObject<UEI_TestInteractionListener>(TestWorlds.Clients[0].GetWorld());
	UEI_TestPredictionObject* OwnerPrediction = NewObject<UEI_TestPredictionObject>(TestWorlds.Clients[0].GetWorld());
	UEI_TestValidationReasonListener* OwnerReasonListener = NewObject<UEI_TestValidationReasonListener>(TestWorlds.Clients[0].GetWorld());
	UEI_TestValidationReasonListener* NonOwnerReasonListener = NewObject<UEI_TestValidationReasonListener>(TestWorlds.Clients[1].GetWorld());
	UEI_TestInteractionListener* ServerInteractionListener = NewObject<UEI_TestInteractionListener>(ServerWorld);
	UEI_TestInteractionListener* OwnerBusinessListener = NewObject<UEI_TestInteractionListener>(TestWorlds.Clients[0].GetWorld());
	UEI_TestInteractionListener* OwnerPredictionVisualListener = NewObject<UEI_TestInteractionListener>(TestWorlds.Clients[0].GetWorld());

	OwningRig.ClientInteractor->OnInteractionValidated.AddUniqueDynamic(OwnerValidationListener, &UEI_TestInteractionListener::OnValidatedCallback);
	OwningRig.ClientInteractor->OnInteractionValidated.AddUniqueDynamic(OwnerPrediction, &UEI_TestPredictionObject::OnValidatedCallback);
	OwningRig.ClientInteractor->OnInteractionValidatedWithReason.AddUniqueDynamic(OwnerReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);
	ServerInteractable->OnInteract.AddDynamic(ServerInteractionListener, &UEI_TestInteractionListener::OnInteractCallback);
	OwningClientInteractable->OnInteract.AddDynamic(OwnerBusinessListener, &UEI_TestInteractionListener::OnInteractCallback);
	OwningClientInteractable->OnPredictedInteract.AddDynamic(OwnerPredictionVisualListener, &UEI_TestInteractionListener::OnInteractCallback);

	if (UEI_InteractorComponent* NonOwnerInteractor = NonOwnerClientPawn->FindComponentByClass<UEI_InteractorComponent>())
	{
		NonOwnerInteractor->OnInteractionValidatedWithReason.AddUniqueDynamic(NonOwnerReasonListener, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);
	}

	// Phase 1: Real owning client distance rejection, isolated to owning client only
	ServerInteractableActor->SetActorLocation(FVector(10000.f, 0.f, 0.f));
	TestWorlds.TickAll(10);
	FEI_InteractionTestHelper::HoveringInteractable(OwningRig.ClientInteractor) = OwningClientInteractable;
	OwnerPrediction->AddPrediction();

	OwningRig.ClientInteractor->InteractionInput(nullptr, true);
	OwningRig.ClientInteractor->InteractionInput(nullptr, false);

	const bool bDistanceRejectionReceived = TestWorlds.TickAllUntil([OwnerReasonListener]()
	{
		return OwnerReasonListener->bCalled;
	}, 0.0166f, 120);

	TestTrue(TEXT("Owning client receives distance rejection"), bDistanceRejectionReceived);
	TestEqual(TEXT("Server interact not executed under distance rejection"), ServerInteractionListener->ServerCount, 0);
	TestEqual(TEXT("Owning client business OnInteract not executed"), OwnerBusinessListener->LocalCount + OwnerBusinessListener->ServerCount, 0);
	TestEqual(TEXT("Owning client prediction visual fired"), OwnerPredictionVisualListener->LocalCount, 1);
	TestTrue(TEXT("OnInteractionValidated called"), OwnerValidationListener->bValidatedCalled);
	TestFalse(TEXT("OnInteractionValidated success is false"), OwnerValidationListener->bValidatedSuccess);
	TestFalse(TEXT("OnInteractionValidatedWithReason accepted is false"), OwnerReasonListener->bAccepted);
	TestTrue(TEXT("FailureReason contains Distance Validation Failed"), OwnerReasonListener->Reason.Contains(TEXT("Distance Validation Failed")));
	TestTrue(TEXT("Owning client cooldown reset under distance rejection"), OwningClientInteractable->CanInteract(OwningRig.ClientInteractor));
	TestFalse(TEXT("Pending prediction cleared"), OwnerPrediction->bHasPendingPrediction);
	TestFalse(TEXT("Non-owner client does not receive owning-client rejection"), NonOwnerReasonListener->bCalled);

	// Phase 2: Server enters Cooldown -> replicates to client (CORE-P1-18) -> client bypasses local gate via RPC -> rejected with Cooldown Active and client cooldown preserved
	OwnerValidationListener->bValidatedCalled = false;
	OwnerValidationListener->bValidatedSuccess = false;
	OwnerReasonListener->bCalled = false;
	OwnerReasonListener->bAccepted = false;
	OwnerReasonListener->Reason.Reset();
	NonOwnerReasonListener->bCalled = false;
	ServerInteractionListener->ServerCount = 0;

	ServerInteractableActor->SetActorLocation(FVector::ZeroVector);
	ServerInteractable->ResetInteractionCooldown();
	TestTrue(TEXT("Server cooldown setup commits"), ServerInteractable->CommitInteraction(OwningRig.ServerInteractor));

	const bool bCooldownReplicated = TestWorlds.TickAllUntil([OwningClientInteractable]()
	{
		return OwningClientInteractable->GetCurrentPhase() == EEI_InteractionPhase::Cooldown &&
			OwningClientInteractable->GetRemainingCooldown() > 0.f;
	}, 0.0166f, 120);
	TestTrue(TEXT("Server cooldown phase & ServerCooldownEndTime replicated to owning client"), bCooldownReplicated);

	OwnerPrediction->AddPrediction();
	OwningRig.ClientInteractor->RequestInteractTarget(OwningClientInteractable, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());

	const bool bCooldownRejectionReceived = TestWorlds.TickAllUntil([OwnerReasonListener]()
	{
		return OwnerReasonListener->bCalled;
	}, 0.0166f, 120);

	TestTrue(TEXT("Owning client receives server cooldown rejection"), bCooldownRejectionReceived);
	TestEqual(TEXT("Server interact not executed during cooldown"), ServerInteractionListener->ServerCount, 0);
	TestTrue(TEXT("OnInteractionValidated called"), OwnerValidationListener->bValidatedCalled);
	TestFalse(TEXT("OnInteractionValidated success is false"), OwnerValidationListener->bValidatedSuccess);
	TestFalse(TEXT("OnInteractionValidatedWithReason accepted is false"), OwnerReasonListener->bAccepted);
	TestTrue(TEXT("FailureReason contains Cooldown Active"), OwnerReasonListener->Reason.Contains(TEXT("Cooldown Active")));
	TestFalse(TEXT("Owning client cooldown is preserved (not cleared by rollback)"), OwningClientInteractable->CanInteract(OwningRig.ClientInteractor));
	TestTrue(TEXT("Owning client GetRemainingCooldown remains > 0"), OwningClientInteractable->GetRemainingCooldown() > 0.f);
	TestFalse(TEXT("Pending prediction cleared"), OwnerPrediction->bHasPendingPrediction);
	TestFalse(TEXT("Non-owner client does not receive rejection"), NonOwnerReasonListener->bCalled);

	return true;
}

// =============================================================================
// Real Multiplayer Test 2: Anti-Cheat Server Validation Suite (TEST-P1-02)
// Covers CORE-P0-04 (Completing anti-replay), CORE-P0-05 (null Interactable bypass),
// and CORE-P0-06 (forged ActionOptionTag & forged Failure trigger).
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_RealMultiClientAntiCheatTest,
	"ExampleInteraction.Network.RealMultiClientAntiCheat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_RealMultiClientAntiCheatTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	using namespace UE::Net;

	const FGameplayTag ValidOptTag = TAG_EI_Net_ValidOption.GetTag();
	const FGameplayTag ForgedOptTag = TAG_EI_Net_ForgedOption.GetTag();
	if (!TestTrue(TEXT("Native net tags valid"), ValidOptTag.IsValid() && ForgedOptTag.IsValid())) return false;

	FTestWorlds TestWorlds(TEXT("/Engine/Maps/Entry?listen?Game=/Script/Engine.GameMode"));
	TestWorlds.SetTickInSeconds(0.0166f);

	if (!TestTrue(TEXT("Client 0 connected"), TestWorlds.CreateAndConnectClient())) return false;
	if (!TestTrue(TEXT("Client 1 connected"), TestWorlds.CreateAndConnectClient())) return false;

	UWorld* ServerWorld = TestWorlds.Server.GetWorld();
	if (!TestNotNull(TEXT("Server world"), ServerWorld)) return false;

	FEI_RealNetClientRig Client0Rig;
	FEI_RealNetClientRig Client1Rig;
	if (!TestTrue(TEXT("Spawn Client 0 rig"), SpawnReplicatedClientRig(TestWorlds, 0, FVector::ZeroVector, Client0Rig))) return false;
	if (!TestTrue(TEXT("Spawn Client 1 rig"), SpawnReplicatedClientRig(TestWorlds, 1, FVector(30.f, 0.f, 0.f), Client1Rig))) return false;

	AActor* ServerTargetActor = ServerWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("ServerTargetActor"), ServerTargetActor)) return false;
	ServerTargetActor->SetReplicates(true);
	ServerTargetActor->SetReplicateMovement(true);

	UEI_InteractableComponent* ServerComp = NewObject<UEI_InteractableComponent>(ServerTargetActor, TEXT("EI_AntiCheatTarget"));
	if (!TestNotNull(TEXT("ServerComp"), ServerComp)) return false;
	ServerComp->SetIsReplicated(true);
	ServerTargetActor->AddInstanceComponent(ServerComp);
	ServerTargetActor->SetRootComponent(ServerComp);
	ServerComp->RegisterComponent();
	ServerTargetActor->SetActorLocation(FVector(50.f, 0.f, 0.f));

	FEI_InteractableData Data;
	Data.InteractionType = EEI_InteractionType::EIT_Press;
	Data.CompletionPhaseDuration = 1.0f;
	Data.DelayBetweenInteraction = 0.0f;
	FEI_InteractionOption ValidOpt;
	ValidOpt.OptionTag = ValidOptTag;
	ValidOpt.InteractionType = EEI_InteractionType::EIT_Press;
	Data.InteractionOptions.Add(ValidOpt);
	ServerComp->SetInteractableData(Data);

	TestWorlds.TickAll(60);

	if (!TestTrue(TEXT("Resolve Client 0 rig"), ResolveReplicatedClientRig(TestWorlds, 0, Client0Rig))) return false;
	if (!TestTrue(TEXT("Resolve Client 1 rig"), ResolveReplicatedClientRig(TestWorlds, 1, Client1Rig))) return false;

	AActor* Client0TargetActor = TestWorlds.FindReplicatedObjectOnClient<AActor>(ServerTargetActor, 0);
	if (!TestNotNull(TEXT("Client0TargetActor"), Client0TargetActor)) return false;
	UEI_InteractableComponent* Client0Comp = Client0TargetActor->FindComponentByClass<UEI_InteractableComponent>();
	if (!TestNotNull(TEXT("Client0Comp"), Client0Comp)) return false;

	UEI_TestInteractionListener* ServerListener = NewObject<UEI_TestInteractionListener>(ServerWorld);
	UEI_TestFailListener* ServerFailListener = NewObject<UEI_TestFailListener>(ServerWorld);
	UEI_TestValidationReasonListener* Client0Reason = NewObject<UEI_TestValidationReasonListener>(TestWorlds.Clients[0].GetWorld());
	ServerComp->OnInteract.AddDynamic(ServerListener, &UEI_TestInteractionListener::OnInteractCallback);
	ServerComp->OnInteractionFailed.AddDynamic(ServerFailListener, &UEI_TestFailListener::OnComponentFailed);
	Client0Rig.ClientInteractor->OnInteractionValidatedWithReason.AddDynamic(Client0Reason, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	// Case A (CORE-P0-05): Forged Interactable=nullptr on actor owning real UEI_InteractableComponent
	Client0Reason->bCalled = false;
	Client0Reason->Reason.Reset();
	Client0Rig.ClientInteractor->Server_InteractTarget(Client0TargetActor, nullptr, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());
	const bool bNullCompRejected = TestWorlds.TickAllUntil([Client0Reason]() { return Client0Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-05: Client received null-component rejection"), bNullCompRejected);
	TestFalse(TEXT("CORE-P0-05: Null-component bypass rejected"), Client0Reason->bAccepted);
	TestTrue(TEXT("CORE-P0-05: Reason is Interactable Component Required"), Client0Reason->Reason.Contains(TEXT("Interactable Component Required")));
	TestEqual(TEXT("CORE-P0-05: ServerCount stays 0"), ServerListener->ServerCount, 0);

	// Case B (CORE-P0-06): Forged ActionOptionTag rejected
	Client0Reason->bCalled = false;
	Client0Reason->Reason.Reset();
	Client0Rig.ClientInteractor->RequestInteractTarget(Client0Comp, EEI_InteractionTriggerType::EITT_Press, ForgedOptTag);
	const bool bForgedTagRejected = TestWorlds.TickAllUntil([Client0Reason]() { return Client0Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-06: Client received forged tag rejection"), bForgedTagRejected);
	TestFalse(TEXT("CORE-P0-06: Forged ActionOptionTag rejected"), Client0Reason->bAccepted);
	TestTrue(TEXT("CORE-P0-06: Reason is Invalid Action Option Tag"), Client0Reason->Reason.Contains(TEXT("Invalid Action Option Tag")));
	TestEqual(TEXT("CORE-P0-06: ServerCount stays 0"), ServerListener->ServerCount, 0);

	// Case C (CORE-P0-06): Forged EITT_TimedFail without active hold/QTE session rejected
	FEI_InteractableData TimedData = Data;
	TimedData.InteractionType = EEI_InteractionType::EIT_TimedWindow;
	TimedData.InteractionDuration = 2.0f;
	ServerComp->SetInteractableData(TimedData);
	TestWorlds.TickAll(15);

	Client0Reason->bCalled = false;
	Client0Reason->Reason.Reset();
	Client0Rig.ClientInteractor->RequestInteractTarget(Client0Comp, EEI_InteractionTriggerType::EITT_TimedFail, FGameplayTag());
	const bool bForgedFailRejected = TestWorlds.TickAllUntil([Client0Reason]() { return Client0Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-06: Client received forged fail rejection"), bForgedFailRejected);
	TestFalse(TEXT("CORE-P0-06: Uninitiated EITT_TimedFail rejected"), Client0Reason->bAccepted);
	TestTrue(TEXT("CORE-P0-06: Reason is Invalid Failure State"), Client0Reason->Reason.Contains(TEXT("Invalid Failure State")));
	TestEqual(TEXT("CORE-P0-06: Server OnInteractionFailed count stays 0"), ServerFailListener->ComponentFailCount, 0);

	// Case D (CORE-P0-04): Completing phase anti-replay prevents double reward submission
	ServerComp->SetInteractableData(Data);
	TestWorlds.TickAll(15);

	Client0Reason->bCalled = false;
	Client0Reason->bAccepted = false;
	Client0Rig.ClientInteractor->RequestInteractTarget(Client0Comp, EEI_InteractionTriggerType::EITT_Press, ValidOptTag);
	const bool bFirstAccepted = TestWorlds.TickAllUntil([Client0Reason]() { return Client0Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-04: First press processed"), bFirstAccepted);
	TestTrue(TEXT("CORE-P0-04: First press accepted"), Client0Reason->bAccepted);
	TestEqual(TEXT("CORE-P0-04: Server executed exactly once"), ServerListener->ServerCount, 1);
	TestEqual(TEXT("CORE-P0-04: Server entered Completing phase"), ServerComp->GetCurrentPhase(), EEI_InteractionPhase::Completing);

	// Immediately replay a second RPC while ServerComp is still in Completing
	Client0Reason->bCalled = false;
	Client0Reason->bAccepted = true;
	Client0Rig.ClientInteractor->RequestInteractTarget(Client0Comp, EEI_InteractionTriggerType::EITT_Press, ValidOptTag);
	const bool bReplayResponded = TestWorlds.TickAllUntil([Client0Reason]() { return Client0Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-04: Replay received server response"), bReplayResponded);
	TestFalse(TEXT("CORE-P0-04: Replay during Completing phase strictly rejected"), Client0Reason->bAccepted);
	TestEqual(TEXT("CORE-P0-04: ServerCount stays 1 (zero reward duplication)"), ServerListener->ServerCount, 1);

	return true;
}

// =============================================================================
// Real Multiplayer Test 3: Activation (CORE-P0-09), Exclusive Occupancy (CORE-P0-11)
//                          & Cooldown Replication (CORE-P1-18) Across 1 Server + 2 Clients
// =============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExampleInteraction_Network_RealMultiClientSyncTest,
	"ExampleInteraction.Network.RealMultiClientOccupancyActivationAndCooldownSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FExampleInteraction_Network_RealMultiClientSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	using namespace UE::Net;

	FTestWorlds TestWorlds(TEXT("/Engine/Maps/Entry?listen?Game=/Script/Engine.GameMode"));
	TestWorlds.SetTickInSeconds(0.0166f);

	if (!TestTrue(TEXT("Client 0 connected"), TestWorlds.CreateAndConnectClient())) return false;
	if (!TestTrue(TEXT("Client 1 connected"), TestWorlds.CreateAndConnectClient())) return false;

	UWorld* ServerWorld = TestWorlds.Server.GetWorld();
	if (!TestNotNull(TEXT("Server world"), ServerWorld)) return false;

	FEI_RealNetClientRig Client0Rig;
	FEI_RealNetClientRig Client1Rig;
	if (!TestTrue(TEXT("Spawn Client 0 rig"), SpawnReplicatedClientRig(TestWorlds, 0, FVector::ZeroVector, Client0Rig))) return false;
	if (!TestTrue(TEXT("Spawn Client 1 rig"), SpawnReplicatedClientRig(TestWorlds, 1, FVector(30.f, 0.f, 0.f), Client1Rig))) return false;

	AActor* ServerTargetActor = ServerWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("ServerTargetActor"), ServerTargetActor)) return false;
	ServerTargetActor->SetReplicates(true);
	ServerTargetActor->SetReplicateMovement(true);

	UEI_InteractableComponent* ServerComp = NewObject<UEI_InteractableComponent>(ServerTargetActor, TEXT("EI_SyncTarget"));
	if (!TestNotNull(TEXT("ServerComp"), ServerComp)) return false;
	ServerComp->SetIsReplicated(true);
	FEI_InteractionTestHelper::bStartWithInteractionActive(ServerComp) = false;
	ServerTargetActor->AddInstanceComponent(ServerComp);
	ServerTargetActor->SetRootComponent(ServerComp);
	ServerComp->RegisterComponent();
	ServerTargetActor->SetActorLocation(FVector(50.f, 0.f, 0.f));

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 2.0f;
	HoldData.DelayBetweenInteraction = 0.0f;
	ServerComp->SetInteractableData(HoldData);
	ServerComp->SetAllowConcurrentInteractors(false);

	TestFalse(TEXT("CORE-P0-09: ServerComp starts inactive"), ServerComp->IsInteractionActive());

	TestWorlds.TickAll(60);

	if (!TestTrue(TEXT("Resolve Client 0 rig"), ResolveReplicatedClientRig(TestWorlds, 0, Client0Rig))) return false;
	if (!TestTrue(TEXT("Resolve Client 1 rig"), ResolveReplicatedClientRig(TestWorlds, 1, Client1Rig))) return false;

	AActor* Client0Actor = TestWorlds.FindReplicatedObjectOnClient<AActor>(ServerTargetActor, 0);
	AActor* Client1Actor = TestWorlds.FindReplicatedObjectOnClient<AActor>(ServerTargetActor, 1);
	if (!TestNotNull(TEXT("Client0Actor"), Client0Actor) || !TestNotNull(TEXT("Client1Actor"), Client1Actor)) return false;

	UEI_InteractableComponent* Client0Comp = Client0Actor->FindComponentByClass<UEI_InteractableComponent>();
	UEI_InteractableComponent* Client1Comp = Client1Actor->FindComponentByClass<UEI_InteractableComponent>();
	if (!TestNotNull(TEXT("Client0Comp"), Client0Comp) || !TestNotNull(TEXT("Client1Comp"), Client1Comp)) return false;

	// Case A (CORE-P0-09): bStartWithInteractionActive=false replicates inactive, then authority activation enables prompt locally on both clients
	TestFalse(TEXT("CORE-P0-09: Client 0 sees inactive initially"), Client0Comp->IsInteractionActive());
	TestFalse(TEXT("CORE-P0-09: Client 1 sees inactive initially"), Client1Comp->IsInteractionActive());
	TestFalse(TEXT("CORE-P0-09: Client 0 prompt disabled initially"), Client0Comp->IsInteractionPromptLocallyEnabled());

	ServerComp->SetInteractionActiveAuthority(true);
	const bool bActivationSynced = TestWorlds.TickAllUntil([Client0Comp, Client1Comp]()
	{
		return Client0Comp->IsInteractionActive() && Client0Comp->IsInteractionPromptLocallyEnabled() &&
			Client1Comp->IsInteractionActive() && Client1Comp->IsInteractionPromptLocallyEnabled();
	}, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-09: SetInteractionActiveAuthority(true) replicates active & local prompt enablement to both clients"), bActivationSynced);

	// Case B (CORE-P0-11): Client 0 begins Hold -> bIsExclusivelyOccupied replicates to Client 1 -> Client 1 rejected -> Client 0 cancels -> Client 1 unlocked
	UEI_TestValidationReasonListener* Client1Reason = NewObject<UEI_TestValidationReasonListener>(TestWorlds.Clients[1].GetWorld());
	Client1Rig.ClientInteractor->OnInteractionValidatedWithReason.AddDynamic(Client1Reason, &UEI_TestValidationReasonListener::OnValidatedWithReasonCallback);

	Client0Rig.ClientInteractor->RequestBeginInteractTarget(Client0Comp);
	const bool bOccupiedSyncedToClient1 = TestWorlds.TickAllUntil([Client1Comp, &Client1Rig]()
	{
		return Client1Comp->bIsExclusivelyOccupied &&
			Client1Comp->IsOccupiedByOther(Client1Rig.ClientInteractor) &&
			!Client1Comp->CanInteract(Client1Rig.ClientInteractor);
	}, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-11: Exclusive occupancy replicated to Client 1"), bOccupiedSyncedToClient1);

	Client1Reason->bCalled = false;
	Client1Reason->Reason.Reset();
	Client1Rig.ClientInteractor->RequestBeginInteractTarget(Client1Comp);
	const bool bClient1Blocked = TestWorlds.TickAllUntil([Client1Reason]() { return Client1Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-11: Client 1 received occupancy denial from server"), bClient1Blocked);
	TestFalse(TEXT("CORE-P0-11: Client 1 begin interact rejected"), Client1Reason->bAccepted);
	TestTrue(TEXT("CORE-P0-11: Reason contains Occupied"), Client1Reason->Reason.Contains(TEXT("Occupied")));

	Client0Rig.ClientInteractor->RequestCancelInteractTarget(Client0Comp);
	const bool bUnlockedSyncedToClient1 = TestWorlds.TickAllUntil([Client1Comp, &Client1Rig]()
	{
		return !Client1Comp->bIsExclusivelyOccupied &&
			!Client1Comp->IsOccupiedByOther(Client1Rig.ClientInteractor) &&
			Client1Comp->CanInteract(Client1Rig.ClientInteractor);
	}, 0.0166f, 120);
	TestTrue(TEXT("CORE-P0-11: Release replicated and Client 1 unlocked"), bUnlockedSyncedToClient1);

	// Case C (CORE-P1-18): Client 1 completes Press with 3s cooldown -> ServerCooldownEndTime replicates to Client 0
	FEI_InteractableData CooldownPressData;
	CooldownPressData.InteractionType = EEI_InteractionType::EIT_Press;
	CooldownPressData.DelayBetweenInteraction = 3.0f;
	CooldownPressData.CompletionPhaseDuration = 0.0f;
	ServerComp->SetInteractableData(CooldownPressData);
	TestWorlds.TickAll(15);

	Client1Reason->bCalled = false;
	Client1Rig.ClientInteractor->RequestInteractTarget(Client1Comp, EEI_InteractionTriggerType::EITT_Press, FGameplayTag());
	const bool bClient1Pressed = TestWorlds.TickAllUntil([Client1Reason]() { return Client1Reason->bCalled; }, 0.0166f, 120);
	TestTrue(TEXT("CORE-P1-18: Client 1 press accepted"), bClient1Pressed && Client1Reason->bAccepted);

	const bool bCooldownSyncedToClient0 = TestWorlds.TickAllUntil([Client0Comp, &Client0Rig]()
	{
		return Client0Comp->GetCurrentPhase() == EEI_InteractionPhase::Cooldown &&
			Client0Comp->GetRemainingCooldown() > 0.5f &&
			!Client0Comp->CanInteract(Client0Rig.ClientInteractor);
	}, 0.0166f, 120);
	TestTrue(TEXT("CORE-P1-18: Cooldown phase and GetRemainingCooldown replicated to Client 0"), bCooldownSyncedToClient0);

	return true;
}

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
