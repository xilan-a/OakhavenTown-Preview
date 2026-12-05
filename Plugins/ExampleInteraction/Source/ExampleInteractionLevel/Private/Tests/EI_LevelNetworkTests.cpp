// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/EI_LevelArenaBuilder.h"
#include "Actors/EI_LevelInteractableActor.h"
#include "Actors/EI_LevelRivalBotPawn.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/EI_LevelCharacter.h"
#include "Framework/EI_LevelPlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "Net/UnrealNetwork.h"
#include "UI/EI_LevelControlCenterWidget.h"
#include "UI/EI_LevelTelemetryHUDWidget.h"

/**
 * Test 1: Custom Geometry Replication & Component Transform Synchronization Test
 * (Unified under ExampleInteraction.Level.Network.* per TEST-P1-06)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_CustomGeometryReplicationTest,
	"ExampleInteraction.Level.Network.CustomGeometryReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_CustomGeometryReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	const UClass* Class = AEI_LevelInteractableActor::StaticClass();
	const TArray<FName> GeometryProps = {
		TEXT("CustomPedestalScale"),
		TEXT("CustomInteractableOffset"),
		TEXT("bHideBackboard"),
		TEXT("CustomIndicatorOffset"),
		TEXT("CustomIndicatorScale")
	};

	for (const FName& PropName : GeometryProps)
	{
		const FProperty* Prop = Class->FindPropertyByName(PropName);
		if (TestNotNull(FString::Printf(TEXT("Property %s exists"), *PropName.ToString()), Prop))
		{
			TestTrue(FString::Printf(TEXT("Property %s has CPF_Net"), *PropName.ToString()), Prop->HasAnyPropertyFlags(CPF_Net));
			TestEqual(FString::Printf(TEXT("Property %s RepNotifyFunc is OnRep_CustomGeometry"), *PropName.ToString()),
				Prop->RepNotifyFunc, FName(TEXT("OnRep_CustomGeometry")));
		}
	}

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("InteractableActor"), Actor)) return false;

	TestEqual(TEXT("Default CustomPedestalScale is (0.75, 0.75, 0.90)"), Actor->CustomPedestalScale, FVector(0.75f, 0.75f, 0.90f));
	TestEqual(TEXT("Default CustomInteractableOffset is (0, 0, 115)"), Actor->CustomInteractableOffset, FVector(0.0f, 0.0f, 115.0f));
	TestFalse(TEXT("Default bHideBackboard is false"), Actor->bHideBackboard);
	TestEqual(TEXT("Default CustomIndicatorOffset is (0, 0, 72)"), Actor->CustomIndicatorOffset, FVector(0.0f, 0.0f, 72.0f));
	TestEqual(TEXT("Default CustomIndicatorScale is (0.45, 0.45, 0.45)"), Actor->CustomIndicatorScale, FVector(0.45f, 0.45f, 0.45f));

	const FVector D1PedestalScale(0.5f, 0.5f, 0.25f);
	const FVector D1InteractableOffset(45.0f, 0.0f, 20.0f);
	const bool bD1HideBackboard = true;
	const FVector D1IndicatorOffset(20.0f, 0.0f, 25.0f);
	const FVector D1IndicatorScale(0.25f, 0.25f, 0.25f);

	Actor->SetCustomGeometry(D1PedestalScale, D1InteractableOffset, bD1HideBackboard, D1IndicatorOffset, D1IndicatorScale);

	TestEqual(TEXT("BasePedestalMesh scale updated to D1 scale"), Actor->BasePedestalMesh->GetComponentScale(), D1PedestalScale);
	TestEqual(TEXT("InteractableComponent offset updated to D1 offset"), Actor->InteractableComponent->GetRelativeLocation(), D1InteractableOffset);
	TestFalse(TEXT("BackboardMesh hidden for D1 shelf"), Actor->BackboardMesh->IsVisible());
	TestEqual(TEXT("VisualIndicatorMesh offset updated for D1"), Actor->VisualIndicatorMesh->GetRelativeLocation(), D1IndicatorOffset);
	TestEqual(TEXT("VisualIndicatorMesh scale updated for D1"), Actor->VisualIndicatorMesh->GetComponentScale(), D1IndicatorScale);

	const FVector D2PedestalScale(0.8f, 0.8f, 1.8f);
	const FVector D2InteractableOffset(0.0f, 0.0f, 10.0f);
	Actor->CustomPedestalScale = D2PedestalScale;
	Actor->CustomInteractableOffset = D2InteractableOffset;
	Actor->bHideBackboard = false;

	Actor->OnRep_CustomGeometry();

	TestEqual(TEXT("BasePedestalMesh scale updated via OnRep to D2 scale"), Actor->BasePedestalMesh->GetComponentScale(), D2PedestalScale);
	TestEqual(TEXT("InteractableComponent offset updated via OnRep to D2 offset"), Actor->InteractableComponent->GetRelativeLocation(), D2InteractableOffset);
	TestTrue(TEXT("BackboardMesh visible for D2 cabinet"), Actor->BackboardMesh->IsVisible());

	return true;
}

/**
 * Test 2: LastEventSummary Replication & Floating Text Sync Test
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_LastEventSummaryReplicationTest,
	"ExampleInteraction.Level.Network.LastEventSummaryReplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_LastEventSummaryReplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	const UClass* Class = AEI_LevelInteractableActor::StaticClass();
	const FProperty* Prop = Class->FindPropertyByName(TEXT("LastEventSummary"));
	if (TestNotNull(TEXT("LastEventSummary property exists"), Prop))
	{
		TestTrue(TEXT("LastEventSummary has CPF_Net"), Prop->HasAnyPropertyFlags(CPF_Net));
		TestEqual(TEXT("LastEventSummary RepNotifyFunc is OnRep_LastEventSummary"),
			Prop->RepNotifyFunc, FName(TEXT("OnRep_LastEventSummary")));
	}

	AEI_LevelInteractableActor* Actor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;

	const FStrProperty* StrProp = CastField<FStrProperty>(Prop);
	if (TestNotNull(TEXT("LastEventSummary is FStrProperty"), StrProp))
	{
		const FString InitialVal = StrProp->GetPropertyValue_InContainer(Actor);
		TestEqual(TEXT("Default LastEventSummary is '等待操作...'"), InitialVal, TEXT("等待操作..."));

		const FString NewSummary = TEXT("✓ 短按成功已测试");
		StrProp->SetPropertyValue_InContainer(Actor, NewSummary);
		Actor->OnRep_LastEventSummary();

		TestTrue(TEXT("FloatingStatusText contains updated summary after OnRep_LastEventSummary"),
			Actor->FloatingStatusText->Text.ToString().Contains(NewSummary));
	}

	return true;
}

/**
 * Test 3: Client RPC Invocation, Reception & ForwardToLocalPlayerHUD Routing Verification
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ClientTelemetryRpcRoutingTest,
	"ExampleInteraction.Level.Network.ClientTelemetryRpcRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ClientTelemetryRpcRoutingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	const UClass* PCClass = AEI_LevelPlayerController::StaticClass();
	const UFunction* ClientRPC = PCClass->FindFunctionByName(TEXT("Client_ReceiveTelemetryLog"));
	if (TestNotNull(TEXT("Client_ReceiveTelemetryLog function exists"), ClientRPC))
	{
		TestTrue(TEXT("Has FUNC_Net"), ClientRPC->HasAnyFunctionFlags(FUNC_Net));
		TestTrue(TEXT("Has FUNC_NetClient"), ClientRPC->HasAnyFunctionFlags(FUNC_NetClient));
		TestTrue(TEXT("Has FUNC_NetReliable"), ClientRPC->HasAnyFunctionFlags(FUNC_NetReliable));
	}

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;
	World->AddController(PC); // Bare UWorld (bActorsInitialized==false) needs AddController for GetFirstPlayerController/GetOwningPlayer

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	UEI_LevelTelemetryHUDWidget* HUD = CreateWidget<UEI_LevelTelemetryHUDWidget>(PC, UEI_LevelTelemetryHUDWidget::StaticClass());
	if (!TestNotNull(TEXT("TelemetryHUDWidget"), HUD)) return false;
	PC->SetTelemetryHUDWidget(HUD);

	const FString DirectCategory = TEXT("NetworkQA_Direct");
	const FString DirectMessage = TEXT("Client RPC execution verified");
	PC->Client_ReceiveTelemetryLog_Implementation(DirectCategory, DirectMessage);

	bool bFoundDirectLog = false;
	for (const FString& Entry : HUD->GetRecentLogs())
	{
		if (Entry.Contains(DirectCategory) && Entry.Contains(DirectMessage))
		{
			bFoundDirectLog = true;
			break;
		}
	}
	TestTrue(TEXT("LogTelemetry recorded entry from Client_ReceiveTelemetryLog"), bFoundDirectLog);

	AEI_LevelInteractableActor* TargetActor = World->SpawnActor<AEI_LevelInteractableActor>();
	if (!TestNotNull(TEXT("TargetActor"), TargetActor)) return false;

	const FString RoutedCategory = TEXT("NetworkQA_Routed");
	const FString RoutedMessage = TEXT("ForwardToLocalPlayerHUD routing verified");
	TargetActor->ForwardToLocalPlayerHUD(RoutedCategory, RoutedMessage);

	bool bFoundRoutedLog = false;
	for (const FString& Entry : HUD->GetRecentLogs())
	{
		if (Entry.Contains(RoutedCategory) && Entry.Contains(RoutedMessage))
		{
			bFoundRoutedLog = true;
			break;
		}
	}
	TestTrue(TEXT("ForwardToLocalPlayerHUD routed telemetry to local controller HUD"), bFoundRoutedLog);

	return true;
}

/**
 * Test 4: Server RPC Execution & Server-Authority Exploit Injection Test
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ServerInjectExploitAuthorityTest,
	"ExampleInteraction.Level.Network.ServerInjectExploitAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ServerInjectExploitAuthorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };
	World->TimeSeconds = 100.0;

	const UClass* PCClass = AEI_LevelPlayerController::StaticClass();
	const UFunction* ServerRPC = PCClass->FindFunctionByName(TEXT("Server_InjectExploit"));
	if (TestNotNull(TEXT("Server_InjectExploit function exists"), ServerRPC))
	{
		TestTrue(TEXT("Has FUNC_Net"), ServerRPC->HasAnyFunctionFlags(FUNC_Net));
		TestTrue(TEXT("Has FUNC_NetServer"), ServerRPC->HasAnyFunctionFlags(FUNC_NetServer));
		TestTrue(TEXT("Has FUNC_NetReliable"), ServerRPC->HasAnyFunctionFlags(FUNC_NetReliable));
	}

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("ArenaBuilder"), Builder)) return false;
	Builder->BuildEntireLab();

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;
	World->AddController(PC); // Bare UWorld (bActorsInitialized==false) needs AddController for GetOwningPlayer

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Character"), Char)) return false;
	PC->Possess(Char);

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	PC->SetPlayer(LocalPlayer);

	UEI_LevelTelemetryHUDWidget* HUD = CreateWidget<UEI_LevelTelemetryHUDWidget>(PC, UEI_LevelTelemetryHUDWidget::StaticClass());
	if (!TestNotNull(TEXT("HUD"), HUD)) return false;
	PC->SetTelemetryHUDWidget(HUD);

	auto CheckLogContains = [&](const FString& Substring) -> bool
	{
		for (const FString& Log : HUD->GetRecentLogs())
		{
			if (Log.Contains(Substring)) return true;
		}
		return false;
	};

	PC->Server_InjectExploit_Implementation(1);
	TestNotNull(TEXT("RivalBotInstance spawned on server authority"), Builder->RivalBotInstance.Get());
	TestTrue(TEXT("Owner Mismatch exploit intercepted by server AntiCheat"), CheckLogContains(TEXT("Interactable Owner Mismatch")));

	PC->Server_InjectExploit_Implementation(2);
	TestTrue(TEXT("Distance exploit intercepted by server AntiCheat"), CheckLogContains(TEXT("Distance Validation Failed")));

	PC->Server_InjectExploit_Implementation(3);
	TestTrue(TEXT("LoS wall exploit intercepted by server AntiCheat"), CheckLogContains(TEXT("Line of Sight Blocked")));

	return true;
}

/**
 * Test 5: Server RPC Execution: Perception Synchronization Test
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_ServerSyncPerceptionRpcTest,
	"ExampleInteraction.Level.Network.ServerSyncPerceptionRpc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_ServerSyncPerceptionRpcTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const TGuardValue<bool> GuardScriptExecution(GAllowActorScriptExecutionInEditor, true);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	const UClass* PCClass = AEI_LevelPlayerController::StaticClass();
	const UFunction* SyncRPC = PCClass->FindFunctionByName(TEXT("Server_SyncInteractorPerception"));
	if (TestNotNull(TEXT("Server_SyncInteractorPerception function exists"), SyncRPC))
	{
		TestTrue(TEXT("Has FUNC_Net"), SyncRPC->HasAnyFunctionFlags(FUNC_Net));
		TestTrue(TEXT("Has FUNC_NetServer"), SyncRPC->HasAnyFunctionFlags(FUNC_NetServer));
		TestTrue(TEXT("Has FUNC_NetReliable"), SyncRPC->HasAnyFunctionFlags(FUNC_NetReliable));
	}

	AEI_LevelPlayerController* PC = World->SpawnActor<AEI_LevelPlayerController>();
	if (!TestNotNull(TEXT("PlayerController"), PC)) return false;

	FActorSpawnParameters CharParams;
	CharParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEI_LevelCharacter* Char = World->SpawnActor<AEI_LevelCharacter>(AEI_LevelCharacter::StaticClass(), FVector(0.0f, 0.0f, 100.0f), FRotator::ZeroRotator, CharParams);
	if (!TestNotNull(TEXT("Character"), Char)) return false;
	PC->Possess(Char);

	UEI_InteractorComponent* Interactor = Char->InteractorComponent.Get();
	if (!TestNotNull(TEXT("InteractorComponent"), Interactor)) return false;

	TestTrue(TEXT("Default bCheckLineOfSight is true"), Interactor->bCheckLineOfSight);
	TestEqual(TEXT("Default LineOfSightChannel is ECC_Visibility"), Interactor->LineOfSightChannel.GetValue(), ECC_Visibility);

	PC->Server_SyncInteractorPerception_Implementation(false, static_cast<uint8>(ECC_Camera));
	TestFalse(TEXT("bCheckLineOfSight disabled on server interactor"), Interactor->bCheckLineOfSight);
	TestEqual(TEXT("LineOfSightChannel switched to ECC_Camera"), Interactor->LineOfSightChannel.GetValue(), ECC_Camera);

	PC->Server_SyncInteractorPerception_Implementation(true, static_cast<uint8>(ECC_Visibility));
	TestTrue(TEXT("bCheckLineOfSight restored on server interactor"), Interactor->bCheckLineOfSight);
	TestEqual(TEXT("LineOfSightChannel restored to ECC_Visibility"), Interactor->LineOfSightChannel.GetValue(), ECC_Visibility);

	return true;
}

/**
 * Test 6: BuildFloorAndWalls Local Generation & Static Non-Replicated Geometry Test
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEI_Level_BuildFloorAndWallsLocalGenerationTest,
	"ExampleInteraction.Level.Network.BuildFloorAndWallsLocalGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEI_Level_BuildFloorAndWallsLocalGenerationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	ON_SCOPE_EXIT { if (World) World->DestroyWorld(false); };

	AEI_LevelArenaBuilder* Builder = World->SpawnActor<AEI_LevelArenaBuilder>();
	if (!TestNotNull(TEXT("Builder"), Builder)) return false;

	Builder->BuildFloorAndWalls();

	TArray<AActor*> ArenaGeometryActors;
	UGameplayStatics::GetAllActorsWithTag(World, FName(TEXT("EI_ArenaGeometry")), ArenaGeometryActors);

	// 7 Zone carpets + 4 Outer walls + 4 Divider walls + 2 D2 obstacles = 17 static actors (Floor_Main removed in LVL-P1-06)
	TestEqual(TEXT("17 Static arena geometry actors spawned locally"), ArenaGeometryActors.Num(), 17);

	bool bAllNonReplicating = true;
	bool bAllBlockVisibility = true;
	bool bFoundD2Solid = false;
	bool bFoundD2Barrier = false;

	for (AActor* Act : ArenaGeometryActors)
	{
		if (!Act) continue;
		if (Act->GetIsReplicated() || Act->IsReplicatingMovement()) bAllNonReplicating = false;

		if (const UStaticMeshComponent* MeshComp = Cast<UStaticMeshComponent>(Act->GetRootComponent()))
		{
			if (MeshComp->GetIsReplicated()) bAllNonReplicating = false;
			if (MeshComp->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block) bAllBlockVisibility = false;

			if (MeshComp->GetName().Contains(TEXT("D2_SolidWall")))
			{
				bFoundD2Solid = true;
				TestFalse(TEXT("D2_SolidWall does not replicate"), Act->GetIsReplicated());
			}
			else if (MeshComp->GetName().Contains(TEXT("D2_LowBarrier45cm")))
			{
				bFoundD2Barrier = true;
				TestFalse(TEXT("D2_LowBarrier45cm does not replicate"), Act->GetIsReplicated());
			}
		}
	}

	TestTrue(TEXT("All static geometry actors have bReplicates = false"), bAllNonReplicating);
	TestTrue(TEXT("All static geometry actors block ECC_Visibility"), bAllBlockVisibility);
	TestTrue(TEXT("D2_SolidWall spawned locally"), bFoundD2Solid);
	TestTrue(TEXT("D2_LowBarrier45cm spawned locally"), bFoundD2Barrier);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
