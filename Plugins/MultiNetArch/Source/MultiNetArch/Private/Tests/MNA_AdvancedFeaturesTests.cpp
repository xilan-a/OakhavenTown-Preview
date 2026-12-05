// Copyright Cooker Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Tests/MNA_TestFixtures.h"
#include "Actors/MNA_WorldPingActor.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Types/MNA_SessionTypes.h"
#include "Types/MNA_Tags.h"
#include "UI/MNA_NetHealthWidget.h"
#include "UI/MNA_PingRadialWheelWidget.h"
#include "UI/MNA_ScoreboardWidget.h"
#include "UI/MNA_SpectatorHUDWidget.h"
#include "UI/MNA_WorldPingOverlayWidget.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

// ============================================================================
// Feature #1: Core 3D World Ping Styles in Settings, Auto-Spawned Beacon Actor,
//             MID Reuse Regression (MNA-P0-05), Off-Screen Edge & Radial Wheel
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_PingStylesActorOffScreenAndRadialWheelTest,
	"MultiNetArch.Ping.StylesActorOffScreenAndRadialWheel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_PingStylesActorOffScreenAndRadialWheelTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	// 1. Default styles are written directly into FMNA_FeatureConfig settings
	const FMNA_FeatureConfig DefaultCfg;
	TestEqual(TEXT("FMNA_FeatureConfig pre-populates all 5 WorldPingTypeStyles in settings"), DefaultCfg.WorldPingTypeStyles.Num(), 5);
	TestTrue(TEXT("bAutoSpawnWorldPingActors defaults to true"), DefaultCfg.bAutoSpawnWorldPingActors);
	TestTrue(TEXT("bEnableWorldPingOffScreenIndicator defaults to true"), DefaultCfg.bEnableWorldPingOffScreenIndicator);
	TestTrue(TEXT("bEnableWorldPingRadialWheel defaults to true"), DefaultCfg.bEnableWorldPingRadialWheel);

	const EMNA_PingType AllTypes[5] = {
		EMNA_PingType::Location,
		EMNA_PingType::Danger,
		EMNA_PingType::Item,
		EMNA_PingType::Help,
		EMNA_PingType::Acknowledge
	};

	TSet<uint8> DistinctShapes;
	for (EMNA_PingType PingType : AllTypes)
	{
		const FMNA_WorldPingTypeStyle Style = DefaultCfg.ResolveWorldPingStyle(PingType);
		TestEqual(TEXT("Resolved style PingType matches query"), Style.PingType, PingType);
		TestFalse(TEXT("Resolved style DisplayLabel is non-empty"), Style.DisplayLabel.IsEmpty());
		TestFalse(TEXT("Resolved style SubtitleText is non-empty"), Style.SubtitleText.IsEmpty());
		DistinctShapes.Add(static_cast<uint8>(Style.ShapePreset));
	}
	TestEqual(TEXT("All 5 default ping styles use 5 distinct 3D ShapePresets"), DistinctShapes.Num(), 5);

	// Verify custom style override in settings is respected by ResolveWorldPingStyle
	FMNA_FeatureConfig CustomStyleCfg = DefaultCfg;
	CustomStyleCfg.WorldPingTypeStyles[1].DisplayLabel = TEXT("自定义高危锁定");
	CustomStyleCfg.WorldPingTypeStyles[1].BeaconScale = 1.75f;
	const FMNA_WorldPingTypeStyle OverriddenDanger = CustomStyleCfg.ResolveWorldPingStyle(EMNA_PingType::Danger);
	TestEqual(TEXT("Custom DisplayLabel in settings overrides built-in label"), OverriddenDanger.DisplayLabel, TEXT("自定义高危锁定"));
	TestNearlyEqual(TEXT("Custom BeaconScale in settings is preserved"), OverriddenDanger.BeaconScale, 1.75f, 0.01f);

	// 2. Auto-spawned core AMNA_WorldPingActor reconciliation, per-player cooldown & 0.0m surface distance
	MNA_TestFixtures::FMNA_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world valid"), ScopedWorld.IsValid()) || !TestNotNull(TEXT("LobbyState valid"), ScopedWorld.LobbyState)) return false;

	// Verify default per-player cooldown blocks rapid spam pings (MNA-P1-16)
	const int32 CooldownPing1 = ScopedWorld.LobbyState->AddWorldPing_Authority(
		TEXT("PING_COOLDOWN_01"), TEXT("冷却测试"), EMNA_PingType::Location, FVector(100.0f, 0.0f, 0.0f));
	const int32 CooldownPing2 = ScopedWorld.LobbyState->AddWorldPing_Authority(
		TEXT("PING_COOLDOWN_01"), TEXT("冷却测试"), EMNA_PingType::Danger, FVector(200.0f, 0.0f, 0.0f));
	TestTrue(TEXT("First world ping succeeds under default cooldown"), CooldownPing1 > 0);
	TestEqual(TEXT("Immediate second ping by same sender blocked by default 0.5s cooldown"), CooldownPing2, 0);
	ScopedWorld.LobbyState->ClearAllWorldPings_Authority();

	// Disable cooldown for deterministic 5-shape replacement verification
	ScopedWorld.LobbyState->SetWorldPingCooldownSeconds_Authority(0.0f);

	TSet<int32> UniqueActorShapeMasks;
	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		const int32 PingId = ScopedWorld.LobbyState->AddWorldPing_Authority(
			TEXT("PING_SENDER_01"),
			TEXT("战术队长"),
			AllTypes[Idx],
			FVector(600.0f, 0.0f, 0.0f),
			FVector::UpVector,
			nullptr,
			15.0f);
		TestTrue(TEXT("AddWorldPing_Authority returns positive PingId"), PingId > 0);
		TestEqual(TEXT("Core LobbyState auto-spawns exactly 1 AMNA_WorldPingActor for replaced sender ping"), ScopedWorld.LobbyState->GetSpawnedWorldPingActors().Num(), 1);
		if (ScopedWorld.LobbyState->GetSpawnedWorldPingActors().Num() == 1)
		{
			AMNA_WorldPingActor* PingActor = ScopedWorld.LobbyState->GetSpawnedWorldPingActors()[0];
			if (TestNotNull(TEXT("Spawned AMNA_WorldPingActor valid"), PingActor))
			{
				UniqueActorShapeMasks.Add(PingActor->GetVisibleShapeComponentMask());
				TestEqual(TEXT("Spawned AMNA_WorldPingActor tracks current PingType"), PingActor->GetTrackedPingType(), AllTypes[Idx]);
			}
		}
	}
	TestEqual(TEXT("Core AMNA_WorldPingActor produces 5 distinct 3D shape masks across 5 ping types"), UniqueActorShapeMasks.Num(), 5);

	// 2b. P0-05 Regression: repeated UpdateFromPingItemAndStyle (including CustomMesh null fallback) MUST reuse MIDs
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_WorldPingActor* MidProbeActor = ScopedWorld.World->SpawnActor<AMNA_WorldPingActor>(
		AMNA_WorldPingActor::StaticClass(), FTransform(FVector(500.0f, 0.0f, 0.0f)), SpawnParams);
	if (TestNotNull(TEXT("MID probe AMNA_WorldPingActor spawned"), MidProbeActor))
	{
		auto FindMeshByName = [MidProbeActor](FName CompName) -> UStaticMeshComponent*
		{
			TArray<UStaticMeshComponent*> Meshes;
			MidProbeActor->GetComponents<UStaticMeshComponent>(Meshes);
			for (UStaticMeshComponent* Comp : Meshes)
			{
				if (Comp && Comp->GetFName() == CompName) return Comp;
			}
			return nullptr;
		};

		UStaticMeshComponent* SphereMeshComp = FindMeshByName(TEXT("SphereBeaconMesh"));
		UStaticMeshComponent* GroundRingComp = FindMeshByName(TEXT("GroundRingMesh"));
		UStaticMeshComponent* CustomMeshComp = FindMeshByName(TEXT("CustomShapeMesh"));
		TestNotNull(TEXT("SphereBeaconMesh component found"), SphereMeshComp);
		TestNotNull(TEXT("GroundRingMesh component found"), GroundRingComp);
		TestNotNull(TEXT("CustomShapeMesh component found"), CustomMeshComp);

		FMNA_WorldPingItem ProbeItem;
		ProbeItem.PingId = 901;
		ProbeItem.SenderStableId = TEXT("MID_PROBE_01");
		ProbeItem.SenderNickname = TEXT("MIDTester");
		ProbeItem.PingType = EMNA_PingType::Location;
		ProbeItem.WorldLocation = FVector(500.0f, 0.0f, 0.0f);
		ProbeItem.SurfaceNormal = FVector::UpVector;
		ProbeItem.DurationSeconds = 15.0f;

		FMNA_WorldPingTypeStyle FallbackCustomStyle;
		FallbackCustomStyle.PingType = EMNA_PingType::Location;
		FallbackCustomStyle.ShapePreset = EMNA_PingVisualShape::CustomMesh;
		FallbackCustomStyle.CustomStaticMesh.Reset();
		FallbackCustomStyle.ThemeColor = FLinearColor(0.15f, 0.85f, 1.0f, 1.0f);
		FallbackCustomStyle.bShowGroundRing = true;

		MidProbeActor->UpdateFromPingItemAndStyle(ProbeItem, FallbackCustomStyle, 1.0);
		TestEqual(TEXT("CustomMesh with null asset falls back cleanly to Sphere"), MidProbeActor->GetAppliedVisualShape(), EMNA_PingVisualShape::Sphere);

		if (SphereMeshComp && GroundRingComp)
		{
			UMaterialInstanceDynamic* InitialSphereMID = Cast<UMaterialInstanceDynamic>(SphereMeshComp->GetMaterial(0));
			UMaterialInstanceDynamic* InitialRingMID = Cast<UMaterialInstanceDynamic>(GroundRingComp->GetMaterial(0));
			TestNotNull(TEXT("SphereBeaconMesh received initial MID"), InitialSphereMID);
			TestNotNull(TEXT("GroundRingMesh received initial MID"), InitialRingMID);

			// Repeated calls with identical fallback style AND updated ThemeColor MUST reuse the exact same MID objects
			for (int32 Repeat = 0; Repeat < 8; ++Repeat)
			{
				FallbackCustomStyle.ThemeColor = (Repeat % 2 == 0)
					? FLinearColor(0.15f, 0.85f, 1.0f, 1.0f)
					: FLinearColor(1.0f, 0.35f, 0.20f, 1.0f);
				MidProbeActor->UpdateFromPingItemAndStyle(ProbeItem, FallbackCustomStyle, 1.0 + Repeat * 0.25);
			}

			TestEqual(TEXT("Repeated UpdateFromPingItemAndStyle with CustomMesh fallback reuses identical Sphere MID pointer"),
				Cast<UMaterialInstanceDynamic>(SphereMeshComp->GetMaterial(0)), InitialSphereMID);
			TestEqual(TEXT("Repeated UpdateFromPingItemAndStyle reuses identical GroundRing MID pointer"),
				Cast<UMaterialInstanceDynamic>(GroundRingComp->GetMaterial(0)), InitialRingMID);
		}

		// Also verify valid loaded CustomMesh reuses identical CustomShapeMesh MID pointer across updates
		if (CustomMeshComp)
		{
			FMNA_WorldPingTypeStyle ValidCustomStyle = FallbackCustomStyle;
			ValidCustomStyle.CustomStaticMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
			MidProbeActor->UpdateFromPingItemAndStyle(ProbeItem, ValidCustomStyle, 5.0);
			if (MidProbeActor->GetAppliedVisualShape() == EMNA_PingVisualShape::CustomMesh)
			{
				UMaterialInstanceDynamic* InitialCustomMID = Cast<UMaterialInstanceDynamic>(CustomMeshComp->GetMaterial(0));
				TestNotNull(TEXT("CustomShapeMesh received initial MID"), InitialCustomMID);
				for (int32 Repeat = 0; Repeat < 5; ++Repeat)
				{
					ValidCustomStyle.ThemeColor = FLinearColor(0.2f * Repeat, 0.9f, 0.4f, 1.0f);
					MidProbeActor->UpdateFromPingItemAndStyle(ProbeItem, ValidCustomStyle, 5.5 + Repeat * 0.25);
				}
				TestEqual(TEXT("Repeated UpdateFromPingItemAndStyle reuses identical CustomShapeMesh MID pointer"),
					Cast<UMaterialInstanceDynamic>(CustomMeshComp->GetMaterial(0)), InitialCustomMID);
			}
		}
		MidProbeActor->Destroy();
	}

	ADefaultPawn* ViewerPawn = ScopedWorld.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector(600.0f, 0.0f, 40.0f)), SpawnParams);
	if (TestNotNull(TEXT("ViewerPawn spawned for distance check"), ViewerPawn))
	{
		const float TouchingDist = AMNA_WorldPingActor::ComputePingDistanceMetersForPawn(ViewerPawn, FVector(600.0f, 0.0f, 0.0f));
		TestNearlyEqual(TEXT("Standing directly over floor ping computes 0.0m surface distance"), TouchingDist, 0.0f, 0.1f);
	}

	ScopedWorld.LobbyState->ClearAllWorldPings_Authority();
	TestEqual(TEXT("ClearAllWorldPings_Authority destroys all auto-spawned AMNA_WorldPingActors"), ScopedWorld.LobbyState->GetSpawnedWorldPingActors().Num(), 0);

	// 3. Off-Screen 2D Edge Projection (including behind-camera hemisphere safety)
	const FVector CamLoc = FVector::ZeroVector;
	const FRotator CamRot = FRotator::ZeroRotator; // Looking along +X, Right is +Y, Up is +Z
	const FVector2D Viewport(1920.0f, 1080.0f);
	const float Margin = 56.0f;

	const FMNA_PingScreenProjectionResult CenterProj = UMNA_WorldPingOverlayWidget::ComputePingEdgeProjection(
		CamLoc, CamRot, 90.0f, Viewport, Margin, FVector(1200.0f, 0.0f, 0.0f));
	TestFalse(TEXT("Dead-ahead ping is on-screen (bIsOffScreen == false)"), CenterProj.bIsOffScreen);
	TestFalse(TEXT("Dead-ahead ping is in front of camera"), CenterProj.bIsBehindCamera);

	const FMNA_PingScreenProjectionResult RightEdgeProj = UMNA_WorldPingOverlayWidget::ComputePingEdgeProjection(
		CamLoc, CamRot, 90.0f, Viewport, Margin, FVector(100.0f, 1200.0f, 0.0f));
	TestTrue(TEXT("90-deg right ping is off-screen"), RightEdgeProj.bIsOffScreen);
	TestNearlyEqual(TEXT("Right off-screen ping clamps cleanly to right margin (1920 - 56)"), static_cast<float>(RightEdgeProj.ClampedScreenPosition.X), 1920.0f - Margin, 0.5f);

	const FMNA_PingScreenProjectionResult BehindLeftProj = UMNA_WorldPingOverlayWidget::ComputePingEdgeProjection(
		CamLoc, CamRot, 90.0f, Viewport, Margin, FVector(-900.0f, -650.0f, 0.0f));
	TestTrue(TEXT("Behind-left ping is off-screen"), BehindLeftProj.bIsOffScreen);
	TestTrue(TEXT("Behind-left ping sets bIsBehindCamera == true"), BehindLeftProj.bIsBehindCamera);
	TestNearlyEqual(TEXT("Behind-left ping clamps to LEFT edge margin (never inverted to right!)"), static_cast<float>(BehindLeftProj.ClampedScreenPosition.X), Margin, 0.5f);

	// 4. 5-Sector Radial Ping Wheel Classifier & Commit Lifecycle
	EMNA_PingType WheelType = EMNA_PingType::Location;
	int32 SectorIdx = -99;
	TestFalse(
		TEXT("Cursor inside deadzone cancels radial selection"),
		UMNA_PingRadialWheelWidget::EvaluateRadialWheelSelection(FVector2D(15.0f, -10.0f), 44.0f, WheelType, SectorIdx));
	TestEqual(TEXT("Deadzone sets OutSectorIndex = -1"), SectorIdx, -1);

	const FVector2D SectorVectors[5] = {
		FVector2D(0.0f, -140.0f),     // Sector 0: Top (Location)
		FVector2D(133.0f, -43.0f),    // Sector 1: Top-Right (Danger)
		FVector2D(82.0f, 113.0f),     // Sector 2: Bottom-Right (Item)
		FVector2D(-82.0f, 113.0f),    // Sector 3: Bottom-Left (Help)
		FVector2D(-133.0f, -43.0f)    // Sector 4: Top-Left (Acknowledge)
	};
	for (int32 ExpectedSector = 0; ExpectedSector < 5; ++ExpectedSector)
	{
		EMNA_PingType ClassifiedType = EMNA_PingType::Location;
		int32 ClassifiedIdx = -1;
		const bool bValid = UMNA_PingRadialWheelWidget::EvaluateRadialWheelSelection(
			SectorVectors[ExpectedSector], 44.0f, ClassifiedType, ClassifiedIdx);
		TestTrue(TEXT("Radial sector outside deadzone selects valid sector"), bValid);
		TestEqual(TEXT("Radial sector index matches clockwise 72-deg layout"), ClassifiedIdx, ExpectedSector);
		TestEqual(TEXT("Radial sector maps to expected EMNA_PingType"), ClassifiedType, AllTypes[ExpectedSector]);
	}

	UMNA_PingRadialWheelWidget* RadialWidget = NewObject<UMNA_PingRadialWheelWidget>(ScopedWorld.World);
	if (TestNotNull(TEXT("UMNA_PingRadialWheelWidget created"), RadialWidget))
	{
		RadialWidget->Initialize();
		TSharedRef<SWidget> RadialSlate = RadialWidget->TakeWidget();
		RadialWidget->OpenWheel(nullptr);
		TestTrue(TEXT("RadialWheel reports IsWheelOpen() == true after OpenWheel"), RadialWidget->IsWheelOpen());

		RadialWidget->UpdateCursorDelta(FVector2D(133.0f, -43.0f));
		EMNA_PingType CommittedType = EMNA_PingType::Location;
		TestTrue(TEXT("CommitAndCloseWheel succeeds on Danger sector"), RadialWidget->CommitAndCloseWheel(CommittedType));
		TestEqual(TEXT("Committed ping type is EMNA_PingType::Danger"), CommittedType, EMNA_PingType::Danger);
		TestFalse(TEXT("RadialWheel closes cleanly after CommitAndCloseWheel"), RadialWidget->IsWheelOpen());
	}

	return true;
}

