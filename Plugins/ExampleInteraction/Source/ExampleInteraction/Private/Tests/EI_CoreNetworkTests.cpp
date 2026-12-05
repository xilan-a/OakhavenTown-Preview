// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Types/EI_InteractableData.h"
#include "Data/EI_InteractionKey.h"
#include "Settings/EI_InteractionSettings.h"
#include "Animation/AnimMontage.h"
#include "Components/SceneComponent.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Net/UnrealNetwork.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "Tests/EI_TestInteractionObjects.h"
#include "UI/EI_PromptUserWidget.h"

/**
 * Test 1: Property Replication Metadata and Initial Default Verification
 * Verifies critical replicated properties on UEI_InteractableComponent have expected defaults,
 * CPF_Net flags, and RepNotify callbacks (including Wave 1 occupancy/cooldown/phase sync fields).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_ReplicationReflectionPropertyFlagsTest,
	"ExampleInteraction.Network.Core.ReplicationReflectionPropertyFlags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_ReplicationReflectionPropertyFlagsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor"), DummyActor)) return false;

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	if (!TestNotNull(TEXT("InteractableComponent"), Component)) return false;
	Component->RegisterComponent();

	// 1. Verify default values
	TestEqual(TEXT("Default InteractionPriority is 0"), Component->GetInteractionPriority(), 0);
	TestEqual(TEXT("Default WidgetSpace is Screen"), Component->GetWidgetSpace(), EWidgetSpace::Screen);
	TestEqual(TEXT("Default MaxInteractionAngle is 180.0f"), Component->GetMaxInteractionAngle(), 180.f);
	TestEqual(TEXT("Default MaxPromptVisibleAngle is 180.0f"), Component->GetMaxPromptVisibleAngle(), 180.f);
	TestFalse(TEXT("Default bShowPromptWhenLocked is false"), Component->GetShowPromptWhenLocked());
	TestFalse(TEXT("Default bAllowConcurrentInteractors is false"), Component->GetAllowConcurrentInteractors());
	TestFalse(TEXT("Default bPersistOccupancyAfterCommit is false"), Component->GetPersistOccupancyAfterCommit());
	TestFalse(TEXT("Default bIsExclusivelyOccupied is false"), Component->bIsExclusivelyOccupied);
	TestEqual(TEXT("Default ServerCooldownEndTime is 0.0"), Component->ServerCooldownEndTime, 0.0);

	// 2. Verify static reflection metadata on UClass
	const UClass* Class = UEI_InteractableComponent::StaticClass();

	const FProperty* PriorityProp = Class->FindPropertyByName(TEXT("InteractionPriority"));
	if (TestNotNull(TEXT("InteractionPriority exists"), PriorityProp))
	{
		TestTrue(TEXT("InteractionPriority has CPF_Net"), PriorityProp->HasAnyPropertyFlags(CPF_Net));
	}

	const FProperty* WidgetSpaceProp = Class->FindPropertyByName(TEXT("WidgetSpace"));
	if (TestNotNull(TEXT("WidgetSpace exists"), WidgetSpaceProp))
	{
		TestTrue(TEXT("WidgetSpace has CPF_Net"), WidgetSpaceProp->HasAnyPropertyFlags(CPF_Net));
	}

	const FProperty* MaxAngleProp = Class->FindPropertyByName(TEXT("MaxInteractionAngle"));
	if (TestNotNull(TEXT("MaxInteractionAngle exists"), MaxAngleProp))
	{
		TestTrue(TEXT("MaxInteractionAngle has CPF_Net"), MaxAngleProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("MaxInteractionAngle has CPF_RepNotify"), MaxAngleProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("MaxInteractionAngle RepNotifyFunc"), MaxAngleProp->RepNotifyFunc, FName(TEXT("OnReplicated_InteractableData")));
	}

	const FProperty* MaxPromptAngleProp = Class->FindPropertyByName(TEXT("MaxPromptVisibleAngle"));
	if (TestNotNull(TEXT("MaxPromptVisibleAngle exists"), MaxPromptAngleProp))
	{
		TestTrue(TEXT("MaxPromptVisibleAngle has CPF_Net"), MaxPromptAngleProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("MaxPromptVisibleAngle has CPF_RepNotify"), MaxPromptAngleProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("MaxPromptVisibleAngle RepNotifyFunc"), MaxPromptAngleProp->RepNotifyFunc, FName(TEXT("OnReplicated_InteractableData")));
	}

	const FProperty* ShowWhenLockedProp = Class->FindPropertyByName(TEXT("bShowPromptWhenLocked"));
	if (TestNotNull(TEXT("bShowPromptWhenLocked exists"), ShowWhenLockedProp))
	{
		TestTrue(TEXT("bShowPromptWhenLocked has CPF_Net"), ShowWhenLockedProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("bShowPromptWhenLocked has CPF_RepNotify"), ShowWhenLockedProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("bShowPromptWhenLocked RepNotifyFunc"), ShowWhenLockedProp->RepNotifyFunc, FName(TEXT("OnReplicated_InteractableData")));
	}

	const FProperty* ConcurrentProp = Class->FindPropertyByName(TEXT("bAllowConcurrentInteractors"));
	if (TestNotNull(TEXT("bAllowConcurrentInteractors exists"), ConcurrentProp))
	{
		TestTrue(TEXT("bAllowConcurrentInteractors has CPF_Net"), ConcurrentProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("bAllowConcurrentInteractors has CPF_RepNotify"), ConcurrentProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("bAllowConcurrentInteractors RepNotifyFunc"), ConcurrentProp->RepNotifyFunc, FName(TEXT("OnReplicated_InteractableData")));
	}

	const FProperty* PersistProp = Class->FindPropertyByName(TEXT("bPersistOccupancyAfterCommit"));
	if (TestNotNull(TEXT("bPersistOccupancyAfterCommit exists"), PersistProp))
	{
		TestTrue(TEXT("bPersistOccupancyAfterCommit has CPF_Net"), PersistProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("bPersistOccupancyAfterCommit has CPF_RepNotify"), PersistProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("bPersistOccupancyAfterCommit RepNotifyFunc"), PersistProp->RepNotifyFunc, FName(TEXT("OnReplicated_InteractableData")));
	}

	// 3. Verify core runtime state replication properties (CORE-P0-11, CORE-P1-18)
	const FProperty* OccupiedProp = Class->FindPropertyByName(TEXT("bIsExclusivelyOccupied"));
	if (TestNotNull(TEXT("bIsExclusivelyOccupied exists"), OccupiedProp))
	{
		TestTrue(TEXT("bIsExclusivelyOccupied has CPF_Net"), OccupiedProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("bIsExclusivelyOccupied has CPF_RepNotify"), OccupiedProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("bIsExclusivelyOccupied RepNotifyFunc"), OccupiedProp->RepNotifyFunc, FName(TEXT("OnRep_OccupancyState")));
	}

	const FProperty* CooldownEndProp = Class->FindPropertyByName(TEXT("ServerCooldownEndTime"));
	if (TestNotNull(TEXT("ServerCooldownEndTime exists"), CooldownEndProp))
	{
		TestTrue(TEXT("ServerCooldownEndTime has CPF_Net"), CooldownEndProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("ServerCooldownEndTime has CPF_RepNotify"), CooldownEndProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("ServerCooldownEndTime RepNotifyFunc"), CooldownEndProp->RepNotifyFunc, FName(TEXT("OnRep_ServerCooldownEndTime")));
	}

	const FProperty* PhaseProp = Class->FindPropertyByName(TEXT("CurrentPhase"));
	if (TestNotNull(TEXT("CurrentPhase exists"), PhaseProp))
	{
		TestTrue(TEXT("CurrentPhase has CPF_Net"), PhaseProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("CurrentPhase has CPF_RepNotify"), PhaseProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("CurrentPhase RepNotifyFunc"), PhaseProp->RepNotifyFunc, FName(TEXT("OnRep_CurrentPhase")));
	}

	const FProperty* PercentageProp = Class->FindPropertyByName(TEXT("ReplicatedInteractionPercentage"));
	if (TestNotNull(TEXT("ReplicatedInteractionPercentage exists"), PercentageProp))
	{
		TestTrue(TEXT("ReplicatedInteractionPercentage has CPF_Net"), PercentageProp->HasAnyPropertyFlags(CPF_Net));
		TestTrue(TEXT("ReplicatedInteractionPercentage has CPF_RepNotify"), PercentageProp->HasAnyPropertyFlags(CPF_RepNotify));
		TestEqual(TEXT("ReplicatedInteractionPercentage RepNotifyFunc"), PercentageProp->RepNotifyFunc, FName(TEXT("OnRep_ReplicatedInteractionPercentage")));
	}

	return true;
}

/**
 * Test 2: Key Configuration Bitmask Flags & Reflection
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_ReplicatedKeyFlagsBitmaskTest,
	"ExampleInteraction.Network.Core.ReplicatedKeyFlagsBitmask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_ReplicatedKeyFlagsBitmaskTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FEI_InteractableData Data;
	TestEqual(TEXT("Initial ReplicatedKeyFlags is 0"), Data.ReplicatedKeyFlags, static_cast<uint8>(0));
	TestFalse(TEXT("Initial HasKeyOverride is false"), Data.HasKeyOverride());
	TestFalse(TEXT("Initial GetKeyAutoChain is false"), Data.GetKeyAutoChain());
	TestFalse(TEXT("Initial GetKeyRepeat is false"), Data.GetKeyRepeat());
	TestFalse(TEXT("Initial GetKeyConsume is false"), Data.GetKeyConsume());

	Data.SetKeyOverride(false, false, false);
	TestEqual(TEXT("Override only flag is 1"), Data.ReplicatedKeyFlags, static_cast<uint8>(EI_KEYFLAG_Override));
	TestTrue(TEXT("HasKeyOverride is true"), Data.HasKeyOverride());
	TestFalse(TEXT("AutoChain is false"), Data.GetKeyAutoChain());
	TestFalse(TEXT("Repeat is false"), Data.GetKeyRepeat());
	TestFalse(TEXT("Consume is false"), Data.GetKeyConsume());

	Data.SetKeyOverride(true, false, false);
	TestEqual(TEXT("AutoChain flag is (1 | 2)"), Data.ReplicatedKeyFlags, static_cast<uint8>(EI_KEYFLAG_Override | EI_KEYFLAG_AutoChain));
	TestTrue(TEXT("GetKeyAutoChain is true"), Data.GetKeyAutoChain());

	Data.SetKeyOverride(false, true, false);
	TestEqual(TEXT("Repeat flag is (1 | 4)"), Data.ReplicatedKeyFlags, static_cast<uint8>(EI_KEYFLAG_Override | EI_KEYFLAG_Repeat));
	TestTrue(TEXT("GetKeyRepeat is true"), Data.GetKeyRepeat());

	Data.SetKeyOverride(false, false, true);
	TestEqual(TEXT("Consume flag is (1 | 8)"), Data.ReplicatedKeyFlags, static_cast<uint8>(EI_KEYFLAG_Override | EI_KEYFLAG_Consume));
	TestTrue(TEXT("GetKeyConsume is true"), Data.GetKeyConsume());

	Data.SetKeyOverride(true, false, true);
	TestEqual(TEXT("Compound AutoChain+Consume flag is (1 | 2 | 8)"), Data.ReplicatedKeyFlags,
		static_cast<uint8>(EI_KEYFLAG_Override | EI_KEYFLAG_AutoChain | EI_KEYFLAG_Consume));

	Data.SetKeyOverride(true, true, true);
	TestEqual(TEXT("Compound All flag is (1 | 2 | 4 | 8)"), Data.ReplicatedKeyFlags,
		static_cast<uint8>(EI_KEYFLAG_Override | EI_KEYFLAG_AutoChain | EI_KEYFLAG_Repeat | EI_KEYFLAG_Consume));

	Data.ClearKeyOverride();
	TestEqual(TEXT("Cleared ReplicatedKeyFlags is 0"), Data.ReplicatedKeyFlags, static_cast<uint8>(0));
	TestFalse(TEXT("Cleared HasKeyOverride is false"), Data.HasKeyOverride());

	const UScriptStruct* Struct = FEI_InteractableData::StaticStruct();
	TestNotNull(TEXT("ReplicatedKeyFlags is reflected UPROPERTY on struct"), Struct->FindPropertyByName(TEXT("ReplicatedKeyFlags")));

	return true;
}

/**
 * Test 3: Dynamic Key Reconstruction and Cache Robustness
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_DynamicKeyClientReconstructionTest,
	"ExampleInteraction.Network.Core.DynamicKeyClientReconstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_DynamicKeyClientReconstructionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* DummyActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("DummyActor"), DummyActor)) return false;

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(DummyActor);
	if (!TestNotNull(TEXT("InteractableComponent"), Component)) return false;
	Component->RegisterComponent();

	// Step 1: Null InteractionKey with override enabled
	Component->InteractableData.SetKeyOverride(true, false, true);
	Component->InteractableData.InteractionKey = nullptr;
	Component->CacheInteractionKey(false);

	UEI_InteractionKey* CachedKey = Component->GetResolvedInteractionKey();
	if (TestNotNull(TEXT("CachedInteractionKey constructed with null soft pointer"), CachedKey))
	{
		TestEqual(TEXT("CachedKey Outer is Component"), CachedKey->GetOuter(), static_cast<UObject*>(Component));
		TestTrue(TEXT("CachedKey bAutoInteractNewTargetsWhileHeld is true"), CachedKey->bAutoInteractNewTargetsWhileHeld);
		TestFalse(TEXT("CachedKey bRepeatWhileHeld is false"), CachedKey->bRepeatWhileHeld);
		TestTrue(TEXT("CachedKey bConsumeInputAfterInteraction is true"), CachedKey->bConsumeInputAfterInteraction);
	}

	// Step 2: In-place update idempotency (pointer stability)
	UEI_InteractionKey* OriginalKeyAddress = CachedKey;
	Component->InteractableData.SetKeyOverride(false, true, false);
	Component->CacheInteractionKey(false);

	UEI_InteractionKey* UpdatedKey = Component->GetResolvedInteractionKey();
	TestEqual(TEXT("CachedKey pointer unchanged after flag update"), UpdatedKey, OriginalKeyAddress);
	if (UpdatedKey)
	{
		TestFalse(TEXT("Updated bAutoInteractNewTargetsWhileHeld is false"), UpdatedKey->bAutoInteractNewTargetsWhileHeld);
		TestTrue(TEXT("Updated bRepeatWhileHeld is true"), UpdatedKey->bRepeatWhileHeld);
		TestFalse(TEXT("Updated bConsumeInputAfterInteraction is false"), UpdatedKey->bConsumeInputAfterInteraction);
	}

	// Step 3: Alien Outer recovery
	UEI_InteractionKey* AlienKey = NewObject<UEI_InteractionKey>(DummyActor);
	FEI_InteractionTestHelper::CachedInteractionKey(Component) = AlienKey;
	TestEqual(TEXT("CachedInteractionKey initially points to AlienKey"),
		FEI_InteractionTestHelper::CachedInteractionKey(Component).Get(), AlienKey);

	Component->CacheInteractionKey(false);
	UEI_InteractionKey* RecoveredKey = Component->GetResolvedInteractionKey();
	if (TestNotNull(TEXT("RecoveredKey exists"), RecoveredKey))
	{
		TestTrue(TEXT("RecoveredKey is not AlienKey"), RecoveredKey != AlienKey);
		TestEqual(TEXT("RecoveredKey Outer is Component"), RecoveredKey->GetOuter(), static_cast<UObject*>(Component));
	}

	// Step 4: ClearKeyOverride cleans up cached key when soft pointer is null
	Component->InteractableData.ClearKeyOverride();
	Component->InteractableData.InteractionKey = nullptr;
	Component->CacheInteractionKey(false);
	TestNull(TEXT("CachedKey cleared to null when override cleared"), Component->GetResolvedInteractionKey());

	return true;
}

/**
 * Test 4: Remote Client Interaction Time Synchronization (SimulatedProxy OnRep)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_OnRepPercentageSimulatedClientTimeSyncTest,
	"ExampleInteraction.Network.Core.OnRepPercentageSimulatedClientTimeSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_OnRepPercentageSimulatedClientTimeSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(TargetActor);
	if (!TestNotNull(TEXT("Component"), Component)) return false;
	Component->RegisterComponent();

	APawn* RemoteOccupantPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemoteOccupantPawn"), RemoteOccupantPawn)) return false;
	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemoteOccupantPawn);
	RemoteOccupantPawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 4.0f;
	Component->SetInteractableData(HoldData);
	Component->ReserveInteractable(RemoteInteractor);

	TargetActor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("TargetActor is non-authoritative"), TargetActor->HasAuthority());

	FEI_InteractionTestHelper::CurrentInteractionTime(Component) = 0.0f;
	Component->ReplicatedInteractionPercentage = 128;
	Component->OnRep_ReplicatedInteractionPercentage();

	const float ExpectedHoldTime = (128.f / 255.f) * 4.0f;
	TestTrue(TEXT("Remote client CurrentInteractionTime aligned with 50% hold progress"),
		FMath::IsNearlyEqual(Component->GetInteractionTime(), ExpectedHoldTime, 0.01f));

	TargetActor->SetRole(ROLE_Authority);
	FEI_InteractableData PressHoldData;
	PressHoldData.InteractionType = EEI_InteractionType::EIT_PressAndHold;
	PressHoldData.InteractionDuration = 2.0f;
	PressHoldData.PressInteractionThreshold = 0.5f;
	Component->SetInteractableData(PressHoldData);
	Component->ReserveInteractable(RemoteInteractor);

	TargetActor->SetRole(ROLE_SimulatedProxy);
	FEI_InteractionTestHelper::CurrentInteractionTime(Component) = 0.0f;
	Component->ReplicatedInteractionPercentage = 128;
	Component->OnRep_ReplicatedInteractionPercentage();

	const float ExpectedPressHoldTime = 0.5f + (128.f / 255.f) * 1.5f;
	TestTrue(TEXT("Remote client CurrentInteractionTime aligned with PressAndHold threshold offset"),
		FMath::IsNearlyEqual(Component->GetInteractionTime(), ExpectedPressHoldTime, 0.01f));

	Component->ReplicatedInteractionPercentage = 0;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("CurrentInteractionTime resets to 0 on ReplicatedPercentage = 0"), Component->GetInteractionTime(), 0.0f);

	return true;
}

/**
 * Test 5: Local Predicted Player Jitter Prevention
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_OnRepPercentageLocalOccupantProtectionTest,
	"ExampleInteraction.Network.Core.OnRepPercentageLocalOccupantProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_OnRepPercentageLocalOccupantProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(TargetActor);
	if (!TestNotNull(TEXT("Component"), Component)) return false;
	Component->SetupAttachment(TargetRoot);
	Component->RegisterComponent();

	FEI_InteractableData HoldData;
	HoldData.InteractionType = EEI_InteractionType::EIT_Hold;
	HoldData.InteractionDuration = 3.0f;
	Component->SetInteractableData(HoldData);

	APlayerController* LocalPC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("LocalPC"), LocalPC)) return false;
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPC->SetPlayer(LocalPlayer);
	APawn* LocalPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("LocalPawn"), LocalPawn)) return false;
	USceneComponent* LocalRoot = NewObject<USceneComponent>(LocalPawn);
	LocalPawn->SetRootComponent(LocalRoot);
	LocalRoot->RegisterComponent();
	LocalPC->Possess(LocalPawn);

	UEI_InteractorComponent* LocalInteractor = NewObject<UEI_InteractorComponent>(LocalPawn);
	LocalPawn->AddInstanceComponent(LocalInteractor);
	LocalInteractor->RegisterComponent();
	TestTrue(TEXT("LocalPawn is locally controlled"), LocalPawn->IsLocallyControlled());

	TargetActor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("TargetActor is non-authoritative client"), TargetActor->HasAuthority());

	Component->ReserveInteractable(LocalInteractor);
	FEI_InteractionTestHelper::CurrentInteractionTime(Component) = 1.80f;

	Component->ReplicatedInteractionPercentage = 76;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("Local prediction preserved against stale server OnRep"), Component->GetInteractionTime(), 1.80f);

	TargetActor->SetRole(ROLE_Authority);
	Component->ReplicatedInteractionPercentage = 200;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("Server authority guard: CurrentInteractionTime not modified by OnRep"), Component->GetInteractionTime(), 1.80f);

	return true;
}

/**
 * Test 6: Prompt Widget Lock State Evaluation via CurrentHoveringInteractor (TEST-P1-03 #11)
 * Asserts real UEI_TestPromptWidget lock state, cached deny reason, and UTextBlock Tooltip updates
 * across valid cone, outside cone, null interactor, destroyed interactor, occupant, and spectator.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_PromptWidgetLockStateEvaluationTest,
	"ExampleInteraction.Network.Core.PromptWidgetLockStateEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_PromptWidgetLockStateEvaluationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	TargetActor->SetActorLocation(FVector(0.f, 0.f, 100.f));
	TargetActor->SetActorRotation(FRotator::ZeroRotator);

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(TargetActor);
	if (!TestNotNull(TEXT("Component"), Component)) return false;
	Component->SetupAttachment(TargetRoot);
	Component->RegisterComponent();
	Component->SetMaxInteractionAngle(45.0f);
	Component->SetDisplayText(TEXT("Secure Console"));

	UEI_TestPromptWidget* PromptWidget = NewObject<UEI_TestPromptWidget>(TargetActor);
	if (!TestNotNull(TEXT("PromptWidget"), PromptWidget)) return false;
	PromptWidget->DisplayText = NewObject<UTextBlock>(PromptWidget);
	PromptWidget->Tooltip = NewObject<UTextBlock>(PromptWidget);

	// 1. Valid Interactor directly in front (+X, 150)
	APawn* InteractorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("InteractorPawn"), InteractorPawn)) return false;
	USceneComponent* InteractorRoot = NewObject<USceneComponent>(InteractorPawn);
	InteractorPawn->SetRootComponent(InteractorRoot);
	InteractorRoot->RegisterComponent();
	InteractorPawn->SetActorLocation(FVector(150.f, 0.f, 100.f));

	UEI_InteractorComponent* Interactor = NewObject<UEI_InteractorComponent>(InteractorPawn);
	InteractorPawn->AddInstanceComponent(Interactor);
	Interactor->RegisterComponent();

	Component->InitializeInteractionPromptWidget(PromptWidget, Interactor);
	TestTrue(TEXT("CurrentHoveringInteractor points to valid Interactor"), FEI_InteractionTestHelper::CurrentHoveringInteractor(Component).IsValid());

	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestFalse(TEXT("Widget is unlocked when interactor is inside cone"), PromptWidget->IsTestLocked());
	TestTrue(TEXT("Widget deny reason is empty when unlocked"), PromptWidget->GetTestDenyReason().IsEmpty());
	TestEqual(TEXT("Widget DisplayText synced"), PromptWidget->DisplayText->GetText().ToString(), FString(TEXT("Secure Console")));
	TestEqual(TEXT("Widget Tooltip collapsed when unlocked with empty tooltip"),
		PromptWidget->Tooltip->GetVisibility(), ESlateVisibility::Collapsed);

	// 2. Interactor outside MaxInteractionAngle (behind TargetActor, -X)
	InteractorPawn->SetActorLocation(FVector(-150.f, 0.f, 100.f));
	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestTrue(TEXT("Widget becomes locked when interactor is outside 45-deg cone"), PromptWidget->IsTestLocked());
	TestEqual(TEXT("Widget deny reason reflects Outside Interaction Cone"),
		PromptWidget->GetTestDenyReason().ToString(), FString(TEXT("Outside Interaction Cone")));
	TestEqual(TEXT("Widget Tooltip displays Outside Interaction Cone"),
		PromptWidget->Tooltip->GetText().ToString(), FString(TEXT("Outside Interaction Cone")));
	TestEqual(TEXT("Widget Tooltip becomes visible when locked"),
		PromptWidget->Tooltip->GetVisibility(), ESlateVisibility::HitTestInvisible);

	// 3. Nullptr Interactor falls back cleanly without locking
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Component) = nullptr;
	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestFalse(TEXT("Nullptr interactor unlocks widget cleanly"), PromptWidget->IsTestLocked());
	TestEqual(TEXT("Tooltip collapses again after unlock"),
		PromptWidget->Tooltip->GetVisibility(), ESlateVisibility::Collapsed);

	// 4. Destroyed Interactor handled safely via TWeakObjectPtr
	APawn* TempPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("TempPawn"), TempPawn)) return false;
	USceneComponent* TempRoot = NewObject<USceneComponent>(TempPawn);
	TempPawn->SetRootComponent(TempRoot);
	TempRoot->RegisterComponent();
	UEI_InteractorComponent* TempInteractor = NewObject<UEI_InteractorComponent>(TempPawn);
	TempPawn->AddInstanceComponent(TempInteractor);
	TempInteractor->RegisterComponent();
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Component) = TempInteractor;
	TestTrue(TEXT("Temp interactor is initially valid"), FEI_InteractionTestHelper::CurrentHoveringInteractor(Component).IsValid());

	TempPawn->Destroy();
	TestFalse(TEXT("Weak pointer detects destroyed interactor"), FEI_InteractionTestHelper::CurrentHoveringInteractor(Component).IsValid());

	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestFalse(TEXT("Destroyed interactor refreshes widget cleanly without crash"), PromptWidget->IsTestLocked());

	// 5. Exclusive occupancy: occupant unlocked, remote spectator locked with "Target Occupied"
	InteractorPawn->SetActorLocation(FVector(150.f, 0.f, 100.f));
	Component->SetAllowConcurrentInteractors(false);
	Component->ReserveInteractable(Interactor);
	FEI_InteractionTestHelper::CurrentHoveringInteractor(Component) = Interactor;
	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestFalse(TEXT("Occupant does NOT count as occupied by other"), Component->IsOccupiedByOther(Interactor));
	TestFalse(TEXT("Widget stays unlocked for active occupant"), PromptWidget->IsTestLocked());

	APawn* SpectatorPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("SpectatorPawn"), SpectatorPawn)) return false;
	USceneComponent* SpectatorRoot = NewObject<USceneComponent>(SpectatorPawn);
	SpectatorPawn->SetRootComponent(SpectatorRoot);
	SpectatorRoot->RegisterComponent();
	SpectatorPawn->SetActorLocation(FVector(150.f, 0.f, 100.f));
	UEI_InteractorComponent* SpectatorInteractor = NewObject<UEI_InteractorComponent>(SpectatorPawn);
	SpectatorPawn->AddInstanceComponent(SpectatorInteractor);
	SpectatorInteractor->RegisterComponent();

	FEI_InteractionTestHelper::CurrentHoveringInteractor(Component) = SpectatorInteractor;
	Component->RefreshInteractionPromptWidget(PromptWidget);
	TestTrue(TEXT("Spectator sees widget locked while occupant holds"), PromptWidget->IsTestLocked());
	TestEqual(TEXT("Spectator widget deny reason is Target Occupied"),
		PromptWidget->GetTestDenyReason().ToString(), FString(TEXT("Target Occupied")));
	TestEqual(TEXT("Spectator Tooltip displays Target Occupied"),
		PromptWidget->Tooltip->GetText().ToString(), FString(TEXT("Target Occupied")));

	return true;
}

/**
 * Test 7: Simulated Client Scrubbing and Zero Reset
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_SimulatedClientScrubbingAndZeroResetTest,
	"ExampleInteraction.Network.Core.SimulatedClientScrubbingAndZeroReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_SimulatedClientScrubbingAndZeroResetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(TargetActor);
	if (!TestNotNull(TEXT("Component"), Component)) return false;
	Component->RegisterComponent();

	UAnimMontage* DummyMontage = NewObject<UAnimMontage>(TargetActor);
	FEI_InteractableData ScrubData;
	ScrubData.InteractionType = EEI_InteractionType::EIT_Hold;
	ScrubData.InteractionDuration = 2.0f;
	ScrubData.bEnableAnimationScrubbing = true;
	ScrubData.InteractableMontage = DummyMontage;
	Component->SetInteractableData(ScrubData);

	APawn* RemotePawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePawn"), RemotePawn)) return false;
	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();
	Component->ReserveInteractable(RemoteInteractor);

	TargetActor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("TargetActor is non-authoritative client"), TargetActor->HasAuthority());

	Component->ReplicatedInteractionPercentage = 128;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestTrue(TEXT("CurrentInteractionTime synced to non-zero on progress packet"), Component->GetInteractionTime() > 0.0f);
	TestTrue(TEXT("TargetScrubPercentage updated via real UpdateAnimationScrubbing"),
		FMath::IsNearlyEqual(FEI_InteractionTestHelper::TargetScrubPercentage(Component), 128.f / 255.f, 0.02f));
	TestTrue(TEXT("bHasPendingScrubTarget enabled by scrubbing"), FEI_InteractionTestHelper::bHasPendingScrubTarget(Component));
	TestTrue(TEXT("Component tick enabled while smoothing scrub"), Component->IsComponentTickEnabled());

	Component->ReplicatedInteractionPercentage = 0;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("CurrentInteractionTime resets to 0.0f on zero percentage"), Component->GetInteractionTime(), 0.0f);
	TestEqual(TEXT("SmoothedScrubPercentage reset to 0.0f"), FEI_InteractionTestHelper::SmoothedScrubPercentage(Component), 0.0f);
	TestEqual(TEXT("TargetScrubPercentage reset to 0.0f"), FEI_InteractionTestHelper::TargetScrubPercentage(Component), 0.0f);
	TestFalse(TEXT("bHasPendingScrubTarget reset to false"), FEI_InteractionTestHelper::bHasPendingScrubTarget(Component));
	TestFalse(TEXT("Component tick disabled on stop animation scrubbing"), Component->IsComponentTickEnabled());

	return true;
}

/**
 * Test 8: HoldWithDecay Valve Relay Handover (Consolidated from EI_NetworkChallengeTests per TEST-P2-01)
 * Verifies Player 1 charging a HoldWithDecay interactable to 50% and releasing lets Player 2
 * observe and resume from ~50% progress while protecting Player 2's local prediction from stale OnReps.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Core_RelayHandoverAndPredictionProtectionTest,
	"ExampleInteraction.Network.Core.RelayHandoverAndPredictionProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Core_RelayHandoverAndPredictionProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld)) return false;
	ON_SCOPE_EXIT { if (TestWorld) TestWorld->DestroyWorld(false); };

	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;
	USceneComponent* TargetRoot = NewObject<USceneComponent>(TargetActor);
	TargetActor->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();

	UEI_InteractableComponent* Component = NewObject<UEI_InteractableComponent>(TargetActor);
	if (!TestNotNull(TEXT("Component"), Component)) return false;
	Component->SetupAttachment(TargetRoot);
	Component->RegisterComponent();

	FEI_InteractableData ValveData;
	ValveData.InteractionType = EEI_InteractionType::EIT_HoldWithDecay;
	ValveData.InteractionDuration = 2.5f;
	ValveData.DecayRate = 0.4f;
	Component->SetInteractableData(ValveData);

	APlayerController* LocalPC = TestWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("LocalPC"), LocalPC)) return false;
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	LocalPC->SetPlayer(LocalPlayer);
	APawn* LocalPawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("LocalPawn"), LocalPawn)) return false;
	USceneComponent* LocalRoot = NewObject<USceneComponent>(LocalPawn);
	LocalPawn->SetRootComponent(LocalRoot);
	LocalRoot->RegisterComponent();
	LocalPC->Possess(LocalPawn);
	UEI_InteractorComponent* LocalInteractor = NewObject<UEI_InteractorComponent>(LocalPawn);
	LocalPawn->AddInstanceComponent(LocalInteractor);
	LocalInteractor->RegisterComponent();

	APawn* RemotePawn = TestWorld->SpawnActor<APawn>();
	if (!TestNotNull(TEXT("RemotePawn"), RemotePawn)) return false;
	USceneComponent* RemoteRoot = NewObject<USceneComponent>(RemotePawn);
	RemotePawn->SetRootComponent(RemoteRoot);
	RemoteRoot->RegisterComponent();
	UEI_InteractorComponent* RemoteInteractor = NewObject<UEI_InteractorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(RemoteInteractor);
	RemoteInteractor->RegisterComponent();

	TargetActor->SetRole(ROLE_SimulatedProxy);
	TestFalse(TEXT("TargetActor is non-authoritative client"), TargetActor->HasAuthority());

	// 1. Remote Player 1 holds valve to 50% and releases
	Component->ReserveInteractable(RemoteInteractor);
	TestEqual(TEXT("Remote Player 1 occupies"), Component->GetOccupyingInteractor(), RemoteInteractor);

	Component->ReplicatedInteractionPercentage = 128;
	Component->OnRep_ReplicatedInteractionPercentage();

	const float Expected50PercentTime = (128.f / 255.f) * 2.5f;
	TestTrue(TEXT("Spectator CurrentInteractionTime synchronized to ~50%"),
		FMath::IsNearlyEqual(Component->GetInteractionTime(), Expected50PercentTime, 0.01f));

	Component->ReleaseReservation(RemoteInteractor);
	TestNull(TEXT("Reservation released"), Component->GetOccupyingInteractor());

	// Player 2 steps up and resumes from ~50% instead of 0%
	const float NormalizedProgress = Component->GetNormalizedProgress();
	TestTrue(TEXT("Player 2 observes progress starting from ~50%"),
		FMath::IsNearlyEqual(NormalizedProgress, 128.f / 255.f, 0.01f));

	// 2. Local Player 2 charges locally; stale server packet must not roll back local prediction
	Component->ReserveInteractable(LocalInteractor);
	FEI_InteractionTestHelper::CurrentInteractionTime(Component) = 1.80f;

	Component->ReplicatedInteractionPercentage = 76;
	Component->OnRep_ReplicatedInteractionPercentage();
	TestEqual(TEXT("Local prediction preserved during relay handover"), Component->GetInteractionTime(), 1.80f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