// ============================================================================
// Feature #4: Reconnect Grace Period Gameplay State Snapshot Handoff
//             (Score + Real ArIsSaveGame Binary Props + Corrupted Bytes + Hooks)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ReconnectGameplayStateSnapshotHandoffTest,
	"MultiNetArch.Reconnect.GameplayStateSnapshotHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ReconnectGameplayStateSnapshotHandoffTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world valid"), ScopedWorld.IsValid()) || !TestNotNull(TEXT("LobbyState valid"), ScopedWorld.LobbyState)) return false;

	const FString TargetStableId = TEXT("SNAPSHOT_HANDOFF_PLAYER_77889900");
	const FVector SavedLoc(2450.0f, -620.0f, 180.0f);

	const auto OldPlayer = ScopedWorld.SpawnConnectedPlayer(TargetStableId, TEXT("断线重连老兵"), true, SavedLoc, true);
	if (!TestTrue(TEXT("Initial disconnecting player spawned"), OldPlayer.IsValid() && OldPlayer.Pawn != nullptr)) return false;

	OldPlayer.PS->SetScore(275.0f);
	OldPlayer.LobbyPlayerComp->SavedGameplayAttributes.Add(TEXT("Gold"), TEXT("1880"));
	OldPlayer.LobbyPlayerComp->SavedGameplayAttributes.Add(TEXT("PrimaryWeapon"), TEXT("Rifle_Tactical_Mk3"));

	// Direct ArIsSaveGame binary serialization & deserialization verification (MNA-P2-30: zero tautological OR assertions)
	TArray<uint8> SaveGameBinaryBytes;
	UMNA_LobbyStateComponent::SerializeObjectSaveGameProperties(OldPlayer.LobbyPlayerComp, SaveGameBinaryBytes);
	TestTrue(TEXT("SerializeObjectSaveGameProperties produces non-empty ArIsSaveGame byte stream"), SaveGameBinaryBytes.Num() > 0);

	UMNA_LobbyPlayerComponent* DirectProbeComp = NewObject<UMNA_LobbyPlayerComponent>(OldPlayer.PS);
	TestNotNull(TEXT("Direct probe LobbyPlayerComponent allocated"), DirectProbeComp);
	if (!DirectProbeComp) return false;

	TestTrue(TEXT("DeserializeObjectSaveGameProperties succeeds on valid ArIsSaveGame stream"),
		UMNA_LobbyStateComponent::DeserializeObjectSaveGameProperties(DirectProbeComp, SaveGameBinaryBytes));
	TestEqual(TEXT("Direct binary ArIsSaveGame restores SavedGameplayAttributes[Gold]"),
		DirectProbeComp->SavedGameplayAttributes.FindRef(TEXT("Gold")), TEXT("1880"));
	TestEqual(TEXT("Direct binary ArIsSaveGame restores SavedGameplayAttributes[PrimaryWeapon]"),
		DirectProbeComp->SavedGameplayAttributes.FindRef(TEXT("PrimaryWeapon")), TEXT("Rifle_Tactical_Mk3"));

	// Corrupted & empty binary payload resilience
	TestFalse(TEXT("DeserializeObjectSaveGameProperties rejects empty byte array"),
		UMNA_LobbyStateComponent::DeserializeObjectSaveGameProperties(DirectProbeComp, TArray<uint8>()));
	const TArray<uint8> CorruptBytes = { 0xFF, 0xFF, 0xFF, 0x7F, 0x01 };
	TestFalse(TEXT("DeserializeObjectSaveGameProperties gracefully rejects corrupted/truncated byte stream"),
		UMNA_LobbyStateComponent::DeserializeObjectSaveGameProperties(DirectProbeComp, CorruptBytes));

	bool bCaptureHookCalled = false;
	bool bRestoreHookCalled = false;
	FMNA_ReconnectPlayerSnapshot RestoredHookSnapshot;

	ScopedWorld.LobbyState->OnCaptureReconnectSnapshotNative.AddLambda(
		[&bCaptureHookCalled](AController* ExitingCtrl, APawn* InPreservedPawn, FMNA_ReconnectPlayerSnapshot& OutSnap)
		{
			bCaptureHookCalled = (ExitingCtrl != nullptr && InPreservedPawn != nullptr);
			OutSnap.CustomKeyValues.Add(TEXT("HeroClass"), TEXT("Vanguard"));
			OutSnap.CustomPayloadBytes = { 0x4D, 0x4E, 0x41, 0x39 };
		});

	ScopedWorld.LobbyState->OnRestoreReconnectSnapshotNative.AddLambda(
		[&bRestoreHookCalled, &RestoredHookSnapshot](APlayerController* NewPC, APawn* InRestoredPawn, const FMNA_ReconnectPlayerSnapshot& InSnap)
		{
			bRestoreHookCalled = (NewPC != nullptr && InRestoredPawn != nullptr);
			RestoredHookSnapshot = InSnap;
		});

	// 1. Disconnect & preserve Pawn + Gameplay Snapshot, then destroy old PC & old PlayerState
	TestTrue(
		TEXT("PreserveDisconnectedPlayerPawn_Authority captures Pawn and Snapshot"),
		ScopedWorld.LobbyState->PreserveDisconnectedPlayerPawn_Authority(OldPlayer.PC, TargetStableId, 60.0f));
	TestTrue(TEXT("OnCaptureReconnectSnapshotNative hook fired during preservation"), bCaptureHookCalled);

	FMNA_ReconnectPlayerSnapshot PendingSnapshot;
	TestTrue(TEXT("FindReconnectPlayerSnapshot finds pending snapshot while disconnected"), ScopedWorld.LobbyState->FindReconnectPlayerSnapshot(TargetStableId, PendingSnapshot));
	TestNearlyEqual(TEXT("Pending snapshot captured PlayerState Score = 275.0"), PendingSnapshot.SavedScore, 275.0f, 0.01f);
	TestEqual(TEXT("Pending snapshot captured HeroClass custom key"), PendingSnapshot.CustomKeyValues.FindRef(TEXT("HeroClass")), TEXT("Vanguard"));
	TestEqual(TEXT("Pending snapshot captured 4 custom payload bytes"), PendingSnapshot.CustomPayloadBytes.Num(), 4);
	TestTrue(TEXT("SetReconnectSnapshotCustomValue_Authority appends extra key"), ScopedWorld.LobbyState->SetReconnectSnapshotCustomValue_Authority(TargetStableId, TEXT("TeamSlot"), TEXT("Alpha_2")));

	ADefaultPawn* PreservedPawn = OldPlayer.Pawn;
	ScopedWorld.GameState->RemovePlayerState(OldPlayer.PS);
	OldPlayer.PC->Destroy();
	OldPlayer.PS->Destroy();

	// 2. Spawn brand-new PC & fresh PlayerState (Score = 0, empty SavedGameplayAttributes) to simulate reconnect
	const auto NewPlayer = ScopedWorld.SpawnConnectedPlayer(TargetStableId, TEXT("断线重连老兵"), true, FVector::ZeroVector, true);
	if (!TestTrue(TEXT("Fresh reconnecting PC & PlayerState spawned"), NewPlayer.IsValid() && NewPlayer.Pawn != nullptr)) return false;

	ADefaultPawn* RedundantLoginPawn = NewPlayer.Pawn;
	TestNearlyEqual(TEXT("Fresh NewPS starts with Score == 0 before snapshot handoff"), NewPlayer.PS->GetScore(), 0.0f, 0.01f);
	TestEqual(TEXT("Fresh NewLobbyComp starts with 0 SavedGameplayAttributes"), NewPlayer.LobbyPlayerComp->SavedGameplayAttributes.Num(), 0);

	const bool bRestored = ScopedWorld.LobbyState->TryRestoreDisconnectedPlayerPawn_Authority(NewPlayer.PC, TargetStableId);
	TestTrue(TEXT("TryRestoreDisconnectedPlayerPawn_Authority succeeded"), bRestored);
	TestTrue(TEXT("NewPC re-possessed original PreservedPawn"), NewPlayer.PC->GetPawn() == PreservedPawn);
	TestTrue(TEXT("Redundant login pawn destroyed on restore"), RedundantLoginPawn->IsActorBeingDestroyed());

	// 3. Verify full gameplay state handoff onto brand-new PlayerState & LobbyPlayerComponent
	TestNearlyEqual(TEXT("NewPS Score restored to 275.0f"), NewPlayer.PS->GetScore(), 275.0f, 0.01f);
	TestEqual(TEXT("SavedGameplayAttributes[Gold] restored via ArIsSaveGame handoff"), NewPlayer.LobbyPlayerComp->SavedGameplayAttributes.FindRef(TEXT("Gold")), TEXT("1880"));
	TestEqual(TEXT("SavedGameplayAttributes[PrimaryWeapon] restored via ArIsSaveGame handoff"), NewPlayer.LobbyPlayerComp->SavedGameplayAttributes.FindRef(TEXT("PrimaryWeapon")), TEXT("Rifle_Tactical_Mk3"));
	TestTrue(TEXT("OnRestoreReconnectSnapshotNative hook fired on reconnect"), bRestoreHookCalled);
	TestEqual(TEXT("CustomKeyValues[HeroClass] handed off to new session"), RestoredHookSnapshot.CustomKeyValues.FindRef(TEXT("HeroClass")), TEXT("Vanguard"));
	TestEqual(TEXT("CustomKeyValues[TeamSlot] handed off to new session"), RestoredHookSnapshot.CustomKeyValues.FindRef(TEXT("TeamSlot")), TEXT("Alpha_2"));
	TestEqual(TEXT("CustomPayloadBytes handed off intact (4 bytes)"), RestoredHookSnapshot.CustomPayloadBytes.Num(), 4);
	TestTrue(TEXT("Restored snapshot carries State_Reconnect_Restored GameplayTag"), RestoredHookSnapshot.StateTags.HasTagExact(MNA_Tags::State_Reconnect_Restored));

	return true;
}

// ============================================================================
// Feature #6: Spectator Mode, Teammate View Target Cycling, Late-Join Hold/Deploy
//             & UMNA_SpectatorHUDWidget Non-Collapsed Auto-Wake (MNA-P0-06)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_SpectatorLateJoinHoldViewCycleAndDeployTest,
	"MultiNetArch.Spectator.LateJoinHoldViewCycleAndDeploy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_SpectatorLateJoinHoldViewCycleAndDeployTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;
	MNA_TestFixtures::FMNA_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world valid"), ScopedWorld.IsValid()) || !TestNotNull(TEXT("LobbyState valid"), ScopedWorld.LobbyState)) return false;

	FMNA_FeatureConfig SpecCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	SpecCfg.bEnableSpectatorSystem = true;
	SpecCfg.bHoldLateJoinersInSpectator = true;
	SpecCfg.bEnableMatchRosterLock = true;
	ConfigGuard.Apply(SpecCfg);

	UMNA_SessionSubsystem* SessionSub = ScopedWorld.GetSessionSubsystem();
	if (!TestNotNull(TEXT("UMNA_SessionSubsystem valid on test GameInstance"), SessionSub)) return false;

	const FString HostId = TEXT("HOST_SPECTATOR_TEST_0001");
	const FString MateId = TEXT("MATE_SPECTATOR_TEST_0002");
	const FString LateId = TEXT("LATE_JOINER_TEST_0003");

	const auto Host = ScopedWorld.SpawnConnectedPlayer(HostId, TEXT("一号房主"), true, FVector(0.0f, 0.0f, 100.0f), true);
	const auto Mate = ScopedWorld.SpawnConnectedPlayer(MateId, TEXT("二号队友"), true, FVector(400.0f, 0.0f, 100.0f), true);
	if (!TestTrue(TEXT("Host and Mate spawned"), Host.IsValid() && Mate.IsValid())) return false;

	// Register initial roster before match lock & transition phase to InGame
	SessionSub->RegisterLobbyMember(HostId);
	SessionSub->RegisterLobbyMember(MateId);
	SessionSub->BeginMatchLockRoster(TArray<FString>{ HostId, MateId });
	ScopedWorld.LobbyState->SetHostStableId_Authority(HostId);
	ScopedWorld.LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::InGame);

	// 1. PreLogin token contract & late-join spectator admission policy
	//    Offline client-computed token MUST be rejected; new unauthenticated late joiner passes only when bHoldLateJoinersInSpectator == true
	const FString ForgedOfflineToken = UMNA_IdentitySubsystem::ComputeIdentityToken(LateId);
	const FString ForgedLateOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *LateId, *ForgedOfflineToken);
	FString ForgedError;
	TestFalse(TEXT("EvaluatePreLogin rejects offline-forged ?MNAToken= even when spectator hold is enabled"),
		SessionSub->EvaluatePreLogin(TEXT("LateNetId"), ForgedLateOptions, ForgedError));
	TestTrue(TEXT("Forged token error mentions identity token validation failure"), ForgedError.Contains(TEXT("持久身份令牌校验失败")));

	// Whitelisted teammate with server-issued CSPRNG reconnect token is allowed during locked match
	const FString IssuedMateToken = SessionSub->IssueReconnectToken_Authority(MateId);
	const FString ValidMateOptions = FString::Printf(TEXT("?StableId=%s?MNAToken=%s"), *MateId, *IssuedMateToken);
	FString MateReconnectError;
	TestTrue(TEXT("EvaluatePreLogin admits whitelisted teammate presenting server-issued reconnect token"),
		SessionSub->EvaluatePreLogin(TEXT("MateNewNetId"), ValidMateOptions, MateReconnectError));

	SpecCfg.bHoldLateJoinersInSpectator = false;
	ConfigGuard.Apply(SpecCfg);
	FString PreLoginError;
	TestFalse(
		TEXT("EvaluatePreLogin rejects mid-match late joiner when bHoldLateJoinersInSpectator == false"),
		SessionSub->EvaluatePreLogin(TEXT("LateNetId"), TEXT(""), PreLoginError));

	SpecCfg.bHoldLateJoinersInSpectator = true;
	ConfigGuard.Apply(SpecCfg);
	PreLoginError.Reset();
	const bool bLatePreLoginAllowed = SessionSub->EvaluatePreLogin(TEXT("LateNetId"), TEXT(""), PreLoginError);
	TestTrue(TEXT("EvaluatePreLogin admits mid-match late joiner into spectator hold"), bLatePreLoginAllowed);

	// 1b. P0-06 Regression: UMNA_SpectatorHUDWidget stays SelfHitTestInvisible when idle & auto-wakes on delegate events
	MNA_TestFixtures::FMNA_ScopedLocalPlayer HostLP(Host.PC);
	MNA_TestFixtures::FMNA_ScopedLocalPlayer MateLP(Mate.PC);
	if (!TestTrue(TEXT("Scoped LocalPlayers attached for Host and Mate"), HostLP.IsValid() && MateLP.IsValid())) return false;

	UMNA_SpectatorHUDWidget* HostSpecHUD = CreateWidget<UMNA_SpectatorHUDWidget>(Host.PC, UMNA_SpectatorHUDWidget::StaticClass());
	UMNA_SpectatorHUDWidget* MateSpecHUD = CreateWidget<UMNA_SpectatorHUDWidget>(Mate.PC, UMNA_SpectatorHUDWidget::StaticClass());
	if (!TestNotNull(TEXT("Host SpectatorHUD created"), HostSpecHUD) || !TestNotNull(TEXT("Mate SpectatorHUD created"), MateSpecHUD)) return false;

	TSharedRef<SWidget> HostSpecSlate = HostSpecHUD->TakeWidget();
	TSharedRef<SWidget> MateSpecSlate = MateSpecHUD->TakeWidget();

	TestEqual(TEXT("Idle Host SpectatorHUD keeps top-level SelfHitTestInvisible (never Collapsed)"),
		HostSpecHUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("Idle Host SpectatorHUD collapses inner banner when 0 spectators waiting"),
		HostSpecHUD->IsShowingSpectatorBanner());
	TestEqual(TEXT("Idle Mate SpectatorHUD keeps top-level SelfHitTestInvisible (never Collapsed)"),
		MateSpecHUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("Idle Mate SpectatorHUD collapses inner banner when not spectating"),
		MateSpecHUD->IsShowingSpectatorBanner());

	// Voluntary spectator toggle on Mate auto-wakes MateSpecHUD via OnSpectatorStateChanged without manual polling
	TestTrue(TEXT("Mate voluntarily enters spectator mode"), ScopedWorld.LobbyState->EnterPlayerSpectator_Authority(Mate.PC, false));
	TestTrue(TEXT("Mate SpectatorHUD auto-wakes banner upon entering spectator mode"), MateSpecHUD->IsShowingSpectatorBanner());
	TestEqual(TEXT("Mate SpectatorHUD stays SelfHitTestInvisible while active"), MateSpecHUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestTrue(TEXT("Mate exits voluntary spectator mode back into play"), ScopedWorld.LobbyState->ExitPlayerSpectatorAndSpawn_Authority(Mate.PC, false));
	TestFalse(TEXT("Mate SpectatorHUD auto-hides inner banner upon exiting spectator mode"), MateSpecHUD->IsShowingSpectatorBanner());
	TestEqual(TEXT("Mate SpectatorHUD remains SelfHitTestInvisible after hiding inner banner"), MateSpecHUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	// 2. Late joiner logs in during InGame -> HandleGameModePostLogin_Authority places them in Spectator Hold
	const auto Late = ScopedWorld.SpawnConnectedPlayer(LateId, TEXT("三号中途加入者"), true, FVector(800.0f, 0.0f, 100.0f), true);
	if (!TestTrue(TEXT("Late joiner spawned"), Late.IsValid())) return false;

	ScopedWorld.LobbyState->HandleGameModePostLogin_Authority(Late.PC);

	TestTrue(TEXT("Late joiner automatically enters Spectator mode"), Late.LobbyPlayerComp->IsSpectating());
	TestTrue(TEXT("Late joiner marked bWaitingForLateJoinDeploy == true"), Late.LobbyPlayerComp->IsWaitingForLateJoinDeploy());
	TestEqual(TEXT("Late joiner OnlineStatus is Spectating"), Late.LobbyPlayerComp->GetOnlineStatus(), EMNA_PlayerOnlineStatus::Spectating);
	TestNull(TEXT("Late joiner temporary login Pawn unpossessed & destroyed"), Late.PC->GetPawn());
	TestEqual(TEXT("GetWaitingSpectatorCount() reports 1 waiting late joiner"), ScopedWorld.LobbyState->GetWaitingSpectatorCount(), 1);

	// P0-06 Host auto-wake assertion: HostSpecHUD automatically popped up when Late joiner entered waiting hold!
	TestTrue(TEXT("Host SpectatorHUD automatically pops up banner when waiting spectator arrives"), HostSpecHUD->IsShowingSpectatorBanner());
	TestEqual(TEXT("Host SpectatorHUD top-level remains SelfHitTestInvisible"), HostSpecHUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	const FMNA_ScoreboardRowData SpecRow = UMNA_ScoreboardWidget::MakeRowDataForPlayer(Late.PS, false, false, 3);
	TestEqual(TEXT("Scoreboard displays [观战待部署] badge for held late joiner"), SpecRow.OnlineStatusText, TEXT("[观战待部署]"));

	// 3. Held late joiner cannot self-exit spectator without Host deployment permission
	TestFalse(
		TEXT("Held late joiner cannot self-exit spectator when bAllowExitLateJoinHold == false"),
		ScopedWorld.LobbyState->ExitPlayerSpectatorAndSpawn_Authority(Late.PC, false));
	TestTrue(TEXT("Late joiner remains spectating"), Late.LobbyPlayerComp->IsSpectating());

	// 4. Cycle spectator view target across live teammates (+1 and -1)
	const FString InitialTargetId = Late.LobbyPlayerComp->GetSpectatedTargetStableId();
	TestTrue(TEXT("Initial spectator target locked onto a live player"), InitialTargetId == HostId || InitialTargetId == MateId);

	TestTrue(TEXT("CyclePlayerSpectatorTarget_Authority(+1) switches to next live teammate"), ScopedWorld.LobbyState->CyclePlayerSpectatorTarget_Authority(Late.PC, 1));
	const FString SecondTargetId = Late.LobbyPlayerComp->GetSpectatedTargetStableId();
	TestNotEqual(TEXT("Cycling +1 selects the other live teammate"), SecondTargetId, InitialTargetId);

	TestTrue(TEXT("CyclePlayerSpectatorTarget_Authority(-1) switches back to previous teammate"), ScopedWorld.LobbyState->CyclePlayerSpectatorTarget_Authority(Late.PC, -1));
	TestEqual(TEXT("Cycling -1 returns to InitialTargetId"), Late.LobbyPlayerComp->GetSpectatedTargetStableId(), InitialTargetId);

	// Verify SpectatorHUDWidget headless text presentation
	UMNA_SpectatorHUDWidget* SpecHUD = CreateWidget<UMNA_SpectatorHUDWidget>(ScopedWorld.World, UMNA_SpectatorHUDWidget::StaticClass());
	if (TestNotNull(TEXT("UMNA_SpectatorHUDWidget created"), SpecHUD))
	{
		TSharedRef<SWidget> SpecSlate = SpecHUD->TakeWidget();
		SpecHUD->ApplySpectatorViewState(true, true, Late.LobbyPlayerComp->GetSpectatedTargetNickname(), false, 1);
		TestTrue(TEXT("SpectatorHUD shows banner while spectating"), SpecHUD->IsShowingSpectatorBanner());
		TestTrue(TEXT("SpectatorHUD header shows active spectated teammate prompt"), SpecHUD->GetDisplayedSpectatorHeaderText().Contains(TEXT("正在观战")));
		TestTrue(TEXT("SpectatorHUD subline shows Mid-Match Spectator Hold text"), SpecHUD->GetDisplayedSpectatorSublineText().Contains(TEXT("等待房主部署上场")));
	}

	// 5. Host deploys waiting spectators -> Late.PC spawns & possesses a live Pawn, joins AllowedMatchPlayers, and HostSpecHUD auto-hides!
	const int32 DeployedCount = ScopedWorld.LobbyState->DeployWaitingSpectators_Authority(Host.PC);
	TestEqual(TEXT("DeployWaitingSpectators_Authority deploys 1 waiting player"), DeployedCount, 1);
	TestFalse(TEXT("Deployed late joiner exits spectator mode"), Late.LobbyPlayerComp->IsSpectating());
	TestFalse(TEXT("Deployed late joiner clears bWaitingForLateJoinDeploy"), Late.LobbyPlayerComp->IsWaitingForLateJoinDeploy());
	TestTrue(TEXT("Deployed late joiner now possesses a live playable Pawn"), Late.PC->GetPawn() != nullptr);
	TestEqual(TEXT("GetWaitingSpectatorCount() drops to 0 after deployment"), ScopedWorld.LobbyState->GetWaitingSpectatorCount(), 0);
	TestTrue(TEXT("Deployed late joiner added to SessionSubsystem AllowedMatchPlayers"), SessionSub->IsAllowedMatchPlayer(LateId));
	TestFalse(TEXT("Host SpectatorHUD auto-hides inner banner once waiting count drops to 0"), HostSpecHUD->IsShowingSpectatorBanner());

	return true;
}

// ============================================================================
// Feature #7: Top-Right Adaptive Weak-Network Warning HUD, Multi-World Isolated
//             UMNA_NetDiagnosticsWorldSubsystem, Jitter Reset & Deinitialize
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_NetDiagnosticsHealthAndPresetsTest,
	"MultiNetArch.NetDiagnostics.HealthThresholdsAndSimPresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMNA_NetDiagnosticsHealthAndPresetsTest::RunTest(const FString& Parameters)
{
	MNA_TestFixtures::FMNA_ScopedFeatureConfigOverride ConfigGuard;

	MNA_TestFixtures::FMNA_ScopedTestWorld::FOptions WorldAOpts;
	WorldAOpts.WorldName = FName(TEXT("MNA_NetDiagWorldA"));
	WorldAOpts.bAttachMockNetDriver = true;
	MNA_TestFixtures::FMNA_ScopedTestWorld WorldA(WorldAOpts);
	if (!TestTrue(TEXT("WorldA with mock NetDriver valid"), WorldA.IsValid()) || !TestNotNull(TEXT("WorldA MockNetDriver valid"), WorldA.MockNetDriver)) return false;

	FMNA_FeatureConfig Cfg = FMNA_FeatureConfig::MakeDefaultPreset();
	Cfg.bEnableNetHealthIndicator = true;
	Cfg.bAlwaysShowNetHealthIndicator = false;
	Cfg.NetWarningPingMs = 120;
	Cfg.NetCriticalPingMs = 220;
	Cfg.NetWarningJitterMs = 35.0f;
	Cfg.NetWarningPacketLossPercent = 2.0f;
	Cfg.NetCriticalPacketLossPercent = 8.0f;
	ConfigGuard.Apply(Cfg);

	// 1. Threshold classification across Ping, Jitter, and Packet Loss
	TestEqual(
		TEXT("32ms / 4ms jitter / 0% loss classified as Good"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(32, 4.0f, 0.0f, Cfg),
		EMNA_NetHealthLevel::Good);
	TestEqual(
		TEXT("145ms ping classified as Warning"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(145, 8.0f, 0.0f, Cfg),
		EMNA_NetHealthLevel::Warning);
	TestEqual(
		TEXT("42ms jitter classified as Warning even with low ping"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(55, 42.0f, 0.0f, Cfg),
		EMNA_NetHealthLevel::Warning);
	TestEqual(
		TEXT("3.5% packet loss classified as Warning"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(60, 6.0f, 3.5f, Cfg),
		EMNA_NetHealthLevel::Warning);
	TestEqual(
		TEXT("260ms ping classified as Critical"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(260, 10.0f, 0.0f, Cfg),
		EMNA_NetHealthLevel::Critical);
	TestEqual(
		TEXT("11.0% packet loss classified as Critical"),
		UMNA_NetDiagnosticsLibrary::EvaluateNetHealthThresholds(70, 8.0f, 11.0f, Cfg),
		EMNA_NetHealthLevel::Critical);

	// 2. Slash-command preset token parser
	EMNA_NetSimPreset Parsed = EMNA_NetSimPreset::Off;
	TestTrue(TEXT("Parses 'mild' -> MildJitter"), UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(TEXT("mild"), Parsed) && Parsed == EMNA_NetSimPreset::MildJitter);
	TestTrue(TEXT("Parses 'high' -> HighLatency"), UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(TEXT("high"), Parsed) && Parsed == EMNA_NetSimPreset::HighLatency);
	TestTrue(TEXT("Parses 'severe' -> SeverePacketLoss"), UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(TEXT("severe"), Parsed) && Parsed == EMNA_NetSimPreset::SeverePacketLoss);
	TestTrue(TEXT("Parses 'off' -> Off"), UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(TEXT("off"), Parsed) && Parsed == EMNA_NetSimPreset::Off);
	TestFalse(TEXT("Rejects unknown token"), UMNA_NetDiagnosticsLibrary::TryParseNetSimPresetToken(TEXT("invalid_mode"), Parsed));

	// 3. Adaptive UMNA_NetHealthWidget keeps top-level SelfHitTestInvisible & toggles inner card visibility
	UMNA_NetHealthWidget* NetWidget = CreateWidget<UMNA_NetHealthWidget>(WorldA.World, UMNA_NetHealthWidget::StaticClass());
	if (!TestNotNull(TEXT("UMNA_NetHealthWidget created"), NetWidget)) return false;
	TSharedRef<SWidget> NetSlate = NetWidget->TakeWidget();

	FMNA_NetHealthSnapshot GoodSnap;
	GoodSnap.PingMs = 24;
	GoodSnap.JitterMs = 2.0f;
	GoodSnap.PacketLossPercent = 0.0f;
	GoodSnap.HealthLevel = EMNA_NetHealthLevel::Good;
	GoodSnap.ActiveSimPreset = EMNA_NetSimPreset::Off;

	NetWidget->ApplyNetHealthSnapshot(GoodSnap);
	TestEqual(TEXT("NetHealthWidget keeps top-level SelfHitTestInvisible when Good"), NetWidget->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("NetHealthWidget hides inner card when Good and bAlwaysShow == false"), NetWidget->IsNetHealthCardVisible());
	TestEqual(TEXT("Good snapshot lights all 4 signal bars"), NetWidget->GetLitSignalBarCount(), 4);
	TestFalse(TEXT("Good snapshot hides alert badge"), NetWidget->IsAlertBadgeVisible());

	FMNA_NetHealthSnapshot WarningSnap = GoodSnap;
	WarningSnap.PingMs = 168;
	WarningSnap.PacketLossPercent = 3.2f;
	WarningSnap.HealthLevel = EMNA_NetHealthLevel::Warning;
	NetWidget->ApplyNetHealthSnapshot(WarningSnap);
	TestEqual(TEXT("NetHealthWidget keeps top-level SelfHitTestInvisible on Warning"), NetWidget->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestTrue(TEXT("NetHealthWidget displays inner card on Warning"), NetWidget->IsNetHealthCardVisible());
	TestTrue(TEXT("NetHealthWidget displays 168 ms in metrics text"), NetWidget->GetDisplayedMetricsText().Contains(TEXT("168 ms")));
	TestEqual(TEXT("Warning snapshot drops to 2 lit signal bars"), NetWidget->GetLitSignalBarCount(), 2);
	TestTrue(TEXT("Warning snapshot shows alert badge"), NetWidget->IsAlertBadgeVisible());

	FMNA_NetHealthSnapshot CriticalSnap = GoodSnap;
	CriticalSnap.PingMs = 310;
	CriticalSnap.PacketLossPercent = 12.5f;
	CriticalSnap.HealthLevel = EMNA_NetHealthLevel::Critical;
	CriticalSnap.ActiveSimPreset = EMNA_NetSimPreset::SeverePacketLoss;
	NetWidget->ApplyNetHealthSnapshot(CriticalSnap);
	TestEqual(TEXT("NetHealthWidget keeps top-level SelfHitTestInvisible on Critical"), NetWidget->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestTrue(TEXT("NetHealthWidget shows inner card on Critical + SeverePacketLoss"), NetWidget->IsNetHealthCardVisible());
	TestTrue(TEXT("NetHealthWidget badge displays critical alert"), NetWidget->GetDisplayedBadgeText().Contains(TEXT("严重高延迟")));
	TestEqual(TEXT("Critical snapshot drops to 1 lit signal bar"), NetWidget->GetLitSignalBarCount(), 1);
	TestTrue(TEXT("Critical snapshot shows alert badge"), NetWidget->IsAlertBadgeVisible());

	// 4. UMNA_NetDiagnosticsWorldSubsystem: NetDriver requirement, multi-world isolation, Severe->Off jitter reset & Deinitialize cleanup
	{
		MNA_TestFixtures::FMNA_ScopedTestWorld::FOptions NoDriverOpts;
		NoDriverOpts.WorldName = FName(TEXT("MNA_NetDiagNoDriverWorld"));
		NoDriverOpts.bSpawnGameState = false;
		NoDriverOpts.bAttachMockNetDriver = false;
		MNA_TestFixtures::FMNA_ScopedTestWorld NoDriverWorld(NoDriverOpts);
		TestFalse(TEXT("ApplyNetSimulationPreset returns false when World has no UNetDriver"),
			UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(NoDriverWorld.World, EMNA_NetSimPreset::MildJitter));
		TestEqual(TEXT("Active preset stays Off when World has no UNetDriver"),
			UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(NoDriverWorld.World), EMNA_NetSimPreset::Off);
	}

	const auto PolledPlayer = WorldA.SpawnConnectedPlayer(TEXT("NETDIAG_LOCAL_01"), TEXT("DiagLocal"));
	if (!TestTrue(TEXT("PolledPlayer spawned on WorldA"), PolledPlayer.IsValid())) return false;
	MNA_TestFixtures::FMNA_ScopedLocalPlayer LocalLP(PolledPlayer.PC);

	UMNA_NetHealthWidget* PolledWidget = CreateWidget<UMNA_NetHealthWidget>(PolledPlayer.PC, UMNA_NetHealthWidget::StaticClass());
	if (!TestNotNull(TEXT("PolledWidget created"), PolledWidget)) return false;
	TSharedRef<SWidget> PolledSlate = PolledWidget->TakeWidget();
	PolledPlayer.ChatCtrl->RegisterNetHealthWidget(PolledWidget);

	TestEqual(TEXT("Registered NetHealthWidget top-level starts SelfHitTestInvisible"), PolledWidget->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("Registered NetHealthWidget inner card starts hidden when NetSim == Off"), PolledWidget->IsNetHealthCardVisible());

#if DO_ENABLE_NET_TEST
	TestTrue(TEXT("ApplyNetSimulationPreset(MildJitter) succeeds on WorldA with NetDriver"),
		UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(WorldA.World, EMNA_NetSimPreset::MildJitter));
	TestEqual(TEXT("WorldA active preset is MildJitter"),
		UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(WorldA.World), EMNA_NetSimPreset::MildJitter);
	TestEqual(TEXT("WorldA NetDriver PktLag updated to 40ms for MildJitter"), WorldA.MockNetDriver->PacketSimulationSettings.PktLag, 40);
	TestEqual(TEXT("WorldA NetDriver PktLagVariance updated to 20ms for MildJitter"), WorldA.MockNetDriver->PacketSimulationSettings.PktLagVariance, 20);
	TestEqual(TEXT("WorldA NetDriver PktLoss updated to 1% for MildJitter"), WorldA.MockNetDriver->PacketSimulationSettings.PktLoss, 1);

	PolledPlayer.ChatCtrl->RefreshNetHealthOverlay(true);
	TestTrue(TEXT("RefreshNetHealthOverlay(true) reveals NetHealthWidget card on MildJitter"), PolledWidget->IsNetHealthCardVisible());
	TestEqual(TEXT("MildJitter simulation promotes sampled health level to Warning"), PolledWidget->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Warning);
	TestEqual(TEXT("MildJitter shows 2 lit amber signal bars"), PolledWidget->GetLitSignalBarCount(), 2);
	TestTrue(TEXT("MildJitter displays '!' alert badge"), PolledWidget->IsAlertBadgeVisible());
	TestTrue(TEXT("MildJitter displays 80 ms preset RTT"), PolledWidget->GetDisplayedMetricsText().Contains(TEXT("80 ms")));

	// Multi-world isolation: WorldB remains Off while WorldA is MildJitter, then diverges independently to SeverePacketLoss
	{
		MNA_TestFixtures::FMNA_ScopedTestWorld::FOptions WorldBOpts;
		WorldBOpts.WorldName = FName(TEXT("MNA_NetDiagWorldB"));
		WorldBOpts.bSpawnGameState = false;
		WorldBOpts.bAttachMockNetDriver = true;
		MNA_TestFixtures::FMNA_ScopedTestWorld WorldB(WorldBOpts);
		if (TestTrue(TEXT("WorldB with mock NetDriver valid"), WorldB.IsValid()) && TestNotNull(TEXT("WorldB MockNetDriver valid"), WorldB.MockNetDriver))
		{
			TestEqual(TEXT("Multi-world isolation: WorldB starts Off despite WorldA being MildJitter"),
				UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(WorldB.World), EMNA_NetSimPreset::Off);

			TestTrue(TEXT("ApplyNetSimulationPreset(SeverePacketLoss) succeeds on WorldB"),
				UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(WorldB.World, EMNA_NetSimPreset::SeverePacketLoss));
			TestEqual(TEXT("WorldB active preset is SeverePacketLoss"),
				UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(WorldB.World), EMNA_NetSimPreset::SeverePacketLoss);
			TestEqual(TEXT("WorldA active preset remains MildJitter (zero cross-world pollution)"),
				UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(WorldA.World), EMNA_NetSimPreset::MildJitter);
			TestEqual(TEXT("WorldB NetDriver PktLag updated to 150ms"), WorldB.MockNetDriver->PacketSimulationSettings.PktLag, 150);
			TestEqual(TEXT("WorldB NetDriver PktLoss updated to 12%"), WorldB.MockNetDriver->PacketSimulationSettings.PktLoss, 12);

			// Verify UMNA_NetDiagnosticsWorldSubsystem::Deinitialize clears NetDriver simulation settings to zero
			UMNA_NetDiagnosticsWorldSubsystem* DiagSubB = UMNA_NetDiagnosticsWorldSubsystem::Get(WorldB.World);
			if (TestNotNull(TEXT("WorldB UMNA_NetDiagnosticsWorldSubsystem valid"), DiagSubB))
			{
				DiagSubB->Deinitialize();
				TestEqual(TEXT("Deinitialize resets active preset to Off"), DiagSubB->GetActiveNetSimulationPreset(), EMNA_NetSimPreset::Off);
				TestEqual(TEXT("Deinitialize clears NetDriver PktLag to 0"), WorldB.MockNetDriver->PacketSimulationSettings.PktLag, 0);
				TestEqual(TEXT("Deinitialize clears NetDriver PktLagVariance to 0"), WorldB.MockNetDriver->PacketSimulationSettings.PktLagVariance, 0);
				TestEqual(TEXT("Deinitialize clears NetDriver PktLoss to 0"), WorldB.MockNetDriver->PacketSimulationSettings.PktLoss, 0);
			}
		}
	}

	// SeverePacketLoss -> Off transition MUST immediately reset SmoothedJitterMs to 0 with no lingering warning
	TestTrue(TEXT("Switch WorldA to SeverePacketLoss"),
		UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(WorldA.World, EMNA_NetSimPreset::SeverePacketLoss));
	PolledWidget->RefreshNetHealthNow();
	TestEqual(TEXT("SeverePacketLoss sampled level is Critical"), PolledWidget->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Critical);
	TestTrue(TEXT("SeverePacketLoss sampled jitter > 0"), PolledWidget->GetLastSnapshot().JitterMs > 0.0f);
	TestTrue(TEXT("SeverePacketLoss card visible"), PolledWidget->IsNetHealthCardVisible());

	TestTrue(TEXT("Switch WorldA back to Off"),
		UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(WorldA.World, EMNA_NetSimPreset::Off));
	PolledWidget->RefreshNetHealthNow();
	TestEqual(TEXT("Severe->Off resets sampled ActiveSimPreset to Off"), PolledWidget->GetLastSnapshot().ActiveSimPreset, EMNA_NetSimPreset::Off);
	TestNearlyEqual(TEXT("Severe->Off immediately resets SmoothedJitterMs to 0.0f"), PolledWidget->GetLastSnapshot().JitterMs, 0.0f, 0.01f);
	TestEqual(TEXT("Severe->Off restores HealthLevel to Good immediately"), PolledWidget->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Good);
	TestFalse(TEXT("Severe->Off auto-hides inner card cleanly"), PolledWidget->IsNetHealthCardVisible());
	TestEqual(TEXT("Top-level visibility stays SelfHitTestInvisible after auto-hide"), PolledWidget->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
#endif

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
