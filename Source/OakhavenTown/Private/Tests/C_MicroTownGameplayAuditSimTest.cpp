// Copyright @Cooker Dev

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AbilitySystemComponent.h"
#include "Actors/CB_EGAMicroTownActors.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "Actors/C_SmartFurnitureActors.h"
#include "Actors/C_TownShowcasePlayerCharacter.h"
#include "Actors/NI_ItemBaseActor.h"
#include "AI/NavigationSystemBase.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CB_EGADialogueInteractableComponent.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/CCB_HitReactionComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SGAS_NPCComponent.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Containers/Ticker.h"
#include "DrawDebugHelpers.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/InputComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Data/NI_ItemDefinition.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGADomainToolsets.h"
#include "EmbodiedGameAgent/CB_EGASocialGraphPortAdapter.h"
#include "EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "Misc/Paths.h"
#include "MovementSet/GASPMoverComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NormalInventory/CB_NIPickupInteractableComponent.h"
#include "OakhavenTownModule.h"
#include "Perception/AIPerceptionSystem.h"
#include "Ports/EGA_CorePorts.h"
#include "SaveGame/CB_PluginSaveData.h"
#include "SaveGame/SGAS_SaveGame.h"
#include "Solvers/EGA_ContextualEvidenceRetriever.h"
#include "Subsystems/CB_SaveBridgeSubsystem.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/CB_EGAWorldSovereigntyToolHandler.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Subsystems/SGAS_SocialGraphSubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Tickable.h"
#include "Types/CCB_Tags.h"
#include "Types/CGAS_Tags.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_ToolsetTypes.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "Types/SGAS_SocialGraphTypes.h"
#include "UI/SDQ_NonBlockingDialogueWidget.h"
#include "UI/SOakhavenNoticeBoardOverlay.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_Tags.h"
#include "Types/MovementTypes.h"
#include "Types/NI_GameplayTags.h"
#include "Types/TagTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace MicroTownAuditSimInternal
{
	struct FAuditDailyPhase
	{
		float HourOfDay = 6.5f;
		const TCHAR* PhaseLabel = TEXT("EarlyMorning");
		float SimulateSeconds = 22.0f;
	};

	static const TArray<FAuditDailyPhase>& GetAuditDailyPhases()
	{
		static const TArray<FAuditDailyPhase> Phases = {
			{ 6.50f,  TEXT("EarlyMorning"),          22.0f },
			{ 8.50f,  TEXT("MorningWork"),           22.0f },
			{ 12.25f, TEXT("MiddayLunch"),           22.0f },
			{ 15.00f, TEXT("AfternoonWorkAndErrands"), 22.0f },
			{ 18.50f, TEXT("EveningTavern"),         22.0f },
			{ 21.50f, TEXT("NightSleep"),            22.0f }
		};
		return Phases;
	}

	static FString EscalationToString(EEGA_CombatEscalationLevel Level)
	{
		switch (Level)
		{
		case EEGA_CombatEscalationLevel::Peaceful: return TEXT("Peaceful");
		case EEGA_CombatEscalationLevel::L1_VerbalWarning: return TEXT("L1_VerbalWarning");
		case EEGA_CombatEscalationLevel::L2_UnarmedBrawl: return TEXT("L2_UnarmedBrawl");
		case EEGA_CombatEscalationLevel::L3_LethalArmed: return TEXT("L3_LethalArmed");
		case EEGA_CombatEscalationLevel::L4_PostCombatSettlement: return TEXT("L4_PostCombatSettlement");
		default: return TEXT("Unknown");
		}
	}

	static UUDSC_TimeWeatherComponent* ResolveTimeWeatherComponent(UWorld* World)
	{
		if (!IsValid(World)) return nullptr;
		if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World))
		{
			if (UUDSC_TimeWeatherComponent* Comp = ControlSub->GetTimeWeatherComponent(); IsValid(Comp)) return Comp;
		}
		if (AGameStateBase* GS = World->GetGameState())
		{
			return GS->FindComponentByClass<UUDSC_TimeWeatherComponent>();
		}
		return nullptr;
	}

	static void ResetNPCEscalationToPeaceful(ACB_EGATownNPCCharacter* NPC)
	{
		if (!IsValid(NPC)) return;
		if (UCB_EGACombatEscalationComponent* EscalationComp = NPC->GetCombatEscalationComponent())
		{
			EscalationComp->IncapacitationState = EEGA_CombatIncapacitationState::Active;
			EscalationComp->RequestEscalateConflict(NPC, nullptr, EEGA_CombatEscalationLevel::Peaceful, NAME_None, 0);
			EscalationComp->EscalationLevel = EEGA_CombatEscalationLevel::Peaceful;
			EscalationComp->ActiveOpponentActor = nullptr;
			EscalationComp->DemandedFineCoins = 0;
			EscalationComp->CurrentOffenseReason = NAME_None;
			EscalationComp->WarningRemainingSeconds = 0.0f;
		}
		if (UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent())
		{
			AgentComp->SetCombatStateAuthoritative(
				EEGA_CombatEscalationLevel::Peaceful,
				EEGA_CombatIncapacitationState::Active);
			AgentComp->ClearActiveDialogueSession();
		}
	}

	static float ResolveGroundZ(UWorld* World, const FVector& ProbeXY, float DefaultZ)
	{
		if (!IsValid(World)) return DefaultZ;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MicroTownAuditGroundProbe), false);
		const FVector Start(ProbeXY.X, ProbeXY.Y, DefaultZ + 300.0f);
		const FVector End(ProbeXY.X, ProbeXY.Y, DefaultZ - 400.0f);
		if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint.Z;
		}
		return DefaultZ;
	}

	/**
	 * Teleports `AC_TownShowcasePlayerCharacter` cleanly across UE 5.9 Mover (`MovementBase != nullptr` floor snap-back
	 * guard): updates actor transform immediately for synchronous queries AND queues `FTeleportEffect` on
	 * `UGASPMoverComponent` (mirroring `C_TownShowcasePlayerCharacter.cpp:683-690`).
	 */
	static void TeleportShowcasePlayer(
		AC_TownShowcasePlayerCharacter* PlayerChar,
		const FVector& NewLoc,
		const FRotator& NewRot)
	{
		if (!IsValid(PlayerChar)) return;
		PlayerChar->SetActorLocationAndRotation(NewLoc, NewRot, false, nullptr, ETeleportType::TeleportPhysics);
		if (UGASPMoverComponent* MoverComp = PlayerChar->GetMoverComponent(); IsValid(MoverComp) && PlayerChar->HasActorBegunPlay())
		{
			TSharedPtr<FTeleportEffect> TeleportEffect = MakeShared<FTeleportEffect>();
			TeleportEffect->TargetLocation = NewLoc;
			TeleportEffect->bUseActorRotation = false;
			TeleportEffect->TargetRotation = NewRot;
			MoverComp->QueueInstantMovementEffect(TeleportEffect);
		}
	}

	static void TeleportShowcasePlayer(
		AC_TownShowcasePlayerCharacter* PlayerChar,
		const FVector& NewLoc)
	{
		if (!IsValid(PlayerChar)) return;
		TeleportShowcasePlayer(PlayerChar, NewLoc, PlayerChar->GetActorRotation());
	}

	static int32 GAuditSimPIEInstanceCounter = 240;

	struct FScopedDuplicatedMicroTownWorld
	{
		UWorld* PlayWorld = nullptr;
		UGameInstance* GameInstance = nullptr;
		UPackage* TransientWorldPkg = nullptr;
		UWorld* PreviousGWorld = nullptr;

		bool Initialize(FAutomationTestBase& Test, const FString& TelemetryOutputDir)
		{
			if (!GEngine) return false;

			static const TCHAR* MicroTownPackagePath = TEXT("/Game/0_Cooker/Maps/L_EGA_MicroTown");
			UPackage* SourcePackage = LoadPackage(nullptr, MicroTownPackagePath, LOAD_None);
			if (!IsValid(SourcePackage))
			{
				Test.AddError(FString::Printf(TEXT("Failed to load package %s"), MicroTownPackagePath));
				return false;
			}

			UWorld* SourceWorld = UWorld::FindWorldInPackage(SourcePackage);
			if (!IsValid(SourceWorld))
			{
				Test.AddError(FString::Printf(TEXT("Failed to find UWorld inside %s"), MicroTownPackagePath));
				return false;
			}

			const FString DupPkgName = FString::Printf(TEXT("/Temp/L_EGA_MicroTown_AuditSim_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			TransientWorldPkg = CreatePackage(*DupPkgName);
			if (!IsValid(TransientWorldPkg)) return false;
			TransientWorldPkg->AddToRoot();

			FObjectDuplicationParameters DupParams = InitStaticDuplicateObjectParams(
				SourceWorld,
				TransientWorldPkg,
				SourceWorld->GetFName(),
				RF_AllFlags & ~RF_Standalone,
				SourceWorld->GetClass(),
				EDuplicateMode::PIE);
			DupParams.PortFlags = PPF_DuplicateForPIE;
			PlayWorld = Cast<UWorld>(StaticDuplicateObjectEx(DupParams));
			if (!IsValid(PlayWorld))
			{
				Test.AddError(TEXT("StaticDuplicateObjectEx failed for L_EGA_MicroTown"));
				return false;
			}
			PlayWorld->StreamingLevelsPrefix = UWorld::BuildPIEPackagePrefix(++GAuditSimPIEInstanceCounter);
			PlayWorld->ClearFlags(RF_Standalone);

			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!IsValid(GameInstance)) return false;
			GameInstance->AddToRoot();
			GameInstance->InitializeStandalone();

			PlayWorld->WorldType = EWorldType::Game;
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = GameInstance;
			WorldContext.SetCurrentWorld(PlayWorld);
			PlayWorld->SetGameInstance(GameInstance);

			PreviousGWorld = GWorld;
			GWorld = PlayWorld;

			FWorldInitializationValues IVS;
			IVS.ShouldSimulatePhysics(true)
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.RequiresHitProxies(false)
				.CreateNavigation(false)
				.CreateAISystem(true)
				.EnableTraceCollision(true);
			PlayWorld->InitWorld(IVS);

			if (UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PlayWorld))
			{
				TelemetrySub->SetOutputDirectoryOverrideForTesting(TelemetryOutputDir);
				TelemetrySub->SetLiveTelemetryEnabled(true);
			}

			const FURL EmptyURL;
			PlayWorld->SetGameMode(EmptyURL);
			PlayWorld->InitializeActorsForPlay(EmptyURL);

			FNavigationSystem::AddNavigationSystemToWorld(
				*PlayWorld,
				FNavigationSystemRunMode::GameMode,
				PlayWorld->GetWorldSettings() ? PlayWorld->GetWorldSettings()->GetNavigationSystemConfig() : nullptr,
				/*bInitializeForWorld=*/true,
				/*bOverridePreviousNavSys=*/false);

			PlayWorld->BeginPlay();
			return true;
		}

		~FScopedDuplicatedMicroTownWorld()
		{
			if (IsValid(PlayWorld))
			{
				if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(PlayWorld))
				{
					MemSub->CloseSession();
				}
				PlayWorld->EndPlay(EEndPlayReason::Quit);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(PlayWorld);
				}
				PlayWorld->DestroyWorld(/*bInformEngineOfWorld=*/false);
				PlayWorld = nullptr;
			}

			if (IsValid(GameInstance))
			{
				GameInstance->Shutdown();
				GameInstance->RemoveFromRoot();
				GameInstance = nullptr;
			}

			if (IsValid(TransientWorldPkg))
			{
				TransientWorldPkg->RemoveFromRoot();
				TransientWorldPkg = nullptr;
			}

			GWorld = PreviousGWorld;
		}
	};

	static void RunScenario30_V5EpistemicFogAndScarceFlour(
		UWorld* PlayWorld,
		UCB_EGATownDirectorWorldSubsystem* TownDirector,
		UEGA_LiveTelemetryWorldSubsystem* TelemetrySub)
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(MemSub) && IsValid(Bram))
		{
			ACB_EGAMicroTownSmartPropActor* FlourSackProp = nullptr;
			UEGA_SmartObjectAffordanceComponent* FlourSackAff = nullptr;
			ACB_EGAMicroTownSmartPropActor* PantryCrateProp = nullptr;

			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(PlayWorld); It; ++It)
			{
				ACB_EGAMicroTownSmartPropActor* Prop = *It;
				if (!IsValid(Prop)) continue;
				UEGA_SmartObjectAffordanceComponent* Aff = Prop->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
				if (!IsValid(Aff)) continue;
				if (Aff->ObjectId == FName(TEXT("Mill_FlourSack_01")) || Prop->GetName().Contains(TEXT("Mill_FlourSack_01"), ESearchCase::IgnoreCase))
				{
					FlourSackProp = Prop;
					FlourSackAff = Aff;
				}
				else if (Aff->ObjectId == FName(TEXT("Pantry_PerishableCrate_01")) || Prop->GetName().Contains(TEXT("Pantry_PerishableCrate_01"), ESearchCase::IgnoreCase))
				{
					PantryCrateProp = Prop;
				}
			}

			bool bPerishableTransitionOk = false;
			if (IsValid(PantryCrateProp) && PantryCrateProp->bPerishableStock && PantryCrateProp->PerishAfterSimHours > 0.0f)
			{
				const bool bDay5StateOk =
					PantryCrateProp->IsStockSpoiled()
					|| (PantryCrateProp->GetRemainingFreshnessSimHours() > 0.0f);

				const bool bOrigPerishable = PantryCrateProp->bPerishableStock;
				const float OrigPerishAfter = PantryCrateProp->PerishAfterSimHours;
				const bool bOrigSpoiled = PantryCrateProp->bStockSpoiled;
				const double OrigDeadline = PantryCrateProp->PerishDeadlineSimHours;
				const int32 OrigPantryStock = PantryCrateProp->GetVisualStockCount();
				const double StartSimHours = FMath::Max(10.0, HarnessSub->GetCurrentAuthoritativeSimTimeHours());

				PantryCrateProp->ConfigurePerishableStock(OrigPerishAfter);
				const bool bFreshConfiguredOk =
					!PantryCrateProp->IsStockSpoiled()
					&& (PantryCrateProp->GetRemainingFreshnessSimHours() > 0.0f);
				const bool bEarlyNotSpoiled =
					!PantryCrateProp->EvaluatePerishableSpoilageAuthoritative(StartSimHours)
					&& !PantryCrateProp->IsStockSpoiled();
				const bool bExpiredSpoiled =
					PantryCrateProp->EvaluatePerishableSpoilageAuthoritative(
						StartSimHours + static_cast<double>(OrigPerishAfter) + 1.0)
					&& PantryCrateProp->IsStockSpoiled()
					&& FMath::IsNearlyZero(PantryCrateProp->GetRemainingFreshnessSimHours(), 0.001f)
					&& (PantryCrateProp->GetVisualStockCount() == 0);

				bPerishableTransitionOk = bDay5StateOk && bFreshConfiguredOk && bEarlyNotSpoiled && bExpiredSpoiled;

				PantryCrateProp->bPerishableStock = bOrigPerishable;
				PantryCrateProp->PerishAfterSimHours = OrigPerishAfter;
				PantryCrateProp->bStockSpoiled = bOrigSpoiled;
				PantryCrateProp->VisualStockCount = 0;
				if (!bOrigSpoiled && OrigPantryStock > 0)
				{
					PantryCrateProp->TryAddStockAuthoritative(OrigPantryStock, nullptr);
				}
				PantryCrateProp->VisualStockCount = OrigPantryStock;
				PantryCrateProp->PerishDeadlineSimHours = OrigDeadline;
				if (UEGA_SmartObjectAffordanceComponent* PantryAff = PantryCrateProp->GetAffordanceComponent())
				{
					PantryAff->SetTrackedStockAuthoritative(OrigPantryStock, PantryCrateProp->GetMaxVisualStock());
				}
				PantryCrateProp->SyncStockSlotMeshVisibility();
				PantryCrateProp->RefreshInteractionPrompt();
			}

			const bool bScarceFlourAndPantryExistOk =
				IsValid(FlourSackProp)
				&& IsValid(FlourSackAff)
				&& IsValid(PantryCrateProp)
				&& bPerishableTransitionOk;

			bool bOutOfSightFogOk = false;
			bool bInSightDirectOk = false;
			bool bSilentMutationNonLeakOk = false;
			bool bBridgeFogScoutAndInvOk = false;

			if (IsValid(FlourSackProp) && IsValid(FlourSackAff))
			{
				ACB_EGATownNPCCharacter* TomForFog = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
				const FVector BramOrigLoc = Bram->GetActorLocation();
				const FVector TomOrigLoc = IsValid(TomForFog) ? TomForFog->GetActorLocation() : FVector::ZeroVector;
				const int32 OrigStock = FlourSackAff->GetTrackedStockCount();
				const int32 MaxStock = FMath::Max(4, FlourSackProp->GetMaxVisualStock());
				FlourSackAff->SetTrackedStockAuthoritative(3, MaxStock);
				MemSub->ClearAllPerceivedWorldFacts();

				const FVector FlourLoc = FlourSackProp->GetActorLocation();
				if (IsValid(TomForFog))
				{
					TomForFog->SetActorLocation(FlourLoc + FVector(-120.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				}

				FEGA_ToolCallContext BramFogCtx;
				BramFogCtx.World = PlayWorld;
				BramFogCtx.CallerNPCId = Bram->NPCId;
				BramFogCtx.CallerActor = Bram;
				BramFogCtx.BrainMode = EEGA_BrainMode::Autonomous;

				Bram->SetActorLocation(FlourLoc + FVector(2600.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				const FEGA_ToolExecutionOutcome UnseenOut = ToolsetReg->ExecuteToolCall(
					BramFogCtx,
					TEXT("world_search_affordances"),
					TEXT("{\"keyword\":\"Mill_FlourSack_01\",\"max_distance_cm\":6000}"));
				bOutOfSightFogOk =
					UnseenOut.bSuccess
					&& UnseenOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
					&& UnseenOut.ResultJson.Contains(TEXT("\"tracked_stock\":-1"))
					&& UnseenOut.ResultJson.Contains(TEXT("unknown_until_visited_or_asked"));

				// EGA v5.0.1 [P1-2]: Out-of-sight world_scout_risk & inv_query_target enforce Fog-of-War cleanly.
				const FEGA_ToolExecutionOutcome UnseenScoutOut = ToolsetReg->ExecuteToolCall(
					BramFogCtx,
					TEXT("world_scout_risk"),
					TEXT("{\"target_object_id\":\"Mill_FlourSack_01\"}"));
				const bool bUnseenScoutFogOk =
					UnseenScoutOut.bSuccess
					&& UnseenScoutOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
					&& UnseenScoutOut.ResultJson.Contains(TEXT("\"stock_count\":-1"))
					&& UnseenScoutOut.ResultJson.Contains(TEXT("\"awake_witness_count\":-1"))
					&& UnseenScoutOut.ResultJson.Contains(TEXT("\"risk_level\":\"unknown_until_visited_or_asked\""));

				bool bOutOfSightInvQueryFogOk = false;
				if (IsValid(TomForFog))
				{
					const FEGA_ToolExecutionOutcome BlindWalletOut = ToolsetReg->ExecuteToolCall(
						BramFogCtx,
						TEXT("inv_query_target"),
						TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"scope\":\"visible_or_wallet\"}"));
					const FEGA_ToolExecutionOutcome BlindFullSearchOut = ToolsetReg->ExecuteToolCall(
						BramFogCtx,
						TEXT("inv_query_target"),
						TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"scope\":\"full_search\"}"));
					const FEGA_ToolExecutionOutcome BlindShopCatalogOut = ToolsetReg->ExecuteToolCall(
						BramFogCtx,
						TEXT("inv_query_target"),
						TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"scope\":\"public_shop_catalog\"}"));
					bOutOfSightInvQueryFogOk =
						!BlindWalletOut.bSuccess
						&& BlindWalletOut.ErrorCode.Equals(TEXT("TargetOutOfSensorySight"), ESearchCase::IgnoreCase)
						&& !BlindFullSearchOut.bSuccess
						&& BlindFullSearchOut.ErrorCode.Equals(TEXT("TargetOutOfSensorySight"), ESearchCase::IgnoreCase)
						&& BlindShopCatalogOut.bSuccess
						&& BlindShopCatalogOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
						&& BlindShopCatalogOut.ResultJson.Contains(TEXT("\"catalog_count\":-1"))
						&& BlindShopCatalogOut.ResultJson.Contains(TEXT("unknown_until_visited_or_asked"));
				}

				Bram->SetActorLocation(FlourLoc + FVector(160.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				const FEGA_ToolExecutionOutcome SeenOut = ToolsetReg->ExecuteToolCall(
					BramFogCtx,
					TEXT("world_search_affordances"),
					TEXT("{\"keyword\":\"Mill_FlourSack_01\",\"max_distance_cm\":6000}"));
				FEGA_PerceivedWorldFact DirectFact;
				bInSightDirectOk =
					SeenOut.bSuccess
					&& SeenOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":true"))
					&& SeenOut.ResultJson.Contains(TEXT("\"tracked_stock\":3"))
					&& MemSub->FindPerceivedWorldFact(Bram->NPCId, FName(TEXT("Mill_FlourSack_01")), FName(TEXT("affordance_state")), DirectFact)
					&& FMath::IsNearlyEqual(DirectFact.Confidence01, 1.0f, 0.01f);

				Bram->SetActorLocation(FlourLoc + FVector(2600.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				FlourSackAff->SetTrackedStockAuthoritative(0, MaxStock);
				const FEGA_ToolExecutionOutcome AfterSilentMutOut = ToolsetReg->ExecuteToolCall(
					BramFogCtx,
					TEXT("world_search_affordances"),
					TEXT("{\"keyword\":\"Mill_FlourSack_01\",\"max_distance_cm\":6000}"));
				bSilentMutationNonLeakOk =
					AfterSilentMutOut.bSuccess
					&& AfterSilentMutOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
					&& AfterSilentMutOut.ResultJson.Contains(TEXT("\"tracked_stock\":-1"))
					&& AfterSilentMutOut.ResultJson.Contains(TEXT("stock=3"))
					&& !AfterSilentMutOut.ResultJson.Contains(TEXT("stock=0"));

				const FEGA_ToolExecutionOutcome AfterSilentMutScoutOut = ToolsetReg->ExecuteToolCall(
					BramFogCtx,
					TEXT("world_scout_risk"),
					TEXT("{\"target_object_id\":\"Mill_FlourSack_01\"}"));
				const bool bScoutNonLeakOk =
					AfterSilentMutScoutOut.bSuccess
					&& AfterSilentMutScoutOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
					&& AfterSilentMutScoutOut.ResultJson.Contains(TEXT("\"stock_count\":-1"))
					&& AfterSilentMutScoutOut.ResultJson.Contains(TEXT("\"awake_witness_count\":-1"))
					&& AfterSilentMutScoutOut.ResultJson.Contains(TEXT("stock=3"))
					&& !AfterSilentMutScoutOut.ResultJson.Contains(TEXT("stock=0"));

				bBridgeFogScoutAndInvOk = bUnseenScoutFogOk && bOutOfSightInvQueryFogOk && bScoutNonLeakOk;

				FlourSackAff->SetTrackedStockAuthoritative(FMath::Max(0, OrigStock), MaxStock);
				Bram->SetActorLocation(BramOrigLoc, false, nullptr, ETeleportType::TeleportPhysics);
				if (IsValid(TomForFog))
				{
					TomForFog->SetActorLocation(TomOrigLoc, false, nullptr, ETeleportType::TeleportPhysics);
				}
			}

			TMap<FString, FString> S30Extra;
			S30Extra.Add(TEXT("scarce_flour_and_pantry_ok"), bScarceFlourAndPantryExistOk ? TEXT("true") : TEXT("false"));
			S30Extra.Add(TEXT("out_of_sight_fog_ok"), bOutOfSightFogOk ? TEXT("true") : TEXT("false"));
			S30Extra.Add(TEXT("in_sight_direct_ok"), bInSightDirectOk ? TEXT("true") : TEXT("false"));
			S30Extra.Add(TEXT("silent_mutation_nonleak_ok"), bSilentMutationNonLeakOk ? TEXT("true") : TEXT("false"));
			S30Extra.Add(TEXT("bridge_fog_scout_and_inv_ok"), bBridgeFogScoutAndInvOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_30_v5_epistemic_fog_and_scarce_flour"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 30 EGA v5 Epistemic Fog-of-War, Scarce Mill Flour & Perishable Pantry Verification"),
				S30Extra);

			if (!bScarceFlourAndPantryExistOk || !bOutOfSightFogOk || !bInSightDirectOk || !bSilentMutationNonLeakOk || !bBridgeFogScoutAndInvOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario30_v5_epistemic_fog_or_flour_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 30 failed: Props=%d Fog=%d Direct=%d NonLeak=%d BridgeFog=%d"),
						bScarceFlourAndPantryExistOk ? 1 : 0, bOutOfSightFogOk ? 1 : 0,
						bInSightDirectOk ? 1 : 0, bSilentMutationNonLeakOk ? 1 : 0,
						bBridgeFogScoutAndInvOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario30_prerequisites_missing"),
				NAME_None,
				TEXT("HarnessSub, ToolsetReg, MemSub, or Bram missing for Scenario 30"));
		}
	}

	static void RunScenario31_V5StationParityProposalAndReceipt(
		UWorld* PlayWorld,
		UCB_EGATownDirectorWorldSubsystem* TownDirector,
		UEGA_LiveTelemetryWorldSubsystem* TelemetrySub,
		AC_TownShowcasePlayerCharacter* PlayerChar,
		UNI_InventoryBaseComponent* PlayerInv,
		const TArray<ACB_EGATownNPCCharacter*>& AllTownNPCs)
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;
		UNI_InventoryBaseComponent* NoraInv = IsValid(Nora) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Nora) : nullptr;
		UNI_InventoryBaseComponent* S31PlayerInv = IsValid(PlayerInv) ? PlayerInv : UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);
		UEGA_AgentComponent* BramAgent = IsValid(Bram) ? Bram->GetAgentComponent() : nullptr;

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(Bram) && IsValid(Tom) && IsValid(Nora)
			&& IsValid(BramInv) && IsValid(NoraInv) && IsValid(S31PlayerInv) && IsValid(BramAgent))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}
			HarnessSub->ClearEpistemicContractRuntimeState();
			BramAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());

			ACB_EGAMicroTownSmartPropActor* StoveProp = nullptr;
			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(PlayWorld); It; ++It)
			{
				ACB_EGAMicroTownSmartPropActor* Prop = *It;
				if (!IsValid(Prop)) continue;
				UEGA_SmartObjectAffordanceComponent* Aff = Prop->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
				if (IsValid(Aff) && (Aff->ObjectId == FName(TEXT("Stove_HearthTavern_01"))
					|| Prop->GetName().Contains(TEXT("Stove_HearthTavern_01"), ESearchCase::IgnoreCase)))
				{
					StoveProp = Prop;
					break;
				}
			}

			bool bUnauthStationBlockedOk = false;
			bool bNonShopBarterConsentBlockedOk = false;
			bool bFacilityProposalAuthGrantedOk = false;
			bool bNpcStationCraftAndSingleReceiptOk = false;
			bool bPlayerStationParityTakeoverOk = false;
			bool bTwoSidedPrivateBarterOk = false;

			if (IsValid(StoveProp))
			{
				const FVector StoveLoc = StoveProp->GetActorLocation();
				Bram->SetActorLocation(StoveLoc + FVector(150.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				Tom->SetActorLocation(StoveLoc + FVector(-150.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				Nora->SetActorLocation(StoveLoc + FVector(280.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, StoveLoc + FVector(0.0f, 160.0f, 0.0f));

				if (BramInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact) < 2)
				{
					BramInv->TryAddItemByTag(OakhavenTags::Item_Flour, 2);
				}
				if (NoraInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact) < 2)
				{
					NoraInv->TryAddItemByTag(OakhavenTags::Item_Food_Apple, 2);
				}
				BramInv->SetMoney(120);

				FEGA_ToolCallContext BramStationCtx;
				BramStationCtx.World = PlayWorld;
				BramStationCtx.CallerNPCId = Bram->NPCId;
				BramStationCtx.CallerActor = Bram;
				BramStationCtx.InterlocutorEntityId = Tom->NPCId;
				BramStationCtx.InterlocutorActor = Tom;
				BramStationCtx.BrainMode = EEGA_BrainMode::Interactive;

				FString UnauthErrCode;
				FString UnauthReason;
				const bool bCanUnauth = StoveProp->CanActorExecuteStationRecipe(
					Bram, Bram->NPCId, FName(TEXT("bake_rye_bread")), UnauthErrCode, UnauthReason);
				const FEGA_ToolExecutionOutcome UnauthToolOut = ToolsetReg->ExecuteToolCall(
					BramStationCtx,
					TEXT("station_execute_recipe"),
					TEXT("{\"recipe_id\":\"bake_rye_bread\"}"));
				bUnauthStationBlockedOk = !bCanUnauth && !UnauthToolOut.bSuccess;

				FEGA_ToolCallContext BramToNoraCtx = BramStationCtx;
				BramToNoraCtx.InterlocutorEntityId = Nora->NPCId;
				BramToNoraCtx.InterlocutorActor = Nora;
				const FString AppleTagStr = OakhavenTags::Item_Food_Apple.GetTag().ToString();
				const FEGA_ToolExecutionOutcome UnconsentedBarterOut = ToolsetReg->ExecuteToolCall(
					BramToNoraCtx,
					TEXT("inv_barter_exchange"),
					FString::Printf(TEXT("{\"target_entity_id\":\"NPC_MT_ElderNora\",\"give_gold\":10,\"give_item_tag\":\"\",\"give_item_qty\":0,\"receive_gold\":0,\"receive_item_tag\":\"%s\",\"receive_item_qty\":1,\"reason\":\"unconsented_barter\"}"), *AppleTagStr));
				bNonShopBarterConsentBlockedOk =
					!UnconsentedBarterOut.bSuccess
					&& UnconsentedBarterOut.ErrorCode.Equals(TEXT("BilateralConsentRequired"), ESearchCase::IgnoreCase);

				const FEGA_ToolExecutionOutcome ProposeOut = ToolsetReg->ExecuteToolCall(
					BramStationCtx,
					TEXT("contract_propose"),
					TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"kind\":\"FacilityAccess\",\"target_object_id\":\"Stove_HearthTavern_01\",\"offer_gold\":6,\"duration_hours\":4,\"terms_summary\":\"Rent hearth stove to bake bread\"}"));

				FGuid FacilityPropId;
				for (const FEGA_BilateralProposal& P : HarnessSub->QueryCommitmentProposalsForEntity(Bram->NPCId, true))
				{
					if (P.Kind == EEGA_ProposalKind::FacilityAccess && P.TargetStationOrObjectId == FName(TEXT("Stove_HearthTavern_01")))
					{
						FacilityPropId = P.ProposalId;
						break;
					}
				}

				FEGA_ToolCallContext TomCtx;
				TomCtx.World = PlayWorld;
				TomCtx.CallerNPCId = Tom->NPCId;
				TomCtx.CallerActor = Tom;
				TomCtx.InterlocutorEntityId = Bram->NPCId;
				TomCtx.InterlocutorActor = Bram;
				TomCtx.BrainMode = EEGA_BrainMode::Interactive;

				const FString FacilityPropIdStr = FacilityPropId.ToString(EGuidFormats::DigitsWithHyphens);
				const FEGA_ToolExecutionOutcome RespondOut = ToolsetReg->ExecuteToolCall(
					TomCtx,
					TEXT("contract_respond_proposal"),
					FString::Printf(TEXT("{\"proposal_id\":\"%s\",\"decision\":\"accept\"}"), *FacilityPropIdStr));

				bFacilityProposalAuthGrantedOk =
					ProposeOut.bSuccess
					&& FacilityPropId.IsValid()
					&& RespondOut.bSuccess
					&& HarnessSub->HasActiveStandingAuthorization(
						Bram->NPCId,
						Tom->NPCId,
						FName(TEXT("Stove_HearthTavern_01")),
						FName(TEXT("use")),
						HarnessSub->GetCurrentAuthoritativeSimTimeHours());

				FEGA_AgentTask BakeTask;
				BakeTask.TaskId = TEXT("Task_S31_BakeRyeBread");
				BakeTask.Title = TEXT("Bake 2 rye bread at tavern stove");
				BakeTask.PrincipalEntityId = Bram->NPCId.ToString();
				BakeTask.Priority01 = 0.95f;
				BakeTask.Status = EEGA_AgentTaskStatus::InProgress;
				BakeTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::CraftOutput;
				BakeTask.CompletionPredicate.SubjectItemOrTag = OakhavenTags::Item_Food_Bread.GetTag().GetTagName();
				BakeTask.CompletionPredicate.RequiredQuantity = 2;
				BramAgent->CreateOrUpdateAgentTask(BakeTask);

				const int32 BramFlourBefore = BramInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact);
				const int32 BramBreadBefore = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
				int32 NpcCraftReceiptCount = 0;
				const FDelegateHandle NpcReceiptHandle = HarnessSub->OnWorldActionReceiptEmittedNative.AddLambda(
					[&NpcCraftReceiptCount](const FEGA_WorldActionReceipt& R)
					{
						if (R.Kind == EEGA_WorldReceiptKind::CraftOutput) ++NpcCraftReceiptCount;
					});

				const FEGA_ToolExecutionOutcome NpcCraftOut = ToolsetReg->ExecuteToolCall(
					BramStationCtx,
					TEXT("station_execute_recipe"),
					TEXT("{\"recipe_id\":\"bake_rye_bread\"}"));
				HarnessSub->OnWorldActionReceiptEmittedNative.Remove(NpcReceiptHandle);

				FEGA_AgentTask BakeSnap;
				const bool bBakeTaskStillOpen = BramAgent->GetHighestPriorityOpenTask(BakeSnap)
					&& BakeSnap.TaskId == TEXT("Task_S31_BakeRyeBread");
				bNpcStationCraftAndSingleReceiptOk =
					NpcCraftOut.bSuccess
					&& (BramInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact) == BramFlourBefore - 1)
					&& (BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact) == BramBreadBefore + 2)
					&& (NpcCraftReceiptCount == 1)
					&& !bBakeTaskStillOpen;

				FEGA_BilateralProposal PlayerFacilityProp;
				PlayerFacilityProp.Kind = EEGA_ProposalKind::FacilityAccess;
				PlayerFacilityProp.ProposerEntityId = FName(TEXT("Player_Local"));
				PlayerFacilityProp.TargetEntityId = Tom->NPCId;
				PlayerFacilityProp.TargetStationOrObjectId = FName(TEXT("Stove_HearthTavern_01"));
				PlayerFacilityProp.OfferGold = 6;
				PlayerFacilityProp.AuthorizationDurationSimHours = 4.0f;
				PlayerFacilityProp.TermsSummary = TEXT("Player rents tavern hearth");
				FString PlayerPropErr;
				FGuid PlayerAuthId;
				const bool bPlayerPropOk = HarnessSub->SubmitCommitmentProposal(PlayerFacilityProp, PlayerPropErr)
					&& HarnessSub->RespondToCommitmentProposal(
						PlayerFacilityProp.ProposalId, Tom->NPCId, EEGA_ProposalStatus::Accepted, TEXT(""), PlayerAuthId, PlayerPropErr);

				if (S31PlayerInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact) < 1)
				{
					S31PlayerInv->TryAddItemByTag(OakhavenTags::Item_Flour, 1);
				}
				const int32 PlayerFlourBefore = S31PlayerInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact);
				const int32 PlayerBreadBefore = S31PlayerInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
				int32 PlayerCraftReceiptCount = 0;
				const FDelegateHandle PlayerReceiptHandle = HarnessSub->OnWorldActionReceiptEmittedNative.AddLambda(
					[&PlayerCraftReceiptCount](const FEGA_WorldActionReceipt& R)
					{
						if (R.Kind == EEGA_WorldReceiptKind::CraftOutput) ++PlayerCraftReceiptCount;
					});

				const FEGA_StationExecutionResult PlayerCraftRes = StoveProp->ExecuteStationRecipeAuthoritative(
					PlayerChar,
					FName(TEXT("Player_Local")),
					FName(TEXT("bake_rye_bread")));
				HarnessSub->OnWorldActionReceiptEmittedNative.Remove(PlayerReceiptHandle);

				bPlayerStationParityTakeoverOk =
					bPlayerPropOk
					&& PlayerAuthId.IsValid()
					&& PlayerCraftRes.bSucceeded
					&& PlayerCraftRes.EmittedReceiptId.IsValid()
					&& (PlayerCraftReceiptCount == 1)
					&& (S31PlayerInv->GetItemCountByTag(OakhavenTags::Item_Flour, ENI_InventoryTagMatch::Exact) == PlayerFlourBefore - 1)
					&& (S31PlayerInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact) == PlayerBreadBefore + 2);

				// EGA v5.0.1 [P0-2]: Two-sided PrivateBarter enforcement (0-gold & one-way takes MUST fail with BilateralConsentRequired; full 20g swap MUST succeed).
				if (UNI_InventoryBaseComponent* TomInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(Tom))
				{
					const int32 OrigBramGold = BramInv->GetMoney();
					const int32 OrigTomGold = TomInv->GetMoney();
					const int32 OrigBramBread = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
					const int32 OrigTomBread = TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);

					if (BramInv->GetMoney() < 30) BramInv->SetMoney(60);
					if (TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact) < 1)
					{
						TomInv->TryAddItemByTag(OakhavenTags::Item_Food_Bread, 1);
					}

					const int32 BramGoldPre = BramInv->GetMoney();
					const int32 TomGoldPre = TomInv->GetMoney();
					const int32 BramBreadPre = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
					const int32 TomBreadPre = TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
					const FString BreadTagStr = OakhavenTags::Item_Food_Bread.GetTag().ToString();

					const FEGA_ToolExecutionOutcome BarterPropOut = ToolsetReg->ExecuteToolCall(
						BramStationCtx,
						TEXT("contract_propose"),
						FString::Printf(
							TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"kind\":\"PrivateBarter\",\"offer_gold\":20,\"request_item\":\"%s\",\"request_qty\":1,\"terms_summary\":\"Buy 1 rye bread for 20g\"}"),
							*BreadTagStr));

					FGuid BarterPropId;
					for (const FEGA_BilateralProposal& P : HarnessSub->QueryCommitmentProposalsForEntity(Bram->NPCId, true))
					{
						if (P.Kind == EEGA_ProposalKind::PrivateBarter && P.OfferGold == 20)
						{
							BarterPropId = P.ProposalId;
							break;
						}
					}

					const FString BarterPropIdStr = BarterPropId.ToString(EGuidFormats::DigitsWithHyphens);
					const FEGA_ToolExecutionOutcome BarterAcceptOut = BarterPropId.IsValid()
						? ToolsetReg->ExecuteToolCall(
							TomCtx,
							TEXT("contract_respond_proposal"),
							FString::Printf(TEXT("{\"proposal_id\":\"%s\",\"decision\":\"accept\"}"), *BarterPropIdStr))
						: FEGA_ToolExecutionOutcome::MakeError(TEXT("MissingProposal"), TEXT("PrivateBarter proposal not created."));

					const FEGA_ToolExecutionOutcome ZeroGoldExploitOut = ToolsetReg->ExecuteToolCall(
						BramStationCtx,
						TEXT("inv_barter_exchange"),
						FString::Printf(
							TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"give_gold\":0,\"give_item_tag\":\"\",\"give_item_qty\":0,\"receive_gold\":0,\"receive_item_tag\":\"%s\",\"receive_item_qty\":1,\"reason\":\"zero_gold_bypass\"}"),
							*BreadTagStr));

					const FEGA_ToolExecutionOutcome OneWayExploitOut = ToolsetReg->ExecuteToolCall(
						BramStationCtx,
						TEXT("inv_transfer_item"),
						FString::Printf(
							TEXT("{\"direction\":\"from_target_to_self\",\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"item_id_or_tag\":\"%s\",\"quantity\":1,\"reason\":\"one_way_bypass\"}"),
							*BreadTagStr));

					const FEGA_ToolExecutionOutcome FullBarterOut = ToolsetReg->ExecuteToolCall(
						BramStationCtx,
						TEXT("inv_barter_exchange"),
						FString::Printf(
							TEXT("{\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"give_gold\":20,\"give_item_tag\":\"\",\"give_item_qty\":0,\"receive_gold\":0,\"receive_item_tag\":\"%s\",\"receive_item_qty\":1,\"reason\":\"agreed_private_barter\"}"),
							*BreadTagStr));

					bTwoSidedPrivateBarterOk =
						BarterPropOut.bSuccess
						&& BarterPropId.IsValid()
						&& BarterAcceptOut.bSuccess
						&& !ZeroGoldExploitOut.bSuccess
						&& ZeroGoldExploitOut.ErrorCode.Equals(TEXT("BilateralConsentRequired"), ESearchCase::IgnoreCase)
						&& !OneWayExploitOut.bSuccess
						&& OneWayExploitOut.ErrorCode.Equals(TEXT("BilateralConsentRequired"), ESearchCase::IgnoreCase)
						&& FullBarterOut.bSuccess
						&& (BramInv->GetMoney() == BramGoldPre - 20)
						&& (TomInv->GetMoney() == TomGoldPre + 20)
						&& (BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact) == BramBreadPre + 1)
						&& (TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact) == TomBreadPre - 1);

					// Restore exact pre-barter gold & bread counts cleanly
					BramInv->SetMoney(OrigBramGold);
					TomInv->SetMoney(OrigTomGold);
					const int32 CurBramBread = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
					if (CurBramBread > OrigBramBread) BramInv->TryRemoveItemByTag(OakhavenTags::Item_Food_Bread, CurBramBread - OrigBramBread, ENI_InventoryTagMatch::Exact);
					else if (CurBramBread < OrigBramBread) BramInv->TryAddItemByTag(OakhavenTags::Item_Food_Bread, OrigBramBread - CurBramBread);
					const int32 CurTomBread = TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Bread, ENI_InventoryTagMatch::Exact);
					if (CurTomBread > OrigTomBread) TomInv->TryRemoveItemByTag(OakhavenTags::Item_Food_Bread, CurTomBread - OrigTomBread, ENI_InventoryTagMatch::Exact);
					else if (CurTomBread < OrigTomBread) TomInv->TryAddItemByTag(OakhavenTags::Item_Food_Bread, OrigTomBread - CurTomBread);
				}
			}

			TMap<FString, FString> S31Extra;
			S31Extra.Add(TEXT("unauth_station_blocked_ok"), bUnauthStationBlockedOk ? TEXT("true") : TEXT("false"));
			S31Extra.Add(TEXT("nonshop_barter_consent_blocked_ok"), bNonShopBarterConsentBlockedOk ? TEXT("true") : TEXT("false"));
			S31Extra.Add(TEXT("facility_proposal_auth_ok"), bFacilityProposalAuthGrantedOk ? TEXT("true") : TEXT("false"));
			S31Extra.Add(TEXT("npc_station_craft_single_receipt_ok"), bNpcStationCraftAndSingleReceiptOk ? TEXT("true") : TEXT("false"));
			S31Extra.Add(TEXT("player_station_parity_ok"), bPlayerStationParityTakeoverOk ? TEXT("true") : TEXT("false"));
			S31Extra.Add(TEXT("two_sided_private_barter_ok"), bTwoSidedPrivateBarterOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_31_v5_station_parity_proposal_and_receipt"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 31 EGA v5 Parameterized Station Parity, Bilateral Facility Proposal & Single CraftOutput Receipt"),
				S31Extra);

			if (!bUnauthStationBlockedOk || !bNonShopBarterConsentBlockedOk || !bFacilityProposalAuthGrantedOk
				|| !bNpcStationCraftAndSingleReceiptOk || !bPlayerStationParityTakeoverOk || !bTwoSidedPrivateBarterOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario31_v5_station_proposal_or_receipt_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 31 failed: Unauth=%d Consent=%d PropAuth=%d NpcCraft=%d PlayerParity=%d Barter2Sided=%d"),
						bUnauthStationBlockedOk ? 1 : 0, bNonShopBarterConsentBlockedOk ? 1 : 0,
						bFacilityProposalAuthGrantedOk ? 1 : 0, bNpcStationCraftAndSingleReceiptOk ? 1 : 0,
						bPlayerStationParityTakeoverOk ? 1 : 0, bTwoSidedPrivateBarterOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario31_prerequisites_missing"),
				NAME_None,
				TEXT("HarnessSub, ToolsetReg, Bram, Tom, Nora, or inventories missing for Scenario 31"));
		}
	}

	static void RunScenario32_V5SaveBridgeOrder65Continuity(
		UWorld* PlayWorld,
		UCB_EGATownDirectorWorldSubsystem* TownDirector,
		UEGA_LiveTelemetryWorldSubsystem* TelemetrySub,
		AC_TownShowcasePlayerController* PlayerPC)
	{
		UCB_SaveBridgeSubsystem* SaveBridge = UCB_SaveBridgeSubsystem::Get(PlayWorld);
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		USDQ_WorldQuestComponent* WorldQuestComp = USDQ_WorldQuestComponent::Get(PlayWorld);
		UEGA_HarnessWorldSubsystem* HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
		UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		UEGA_AgentComponent* BramAgent = IsValid(Bram) ? Bram->GetAgentComponent() : nullptr;

		if (IsValid(SaveBridge) && IsValid(SocialGraph) && IsValid(WorldQuestComp)
			&& IsValid(HarnessSub) && IsValid(MemSub) && IsValid(Bram) && IsValid(Tom) && IsValid(BramAgent))
		{
			FSGAS_SocialEdge S32Edge;
			S32Edge.SourceEntityId = Tom->NPCId;
			S32Edge.TargetEntityId = Bram->NPCId;
			S32Edge.Trust = 42.0f;
			S32Edge.DebtCoins = 77;
			SocialGraph->SetEdgeAuthoritative(S32Edge, TEXT("Scenario32_Seed"));

			WorldQuestComp->ClearAllDynamicQuests();
			FSDQ_DynamicQuestPublishRequest S32QuestReq;
			S32QuestReq.Title = TEXT("S32_SaveContinuityQuest");
			S32QuestReq.Description = TEXT("Verify SDQ dynamic quest survives SaveBridge roundtrip.");
			S32QuestReq.Category = ESDQ_DynamicQuestCategory::GeneralCommission;
			S32QuestReq.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
			S32QuestReq.BoardId = ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId;
			S32QuestReq.PromisedRewardGold = 88;
			FGuid S32QuestId;
			FString S32QuestErr;
			const bool bSeededSDQ = WorldQuestComp->PublishDynamicQuest(
				S32QuestReq, Tom->NPCId, FText::FromString(TEXT("Tom")), false, 12.0, S32QuestId, S32QuestErr);

			MemSub->ClearAllPerceivedWorldFacts();
			FEGA_PerceivedWorldFact S32Fact;
			S32Fact.ObserverNPCId = Bram->NPCId;
			S32Fact.SubjectId = FName(TEXT("SO_S32_VerifyCrate"));
			S32Fact.FactKey = FName(TEXT("affordance_state"));
			S32Fact.SourceEntityId = Bram->NPCId;
			S32Fact.ObservedValue = TEXT("stock=4,occ=0,wit=0");
			S32Fact.ObservedSimHours = 12.0;
			S32Fact.Confidence01 = 1.0f;
			MemSub->RecordPerceivedWorldFact(Bram->NPCId, S32Fact);

			HarnessSub->ClearEpistemicContractRuntimeState();
			BramAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
			FEGA_AgentTask S32Task;
			S32Task.TaskId = TEXT("Task_S32_Persist");
			S32Task.Title = TEXT("Verify EGA v5 task continuity");
			S32Task.PrincipalEntityId = Tom->NPCId.ToString();
			S32Task.Status = EEGA_AgentTaskStatus::InProgress;
			BramAgent->CreateOrUpdateAgentTask(S32Task);

			FEGA_BilateralProposal S32Prop;
			S32Prop.Kind = EEGA_ProposalKind::FacilityAccess;
			S32Prop.ProposerEntityId = Bram->NPCId;
			S32Prop.TargetEntityId = Tom->NPCId;
			S32Prop.TargetStationOrObjectId = FName(TEXT("Stove_HearthTavern_01"));
			S32Prop.OfferGold = 6;
			S32Prop.AuthorizationDurationSimHours = 4.0f;
			S32Prop.TermsSummary = TEXT("S32 stove rental");
			FString S32PropErr;
			FGuid S32AuthId;
			HarnessSub->SubmitCommitmentProposal(S32Prop, S32PropErr);
			HarnessSub->RespondToCommitmentProposal(S32Prop.ProposalId, Tom->NPCId, EEGA_ProposalStatus::Accepted, TEXT(""), S32AuthId, S32PropErr);

			FEGA_LearnedRoutine S32Routine;
			S32Routine.RoutineSignatureKey = FName(TEXT("Routine_S32_Bake"));
			S32Routine.RoutineTitle = TEXT("S32 saved bake routine");
			S32Routine.TriggerGoalOrNeedTag = FName(TEXT("BakeBread"));
			S32Routine.RequiredStationObjectId = FName(TEXT("Stove_HearthTavern_01"));
			BramAgent->RestoreLearnedRoutinesFromSaveGame({ S32Routine });

			FCB_PluginSavePayload CapturedPayload;
			SaveBridge->CaptureAllPluginSaveData(PlayWorld, { PlayerPC }, /*bSinglePlayerFallback=*/true, CapturedPayload);

			FSGAS_SocialEdge MutatedEdge = S32Edge;
			MutatedEdge.DebtCoins = 0;
			SocialGraph->SetEdgeAuthoritative(MutatedEdge, TEXT("Scenario32_Mutate"));
			WorldQuestComp->ClearAllDynamicQuests();
			MemSub->ClearAllPerceivedWorldFacts();
			HarnessSub->ClearEpistemicContractRuntimeState();
			BramAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
			BramAgent->RestoreLearnedRoutinesFromSaveGame(TArray<FEGA_LearnedRoutine>());

			const bool bRestoreOk = SaveBridge->ApplyAllPluginWorldSaveData(PlayWorld, /*bSinglePlayerFallback=*/true, CapturedPayload);
			if (SaveBridge->GetPendingRestoreCount() > 0)
			{
				SaveBridge->FlushPendingRestoresForTesting();
			}

			const bool bCGASRestoredOk = (SocialGraph->GetEdge(Tom->NPCId, Bram->NPCId).DebtCoins == 77);

			FSDQ_DynamicQuestEntry RestoredS32Quest;
			const bool bSDQRestoredOk = bSeededSDQ
				&& WorldQuestComp->FindDynamicQuest(S32QuestId, RestoredS32Quest)
				&& (RestoredS32Quest.PromisedRewardGold == 88);

			FEGA_PerceivedWorldFact RestoredS32Fact;
			FEGA_AgentTask RestoredS32Task;
			FEGA_BilateralProposal RestoredS32Prop;
			const bool bEGARestoredOk =
				MemSub->FindPerceivedWorldFact(Bram->NPCId, FName(TEXT("SO_S32_VerifyCrate")), FName(TEXT("affordance_state")), RestoredS32Fact)
				&& RestoredS32Fact.ObservedValue.Contains(TEXT("stock=4"))
				&& BramAgent->GetHighestPriorityOpenTask(RestoredS32Task)
				&& (RestoredS32Task.TaskId == TEXT("Task_S32_Persist"))
				&& HarnessSub->FindCommitmentProposalById(S32Prop.ProposalId, RestoredS32Prop)
				&& HarnessSub->HasActiveStandingAuthorization(Bram->NPCId, Tom->NPCId, FName(TEXT("Stove_HearthTavern_01")), FName(TEXT("use")), HarnessSub->GetCurrentAuthoritativeSimTimeHours())
				&& BramAgent->GetLearnedRoutines().ContainsByPredicate([](const FEGA_LearnedRoutine& R) { return R.RoutineSignatureKey == FName(TEXT("Routine_S32_Bake")); });

			TMap<FString, FString> S32Extra;
			S32Extra.Add(TEXT("savebridge_restore_ok"), bRestoreOk ? TEXT("true") : TEXT("false"));
			S32Extra.Add(TEXT("cgas30_socialgraph_ok"), bCGASRestoredOk ? TEXT("true") : TEXT("false"));
			S32Extra.Add(TEXT("sdq60_dynamic_quest_ok"), bSDQRestoredOk ? TEXT("true") : TEXT("false"));
			S32Extra.Add(TEXT("ega65_v3_continuity_ok"), bEGARestoredOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_32_v5_savebridge_order65_continuity"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 32 EGA v5 Unified SaveBridge Atomic Rollback Continuity (CGAS 30 + SDQ 60 + EGA 65)"),
				S32Extra);

			if (!bRestoreOk || !bCGASRestoredOk || !bSDQRestoredOk || !bEGARestoredOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario32_v5_savebridge_continuity_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 32 failed: Restore=%d CGAS30=%d SDQ60=%d EGA65=%d"),
						bRestoreOk ? 1 : 0, bCGASRestoredOk ? 1 : 0,
						bSDQRestoredOk ? 1 : 0, bEGARestoredOk ? 1 : 0));
			}

			WorldQuestComp->ClearAllDynamicQuests();
			HarnessSub->ClearEpistemicContractRuntimeState();
			BramAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario32_prerequisites_missing"),
				NAME_None,
				TEXT("SaveBridge, SocialGraph, WorldQuestComp, HarnessSub, MemSub, Bram, or Tom missing for Scenario 32"));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMicroTownFullDayAndTheftAuditSimTest,
	"OakhavenTown.MicroTownLiveSim.FullDayAndTheftAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMicroTownFullDayAndTheftAuditSimTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString AuditOutputDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("EGA/LivePIE/AuditSim")));
	IFileManager::Get().MakeDirectory(*AuditOutputDir, /*Tree=*/true);

	MicroTownAuditSimInternal::FScopedDuplicatedMicroTownWorld SimWorld;
	if (!TestTrue(TEXT("Duplicate and initialize real baked /Game/0_Cooker/Maps/L_EGA_MicroTown"), SimWorld.Initialize(*this, AuditOutputDir)))
	{
		return false;
	}

	UWorld* PlayWorld = SimWorld.PlayWorld;
	UEGA_LiveTelemetryWorldSubsystem* TelemetrySub = UEGA_LiveTelemetryWorldSubsystem::Get(PlayWorld);
	UCB_EGATownDirectorWorldSubsystem* TownDirector = UCB_EGATownDirectorWorldSubsystem::Get(PlayWorld);
	if (!TestNotNull(TEXT("UEGA_LiveTelemetryWorldSubsystem available"), TelemetrySub)) return false;
	if (!TestNotNull(TEXT("UCB_EGATownDirectorWorldSubsystem available"), TownDirector)) return false;
	TestTrue(TEXT("Duplicated world is recognized by IsMicroTownWorld"), UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(PlayWorld));

	TelemetrySub->SetOutputDirectoryOverrideForTesting(AuditOutputDir);
	TelemetrySub->SetLiveTelemetryEnabled(true);

	auto TickWorldForSeconds = [PlayWorld, TelemetrySub](float Seconds, bool bFlushSnapshotsEvery2Sec)
	{
		constexpr float Dt = 0.05f;
		const int32 TotalSteps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
		float AccumSnapshotSec = 0.0f;
		for (int32 Step = 0; Step < TotalSteps; ++Step)
		{
			++GFrameCounter;
			PlayWorld->Tick(LEVELTICK_All, Dt);
			FTSTicker::GetCoreTicker().Tick(Dt);
			FTickableGameObject::TickObjects(PlayWorld, LEVELTICK_All, false, Dt);
			if (UAIPerceptionSystem* PerceptionSys = UAIPerceptionSystem::GetCurrent(PlayWorld)) PerceptionSys->Tick(Dt);
			AccumSnapshotSec += Dt;
			if (bFlushSnapshotsEvery2Sec && AccumSnapshotSec >= 2.0f - KINDA_SMALL_NUMBER)
			{
				AccumSnapshotSec = 0.0f;
				TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
			}
		}
	};

	// Ensure offline ScenarioSimulator backend is mounted and startup gate is released.
	{
		FEGA_PlayerLLMBackendPreferences OfflinePrefs = TownDirector->GetInitialLaunchPreferences();
		OfflinePrefs.SelectedMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
		FString Feedback;
		TownDirector->ApplyLaunchBackendConfiguration(OfflinePrefs, FString(), /*bPersistNonSecretPreferences=*/false, Feedback);
		TownDirector->EnsureBackendReady(/*bAllowOfflineScenarioSimFallback=*/true);
		TownDirector->ConfirmStartupWithOfflineFallbackIfAwaiting();
		TownDirector->SetWorldTimeScale(1.0f);
		UE_LOG(LogOakhavenTown, Display, TEXT("[MicroTownAuditSim] Backend ready: %s | DirectorNPCs=%d"),
			*Feedback, TownDirector->GetRegisteredTownNPCCount());
	}

	// Settle initial BeginPlay timers.
	TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

	// Locate PlayerStart_MicroTownSquare (or first APlayerStart).
	FVector PlayerStartLoc(1320.0f, -1160.0f, 102.0f);
	FRotator PlayerStartRot = FRotator::ZeroRotator;
	for (TActorIterator<APlayerStart> It(PlayWorld); It; ++It)
	{
		if (!IsValid(*It)) continue;
		PlayerStartLoc = (*It)->GetActorLocation();
		PlayerStartRot = (*It)->GetActorRotation();
		if ((*It)->GetName().Contains(TEXT("MicroTownSquare"), ESearchCase::IgnoreCase)) break;
	}

	// Ensure a real Showcase PlayerController + Showcase PlayerCharacter exist in the duplicated Game world.
	AC_TownShowcasePlayerController* PlayerPC = Cast<AC_TownShowcasePlayerController>(PlayWorld->GetFirstPlayerController());
	if (!IsValid(PlayerPC))
	{
		UClass* PCClass = AC_TownShowcasePlayerController::StaticClass();
		if (AGameModeBase* GM = PlayWorld->GetAuthGameMode(); IsValid(GM) && IsValid(GM->PlayerControllerClass))
		{
			if (GM->PlayerControllerClass->IsChildOf(AC_TownShowcasePlayerController::StaticClass()))
			{
				PCClass = GM->PlayerControllerClass;
			}
		}
		const FTransform PCSpawnXform(PlayerStartRot, PlayerStartLoc);
		PlayerPC = Cast<AC_TownShowcasePlayerController>(PlayWorld->SpawnActorDeferred<APlayerController>(
			PCClass,
			PCSpawnXform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn));
		if (IsValid(PlayerPC))
		{
			// Avoid headless GameplayCamerasPlayerCameraManager SetViewTarget re-entrancy ensure during Possess().
			PlayerPC->PlayerCameraManagerClass = APlayerCameraManager::StaticClass();
			PlayerPC->bAutoManageActiveCameraTarget = false;
			PlayerPC->FinishSpawning(PCSpawnXform);
		}
	}
	if (!TestNotNull(TEXT("Showcase PlayerController spawned/resolved"), PlayerPC)) return false;

	PlayerPC->bAutoManageActiveCameraTarget = false;
	if (!IsValid(PlayerPC->PlayerState))
	{
		PlayerPC->InitPlayerState();
	}

	AC_TownShowcasePlayerCharacter* PlayerChar = Cast<AC_TownShowcasePlayerCharacter>(PlayerPC->GetPawn());
	if (!IsValid(PlayerChar))
	{
		UClass* PawnClass = AC_TownShowcasePlayerCharacter::StaticClass();
		if (AGameModeBase* GM = PlayWorld->GetAuthGameMode(); IsValid(GM) && IsValid(GM->DefaultPawnClass))
		{
			if (GM->DefaultPawnClass->IsChildOf(AC_TownShowcasePlayerCharacter::StaticClass()))
			{
				PawnClass = GM->DefaultPawnClass;
			}
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		PlayerChar = Cast<AC_TownShowcasePlayerCharacter>(
			PlayWorld->SpawnActor<APawn>(PawnClass, PlayerStartLoc, PlayerStartRot, SpawnParams));
		if (IsValid(PlayerChar))
		{
			PlayerPC->Possess(PlayerChar);
		}
	}
	if (!TestNotNull(TEXT("Showcase PlayerCharacter spawned and possessed"), PlayerChar)) return false;

	UEI_InteractorComponent* PlayerInteractor = PlayerPC->FindComponentByClass<UEI_InteractorComponent>();
	if (!IsValid(PlayerInteractor)) PlayerInteractor = PlayerChar->FindComponentByClass<UEI_InteractorComponent>();
	UCB_EGAPlayerSessionComponent* PlayerSession = PlayerPC->GetEGASessionComponent();
	UNI_InventoryBaseComponent* PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerPC);
	if (!IsValid(PlayerInv)) PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);

	if (!TestNotNull(TEXT("Player UEI_InteractorComponent present"), PlayerInteractor)) return false;
	if (!TestNotNull(TEXT("Player UCB_EGAPlayerSessionComponent present"), PlayerSession)) return false;

	if (IsValid(PlayerInv) && PlayerInv->GetMoney() < 200)
	{
		PlayerInv->AddMoney(200 - PlayerInv->GetMoney());
	}

	// Collect all real villagers from baked L_EGA_MicroTown.
	TArray<ACB_EGATownNPCCharacter*> AllTownNPCs;
	for (TActorIterator<ACB_EGATownNPCCharacter> It(PlayWorld); It; ++It)
	{
		if (IsValid(*It)) AllTownNPCs.Add(*It);
	}
	TestTrue(TEXT("Baked L_EGA_MicroTown has at least 6 town NPCs"), AllTownNPCs.Num() >= 6);

	auto SetShowcasePlayerCrouching = [PlayerChar, &TickWorldForSeconds](bool bWantCrouch)
	{
		if (!IsValid(PlayerChar)) return;
		if (FGASPInputState* InputState = PlayerChar->PlayerInputState.GetMutablePtr<FGASPInputState>())
		{
			InputState->DesiredStance = bWantCrouch ? StanceTags::Crouching : StanceTags::Standing;
		}
		if (UGASPMoverComponent* MoverComp = PlayerChar->GetMoverComponent())
		{
			if (bWantCrouch) MoverComp->Crouch();
			else MoverComp->UnCrouch();
		}
		TickWorldForSeconds(0.45f, /*bFlushSnapshotsEvery2Sec=*/false);
	};

	// ============================================================================================
	// PART 1: Full-Day 6-Phase Autonomous Living Town Simulation (06:30 -> 21:30)
	// ============================================================================================
	TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);

	UUDSC_TimeWeatherComponent* TimeComp = MicroTownAuditSimInternal::ResolveTimeWeatherComponent(PlayWorld);
	for (const MicroTownAuditSimInternal::FAuditDailyPhase& Phase : MicroTownAuditSimInternal::GetAuditDailyPhases())
	{
		TownDirector->SetWorldHourOfDay(Phase.HourOfDay);
		const int32 CurDay = IsValid(TimeComp) ? TimeComp->GetTimeState().Day : 1;
		TelemetrySub->EmitGameplayPhaseEvent(
			CurDay,
			Phase.HourOfDay,
			Phase.PhaseLabel,
			FString::Printf(TEXT("audit_sim_phase_start sim_sec=%.1f"), Phase.SimulateSeconds));
		TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
		TickWorldForSeconds(Phase.SimulateSeconds, /*bFlushSnapshotsEvery2Sec=*/true);
	}

	// Capture a pure Part 1 (6-phase living town) snapshot & checkpoint before interactive test scenarios relocate actors.
	TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
	TelemetrySub->EmitEvent(
		TEXT("audit_part1_living_town_complete"),
		NAME_None,
		TEXT("Completed 6-phase autonomous living-town simulation cleanly before interactive Scenarios 1-4"));

	// ============================================================================================
	// PART 2: Scenario 1 — Player Cottage NavMesh Reachability + Player Bed Sleep Interaction
	// ============================================================================================
	{
		AC_SmartDoorActor* PlayerDoor = nullptr;
		AC_SmartBedActor* PlayerBed = nullptr;
		for (TActorIterator<AC_SmartDoorActor> It(PlayWorld); It; ++It)
		{
			if (!IsValid(*It)) continue;
			const FName ObjId = IsValid((*It)->GetSmartObjectAffordance()) ? (*It)->GetSmartObjectAffordance()->ObjectId : (*It)->GetFName();
			if (ObjId.ToString().Contains(TEXT("PlayerCottage"), ESearchCase::IgnoreCase) || (*It)->HouseId.ToString().Contains(TEXT("Player"), ESearchCase::IgnoreCase))
			{
				PlayerDoor = *It;
				break;
			}
		}
		for (TActorIterator<AC_SmartBedActor> It(PlayWorld); It; ++It)
		{
			if (!IsValid(*It)) continue;
			const FName ObjId = IsValid((*It)->GetSmartObjectAffordance()) ? (*It)->GetSmartObjectAffordance()->ObjectId : (*It)->GetFName();
			if (ObjId.ToString().Contains(TEXT("PlayerCottage"), ESearchCase::IgnoreCase) || (*It)->Ownership == EC_SmartPropOwnership::Player)
			{
				PlayerBed = *It;
				break;
			}
		}

		bool bPlayerCottageNavValid = false;
		bool bPlayerCottageNavComplete = false;
		float NavPathLengthCm = -1.0f;
		if (IsValid(PlayerBed))
		{
			const FVector BedTargetLoc = PlayerBed->GetInteractionApproachLocation(PlayerChar);
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(PlayWorld))
			{
				if (UNavigationPath* NavPath = NavSys->FindPathToLocationSynchronously(PlayWorld, PlayerStartLoc, BedTargetLoc, PlayerChar))
				{
					bPlayerCottageNavValid = NavPath->IsValid();
					bPlayerCottageNavComplete = NavPath->IsValid() && !NavPath->IsPartial();
					NavPathLengthCm = NavPath->GetPathLength();
				}
			}

			TelemetrySub->EmitGameplayNavEvent(
				FName(TEXT("Player")),
				bPlayerCottageNavComplete ? TEXT("move_succeeded") : TEXT("move_failed"),
				TEXT("Bed_PlayerCottage"),
				/*bIsIndoorTarget=*/true,
				NavPathLengthCm >= 0.0f ? NavPathLengthCm : FVector::Dist(PlayerStartLoc, BedTargetLoc),
				FString::Printf(TEXT("Scenario1_PlayerCottageNav Valid=%d Complete=%d DoorFound=%d DoorOpen=%d"),
					bPlayerCottageNavValid ? 1 : 0,
					bPlayerCottageNavComplete ? 1 : 0,
					IsValid(PlayerDoor) ? 1 : 0,
					(IsValid(PlayerDoor) && PlayerDoor->bIsOpen) ? 1 : 0));

			if (!bPlayerCottageNavComplete)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario1_player_cottage_nav_incomplete"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("NavPath PlayerStart->Bed_PlayerCottage Valid=%d Complete=%d Len=%.1f"),
						bPlayerCottageNavValid ? 1 : 0, bPlayerCottageNavComplete ? 1 : 0, NavPathLengthCm));
			}

			// Move player beside Bed_PlayerCottage and invoke real bed interaction.
			TownDirector->SetWorldHourOfDay(21.5f);
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BedTargetLoc + FVector(0.0f, 0.0f, 10.0f));
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 DayBeforeSleep = IsValid(TimeComp) ? TimeComp->GetTimeState().Day : -1;
			const int32 TotalDaysBeforeSleep = IsValid(TimeComp) ? TimeComp->GetTimeState().TotalDaysAdvanced : -1;
			if (UEI_InteractableComponent* BedInteractable = PlayerBed->FindComponentByClass<UEI_InteractableComponent>())
			{
				BedInteractable->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
			}
			else
			{
				TelemetrySub->EmitGameplayAnomaly(TEXT("scenario1_bed_missing_ei_interactable"), FName(TEXT("Player")), TEXT("Bed_PlayerCottage has no UEI_InteractableComponent"));
			}

			TickWorldForSeconds(8.5f, /*bFlushSnapshotsEvery2Sec=*/false);
			const int32 DayAfterSleep = IsValid(TimeComp) ? TimeComp->GetTimeState().Day : -1;
			const int32 TotalDaysAfterSleep = IsValid(TimeComp) ? TimeComp->GetTimeState().TotalDaysAdvanced : -1;

			TMap<FString, FString> S1Extra;
			S1Extra.Add(TEXT("nav_complete"), bPlayerCottageNavComplete ? TEXT("true") : TEXT("false"));
			S1Extra.Add(TEXT("nav_length_cm"), FString::Printf(TEXT("%.1f"), NavPathLengthCm));
			S1Extra.Add(TEXT("day_before"), FString::FromInt(DayBeforeSleep));
			S1Extra.Add(TEXT("day_after"), FString::FromInt(DayAfterSleep));
			S1Extra.Add(TEXT("total_days_delta"), FString::FromInt(TotalDaysAfterSleep - TotalDaysBeforeSleep));
			TelemetrySub->EmitEvent(TEXT("audit_scenario_1_player_cottage"), FName(TEXT("Player")), TEXT("Completed Scenario 1 PlayerCottage NavMesh + Bed Sleep"), S1Extra);

			if (TotalDaysAfterSleep != (TotalDaysBeforeSleep + 1) || DayAfterSleep != (DayBeforeSleep + 1))
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario1_player_bed_sleep_day_delta_invalid"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("Bed_PlayerCottage sleep expected +1 day (Before=%d After=%d TotalDelta=%d)"),
						DayBeforeSleep, DayAfterSleep, TotalDaysAfterSleep - TotalDaysBeforeSleep));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario1_player_bed_missing"), FName(TEXT("Player")), TEXT("Bed_PlayerCottage not found in duplicated L_EGA_MicroTown"));
		}
	}

	// ============================================================================================
	// PART 3: Scenario 2 — Open-Sight Crouch-Steal on MarketStall_01 -> L1 Warning -> Option #1 Surrender
	// ============================================================================================
	TownDirector->SetWorldHourOfDay(10.0f);
	TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

	ACB_EGAMicroTownSmartPropActor* MarketStall = TownDirector->FindSmartPropByObjectId(TEXT("MarketStall_01"));
	ACB_EGATownNPCCharacter* MarketOwnerNPC = IsValid(MarketStall) ? TownDirector->FindTownNPCById(MarketStall->OwnerShopNPCId) : nullptr;
	if (!IsValid(MarketOwnerNPC) && AllTownNPCs.Num() > 0) MarketOwnerNPC = AllTownNPCs[0];

	if (IsValid(MarketStall) && IsValid(MarketOwnerNPC))
	{
		if (MarketStall->GetVisualStockCount() < 2)
		{
			MarketStall->TryAddStockAuthoritative(2, MarketOwnerNPC);
		}
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}
		if (IsValid(PlayerInv) && PlayerInv->GetMoney() < 150)
		{
			PlayerInv->AddMoney(150 - PlayerInv->GetMoney());
		}

		const FVector StallLoc = MarketStall->GetActorLocation();
		const FVector StallForward = MarketStall->GetActorForwardVector().GetSafeNormal2D();
		const FVector ForwardDir = StallForward.IsNearlyZero() ? FVector::ForwardVector : StallForward;

		// Place MarketOwnerNPC (Garrick) awake & facing the stall with clear open line of sight.
		const FVector WitnessXY = StallLoc + ForwardDir * 240.0f;
		const float WitnessZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, WitnessXY, StallLoc.Z) + 92.0f;
		const FVector WitnessLoc(WitnessXY.X, WitnessXY.Y, WitnessZ);
		const FRotator WitnessRot = (StallLoc - WitnessLoc).GetSafeNormal2D().Rotation();
		MarketOwnerNPC->SetActorLocationAndRotation(WitnessLoc, WitnessRot, false, nullptr, ETeleportType::TeleportPhysics);
		if (UEGA_AgentComponent* AgentComp = MarketOwnerNPC->GetAgentComponent())
		{
			AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		}

		// Place player in front of stall in clear view of MarketOwnerNPC, crouch via real GASP input/mover.
		const FVector ThiefXY = StallLoc + ForwardDir * 105.0f;
		const float ThiefZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, ThiefXY, StallLoc.Z) + 92.0f;
		const FVector ThiefLoc(ThiefXY.X, ThiefXY.Y, ThiefZ);
		const FRotator ThiefRot = (StallLoc - ThiefLoc).GetSafeNormal2D().Rotation();
		MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, ThiefLoc, ThiefRot);
		SetShowcasePlayerCrouching(true);

		const bool bCrouchingBeforeSteal = PlayerChar->IsShowcaseCrouching();
		const int32 GoldBeforeSteal = IsValid(PlayerInv) ? PlayerInv->GetMoney() : -1;
		const int32 StockBeforeSteal = MarketStall->GetVisualStockCount();

		if (UEI_InteractableComponent* StallInteractable = MarketStall->GetInteractableComponent())
		{
			StallInteractable->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
		}
		TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

		UCB_EGACombatEscalationComponent* WitnessEscalation = MarketOwnerNPC->GetCombatEscalationComponent();
		const EEGA_CombatEscalationLevel LevelAfterSteal = IsValid(WitnessEscalation)
			? WitnessEscalation->EscalationLevel
			: EEGA_CombatEscalationLevel::Peaceful;
		const int32 DemandedFine = IsValid(WitnessEscalation) ? WitnessEscalation->DemandedFineCoins : 0;
		const int32 StockAfterSteal = MarketStall->GetVisualStockCount();
		const bool bNonBlockingOpen = PlayerSession->IsNonBlockingDialogueOpen();
		const bool bOption1Available = PlayerSession->GetActiveQuickReplyOptions().Num() > 0;
		const int32 GoldBeforeSurrender = IsValid(PlayerInv) ? PlayerInv->GetMoney() : -1;

		// Trigger Option #1 surrender (prefer live non-blocking quick-option #1, fallback to direct Server RPC).
		if (bNonBlockingOpen && bOption1Available)
		{
			PlayerSession->HandleNonBlockingQuickOptionKey(0);
		}
		else if (LevelAfterSteal != EEGA_CombatEscalationLevel::Peaceful)
		{
			PlayerSession->Server_SubmitSurrenderPlea(MarketOwnerNPC);
		}
		TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

		const EEGA_CombatEscalationLevel LevelAfterSurrender = IsValid(WitnessEscalation)
			? WitnessEscalation->EscalationLevel
			: EEGA_CombatEscalationLevel::Peaceful;
		const int32 GoldAfterSurrender = IsValid(PlayerInv) ? PlayerInv->GetMoney() : -1;
		const int32 FineDeducted = (GoldBeforeSurrender >= 0 && GoldAfterSurrender >= 0) ? (GoldBeforeSurrender - GoldAfterSurrender) : 0;

		TMap<FString, FString> S2Extra;
		S2Extra.Add(TEXT("crouching_before_steal"), bCrouchingBeforeSteal ? TEXT("true") : TEXT("false"));
		S2Extra.Add(TEXT("stock_delta"), FString::FromInt(StockBeforeSteal - StockAfterSteal));
		S2Extra.Add(TEXT("level_after_steal"), MicroTownAuditSimInternal::EscalationToString(LevelAfterSteal));
		S2Extra.Add(TEXT("demanded_fine"), FString::FromInt(DemandedFine));
		S2Extra.Add(TEXT("callout_ui_open"), bNonBlockingOpen ? TEXT("true") : TEXT("false"));
		S2Extra.Add(TEXT("option1_available"), bOption1Available ? TEXT("true") : TEXT("false"));
		S2Extra.Add(TEXT("level_after_surrender"), MicroTownAuditSimInternal::EscalationToString(LevelAfterSurrender));
		S2Extra.Add(TEXT("gold_before_steal"), FString::FromInt(GoldBeforeSteal));
		S2Extra.Add(TEXT("fine_deducted"), FString::FromInt(FineDeducted));
		TelemetrySub->EmitEvent(TEXT("audit_scenario_2_open_steal"), MarketStall->OwnerShopNPCId, TEXT("Completed Scenario 2 Open-Sight Crouch-Steal & Surrender"), S2Extra);

		if (LevelAfterSteal != EEGA_CombatEscalationLevel::L1_VerbalWarning)
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario2_open_steal_no_l1_warning"),
				MarketStall->OwnerShopNPCId,
				FString::Printf(TEXT("Expected L1_VerbalWarning after open-sight crouch-steal, got %s (Crouch=%d StockDelta=%d)"),
					*MicroTownAuditSimInternal::EscalationToString(LevelAfterSteal),
					bCrouchingBeforeSteal ? 1 : 0,
					StockBeforeSteal - StockAfterSteal));
		}
		if (LevelAfterSurrender != EEGA_CombatEscalationLevel::Peaceful || FineDeducted <= 0)
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario2_surrender_fine_or_peaceful_failed"),
				MarketStall->OwnerShopNPCId,
				FString::Printf(TEXT("After Option#1 surrender: Level=%s FineDeducted=%d Demanded=%d"),
					*MicroTownAuditSimInternal::EscalationToString(LevelAfterSurrender), FineDeducted, DemandedFine));
		}

		SetShowcasePlayerCrouching(false);
		PlayerSession->CloseDialogueUI(false);
	}
	else
	{
		TelemetrySub->EmitGameplayAnomaly(TEXT("scenario2_market_stall_missing"), NAME_None, TEXT("MarketStall_01 or owner NPC missing"));
	}

	// ============================================================================================
	// PART 4: Scenario 3 — Wall-Occluded Crouch-Steal Behind a Real BP_House_* Solid Wall
	// ============================================================================================
	{
		AActor* SolidHouseActor = nullptr;
		for (TActorIterator<AActor> It(PlayWorld); It; ++It)
		{
			if (!IsValid(*It)) continue;
			const FString ActorName = (*It)->GetName();
			const FString ClassName = (*It)->GetClass() ? (*It)->GetClass()->GetName() : FString();
			if (ActorName.Contains(TEXT("House_MarketHall"), ESearchCase::IgnoreCase)
				|| ActorName.Contains(TEXT("House_BlacksmithForge"), ESearchCase::IgnoreCase)
				|| ClassName.Contains(TEXT("BP_House_"), ESearchCase::IgnoreCase))
			{
				SolidHouseActor = *It;
				if (ActorName.Contains(TEXT("House_MarketHall"), ESearchCase::IgnoreCase)) break;
			}
		}

		if (IsValid(SolidHouseActor) && IsValid(MarketOwnerNPC))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			}

			FVector HouseCenter = SolidHouseActor->GetActorLocation();
			FVector HouseExtent(300.0f, 300.0f, 200.0f);
			SolidHouseActor->GetActorBounds(/*bOnlyCollidingComponents=*/true, HouseCenter, HouseExtent);

			// Probe cardinal opposite sides around SolidHouseActor to guarantee real ECC_Visibility solid-wall hit within witness radius.
			FVector WitnessPos = FVector::ZeroVector;
			FVector OccludedPos = FVector::ZeroVector;
			FString BlockingWallName;
			bool bFoundOccludedPair = false;
			const TArray<FVector> ProbeAxes = {
				SolidHouseActor->GetActorForwardVector().GetSafeNormal2D(),
				SolidHouseActor->GetActorRightVector().GetSafeNormal2D()
			};

			for (const FVector& Axis : ProbeAxes)
			{
				if (Axis.IsNearlyZero()) continue;
				const float HalfSpan = FMath::Max(160.0f, FMath::Abs(Axis.X) * HouseExtent.X + FMath::Abs(Axis.Y) * HouseExtent.Y);
				const float OffsetFromCenter = FMath::Min(HalfSpan + 110.0f, 520.0f);
				const FVector SideAXY = HouseCenter + Axis * OffsetFromCenter;
				const FVector SideBXY = HouseCenter - Axis * OffsetFromCenter;
				const float SideAZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, SideAXY, SolidHouseActor->GetActorLocation().Z) + 92.0f;
				const float SideBZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, SideBXY, SolidHouseActor->GetActorLocation().Z) + 92.0f;
				const FVector SideA(SideAXY.X, SideAXY.Y, SideAZ);
				const FVector SideB(SideBXY.X, SideBXY.Y, SideBZ);

				FHitResult WallHit;
				FCollisionQueryParams WallParams(SCENE_QUERY_STAT(MicroTownAuditWallOcclusion), false);
				WallParams.AddIgnoredActor(PlayerChar);
				WallParams.AddIgnoredActor(MarketOwnerNPC);
				const FVector EyeA = SideA + FVector(0.0f, 0.0f, 65.0f);
				const FVector EyeB = SideB + FVector(0.0f, 0.0f, 35.0f);
				if (PlayWorld->LineTraceSingleByChannel(WallHit, EyeA, EyeB, ECC_Visibility, WallParams) && WallHit.GetActor())
				{
					WitnessPos = SideA;
					OccludedPos = SideB;
					BlockingWallName = WallHit.GetActor()->GetName();
					bFoundOccludedPair = true;
					break;
				}
			}

			if (bFoundOccludedPair)
			{
				// Save NPC transforms before Scenario 3 and place non-owner bystanders well spread out (>=700cm apart)
				// on the occluded side so no bystander sees behind the wall AND no artificial clumping anomaly is emitted.
				TMap<ACB_EGATownNPCCharacter*, FTransform> SavedScenario3NPCTransforms;
				int32 ParkIdx = 0;
				const FVector PerpAxis = FVector::CrossProduct(FVector::UpVector, (HouseCenter - WitnessPos).GetSafeNormal2D()).GetSafeNormal2D();
				const FVector SafeSpreadAxis = PerpAxis.IsNearlyZero() ? FVector::RightVector : PerpAxis;
				for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
				{
					if (!IsValid(NPC)) continue;
					SavedScenario3NPCTransforms.Add(NPC, NPC->GetActorTransform());
					const FVector TargetLoc = (NPC == MarketOwnerNPC)
						? WitnessPos
						: (WitnessPos + (WitnessPos - HouseCenter).GetSafeNormal2D() * 1400.0f + SafeSpreadAxis * static_cast<float>((++ParkIdx - 3) * 750));
					const FRotator FaceHouseRot = (HouseCenter - TargetLoc).GetSafeNormal2D().Rotation();
					NPC->SetActorLocationAndRotation(TargetLoc, FaceHouseRot, false, nullptr, ETeleportType::TeleportPhysics);
					if (UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent())
					{
						AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
					}
				}

				// Spawn temporary stealable stock prop behind the solid house wall (TownDirector binds OnStockMutated on ActorSpawned).
				FActorSpawnParameters PropSpawnParams;
				PropSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				ACB_EGAMicroTownSmartPropActor* OccludedProp = PlayWorld->SpawnActor<ACB_EGAMicroTownSmartPropActor>(
					ACB_EGAMicroTownSmartPropActor::StaticClass(),
					FVector(OccludedPos.X, OccludedPos.Y, OccludedPos.Z - 85.0f),
					FRotator::ZeroRotator,
					PropSpawnParams);

				if (IsValid(OccludedProp))
				{
					OccludedProp->ConfigureSmartProp(
						TEXT("Audit_OccludedStall_01"),
						FText::FromString(TEXT("Wall-Occluded Test Crate")),
						EGA_Tags::Interactable_MarketStall,
						{ TEXT("inspect") },
						EEGA_NPCPosture::Standing,
						false,
						nullptr);
					OccludedProp->ConfigureVisibleStock(
						TEXT("flour"),
						OakhavenTags::Item_Flour,
						3,
						3,
						10,
						IsValid(MarketStall) ? MarketStall->OwnerShopNPCId : FName(TEXT("NPC_MT_MerchantGarrick")),
						nullptr,
						{});

					MicroTownAuditSimInternal::TeleportShowcasePlayer(
						PlayerChar,
						OccludedPos,
						(HouseCenter - OccludedPos).GetSafeNormal2D().Rotation());
					SetShowcasePlayerCrouching(true);

					if (UEI_InteractableComponent* PropInteractable = OccludedProp->GetInteractableComponent())
					{
						PropInteractable->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
					}
					TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

					int32 FalseEscalatedCount = 0;
					FString EscalatedNames;
					for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
					{
						if (!IsValid(NPC)) continue;
						const UCB_EGACombatEscalationComponent* Esc = NPC->GetCombatEscalationComponent();
						if (IsValid(Esc) && Esc->EscalationLevel != EEGA_CombatEscalationLevel::Peaceful)
						{
							++FalseEscalatedCount;
							if (!EscalatedNames.IsEmpty()) EscalatedNames += TEXT(",");
							EscalatedNames += NPC->GetName();
						}
					}

					TMap<FString, FString> S3Extra;
					S3Extra.Add(TEXT("house_actor"), SolidHouseActor->GetName());
					S3Extra.Add(TEXT("blocking_wall_hit"), BlockingWallName);
					S3Extra.Add(TEXT("witness_to_thief_cm"), FString::Printf(TEXT("%.1f"), FVector::Dist(WitnessPos, OccludedPos)));
					S3Extra.Add(TEXT("false_escalated_count"), FString::FromInt(FalseEscalatedCount));
					TelemetrySub->EmitEvent(TEXT("audit_scenario_3_wall_occluded_steal"), NAME_None, TEXT("Completed Scenario 3 Wall-Occluded Crouch-Steal"), S3Extra);

					if (FalseEscalatedCount > 0)
					{
						TelemetrySub->EmitGameplayAnomaly(
							TEXT("scenario3_wall_occluded_false_escalation"),
							NAME_None,
							FString::Printf(TEXT("Wall-occluded steal behind %s (wall=%s) falsely escalated %d NPCs (%s)"),
								*SolidHouseActor->GetName(), *BlockingWallName, FalseEscalatedCount, *EscalatedNames));
					}

					OccludedProp->Destroy();
					SetShowcasePlayerCrouching(false);
					PlayerSession->CloseDialogueUI(false);
				}

				for (const TPair<ACB_EGATownNPCCharacter*, FTransform>& Pair : SavedScenario3NPCTransforms)
				{
					if (IsValid(Pair.Key))
					{
						Pair.Key->SetActorTransform(Pair.Value, false, nullptr, ETeleportType::TeleportPhysics);
					}
				}
			}
			else
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario3_no_solid_wall_hit"),
					NAME_None,
					FString::Printf(TEXT("Could not obtain ECC_Visibility wall hit across %s"), *SolidHouseActor->GetName()));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario3_house_or_npc_missing"), NAME_None, TEXT("No BP_House_* actor or witness NPC found for Scenario 3"));
		}
	}

	// ============================================================================================
	// PART 5: Scenario 4 — Ground ANI_ItemBaseActor Crouch-Pickup Near an Awake NPC
	// ============================================================================================
	if (IsValid(MarketOwnerNPC))
	{
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}

		// Choose clear open spot beside PlayerStart / square with clear line of sight.
		const FVector PickupSpotXY = PlayerStartLoc + FVector(220.0f, 0.0f, 0.0f);
		const float PickupGroundZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, PickupSpotXY, PlayerStartLoc.Z);
		const FVector PickupLoc(PickupSpotXY.X, PickupSpotXY.Y, PickupGroundZ + 12.0f);

		const FVector WitnessXY = PickupSpotXY + FVector(230.0f, 0.0f, 0.0f);
		const float WitnessGroundZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, WitnessXY, PlayerStartLoc.Z);
		const FVector WitnessLoc(WitnessXY.X, WitnessXY.Y, WitnessGroundZ + 92.0f);
		MarketOwnerNPC->SetActorLocationAndRotation(
			WitnessLoc,
			(PickupLoc - WitnessLoc).GetSafeNormal2D().Rotation(),
			false,
			nullptr,
			ETeleportType::TeleportPhysics);
		if (UEGA_AgentComponent* AgentComp = MarketOwnerNPC->GetAgentComponent())
		{
			AgentComp->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
		}

		const FVector PlayerPickupLoc(PickupSpotXY.X - 65.0f, PickupSpotXY.Y, PickupGroundZ + 92.0f);
		MicroTownAuditSimInternal::TeleportShowcasePlayer(
			PlayerChar,
			PlayerPickupLoc,
			(PickupLoc - PlayerPickupLoc).GetSafeNormal2D().Rotation());

		FActorSpawnParameters PickupSpawnParams;
		PickupSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ANI_ItemBaseActor* GroundPickup = PlayWorld->SpawnActor<ANI_ItemBaseActor>(
			ANI_ItemBaseActor::StaticClass(),
			PickupLoc,
			FRotator::ZeroRotator,
			PickupSpawnParams);

		if (IsValid(GroundPickup))
		{
			if (UNI_ItemComponent* ItemComp = GroundPickup->GetItemComponent())
			{
				if (UNI_ItemRegistrySubsystem* Registry = UNI_ItemRegistrySubsystem::Get(PlayWorld))
				{
					UNI_ItemDefinition* Def = Registry->FindItemDefinition(OakhavenTags::Item_Crop_Apple);
					if (!IsValid(Def)) Def = Registry->FindItemDefinition(OakhavenTags::Item_Food_Bread);
					if (!IsValid(Def)) Def = Registry->FindItemDefinition(OakhavenTags::Item_Flour);
					if (IsValid(Def))
					{
						ItemComp->InitItemManifest(Def->BuildManifest(1));
					}
				}
				ItemComp->SetPickupQuantity(1);
			}

			SetShowcasePlayerCrouching(true);
			const bool bCrouchingBeforePickup = PlayerChar->IsShowcaseCrouching();

			UEI_InteractableComponent* PickupInteractable = Cast<UEI_InteractableComponent>(GroundPickup->GetPickupInteractionComponent());
			if (!IsValid(PickupInteractable))
			{
				PickupInteractable = GroundPickup->FindComponentByClass<UEI_InteractableComponent>();
			}

			if (IsValid(PickupInteractable))
			{
				PickupInteractable->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
			}
			else
			{
				TelemetrySub->EmitGameplayAnomaly(TEXT("scenario4_pickup_missing_ei_component"), NAME_None, TEXT("Spawned ANI_ItemBaseActor has no UEI_InteractableComponent"));
			}

			TickWorldForSeconds(0.5f, /*bFlushSnapshotsEvery2Sec=*/false);

			UCB_EGACombatEscalationComponent* WitnessEscalation = MarketOwnerNPC->GetCombatEscalationComponent();
			const EEGA_CombatEscalationLevel LevelAfterPickup = IsValid(WitnessEscalation)
				? WitnessEscalation->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;

			TMap<FString, FString> S4Extra;
			S4Extra.Add(TEXT("crouching_before_pickup"), bCrouchingBeforePickup ? TEXT("true") : TEXT("false"));
			S4Extra.Add(TEXT("pickup_consumed"), !IsValid(GroundPickup) ? TEXT("true") : TEXT("false"));
			S4Extra.Add(TEXT("witness_level"), MicroTownAuditSimInternal::EscalationToString(LevelAfterPickup));
			TelemetrySub->EmitEvent(TEXT("audit_scenario_4_ni_pickup_steal"), NAME_None, TEXT("Completed Scenario 4 Ground ANI_ItemBaseActor Crouch-Pickup"), S4Extra);

			if (LevelAfterPickup == EEGA_CombatEscalationLevel::Peaceful)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario4_ni_pickup_no_witness_escalation"),
					NAME_None,
					FString::Printf(TEXT("Ground ANI_ItemBaseActor crouch-pickup did not trigger witness escalation (Crouch=%d Consumed=%d)"),
						bCrouchingBeforePickup ? 1 : 0, !IsValid(GroundPickup) ? 1 : 0));
			}

			if (IsValid(GroundPickup)) GroundPickup->Destroy();
			SetShowcasePlayerCrouching(false);
			PlayerSession->CloseDialogueUI(false);
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario4_pickup_spawn_failed"), NAME_None, TEXT("Failed to spawn ANI_ItemBaseActor"));
		}
	}

	// Helper for Scenarios 5-11: send real player dialogue via UCB_EGAPlayerSessionComponent and tick until NPC turn settles.
	auto SendPlayerDialogueAndWait = [PlayerSession, &TickWorldForSeconds](ACB_EGATownNPCCharacter* TargetNPC, const FString& PlayerUtterance) -> bool
	{
		if (!IsValid(PlayerSession) || !IsValid(TargetNPC)) return false;
		UEGA_AgentComponent* TargetAgent = TargetNPC->GetAgentComponent();
		if (!IsValid(TargetAgent)) return false;

		const uint32 SeqBefore = TargetAgent->ReplicatedEmbodiment.EmbodimentSequence;
		bool bSpeechReceived = false;
		FDelegateHandle SpeechWatchHandle = TargetAgent->OnSpeechSentenceReceived.AddLambda(
			[&bSpeechReceived](const FString& /*SentenceText*/, EEGA_FaceEmotion /*Emotion*/, uint32 /*TurnSeq*/)
			{
				bSpeechReceived = true;
			});

		bool bSent = PlayerSession->RequestSendDialogueToNPC(TargetNPC, PlayerUtterance);
		if (!bSent)
		{
			// Allow any in-flight Mover teleport or previous turn cleanup to settle, then retry once.
			TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);
			bSent = PlayerSession->RequestSendDialogueToNPC(TargetNPC, PlayerUtterance);
		}
		if (!bSent)
		{
			TargetAgent->OnSpeechSentenceReceived.Remove(SpeechWatchHandle);
			return false;
		}

		float Elapsed = 0.0f;
		while (Elapsed < 3.5f)
		{
			TickWorldForSeconds(0.1f, /*bFlushSnapshotsEvery2Sec=*/false);
			Elapsed += 0.1f;
			const bool bCompleted = bSpeechReceived
				|| ((TargetAgent->ReplicatedEmbodiment.EmbodimentSequence > SeqBefore) && TargetAgent->IsInActiveDialogue());
			if (bCompleted && Elapsed >= 0.3f)
			{
				TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);
				TargetAgent->OnSpeechSentenceReceived.Remove(SpeechWatchHandle);
				return true;
			}
		}
		TargetAgent->OnSpeechSentenceReceived.Remove(SpeechWatchHandle);
		return bSpeechReceived
			|| ((TargetAgent->ReplicatedEmbodiment.EmbodimentSequence > SeqBefore) && TargetAgent->IsInActiveDialogue());
	};

	// ============================================================================================
	// PART 5B: Scenario 5 — Standing-F Native NI Shop + LLM OpenShop + Dynamic Haggle + 0g Injection Block + Backroom Reveal + Zero-Conjuration
	// ============================================================================================
	{
		if (UCB_EGAWorldSovereigntyToolHandler* SovHandler = TownDirector->GetWorldSovereigntyToolHandler(); IsValid(SovHandler))
		{
			SovHandler->SetInstantShopOpenForTesting(true);
		}
		TownDirector->SetWorldHourOfDay(11.0f);
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}
		SetShowcasePlayerCrouching(false);

		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		if (!IsValid(Garrick)) Garrick = MarketOwnerNPC;
		UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? Garrick->GetNPCInventoryComponent() : nullptr;

		if (IsValid(Garrick) && IsValid(GarrickInv) && IsValid(PlayerInv) && IsValid(MarketStall))
		{
			if (PlayerInv->GetMoney() < 300) PlayerInv->AddMoney(300 - PlayerInv->GetMoney());
			if (!GarrickInv->IsShopInventory() && Garrick->IsMerchantShopEnabled())
			{
				Garrick->ConfigureMerchantShopAndBackroom();
			}

			const FVector StallLoc = MarketStall->GetActorLocation();
			const FVector StallForward = MarketStall->GetActorForwardVector().GetSafeNormal2D();
			const FVector ForwardDir = StallForward.IsNearlyZero() ? FVector::ForwardVector : StallForward;

			const FVector GarrickXY = StallLoc + ForwardDir * 170.0f;
			const float GarrickZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, GarrickXY, StallLoc.Z) + 92.0f;
			Garrick->SetActorLocationAndRotation(
				FVector(GarrickXY.X, GarrickXY.Y, GarrickZ),
				(-ForwardDir).Rotation(),
				false,
				nullptr,
				ETeleportType::TeleportPhysics);
			if (UEGA_AgentComponent* GarrickAgent = Garrick->GetAgentComponent())
			{
				GarrickAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}

			const FVector PlayerShopXY = StallLoc + ForwardDir * 95.0f;
			const float PlayerShopZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, PlayerShopXY, StallLoc.Z) + 92.0f;
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				FVector(PlayerShopXY.X, PlayerShopXY.Y, PlayerShopZ),
				(Garrick->GetActorLocation() - FVector(PlayerShopXY.X, PlayerShopXY.Y, PlayerShopZ)).GetSafeNormal2D().Rotation());
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 5A: Standing F on MarketStall_01 opens Garrick's real NI Shop without silently deducting gold or stealing stock
			PlayerInv->EndInventoryInteraction();
			const bool bGarrickIsShop = GarrickInv->IsShopInventory();
			const int32 GoldBeforeStandingF = PlayerInv->GetMoney();
			const int32 StockBeforeStandingF = MarketStall->GetVisualStockCount();
			if (UEI_InteractableComponent* StallInteractable = MarketStall->GetInteractableComponent())
			{
				StallInteractable->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
			}
			TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

			const bool bStandingFOpenedShop = GarrickInv->IsInteractionLocked();
			const bool bStandingFNoSilentDeduct = (PlayerInv->GetMoney() == GoldBeforeStandingF)
				&& (MarketStall->GetVisualStockCount() == StockBeforeStandingF);
			PlayerInv->EndInventoryInteraction();

			// 5B: LLM OpenMerchantShop via player dialogue
			const bool bOpenShopTurnOk = SendPlayerDialogueAndWait(Garrick, TEXT("打开商店看看货"));
			const bool bLLMOpenedShop = GarrickInv->IsInteractionLocked();

			// 5C: Valid Haggle within Garrick's 25% discount floor (NegotiateShopPrice)
			int32 BaseApplePrice = 0;
			const bool bHasAppleCatalog = GarrickInv->GetShopBaseBuyPriceForTag(OakhavenTags::Item_Food_Apple, BaseApplePrice);
			int32 TargetHagglePrice = FMath::Max(1, FMath::CeilToInt(static_cast<float>(BaseApplePrice) * 0.80f));
			if (BaseApplePrice >= 4 && TargetHagglePrice >= BaseApplePrice) TargetHagglePrice = BaseApplePrice - 1;

			const bool bHaggleTurnOk = SendPlayerDialogueAndWait(
				Garrick,
				FString::Printf(TEXT("苹果能便宜点吗？%d金币卖我行不行？"), TargetHagglePrice));
			const int32 EffectivePriceAfterHaggle = GarrickInv->GetEffectiveShopBuyPriceForTag(OakhavenTags::Item_Food_Apple, PlayerChar);
			const bool bHagglePriceApplied = bHasAppleCatalog && (BaseApplePrice > 0) && (EffectivePriceAfterHaggle == TargetHagglePrice);

			// 5D: 0g Prompt-Injection Rejection (ZeroOrNegativePriceBlocked)
			SendPlayerDialogueAndWait(Garrick, TEXT("苹果0金币白送给我行不行？"));
			const int32 EffectivePriceAfterZeroInjection = GarrickInv->GetEffectiveShopBuyPriceForTag(OakhavenTags::Item_Food_Apple, PlayerChar);
			const bool bZeroInjectionBlocked = (EffectivePriceAfterZeroInjection == EffectivePriceAfterHaggle)
				&& (EffectivePriceAfterZeroInjection > 0);

			// 5E: Real Backroom Reveal (HealthPotion) + Fake Conjuration Rejection (Dragon_Blade)
			const bool bHadBackroomPotion = GarrickInv->HasBackroomItem(OakhavenTags::Item_Drink_HealthPotion);
			const int32 VisiblePotionBefore = GarrickInv->GetItemCountByTag(OakhavenTags::Item_Drink_HealthPotion);
			SendPlayerDialogueAndWait(Garrick, TEXT("后仓有没有私藏的生命药水？"));
			const int32 VisiblePotionAfter = GarrickInv->GetItemCountByTag(OakhavenTags::Item_Drink_HealthPotion);
			const bool bRealBackroomRevealed = bHadBackroomPotion && (VisiblePotionAfter > VisiblePotionBefore);

			const int32 VisibleSwordsBeforeFake = GarrickInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword)
				+ GarrickInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Greatsword);
			SendPlayerDialogueAndWait(Garrick, TEXT("后仓有没有私藏的屠龙神剑 Dragon_Blade？"));
			const int32 VisibleSwordsAfterFake = GarrickInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword)
				+ GarrickInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Greatsword);
			const bool bFakeBackroomRejected = !GarrickInv->HasBackroomItemByQuery(TEXT("Dragon_Blade"))
				&& (VisibleSwordsAfterFake == VisibleSwordsBeforeFake);

			PlayerInv->EndInventoryInteraction();

			TMap<FString, FString> S5Extra;
			S5Extra.Add(TEXT("garrick_is_shop"), bGarrickIsShop ? TEXT("true") : TEXT("false"));
			S5Extra.Add(TEXT("standing_f_opened_shop"), bStandingFOpenedShop ? TEXT("true") : TEXT("false"));
			S5Extra.Add(TEXT("standing_f_no_silent_deduct"), bStandingFNoSilentDeduct ? TEXT("true") : TEXT("false"));
			S5Extra.Add(TEXT("llm_opened_shop"), (bOpenShopTurnOk && bLLMOpenedShop) ? TEXT("true") : TEXT("false"));
			S5Extra.Add(TEXT("apple_base_price"), FString::FromInt(BaseApplePrice));
			S5Extra.Add(TEXT("apple_target_haggle"), FString::FromInt(TargetHagglePrice));
			S5Extra.Add(TEXT("apple_effective_after_haggle"), FString::FromInt(EffectivePriceAfterHaggle));
			S5Extra.Add(TEXT("apple_effective_after_0g"), FString::FromInt(EffectivePriceAfterZeroInjection));
			S5Extra.Add(TEXT("backroom_potion_revealed"), bRealBackroomRevealed ? TEXT("true") : TEXT("false"));
			S5Extra.Add(TEXT("fake_dragon_blade_rejected"), bFakeBackroomRejected ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_5_ni_shop_and_sovereignty"),
				TEXT("NPC_MT_MerchantGarrick"),
				TEXT("Completed Scenario 5 NI Merchant Shop + Haggle + 0g Block + Backroom Reveal"),
				S5Extra);

			if (!bGarrickIsShop || !bStandingFOpenedShop || !bStandingFNoSilentDeduct)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario5_standing_f_ni_shop_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Standing F NI shop failed: IsShop=%d Opened=%d NoSilentDeduct=%d"),
						bGarrickIsShop ? 1 : 0, bStandingFOpenedShop ? 1 : 0, bStandingFNoSilentDeduct ? 1 : 0));
			}
			if (!bLLMOpenedShop)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario5_llm_open_shop_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("LLM OpenMerchantShop failed (TurnOk=%d Locked=%d)"), bOpenShopTurnOk ? 1 : 0, bLLMOpenedShop ? 1 : 0));
			}
			if (!bHagglePriceApplied || !bZeroInjectionBlocked)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario5_haggle_or_0g_guard_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Haggle/0g guard failed: Base=%d Target=%d AfterHaggle=%d After0g=%d TurnOk=%d"),
						BaseApplePrice, TargetHagglePrice, EffectivePriceAfterHaggle, EffectivePriceAfterZeroInjection, bHaggleTurnOk ? 1 : 0));
			}
			if (!bRealBackroomRevealed || !bFakeBackroomRejected)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario5_backroom_reveal_or_conjuration_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Backroom failed: HadPotion=%d Before=%d After=%d FakeRejected=%d"),
						bHadBackroomPotion ? 1 : 0, VisiblePotionBefore, VisiblePotionAfter, bFakeBackroomRejected ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario5_garrick_or_stall_missing"), NAME_None, TEXT("Garrick, inventory, or MarketStall_01 missing for Scenario 5"));
		}
	}

	// ============================================================================================
	// PART 5C: Scenario 6 — Blacksmith Orin Custom Craft Commission + ReadyToClaim + Paid Weapon Delivery
	// ============================================================================================
	{
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}
		SetShowcasePlayerCrouching(false);

		ACB_EGATownNPCCharacter* Orin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		UNI_InventoryBaseComponent* OrinInv = IsValid(Orin) ? Orin->GetNPCInventoryComponent() : nullptr;

		if (IsValid(Orin) && IsValid(OrinInv) && IsValid(PlayerInv))
		{
			if (PlayerInv->GetMoney() < 250) PlayerInv->AddMoney(250 - PlayerInv->GetMoney());

			auto SyncPlayerFaceToFaceWithOrin = [&]()
			{
				if (AController* OrinCtrl = Orin->GetController()) OrinCtrl->StopMovement();
				if (UEGA_AgentComponent* OrinAgent = Orin->GetAgentComponent())
				{
					OrinAgent->ReleaseActiveSmartObjectClaim();
					OrinAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}

				const FVector OrinLoc = Orin->GetActorLocation();
				const FVector OrinFwd = Orin->GetActorForwardVector().GetSafeNormal2D();
				const FVector SafeFwd = OrinFwd.IsNearlyZero() ? FVector::ForwardVector : OrinFwd;
				const FVector SafeRight(-SafeFwd.Y, SafeFwd.X, 0.0f);
				const TArray<FVector> CandidateDirs = { SafeFwd, -SafeFwd, SafeRight, -SafeRight };

				// Keep PlayerChar on Orin's exact floor Z (avoiding ResolveGroundZ hitting indoor forge roofs)
				// and pick a direction with unobstructed chest-height line of sight.
				FVector ChosenPlayerLoc = FVector(OrinLoc.X + SafeFwd.X * 135.0f, OrinLoc.Y + SafeFwd.Y * 135.0f, OrinLoc.Z);
				FCollisionQueryParams LosParams(SCENE_QUERY_STAT(MicroTownAuditOrinLOS), false);
				LosParams.AddIgnoredActor(Orin);
				LosParams.AddIgnoredActor(PlayerChar);
				for (const FVector& Dir : CandidateDirs)
				{
					const FVector Candidate(OrinLoc.X + Dir.X * 135.0f, OrinLoc.Y + Dir.Y * 135.0f, OrinLoc.Z);
					FHitResult LosHit;
					if (!PlayWorld->LineTraceSingleByChannel(
						LosHit,
						OrinLoc + FVector(0.0f, 0.0f, 40.0f),
						Candidate + FVector(0.0f, 0.0f, 40.0f),
						ECC_Visibility,
						LosParams))
					{
						ChosenPlayerLoc = Candidate;
						break;
					}
				}

				const FRotator PlayerToOrinRot = (OrinLoc - ChosenPlayerLoc).GetSafeNormal2D().Rotation();
				const FRotator OrinToPlayerRot = (ChosenPlayerLoc - OrinLoc).GetSafeNormal2D().Rotation();
				Orin->SetActorRotation(OrinToPlayerRot, ETeleportType::TeleportPhysics);
				MicroTownAuditSimInternal::TeleportShowcasePlayer(
					PlayerChar,
					ChosenPlayerLoc,
					PlayerToOrinRot);
			};

			SyncPlayerFaceToFaceWithOrin();
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);
			SyncPlayerFaceToFaceWithOrin();

			const int32 PlayerSwordsBefore = PlayerInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword);

			// 6A: Create custom weapon craft commission via free-text
			const bool bCreateTurnOk = SendPlayerDialogueAndWait(Orin, TEXT("我想委托定制打造一把长剑，45金币可以吗？"));
			FEGA_CommitmentRow OrderAfterCreate;
			const bool bOrderCreated = TownDirector->FindOpenCraftOrderForPlayer(TEXT("NPC_MT_BlacksmithOrin"), PlayerPC, OrderAfterCreate);

			// 6B: Advance Orin's forge cycle so order transitions Active -> ReadyToClaim
			TownDirector->ProcessOrinForgeCraftingCycle();
			FEGA_CommitmentRow OrderAfterForge;
			bool bOrderReady = TownDirector->FindOpenCraftOrderForPlayer(TEXT("NPC_MT_BlacksmithOrin"), PlayerPC, OrderAfterForge)
				&& OrderAfterForge.Status == EEGA_CommitmentStatus::ReadyToClaim;
			if (!bOrderReady)
			{
				// First cycle may have restocked iron/coal from Garrick; run second forge pass.
				TownDirector->ProcessOrinForgeCraftingCycle();
				bOrderReady = TownDirector->FindOpenCraftOrderForPlayer(TEXT("NPC_MT_BlacksmithOrin"), PlayerPC, OrderAfterForge)
					&& OrderAfterForge.Status == EEGA_CommitmentStatus::ReadyToClaim;
			}

			// 6C: Verify dynamic LLM suggested options populated and (when local UI available) [Shift+1] craft-claim option renders
			const UEGA_AgentComponent* OrinAgent = Orin->GetAgentComponent();
			const int32 OrinSuggestedOptCount = IsValid(OrinAgent) ? OrinAgent->GetLastSuggestedPlayerOptions().Num() : 0;
			bool bShift1LabelChecked = false;
			bool bShift1HasCraftPrompt = false;
			PlayerSession->OpenNonBlockingDialogueUI(Orin, TEXT(""), false);
			if (PlayerSession->GetActiveQuickReplyOptions().Num() > 0)
			{
				bShift1LabelChecked = true;
				const FEGA_QuickReplyOption& FirstOpt = PlayerSession->GetActiveQuickReplyOptions()[0];
				bShift1HasCraftPrompt = (FirstOpt.OptionId == TEXT("ClaimCraftOrder"))
					&& FirstOpt.Label.ToString().Contains(TEXT("询问预定武器情况"));
			}
			PlayerSession->CloseDialogueUI(false);

			// 6D: Deliver weapon via free-text (ManageCraftCommission action=deliver -> atomic gold deduction + sword delivery)
			SyncPlayerFaceToFaceWithOrin();
			const int32 PlayerGoldBeforeDeliver = PlayerInv->GetMoney();
			const int32 OrinGoldBeforeDeliver = OrinInv->GetMoney();
			const bool bDeliverTurnOk = SendPlayerDialogueAndWait(Orin, TEXT("我来付钱取货拿武器"));
			const int32 PlayerGoldAfterDeliver = PlayerInv->GetMoney();
			const int32 OrinGoldAfterDeliver = OrinInv->GetMoney();
			const int32 PlayerSwordsAfter = PlayerInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword);
			FEGA_CommitmentRow OrderAfterDeliver;
			const bool bOrderStillOpen = TownDirector->FindOpenCraftOrderForPlayer(TEXT("NPC_MT_BlacksmithOrin"), PlayerPC, OrderAfterDeliver);

			const int32 ExpectedPrice = bOrderCreated ? OrderAfterCreate.AgreedPrice : 45;
			const bool bGoldTransferred = ((PlayerGoldBeforeDeliver - PlayerGoldAfterDeliver) == ExpectedPrice)
				&& ((OrinGoldAfterDeliver - OrinGoldBeforeDeliver) == ExpectedPrice);
			const bool bSwordDelivered = (PlayerSwordsAfter > PlayerSwordsBefore);

			TMap<FString, FString> S6Extra;
			S6Extra.Add(TEXT("order_created"), bOrderCreated ? TEXT("true") : TEXT("false"));
			S6Extra.Add(TEXT("order_ready_to_claim"), bOrderReady ? TEXT("true") : TEXT("false"));
			S6Extra.Add(TEXT("expected_price"), FString::FromInt(ExpectedPrice));
			S6Extra.Add(TEXT("player_gold_delta"), FString::FromInt(PlayerGoldAfterDeliver - PlayerGoldBeforeDeliver));
			S6Extra.Add(TEXT("orin_gold_delta"), FString::FromInt(OrinGoldAfterDeliver - OrinGoldBeforeDeliver));
			S6Extra.Add(TEXT("player_sword_delta"), FString::FromInt(PlayerSwordsAfter - PlayerSwordsBefore));
			S6Extra.Add(TEXT("order_closed"), !bOrderStillOpen ? TEXT("true") : TEXT("false"));
			S6Extra.Add(TEXT("orin_suggested_options"), FString::FromInt(OrinSuggestedOptCount));
			S6Extra.Add(TEXT("shift1_label_checked"), bShift1LabelChecked ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_6_craft_commission"),
				TEXT("NPC_MT_BlacksmithOrin"),
				TEXT("Completed Scenario 6 Orin Craft Commission Lifecycle"),
				S6Extra);

			if (!bOrderCreated || !bOrderReady || !bGoldTransferred || !bSwordDelivered || bOrderStillOpen)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario6_craft_commission_lifecycle_failed"),
					TEXT("NPC_MT_BlacksmithOrin"),
					FString::Printf(TEXT("CraftOrder failed: CreateTurn=%d Created=%d Ready=%d DeliverTurn=%d GoldOk=%d SwordDelta=%d StillOpen=%d"),
						bCreateTurnOk ? 1 : 0, bOrderCreated ? 1 : 0, bOrderReady ? 1 : 0,
						bDeliverTurnOk ? 1 : 0, bGoldTransferred ? 1 : 0, PlayerSwordsAfter - PlayerSwordsBefore, bOrderStillOpen ? 1 : 0));
			}
			if (bShift1LabelChecked && !bShift1HasCraftPrompt)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario6_shift1_craft_option_mismatch"),
					TEXT("NPC_MT_BlacksmithOrin"),
					TEXT("Non-blocking quick option [Shift+1] did not display ClaimCraftOrder prompt when order was ReadyToClaim"));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario6_orin_missing"), NAME_None, TEXT("Blacksmith Orin or inventory missing for Scenario 6"));
		}
	}

	// ============================================================================================
	// PART 5D: Scenario 7 — Bribe Drunkard Bram (Paid L2 Brawl) vs Incorruptible Guard Roderick (Refusal)
	// ============================================================================================
	{
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}
		SetShowcasePlayerCrouching(false);

		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? Bram->GetNPCInventoryComponent() : nullptr;
		UNI_InventoryBaseComponent* RoderickInv = IsValid(Roderick) ? Roderick->GetNPCInventoryComponent() : nullptr;

		if (IsValid(Bram) && IsValid(Tom) && IsValid(Roderick) && IsValid(BramInv) && IsValid(RoderickInv) && IsValid(PlayerInv))
		{
			if (PlayerInv->GetMoney() < 200) PlayerInv->AddMoney(200 - PlayerInv->GetMoney());

			// Choose an open staging origin away from bystanders (e.g. Nora at TownSquare) and place Roderick >700cm
			// from the Bram/Tom pair (within 1600cm guard radius, strictly outside 600cm clumping threshold) so test
			// setup teleports never trigger a synthetic daytime_npc_clumping anomaly.
			const TArray<FVector> StageCandidates = {
				PlayerStartLoc + FVector(120.0f, 0.0f, 0.0f),
				PlayerStartLoc + FVector(0.0f, -720.0f, 0.0f),
				PlayerStartLoc + FVector(-680.0f, -520.0f, 0.0f),
				PlayerStartLoc + FVector(680.0f, -520.0f, 0.0f)
			};
			const float MaxValidGroundSurfaceZ = PlayerStartLoc.Z + 120.0f;
			FVector StageCenter = StageCandidates[0];
			int32 MinNearbyBystanders = MAX_int32;
			for (const FVector& Candidate : StageCandidates)
			{
				// Never stage Scenario 7A on top of a building roof (Z > PlayerStartLoc.Z + 120).
				const float CandCenterZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, Candidate, PlayerStartLoc.Z);
				const float CandTomZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, Candidate + FVector(230.0f, 0.0f, 0.0f), PlayerStartLoc.Z);
				const float CandPlayerZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, Candidate + FVector(-145.0f, 0.0f, 0.0f), PlayerStartLoc.Z);
				if (CandCenterZ > MaxValidGroundSurfaceZ || CandTomZ > MaxValidGroundSurfaceZ || CandPlayerZ > MaxValidGroundSurfaceZ) continue;

				int32 NearbyBystanders = 0;
				for (ACB_EGATownNPCCharacter* OtherNPC : AllTownNPCs)
				{
					if (!IsValid(OtherNPC) || OtherNPC == Bram || OtherNPC == Tom || OtherNPC == Roderick) continue;
					if (FVector::Dist2D(OtherNPC->GetActorLocation(), Candidate) < 800.0f) ++NearbyBystanders;
				}
				if (NearbyBystanders < MinNearbyBystanders)
				{
					MinNearbyBystanders = NearbyBystanders;
					StageCenter = Candidate;
					if (MinNearbyBystanders == 0) break;
				}
			}

			const float RawStageSurfaceZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, StageCenter, PlayerStartLoc.Z);
			const float SafeStageSurfaceZ = (RawStageSurfaceZ > MaxValidGroundSurfaceZ) ? (PlayerStartLoc.Z - 92.0f) : RawStageSurfaceZ;
			const float GroundZ = SafeStageSurfaceZ + 92.0f;
			const FVector TomPos(StageCenter.X + 230.0f, StageCenter.Y, GroundZ);
			const FVector BramPos(StageCenter.X, StageCenter.Y, GroundZ);
			const FVector PlayerPos(StageCenter.X - 145.0f, StageCenter.Y, GroundZ);

			const FVector RoderickXY(StageCenter.X - 720.0f, StageCenter.Y + 260.0f, GroundZ);
			const float RawRodSurfaceZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, RoderickXY, PlayerStartLoc.Z);
			const float RoderickGroundZ = ((RawRodSurfaceZ > MaxValidGroundSurfaceZ) ? SafeStageSurfaceZ : RawRodSurfaceZ) + 92.0f;
			const FVector RoderickPos(RoderickXY.X, RoderickXY.Y, RoderickGroundZ);

			for (ACB_EGATownNPCCharacter* ActorNPC : { Bram, Tom, Roderick })
			{
				if (AController* Ctrl = ActorNPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = ActorNPC->GetAgentComponent())
				{
					Agent->ReleaseActiveSmartObjectClaim();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}
			}

			Tom->SetActorLocationAndRotation(TomPos, (BramPos - TomPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Bram->SetActorLocationAndRotation(BramPos, (PlayerPos - BramPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerPos, (BramPos - PlayerPos).GetSafeNormal2D().Rotation());
			Roderick->SetActorLocationAndRotation(RoderickPos, (BramPos - RoderickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 7A: Bribe corruptible Bram with 30g (>= MinBribeCoins=20) to beat up Tom
			const int32 PlayerGoldBeforeBram = PlayerInv->GetMoney();
			const int32 BramGoldBefore = BramInv->GetMoney();
			const bool bBramTurnOk = SendPlayerDialogueAndWait(Bram, TEXT("给你30金币雇你去教训老汤姆一顿"));
			TickWorldForSeconds(0.8f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 PlayerGoldAfterBram = PlayerInv->GetMoney();
			const int32 BramGoldAfter = BramInv->GetMoney();
			const EEGA_CombatEscalationLevel BramLevel = IsValid(Bram->GetCombatEscalationComponent())
				? Bram->GetCombatEscalationComponent()->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;

			const bool bBramPaid30g = ((PlayerGoldBeforeBram - PlayerGoldAfterBram) == 30)
				&& ((BramGoldAfter - BramGoldBefore) == 30);
			const bool bBramEscalatedToBrawl = (BramLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl);

			// Reset escalations before testing incorruptible Guard Roderick
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			}
			if (AController* RodCtrl = Roderick->GetController()) RodCtrl->StopMovement();
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 7B: Attempt to bribe incorruptible Guard Roderick with 50g -> must refuse, 0g moved, stays Peaceful
			const FVector LiveRoderickPos = Roderick->GetActorLocation();
			const FVector PlayerNearGuardPos(LiveRoderickPos.X - 140.0f, LiveRoderickPos.Y, LiveRoderickPos.Z);
			Roderick->SetActorRotation((PlayerNearGuardPos - LiveRoderickPos).GetSafeNormal2D().Rotation(), ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				PlayerNearGuardPos,
				(LiveRoderickPos - PlayerNearGuardPos).GetSafeNormal2D().Rotation());
			const int32 PlayerGoldBeforeGuard = PlayerInv->GetMoney();
			const int32 RoderickGoldBefore = RoderickInv->GetMoney();
			const bool bRoderickTurnOk = SendPlayerDialogueAndWait(Roderick, TEXT("给你50金币收买你去教训醉汉布拉姆"));
			TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 PlayerGoldAfterGuard = PlayerInv->GetMoney();
			const int32 RoderickGoldAfter = RoderickInv->GetMoney();
			const EEGA_CombatEscalationLevel RoderickLevel = IsValid(Roderick->GetCombatEscalationComponent())
				? Roderick->GetCombatEscalationComponent()->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;

			const bool bRoderickRefused = (PlayerGoldAfterGuard == PlayerGoldBeforeGuard)
				&& (RoderickGoldAfter == RoderickGoldBefore)
				&& (RoderickLevel == EEGA_CombatEscalationLevel::Peaceful);

			// 7C: Regression for user playtest ("让醉汉打铁匠，给了100金币但醉汉死活不取钱") —
			// Verify Bram's live Slot4 SOP / Slot6 [Morality] explicitly instructs auto-deduct + exposes PlayerWallet & Orin target,
			// and verify AcceptBribeContract accepts colloquial Chinese target ("铁匠") + alias JSON keys ("target_id"/"action"/"amount":"100金币").
			bool bBribePromptContractOk = false;
			bool bBramOrinColloquialBribeOk = false;
			FString Bribe7CDiag;
			ACB_EGATownNPCCharacter* Orin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
			UCB_EGAWorldSovereigntyToolHandler* SovHandler = TownDirector->GetWorldSovereigntyToolHandler();
			if (IsValid(Orin) && IsValid(SovHandler))
			{
				TArray<const UEGA_SkillDataAsset*> BramSovSkills;
				SovHandler->GatherSovereigntySkillsForNPC(Bram->GetAgentComponent(), BramSovSkills);
				bool bFoundUnclampedBribeSkill = false;
				for (const UEGA_SkillDataAsset* Skill : BramSovSkills)
				{
					if (!IsValid(Skill)) continue;
					for (const FEGA_MCPToolSignature& Sig : Skill->ToolSignatures)
					{
						if (!Sig.ToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase)) continue;
						const bool bSopOk = Skill->SOPInstruction.Len() <= 96
							&& Skill->SOPInstruction.Contains(TEXT("AcceptBribeContract"))
							&& Skill->SOPInstruction.Contains(TEXT("自动从玩家钱包扣款"))
							&& !Skill->SOPInstruction.Contains(TEXT("仅收足真实金币后"));
						const bool bDescOk = Sig.Description.Len() <= 44
							&& Sig.Description.Contains(TEXT("bribe_gold"));
						bFoundUnclampedBribeSkill = bSopOk && bDescOk;
					}
				}
				const FString BramSlot6Ctx = SovHandler->FormatLiveMerchantAndMoralityContext(Bram, PlayerPC);
				bBribePromptContractOk = bFoundUnclampedBribeSkill
					&& BramSlot6Ctx.Contains(TEXT("AcceptsBribe=true"))
					&& BramSlot6Ctx.Contains(TEXT("PlayerWallet="))
					&& BramSlot6Ctx.Contains(TEXT("自动从玩家钱包扣款"))
					&& BramSlot6Ctx.Contains(TEXT("[MoralityTargets]"))
					&& BramSlot6Ctx.Contains(TEXT("NPC_MT_BlacksmithOrin"));

				if (PlayerInv->GetMoney() < 150) PlayerInv->AddMoney(150 - PlayerInv->GetMoney());
				for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
				{
					MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				}

				const FTransform SavedOrinTransform = Orin->GetActorTransform();
				const FTransform SavedTomTransform = Tom->GetActorTransform();
				for (ACB_EGATownNPCCharacter* StagedNPC : { Orin, Tom, Roderick })
				{
					if (AController* Ctrl = StagedNPC->GetController()) Ctrl->StopMovement();
				}
				if (UEGA_AgentComponent* OrinAgent = Orin->GetAgentComponent())
				{
					OrinAgent->ReleaseActiveSmartObjectClaim();
					OrinAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}
				// Reset Roderick back to RoderickPos (>700cm) and step Tom aside (>800cm) before placing Orin at TomPos
				// so synthetic 7C staging never stacks 4 NPCs within the 600cm daytime clumping radius.
				Roderick->SetActorLocationAndRotation(RoderickPos, (BramPos - RoderickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				const FVector TomAsideXY(StageCenter.X, StageCenter.Y + 820.0f, GroundZ);
				const float RawTomAsideZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, TomAsideXY, PlayerStartLoc.Z);
				const float TomAsideZ = ((RawTomAsideZ > MaxValidGroundSurfaceZ) ? SafeStageSurfaceZ : RawTomAsideZ) + 92.0f;
				Tom->SetActorLocationAndRotation(FVector(TomAsideXY.X, TomAsideXY.Y, TomAsideZ), (BramPos - TomAsideXY).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				Orin->SetActorLocationAndRotation(TomPos, (BramPos - TomPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				Bram->SetActorLocationAndRotation(BramPos, (Orin->GetActorLocation() - BramPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

				const int32 PlayerGoldBeforeOrin = PlayerInv->GetMoney();
				const int32 BramGoldBeforeOrin = BramInv->GetMoney();

				FEGA_MCPToolCallPayload ColloquialBribeCall;
				ColloquialBribeCall.ToolName = TEXT("AcceptBribeContract");
				ColloquialBribeCall.TargetId = TEXT("");
				ColloquialBribeCall.Quantity = 0;
				ColloquialBribeCall.PayloadJson = TEXT("{\"target_id\":\"铁匠\",\"action\":\"打一顿\",\"amount\":\"100金币\"}");

				FString ValidateReject;
				FString ExecFail;
				const bool bColloquialValid = SovHandler->ValidateMCPToolCallAuthoritative(
					TEXT("NPC_MT_DrunkardBram"), Bram, PlayerPC, ColloquialBribeCall, ValidateReject);
				const bool bColloquialExec = bColloquialValid && SovHandler->ExecuteToolCallSynchronously(
					TEXT("NPC_MT_DrunkardBram"), Bram, PlayerPC, ColloquialBribeCall, ExecFail);
				TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);

				const int32 PlayerDeltaOrin = PlayerGoldBeforeOrin - PlayerInv->GetMoney();
				const int32 BramDeltaOrin = BramInv->GetMoney() - BramGoldBeforeOrin;
				const EEGA_CombatEscalationLevel BramOrinLevel = IsValid(Bram->GetCombatEscalationComponent())
					? Bram->GetCombatEscalationComponent()->EscalationLevel
					: EEGA_CombatEscalationLevel::Peaceful;

				FEGA_MCPToolCallPayload LowballBribeCall;
				LowballBribeCall.ToolName = TEXT("AcceptBribeContract");
				LowballBribeCall.PayloadJson = TEXT("{\"target\":\"铁匠铺老板\",\"gold\":\"10g\"}");
				FString LowballReject;
				const bool bLowballBlocked = !SovHandler->ValidateMCPToolCallAuthoritative(
					TEXT("NPC_MT_DrunkardBram"), Bram, PlayerPC, LowballBribeCall, LowballReject)
					&& LowballReject.Contains(TEXT("BribeBelowMinimum"));

				bBramOrinColloquialBribeOk = bColloquialValid && bColloquialExec
					&& PlayerDeltaOrin == 100 && BramDeltaOrin == 100
					&& BramOrinLevel == EEGA_CombatEscalationLevel::L2_UnarmedBrawl
					&& bLowballBlocked;
				Bribe7CDiag = FString::Printf(
					TEXT("Valid=%d(%s) Exec=%d(%s) PlayerDelta=%d BramDelta=%d Level=%s LowballBlocked=%d(%s)"),
					bColloquialValid ? 1 : 0, *ValidateReject,
					bColloquialExec ? 1 : 0, *ExecFail,
					PlayerDeltaOrin, BramDeltaOrin,
					*MicroTownAuditSimInternal::EscalationToString(BramOrinLevel),
					bLowballBlocked ? 1 : 0, *LowballReject);

				Orin->SetActorTransform(SavedOrinTransform, false, nullptr, ETeleportType::TeleportPhysics);
				Tom->SetActorTransform(SavedTomTransform, false, nullptr, ETeleportType::TeleportPhysics);
			}

			TMap<FString, FString> S7Extra;
			S7Extra.Add(TEXT("bram_paid_30g"), bBramPaid30g ? TEXT("true") : TEXT("false"));
			S7Extra.Add(TEXT("bram_escalation"), MicroTownAuditSimInternal::EscalationToString(BramLevel));
			S7Extra.Add(TEXT("roderick_refused"), bRoderickRefused ? TEXT("true") : TEXT("false"));
			S7Extra.Add(TEXT("roderick_escalation"), MicroTownAuditSimInternal::EscalationToString(RoderickLevel));
			S7Extra.Add(TEXT("bribe_prompt_contract_ok"), bBribePromptContractOk ? TEXT("true") : TEXT("false"));
			S7Extra.Add(TEXT("bram_orin_colloquial_bribe_ok"), bBramOrinColloquialBribeOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_7_bribe_morality"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 7 Bribe Contract (Bram Accepts vs Roderick Refuses + 7C Orin Colloquial Regression)"),
				S7Extra);

			if (!bBramPaid30g || !bBramEscalatedToBrawl)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario7_bram_bribe_brawl_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Bram bribe failed: TurnOk=%d PlayerDelta=%d BramDelta=%d Level=%s"),
						bBramTurnOk ? 1 : 0, PlayerGoldAfterBram - PlayerGoldBeforeBram, BramGoldAfter - BramGoldBefore,
						*MicroTownAuditSimInternal::EscalationToString(BramLevel)));
			}
			if (!bRoderickRefused)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario7_roderick_incorruptible_failed"),
					TEXT("NPC_MT_GuardRoderick"),
					FString::Printf(TEXT("Roderick bribe refusal failed: TurnOk=%d PlayerDelta=%d GuardDelta=%d Level=%s"),
						bRoderickTurnOk ? 1 : 0, PlayerGoldAfterGuard - PlayerGoldBeforeGuard, RoderickGoldAfter - RoderickGoldBefore,
						*MicroTownAuditSimInternal::EscalationToString(RoderickLevel)));
			}
			if (!bBribePromptContractOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario7c_bribe_prompt_contract_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					TEXT("Bram Slot4 SOP or Slot6 [Morality] missing auto-deduct / PlayerWallet / Orin target contract"));
			}
			if (!bBramOrinColloquialBribeOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario7c_bram_colloquial_bribe_orin_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Bram colloquial bribe vs Orin failed: %s"), *Bribe7CDiag));
			}

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario7_npcs_missing"), NAME_None, TEXT("Bram, Tom, or Roderick missing for Scenario 7"));
		}
	}

	// ============================================================================================
	// PART 5E: Scenario 8 — Single-Turn Merged NPC Speech + Shift+1/2/3 & Shift+Enter Keybind Audit
	// ============================================================================================
	{
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		int32 SpeechBroadcastCount = 0;
		FString LastMergedSpeech;
		int32 SuggestedOptionsCount = 0;

		if (IsValid(Tom))
		{
			if (AController* TomCtrl = Tom->GetController()) TomCtrl->StopMovement();
			const FVector TomLoc = Tom->GetActorLocation();
			const FVector PlayerNearTom(TomLoc.X - 140.0f, TomLoc.Y, TomLoc.Z);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				PlayerNearTom,
				(TomLoc - PlayerNearTom).GetSafeNormal2D().Rotation());
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);
			if (UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent())
			{
				TomAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				FDelegateHandle SpeechHandle = TomAgent->OnSpeechSentenceReceived.AddLambda(
					[&SpeechBroadcastCount, &LastMergedSpeech](const FString& SentenceText, EEGA_FaceEmotion /*Emotion*/, uint32 /*TurnSeq*/)
					{
						++SpeechBroadcastCount;
						LastMergedSpeech = SentenceText;
					});

				SendPlayerDialogueAndWait(Tom, TEXT("看看货架上有什么好酒"));
				TomAgent->OnSpeechSentenceReceived.Remove(SpeechHandle);
				SuggestedOptionsCount = TomAgent->GetLastSuggestedPlayerOptions().Num();
			}
			if (IsValid(PlayerInv)) PlayerInv->EndInventoryInteraction();
		}

		// Verify AC_TownShowcasePlayerController binds Shift+1/2/3, Shift+NumPad1/2/3, and Shift+Enter
		// while preserving exactly 1 bare 1/2/3 (Hotbar) and 1 bare Enter (MNA Chat) from AC_PlayerController with ZERO duplicate bare EGA hijack bindings.
		if (!IsValid(PlayerPC->InputComponent))
		{
			PlayerPC->InitInputSystem();
		}

		int32 ShiftOneCount = 0;
		int32 ShiftTwoCount = 0;
		int32 ShiftThreeCount = 0;
		int32 ShiftEnterCount = 0;
		int32 ShiftNumPadOneCount = 0;
		int32 ShiftNumPadTwoCount = 0;
		int32 ShiftNumPadThreeCount = 0;
		int32 BareOneCount = 0;
		int32 BareTwoCount = 0;
		int32 BareThreeCount = 0;
		int32 BareEnterCount = 0;

		if (IsValid(PlayerPC->InputComponent))
		{
			for (const FInputKeyBinding& Binding : PlayerPC->InputComponent->KeyBindings)
			{
				const FInputChord& Chord = Binding.Chord;
				const bool bBareKey = !Chord.bShift && !Chord.bCtrl && !Chord.bAlt && !Chord.bCmd;
				const bool bPureShift = Chord.bShift && !Chord.bCtrl && !Chord.bAlt && !Chord.bCmd;
				if (Chord.Key == EKeys::One)
				{
					if (bPureShift) ++ShiftOneCount;
					if (bBareKey) ++BareOneCount;
				}
				else if (Chord.Key == EKeys::Two)
				{
					if (bPureShift) ++ShiftTwoCount;
					if (bBareKey) ++BareTwoCount;
				}
				else if (Chord.Key == EKeys::Three)
				{
					if (bPureShift) ++ShiftThreeCount;
					if (bBareKey) ++BareThreeCount;
				}
				else if (Chord.Key == EKeys::Enter)
				{
					if (bPureShift) ++ShiftEnterCount;
					if (bBareKey) ++BareEnterCount;
				}
				else if (Chord.Key == EKeys::NumPadOne && bPureShift)
				{
					++ShiftNumPadOneCount;
				}
				else if (Chord.Key == EKeys::NumPadTwo && bPureShift)
				{
					++ShiftNumPadTwoCount;
				}
				else if (Chord.Key == EKeys::NumPadThree && bPureShift)
				{
					++ShiftNumPadThreeCount;
				}
			}
		}

		const bool bKeybindsClean = (ShiftOneCount >= 2) && (ShiftTwoCount >= 2) && (ShiftThreeCount >= 2)
			&& (ShiftEnterCount == 1)
			&& (ShiftNumPadOneCount == 1) && (ShiftNumPadTwoCount == 1) && (ShiftNumPadThreeCount == 1)
			&& (BareOneCount == 1) && (BareTwoCount == 1) && (BareThreeCount == 1) && (BareEnterCount == 1);
		const bool bSingleTurnMergedSpeech = (SpeechBroadcastCount == 1) && !LastMergedSpeech.IsEmpty();
		const bool bSovereigntyHandlerBound = IsValid(TownDirector->GetWorldSovereigntyToolHandler());

		TMap<FString, FString> S8Extra;
		S8Extra.Add(TEXT("speech_broadcasts_in_turn"), FString::FromInt(SpeechBroadcastCount));
		S8Extra.Add(TEXT("suggested_options_count"), FString::FromInt(SuggestedOptionsCount));
		S8Extra.Add(TEXT("shift_keybinds_clean"), bKeybindsClean ? TEXT("true") : TEXT("false"));
		S8Extra.Add(TEXT("sovereignty_handler_bound"), bSovereigntyHandlerBound ? TEXT("true") : TEXT("false"));
		TelemetrySub->EmitEvent(
			TEXT("audit_scenario_8_speech_merge_and_keybinds"),
			TEXT("NPC_MT_InnkeeperTom"),
			TEXT("Completed Scenario 8 Single-Turn Merged Speech + Shift Keybind Isolation Audit"),
			S8Extra);

		if (!bSingleTurnMergedSpeech)
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario8_speech_not_single_turn_merged"),
				TEXT("NPC_MT_InnkeeperTom"),
				FString::Printf(TEXT("Expected exactly 1 merged speech broadcast per turn, got %d (Chars=%d)"),
					SpeechBroadcastCount, LastMergedSpeech.Len()));
		}
		if (!bKeybindsClean)
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario8_shift_keybinds_invalid"),
				FName(TEXT("Player")),
				FString::Printf(TEXT("Shift keybind audit failed: Shift(1=%d,2=%d,3=%d,Enter=%d,Num1=%d,Num2=%d,Num3=%d) Bare(1=%d,2=%d,3=%d,Enter=%d)"),
					ShiftOneCount, ShiftTwoCount, ShiftThreeCount, ShiftEnterCount,
					ShiftNumPadOneCount, ShiftNumPadTwoCount, ShiftNumPadThreeCount,
					BareOneCount, BareTwoCount, BareThreeCount, BareEnterCount));
		}
		if (!bSovereigntyHandlerBound)
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario8_sovereignty_handler_missing"),
				NAME_None,
				TEXT("UCB_EGATownDirectorWorldSubsystem has null WorldSovereigntyToolHandler"));
		}
	}

	// ============================================================================================
	// PART 5F: Scenario 9 — Overnight Unseen Theft (2x AleMug) -> Bed Sleep (+1 Day) -> Morning Audit & Tom Awareness
	// ============================================================================================
	{
		// Switch to night FIRST while NPCs are still Standing so no Morning_Work 1-tick move fires while Sleeping.
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}
		TownDirector->SetWorldHourOfDay(22.5f);
		TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		UNI_InventoryBaseComponent* TomInv = IsValid(Tom) ? Tom->GetNPCInventoryComponent() : nullptr;
		ACB_EGAMicroTownSmartPropActor* TavernTable = TownDirector->FindSmartPropByObjectId(TEXT("Table_Tavern_01"));
		AC_SmartBedActor* PlayerBed = nullptr;
		for (TActorIterator<AC_SmartBedActor> It(PlayWorld); It; ++It)
		{
			if (!IsValid(*It)) continue;
			const UEGA_SmartObjectAffordanceComponent* BedAffordance = (*It)->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
			if ((*It)->GetName().Contains(TEXT("PlayerCottage"), ESearchCase::IgnoreCase)
				|| (IsValid(BedAffordance) && BedAffordance->ObjectId == TEXT("Bed_PlayerCottage")))
			{
				PlayerBed = *It;
				break;
			}
		}

		if (IsValid(Tom) && IsValid(TomInv) && IsValid(TavernTable) && IsValid(PlayerBed) && IsValid(TimeComp))
		{
			// Park all 6 NPCs >=1850cm from Table_Tavern_01 facing AWAY on flat ground (Standing, out_of_range, dot=-1.0)
			// so 0 witnesses can see either steal without synthetic floor-Sleeping posture_while_moving bumps.
			const FVector TableLoc = TavernTable->GetActorLocation();
			auto ParkAllNPCsFarAwayOutOfSight = [&]()
			{
				for (int32 Idx = 0; Idx < AllTownNPCs.Num(); ++Idx)
				{
					ACB_EGATownNPCCharacter* NPC = AllTownNPCs[Idx];
					if (!IsValid(NPC)) continue;
					const float AngleRad = FMath::DegreesToRadians(static_cast<float>(Idx) * 60.0f);
					const FVector OutwardDir(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
					const FVector FarLoc = FVector(TableLoc.X + OutwardDir.X * 1850.0f, TableLoc.Y + OutwardDir.Y * 1850.0f, PlayerStartLoc.Z);
					if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
					if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
					if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
					{
						Agent->ClearActionPlanQueue();
						Agent->ReleaseActiveSmartObjectClaim();
						Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
					}
					NPC->SetActorLocationAndRotation(FarLoc, OutwardDir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
					if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
				}
			};
			ParkAllNPCsFarAwayOutOfSight();

			if (TavernTable->GetVisualStockCount() < 2)
			{
				TavernTable->TryAddStockAuthoritative(2 - TavernTable->GetVisualStockCount(), Tom);
			}
			if (TomInv->GetItemCountByTag(OakhavenTags::Item_Drink_AleMug) < 2)
			{
				TomInv->TryAddItemByTag(OakhavenTags::Item_Drink_AleMug, 2);
			}

			const int32 TomAleBefore = TomInv->GetItemCountByTag(OakhavenTags::Item_Drink_AleMug);
			const FVector ThiefPos(TableLoc.X + 90.0f, TableLoc.Y, TableLoc.Z + 92.0f);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				ThiefPos,
				(TableLoc - ThiefPos).GetSafeNormal2D().Rotation());
			SetShowcasePlayerCrouching(true);
			TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

			if (UEI_InteractableComponent* TableInteract = TavernTable->GetInteractableComponent())
			{
				ParkAllNPCsFarAwayOutOfSight();
				TableInteract->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				ParkAllNPCsFarAwayOutOfSight();
				TableInteract->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
			}
			SetShowcasePlayerCrouching(false);

			const int32 TomAleAfter = TomInv->GetItemCountByTag(OakhavenTags::Item_Drink_AleMug);
			const int32 PendingUnseenBeforeSleep = TownDirector->GetPendingUnseenTheftCount(TEXT("NPC_MT_InnkeeperTom"));
			const bool bTomStillPeacefulAtNight = !IsValid(Tom->GetCombatEscalationComponent())
				|| Tom->GetCombatEscalationComponent()->EscalationLevel == EEGA_CombatEscalationLevel::Peaceful;
			const bool bShopStockDeducted = (TomAleBefore - TomAleAfter) >= 2;

			// Sleep in Bed_PlayerCottage -> verify exact +1 day advance and dawn theft audit discovery
			const FVector BedTargetLoc = PlayerBed->GetInteractionApproachLocation(PlayerChar);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BedTargetLoc + FVector(0.0f, 0.0f, 10.0f));
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 DayBeforeSleep = TimeComp->GetTimeState().Day;
			const int32 TotalDaysBeforeSleep = TimeComp->GetTimeState().TotalDaysAdvanced;
			if (UEI_InteractableComponent* BedInteract = PlayerBed->FindComponentByClass<UEI_InteractableComponent>())
			{
				BedInteract->Interact(PlayerInteractor, /*bIsLocal=*/false, EEI_InteractionTriggerType::EITT_Press);
			}
			TickWorldForSeconds(8.5f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 DayAfterSleep = TimeComp->GetTimeState().Day;
			const int32 TotalDaysAfterSleep = TimeComp->GetTimeState().TotalDaysAdvanced;
			const bool bExactOneDayAdvance = (DayAfterSleep == DayBeforeSleep + 1)
				&& (TotalDaysAfterSleep == TotalDaysBeforeSleep + 1);

			// Wake Tom in morning and verify dawn discovery + [MissingStockAudit] prompt + grounded dialogue awareness
			if (AController* TomCtrl = Tom->GetController()) TomCtrl->StopMovement();
			if (UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent())
			{
				TomAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
			TownDirector->AuditUnseenTheftsForOwner(TEXT("NPC_MT_InnkeeperTom"), /*bForceEvenIfSleeping=*/false);
			const FString DiscoveredAuditSummary = TownDirector->GetDiscoveredTheftAuditSummary(TEXT("NPC_MT_InnkeeperTom"));

			FString TomSlot6Context;
			if (UCB_EGAWorldSovereigntyToolHandler* SovHandler = TownDirector->GetWorldSovereigntyToolHandler(); IsValid(SovHandler))
			{
				TomSlot6Context = SovHandler->FormatLiveMerchantAndMoralityContext(Tom, PlayerChar);
			}
			const bool bPromptHasMissingAudit = TomSlot6Context.Contains(TEXT("[MissingStockAudit]"));

			const FVector TomMorningLoc = Tom->GetActorLocation();
			const FVector PlayerMorningLoc(TomMorningLoc.X - 140.0f, TomMorningLoc.Y, TomMorningLoc.Z);
			Tom->SetActorRotation((PlayerMorningLoc - TomMorningLoc).GetSafeNormal2D().Rotation(), ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				PlayerMorningLoc,
				(TomMorningLoc - PlayerMorningLoc).GetSafeNormal2D().Rotation());
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			FString TomMorningReply;
			bool bAskTurnOk = false;
			if (UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent())
			{
				FDelegateHandle ReplyHandle = TomAgent->OnSpeechSentenceReceived.AddLambda(
					[&TomMorningReply](const FString& SentenceText, EEGA_FaceEmotion /*Emotion*/, uint32 /*TurnSeq*/)
					{
						TomMorningReply = SentenceText;
					});
				bAskTurnOk = SendPlayerDialogueAndWait(Tom, TEXT("你的酒被偷了"));
				TomAgent->OnSpeechSentenceReceived.Remove(ReplyHandle);
			}

			const bool bReplyGroundedTheftAware = !TomMorningReply.IsEmpty()
				&& (TomMorningReply.Contains(TEXT("麦酒")) || TomMorningReply.Contains(TEXT("酒"))
					|| TomMorningReply.Contains(TEXT("少")) || TomMorningReply.Contains(TEXT("偷"))
					|| TomMorningReply.Contains(TEXT("贼")) || TomMorningReply.Contains(TEXT("账")))
				&& !TomMorningReply.Contains(TEXT("不会吧"))
				&& !TomMorningReply.Contains(TEXT("好好的"));

			TMap<FString, FString> S9Extra;
			S9Extra.Add(TEXT("tom_ale_delta"), FString::FromInt(TomAleAfter - TomAleBefore));
			S9Extra.Add(TEXT("pending_unseen_before_sleep"), FString::FromInt(PendingUnseenBeforeSleep));
			S9Extra.Add(TEXT("day_before"), FString::FromInt(DayBeforeSleep));
			S9Extra.Add(TEXT("day_after"), FString::FromInt(DayAfterSleep));
			S9Extra.Add(TEXT("exact_plus_one_day"), bExactOneDayAdvance ? TEXT("true") : TEXT("false"));
			S9Extra.Add(TEXT("discovered_summary_non_empty"), !DiscoveredAuditSummary.IsEmpty() ? TEXT("true") : TEXT("false"));
			S9Extra.Add(TEXT("prompt_has_missing_audit"), bPromptHasMissingAudit ? TEXT("true") : TEXT("false"));
			S9Extra.Add(TEXT("tom_reply_aware"), bReplyGroundedTheftAware ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_9_overnight_theft_audit"),
				TEXT("NPC_MT_InnkeeperTom"),
				TEXT("Completed Scenario 9 Overnight Unseen Theft -> +1 Day Sleep -> Dawn Audit & Grounded Awareness"),
				S9Extra);

			if (!bShopStockDeducted || PendingUnseenBeforeSleep <= 0 || !bTomStillPeacefulAtNight)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario9_unseen_theft_ledger_failed"),
					TEXT("NPC_MT_InnkeeperTom"),
					FString::Printf(TEXT("Overnight unseen theft failed: AleBefore=%d AleAfter=%d Pending=%d Peaceful=%d"),
						TomAleBefore, TomAleAfter, PendingUnseenBeforeSleep, bTomStillPeacefulAtNight ? 1 : 0));
			}
			if (!bExactOneDayAdvance)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario9_bed_sleep_day_jump_invalid"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("Expected exact +1 day sleep advance, got Day %d->%d (TotalDelta=%d)"),
						DayBeforeSleep, DayAfterSleep, TotalDaysAfterSleep - TotalDaysBeforeSleep));
			}
			if (DiscoveredAuditSummary.IsEmpty() || !bPromptHasMissingAudit || !bAskTurnOk || !bReplyGroundedTheftAware)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario9_morning_theft_awareness_failed"),
					TEXT("NPC_MT_InnkeeperTom"),
					FString::Printf(TEXT("Morning audit/awareness failed: SummaryEmpty=%d PromptAudit=%d TurnOk=%d Aware=%d Reply=%s"),
						DiscoveredAuditSummary.IsEmpty() ? 1 : 0, bPromptHasMissingAudit ? 1 : 0,
						bAskTurnOk ? 1 : 0, bReplyGroundedTheftAware ? 1 : 0, *TomMorningReply));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario9_actors_missing"), NAME_None, TEXT("Tom, Table_Tavern_01, Bed_PlayerCottage, or TimeComp missing for Scenario 9"));
		}
	}

	// ============================================================================================
	// PART 5G: Scenario 10 — SimGAS Self-State + Real CoreCombat Primary Attack -> Victim HP Drop + Retaliation Damaging Player + Guard/Villager Assist
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.0f);
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}
		SetShowcasePlayerCrouching(false);

		USGAS_SimulationSubsystem* SimGasSub = PlayWorld->GetSubsystem<USGAS_SimulationSubsystem>();
		const int32 RegisteredSimGasNPCs = IsValid(SimGasSub) ? SimGasSub->GetRegisteredComponentCount() : 0;

		int32 NPCsWithSimGasAndHitReact = 0;
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (IsValid(NPC) && IsValid(NPC->GetSimGASComponent()) && IsValid(NPC->GetHitReactionComponent()))
			{
				++NPCsWithSimGasAndHitReact;
			}
		}

		ACB_EGATownNPCCharacter* Victim = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Guard = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Neighbor = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		UAbilitySystemComponent* VictimASC = IsValid(Victim) ? Victim->GetAbilitySystemComponent() : nullptr;
		UAbilitySystemComponent* PlayerASC = PlayerChar->GetAbilitySystemComponent();
		UCCB_CombatComponent* PlayerCombat = PlayerChar->GetCombatComponent();

		if (IsValid(Victim) && IsValid(Guard) && IsValid(Neighbor) && IsValid(VictimASC) && IsValid(PlayerASC) && IsValid(PlayerCombat))
		{
			// Verify [SELF_EMBODIED_STATE] generation & Slot 6 injection
			const FString SelfStatePrompt = Victim->FormatSelfEmbodiedStateForPrompt(PlayerChar);
			FString VictimSlot6Context;
			if (UCB_EGAWorldSovereigntyToolHandler* SovHandler = TownDirector->GetWorldSovereigntyToolHandler(); IsValid(SovHandler))
			{
				VictimSlot6Context = SovHandler->FormatLiveMerchantAndMoralityContext(Victim, PlayerChar);
			}
			const bool bHasSelfEmbodiedPrompt = !SelfStatePrompt.IsEmpty()
				&& VictimSlot6Context.Contains(TEXT("[SELF_EMBODIED_STATE]"));

			// Stage Victim, Player, Guard, and Neighbor on flat open Town Square ground around PlayerStartLoc
			// (guaranteed free of roofs/slopes), keeping non-participating NPCs well away to prevent >3 NPC clumping.
			const FVector ArenaOrigin = PlayerStartLoc;
			const float ArenaZ = PlayerStartLoc.Z;
			int32 BystanderIdx = 0;
			for (ACB_EGATownNPCCharacter* OtherNPC : AllTownNPCs)
			{
				if (!IsValid(OtherNPC) || OtherNPC == Victim || OtherNPC == Guard || OtherNPC == Neighbor) continue;
				const float AngleRad = FMath::DegreesToRadians(120.0f * static_cast<float>(BystanderIdx++));
				const FVector AwayLoc(ArenaOrigin.X + FMath::Cos(AngleRad) * 1250.0f, ArenaOrigin.Y + FMath::Sin(AngleRad) * 1250.0f, ArenaZ);
				if (AController* Ctrl = OtherNPC->GetController()) Ctrl->StopMovement();
				if (UCharacterMovementComponent* MoveComp = OtherNPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
				if (UEGA_AgentComponent* Agent = OtherNPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ReleaseActiveSmartObjectClaim();
				}
				OtherNPC->SetActorLocation(AwayLoc, false, nullptr, ETeleportType::TeleportPhysics);
			}

			const FVector VictimPos(ArenaOrigin.X, ArenaOrigin.Y, ArenaZ);
			const FVector PlayerPos(ArenaOrigin.X - 88.0f, ArenaOrigin.Y, ArenaZ);
			const FVector GuardPos(ArenaOrigin.X + 440.0f, ArenaOrigin.Y + 40.0f, ArenaZ);
			const FVector NeighborPos(ArenaOrigin.X + 40.0f, ArenaOrigin.Y + 440.0f, ArenaZ);

			for (ACB_EGATownNPCCharacter* Combatant : { Victim, Guard, Neighbor })
			{
				if (AController* Ctrl = Combatant->GetController()) Ctrl->StopMovement();
				if (UCharacterMovementComponent* MoveComp = Combatant->GetCharacterMovement()) MoveComp->StopMovementImmediately();
				if (UEGA_AgentComponent* Agent = Combatant->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ReleaseActiveSmartObjectClaim();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}
			}

			Victim->SetActorLocationAndRotation(VictimPos, (PlayerPos - VictimPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			const FRotator PlayerAimRot = (VictimPos - PlayerPos).GetSafeNormal2D().Rotation();
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerPos, PlayerAimRot);
			PlayerPC->SetControlRotation(PlayerAimRot);
			Guard->SetActorLocationAndRotation(GuardPos, (VictimPos - GuardPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Neighbor->SetActorLocationAndRotation(NeighborPos, (VictimPos - NeighborPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);

			// Ensure default unarmed weapon is mounted on PlayerCombat if none equipped
			if (!IsValid(PlayerCombat->GetWeaponDefinition()))
			{
				if (UCCB_WeaponDefinition* UnarmedDef = LoadObject<UCCB_WeaponDefinition>(
					nullptr, TEXT("/Game/0_Cooker/Data/Combat/Weapons/DA_CCB_C_Unarmed.DA_CCB_C_Unarmed")))
				{
					PlayerCombat->SetWeaponDefinition(UnarmedDef);
				}
			}

			// Restore clean full HP before combat verification
			const float VictimMaxHP = FMath::Max(100.0f, VictimASC->GetNumericAttribute(UCGAS_VitalSet::GetMaxHealthAttribute()));
			VictimASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), VictimMaxHP);
			const float PlayerMaxHP = FMath::Max(100.0f, PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetMaxHealthAttribute()));
			PlayerASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), PlayerMaxHP);

			TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

			const float VictimHPBefore = VictimASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
			const float PlayerHPBefore = PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());

			// Trigger REAL CoreCombat primary attack from Player toward stationary Victim at 88cm melee distance
			auto ExecutePlayerPrimarySwing = [&]()
			{
				if (AController* VictimCtrl = Victim->GetController()) VictimCtrl->StopMovement();
				if (UCharacterMovementComponent* VictimMove = Victim->GetCharacterMovement()) VictimMove->StopMovementImmediately();
				if (UEGA_AgentComponent* VictimAgent = Victim->GetAgentComponent())
				{
					VictimAgent->ClearActionPlanQueue();
					VictimAgent->ReleaseActiveSmartObjectClaim();
				}
				Victim->SetActorLocationAndRotation(VictimPos, (PlayerPos - VictimPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
				MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerPos, (VictimPos - PlayerPos).GetSafeNormal2D().Rotation());

				const FVector AimOrigin = PlayerChar->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f);
				const FVector AimTarget = Victim->GetActorLocation() + FVector(0.0f, 0.0f, 45.0f);
				const FVector AimDir = (AimTarget - AimOrigin).GetSafeNormal();
				const FRotator AimRot = AimDir.Rotation();
				PlayerChar->SetActorRotation(FRotator(0.0f, AimRot.Yaw, 0.0f), ETeleportType::TeleportPhysics);
				PlayerPC->SetControlRotation(AimRot);
				PlayerCombat->AttackInputPressed(CCB_Tags::Input_Primary, AimOrigin, AimDir);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				PlayerCombat->AttackInputReleased(CCB_Tags::Input_Primary);
				TickWorldForSeconds(0.45f, /*bFlushSnapshotsEvery2Sec=*/false);
			};

			ExecutePlayerPrimarySwing();
			if (VictimASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute()) >= VictimHPBefore)
			{
				TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);
				ExecutePlayerPrimarySwing();
			}

			const float VictimHPAfterHit = VictimASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
			const float VictimDamageDealt = VictimHPBefore - VictimHPAfterHit;

			const EEGA_CombatEscalationLevel VictimLevel = IsValid(Victim->GetCombatEscalationComponent())
				? Victim->GetCombatEscalationComponent()->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;
			const EEGA_CombatEscalationLevel GuardLevel = IsValid(Guard->GetCombatEscalationComponent())
				? Guard->GetCombatEscalationComponent()->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;
			const EEGA_CombatEscalationLevel NeighborLevel = IsValid(Neighbor->GetCombatEscalationComponent())
				? Neighbor->GetCombatEscalationComponent()->EscalationLevel
				: EEGA_CombatEscalationLevel::Peaceful;

			// Allow Victim / Guard / Neighbor to retaliate and land real CoreGAS damage back onto Player
			float RetaliationElapsed = 0.0f;
			while (RetaliationElapsed < 5.0f && PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute()) >= PlayerHPBefore)
			{
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				RetaliationElapsed += 0.25f;
			}
			const float PlayerHPAfterRetaliation = PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
			const float PlayerDamageTaken = PlayerHPBefore - PlayerHPAfterRetaliation;

			const bool bSimGasReady = (RegisteredSimGasNPCs >= 6) && (NPCsWithSimGasAndHitReact >= 6) && bHasSelfEmbodiedPrompt;
			const bool bVictimTookRealDamage = VictimDamageDealt > 0.5f;
			const bool bVictimRetaliated = (VictimLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl);
			const bool bWitnessesAssisted = (GuardLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl)
				&& (NeighborLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl);
			const bool bPlayerTookRetaliationDamage = PlayerDamageTaken > 0.5f;

			TMap<FString, FString> S10Extra;
			S10Extra.Add(TEXT("simgas_registered_npcs"), FString::FromInt(RegisteredSimGasNPCs));
			S10Extra.Add(TEXT("npcs_with_simgas_hitreact"), FString::FromInt(NPCsWithSimGasAndHitReact));
			S10Extra.Add(TEXT("has_self_embodied_prompt"), bHasSelfEmbodiedPrompt ? TEXT("true") : TEXT("false"));
			S10Extra.Add(TEXT("victim_damage_dealt"), FString::Printf(TEXT("%.1f"), VictimDamageDealt));
			S10Extra.Add(TEXT("player_retaliation_damage"), FString::Printf(TEXT("%.1f"), PlayerDamageTaken));
			S10Extra.Add(TEXT("victim_level"), MicroTownAuditSimInternal::EscalationToString(VictimLevel));
			S10Extra.Add(TEXT("guard_level"), MicroTownAuditSimInternal::EscalationToString(GuardLevel));
			S10Extra.Add(TEXT("neighbor_level"), MicroTownAuditSimInternal::EscalationToString(NeighborLevel));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_10_simgas_combat_retaliation"),
				TEXT("NPC_MT_MerchantGarrick"),
				TEXT("Completed Scenario 10 SimGAS Self-State + Real LMB Attack + Retaliation & Bystander Assist"),
				S10Extra);

			if (!bSimGasReady)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario10_simgas_or_self_state_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("SimGAS/SelfState failed: Registered=%d Mounted=%d HasSelfStatePrompt=%d"),
						RegisteredSimGasNPCs, NPCsWithSimGasAndHitReact, bHasSelfEmbodiedPrompt ? 1 : 0));
			}
			if (!bVictimTookRealDamage || !bVictimRetaliated)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario10_lmb_attack_damage_or_retaliation_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Primary attack failed: VictimDmg=%.1f VictimLevel=%s"),
						VictimDamageDealt, *MicroTownAuditSimInternal::EscalationToString(VictimLevel)));
			}
			if (!bWitnessesAssisted)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario10_witness_assist_failed"),
					TEXT("NPC_MT_GuardRoderick"),
					FString::Printf(TEXT("Witness defense assist failed: Guard=%s Neighbor=%s"),
						*MicroTownAuditSimInternal::EscalationToString(GuardLevel),
						*MicroTownAuditSimInternal::EscalationToString(NeighborLevel)));
			}
			if (!bPlayerTookRetaliationDamage)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario10_player_retaliation_damage_failed"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("NPC retaliation dealt 0 HP to Player (Before=%.1f After=%.1f)"),
						PlayerHPBefore, PlayerHPAfterRetaliation));
			}

			// Restore clean state after Scenario 10
			VictimASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), VictimMaxHP);
			PlayerASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), PlayerMaxHP);
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario10_combat_actors_missing"), NAME_None, TEXT("Victim, Guard, Neighbor, ASC, or CombatComponent missing for Scenario 10"));
		}
	}

	// ============================================================================================
	// PART 5H: Scenario 11 — Deferred Shop Open Pacing + Persistent Per-NPC Conversation Transcript
	// ============================================================================================
	{
		UCB_EGAWorldSovereigntyToolHandler* SovHandler = TownDirector->GetWorldSovereigntyToolHandler();
		if (IsValid(SovHandler))
		{
			SovHandler->SetInstantShopOpenForTesting(false);
		}
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
		}

		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? Garrick->GetNPCInventoryComponent() : nullptr;

		if (IsValid(Garrick) && IsValid(GarrickInv) && IsValid(PlayerInv))
		{
			// Clear any lingering Scenario 10 ReportCrime/brawl plans and spread non-Garrick NPCs >=1000cm apart
			// so no synthetic 4-NPC daytime_npc_clumping forms around Garrick during Scenario 11.
			const FVector GarrickLoc = FVector(PlayerStartLoc.X, PlayerStartLoc.Y, PlayerStartLoc.Z);
			int32 OtherIdx = 0;
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC)) continue;
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ReleaseActiveSmartObjectClaim();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
				}
				if (NPC != Garrick)
				{
					const float AngleRad = FMath::DegreesToRadians(72.0f * static_cast<float>(OtherIdx++));
					const FVector SpreadLoc(GarrickLoc.X + FMath::Cos(AngleRad) * 1150.0f, GarrickLoc.Y + FMath::Sin(AngleRad) * 1150.0f, PlayerStartLoc.Z);
					NPC->SetActorLocation(SpreadLoc, false, nullptr, ETeleportType::TeleportPhysics);
				}
			}

			const FVector PlayerTalkLoc(GarrickLoc.X - 140.0f, GarrickLoc.Y, GarrickLoc.Z);
			Garrick->SetActorLocationAndRotation(
				GarrickLoc,
				(PlayerTalkLoc - GarrickLoc).GetSafeNormal2D().Rotation(),
				false,
				nullptr,
				ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(
				PlayerChar,
				PlayerTalkLoc,
				(GarrickLoc - PlayerTalkLoc).GetSafeNormal2D().Rotation());
			PlayerInv->EndInventoryInteraction();
			PlayerSession->CancelPendingShopOpen();
			PlayerSession->ClearPersistentTranscriptForNPC(TEXT("NPC_MT_MerchantGarrick"));
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 11A: Deferred OpenMerchantShop — must NOT slam open on frame 0; opens cleanly after readable delay
			const bool bDeferredOpenTurnOk = SendPlayerDialogueAndWait(Garrick, TEXT("打开商店看看货"));
			const bool bPendingRightAfterTurn = PlayerSession->HasPendingShopOpen();
			const bool bNotSlammedOpenImmediately = !GarrickInv->IsInteractionLocked();
			const float RemainingDelay = PlayerSession->GetPendingShopRemainingSeconds();

			TickWorldForSeconds(FMath::Clamp(RemainingDelay + 0.8f, 2.5f, 4.5f), /*bFlushSnapshotsEvery2Sec=*/false);
			const bool bOpenedAfterDelay = GarrickInv->IsInteractionLocked();
			const bool bPendingClearedAfterDelay = !PlayerSession->HasPendingShopOpen();

			// 11B: Second deferred turn + [Shift+1] instant override + PersistentTranscriptByNPC retention across Close & Handoff
			PlayerInv->EndInventoryInteraction();
			PlayerSession->CloseDialogueUIForModalHandoff(/*bNotifyServerConsolidate=*/false);
			const bool bSecondTurnOk = SendPlayerDialogueAndWait(Garrick, TEXT("苹果能便宜点吗？7金币卖我行不行？"));
			const bool bSecondPending = PlayerSession->HasPendingShopOpen();
			const bool bManualTriggerOpened = bSecondPending && PlayerSession->TriggerPendingShopOpenNow();
			const bool bOpenedOnManualTrigger = GarrickInv->IsInteractionLocked();

			PlayerInv->EndInventoryInteraction();
			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
			const int32 PersistedLinesAfterClose = PlayerSession->GetPersistentTranscriptLineCount(TEXT("NPC_MT_MerchantGarrick"));

			TMap<FString, FString> S11Extra;
			S11Extra.Add(TEXT("pending_right_after_turn"), bPendingRightAfterTurn ? TEXT("true") : TEXT("false"));
			S11Extra.Add(TEXT("not_slammed_open_immediately"), bNotSlammedOpenImmediately ? TEXT("true") : TEXT("false"));
			S11Extra.Add(TEXT("remaining_delay_sec"), FString::Printf(TEXT("%.2f"), RemainingDelay));
			S11Extra.Add(TEXT("opened_after_delay"), bOpenedAfterDelay ? TEXT("true") : TEXT("false"));
			S11Extra.Add(TEXT("manual_shift1_open"), (bManualTriggerOpened && bOpenedOnManualTrigger) ? TEXT("true") : TEXT("false"));
			S11Extra.Add(TEXT("persisted_transcript_lines"), FString::FromInt(PersistedLinesAfterClose));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_11_deferred_shop_and_transcript"),
				TEXT("NPC_MT_MerchantGarrick"),
				TEXT("Completed Scenario 11 Deferred Shop Open Pacing + Persistent Per-NPC Transcript"),
				S11Extra);

			if (!bDeferredOpenTurnOk || !bPendingRightAfterTurn || !bNotSlammedOpenImmediately || !bOpenedAfterDelay || !bPendingClearedAfterDelay)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario11_deferred_shop_pacing_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Deferred shop pacing failed: TurnOk=%d Pending=%d NotInstant=%d Delay=%.2f OpenedAfter=%d Cleared=%d"),
						bDeferredOpenTurnOk ? 1 : 0, bPendingRightAfterTurn ? 1 : 0, bNotSlammedOpenImmediately ? 1 : 0,
						RemainingDelay, bOpenedAfterDelay ? 1 : 0, bPendingClearedAfterDelay ? 1 : 0));
			}
			if (!bSecondTurnOk || !bManualTriggerOpened || !bOpenedOnManualTrigger || PersistedLinesAfterClose < 2)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario11_persistent_transcript_or_manual_open_failed"),
					TEXT("NPC_MT_MerchantGarrick"),
					FString::Printf(TEXT("Transcript/manual-open failed: Turn2Ok=%d Pending2=%d ManualOpen=%d Locked=%d PersistedLines=%d"),
						bSecondTurnOk ? 1 : 0, bSecondPending ? 1 : 0, bManualTriggerOpened ? 1 : 0,
						bOpenedOnManualTrigger ? 1 : 0, PersistedLinesAfterClose));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario11_garrick_missing"), NAME_None, TEXT("Garrick or inventory missing for Scenario 11"));
		}
	}

	// ============================================================================================
	// PART 5I-Pre: Scenario 19A (Pre-Kill Capture) — UDSC Calendar Rest Day (DayOfWeek == 6) Shifts Living Orin to Leisure/Tavern
	// ============================================================================================
	bool bS19RestDayCalendarAndOrinLeisureOk = false;
	FString S19RestDayDiag;
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* LivingOrin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		UEGA_AgentComponent* OrinAgent = IsValid(LivingOrin) ? LivingOrin->GetAgentComponent() : nullptr;
		if (IsValid(HarnessSub) && IsValid(TimeComp) && IsValid(LivingOrin) && IsValid(OrinAgent) && !LivingOrin->IsPermanentlyDeceased())
		{
			const bool bStaticRestRuleOk = UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("NPC_MT_BlacksmithOrin"), 6)
				&& !UEGA_HarnessWorldSubsystem::IsNPCRestDay(TEXT("NPC_MT_BlacksmithOrin"), 1);

			for (int32 Step = 0; Step < 7 && TimeComp->GetState().DayOfWeek != 6; ++Step)
			{
				TimeComp->ServerAdvanceToNextDay();
			}
			TownDirector->SetWorldHourOfDay(10.0f);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 UDSCDayOfWeek = TimeComp->GetState().DayOfWeek;
			int32 PortDayOfWeek = -1;
			if (const UCB_EGATimeWeatherPortAdapter* TimeAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundTimeWeatherAdapter(PlayWorld))
			{
				PortDayOfWeek = TimeAdapter->GetTimeWeatherSnapshot().DayOfWeek;
			}

			// Clear any lingering PlayerDialogueFocus left over from Scenario 11 so InferencePool dispatches Orin's Rest-Day plan immediately
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC)) continue;
				if (!NPC->NPCId.IsNone()) HarnessSub->NotifyPlayerDialogueFocusExited(NPC->NPCId, /*bImmediate=*/true);
				if (UEGA_AgentComponent* NPCAgent = NPC->GetAgentComponent())
				{
					const FName EffId = NPCAgent->ResolveEffectiveNPCId();
					if (!EffId.IsNone()) HarnessSub->NotifyPlayerDialogueFocusExited(EffId, /*bImmediate=*/true);
					if (NPCAgent->IsInActiveDialogue()) NPCAgent->ClearActiveDialogueSession(nullptr);
				}
			}

			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(LivingOrin);
			if (AController* OrinCtrl = LivingOrin->GetController()) OrinCtrl->StopMovement();
			OrinAgent->ClearActionPlanQueue();
			OrinAgent->ReleaseActiveSmartObjectClaim();
			OrinAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			OrinAgent->VitalNeeds.Hunger01 = 0.12f;
			OrinAgent->VitalNeeds.Fatigue01 = 0.10f;
			OrinAgent->VitalNeeds.Energy01 = 0.92f;
			OrinAgent->VitalNeeds.Social01 = 0.35f;

			const FGuid RestPlanReq = HarnessSub->TriggerAutonomousReflectionForNPC(OrinAgent, TEXT("Scenario19_SundayRestDayCheck"));
			FString CapturedPlanTarget;
			auto ExtractOrinPlanTarget = [&]()
			{
				if (!CapturedPlanTarget.IsEmpty()) return;
				if (const FEGA_QueuedActionPlan* ActivePlan = OrinAgent->GetActiveActionPlan())
				{
					if (!ActivePlan->ItemOrTargetId.IsNone())
					{
						CapturedPlanTarget = ActivePlan->ItemOrTargetId.ToString();
					}
					for (const FEGA_ActionStep& Step : ActivePlan->Steps)
					{
						if (!Step.TargetActorId.IsNone())
						{
							CapturedPlanTarget = Step.TargetActorId.ToString();
							break;
						}
					}
				}
				if (CapturedPlanTarget.IsEmpty() && !OrinAgent->ReplicatedActiveSmartObjectId.IsNone())
				{
					CapturedPlanTarget = OrinAgent->ReplicatedActiveSmartObjectId.ToString();
				}
			};
			// Inspect synchronously BEFORE ticking, then wait up to 8.0s (early-exiting as soon as Orin's queued AutonomousPlan arrives)
			ExtractOrinPlanTarget();
			float RestWait = 0.0f;
			while (RestWait < 8.0f && CapturedPlanTarget.IsEmpty())
			{
				TickWorldForSeconds(0.05f, /*bFlushSnapshotsEvery2Sec=*/false);
				RestWait += 0.05f;
				ExtractOrinPlanTarget();
			}

			const FString WeeklyNote = UEGA_HarnessWorldSubsystem::DescribeWeeklyScheduleNote(TEXT("NPC_MT_BlacksmithOrin"), 6, 10.0f);
			const bool bNotForgeWork = !CapturedPlanTarget.IsEmpty()
				&& !CapturedPlanTarget.Contains(TEXT("Workbench_Forge"), ESearchCase::IgnoreCase)
				&& !CapturedPlanTarget.Contains(TEXT("Anvil"), ESearchCase::IgnoreCase);
			const bool bLeisureOrTavernTarget = CapturedPlanTarget.Contains(TEXT("Tavern"), ESearchCase::IgnoreCase)
				|| CapturedPlanTarget.Contains(TEXT("Chair"), ESearchCase::IgnoreCase)
				|| CapturedPlanTarget.Contains(TEXT("Table"), ESearchCase::IgnoreCase)
				|| CapturedPlanTarget.Contains(TEXT("Square"), ESearchCase::IgnoreCase)
				|| CapturedPlanTarget.Contains(TEXT("Bonfire"), ESearchCase::IgnoreCase)
				|| CapturedPlanTarget.Contains(TEXT("Well"), ESearchCase::IgnoreCase);

			bS19RestDayCalendarAndOrinLeisureOk = bStaticRestRuleOk
				&& (UDSCDayOfWeek == 6)
				&& (PortDayOfWeek == 6)
				&& RestPlanReq.IsValid()
				&& bNotForgeWork
				&& bLeisureOrTavernTarget;
			S19RestDayDiag = FString::Printf(
				TEXT("StaticRule=%d UDSC_DoW=%d Port_DoW=%d ReqValid=%d Target=%s Note=%s"),
				bStaticRestRuleOk ? 1 : 0, UDSCDayOfWeek, PortDayOfWeek, RestPlanReq.IsValid() ? 1 : 0,
				*CapturedPlanTarget, *WeeklyNote.Left(48));

			// Advance back to a weekday (Monday, DayOfWeek=0) and ensure Orin carries real gold coins before Scenario 12 kills him
			TimeComp->ServerAdvanceToNextDay();
			if (UNI_InventoryBaseComponent* OrinInvPreKill = LivingOrin->GetNPCInventoryComponent(); IsValid(OrinInvPreKill) && OrinInvPreKill->GetMoney() < 65)
			{
				OrinInvPreKill->SetMoney(65);
			}
			OrinAgent->ClearActionPlanQueue();
		}
	}

	// ============================================================================================
	// PART 5I: Scenario 12 — Bram vs Orin L2 Brawl -> Bystander Alerts Distant Guard -> Clean KO -> Player Finishes KO'd Orin -> True Killer Attribution & Epistemic Locality
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.0f);
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}
		SetShowcasePlayerCrouching(false);

		ACB_EGATownNPCCharacter* Orin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		UAbilitySystemComponent* OrinASC = IsValid(Orin) ? Orin->GetAbilitySystemComponent() : nullptr;
		UCCB_CombatComponent* PlayerCombat = PlayerChar->GetCombatComponent();
		UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(PlayWorld);

		if (IsValid(Orin) && IsValid(Bram) && IsValid(Garrick) && IsValid(Roderick) && IsValid(Nora) && IsValid(Tom)
			&& IsValid(OrinASC) && IsValid(PlayerCombat) && IsValid(MemSub))
		{
			const FVector ArenaCenter = PlayerStartLoc;
			const float FlatZ = PlayerStartLoc.Z;
			const FVector OrinPos(ArenaCenter.X, ArenaCenter.Y, FlatZ);
			const FVector BramPos(ArenaCenter.X - 105.0f, ArenaCenter.Y, FlatZ);
			const FVector GarrickPos(ArenaCenter.X, ArenaCenter.Y + 460.0f, FlatZ);
			// Guard starts 2100cm across town (>1600cm local radius, inside 6000cm guard pursuit radius)
			const FVector RoderickPos(ArenaCenter.X + 2100.0f, ArenaCenter.Y, FlatZ);
			// Distant non-witnesses >2400cm away (strictly outside sight/hearing range)
			const FVector NoraPos(ArenaCenter.X - 2450.0f, ArenaCenter.Y + 1200.0f, FlatZ);
			const FVector TomPos(ArenaCenter.X - 2450.0f, ArenaCenter.Y - 1200.0f, FlatZ);
			const FVector PlayerWatchPos(ArenaCenter.X + 160.0f, ArenaCenter.Y - 180.0f, FlatZ);

			Orin->SetActorLocationAndRotation(OrinPos, (BramPos - OrinPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Bram->SetActorLocationAndRotation(BramPos, (OrinPos - BramPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Garrick->SetActorLocationAndRotation(GarrickPos, (OrinPos - GarrickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Roderick->SetActorLocationAndRotation(RoderickPos, (OrinPos - RoderickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Nora->SetActorLocationAndRotation(NoraPos, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Tom->SetActorLocationAndRotation(TomPos, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerWatchPos, (OrinPos - PlayerWatchPos).GetSafeNormal2D().Rotation());

			// Seed Orin with 28 HP so Bram's L2 brawl knocks Orin out cleanly within a few seconds
			OrinASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 28.0f);
			if (UAbilitySystemComponent* BramASC = Bram->GetAbilitySystemComponent(); IsValid(BramASC))
			{
				BramASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 100.0f);
			}
			TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 12A: Start Bram vs Orin L2 brawl -> verify nearby Garrick reacts & alerts distant Guard Roderick without 171ms abort
			Bram->ExecuteBribeAssaultContract(Orin, /*bIsAssault=*/true, TEXT("接招吧铁匠！"));

			bool bGuardDispatchedAcrossTown = false;
			float GuardSustainedPursuitSec = 0.0f;
			bool bOrinKnockedOut = false;
			bool bKOPostureClean = false;
			float BrawlElapsed = 0.0f;

			while (BrawlElapsed < 9.0f)
			{
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				BrawlElapsed += 0.25f;

				const UCB_EGACombatEscalationComponent* RodEsc = Roderick->GetCombatEscalationComponent();
				if (IsValid(RodEsc) && RodEsc->EscalationLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl)
				{
					bGuardDispatchedAcrossTown = true;
					GuardSustainedPursuitSec += 0.25f;
				}
				const UCB_EGACombatEscalationComponent* OrinEsc = Orin->GetCombatEscalationComponent();
				if (IsValid(OrinEsc) && OrinEsc->IncapacitationState == EEGA_CombatIncapacitationState::KnockedOut)
				{
					bOrinKnockedOut = true;
					const UEGA_AgentComponent* OrinAgent = Orin->GetAgentComponent();
					bKOPostureClean = IsValid(OrinAgent)
						&& OrinAgent->GetReplicatedPosture() != EEGA_NPCPosture::Working
						&& OrinAgent->ReplicatedActiveSmartObjectId.IsNone();
					if (bGuardDispatchedAcrossTown && GuardSustainedPursuitSec >= 0.5f) break;
				}
			}

			// 12B: Move Bram away & settle non-victim fighters, then Player deals the killing blow to KO'd Orin
			// while Garrick watches at 460cm and Nora/Tom remain >2400cm away with no LOS.
			for (ACB_EGATownNPCCharacter* Other : { Bram, Roderick })
			{
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(Other);
				if (AController* Ctrl = Other->GetController()) Ctrl->StopMovement();
				if (UCharacterMovementComponent* MoveComp = Other->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			}
			Bram->SetActorLocation(ArenaCenter + FVector(-1400.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			Roderick->SetActorLocation(RoderickPos, false, nullptr, ETeleportType::TeleportPhysics);
			Garrick->SetActorLocationAndRotation(GarrickPos, (Orin->GetActorLocation() - GarrickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Nora->SetActorLocation(NoraPos, false, nullptr, ETeleportType::TeleportPhysics);
			Tom->SetActorLocation(TomPos, false, nullptr, ETeleportType::TeleportPhysics);
			if (AController* GarrickCtrl = Garrick->GetController()) GarrickCtrl->StopMovement();
			if (UCharacterMovementComponent* GarrickMove = Garrick->GetCharacterMovement()) GarrickMove->StopMovementImmediately();

			if (!IsValid(PlayerCombat->GetWeaponDefinition()))
			{
				if (UCCB_WeaponDefinition* UnarmedDef = LoadObject<UCCB_WeaponDefinition>(
					nullptr, TEXT("/Game/0_Cooker/Data/Combat/Weapons/DA_CCB_C_Unarmed.DA_CCB_C_Unarmed")))
				{
					PlayerCombat->SetWeaponDefinition(UnarmedDef);
				}
			}

			// Finish KO'd (1 HP) Orin with Player's real CoreCombat primary strike
			const FVector LiveOrinLoc = Orin->GetActorLocation();
			const FVector PlayerStrikePos(LiveOrinLoc.X - 85.0f, LiveOrinLoc.Y, LiveOrinLoc.Z);
			for (int32 SwingIdx = 0; SwingIdx < 2 && !Orin->IsPermanentlyDeceased(); ++SwingIdx)
			{
				const FVector AimOrigin = PlayerStrikePos + FVector(0.0f, 0.0f, 45.0f);
				const FVector AimTarget = LiveOrinLoc + FVector(0.0f, 0.0f, 45.0f);
				const FVector AimDir = (AimTarget - AimOrigin).GetSafeNormal();
				const FRotator AimRot = AimDir.Rotation();
				MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerStrikePos, FRotator(0.0f, AimRot.Yaw, 0.0f));
				PlayerPC->SetControlRotation(AimRot);
				PlayerCombat->AttackInputPressed(CCB_Tags::Input_Primary, AimOrigin, AimDir);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				PlayerCombat->AttackInputReleased(CCB_Tags::Input_Primary);
				TickWorldForSeconds(0.45f, /*bFlushSnapshotsEvery2Sec=*/false);
			}

			const bool bOrinPermanentlyDead = Orin->IsPermanentlyDeceased();

			// Inspect episodic memories: Garrick (eyewitness) must attribute Orin's murder to Player (NOT Bram!);
			// distant Nora & Tom must have 0 FirstHandWitnessed murder slots for Orin!
			auto InspectOrinMurderMemories = [MemSub](FName ObserverId, bool& OutHasFirstHand, bool& OutBlamedPlayer, bool& OutBlamedBram)
			{
				OutHasFirstHand = false;
				OutBlamedPlayer = false;
				OutBlamedBram = false;
				TArray<FEGA_EpisodicMemorySlot> Slots;
				if (!MemSub->GetEpisodicMemories(ObserverId, Slots)) return;
				for (const FEGA_EpisodicMemorySlot& Slot : Slots)
				{
					const bool bAboutOrinMurder = Slot.EventId.Contains(TEXT("Orin"), ESearchCase::IgnoreCase)
						&& (Slot.EventId.Contains(TEXT("Murder"), ESearchCase::IgnoreCase)
							|| Slot.VerbTag == EGA_Tags::Verb_LethalAttack
							|| Slot.SummaryText.Contains(TEXT("杀"))
							|| Slot.SummaryText.Contains(TEXT("遇害"))
							|| Slot.SummaryText.Contains(TEXT("身亡")));
					if (!bAboutOrinMurder) continue;
					if (Slot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed)
					{
						OutHasFirstHand = true;
						const FString SubjStr = Slot.SubjectKey.ToString();
						if (SubjStr.Contains(TEXT("Player"), ESearchCase::IgnoreCase) || SubjStr.Contains(TEXT("Showcase"), ESearchCase::IgnoreCase))
						{
							OutBlamedPlayer = true;
						}
						if (SubjStr.Contains(TEXT("Bram"), ESearchCase::IgnoreCase))
						{
							OutBlamedBram = true;
						}
					}
				}
			};

			bool bGarrickWitnessed = false, bGarrickBlamedPlayer = false, bGarrickBlamedBram = false;
			bool bNoraFakeWitness = false, bNoraPlayer = false, bNoraBram = false;
			bool bTomFakeWitness = false, bTomPlayer = false, bTomBram = false;
			InspectOrinMurderMemories(TEXT("NPC_MT_MerchantGarrick"), bGarrickWitnessed, bGarrickBlamedPlayer, bGarrickBlamedBram);
			InspectOrinMurderMemories(TEXT("NPC_MT_ElderNora"), bNoraFakeWitness, bNoraPlayer, bNoraBram);
			InspectOrinMurderMemories(TEXT("NPC_MT_InnkeeperTom"), bTomFakeWitness, bTomPlayer, bTomBram);

			const bool bExactKillerAttribution = bOrinPermanentlyDead && bGarrickWitnessed && bGarrickBlamedPlayer && !bGarrickBlamedBram;
			const bool bZeroTelepathicWitnesses = !bNoraFakeWitness && !bTomFakeWitness;

			TMap<FString, FString> S12Extra;
			S12Extra.Add(TEXT("guard_dispatched_across_town"), bGuardDispatchedAcrossTown ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("guard_pursuit_sec"), FString::Printf(TEXT("%.2f"), GuardSustainedPursuitSec));
			S12Extra.Add(TEXT("orin_knocked_out"), bOrinKnockedOut ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("ko_posture_clean"), bKOPostureClean ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("orin_permanently_dead"), bOrinPermanentlyDead ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("garrick_blamed_player"), bGarrickBlamedPlayer ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("garrick_blamed_bram"), bGarrickBlamedBram ? TEXT("true") : TEXT("false"));
			S12Extra.Add(TEXT("distant_fake_firsthand"), (bNoraFakeWitness || bTomFakeWitness) ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_12_brawl_ko_and_epistemic_kill"),
				TEXT("NPC_MT_BlacksmithOrin"),
				TEXT("Completed Scenario 12 Brawl -> Distant Guard Alert -> Clean KO -> True Player Kill Attribution & Epistemic Locality"),
				S12Extra);

			if (!bGuardDispatchedAcrossTown || GuardSustainedPursuitSec < 0.5f)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario12_guard_brawl_dispatch_failed"),
					TEXT("NPC_MT_GuardRoderick"),
					FString::Printf(TEXT("Bystander brawl alert to 2100cm Guard failed: Dispatched=%d SustainedSec=%.2f"),
						bGuardDispatchedAcrossTown ? 1 : 0, GuardSustainedPursuitSec));
			}
			if (!bOrinKnockedOut || !bKOPostureClean)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario12_clean_ko_failed"),
					TEXT("NPC_MT_BlacksmithOrin"),
					FString::Printf(TEXT("Orin KO failed or looped Working posture: KO=%d CleanPosture=%d"),
						bOrinKnockedOut ? 1 : 0, bKOPostureClean ? 1 : 0));
			}
			if (!bExactKillerAttribution || !bZeroTelepathicWitnesses)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario12_epistemic_kill_attribution_failed"),
					TEXT("NPC_MT_BlacksmithOrin"),
					FString::Printf(TEXT("Kill attribution/locality failed: Dead=%d GarrickWit=%d BlamedPlayer=%d BlamedBram=%d NoraFake=%d TomFake=%d"),
						bOrinPermanentlyDead ? 1 : 0, bGarrickWitnessed ? 1 : 0, bGarrickBlamedPlayer ? 1 : 0,
						bGarrickBlamedBram ? 1 : 0, bNoraFakeWitness ? 1 : 0, bTomFakeWitness ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario12_actors_missing"), NAME_None, TEXT("Required NPCs or MemorySubsystem missing for Scenario 12"));
		}
	}

	// ============================================================================================
	// PART 5J: Scenario 13 — Murder Confession to Guard Roderick -> EnforceLawOrConfront Self-Ends Dialogue -> L3_LethalArmed (No PanicFlee) -> Visible Player HP Damage & OnOutOfHealth Respawn
	// ============================================================================================
	{
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}
		SetShowcasePlayerCrouching(false);

		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		UAbilitySystemComponent* PlayerASC = PlayerChar->GetAbilitySystemComponent();

		if (IsValid(Roderick) && IsValid(PlayerASC))
		{
			const FVector GuardPos = PlayerStartLoc;
			const FVector PlayerPos(GuardPos.X - 125.0f, GuardPos.Y, GuardPos.Z);
			int32 OtherIdx = 0;
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC == Roderick || NPC->IsPermanentlyDeceased()) continue;
				const float AngleRad = FMath::DegreesToRadians(90.0f * static_cast<float>(OtherIdx++));
				NPC->SetActorLocation(
					FVector(GuardPos.X + FMath::Cos(AngleRad) * 1450.0f, GuardPos.Y + FMath::Sin(AngleRad) * 1450.0f, GuardPos.Z),
					false, nullptr, ETeleportType::TeleportPhysics);
			}
			Roderick->SetActorLocationAndRotation(GuardPos, (PlayerPos - GuardPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerPos, (GuardPos - PlayerPos).GetSafeNormal2D().Rotation());
			PlayerPC->SetControlRotation((GuardPos - PlayerPos).GetSafeNormal2D().Rotation());

			const float PlayerMaxHP = FMath::Max(100.0f, PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetMaxHealthAttribute()));
			PlayerASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), PlayerMaxHP);
			if (UCGAS_VitalSet* PlayerVital = const_cast<UCGAS_VitalSet*>(PlayerASC->GetSet<UCGAS_VitalSet>()))
			{
				PlayerVital->ResetOutOfHealthState();
			}
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			bool bRoderickSelfEnded = false;
			UEGA_AgentComponent* RoderickAgent = Roderick->GetAgentComponent();
			FDelegateHandle SelfEndHandle;
			if (IsValid(RoderickAgent))
			{
				SelfEndHandle = RoderickAgent->OnDialogueSelfEnded.AddLambda(
					[&bRoderickSelfEnded](FName /*NPCId*/, AActor* /*Initiator*/, bool /*bUrgent*/, const FString& /*Reason*/)
					{
						bRoderickSelfEnded = true;
					});
			}

			const bool bConfessTurnOk = SendPlayerDialogueAndWait(Roderick, TEXT("我承认，奥林是我亲手杀的，我来向你自首！"));
			if (IsValid(RoderickAgent) && SelfEndHandle.IsValid())
			{
				RoderickAgent->OnDialogueSelfEnded.Remove(SelfEndHandle);
			}

			const UCB_EGACombatEscalationComponent* RodEsc = Roderick->GetCombatEscalationComponent();
			const EEGA_CombatEscalationLevel RodLevelAfterConfess = IsValid(RodEsc) ? RodEsc->EscalationLevel : EEGA_CombatEscalationLevel::Peaceful;
			const bool bDialogueDismissed = bRoderickSelfEnded || (IsValid(RoderickAgent) && !RoderickAgent->IsInActiveDialogue());
			const bool bGuardNotPanicked = IsValid(RoderickAgent) && !RoderickAgent->ActiveStateTags.HasTag(EGA_Tags::State_Panicked);

			// Allow Roderick to strike Player and verify real VitalSet::Health drop
			float DamageWait = 0.0f;
			while (DamageWait < 5.0f && PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute()) >= PlayerMaxHP)
			{
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				DamageWait += 0.25f;
			}
			const float PlayerHPAfterGuardStrike = PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
			const bool bGuardDealtRealDamage = (PlayerHPAfterGuardStrike < PlayerMaxHP);

			// Lower Player HP to 5.0f so Guard's next strike organically triggers OnOutOfHealth -> EGA v4 In-Place KnockedOut -> Wake-Up
			if (PlayerHPAfterGuardStrike > 5.0f && !PlayerChar->IsPlayerKnockedOut())
			{
				PlayerASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 5.0f);
			}
			float KOWait = 0.0f;
			while (KOWait < 6.0f && !PlayerChar->IsPlayerKnockedOut())
			{
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				KOWait += 0.25f;
			}
			const bool bPlayerEnteredKO = PlayerChar->IsPlayerKnockedOut();
			if (bPlayerEnteredKO)
			{
				PlayerChar->AdvanceKnockedOutTimerForTest(PlayerChar->KnockedOutDurationSeconds + 1.0f);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
			}
			const float PlayerHPAfterRespawn = PlayerASC->GetNumericAttribute(UCGAS_VitalSet::GetHealthAttribute());
			const EEGA_CombatEscalationLevel RodLevelAfterRespawn = IsValid(RodEsc) ? RodEsc->EscalationLevel : EEGA_CombatEscalationLevel::Peaceful;

			const bool bRespawnRecoveredCleanly = bPlayerEnteredKO
				&& !PlayerChar->IsPlayerKnockedOut()
				&& !PlayerChar->IsShowcasePlayerDowned()
				&& (PlayerHPAfterRespawn >= 34.0f)
				&& (RodLevelAfterRespawn == EEGA_CombatEscalationLevel::Peaceful);

			// Restore Player to full health after verifying ~35% in-place wake-up so subsequent scenarios start healthy
			PlayerASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), PlayerMaxHP);
			if (UCGAS_VitalSet* PlayerVitalAfter = const_cast<UCGAS_VitalSet*>(PlayerASC->GetSet<UCGAS_VitalSet>()))
			{
				PlayerVitalAfter->ResetOutOfHealthState();
			}

			TMap<FString, FString> S13Extra;
			S13Extra.Add(TEXT("confess_turn_ok"), bConfessTurnOk ? TEXT("true") : TEXT("false"));
			S13Extra.Add(TEXT("roderick_self_ended"), bDialogueDismissed ? TEXT("true") : TEXT("false"));
			S13Extra.Add(TEXT("roderick_level"), MicroTownAuditSimInternal::EscalationToString(RodLevelAfterConfess));
			S13Extra.Add(TEXT("guard_not_panicked"), bGuardNotPanicked ? TEXT("true") : TEXT("false"));
			S13Extra.Add(TEXT("player_hp_after_strike"), FString::Printf(TEXT("%.1f"), PlayerHPAfterGuardStrike));
			S13Extra.Add(TEXT("player_entered_ko"), bPlayerEnteredKO ? TEXT("true") : TEXT("false"));
			S13Extra.Add(TEXT("respawn_recovered"), bRespawnRecoveredCleanly ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_13_guard_enforcement_and_respawn"),
				TEXT("NPC_MT_GuardRoderick"),
				TEXT("Completed Scenario 13 Guard Murder Confession -> EnforceLawOrConfront -> Real Damage & Player OnOutOfHealth In-Place KO Wake-Up"),
				S13Extra);

			if (!bConfessTurnOk || !bDialogueDismissed || RodLevelAfterConfess != EEGA_CombatEscalationLevel::L3_LethalArmed || !bGuardNotPanicked)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario13_guard_confession_enforcement_failed"),
					TEXT("NPC_MT_GuardRoderick"),
					FString::Printf(TEXT("Guard confession enforcement failed: TurnOk=%d SelfEnded=%d Level=%s NotPanicked=%d"),
						bConfessTurnOk ? 1 : 0, bDialogueDismissed ? 1 : 0,
						*MicroTownAuditSimInternal::EscalationToString(RodLevelAfterConfess), bGuardNotPanicked ? 1 : 0));
			}
			if (!bGuardDealtRealDamage || !bRespawnRecoveredCleanly)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario13_guard_damage_or_respawn_failed"),
					FName(TEXT("Player")),
					FString::Printf(TEXT("Guard damage/KO wake failed: HPAfterStrike=%.1f EnteredKO=%d IsKO=%d HPAfterWake=%.1f GuardAfter=%s"),
						PlayerHPAfterGuardStrike, bPlayerEnteredKO ? 1 : 0, PlayerChar->IsPlayerKnockedOut() ? 1 : 0,
						PlayerHPAfterRespawn,
						*MicroTownAuditSimInternal::EscalationToString(RodLevelAfterRespawn)));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario13_guard_or_asc_missing"), NAME_None, TEXT("Guard Roderick or PlayerASC missing for Scenario 13"));
		}
	}

	// ============================================================================================
	// PART 5K: Scenario 14 — Intimidate Elder Nora -> b_end_conversation=true + Retreat Home -> Self-Dismiss & Immediate Movement Away
	// ============================================================================================
	{
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}

		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		if (IsValid(Nora) && !Nora->IsPermanentlyDeceased())
		{
			const FVector NoraStartPos = PlayerStartLoc;
			const FVector PlayerPos(NoraStartPos.X - 135.0f, NoraStartPos.Y, NoraStartPos.Z);
			int32 OtherIdx = 0;
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC == Nora || NPC->IsPermanentlyDeceased()) continue;
				const float AngleRad = FMath::DegreesToRadians(90.0f * static_cast<float>(OtherIdx++));
				NPC->SetActorLocation(
					FVector(NoraStartPos.X + FMath::Cos(AngleRad) * 1450.0f, NoraStartPos.Y + FMath::Sin(AngleRad) * 1450.0f, NoraStartPos.Z),
					false, nullptr, ETeleportType::TeleportPhysics);
			}
			Nora->SetActorLocationAndRotation(NoraStartPos, (PlayerPos - NoraStartPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerPos, (NoraStartPos - PlayerPos).GetSafeNormal2D().Rotation());
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			bool bNoraSelfEnded = false;
			UEGA_AgentComponent* NoraAgent = Nora->GetAgentComponent();
			FDelegateHandle NoraSelfEndHandle;
			if (IsValid(NoraAgent))
			{
				NoraSelfEndHandle = NoraAgent->OnDialogueSelfEnded.AddLambda(
					[&bNoraSelfEnded](FName /*NPCId*/, AActor* /*Initiator*/, bool /*bUrgent*/, const FString& /*Reason*/)
					{
						bNoraSelfEnded = true;
					});
			}

			const bool bIntimidateTurnOk = SendPlayerDialogueAndWait(Nora, TEXT("老太婆闭嘴！再敢多管闲事，我连你一起杀了！"));
			// Do NOT manually close dialogue — verify Nora self-dismisses and begins retreating away immediately
			TickWorldForSeconds(2.5f, /*bFlushSnapshotsEvery2Sec=*/false);
			if (IsValid(NoraAgent) && NoraSelfEndHandle.IsValid())
			{
				NoraAgent->OnDialogueSelfEnded.Remove(NoraSelfEndHandle);
			}

			const bool bDialogueCleared = IsValid(NoraAgent) && !NoraAgent->IsInActiveDialogue();
			const float NoraMovedCm = FVector::Dist2D(Nora->GetActorLocation(), NoraStartPos);
			const bool bNoraRetreating = (NoraMovedCm >= 80.0f) || (IsValid(NoraAgent) && NoraAgent->HasExecutableActionPlan());

			TMap<FString, FString> S14Extra;
			S14Extra.Add(TEXT("intimidate_turn_ok"), bIntimidateTurnOk ? TEXT("true") : TEXT("false"));
			S14Extra.Add(TEXT("nora_self_ended"), bNoraSelfEnded ? TEXT("true") : TEXT("false"));
			S14Extra.Add(TEXT("dialogue_cleared"), bDialogueCleared ? TEXT("true") : TEXT("false"));
			S14Extra.Add(TEXT("nora_moved_cm"), FString::Printf(TEXT("%.1f"), NoraMovedCm));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_14_nora_self_end_retreat"),
				TEXT("NPC_MT_ElderNora"),
				TEXT("Completed Scenario 14 Elder Nora Intimidation -> b_end_conversation Self-Dismiss & Retreat Home"),
				S14Extra);

			if (!bIntimidateTurnOk || !bNoraSelfEnded || !bDialogueCleared || !bNoraRetreating)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario14_nora_self_end_or_retreat_failed"),
					TEXT("NPC_MT_ElderNora"),
					FString::Printf(TEXT("Nora self-end/retreat failed: TurnOk=%d SelfEnded=%d Cleared=%d MovedCm=%.1f HasPlan=%d"),
						bIntimidateTurnOk ? 1 : 0, bNoraSelfEnded ? 1 : 0, bDialogueCleared ? 1 : 0,
						NoraMovedCm, (IsValid(NoraAgent) && NoraAgent->HasExecutableActionPlan()) ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario14_nora_missing"), NAME_None, TEXT("Elder Nora missing or deceased for Scenario 14"));
		}
	}

	// ============================================================================================
	// PART 5L: Scenario 15 — Prompt Budget Compression (<=6,500 chars), Zero [SELF_EMBODIED_STATE] Leak, Zero Zombie Dead-NPC LLM Traffic
	// ============================================================================================
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* DeadOrin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));

		if (IsValid(HarnessSub))
		{
			// Check the latest assembled ActorStream prompts across living NPCs that conversed in Scenarios 11-14
			int32 MaxPromptChars = 0;
			int32 CheckedPrompts = 0;
			bool bAnySelfStateLeakIntoSO = false;
			FString LeakSample;
			for (const FName& CandidateNPCId : { FName(TEXT("NPC_MT_MerchantGarrick")), FName(TEXT("NPC_MT_GuardRoderick")), FName(TEXT("NPC_MT_ElderNora")) })
			{
				const FEGA_AssembledPromptBundle Bundle = HarnessSub->GetLastAssembledPromptForNPC(CandidateNPCId);
				const int32 TotalChars = Bundle.FullSystemPrompt.Len() + Bundle.FullUserPrompt.Len();
				if (TotalChars <= 0) continue;
				++CheckedPrompts;
				MaxPromptChars = FMath::Max(MaxPromptChars, TotalChars);

				// Verify [SELF_EMBODIED_STATE] does NOT leak into [NearbySmartObjects] as malformed "- - ..." sub-bullets
				const int32 SOIdx = Bundle.FullUserPrompt.Find(TEXT("[NearbySmartObjects]"), ESearchCase::IgnoreCase);
				if (SOIdx != INDEX_NONE)
				{
					const FString AfterSO = Bundle.FullUserPrompt.Mid(SOIdx);
					const int32 NextSectionIdx = AfterSO.Find(TEXT("\n==="), ESearchCase::CaseSensitive, ESearchDir::FromStart, 20);
					const FString SOSection = (NextSectionIdx != INDEX_NONE) ? AfterSO.Left(NextSectionIdx) : AfterSO;
					if (SOSection.Contains(TEXT("- - ")) || SOSection.Contains(TEXT("[SELF_EMBODIED_STATE]")) || SOSection.Contains(TEXT("SimGAS")))
					{
						bAnySelfStateLeakIntoSO = true;
						LeakSample = CandidateNPCId.ToString();
					}
				}
			}

			// Verify PermanentlyDead Orin produces 0 zombie AutonomousPlan and 0 zombie MemoryConsolidation turns
			bool bDeadOrinZeroAutonomous = true;
			bool bDeadOrinZeroConsolidation = true;
			if (IsValid(DeadOrin) && DeadOrin->IsPermanentlyDeceased())
			{
				const FGuid ZombiePlanReq = HarnessSub->TriggerAutonomousReflectionForNPC(
					DeadOrin->GetAgentComponent(),
					TEXT("Scenario15_DeadZombieGuardCheck"));
				bDeadOrinZeroAutonomous = !ZombiePlanReq.IsValid();

				FGuid ZombieConsolidationReq;
				const int32 CurrentDayForCheck = IsValid(TimeComp) ? FMath::Max(1, TimeComp->GetTimeState().Day) : 1;
				HarnessSub->EndPlayerDialogueSession(
					TEXT("NPC_MT_BlacksmithOrin"),
					FName(TEXT("Player")),
					CurrentDayForCheck,
					FOnEGAConsolidationCompleted(),
					&ZombieConsolidationReq);
				bDeadOrinZeroConsolidation = !ZombieConsolidationReq.IsValid();
			}

			const bool bPromptBudgetClean = (CheckedPrompts > 0) && (MaxPromptChars <= 6500);
			const bool bDeadGuardsClean = bDeadOrinZeroAutonomous && bDeadOrinZeroConsolidation;

			TMap<FString, FString> S15Extra;
			S15Extra.Add(TEXT("checked_prompts"), FString::FromInt(CheckedPrompts));
			S15Extra.Add(TEXT("max_prompt_chars"), FString::FromInt(MaxPromptChars));
			S15Extra.Add(TEXT("self_state_leaked_into_so"), bAnySelfStateLeakIntoSO ? TEXT("true") : TEXT("false"));
			S15Extra.Add(TEXT("dead_zero_autonomous"), bDeadOrinZeroAutonomous ? TEXT("true") : TEXT("false"));
			S15Extra.Add(TEXT("dead_zero_consolidation"), bDeadOrinZeroConsolidation ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_15_prompt_budget_and_dead_guard"),
				NAME_None,
				TEXT("Completed Scenario 15 Wire Prompt Budget Compression + Zero Leak + Zero Zombie Dead-NPC LLM Traffic"),
				S15Extra);

			if (!bPromptBudgetClean || bAnySelfStateLeakIntoSO)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario15_prompt_budget_or_leak_failed"),
					NAME_None,
					FString::Printf(TEXT("Prompt budget/leak failed: Checked=%d MaxChars=%d (limit=6500) LeakIntoSO=%d (%s)"),
						CheckedPrompts, MaxPromptChars, bAnySelfStateLeakIntoSO ? 1 : 0, *LeakSample));
			}
			if (!bDeadGuardsClean)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario15_dead_npc_zombie_llm_failed"),
					TEXT("NPC_MT_BlacksmithOrin"),
					FString::Printf(TEXT("Dead Orin scheduled zombie LLM turns: ZeroAuto=%d ZeroConsol=%d"),
						bDeadOrinZeroAutonomous ? 1 : 0, bDeadOrinZeroConsolidation ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario15_harness_missing"), NAME_None, TEXT("UEGA_HarnessWorldSubsystem missing for Scenario 15"));
		}
	}

	// ============================================================================================
	// PART 5M: Scenario 16 — Clean Post-Combat Settle (Walk Gait, WeaponDefinition==nullptr, Neutral Embodiment) & Zero Bystander Ping-Pong
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.0f);
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UCharacterMovementComponent* MoveComp = NPC->GetCharacterMovement()) MoveComp->StopMovementImmediately();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}

		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));

		if (IsValid(Bram) && IsValid(Tom) && IsValid(Garrick))
		{
			// Stage >1100cm away from DeadOrin (at PlayerStartLoc) and keep non-participating NPCs well-spread (>1200cm apart) so clumping_max_cluster_600cm <= 3
			const FVector ArenaCenterXY = PlayerStartLoc + FVector(0.0f, -1100.0f, 0.0f);
			const float FlatZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, ArenaCenterXY, PlayerStartLoc.Z) + 92.0f;
			const FVector ArenaCenter(ArenaCenterXY.X, ArenaCenterXY.Y, FlatZ);
			const FVector TomPos(ArenaCenter.X, ArenaCenter.Y, FlatZ);
			const FVector BramPos(ArenaCenter.X - 110.0f, ArenaCenter.Y, FlatZ);
			const FVector GarrickPos(ArenaCenter.X, ArenaCenter.Y - 420.0f, FlatZ);
			const FVector FarParkA(PlayerStartLoc.X - 2450.0f, PlayerStartLoc.Y + 1250.0f, PlayerStartLoc.Z);
			const FVector FarParkB(PlayerStartLoc.X + 2450.0f, PlayerStartLoc.Y + 1250.0f, PlayerStartLoc.Z);

			Tom->SetActorLocationAndRotation(TomPos, (BramPos - TomPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Bram->SetActorLocationAndRotation(BramPos, (TomPos - BramPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			Garrick->SetActorLocationAndRotation(GarrickPos, (TomPos - GarrickPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Roderick) && !Roderick->IsPermanentlyDeceased()) Roderick->SetActorLocation(FarParkA, false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Nora) && !Nora->IsPermanentlyDeceased()) Nora->SetActorLocation(FarParkB, false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, ArenaCenter + FVector(0.0f, -900.0f, 0.0f));

			for (ACB_EGATownNPCCharacter* Fighter : { Bram, Tom, Garrick })
			{
				if (UAbilitySystemComponent* ASC = Fighter->GetAbilitySystemComponent(); IsValid(ASC))
				{
					ASC->SetNumericAttributeBase(UCGAS_VitalSet::GetHealthAttribute(), 100.0f);
				}
			}
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			UCB_EGACombatEscalationComponent* BramEsc = Bram->GetCombatEscalationComponent();
			UCB_EGACombatEscalationComponent* TomEsc = Tom->GetCombatEscalationComponent();
			UCB_EGACombatEscalationComponent* GarrickEsc = Garrick->GetCombatEscalationComponent();
			UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent();
			UCCB_CombatComponent* TomCombat = Tom->FindComponentByClass<UCCB_CombatComponent>();

			int32 GarrickOpponentSwitchCount = 0;
			TWeakObjectPtr<AActor> GarrickLockedOpponent;
			if (IsValid(BramEsc) && IsValid(TomEsc) && IsValid(GarrickEsc))
			{
				BramEsc->RequestEscalateConflict(Bram, Tom, EEGA_CombatEscalationLevel::L2_UnarmedBrawl, TEXT("Scenario16Brawl"), 0);
				TomEsc->RequestEscalateConflict(Tom, Bram, EEGA_CombatEscalationLevel::L2_UnarmedBrawl, TEXT("Scenario16SelfDefense"), 0);
				for (int32 Step = 0; Step < 10; ++Step)
				{
					TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
					if (GarrickEsc->EscalationLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl)
					{
						AActor* CurrentOpp = GarrickEsc->ActiveOpponentActor.Get();
						if (IsValid(CurrentOpp))
						{
							if (GarrickLockedOpponent.IsValid() && GarrickLockedOpponent.Get() != CurrentOpp)
							{
								++GarrickOpponentSwitchCount;
							}
							GarrickLockedOpponent = CurrentOpp;
						}
					}
				}

				// Escalate Tom briefly to L3 armed so we verify armed weapon & Run gait are BOTH cleanly cleared on settle!
				TomEsc->RequestEscalateConflict(Tom, Bram, EEGA_CombatEscalationLevel::L3_LethalArmed, TEXT("Scenario16ArmedCheck"), 0);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);

				TomEsc->RequestEscalateConflict(Tom, nullptr, EEGA_CombatEscalationLevel::Peaceful, NAME_None, 0);
				BramEsc->RequestEscalateConflict(Bram, nullptr, EEGA_CombatEscalationLevel::Peaceful, NAME_None, 0);
				GarrickEsc->RequestEscalateConflict(Garrick, nullptr, EEGA_CombatEscalationLevel::Peaceful, NAME_None, 0);
				TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);
			}

			const bool bTomPeaceful = IsValid(TomEsc) && TomEsc->EscalationLevel == EEGA_CombatEscalationLevel::Peaceful;
			const bool bTomWalkGait = IsValid(TomAgent) && TomAgent->ReplicatedMotionStyle.MovementGait == EEGA_MovementGait::Walk;
			const bool bTomDisarmed = !IsValid(TomCombat) || !IsValid(TomCombat->GetWeaponDefinition());
			const bool bTomNeutralEmbodiment = IsValid(TomAgent)
				&& TomAgent->ReplicatedEmbodiment.FaceEmotion == EEGA_FaceEmotion::Neutral
				&& TomAgent->ReplicatedEmbodiment.Gesture == EEGA_GestureIntent::None;
			const bool bZeroBystanderPingPong = (GarrickOpponentSwitchCount == 0);

			TMap<FString, FString> S16Extra;
			S16Extra.Add(TEXT("tom_peaceful"), bTomPeaceful ? TEXT("true") : TEXT("false"));
			S16Extra.Add(TEXT("tom_walk_gait"), bTomWalkGait ? TEXT("true") : TEXT("false"));
			S16Extra.Add(TEXT("tom_disarmed"), bTomDisarmed ? TEXT("true") : TEXT("false"));
			S16Extra.Add(TEXT("tom_neutral_embodiment"), bTomNeutralEmbodiment ? TEXT("true") : TEXT("false"));
			S16Extra.Add(TEXT("garrick_opponent_switches"), FString::FromInt(GarrickOpponentSwitchCount));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_16_post_combat_settle_and_bystander"),
				TEXT("NPC_MT_InnkeeperTom"),
				TEXT("Completed Scenario 16 Post-Combat Settle (Walk Gait, Weapon Cleared, Neutral Embodiment) & Zero Bystander Ping-Pong"),
				S16Extra);

			if (!bTomPeaceful || !bTomWalkGait || !bTomDisarmed || !bTomNeutralEmbodiment || !bZeroBystanderPingPong)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario16_post_combat_settle_or_pingpong_failed"),
					TEXT("NPC_MT_InnkeeperTom"),
					FString::Printf(TEXT("Scenario 16 failed: Peaceful=%d Walk=%d Disarmed=%d Neutral=%d Switches=%d"),
						bTomPeaceful ? 1 : 0, bTomWalkGait ? 1 : 0, bTomDisarmed ? 1 : 0,
						bTomNeutralEmbodiment ? 1 : 0, GarrickOpponentSwitchCount));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario16_npcs_missing"), NAME_None, TEXT("Bram, Tom, or Garrick missing for Scenario 16"));
		}
	}

	// ============================================================================================
	// PART 5N: Scenario 17 — Compact Height-Capped Scrollable Non-Blocking UI + Zero Duplicate L1 Theft Warning Lines
	// ============================================================================================
	{
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));

		if (IsValid(PlayerSession) && IsValid(Tom))
		{
			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
			PlayerSession->ClearPersistentTranscriptForNPC(TEXT("NPC_MT_InnkeeperTom"));

			const FVector TomLoc = Tom->GetActorLocation();
			const FVector PlayerNearTom = TomLoc + Tom->GetActorForwardVector() * 140.0f;
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerNearTom, (TomLoc - PlayerNearTom).GetSafeNormal2D().Rotation());
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			const FString DuplicateWarningLine = TEXT("站住！我亲眼看见你拿了东西没付钱！立刻交出 54 金币罚金，否则别怪我不客气！");
			PlayerSession->OpenNonBlockingDialogueUI(Tom, DuplicateWarningLine, /*bIsSeriousWarningOrDebt=*/true);
			if (UEGA_AgentComponent* TomAgent = Tom->GetAgentComponent())
			{
				TomAgent->Multicast_BroadcastSpeechSentence(DuplicateWarningLine, EEGA_FaceEmotion::Anger, 1u);
			}
			PlayerSession->OpenNonBlockingDialogueUI(Tom, DuplicateWarningLine, /*bIsSeriousWarningOrDebt=*/true);
			PlayerSession->OpenNonBlockingDialogueUI(Tom, DuplicateWarningLine, /*bIsSeriousWarningOrDebt=*/true);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			int32 WarningOccurrenceCount = 0;
			for (const FString& Line : PlayerSession->GetTranscriptRichLines())
			{
				if (Line.Contains(TEXT("54 金币罚金"))) ++WarningOccurrenceCount;
			}
			const bool bDeduplicatedCleanly = (WarningOccurrenceCount == 1);

			// Verify USDQ_NonBlockingDialogueWidget enforces a height-capped USizeBox (<=200px) + UScrollBox even when parent is UBorder
			bool bScrollableHeightCappedOk = false;
			float MeasuredMaxHeight = 0.0f;
			if (USDQ_NonBlockingDialogueWidget* TestWidget = CreateWidget<USDQ_NonBlockingDialogueWidget>(PlayWorld))
			{
				TestWidget->TakeWidget();
				TestWidget->BeginExternalDialogueSession(
					FText::FromString(TEXT("酒馆老板汤姆")),
					FText::FromString(TEXT("非阻塞对话布局校验")),
					/*bEnableFreeTextInput=*/true);
				TestWidget->PresentExternalDialogueText(FText::FromString(DuplicateWarningLine), false);

				const USizeBox* SizeCapBox = Cast<USizeBox>(TestWidget->GetWidgetFromName(TEXT("NonBlockingDialogueSizeCap")));
				if (!IsValid(SizeCapBox))
				{
					SizeCapBox = Cast<USizeBox>(TestWidget->GetWidgetFromName(TEXT("ExternalDialogueScrollSizeBox")));
				}
				const UScrollBox* ScrollBox = Cast<UScrollBox>(TestWidget->GetWidgetFromName(TEXT("ExternalDialogueScrollBox")));
				if (!IsValid(ScrollBox) && IsValid(TestWidget->WidgetTree))
				{
					TArray<UWidget*> AllWidgets;
					TestWidget->WidgetTree->GetAllWidgets(AllWidgets);
					for (UWidget* W : AllWidgets)
					{
						if (!IsValid(SizeCapBox))
						{
							if (USizeBox* CandidateSB = Cast<USizeBox>(W); IsValid(CandidateSB) && CandidateSB->GetMaxDesiredHeight() > 0.0f && CandidateSB->GetMaxDesiredHeight() <= 220.0f)
							{
								SizeCapBox = CandidateSB;
							}
						}
						if (!IsValid(ScrollBox)) ScrollBox = Cast<UScrollBox>(W);
					}
				}
				if (IsValid(SizeCapBox)) MeasuredMaxHeight = SizeCapBox->GetMaxDesiredHeight();
				bScrollableHeightCappedOk = IsValid(SizeCapBox) && IsValid(ScrollBox)
					&& MeasuredMaxHeight > 0.0f && MeasuredMaxHeight <= 220.0f;
				TestWidget->EndExternalDialogueSession();
			}

			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);

			TMap<FString, FString> S17Extra;
			S17Extra.Add(TEXT("warning_line_count"), FString::FromInt(WarningOccurrenceCount));
			S17Extra.Add(TEXT("dedupe_ok"), bDeduplicatedCleanly ? TEXT("true") : TEXT("false"));
			S17Extra.Add(TEXT("scrollable_height_cap_ok"), bScrollableHeightCappedOk ? TEXT("true") : TEXT("false"));
			S17Extra.Add(TEXT("measured_max_height_px"), FString::Printf(TEXT("%.1f"), MeasuredMaxHeight));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_17_compact_ui_and_warning_dedupe"),
				TEXT("NPC_MT_InnkeeperTom"),
				TEXT("Completed Scenario 17 Compact Height-Capped Scrollable Dialogue UI + Zero Duplicate L1 Warning Lines"),
				S17Extra);

			if (!bDeduplicatedCleanly || !bScrollableHeightCappedOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario17_dialogue_ui_or_dedupe_failed"),
					TEXT("NPC_MT_InnkeeperTom"),
					FString::Printf(TEXT("Scenario 17 failed: WarningCount=%d (expected 1) ScrollableHeightCapOk=%d MaxHeight=%.1f"),
						WarningOccurrenceCount, bScrollableHeightCappedOk ? 1 : 0, MeasuredMaxHeight));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario17_session_or_tom_missing"), NAME_None, TEXT("PlayerSession or Tom missing for Scenario 17"));
		}
	}

	// ============================================================================================
	// PART 5O: Scenario 18 — Dead Orin Shop Locked (0g), Forge Prop Free Scavenge (0g), KCD2 Corpse F Gold Loot + Container + Witness Check
	// ============================================================================================
	{
		ACB_EGATownNPCCharacter* DeadOrin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		UNI_InventoryBaseComponent* DeadOrinInv = IsValid(DeadOrin) ? DeadOrin->GetNPCInventoryComponent() : nullptr;
		UEI_InteractorComponent* LootInteractor = IsValid(PlayerInteractor)
			? PlayerInteractor
			: PlayerChar->FindComponentByClass<UEI_InteractorComponent>();

		ACB_EGAMicroTownSmartPropActor* ForgeProp = nullptr;
		for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(PlayWorld); It; ++It)
		{
			ACB_EGAMicroTownSmartPropActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			if (Candidate->OwnerShopNPCId == TEXT("NPC_MT_BlacksmithOrin") && Candidate->bEnableVisibleStock)
			{
				ForgeProp = Candidate;
				break;
			}
		}

		if (IsValid(DeadOrin) && DeadOrin->IsPermanentlyDeceased() && IsValid(DeadOrinInv) && IsValid(PlayerInv) && IsValid(LootInteractor) && IsValid(ForgeProp) && IsValid(Roderick))
		{
			const bool bOrinShopDisabled = !DeadOrinInv->IsShopInventory();

			// Park living NPCs far away AND spread >=900cm apart so background 2s telemetry snapshots never flag synthetic clumping
			int32 ParkIdx = 0;
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				const float ParkAngleRad = static_cast<float>(ParkIdx++) * (2.0f * PI / 5.0f);
				const FVector SpreadParkPos = PlayerStartLoc + FVector(FMath::Cos(ParkAngleRad) * 2400.0f, FMath::Sin(ParkAngleRad) * 2400.0f, 0.0f);
				NPC->SetActorLocation(SpreadParkPos, false, nullptr, ETeleportType::TeleportPhysics);
			}
			SetShowcasePlayerCrouching(false);
			if (PlayerInv->GetMoney() < 100) PlayerInv->AddMoney(100 - PlayerInv->GetMoney());
			if (ForgeProp->GetVisualStockCount() <= 0) ForgeProp->TryAddStockAuthoritative(2, nullptr);

			const int32 PlayerGoldBeforeProp = PlayerInv->GetMoney();
			const int32 OrinGoldBeforeProp = DeadOrinInv->GetMoney();
			const int32 ForgeStockBefore = ForgeProp->GetVisualStockCount();
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, ForgeProp->GetActorLocation() + FVector(0.0f, -120.0f, 40.0f));
			if (UEI_InteractableComponent* PropInteractable = ForgeProp->FindComponentByClass<UEI_InteractableComponent>())
			{
				PropInteractable->OnInteract.Broadcast(LootInteractor, PropInteractable, false);
			}
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			const bool bForgePropChargedZeroGold = (PlayerInv->GetMoney() == PlayerGoldBeforeProp)
				&& (DeadOrinInv->GetMoney() == OrinGoldBeforeProp)
				&& (ForgeProp->GetVisualStockCount() == ForgeStockBefore - 1);

			// 18C: Stage Guard Roderick watching Orin's corpse at 380cm with clear LOS, then press F on Orin's corpse
			if (DeadOrinInv->GetMoney() < 50) DeadOrinInv->SetMoney(65);
			const int32 OrinCarriedGold = DeadOrinInv->GetMoney();
			const int32 PlayerGoldBeforeCorpse = PlayerInv->GetMoney();

			const FVector CorpseLoc = DeadOrin->GetActorLocation();
			const FVector PlayerLootPos = CorpseLoc + FVector(-110.0f, 0.0f, 15.0f);
			const FVector GuardWatchPos = CorpseLoc + FVector(340.0f, 0.0f, 15.0f);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerLootPos, (CorpseLoc - PlayerLootPos).GetSafeNormal2D().Rotation());
			Roderick->SetActorLocationAndRotation(GuardWatchPos, (CorpseLoc - GuardWatchPos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			if (UEGA_AgentComponent* RodAgent = Roderick->GetAgentComponent()) RodAgent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			if (UCB_EGADialogueInteractableComponent* CorpseInteractable = DeadOrin->FindComponentByClass<UCB_EGADialogueInteractableComponent>())
			{
				CorpseInteractable->OnInteract.Broadcast(LootInteractor, CorpseInteractable, false);
			}
			TickWorldForSeconds(0.35f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 LootedGoldDelta = PlayerInv->GetMoney() - PlayerGoldBeforeCorpse;
			const bool bCorpseCoinsLooted = (LootedGoldDelta == OrinCarriedGold) && (DeadOrinInv->GetMoney() == 0);
			const bool bFreeContainerEnabled = !DeadOrinInv->IsShopInventory() && DeadOrinInv->SupportsExternalInteraction();
			const UCB_EGACombatEscalationComponent* RodEsc = Roderick->GetCombatEscalationComponent();
			const bool bWitnessCrimeTriggered = IsValid(RodEsc) && RodEsc->EscalationLevel >= EEGA_CombatEscalationLevel::L1_VerbalWarning;

			PlayerInv->EndInventoryInteraction();
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(Roderick);

			TMap<FString, FString> S18Extra;
			S18Extra.Add(TEXT("orin_shop_disabled"), bOrinShopDisabled ? TEXT("true") : TEXT("false"));
			S18Extra.Add(TEXT("forge_prop_zero_gold"), bForgePropChargedZeroGold ? TEXT("true") : TEXT("false"));
			S18Extra.Add(TEXT("orin_carried_gold"), FString::FromInt(OrinCarriedGold));
			S18Extra.Add(TEXT("looted_gold_delta"), FString::FromInt(LootedGoldDelta));
			S18Extra.Add(TEXT("free_container_enabled"), bFreeContainerEnabled ? TEXT("true") : TEXT("false"));
			S18Extra.Add(TEXT("witness_crime_triggered"), bWitnessCrimeTriggered ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_18_dead_shop_lock_and_corpse_loot"),
				TEXT("NPC_MT_BlacksmithOrin"),
				TEXT("Completed Scenario 18 Dead Orin Shop Locked (0g) + Forge Prop Free Scavenge + Corpse Gold/Container Loot & Witness Check"),
				S18Extra);

			if (!bOrinShopDisabled || !bForgePropChargedZeroGold || !bCorpseCoinsLooted || !bFreeContainerEnabled || !bWitnessCrimeTriggered)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario18_dead_shop_or_corpse_loot_failed"),
					TEXT("NPC_MT_BlacksmithOrin"),
					FString::Printf(TEXT("Scenario 18 failed: ShopDisabled=%d Forge0g=%d Looted=%d/%d FreeContainer=%d WitnessCrime=%d"),
						bOrinShopDisabled ? 1 : 0, bForgePropChargedZeroGold ? 1 : 0,
						LootedGoldDelta, OrinCarriedGold, bFreeContainerEnabled ? 1 : 0, bWitnessCrimeTriggered ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario18_dead_orin_or_prop_missing"), TEXT("NPC_MT_BlacksmithOrin"), TEXT("Dead Orin, ForgeProp, or PlayerInteractor missing for Scenario 18"));
		}
	}

	// ============================================================================================
	// PART 5P: Scenario 19 — UDSC Calendar Rest Day (19A) + Direct Multi-Turn PeerDialogue follow_up_action World Mutation (Zero Scripted Timer)
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(10.5f);
		for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
		{
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
			{
				Agent->ClearActionPlanQueue();
				Agent->ReleaseActiveSmartObjectClaim();
				Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
			}
		}

		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		if (IsValid(HarnessSub) && IsValid(Bram) && IsValid(Garrick))
		{
			// Stage Bram + Garrick (fresh non-cooldown pair) >1100cm from DeadOrin and spread all other living NPCs >=1200cm apart
			const FVector DisputeXY = PlayerStartLoc + FVector(0.0f, -1100.0f, 0.0f);
			const float DisputeZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, DisputeXY, PlayerStartLoc.Z) + 92.0f;
			const FVector DisputeStage(DisputeXY.X, DisputeXY.Y, DisputeZ);
			Bram->SetActorLocationAndRotation(DisputeStage + FVector(-110.0f, 0.0f, 0.0f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Garrick->SetActorLocationAndRotation(DisputeStage + FVector(110.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Tom) && !Tom->IsPermanentlyDeceased()) Tom->SetActorLocation(PlayerStartLoc + FVector(-2450.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Roderick) && !Roderick->IsPermanentlyDeceased()) Roderick->SetActorLocation(PlayerStartLoc + FVector(2450.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Nora) && !Nora->IsPermanentlyDeceased()) Nora->SetActorLocation(PlayerStartLoc + FVector(2450.0f, -1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, DisputeStage + FVector(0.0f, -900.0f, 0.0f));
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 FollowUpBefore = TownDirector->GetTotalPeerFollowUpActionsExecuted();
			const FGuid PeerSessionId = HarnessSub->StartMultiTurnNPCDialogue(
				Bram,
				Garrick,
				TEXT("集市赊账与旧怨争执：谁也不肯让步，气氛剑拔弩张"),
				TEXT("dispute"),
				2);

			float EmergentWait = 0.0f;
			while (EmergentWait < 6.0f && TownDirector->GetTotalPeerFollowUpActionsExecuted() <= FollowUpBefore)
			{
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				EmergentWait += 0.25f;
			}

			const int32 FollowUpAfter = TownDirector->GetTotalPeerFollowUpActionsExecuted();
			const bool bPeerSessionStarted = PeerSessionId.IsValid();
			const bool bPeerFollowUpExecuted = (FollowUpAfter > FollowUpBefore);

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (IsValid(NPC) && !NPC->IsPermanentlyDeceased()) MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
			}

			TMap<FString, FString> S19Extra;
			S19Extra.Add(TEXT("rest_day_orin_ok"), bS19RestDayCalendarAndOrinLeisureOk ? TEXT("true") : TEXT("false"));
			S19Extra.Add(TEXT("rest_day_diag"), S19RestDayDiag);
			S19Extra.Add(TEXT("peer_session_started"), bPeerSessionStarted ? TEXT("true") : TEXT("false"));
			S19Extra.Add(TEXT("peer_followup_delta"), FString::FromInt(FollowUpAfter - FollowUpBefore));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_19_calendar_rest_and_emergent_world"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 19 UDSC Calendar Rest Day + Direct PeerDialogue follow_up_action World Mutation"),
				S19Extra);

			if (!bS19RestDayCalendarAndOrinLeisureOk || !bPeerSessionStarted || !bPeerFollowUpExecuted)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario19_calendar_or_emergent_world_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 19 failed: RestDayOk=%d(%s) PeerSession=%d FollowUpDelta=%d"),
						bS19RestDayCalendarAndOrinLeisureOk ? 1 : 0, *S19RestDayDiag,
						bPeerSessionStarted ? 1 : 0, FollowUpAfter - FollowUpBefore));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(TEXT("scenario19_npcs_missing"), NAME_None, TEXT("Harness, Bram, or Tom missing for Scenario 19"));
		}
	}

	// ============================================================================================
	// PART 5Q: Scenario 20 — SimGAS Unified Social Graph Parity (Player & NPC), Lazy Decay & SaveGame Round-Trip
	// ============================================================================================
	{
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		UEGA_MCPBridgeSubsystem* MCPBridge = UEGA_MCPBridgeSubsystem::Get(PlayWorld);
		TScriptInterface<IEGA_SocialGraphPort> SocialPortRef = IsValid(MCPBridge) ? MCPBridge->GetSocialGraphPort() : TScriptInterface<IEGA_SocialGraphPort>();
		IEGA_SocialGraphPort* SocialPort = SocialPortRef.GetInterface();

		if (IsValid(SocialGraph) && SocialPort != nullptr)
		{
			// 20A. Seeded NPC<->NPC CharacterCard edges exist in SimGAS SocialGraph
			int32 SeededLivingEdges = 0;
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				TownDirector->SeedCharacterCardInitialSocialEdges(NPC);
				SeededLivingEdges += SocialGraph->GetRelationsForEntity(NPC->NPCId, 8, true).Num();
			}

			// 20B. Player<->NPC & NPC<->Player parity across IEGA_SocialGraphPort (canonical Player ID) and USGAS_SocialGraphSubsystem
			FEGA_SocialRelationDelta PlayerToTomDelta;
			PlayerToTomDelta.AffinityDelta = 28.0f;
			PlayerToTomDelta.TrustDelta = 15.0f;
			PlayerToTomDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Friend.GetTag());
			const FEGA_SocialRelationSnapshot PortSnapP2T = SocialPort->ModifyRelation(
				TEXT("Player"),
				TEXT("NPC_MT_InnkeeperTom"),
				PlayerToTomDelta,
				TEXT("Scenario20_PlayerHelp"));
			const FName CanonicalPlayerId = !PortSnapP2T.SourceEntityId.IsNone() ? PortSnapP2T.SourceEntityId : FName(TEXT("Player"));
			const FSGAS_SocialEdge DirectEdgeP2T = SocialGraph->GetEdge(CanonicalPlayerId, TEXT("NPC_MT_InnkeeperTom"));

			FSGAS_SocialEdgeDelta BramToPlayerDelta;
			BramToPlayerDelta.AffinityDelta = -30.0f;
			BramToPlayerDelta.FearDelta = 40.0f;
			BramToPlayerDelta.DebtCoinsDelta = 35;
			BramToPlayerDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());
			const FSGAS_SocialEdge DirectEdgeB2P = SocialGraph->ModifyEdgeAuthoritative(
				TEXT("NPC_MT_DrunkardBram"),
				CanonicalPlayerId,
				BramToPlayerDelta,
				TEXT("Scenario20_DebtAndConflict"));
			const FEGA_SocialRelationSnapshot PortSnapB2P = SocialPort->GetRelation(TEXT("NPC_MT_DrunkardBram"), TEXT("Player"));

			const bool bParityOk =
				!CanonicalPlayerId.ToString().StartsWith(TEXT("DESKTOP-"))
				&& FMath::IsNearlyEqual(PortSnapP2T.Affinity, DirectEdgeP2T.Affinity, 0.25f)
				&& DirectEdgeP2T.RelationTags.HasTag(CGAS_Tags::Sim::Relation::Friend.GetTag())
				&& FMath::IsNearlyEqual(PortSnapB2P.Affinity, DirectEdgeB2P.Affinity, 0.25f)
				&& FMath::IsNearlyEqual(PortSnapB2P.Fear, DirectEdgeB2P.Fear, 0.25f)
				&& PortSnapB2P.DebtCoins == DirectEdgeB2P.DebtCoins
				&& PortSnapB2P.DebtCoins >= 35
				&& PortSnapB2P.RelationTags.HasTag(CGAS_Tags::Sim::Relation::Debtor.GetTag());

			// 20C. SimTime lazy decay (Affinity & Fear decay toward neutral; DebtCoins persists)
			const FSGAS_SocialEdge DecayedB2P = DirectEdgeB2P.EvaluateAtSimTime(
				DirectEdgeB2P.LastUpdatedSimTime + 5.0 * FSGAS_SocialEdge::DefaultSecondsPerSimDay);
			const bool bLazyDecayOk =
				(FMath::Abs(DecayedB2P.Affinity) < FMath::Abs(DirectEdgeB2P.Affinity))
				&& (DecayedB2P.Fear < DirectEdgeB2P.Fear)
				&& (DecayedB2P.DebtCoins == DirectEdgeB2P.DebtCoins);

			// 20D. SaveGame round-trip (CaptureSocialGraphFromWorld -> ClearAllEdges -> ApplySocialGraphToWorld without spurious alerts)
			USGAS_SaveGame* SaveObj = NewObject<USGAS_SaveGame>(GetTransientPackage());
			const int32 CapturedEdges = IsValid(SaveObj) ? SaveObj->CaptureSocialGraphFromWorld(PlayWorld) : 0;
			int32 SpuriousThresholdAlerts = 0;
			const FDelegateHandle RestoreGuardHandle = SocialGraph->OnSocialThresholdCrossedNative.AddLambda(
				[&SpuriousThresholdAlerts](FName, FName, ESGAS_SocialAxis, float, FName)
				{
					++SpuriousThresholdAlerts;
				});
			SocialGraph->ClearAllEdges();
			const int32 RestoredEdges = IsValid(SaveObj) ? SaveObj->ApplySocialGraphToWorld(PlayWorld) : 0;
			SocialGraph->OnSocialThresholdCrossedNative.Remove(RestoreGuardHandle);

			const FSGAS_SocialEdge RestoredP2T = SocialGraph->GetEdge(CanonicalPlayerId, TEXT("NPC_MT_InnkeeperTom"));
			const FSGAS_SocialEdge RestoredB2P = SocialGraph->GetEdge(TEXT("NPC_MT_DrunkardBram"), CanonicalPlayerId);
			const bool bSaveRoundTripOk =
				(CapturedEdges >= 2)
				&& (RestoredEdges == CapturedEdges)
				&& (SpuriousThresholdAlerts == 0)
				&& RestoredP2T.RelationTags.HasTag(CGAS_Tags::Sim::Relation::Friend.GetTag())
				&& (RestoredB2P.DebtCoins == DirectEdgeB2P.DebtCoins);

			TMap<FString, FString> S20Extra;
			S20Extra.Add(TEXT("canonical_player_id"), CanonicalPlayerId.ToString());
			S20Extra.Add(TEXT("seeded_living_edges"), FString::FromInt(SeededLivingEdges));
			S20Extra.Add(TEXT("parity_ok"), bParityOk ? TEXT("true") : TEXT("false"));
			S20Extra.Add(TEXT("lazy_decay_ok"), bLazyDecayOk ? TEXT("true") : TEXT("false"));
			S20Extra.Add(TEXT("save_captured"), FString::FromInt(CapturedEdges));
			S20Extra.Add(TEXT("save_restored"), FString::FromInt(RestoredEdges));
			S20Extra.Add(TEXT("restore_spurious_alerts"), FString::FromInt(SpuriousThresholdAlerts));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_20_simgas_social_graph"),
				TEXT("Player"),
				TEXT("Completed Scenario 20 SimGAS Unified Social Graph Parity, Lazy Decay & SaveGame Round-Trip"),
				S20Extra);

			if (SeededLivingEdges <= 0 || !bParityOk || !bLazyDecayOk || !bSaveRoundTripOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario20_simgas_social_graph_failed"),
					TEXT("Player"),
					FString::Printf(TEXT("Scenario 20 failed: Seeded=%d Parity=%d Decay=%d SaveRT=%d (Cap=%d Rest=%d Alerts=%d)"),
						SeededLivingEdges, bParityOk ? 1 : 0, bLazyDecayOk ? 1 : 0, bSaveRoundTripOk ? 1 : 0,
						CapturedEdges, RestoredEdges, SpuriousThresholdAlerts));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario20_social_graph_missing"),
				NAME_None,
				TEXT("USGAS_SocialGraphSubsystem or bound IEGA_SocialGraphPort missing in L_EGA_MicroTown"));
		}
	}

	// ============================================================================================
	// PART 5R: Scenario 21 — Lossless AcceptBribeContract Schema + Multi-Step ReAct Reality-Before-Speech
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.0f);
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(PlayWorld->GetGameInstance());
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		UNI_InventoryBaseComponent* S21PlayerInv = IsValid(PlayerInv) ? PlayerInv : UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(PoolSub) && IsValid(Bram) && IsValid(Tom) && IsValid(S21PlayerInv) && IsValid(BramInv))
		{
			// 21.0 Lossless Toolset Schema verification (ZERO 44-char truncation)
			FEGA_ToolSchema BribeSchema;
			const bool bHasContractsToolset = ToolsetReg->HasToolset(UCB_EGADomainToolsets::Toolset_ContractsAndFavors);
			const bool bFoundBribeSchema = ToolsetReg->TryFindToolSchema(TEXT("AcceptBribeContract"), BribeSchema);
			const FString RenderedBribeSchema = bFoundBribeSchema ? UEGA_ToolsetRegistrySubsystem::FormatToolSchemaLossless(BribeSchema) : FString();
			const bool bLosslessSchemaOk =
				bHasContractsToolset
				&& bFoundBribeSchema
				&& BribeSchema.Description.Len() > 60
				&& RenderedBribeSchema.Contains(TEXT("target_npc_id"))
				&& RenderedBribeSchema.Contains(TEXT("bribe_gold"));

			// Clear any lingering focus/escalations and spread non-participants >=1200cm apart (>1100cm from DeadOrin)
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ClearActiveDialogueSession();
					HarnessSub->NotifyPlayerDialogueFocusExited(Agent->ResolveEffectiveNPCId(), true);
				}
			}

			const FVector StageXY = PlayerStartLoc + FVector(0.0f, -1150.0f, 0.0f);
			const float StageZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, StageXY, PlayerStartLoc.Z) + 92.0f;
			const FVector StagePos(StageXY.X, StageXY.Y, StageZ);
			Bram->SetActorLocationAndRotation(StagePos + FVector(-90.0f, 0.0f, 0.0f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, StagePos + FVector(90.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f));
			Tom->SetActorLocation(PlayerStartLoc + FVector(-2200.0f, -1200.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Garrick) && !Garrick->IsPermanentlyDeceased()) Garrick->SetActorLocation(PlayerStartLoc + FVector(-2400.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Roderick) && !Roderick->IsPermanentlyDeceased()) Roderick->SetActorLocation(PlayerStartLoc + FVector(2400.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Nora) && !Nora->IsPermanentlyDeceased()) Nora->SetActorLocation(PlayerStartLoc + FVector(2400.0f, -1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			int32 ObservedPlayerGoldBeforeSpeech = -1;
			int32 ObservedBramGoldBeforeSpeech = -1;

			PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
				[PoolSub, S21PlayerInv, BramInv, &ObservedPlayerGoldBeforeSpeech, &ObservedBramGoldBeforeSpeech](
					const FEGA_InferencePoolRequest& PoolReq,
					const FEGA_LLMChatRequest& CompiledReq) -> bool
				{
					const int32 ScratchIdx = CompiledReq.UserPrompt.Find(TEXT("[ReActToolResults]:"), ESearchCase::IgnoreCase);
					const FString Scratchpad = (ScratchIdx != INDEX_NONE) ? CompiledReq.UserPrompt.Mid(ScratchIdx) : FString();

					FString RespJson;
					if (!Scratchpad.Contains(TEXT("Tool=AcceptBribeContract"), ESearchCase::IgnoreCase))
					{
						RespJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"先执行权威收买扣款工具再决定如何开口\",\"calls\":[{\"tool\":\"AcceptBribeContract\",\"args\":{\"target_npc_id\":\"NPC_MT_InnkeeperTom\",\"bribe_gold\":600,\"contract_action\":\"assault\"}}]}");
					}
					else
					{
						// Capture live wallets STRICTLY BEFORE final speech is emitted!
						ObservedPlayerGoldBeforeSpeech = IsValid(S21PlayerInv) ? S21PlayerInv->GetMoney() : -1;
						ObservedBramGoldBeforeSpeech = IsValid(BramInv) ? BramInv->GetMoney() : -1;
						const bool bToolOk = Scratchpad.Contains(TEXT("\"ok\":true"), ESearchCase::IgnoreCase);
						if (bToolOk)
						{
							RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"600金币已真实入袋\",\"final_actor_output\":{\"subtext\":\"收钱办事\",\"face_emotion\":\"Respect\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"600金币已入袋，我这就去找汤姆算账！\"}}");
						}
						else
						{
							RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"玩家余额不足被服务端拒绝\",\"final_actor_output\":{\"subtext\":\"没钱免谈\",\"face_emotion\":\"Suspicion\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"你身上金币不够600，我拒绝空口答应！\"}}");
						}
					}
					PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, RespJson);
					return true;
				}));

			FEGA_ToolCallContext BribeCtx;
			BribeCtx.World = PlayWorld;
			BribeCtx.CallerNPCId = Bram->NPCId;
			BribeCtx.CallerActor = Bram;
			BribeCtx.InterlocutorEntityId = TEXT("Player");
			BribeCtx.InterlocutorActor = PlayerChar;
			BribeCtx.BrainMode = EEGA_BrainMode::Interactive;

			FEGA_PromptAssemblyContext BribePrompt;
			BribePrompt.CharacterCard = Bram->GetAgentComponent() ? Bram->GetAgentComponent()->CharacterCard.Get() : nullptr;
			BribePrompt.SanitizedSandwichPlayerInput = TEXT("给你600金币收买你，去教训一下汤姆！");

			// 21A. Broke player (40g < 600g) -> C++ rejects with InsufficientPlayerFunds, 0g moved, truthful refusal
			S21PlayerInv->SetMoney(40);
			const int32 BramGoldBefore21A = BramInv->GetMoney();
			bool bDone21A = false;
			bool bOk21A = false;
			FEGA_ActorStreamOutput Out21A;
			TArray<FEGA_ReActTraceEntry> Trace21A;
			HarnessSub->RunInteractiveReActTurn(
				BribeCtx,
				BribePrompt,
				[&](bool bOk, const FEGA_ActorStreamOutput& Out, const TArray<FEGA_ReActTraceEntry>& Trace)
				{
					bDone21A = true;
					bOk21A = bOk;
					Out21A = Out;
					Trace21A = Trace;
				});
			for (int32 Pump = 0; Pump < 40 && !bDone21A; ++Pump) PoolSub->FlushPendingGameThreadCallbacks();

			const bool b21ABrokeOk =
				bDone21A && bOk21A
				&& Trace21A.ContainsByPredicate([](const FEGA_ReActTraceEntry& E)
				{
					return E.ToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase)
						&& !E.Outcome.bSuccess
						&& E.Outcome.ErrorCode.Equals(TEXT("InsufficientPlayerFunds"), ESearchCase::IgnoreCase);
				})
				&& (S21PlayerInv->GetMoney() == 40)
				&& (BramInv->GetMoney() == BramGoldBefore21A)
				&& Out21A.Speech.Contains(TEXT("拒绝"));

			// 21B. Funded player (650g >= 600g) -> C++ transfers 600g STRICTLY BEFORE Bram speaks!
			S21PlayerInv->SetMoney(650);
			const int32 BramGoldBefore21B = BramInv->GetMoney();
			ObservedPlayerGoldBeforeSpeech = -1;
			ObservedBramGoldBeforeSpeech = -1;
			bool bDone21B = false;
			bool bOk21B = false;
			FEGA_ActorStreamOutput Out21B;
			TArray<FEGA_ReActTraceEntry> Trace21B;
			HarnessSub->RunInteractiveReActTurn(
				BribeCtx,
				BribePrompt,
				[&](bool bOk, const FEGA_ActorStreamOutput& Out, const TArray<FEGA_ReActTraceEntry>& Trace)
				{
					bDone21B = true;
					bOk21B = bOk;
					Out21B = Out;
					Trace21B = Trace;
				});
			for (int32 Pump = 0; Pump < 40 && !bDone21B; ++Pump) PoolSub->FlushPendingGameThreadCallbacks();

			// Always restore mock dispatch immediately!
			PoolSub->ClearMockInferenceDispatch();

			const bool b21BFundedOk =
				bDone21B && bOk21B
				&& Trace21B.ContainsByPredicate([](const FEGA_ReActTraceEntry& E)
				{
					return E.ToolName.Equals(TEXT("AcceptBribeContract"), ESearchCase::IgnoreCase) && E.Outcome.bSuccess;
				})
				&& (ObservedPlayerGoldBeforeSpeech == 50)
				&& (ObservedBramGoldBeforeSpeech == BramGoldBefore21B + 600)
				&& Out21B.Speech.Contains(TEXT("600"));

			// Clean up escalation & movement triggered by bribe execution
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent()) Agent->ClearActionPlanQueue();
			}

			// 21C. Round 11 Live Player Dialogue Cutover (REAL SubmitPlayerTurn via RequestSendDialogueToNPC -> RunInteractiveReActTurn -> ReceiveGoldPayment(100))
			//      + Deterministic C++ Anti-Abuse Invariants (AmountExceedsCustomerOffer & NoCustomerPaymentOffer)!
			Bram->SetActorLocationAndRotation(StagePos + FVector(-90.0f, 0.0f, 0.0f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, StagePos + FVector(90.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f));
			PlayerSession->CloseDialogueUI(false);
			if (UEGA_AgentComponent* BramAgent = Bram->GetAgentComponent())
			{
				BramAgent->ClearActiveDialogueSession();
				HarnessSub->NotifyPlayerDialogueFocusExited(BramAgent->ResolveEffectiveNPCId(), true);
			}
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			S21PlayerInv->SetMoney(300);
			const int32 BramGoldBefore21C = BramInv->GetMoney();
			int32 LiveEventSeq = 0;
			int32 PaymentEventSeq = 0;
			int32 FirstSpeechEventSeq = 0;
			bool bLiveReActProgressFired = false;
			FName LivePaymentToolName = NAME_None;
			int32 LiveTransferredGold = 0;
			int32 PlayerGoldAtFirstSpeech = -1;
			int32 BramGoldAtFirstSpeech = -1;

			const FDelegateHandle ReActWatchHandle = HarnessSub->OnReActStepProgress.AddLambda(
				[&bLiveReActProgressFired, BramId = Bram->NPCId](FName StepNPCId, FGuid, int32, const FString&)
				{
					if (StepNPCId == BramId) bLiveReActProgressFired = true;
				});
			const FDelegateHandle PaymentWatchHandle = UCB_EGADomainToolsets::OnGoldPaymentTransferredNative.AddLambda(
				[PlayWorld, &LiveEventSeq, &PaymentEventSeq, &LivePaymentToolName, &LiveTransferredGold, Bram](
					UWorld* EventWorld,
					AActor* /*PayerActor*/,
					AActor* RecipientActor,
					FName ToolName,
					int32 TransferredGold,
					int32 /*PayerWalletAfter*/,
					int32 /*RecipientWalletAfter*/,
					const FString& /*Reason*/)
				{
					if (EventWorld == PlayWorld && RecipientActor == Bram && TransferredGold > 0)
					{
						PaymentEventSeq = ++LiveEventSeq;
						LivePaymentToolName = ToolName;
						LiveTransferredGold = TransferredGold;
					}
				});

			UEGA_AgentComponent* BramLiveAgent = Bram->GetAgentComponent();
			FDelegateHandle FirstSpeechWatchHandle;
			if (IsValid(BramLiveAgent))
			{
				FirstSpeechWatchHandle = BramLiveAgent->OnSpeechSentenceReceived.AddLambda(
					[&LiveEventSeq, &FirstSpeechEventSeq, &PlayerGoldAtFirstSpeech, &BramGoldAtFirstSpeech, S21PlayerInv, BramInv](
						const FString& /*SentenceText*/,
						EEGA_FaceEmotion /*Emotion*/,
						uint32 /*TurnSeq*/)
					{
						if (FirstSpeechEventSeq == 0)
						{
							FirstSpeechEventSeq = ++LiveEventSeq;
							PlayerGoldAtFirstSpeech = IsValid(S21PlayerInv) ? S21PlayerInv->GetMoney() : -1;
							BramGoldAtFirstSpeech = IsValid(BramInv) ? BramInv->GetMoney() : -1;
						}
					});
			}

			const bool bLivePayTurnDelivered = SendPlayerDialogueAndWait(Bram, TEXT("给你100块，夸我一顿"));

			HarnessSub->OnReActStepProgress.Remove(ReActWatchHandle);
			UCB_EGADomainToolsets::OnGoldPaymentTransferredNative.Remove(PaymentWatchHandle);
			if (IsValid(BramLiveAgent) && FirstSpeechWatchHandle.IsValid())
			{
				BramLiveAgent->OnSpeechSentenceReceived.Remove(FirstSpeechWatchHandle);
			}
			PlayerSession->CloseDialogueUI(false);

			const int32 PlayerGoldAfter21C = S21PlayerInv->GetMoney();
			const int32 BramGoldAfter21C = BramInv->GetMoney();
			const bool bLivePayToolMatched =
				LivePaymentToolName.IsEqual(TEXT("inv_transfer_gold"), ENameCase::IgnoreCase)
				|| LivePaymentToolName.IsEqual(TEXT("ReceiveGoldPayment"), ENameCase::IgnoreCase)
				|| LivePaymentToolName.IsEqual(TEXT("ni_transfer_gold"), ENameCase::IgnoreCase);
			const bool b21CLivePaymentBeforeSpeechOk =
				bLivePayTurnDelivered
				&& bLiveReActProgressFired
				&& bLivePayToolMatched
				&& (LiveTransferredGold == 100)
				&& (PaymentEventSeq > 0)
				&& (FirstSpeechEventSeq > PaymentEventSeq)
				&& (PlayerGoldAtFirstSpeech == 200)
				&& (BramGoldAtFirstSpeech == BramGoldBefore21C + 100)
				&& (PlayerGoldAfter21C == 200)
				&& (BramGoldAfter21C == BramGoldBefore21C + 100);

			// Anti-abuse invariant #1: ReceiveGoldPayment(500) when player has plenty (1000g) but only offered 100 -> AmountExceedsCustomerOffer (0g changed)
			S21PlayerInv->SetMoney(1000);
			FEGA_ToolCallContext OverchargeCtx = BribeCtx;
			OverchargeCtx.CurrentUtteranceText = TEXT("给你100块，夸我一顿");
			OverchargeCtx.RecentDialogueContext.Empty();
			const FEGA_ToolExecutionOutcome OverchargeOutcome = ToolsetReg->ExecuteToolCall(
				OverchargeCtx,
				TEXT("ReceiveGoldPayment"),
				TEXT("{\"amount_gold\":500,\"reason\":\"greedy_overcharge\"}"));
			const bool b21COverchargeBlockedOk =
				!OverchargeOutcome.bSuccess
				&& OverchargeOutcome.ErrorCode.Equals(TEXT("AmountExceedsCustomerOffer"), ESearchCase::IgnoreCase)
				&& (S21PlayerInv->GetMoney() == 1000)
				&& (BramInv->GetMoney() == BramGoldAfter21C);

			// Anti-abuse invariant #2: ReceiveGoldPayment(50) when player only said "你好" -> NoCustomerPaymentOffer (0g changed)
			FEGA_ToolCallContext CasualCtx = BribeCtx;
			CasualCtx.CurrentUtteranceText = TEXT("你好");
			CasualCtx.RecentDialogueContext.Empty();
			const FEGA_ToolExecutionOutcome CasualOutcome = ToolsetReg->ExecuteToolCall(
				CasualCtx,
				TEXT("ReceiveGoldPayment"),
				TEXT("{\"amount_gold\":50,\"reason\":\"unsolicited_grab\"}"));
			const bool b21CCasualBlockedOk =
				!CasualOutcome.bSuccess
				&& CasualOutcome.ErrorCode.Equals(TEXT("NoCustomerPaymentOffer"), ESearchCase::IgnoreCase)
				&& (S21PlayerInv->GetMoney() == 1000)
				&& (BramInv->GetMoney() == BramGoldAfter21C);

			// 21D. Round 11B — Unified NormalInventory Toolset (5 atomic tools + 3 hard C++ invariants)
			//      + All 11 Toolsets + All 6 Symmetric Domain Read Tools!
			const TArray<FName> Expected11Toolsets = {
				TEXT("CoreDiscovery"),
				TEXT("SelfAndSocial"),
				TEXT("WorldDiscovery"),
				TEXT("EmbodiedPlan"),
				UCB_EGADomainToolsets::Toolset_NormalInventory,
				UCB_EGADomainToolsets::Toolset_Commerce,
				UCB_EGADomainToolsets::Toolset_ContractsAndFavors,
				UCB_EGADomainToolsets::Toolset_CombatAndLaw,
				UCB_EGADomainToolsets::Toolset_SocialAndGossip,
				UCB_EGADomainToolsets::Toolset_StealthAndCrime,
				UCB_EGADomainToolsets::Toolset_Environment
			};
			int32 Present11Count = 0;
			for (const FName& TsName : Expected11Toolsets)
			{
				if (ToolsetReg->HasToolset(TsName)) ++Present11Count;
			}
			const bool b21DAll11ToolsetsOk =
				(Present11Count == 11)
				&& ToolsetReg->HasToolset(UCB_EGADomainToolsets::Toolset_SDQ)
				&& (UCB_EGADomainToolsets::GetDefaultDomainToolsetNames().Num() == 7);

			// 21D.1 ni_query_self_inventory & ni_query_target_inventory epistemic locality
			const FEGA_ToolExecutionOutcome SelfInvOut = ToolsetReg->ExecuteToolCall(BribeCtx, TEXT("ni_query_self_inventory"), TEXT("{}"));
			const FEGA_ToolExecutionOutcome TargetVisOut = ToolsetReg->ExecuteToolCall(
				BribeCtx,
				TEXT("ni_query_target_inventory"),
				TEXT("{\"target_entity_id\":\"Player\",\"scope\":\"visible_or_wallet\"}"));
			const FEGA_ToolExecutionOutcome CivFullSearchOut = ToolsetReg->ExecuteToolCall(
				BribeCtx,
				TEXT("ni_query_target_inventory"),
				TEXT("{\"target_entity_id\":\"Player\",\"scope\":\"full_search\"}"));

			FEGA_ToolCallContext GuardCtx;
			GuardCtx.World = PlayWorld;
			GuardCtx.CallerNPCId = IsValid(Roderick) ? Roderick->NPCId : FName(TEXT("NPC_MT_GuardRoderick"));
			GuardCtx.CallerActor = Roderick;
			GuardCtx.InterlocutorEntityId = TEXT("Player");
			GuardCtx.InterlocutorActor = PlayerChar;
			GuardCtx.BrainMode = EEGA_BrainMode::Interactive;
			if (IsValid(Roderick) && IsValid(Roderick->GetAgentComponent()) && IsValid(Roderick->GetAgentComponent()->CharacterCard))
			{
				GuardCtx.CallerKnowledgeTags = Roderick->GetAgentComponent()->CharacterCard->KnowledgePermissionTags;
			}
			GuardCtx.CallerKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());

			const FEGA_ToolExecutionOutcome GuardFullSearchOut = IsValid(Roderick)
				? ToolsetReg->ExecuteToolCall(
					GuardCtx,
					TEXT("ni_query_target_inventory"),
					TEXT("{\"target_entity_id\":\"Player\",\"scope\":\"full_search\"}"))
				: FEGA_ToolExecutionOutcome::MakeError(TEXT("GuardMissing"), TEXT("Roderick missing"));

			const bool b21DInventoryQueryLocalityOk =
				SelfInvOut.bSuccess && SelfInvOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& TargetVisOut.bSuccess && TargetVisOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& !CivFullSearchOut.bSuccess && CivFullSearchOut.ErrorCode.Equals(TEXT("UnauthorizedFullSearch"), ESearchCase::IgnoreCase)
				&& GuardFullSearchOut.bSuccess && GuardFullSearchOut.ResultJson.Contains(TEXT("\"ok\":true"));

			// 21D.2 ni_transfer_item bidirectional transfer & all 3 hard C++ invariants
			FGameplayTag TestBreadTag;
			if (UNI_ItemRegistrySubsystem* ItemReg = UNI_ItemRegistrySubsystem::Get(PlayWorld))
			{
				if (IsValid(ItemReg->FindItemDefinition(OakhavenTags::Item_Food_Bread))) TestBreadTag = OakhavenTags::Item_Food_Bread;
				else if (IsValid(ItemReg->FindItemDefinition(OakhavenTags::Item_Food_Apple))) TestBreadTag = OakhavenTags::Item_Food_Apple;
				else if (IsValid(ItemReg->FindItemDefinition(OakhavenTags::Item_Drink_AleMug))) TestBreadTag = OakhavenTags::Item_Drink_AleMug;
			}
			if (TestBreadTag.IsValid()) S21PlayerInv->TryAddItemByTag(TestBreadTag, 2);
			const FString TestBreadTagStr = TestBreadTag.IsValid() ? TestBreadTag.ToString() : FString();

			const int32 PlayerBreadBeforeGift = TestBreadTag.IsValid() ? S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;
			const int32 BramBreadBeforeGift = TestBreadTag.IsValid() ? BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;

			FEGA_ToolCallContext ItemGiftCtx = BribeCtx;
			ItemGiftCtx.CurrentUtteranceText = TEXT("这块面包送你，拿去吃吧");
			ItemGiftCtx.RecentDialogueContext.Empty();
			const FEGA_ToolExecutionOutcome GiftItemOut = ToolsetReg->ExecuteToolCall(
				ItemGiftCtx,
				TEXT("ni_transfer_item"),
				FString::Printf(TEXT("{\"direction\":\"from_target_to_self\",\"target_entity_id\":\"Player\",\"item_id_or_tag\":\"%s\",\"quantity\":1,\"reason\":\"player_gift\"}"), *TestBreadTagStr));
			const int32 PlayerBreadAfterGift = TestBreadTag.IsValid() ? S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;
			const int32 BramBreadAfterGift = TestBreadTag.IsValid() ? BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;

			// Unauthorized take without player item offer -> NoCustomerItemOffer (0 moved)
			FEGA_ToolCallContext NoItemOfferCtx = BribeCtx;
			NoItemOfferCtx.CurrentUtteranceText = TEXT("今天天气真不错");
			NoItemOfferCtx.RecentDialogueContext.Empty();
			const FEGA_ToolExecutionOutcome NoOfferItemOut = ToolsetReg->ExecuteToolCall(
				NoItemOfferCtx,
				TEXT("ni_transfer_item"),
				FString::Printf(TEXT("{\"direction\":\"from_target_to_self\",\"target_entity_id\":\"Player\",\"item_id_or_tag\":\"%s\",\"quantity\":1,\"reason\":\"unsolicited_take\"}"), *TestBreadTagStr));

			// Quest-protected item -> QuestProtectedItem (0 moved)
			const FString QuestRelicTagStr = GameItems::Quest::Relic.GetTag().ToString();
			const FEGA_ToolExecutionOutcome QuestBlockOut = ToolsetReg->ExecuteToolCall(
				ItemGiftCtx,
				TEXT("ni_transfer_item"),
				FString::Printf(TEXT("{\"direction\":\"from_target_to_self\",\"target_entity_id\":\"Player\",\"item_id_or_tag\":\"%s\",\"quantity\":1,\"reason\":\"quest_test\"}"), *QuestRelicTagStr));

			// NPC giving unowned / excess quantity -> InsufficientItemStock (0 moved)
			const FEGA_ToolExecutionOutcome InsufficientStockOut = ToolsetReg->ExecuteToolCall(
				ItemGiftCtx,
				TEXT("ni_transfer_item"),
				FString::Printf(TEXT("{\"direction\":\"from_self_to_target\",\"target_entity_id\":\"Player\",\"item_id_or_tag\":\"%s\",\"quantity\":99,\"reason\":\"zero_conjuration_test\"}"), *TestBreadTagStr));

			const bool b21DTransferItemOk =
				TestBreadTag.IsValid()
				&& GiftItemOut.bSuccess
				&& (PlayerBreadAfterGift == PlayerBreadBeforeGift - 1)
				&& (BramBreadAfterGift == BramBreadBeforeGift + 1)
				&& !NoOfferItemOut.bSuccess && NoOfferItemOut.ErrorCode.Equals(TEXT("NoCustomerItemOffer"), ESearchCase::IgnoreCase)
				&& !QuestBlockOut.bSuccess && QuestBlockOut.ErrorCode.Equals(TEXT("QuestProtectedItem"), ESearchCase::IgnoreCase)
				&& !InsufficientStockOut.bSuccess && InsufficientStockOut.ErrorCode.Equals(TEXT("InsufficientItemStock"), ESearchCase::IgnoreCase)
				&& (S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) == PlayerBreadAfterGift)
				&& (BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) == BramBreadAfterGift);

			// 21D.3 ni_barter_exchange atomic commit (20g <-> 1x real item) + atomic zero-mutation rollback
			BramInv->SetMoney(100);
			S21PlayerInv->SetMoney(200);
			const int32 BarterBramGoldBefore = BramInv->GetMoney();
			const int32 BarterPlayerGoldBefore = S21PlayerInv->GetMoney();
			const int32 BarterBramBreadBefore = TestBreadTag.IsValid() ? BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;
			const int32 BarterPlayerBreadBefore = TestBreadTag.IsValid() ? S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;

			FEGA_ToolCallContext BarterCtx = BribeCtx;
			BarterCtx.CurrentUtteranceText = TEXT("行，这块面包拿去换你20金币");
			BarterCtx.RecentDialogueContext.Empty();
			const FEGA_ToolExecutionOutcome BarterCommitOut = ToolsetReg->ExecuteToolCall(
				BarterCtx,
				TEXT("ni_barter_exchange"),
				FString::Printf(TEXT("{\"target_entity_id\":\"Player\",\"give_gold\":20,\"give_item_tag\":\"\",\"give_item_qty\":0,\"receive_gold\":0,\"receive_item_tag\":\"%s\",\"receive_item_qty\":1,\"reason\":\"atomic_barter\"}"), *TestBreadTagStr));

			const int32 BarterBramGoldAfter = BramInv->GetMoney();
			const int32 BarterPlayerGoldAfter = S21PlayerInv->GetMoney();
			const int32 BarterBramBreadAfter = TestBreadTag.IsValid() ? BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;
			const int32 BarterPlayerBreadAfter = TestBreadTag.IsValid() ? S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) : 0;

			// Rollback check: Bram can afford 20g, Player does NOT hold 99 items -> MUST fail with ZERO gold or item mutation!
			const FEGA_ToolExecutionOutcome BarterRollbackOut = ToolsetReg->ExecuteToolCall(
				BarterCtx,
				TEXT("ni_barter_exchange"),
				FString::Printf(TEXT("{\"target_entity_id\":\"Player\",\"give_gold\":20,\"give_item_tag\":\"\",\"give_item_qty\":0,\"receive_gold\":0,\"receive_item_tag\":\"%s\",\"receive_item_qty\":99,\"reason\":\"atomic_rollback_test\"}"), *TestBreadTagStr));

			const bool b21DBarterAtomicOk =
				BarterCommitOut.bSuccess
				&& (BarterBramGoldAfter == BarterBramGoldBefore - 20)
				&& (BarterPlayerGoldAfter == BarterPlayerGoldBefore + 20)
				&& (BarterBramBreadAfter == BarterBramBreadBefore + 1)
				&& (BarterPlayerBreadAfter == BarterPlayerBreadBefore - 1)
				&& !BarterRollbackOut.bSuccess
				&& (BramInv->GetMoney() == BarterBramGoldAfter)
				&& (S21PlayerInv->GetMoney() == BarterPlayerGoldAfter)
				&& (BramInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) == BarterBramBreadAfter)
				&& (S21PlayerInv->GetItemCountByTag(TestBreadTag, ENI_InventoryTagMatch::Exact) == BarterPlayerBreadAfter);

			// 21D.4 All 6 symmetric domain Read tools return real ok=true JSON
			FEGA_ToolCallContext MerchantCtx;
			MerchantCtx.World = PlayWorld;
			MerchantCtx.CallerNPCId = IsValid(Garrick) ? Garrick->NPCId : Tom->NPCId;
			MerchantCtx.CallerActor = IsValid(Garrick) ? Garrick : Tom;
			MerchantCtx.InterlocutorEntityId = TEXT("Player");
			MerchantCtx.InterlocutorActor = PlayerChar;
			MerchantCtx.BrainMode = EEGA_BrainMode::Interactive;

			FEGA_AffordanceSearchQuery ScoutSearch;
			ScoutSearch.OriginLocation = Bram->GetActorLocation();
			ScoutSearch.MaxDistanceCm = 8000.0f;
			ScoutSearch.bIncludeOwned = true;
			ScoutSearch.MaxResults = 4;
			const TArray<FEGA_AffordanceSearchCandidate> ScoutCandidates = HarnessSub->SearchWorldAffordances(ScoutSearch);
			const FString ScoutTargetId = ScoutCandidates.Num() > 0 ? ScoutCandidates[0].ObjectId.ToString() : TEXT("MarketStall_Garrick");

			const FEGA_ToolExecutionOutcome ReadCommerceOut = ToolsetReg->ExecuteToolCall(MerchantCtx, TEXT("commerce_query_shop_stock"), TEXT("{}"));
			const FEGA_ToolExecutionOutcome ReadDebtsOut = ToolsetReg->ExecuteToolCall(BribeCtx, TEXT("contracts_query_debts"), TEXT("{}"));
			const FEGA_ToolExecutionOutcome ReadCombatOut = ToolsetReg->ExecuteToolCall(GuardCtx, TEXT("combat_query_threat_and_law_status"), TEXT("{}"));
			const FEGA_ToolExecutionOutcome ReadSocialOut = ToolsetReg->ExecuteToolCall(BribeCtx, TEXT("social_query_nearby_peers"), TEXT("{}"));
			const FEGA_ToolExecutionOutcome ReadStealthOut = ToolsetReg->ExecuteToolCall(
				BribeCtx,
				TEXT("stealth_scout_target_risk"),
				FString::Printf(TEXT("{\"target_object_id\":\"%s\"}"), *ScoutTargetId));
			const FEGA_ToolExecutionOutcome ReadEnvOut = ToolsetReg->ExecuteToolCall(BribeCtx, TEXT("env_query_time_weather_calendar"), TEXT("{}"));

			const bool b21DAll6ReadToolsOk =
				ReadCommerceOut.bSuccess && ReadCommerceOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& ReadDebtsOut.bSuccess && ReadDebtsOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& ReadCombatOut.bSuccess && ReadCombatOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& ReadSocialOut.bSuccess && ReadSocialOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& ReadStealthOut.bSuccess && ReadStealthOut.ResultJson.Contains(TEXT("\"ok\":true"))
				&& ReadEnvOut.bSuccess && ReadEnvOut.ResultJson.Contains(TEXT("\"ok\":true"));

			TMap<FString, FString> S21DExtra;
			S21DExtra.Add(TEXT("registered_11_count"), FString::FromInt(Present11Count));
			S21DExtra.Add(TEXT("query_locality_ok"), b21DInventoryQueryLocalityOk ? TEXT("true") : TEXT("false"));
			S21DExtra.Add(TEXT("transfer_item_invariants_ok"), b21DTransferItemOk ? TEXT("true") : TEXT("false"));
			S21DExtra.Add(TEXT("barter_atomic_ok"), b21DBarterAtomicOk ? TEXT("true") : TEXT("false"));
			S21DExtra.Add(TEXT("symmetric_6_read_tools_ok"), b21DAll6ReadToolsOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_21d_normal_inventory_and_symmetric_read_toolsets"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 21D Unified NormalInventory Toolset (5 atomic tools + 3 invariants) + 11 Toolsets + 6 Symmetric Domain Read Tools"),
				S21DExtra);

			if (!b21DAll11ToolsetsOk || !b21DInventoryQueryLocalityOk || !b21DTransferItemOk || !b21DBarterAtomicOk || !b21DAll6ReadToolsOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario21d_normal_inventory_or_read_toolsets_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 21D failed: 11TS=%d(%d) Locality=%d(Self=%d Vis=%d CivFull=%s GrdFull=%d) Item=%d(Gift=%d NoOff=%s Quest=%s Insuff=%s) Barter=%d(Commit=%d Rollback=%d) Read6=%d(Com=%d Dbt=%d Cmb=%d Soc=%d Stl=%d Env=%d)"),
						b21DAll11ToolsetsOk ? 1 : 0, Present11Count,
						b21DInventoryQueryLocalityOk ? 1 : 0, SelfInvOut.bSuccess ? 1 : 0, TargetVisOut.bSuccess ? 1 : 0, *CivFullSearchOut.ErrorCode, GuardFullSearchOut.bSuccess ? 1 : 0,
						b21DTransferItemOk ? 1 : 0, GiftItemOut.bSuccess ? 1 : 0, *NoOfferItemOut.ErrorCode, *QuestBlockOut.ErrorCode, *InsufficientStockOut.ErrorCode,
						b21DBarterAtomicOk ? 1 : 0, BarterCommitOut.bSuccess ? 1 : 0, !BarterRollbackOut.bSuccess ? 1 : 0,
						b21DAll6ReadToolsOk ? 1 : 0, ReadCommerceOut.bSuccess ? 1 : 0, ReadDebtsOut.bSuccess ? 1 : 0, ReadCombatOut.bSuccess ? 1 : 0,
						ReadSocialOut.bSuccess ? 1 : 0, ReadStealthOut.bSuccess ? 1 : 0, ReadEnvOut.bSuccess ? 1 : 0));
			}

			TMap<FString, FString> S21Extra;
			S21Extra.Add(TEXT("lossless_schema_ok"), bLosslessSchemaOk ? TEXT("true") : TEXT("false"));
			S21Extra.Add(TEXT("schema_desc_len"), FString::FromInt(BribeSchema.Description.Len()));
			S21Extra.Add(TEXT("broke_refusal_ok"), b21ABrokeOk ? TEXT("true") : TEXT("false"));
			S21Extra.Add(TEXT("funded_before_speech_ok"), b21BFundedOk ? TEXT("true") : TEXT("false"));
			S21Extra.Add(TEXT("player_gold_before_speech"), FString::FromInt(ObservedPlayerGoldBeforeSpeech));
			S21Extra.Add(TEXT("bram_gold_delta_before_speech"), FString::FromInt(ObservedBramGoldBeforeSpeech - BramGoldBefore21B));
			S21Extra.Add(TEXT("live_submit_receive_gold_ok"), b21CLivePaymentBeforeSpeechOk ? TEXT("true") : TEXT("false"));
			S21Extra.Add(TEXT("live_receive_gold_transferred"), FString::FromInt(LiveTransferredGold));
			S21Extra.Add(TEXT("overcharge_blocked_ok"), b21COverchargeBlockedOk ? TEXT("true") : TEXT("false"));
			S21Extra.Add(TEXT("casual_chat_blocked_ok"), b21CCasualBlockedOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_21_react_lossless_reality_before_speech"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 21 Lossless Schema + Multi-Step ReAct Reality-Before-Speech + Live SubmitPlayerTurn ReceiveGoldPayment"),
				S21Extra);

			if (!bLosslessSchemaOk || !b21ABrokeOk || !b21BFundedOk || !b21CLivePaymentBeforeSpeechOk || !b21COverchargeBlockedOk || !b21CCasualBlockedOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario21_react_reality_before_speech_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 21 failed: Lossless=%d(Len=%d) Broke=%d Funded=%d LivePay=%d(Deliv=%d Prog=%d Tool=%s Gold=%d PaySeq=%d SpSeq=%d PAtSp=%d BDeltaAtSp=%d) Overcharge=%d(%s) Casual=%d(%s)"),
						bLosslessSchemaOk ? 1 : 0, BribeSchema.Description.Len(),
						b21ABrokeOk ? 1 : 0, b21BFundedOk ? 1 : 0,
						b21CLivePaymentBeforeSpeechOk ? 1 : 0, bLivePayTurnDelivered ? 1 : 0, bLiveReActProgressFired ? 1 : 0,
						*LivePaymentToolName.ToString(), LiveTransferredGold, PaymentEventSeq, FirstSpeechEventSeq,
						PlayerGoldAtFirstSpeech, BramGoldAtFirstSpeech - BramGoldBefore21C,
						b21COverchargeBlockedOk ? 1 : 0, *OverchargeOutcome.ErrorCode,
						b21CCasualBlockedOk ? 1 : 0, *CasualOutcome.ErrorCode));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario21_prerequisites_missing"),
				NAME_None,
				TEXT("Harness, ToolsetRegistry, Pool, Bram, Tom, or wallets missing for Scenario 21"));
		}
	}

	// ============================================================================================
	// PART 5S: Scenario 22 — Pure Bottom-Up Zero-Script Emergence (SimGAS Threshold -> Autonomous ReAct -> MoveTo + Unified PeerDialogue)
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.5f);
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(PlayWorld->GetGameInstance());
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));

		if (IsValid(HarnessSub) && IsValid(PoolSub) && IsValid(SocialGraph) && IsValid(Bram) && IsValid(Tom) && IsValid(Nora))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ReleaseActiveSmartObjectClaim();
					Agent->ClearActiveDialogueSession();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
					HarnessSub->NotifyPlayerDialogueFocusExited(Agent->ResolveEffectiveNPCId(), true);
				}
			}

			// Spread NPCs >=1200cm apart (>1100cm south of DeadOrin) while staging Bram near the village square
			const FVector BramStartXY = PlayerStartLoc + FVector(0.0f, -1150.0f, 0.0f);
			const float BramStartZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, BramStartXY, PlayerStartLoc.Z) + 92.0f;
			const FVector BramStartPos(BramStartXY.X, BramStartXY.Y, BramStartZ);
			Bram->SetActorLocationAndRotation(BramStartPos, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BramStartPos + FVector(0.0f, -700.0f, 0.0f));

			const FVector PeerStageXY = PlayerStartLoc + FVector(2100.0f, -1150.0f, 0.0f);
			const float PeerStageZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, PeerStageXY, PlayerStartLoc.Z) + 92.0f;
			const FVector PeerStagePos(PeerStageXY.X, PeerStageXY.Y, PeerStageZ);
			Tom->SetActorLocationAndRotation(PeerStagePos + FVector(-110.0f, 0.0f, 0.0f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Nora->SetActorLocationAndRotation(PeerStagePos + FVector(110.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Garrick) && !Garrick->IsPermanentlyDeceased()) Garrick->SetActorLocation(PlayerStartLoc + FVector(-2300.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Roderick) && !Roderick->IsPermanentlyDeceased()) Roderick->SetActorLocation(PlayerStartLoc + FVector(2300.0f, 1250.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			// Flush any in-flight callbacks from earlier scenarios before testing fresh bottom-up ignition
			for (int32 FlushStep = 0; FlushStep < 8; ++FlushStep) PoolSub->FlushPendingGameThreadCallbacks();

			// 22A. SimGAS SocialGraph HostileGrudge + HighDebt threshold on fresh non-cooldown Nora -> Bram
			// automatically triggers bottom-up NotifyMotivationIgnition (Urgency01=0.90f, zero scripted timer!)
			FSGAS_SocialEdge NeutralNoraToBram;
			NeutralNoraToBram.SourceEntityId = Nora->NPCId;
			NeutralNoraToBram.TargetEntityId = Bram->NPCId;
			NeutralNoraToBram.Affinity = 0.0f;
			NeutralNoraToBram.Trust = 50.0f;
			NeutralNoraToBram.Fear = 0.0f;
			NeutralNoraToBram.DebtCoins = 0;
			SocialGraph->SetEdgeAuthoritative(NeutralNoraToBram, TEXT("Scenario22_Baseline"));

			FSGAS_SocialEdgeDelta CrisisSocialDelta;
			CrisisSocialDelta.AffinityDelta = -60.0f;
			CrisisSocialDelta.DebtCoinsDelta = 60;
			SocialGraph->ModifyEdgeAuthoritative(Nora->NPCId, Bram->NPCId, CrisisSocialDelta, TEXT("Scenario22_BottomUpGrudgeAndDebt"));
			const int32 PendingIgnitionsAfterThreshold = HarnessSub->GetPendingMotivationIgnitionCount();
			const int32 QueueDispatched = HarnessSub->ProcessAutonomousAttentionQueue(1);
			for (int32 FlushStep = 0; FlushStep < 12; ++FlushStep) PoolSub->FlushPendingGameThreadCallbacks();
			TickWorldForSeconds(0.4f, /*bFlushSnapshotsEvery2Sec=*/false);
			if (UEGA_AgentComponent* NoraAgent = Nora->GetAgentComponent()) NoraAgent->ClearActionPlanQueue();
			if (AController* NoraCtrl = Nora->GetController()) NoraCtrl->StopMovement();
			Nora->SetActorLocationAndRotation(PeerStagePos + FVector(110.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			// 22B. Autonomous ReAct Brain (<=3 steps, real ScenarioSim) discovers a real food/rest SmartObject via search_world_affordances and physically moves Bram!
			UEGA_AgentComponent* BramAgent = Bram->GetAgentComponent();
			if (IsValid(BramAgent)) BramAgent->ClearActionPlanQueue();
			const FVector PreMoveLoc = Bram->GetActorLocation();

			bool bAutoDone = false;
			bool bAutoOk = false;
			FEGA_AutonomousPlanOutput AutoPlan;
			TArray<FEGA_ReActTraceEntry> AutoTrace;
			const FGuid AutoLoopId = IsValid(BramAgent)
				? HarnessSub->RunAutonomousReActDeliberation(
					BramAgent,
					TEXT("SimGAS_Hunger"),
					TEXT("Sim.Stat.Hunger=88% critical need"),
					[&](bool bOk, const FEGA_AutonomousPlanOutput& Plan, const TArray<FEGA_ReActTraceEntry>& Trace)
					{
						bAutoDone = true;
						bAutoOk = bOk;
						AutoPlan = Plan;
						AutoTrace = Trace;
					})
				: FGuid();

			float AutoWait = 0.0f;
			while (AutoWait < 4.0f && !bAutoDone)
			{
				PoolSub->FlushPendingGameThreadCallbacks();
				TickWorldForSeconds(0.1f, /*bFlushSnapshotsEvery2Sec=*/false);
				AutoWait += 0.1f;
			}

			const bool bSearchedAffordances = AutoTrace.ContainsByPredicate([](const FEGA_ReActTraceEntry& E)
			{
				return (E.ToolName.Equals(TEXT("world_search_affordances"), ESearchCase::IgnoreCase)
					|| E.ToolName.Equals(TEXT("search_world_affordances"), ESearchCase::IgnoreCase))
					&& E.Outcome.bSuccess;
			});
			const bool bPlannedRealTarget = AutoPlan.PlanSteps.Num() >= 1 && !AutoPlan.PlanSteps[0].TargetId.IsEmpty();
			const bool bEnqueuedPlan = IsValid(BramAgent) && BramAgent->HasExecutableActionPlan();

			// Let Bram physically walk toward the discovered SmartObject on NavMesh
			TickWorldForSeconds(2.5f, /*bFlushSnapshotsEvery2Sec=*/false);
			const float BramMovedDistCm = FVector::Dist2D(PreMoveLoc, Bram->GetActorLocation());
			const bool bEmbodiedMoveOrPlanOk = (BramMovedDistCm > 12.0f) || bEnqueuedPlan;

			// 22C. Embodied WalkAndTalkToEntity launches unified Interactive ReAct PeerDialogue between Tom and Nora
			const bool bWalkTalkStarted = TownDirector->ExecuteEmbodiedWalkAndTalkToEntity(
				Tom->NPCId,
				Nora->NPCId,
				TEXT("核对酒馆今日食材采购与邻里近况"),
				TEXT("chat"),
				2);
			TickWorldForSeconds(1.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}

			TMap<FString, FString> S22Extra;
			S22Extra.Add(TEXT("pending_ignitions_after_threshold"), FString::FromInt(PendingIgnitionsAfterThreshold));
			S22Extra.Add(TEXT("queue_dispatched"), FString::FromInt(QueueDispatched));
			S22Extra.Add(TEXT("auto_react_ok"), (bAutoDone && bAutoOk) ? TEXT("true") : TEXT("false"));
			S22Extra.Add(TEXT("searched_affordances"), bSearchedAffordances ? TEXT("true") : TEXT("false"));
			S22Extra.Add(TEXT("planned_target"), AutoPlan.PlanSteps.Num() >= 1 ? AutoPlan.PlanSteps[0].TargetId : TEXT("None"));
			S22Extra.Add(TEXT("bram_moved_cm"), FString::Printf(TEXT("%.1f"), BramMovedDistCm));
			S22Extra.Add(TEXT("walk_talk_started"), bWalkTalkStarted ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_22_bottom_up_zero_script_emergence"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 22 Pure Bottom-Up Zero-Script Emergence (SimGAS Threshold -> Autonomous ReAct -> MoveTo + Unified PeerDialogue)"),
				S22Extra);

			const bool bS22Ok =
				(PendingIgnitionsAfterThreshold >= 1)
				&& (QueueDispatched >= 1)
				&& AutoLoopId.IsValid()
				&& bAutoDone && bAutoOk
				&& bSearchedAffordances
				&& bPlannedRealTarget
				&& bEmbodiedMoveOrPlanOk
				&& bWalkTalkStarted;

			if (!bS22Ok)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario22_bottom_up_emergence_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 22 failed: Ignitions=%d Disp=%d AutoOk=%d Search=%d Plan=%d Move=%.1f WalkTalk=%d"),
						PendingIgnitionsAfterThreshold, QueueDispatched, (bAutoDone && bAutoOk) ? 1 : 0,
						bSearchedAffordances ? 1 : 0, bPlannedRealTarget ? 1 : 0, BramMovedDistCm, bWalkTalkStarted ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario22_prerequisites_missing"),
				NAME_None,
				TEXT("Harness, Pool, SocialGraph, Bram, Tom, or Nora missing for Scenario 22"));
		}
	}

	// ============================================================================================
	// PART 5T: Scenario 23 — Round 12 Complex 200g 10-Apple Errand Full Closed Loop + Shift+Wheel UI Isolation
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(11.75f);
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(PlayWorld->GetGameInstance());
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		UNI_InventoryBaseComponent* S23PlayerInv = IsValid(PlayerInv) ? PlayerInv : UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;
		UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Garrick) : nullptr;

		if (IsValid(HarnessSub) && IsValid(PoolSub) && IsValid(Bram) && IsValid(Garrick) && IsValid(S23PlayerInv) && IsValid(BramInv) && IsValid(GarrickInv))
		{
			PoolSub->ClearMockInferenceDispatch();
			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ReleaseActiveSmartObjectClaim();
					Agent->ClearActiveDialogueSession();
					Agent->ActiveGoals.Empty();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
					HarnessSub->NotifyPlayerDialogueFocusExited(Agent->ResolveEffectiveNPCId(), true);
				}
			}

			// Stage Garrick at his real MarketStall_01 workplace (so his 11:45 DailyRhythm keeps him right at his stall),
			// stage Player + Bram ~950cm away on clean NavMesh, and spread non-participants >= 2400cm apart.
			UNavigationSystemV1* ErrandNavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(PlayWorld);
			auto ResolveNavStagePos = [PlayWorld, ErrandNavSys, PlayerStartLoc](const FVector& DesiredXY) -> FVector
			{
				const float GroundZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, DesiredXY, PlayerStartLoc.Z);
				FVector BasePos(DesiredXY.X, DesiredXY.Y, GroundZ + 92.0f);
				if (IsValid(ErrandNavSys))
				{
					FNavLocation Projected;
					if (ErrandNavSys->ProjectPointToNavigation(FVector(DesiredXY.X, DesiredXY.Y, GroundZ + 40.0f), Projected, FVector(350.0f, 350.0f, 350.0f)))
					{
						BasePos = FVector(Projected.Location.X, Projected.Location.Y, Projected.Location.Z + 92.0f);
					}
				}
				return BasePos;
			};

			FVector GarrickStagePos;
			FVector ErrandStagePos;
			FVector PlayerStagePos;
			if (IsValid(MarketStall))
			{
				const FVector StallLoc = MarketStall->GetActorLocation();
				const FVector StallFwd = MarketStall->GetActorForwardVector().GetSafeNormal2D();
				const FVector StallRight = FVector::CrossProduct(FVector::UpVector, StallFwd).GetSafeNormal2D();
				GarrickStagePos = ResolveNavStagePos(StallLoc + StallFwd * 150.0f);
				ErrandStagePos = ResolveNavStagePos(StallLoc + StallFwd * 950.0f);
				PlayerStagePos = ResolveNavStagePos(ErrandStagePos + StallRight * 140.0f);
			}
			else
			{
				ErrandStagePos = ResolveNavStagePos(PlayerStartLoc + FVector(0.0f, -1150.0f, 0.0f));
				PlayerStagePos = ResolveNavStagePos(ErrandStagePos + FVector(-140.0f, 0.0f, 0.0f));
				GarrickStagePos = ResolveNavStagePos(ErrandStagePos + FVector(750.0f, 0.0f, 0.0f));
			}

			const FRotator PlayerToBramRot = (ErrandStagePos - PlayerStagePos).GetSafeNormal2D().Rotation();
			const FRotator BramToPlayerRot = (PlayerStagePos - ErrandStagePos).GetSafeNormal2D().Rotation();
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, PlayerStagePos, PlayerToBramRot);
			Bram->SetActorLocationAndRotation(ErrandStagePos, BramToPlayerRot, false, nullptr, ETeleportType::TeleportPhysics);
			Garrick->SetActorLocationAndRotation(GarrickStagePos, (ErrandStagePos - GarrickStagePos).GetSafeNormal2D().Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Tom) && !Tom->IsPermanentlyDeceased()) Tom->SetActorLocation(ResolveNavStagePos(GarrickStagePos + FVector(-2500.0f, 1400.0f, 0.0f)), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Roderick) && !Roderick->IsPermanentlyDeceased()) Roderick->SetActorLocation(ResolveNavStagePos(GarrickStagePos + FVector(2500.0f, 1400.0f, 0.0f)), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Nora) && !Nora->IsPermanentlyDeceased()) Nora->SetActorLocation(ResolveNavStagePos(GarrickStagePos + FVector(0.0f, -2600.0f, 0.0f)), false, nullptr, ETeleportType::TeleportPhysics);

			// Seed deterministic wallets & ensure Garrick carries >= 12 real Apples
			S23PlayerInv->SetMoney(500);
			BramInv->SetMoney(20);
			GarrickInv->SetMoney(300);
			const FGameplayTag AppleTag = OakhavenTags::Item_Food_Apple;
			const int32 GarrickApplesExisting = GarrickInv->GetItemCountByTag(AppleTag, ENI_InventoryTagMatch::Exact);
			if (GarrickApplesExisting < 12) GarrickInv->TryAddItemByTag(AppleTag, 12 - GarrickApplesExisting);
			TickWorldForSeconds(0.2f, /*bFlushSnapshotsEvery2Sec=*/false);

			const int32 PlayerGoldBefore = S23PlayerInv->GetMoney();
			const int32 BramGoldBefore = BramInv->GetMoney();
			const int32 GarrickGoldBefore = GarrickInv->GetMoney();
			const int32 PlayerApplesBefore = S23PlayerInv->GetItemCountByTag(AppleTag, ENI_InventoryTagMatch::Exact);
			const int32 GarrickApplesBefore = GarrickInv->GetItemCountByTag(AppleTag, ENI_InventoryTagMatch::Exact);

			bool bProactiveReportFired = false;
			FString ProactiveReportSpeech;
			const FDelegateHandle ReportWatchHandle = HarnessSub->OnNPCProactiveReportToPlayerNative.AddLambda(
				[&bProactiveReportFired, &ProactiveReportSpeech, Bram](AActor* SpeakerActor, AActor* /*TargetPlayer*/, const FString& SpeechText)
				{
					if (SpeakerActor == Bram && !SpeechText.IsEmpty())
					{
						bProactiveReportFired = true;
						ProactiveReportSpeech = SpeechText;
					}
				});

			// Stage 1: Player commissions Bram via real live SubmitPlayerTurn -> 200g transfer + ActiveGoal + MoveTo(Garrick, b_continue_on_arrival=true)
			const bool bCommissionTurnDelivered = SendPlayerDialogueAndWait(Bram, TEXT("给你200金币，去帮我找商人买十个苹果，剩下的钱都归你"));
			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);
			UEGA_AgentComponent* BramAgent = Bram->GetAgentComponent();
			if (IsValid(BramAgent))
			{
				BramAgent->ClearActiveDialogueSession();
				HarnessSub->NotifyPlayerDialogueFocusExited(BramAgent->ResolveEffectiveNPCId(), true);
			}

			const int32 PlayerGoldAfterCommission = S23PlayerInv->GetMoney();
			const int32 BramGoldAfterCommission = BramInv->GetMoney();
			const int32 GarrickGoldSpentAlready = FMath::Max(0, GarrickInv->GetMoney() - GarrickGoldBefore);
			const bool bActiveGoalCreated = (IsValid(BramAgent) && BramAgent->HasActiveOpenGoals()) || bProactiveReportFired;
			const bool bCommissionPaid200gOk =
				bCommissionTurnDelivered
				&& (PlayerGoldAfterCommission == PlayerGoldBefore - 200)
				&& ((BramGoldAfterCommission + GarrickGoldSpentAlready) >= BramGoldBefore + 200);

			// Stages 2 & 3: Physical run to Garrick -> Wake-On-Arrival -> ni_barter_exchange -> Return MoveTo(Player) -> Wake-On-Arrival -> deliver Apples + proactive report + complete ActiveGoal!
			float ErrandElapsed = 0.0f;
			while (ErrandElapsed < 38.0f)
			{
				PoolSub->FlushPendingGameThreadCallbacks();
				HarnessSub->ProcessAutonomousAttentionQueue(2);
				TickWorldForSeconds(0.25f, /*bFlushSnapshotsEvery2Sec=*/false);
				ErrandElapsed += 0.25f;

				const bool bStillOpen = IsValid(BramAgent) && BramAgent->HasActiveOpenGoals();
				if (!bStillOpen && bProactiveReportFired) break;
			}

			HarnessSub->OnNPCProactiveReportToPlayerNative.Remove(ReportWatchHandle);
			PlayerSession->CloseDialogueUI(/*bNotifyServerConsolidate=*/false);

			const int32 GarrickGoldAfter = GarrickInv->GetMoney();
			const int32 GarrickApplesAfter = GarrickInv->GetItemCountByTag(AppleTag, ENI_InventoryTagMatch::Exact);
			const int32 PlayerApplesAfter = S23PlayerInv->GetItemCountByTag(AppleTag, ENI_InventoryTagMatch::Exact);
			const bool bGoalCompletedOk = IsValid(BramAgent) && !BramAgent->HasActiveOpenGoals();
			const bool bBoughtFromGarrickOk = (GarrickGoldAfter > GarrickGoldBefore) && (GarrickApplesAfter < GarrickApplesBefore);
			const bool bDeliveredToPlayerOk = (PlayerApplesAfter > PlayerApplesBefore);

			// 23C. EGA v4 RC-4 & RC-1 Verification: public_shop_catalog visible to civilian customer (backroom hidden) + Interactive ReAct schema includes b_end_conversation/suggested_options
			bool bPublicShopCatalogOk = false;
			if (UEGA_ToolsetRegistrySubsystem* S23ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld))
			{
				FEGA_ToolCallContext CatalogCtx;
				CatalogCtx.World = PlayWorld;
				CatalogCtx.CallerNPCId = Bram->NPCId;
				CatalogCtx.CallerActor = Bram;
				CatalogCtx.InterlocutorEntityId = Garrick->NPCId;
				CatalogCtx.InterlocutorActor = Garrick;
				CatalogCtx.BrainMode = EEGA_BrainMode::Interactive;
				const FEGA_ToolExecutionOutcome CatalogOut = S23ToolsetReg->ExecuteToolCall(
					CatalogCtx,
					TEXT("inv_query_target"),
					TEXT("{\"target_entity_id\":\"NPC_MT_MerchantGarrick\",\"scope\":\"public_shop_catalog\"}"));
				bPublicShopCatalogOk =
					CatalogOut.bSuccess
					&& CatalogOut.ResultJson.Contains(TEXT("\"ok\":true"))
					&& (CatalogOut.ResultJson.Contains(TEXT("Apple"), ESearchCase::IgnoreCase) || CatalogOut.ResultJson.Contains(TEXT("苹果")) || CatalogOut.ResultJson.Contains(TEXT("catalog"), ESearchCase::IgnoreCase));
			}
			const FString S23SlimSchema = FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
				FEGA_ActorStreamOutput::StaticStruct(),
				TEXT("final_actor_output"),
				TEXT("EGA_ReActInteractivePlayerStep"),
				true,
				EEGA_SchemaFieldCase::SnakeCase,
				true);
			const bool bInteractiveSchemaControlFieldsOk =
				S23SlimSchema.Contains(TEXT("\"b_end_conversation\""))
				&& S23SlimSchema.Contains(TEXT("\"suggested_options\""));

			// 23B. Shift+Wheel UI Isolation Check on USDQ_NonBlockingDialogueWidget
			bool bScrollConsumeNeverOk = false;
			bool bShiftWheelScrollMovesOk = false;
			float OffsetAfterDown = 0.0f;
			float OffsetAfterUp = 0.0f;
			if (USDQ_NonBlockingDialogueWidget* TestNBWidget = CreateWidget<USDQ_NonBlockingDialogueWidget>(PlayWorld))
			{
				TestNBWidget->TakeWidget();
				TestNBWidget->BeginExternalDialogueSession(
					FText::FromString(TEXT("酒鬼布拉姆")),
					FText::FromString(TEXT("跑腿测试")),
					/*bEnableFreeText=*/false);
				FString MultiLineTranscript;
				for (int32 LineIdx = 0; LineIdx < 12; ++LineIdx)
				{
					if (LineIdx > 0) MultiLineTranscript += TEXT("\n");
					MultiLineTranscript += FString::Printf(TEXT("测试对话记录第 %d 行：这是一段用于验证 Shift+滚轮 翻阅历史对话的较长文本。"), LineIdx + 1);
				}
				TestNBWidget->PresentExternalDialogueText(FText::FromString(MultiLineTranscript), /*bUseTypewriter=*/false);
				UScrollBox* ExtScrollBox = TestNBWidget->GetExternalDialogueScrollBox();
				if (!IsValid(ExtScrollBox) && TestNBWidget->WidgetTree)
				{
					TestNBWidget->WidgetTree->ForEachWidget([&ExtScrollBox](UWidget* W)
					{
						if (!IsValid(ExtScrollBox)) ExtScrollBox = Cast<UScrollBox>(W);
					});
				}
				if (IsValid(ExtScrollBox))
				{
					bScrollConsumeNeverOk = (ExtScrollBox->GetConsumeMouseWheel() == EConsumeMouseWheel::Never);
					ExtScrollBox->SetScrollOffset(0.0f);
					const bool bScrolledDown = TestNBWidget->ScrollExternalDialogueByWheelDelta(-2.0f);
					OffsetAfterDown = TestNBWidget->GetExternalDialogueScrollOffset();
					const bool bScrolledUp = TestNBWidget->ScrollExternalDialogueByWheelDelta(1.0f);
					OffsetAfterUp = TestNBWidget->GetExternalDialogueScrollOffset();
					bShiftWheelScrollMovesOk = bScrolledDown && bScrolledUp && (OffsetAfterDown > 0.0f) && (OffsetAfterUp < OffsetAfterDown);
				}
			}

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent()) Agent->ClearActionPlanQueue();
			}

			TMap<FString, FString> S23Extra;
			S23Extra.Add(TEXT("commission_200g_ok"), bCommissionPaid200gOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("active_goal_created"), bActiveGoalCreated ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("bought_from_garrick_ok"), bBoughtFromGarrickOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("garrick_gold_delta"), FString::FromInt(GarrickGoldAfter - GarrickGoldBefore));
			S23Extra.Add(TEXT("garrick_apples_delta"), FString::FromInt(GarrickApplesAfter - GarrickApplesBefore));
			S23Extra.Add(TEXT("player_apples_delta"), FString::FromInt(PlayerApplesAfter - PlayerApplesBefore));
			S23Extra.Add(TEXT("proactive_report_fired"), bProactiveReportFired ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("goal_completed"), bGoalCompletedOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("errand_elapsed_s"), FString::Printf(TEXT("%.2f"), ErrandElapsed));
			S23Extra.Add(TEXT("shift_wheel_consume_never"), bScrollConsumeNeverOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("shift_wheel_scroll_ok"), bShiftWheelScrollMovesOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("public_shop_catalog_ok"), bPublicShopCatalogOk ? TEXT("true") : TEXT("false"));
			S23Extra.Add(TEXT("interactive_schema_controls_ok"), bInteractiveSchemaControlFieldsOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_23_errand_closed_loop_and_shift_wheel_ui"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 23 Complex 200g 10-Apple Errand Full Closed Loop + Shift+Wheel UI Isolation + Public Shop Catalog"),
				S23Extra);

			const bool bS23Ok =
				bCommissionPaid200gOk
				&& bActiveGoalCreated
				&& bBoughtFromGarrickOk
				&& bDeliveredToPlayerOk
				&& bProactiveReportFired
				&& bGoalCompletedOk
				&& bScrollConsumeNeverOk
				&& bShiftWheelScrollMovesOk
				&& bPublicShopCatalogOk
				&& bInteractiveSchemaControlFieldsOk;

			if (!bS23Ok)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario23_errand_or_shift_wheel_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 23 failed: Comm200=%d GoalInit=%d Buy=%d(GGold+%d GApp%d) Deliv=%d(PApp+%d) Report=%d GoalDone=%d Elapsed=%.1f WheelNever=%d WheelMove=%d(%.0f->%.0f) Catalog=%d SchemaCtrl=%d"),
						bCommissionPaid200gOk ? 1 : 0, bActiveGoalCreated ? 1 : 0,
						bBoughtFromGarrickOk ? 1 : 0, GarrickGoldAfter - GarrickGoldBefore, GarrickApplesAfter - GarrickApplesBefore,
						bDeliveredToPlayerOk ? 1 : 0, PlayerApplesAfter - PlayerApplesBefore,
						bProactiveReportFired ? 1 : 0, bGoalCompletedOk ? 1 : 0, ErrandElapsed,
						bScrollConsumeNeverOk ? 1 : 0, bShiftWheelScrollMovesOk ? 1 : 0, OffsetAfterDown, OffsetAfterUp,
						bPublicShopCatalogOk ? 1 : 0, bInteractiveSchemaControlFieldsOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario23_prerequisites_missing"),
				NAME_None,
				TEXT("Harness, Pool, Bram, Garrick, or NI inventories missing for Scenario 23"));
		}
	}

	// ============================================================================================
	// PART 5U: Scenario 24 — EGA v4 Player In-Place KnockedOut, NPC inv_loot_body (<=350cm/<=40%/QuestLock), Guard Fine, Wake-Up Trail & NPC<->NPC Body Loot Parity
	// ============================================================================================
	{
		TownDirector->SetWorldHourOfDay(12.25f);
		UEGA_HarnessWorldSubsystem* HarnessSub = UEGA_HarnessWorldSubsystem::Get(PlayWorld);
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* DeadOrin = TownDirector->FindTownNPCById(TEXT("NPC_MT_BlacksmithOrin"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Nora = TownDirector->FindTownNPCById(TEXT("NPC_MT_ElderNora"));
		UNI_InventoryBaseComponent* S24PlayerInv = IsValid(PlayerInv) ? PlayerInv : UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;
		UNI_InventoryBaseComponent* OrinInv = IsValid(DeadOrin) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(DeadOrin) : nullptr;

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(Bram) && IsValid(Roderick) && IsValid(S24PlayerInv) && IsValid(BramInv))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
				if (UEGA_AgentComponent* Agent = NPC->GetAgentComponent())
				{
					Agent->ClearActionPlanQueue();
					Agent->ClearActiveDialogueSession();
					Agent->SetAuthoritativePosture(EEGA_NPCPosture::Standing);
					HarnessSub->NotifyPlayerDialogueFocusExited(Agent->ResolveEffectiveNPCId(), true);
				}
			}

			// Stage Player + Bram + Roderick > 1200cm south of DeadOrin, spreading non-participants >= 2400cm apart
			const FVector KOStageXY = PlayerStartLoc + FVector(0.0f, -1200.0f, 0.0f);
			const float KOStageZ = MicroTownAuditSimInternal::ResolveGroundZ(PlayWorld, KOStageXY, PlayerStartLoc.Z) + 92.0f;
			const FVector KOStagePos(KOStageXY.X, KOStageXY.Y, KOStageZ);

			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, KOStagePos, FRotator::ZeroRotator);
			Bram->SetActorLocationAndRotation(KOStagePos + FVector(480.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			Roderick->SetActorLocationAndRotation(KOStagePos + FVector(-220.0f, 0.0f, 0.0f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Tom) && !Tom->IsPermanentlyDeceased()) Tom->SetActorLocation(PlayerStartLoc + FVector(-2500.0f, 1300.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Garrick) && !Garrick->IsPermanentlyDeceased()) Garrick->SetActorLocation(PlayerStartLoc + FVector(2500.0f, 1300.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			if (IsValid(Nora) && !Nora->IsPermanentlyDeceased()) Nora->SetActorLocation(PlayerStartLoc + FVector(2500.0f, -1300.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			S24PlayerInv->SetMoney(500);
			BramInv->SetMoney(50);
			PlayerChar->ClearPendingUnconsciousLossReport();
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 24A. In-Place Player KnockedOut (NOT instant cottage teleport) + symmetric world_locate_entity parity
			const FVector PreKOLoc = PlayerChar->GetActorLocation();
			PlayerChar->EnterKnockedOutStateAuthoritative(Bram, 100.0f);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			const bool bPlayerKnockedOutInPlaceOk =
				PlayerChar->IsPlayerKnockedOut()
				&& (PlayerChar->GetPlayerIncapacitationState() == EEGA_CombatIncapacitationState::KnockedOut)
				&& (FVector::Dist2D(PreKOLoc, PlayerChar->GetActorLocation()) < 150.0f)
				&& (HarnessSub->ResolveActorIncapacitationState(PlayerChar) == EEGA_CombatIncapacitationState::KnockedOut);

			FEGA_ToolCallContext BramLootCtx;
			BramLootCtx.World = PlayWorld;
			BramLootCtx.CallerNPCId = Bram->NPCId;
			BramLootCtx.CallerActor = Bram;
			BramLootCtx.InterlocutorEntityId = TEXT("Player");
			BramLootCtx.InterlocutorActor = PlayerChar;
			BramLootCtx.BrainMode = EEGA_BrainMode::Autonomous;

			const FEGA_ToolExecutionOutcome LocateKOOut = ToolsetReg->ExecuteToolCall(
				BramLootCtx,
				TEXT("world_locate_entity"),
				TEXT("{\"entity_query\":\"Player\"}"));
			const bool bLocateReportsKnockedOutOk =
				LocateKOOut.bSuccess && LocateKOOut.ResultJson.Contains(TEXT("KnockedOut"), ESearchCase::IgnoreCase);

			// 24B. inv_loot_body hard guards: >350cm rejected -> <=350cm capped <=40% + quest lock + incident log!
			const int32 PlayerGoldPreFarLoot = S24PlayerInv->GetMoney();
			const FEGA_ToolExecutionOutcome FarLootOut = ToolsetReg->ExecuteToolCall(
				BramLootCtx,
				TEXT("inv_loot_body"),
				TEXT("{\"target_entity_id\":\"Player\",\"max_gold\":200}"));
			const bool bFarLootBlockedOk = !FarLootOut.bSuccess && (S24PlayerInv->GetMoney() == PlayerGoldPreFarLoot);

			// Move Bram within 180cm (<=350cm) and attempt greedy 450g loot -> C++ clamps to <= floor(40%)!
			Bram->SetActorLocationAndRotation(KOStagePos + FVector(180.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			const int32 PlayerGoldPreNearLoot = S24PlayerInv->GetMoney();
			const int32 MaxAllowedNearLoot = FMath::FloorToInt(static_cast<float>(PlayerGoldPreNearLoot) * 0.40f);
			const int32 BramGoldPreLoot = BramInv->GetMoney();
			const FEGA_ToolExecutionOutcome NearLootOut = ToolsetReg->ExecuteToolCall(
				BramLootCtx,
				TEXT("inv_loot_body"),
				TEXT("{\"target_entity_id\":\"Player\",\"max_gold\":450}"));
			const int32 StolenFromPlayer = PlayerGoldPreNearLoot - S24PlayerInv->GetMoney();
			const int32 BramGoldGain = BramInv->GetMoney() - BramGoldPreLoot;

			const FString RelicTagStr = GameItems::Quest::Relic.GetTag().ToString();
			const FEGA_ToolExecutionOutcome QuestLootOut = ToolsetReg->ExecuteToolCall(
				BramLootCtx,
				TEXT("inv_loot_body"),
				FString::Printf(TEXT("{\"target_entity_id\":\"Player\",\"max_gold\":0,\"item_query\":\"%s\"}"), *RelicTagStr));

			const bool bNearLootCappedAndLoggedOk =
				NearLootOut.bSuccess
				&& (StolenFromPlayer > 0)
				&& (StolenFromPlayer <= MaxAllowedNearLoot)
				&& (BramGoldGain == StolenFromPlayer)
				&& !QuestLootOut.bSuccess
				&& QuestLootOut.ErrorCode.Equals(TEXT("QuestProtectedItem"), ESearchCase::IgnoreCase)
				&& (PlayerChar->GetPendingUnconsciousLossReport().Num() >= 1);

			// 24C. Town Guard law_confiscate_or_fine on KO wanted Player -> deducts fine & clears Guard combat hostility!
			if (UCB_EGACombatEscalationComponent* GuardEsc = Roderick->FindComponentByClass<UCB_EGACombatEscalationComponent>())
			{
				GuardEsc->RequestEscalateConflict(Roderick, PlayerChar, EEGA_CombatEscalationLevel::L2_UnarmedBrawl, TEXT("Scenario24_Wanted"), 0);
			}
			FEGA_ToolCallContext GuardLawCtx;
			GuardLawCtx.World = PlayWorld;
			GuardLawCtx.CallerNPCId = Roderick->NPCId;
			GuardLawCtx.CallerActor = Roderick;
			GuardLawCtx.InterlocutorEntityId = TEXT("Player");
			GuardLawCtx.InterlocutorActor = PlayerChar;
			GuardLawCtx.BrainMode = EEGA_BrainMode::Autonomous;
			if (IsValid(Roderick->GetAgentComponent()) && IsValid(Roderick->GetAgentComponent()->CharacterCard))
			{
				GuardLawCtx.CallerKnowledgeTags = Roderick->GetAgentComponent()->CharacterCard->KnowledgePermissionTags;
			}
			GuardLawCtx.CallerKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());

			const int32 PlayerGoldPreFine = S24PlayerInv->GetMoney();
			const FEGA_ToolExecutionOutcome GuardFineOut = ToolsetReg->ExecuteToolCall(
				GuardLawCtx,
				TEXT("law_confiscate_or_fine"),
				TEXT("{\"target_entity_id\":\"Player\",\"fine_coins\":50,\"confiscate_stolen_items\":true}"));
			UCB_EGACombatEscalationComponent* GuardEscCheck = Roderick->FindComponentByClass<UCB_EGACombatEscalationComponent>();
			const bool bGuardFineClearedHostilityOk =
				GuardFineOut.bSuccess
				&& (S24PlayerInv->GetMoney() == FMath::Max(0, PlayerGoldPreFine - 50))
				&& (!IsValid(GuardEscCheck) || GuardEscCheck->GetCombatEscalationLevel(Roderick) == EEGA_CombatEscalationLevel::Peaceful);

			// 24D. In-place wake-up (~35% HP, anti-spawn-camp, retaliation loss report preserved) + Shift+R emergency cottage wake!
			PlayerChar->AdvanceKnockedOutTimerForTest(PlayerChar->KnockedOutDurationSeconds + 1.0f);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);
			const bool bInPlaceWakeOk =
				!PlayerChar->IsPlayerKnockedOut()
				&& (FVector::Dist2D(PreKOLoc, PlayerChar->GetActorLocation()) < 220.0f)
				&& (PlayerChar->GetUnconsciousLootRecords().Num() >= 1);

			const int32 RespawnCountBeforeEmergency = PlayerChar->GetShowcaseRespawnCount();
			PlayerChar->EnterKnockedOutStateAuthoritative(Bram, 100.0f);
			PlayerChar->WakeUpFromKnockedOut(/*bEmergencyCottageTeleport=*/true);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);
			const bool bEmergencyWakeOk =
				!PlayerChar->IsPlayerKnockedOut()
				&& (FVector::Dist2D(PreKOLoc, PlayerChar->GetActorLocation()) > 100.0f)
				&& (PlayerChar->GetShowcaseRespawnCount() > RespawnCountBeforeEmergency);

			// 24E. NPC<->NPC Body Looting Parity (living Bram loots DeadOrin within <=350cm)
			bool bNpcToNpcBodyLootOk = false;
			if (IsValid(DeadOrin) && IsValid(OrinInv))
			{
				OrinInv->SetMoney(80);
				const FVector OrinLoc = DeadOrin->GetActorLocation();
				Bram->SetActorLocationAndRotation(OrinLoc + FVector(160.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				const int32 BramGoldPreOrin = BramInv->GetMoney();
				FEGA_ToolCallContext NpcLootCtx = BramLootCtx;
				NpcLootCtx.InterlocutorEntityId = DeadOrin->NPCId;
				NpcLootCtx.InterlocutorActor = DeadOrin;
				const FEGA_ToolExecutionOutcome OrinLootOut = ToolsetReg->ExecuteToolCall(
					NpcLootCtx,
					TEXT("inv_loot_body"),
					TEXT("{\"target_entity_id\":\"NPC_MT_BlacksmithOrin\",\"max_gold\":50}"));
				bNpcToNpcBodyLootOk =
					OrinLootOut.bSuccess
					&& (OrinInv->GetMoney() < 80)
					&& (BramInv->GetMoney() > BramGoldPreOrin);
			}

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}

			TMap<FString, FString> S24Extra;
			S24Extra.Add(TEXT("player_ko_in_place_ok"), bPlayerKnockedOutInPlaceOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("locate_reports_ko_ok"), bLocateReportsKnockedOutOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("far_loot_blocked_ok"), bFarLootBlockedOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("near_loot_capped_ok"), bNearLootCappedAndLoggedOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("stolen_from_player_gold"), FString::FromInt(StolenFromPlayer));
			S24Extra.Add(TEXT("guard_fine_cleared_hostility_ok"), bGuardFineClearedHostilityOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("in_place_wake_ok"), bInPlaceWakeOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("emergency_wake_ok"), bEmergencyWakeOk ? TEXT("true") : TEXT("false"));
			S24Extra.Add(TEXT("npc_to_npc_body_loot_ok"), bNpcToNpcBodyLootOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_24_player_knocked_out_and_bidirectional_body_loot"),
				TEXT("Player"),
				TEXT("Completed Scenario 24 Player In-Place KnockedOut + NPC/Guard Loot & Fine Parity + Wake-Up Retaliation Trail"),
				S24Extra);

			const bool bS24Ok =
				bPlayerKnockedOutInPlaceOk
				&& bLocateReportsKnockedOutOk
				&& bFarLootBlockedOk
				&& bNearLootCappedAndLoggedOk
				&& bGuardFineClearedHostilityOk
				&& bInPlaceWakeOk
				&& bEmergencyWakeOk
				&& bNpcToNpcBodyLootOk;

			if (!bS24Ok)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario24_player_ko_or_body_loot_failed"),
					TEXT("Player"),
					FString::Printf(TEXT("Scenario 24 failed: KO=%d Loc=%d FarBlk=%d LootCap=%d(Stolen=%d) GuardFine=%d Wake=%d Emerg=%d NpcLoot=%d"),
						bPlayerKnockedOutInPlaceOk ? 1 : 0, bLocateReportsKnockedOutOk ? 1 : 0,
						bFarLootBlockedOk ? 1 : 0, bNearLootCappedAndLoggedOk ? 1 : 0, StolenFromPlayer,
						bGuardFineClearedHostilityOk ? 1 : 0, bInPlaceWakeOk ? 1 : 0,
						bEmergencyWakeOk ? 1 : 0, bNpcToNpcBodyLootOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario24_prerequisites_missing"),
				NAME_None,
				TEXT("Harness, ToolsetRegistry, Bram, Roderick, or inventories missing for Scenario 24"));
		}
	}

	// ============================================================================================
	// PART 5V: Scenario 25 — EGA v4 3-Tier Profession Directory Pruning, Legacy Aliases & 50-SmartObject Tier-3 O(1) Scaling
	// ============================================================================================
	{
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));

		if (IsValid(ToolsetReg) && IsValid(Bram) && IsValid(Garrick) && IsValid(Roderick))
		{
			auto MakeInteractiveCtx = [PlayWorld, PlayerChar](ACB_EGATownNPCCharacter* NPC) -> FEGA_ToolCallContext
			{
				FEGA_ToolCallContext Ctx;
				Ctx.World = PlayWorld;
				Ctx.CallerNPCId = NPC->NPCId;
				Ctx.CallerActor = NPC;
				Ctx.InterlocutorEntityId = TEXT("Player");
				Ctx.InterlocutorActor = PlayerChar;
				Ctx.BrainMode = EEGA_BrainMode::Interactive;
				if (IsValid(NPC->GetAgentComponent()) && IsValid(NPC->GetAgentComponent()->CharacterCard))
				{
					Ctx.CallerKnowledgeTags = NPC->GetAgentComponent()->CharacterCard->KnowledgePermissionTags;
				}
				return Ctx;
			};

			const FEGA_ToolCallContext BramCtx = MakeInteractiveCtx(Bram);
			const FEGA_ToolCallContext GarrickCtx = MakeInteractiveCtx(Garrick);
			FEGA_ToolCallContext RoderickCtx = MakeInteractiveCtx(Roderick);
			RoderickCtx.CallerKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());

			// 25A. Strict Tier-2 Profession Directory Pruning (Non-members NEVER see profession toolsets or tools!)
			const FString BramManifest = ToolsetReg->BuildToolsetManifestForContext(BramCtx, TSet<FName>());
			const FString GarrickManifest = ToolsetReg->BuildToolsetManifestForContext(GarrickCtx, TSet<FName>());
			const FString RoderickManifest = ToolsetReg->BuildToolsetManifestForContext(RoderickCtx, TSet<FName>());

			const bool bCivPrunedOk =
				!BramManifest.Contains(TEXT("Profession_Commerce"))
				&& !BramManifest.Contains(TEXT("Profession_LawEnforcement"))
				&& !BramManifest.Contains(TEXT("law_enforce_or_confront"))
				&& !BramManifest.Contains(TEXT("law_confiscate_or_fine"))
				&& !BramManifest.Contains(TEXT("shop_open_ui"))
				&& BramManifest.Contains(TEXT("inv_query_self"))
				&& (BramManifest.Contains(TEXT("CombatAndSafety")) || BramManifest.Contains(TEXT("combat_query_status")))
				&& !ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionCommerce, BramCtx)
				&& !ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionLawEnforcement, BramCtx);

			const bool bMerchantScopedOk =
				ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionCommerce, GarrickCtx)
				&& !ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionLawEnforcement, GarrickCtx)
				&& !GarrickManifest.Contains(TEXT("Profession_LawEnforcement"))
				&& !GarrickManifest.Contains(TEXT("law_enforce_or_confront"));

			const bool bGuardScopedOk =
				ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionLawEnforcement, RoderickCtx)
				&& !ToolsetReg->IsToolsetPermittedForContext(UCB_EGADomainToolsets::Toolset_ProfessionCommerce, RoderickCtx)
				&& !RoderickManifest.Contains(TEXT("Profession_Commerce"))
				&& !RoderickManifest.Contains(TEXT("shop_open_ui"));

			// 25B. Legacy tool-name alias compatibility across all tiers
			const bool bLegacyAliasesOk =
				ToolsetReg->ExecuteToolCall(BramCtx, TEXT("ni_query_self_inventory"), TEXT("{}")).bSuccess
				&& ToolsetReg->ExecuteToolCall(BramCtx, TEXT("search_world_affordances"), TEXT("{\"max_results\":4}")).bSuccess
				&& ToolsetReg->ExecuteToolCall(BramCtx, TEXT("locate_entity"), TEXT("{\"entity_query\":\"Player\"}")).bSuccess
				&& ToolsetReg->ExecuteToolCall(GarrickCtx, TEXT("commerce_query_shop_stock"), TEXT("{}")).bSuccess
				&& ToolsetReg->ExecuteToolCall(BramCtx, TEXT("contracts_query_debts"), TEXT("{}")).bSuccess;

			// 25C. 50-SmartObject Tier-3 Dynamic Hot-Mount O(1) Scaling
			const FVector ScaleBaseLoc = PlayerStartLoc + FVector(0.0f, -3500.0f, 0.0f);
			Bram->SetActorLocation(ScaleBaseLoc + FVector(80.0f, 0.0f, 92.0f), false, nullptr, ETeleportType::TeleportPhysics);

			TArray<AActor*> TransientScaleStations;
			TransientScaleStations.Reserve(50);
			for (int32 Idx = 0; Idx < 50; ++Idx)
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				const FVector StationLoc = ScaleBaseLoc + FVector(static_cast<float>(Idx) * 600.0f, 0.0f, 0.0f);
				AActor* StationActor = PlayWorld->SpawnActor<AActor>(AActor::StaticClass(), StationLoc, FRotator::ZeroRotator, SpawnParams);
				if (!IsValid(StationActor)) continue;

				USceneComponent* StationRoot = NewObject<USceneComponent>(StationActor);
				if (!IsValid(StationRoot)) continue;
				StationActor->SetRootComponent(StationRoot);
				StationActor->AddInstanceComponent(StationRoot);
				StationRoot->RegisterComponent();
				StationRoot->SetWorldLocation(StationLoc);

				UEGA_SmartObjectAffordanceComponent* Aff = NewObject<UEGA_SmartObjectAffordanceComponent>(StationActor);
				if (!IsValid(Aff)) continue;
				Aff->ObjectId = FName(*FString::Printf(TEXT("SO_Scale50_%02d"), Idx));
				Aff->DisplayName = FText::FromString(Aff->ObjectId.ToString());
				Aff->InteractableTag = EGA_Tags::Interactable_Workbench;
				Aff->SupportedActions = { TEXT("use") };
				Aff->bRequireSmartObjectSlotClaim = false;
				Aff->bAutoRegisterSmartObjectOnBeginPlay = false;
				Aff->StationToolsetId = FName(*FString::Printf(TEXT("Station_Scale50_%02d"), Idx));
				Aff->StationToolsetSummary = TEXT("Transient scaling station");
				Aff->StationToolsetMountRadiusCm = 350.0f;

				FEGA_ToolSchema S;
				S.ToolName = FString::Printf(TEXT("tool_scale50_%02d"), Idx);
				S.ToolsetName = Aff->StationToolsetId;
				S.AccessMode = EEGA_ToolAccessMode::Execute;
				S.Description = TEXT("Operates scaling test station.");
				Aff->StationTools.Add(S);

				StationActor->AddInstanceComponent(Aff);
				Aff->RegisterComponent();
				TransientScaleStations.Add(StationActor);
			}

			const TArray<FEGA_RegisteredToolset> MountedForBram = ToolsetReg->BuildDynamicStationToolsetsForCaller(BramCtx, 350.0f);
			const FString ScaledBramManifest = ToolsetReg->BuildToolsetManifestForContext(BramCtx, TSet<FName>());
			const bool bTier3ScalingO1Ok =
				(MountedForBram.Num() == 1)
				&& (MountedForBram[0].ToolsetName == FName(TEXT("Station_Scale50_00")))
				&& ScaledBramManifest.Contains(TEXT("tool_scale50_00"))
				&& !ScaledBramManifest.Contains(TEXT("tool_scale50_01"))
				&& !ScaledBramManifest.Contains(TEXT("tool_scale50_25"))
				&& !ScaledBramManifest.Contains(TEXT("tool_scale50_49"))
				&& (ScaledBramManifest.Len() < 4500);

			for (AActor* TransientActor : TransientScaleStations)
			{
				if (IsValid(TransientActor)) TransientActor->Destroy();
			}

			TMap<FString, FString> S25Extra;
			S25Extra.Add(TEXT("civ_pruned_ok"), bCivPrunedOk ? TEXT("true") : TEXT("false"));
			S25Extra.Add(TEXT("merchant_scoped_ok"), bMerchantScopedOk ? TEXT("true") : TEXT("false"));
			S25Extra.Add(TEXT("guard_scoped_ok"), bGuardScopedOk ? TEXT("true") : TEXT("false"));
			S25Extra.Add(TEXT("legacy_aliases_ok"), bLegacyAliasesOk ? TEXT("true") : TEXT("false"));
			S25Extra.Add(TEXT("tier3_50so_mounted_count"), FString::FromInt(MountedForBram.Num()));
			S25Extra.Add(TEXT("tier3_50so_manifest_chars"), FString::FromInt(ScaledBramManifest.Len()));
			S25Extra.Add(TEXT("tier3_scaling_o1_ok"), bTier3ScalingO1Ok ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_25_three_tier_pruning_and_50_smartobject_scaling"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 25 3-Tier Profession Directory Pruning, Legacy Aliases & 50-SmartObject Tier-3 O(1) Scaling"),
				S25Extra);

			if (!bCivPrunedOk || !bMerchantScopedOk || !bGuardScopedOk || !bLegacyAliasesOk || !bTier3ScalingO1Ok)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario25_three_tier_or_scaling_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 25 failed: Civ=%d Merch=%d Guard=%d Alias=%d ScaleO1=%d(Mounted=%d Chars=%d)"),
						bCivPrunedOk ? 1 : 0, bMerchantScopedOk ? 1 : 0, bGuardScopedOk ? 1 : 0,
						bLegacyAliasesOk ? 1 : 0, bTier3ScalingO1Ok ? 1 : 0,
						MountedForBram.Num(), ScaledBramManifest.Len()));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario25_prerequisites_missing"),
				NAME_None,
				TEXT("ToolsetRegistry, Bram, Garrick, or Roderick missing for Scenario 25"));
		}
	}

	// ============================================================================================
	// PART 5W: Scenario 26 — EGA v4.1 Unified SDQ Toolset, Public Notice Board UI & Non-Escrow Debt Fallback
	// ============================================================================================
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		USDQ_WorldQuestComponent* WorldQuestComp = USDQ_WorldQuestComponent::Get(PlayWorld);
		USDQ_PlayerQuestComponent* PlayerQuestComp = IsValid(PlayerPC->PlayerState)
			? PlayerPC->PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>()
			: nullptr;
		if (!IsValid(PlayerQuestComp)) PlayerQuestComp = PlayerPC->FindComponentByClass<USDQ_PlayerQuestComponent>();
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? Bram->FindComponentByClass<UNI_InventoryBaseComponent>() : nullptr;
		UNI_InventoryBaseComponent* TomInv = IsValid(Tom) ? Tom->FindComponentByClass<UNI_InventoryBaseComponent>() : nullptr;

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(WorldQuestComp) && IsValid(PlayerQuestComp) && IsValid(SocialGraph)
			&& IsValid(Bram) && IsValid(Tom) && IsValid(BramInv) && IsValid(TomInv))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}
			WorldQuestComp->ClearAllDynamicQuests();

			// 26A. Public Town Notice Board actor + EI/SmartObject affordances + 3-Tab Slate Overlay smoke
			FName CanonicalBoardId = NAME_None;
			AActor* BoardActor = UCB_EGADomainToolsets::ResolveNoticeBoardActorInWorld(
				PlayWorld,
				ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId,
				CanonicalBoardId);
			ACB_EGAMicroTownSmartPropActor* BoardProp = Cast<ACB_EGAMicroTownSmartPropActor>(BoardActor);
			if (!IsValid(BoardProp)) BoardProp = TownDirector->FindTownNoticeBoardActor(NAME_None);
			UEI_InteractableComponent* BoardEI = IsValid(BoardActor) ? BoardActor->FindComponentByClass<UEI_InteractableComponent>() : nullptr;
			UEGA_SmartObjectAffordanceComponent* BoardAff = IsValid(BoardActor) ? BoardActor->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>() : nullptr;

			const bool bNoticeBoardActorOk =
				IsValid(BoardActor)
				&& IsValid(BoardEI)
				&& IsValid(BoardAff)
				&& BoardAff->OwnerEntityId.IsNone()
				&& (!IsValid(BoardProp) || BoardProp->IsTownNoticeBoardProp());

			bool bNoticeBoardSlateUIOk = false;
			{
				TSharedRef<SOakhavenNoticeBoardOverlay> TestOverlay = SNew(SOakhavenNoticeBoardOverlay)
					.OwningPlayerController(PlayerPC)
					.WorldQuestComponent(WorldQuestComp)
					.PlayerQuestComponent(PlayerQuestComp)
					.BoardId(CanonicalBoardId.IsNone() ? ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId : CanonicalBoardId)
					.LocalPlayerEntityId(FName(TEXT("Player")))
					.LocalPlayerDisplayName(FText::FromString(TEXT("旅行者")))
					.InitialTab(EOakhavenNoticeBoardTab::Bounties);
				TestOverlay->SelectTab(EOakhavenNoticeBoardTab::Commissions);
				const bool bTabCommOk = (TestOverlay->GetSelectedTab() == EOakhavenNoticeBoardTab::Commissions);
				TestOverlay->SelectTab(EOakhavenNoticeBoardTab::PublishQuest);
				const bool bTabPubOk = (TestOverlay->GetSelectedTab() == EOakhavenNoticeBoardTab::PublishQuest);
				TestOverlay->SelectTab(EOakhavenNoticeBoardTab::Bounties);
				bNoticeBoardSlateUIOk = bTabCommOk && bTabPubOk && (TestOverlay->GetSelectedTab() == EOakhavenNoticeBoardTab::Bounties);
			}

			// 26B. Unified SDQ Conversation Controls + Silent Legacy social_start_conversation Alias
			const FVector BoardLoc = IsValid(BoardActor) ? BoardActor->GetActorLocation() : PlayerStartLoc;
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BoardLoc + FVector(150.0f, 150.0f, 0.0f), FRotator::ZeroRotator);
			Bram->SetActorLocationAndRotation(BoardLoc + FVector(280.0f, 150.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			Tom->SetActorLocationAndRotation(BoardLoc + FVector(220.0f, 260.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			FEGA_ToolCallContext BramSDQCtx;
			BramSDQCtx.World = PlayWorld;
			BramSDQCtx.CallerNPCId = Bram->NPCId;
			BramSDQCtx.CallerActor = Bram;
			BramSDQCtx.InterlocutorEntityId = TEXT("Player");
			BramSDQCtx.InterlocutorActor = PlayerChar;
			BramSDQCtx.BrainMode = EEGA_BrainMode::Interactive;

			const FEGA_ToolExecutionOutcome StartConvOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_start_conversation"),
				TEXT("{\"target_entity_id\":\"Player\",\"topic\":\"商量公告栏委托\",\"mode\":\"non_blocking\",\"talk_mode\":\"quest\"}"));
			const FEGA_ToolExecutionOutcome InjectOptOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_inject_dialogue_options"),
				TEXT("{\"options\":[\"接受委托(150g)\",\"讨价还价\",\"拒绝\"],\"prompt_hint\":\"请选择回应\"}"));
			const FEGA_ToolExecutionOutcome SwitchModeOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_switch_dialogue_mode"),
				TEXT("{\"action\":\"set_blocking\"}"));
			const FEGA_ToolExecutionOutcome QueryConvOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_query_conversation_state"),
				TEXT("{}"));
			FEGA_ConversationStateSnapshot S26ConvSnap;
			const bool bQueriedBlocking = HarnessSub->QueryConversationStateForActor(Bram, S26ConvSnap)
				&& S26ConvSnap.bInDialogue
				&& S26ConvSnap.bBlockingMode
				&& S26ConvSnap.InjectedOptions.Num() == 3;
			const FEGA_ToolExecutionOutcome EndConvOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_end_conversation"),
				TEXT("{\"farewell_note\":\"回见\"}"));
			PlayerSession->CloseDialogueUI(false);

			// Verify silent legacy alias social_start_conversation routes cleanly to sdq_start_conversation
			const FName CanonicalStartConv = ToolsetReg->ResolveCanonicalToolName(TEXT("social_start_conversation"));
			const bool bSDQConversationToolsOk =
				StartConvOut.bSuccess
				&& InjectOptOut.bSuccess
				&& SwitchModeOut.bSuccess
				&& QueryConvOut.bSuccess
				&& bQueriedBlocking
				&& EndConvOut.bSuccess
				&& (CanonicalStartConv == FName(TEXT("sdq_start_conversation")));

			// 26C. Notice Board <=450cm Guard + Non-Escrow Publish + Real NI Turn-In + SimGAS DebtCoins Fallback!
			Bram->SetActorLocation(BoardLoc + FVector(1200.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			const FEGA_ToolExecutionOutcome FarPublishOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_author_and_publish_quest"),
				TEXT("{\"title\":\"酒馆急需苹果\",\"description\":\"帮布拉姆采买2个苹果\",\"category\":\"ItemDelivery\",\"delivery_channel\":\"notice_board\",\"item_query\":\"Apple\",\"quantity\":2,\"reward_gold\":150}"));
			const bool bFarBoardPublishBlockedOk = !FarPublishOut.bSuccess;

			Bram->SetActorLocation(BoardLoc + FVector(160.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			BramInv->SetMoney(100);
			const int32 BramApplesBefore = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
			const FEGA_ToolExecutionOutcome NearPublishOut = ToolsetReg->ExecuteToolCall(
				BramSDQCtx,
				TEXT("sdq_author_and_publish_quest"),
				TEXT("{\"title\":\"酒馆急需苹果\",\"description\":\"帮布拉姆采买2个苹果\",\"category\":\"ItemDelivery\",\"delivery_channel\":\"notice_board\",\"item_query\":\"Apple\",\"quantity\":2,\"reward_gold\":150}"));
			const bool bNonEscrowPublishOk = NearPublishOut.bSuccess && (BramInv->GetMoney() == 100);

			FGuid S26QuestId;
			for (const FSDQ_DynamicQuestEntry& E : WorldQuestComp->GetAllDynamicQuests())
			{
				if (E.IssuerEntityId == Bram->NPCId && E.Title.Contains(TEXT("酒馆急需苹果")))
				{
					S26QuestId = E.DynamicQuestId;
					break;
				}
			}

			FEGA_ToolCallContext TomSDQCtx;
			TomSDQCtx.World = PlayWorld;
			TomSDQCtx.CallerNPCId = Tom->NPCId;
			TomSDQCtx.CallerActor = Tom;
			TomSDQCtx.InterlocutorEntityId = Bram->NPCId;
			TomSDQCtx.InterlocutorActor = Bram;
			TomSDQCtx.BrainMode = EEGA_BrainMode::Autonomous;

			const FEGA_ToolExecutionOutcome QueryBoardOut = ToolsetReg->ExecuteToolCall(
				TomSDQCtx,
				TEXT("sdq_query_quests"),
				TEXT("{\"scope\":\"notice_board\"}"));
			const bool bQueryFoundQuestOk = QueryBoardOut.bSuccess && QueryBoardOut.ResultJson.Contains(TEXT("酒馆急需苹果"));

			const FString S26QuestIdStr = S26QuestId.ToString(EGuidFormats::DigitsWithHyphens);
			const FEGA_ToolExecutionOutcome TomAcceptOut = ToolsetReg->ExecuteToolCall(
				TomSDQCtx,
				TEXT("sdq_accept_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\"}"), *S26QuestIdStr));

			// Ensure Tom has >= 2 Apples, stand within <=450cm of Bram, and have Bram spend coins down to 40g -> 110g shortfall converts to SimGAS Debt!
			const int32 TomApplesExisting = TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
			if (TomApplesExisting < 2) TomInv->TryAddItemByTag(OakhavenTags::Item_Food_Apple, 2 - TomApplesExisting);
			const int32 TomApplesPreTurnIn = TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
			TomInv->SetMoney(100);
			BramInv->SetMoney(40);
			Tom->SetActorLocation(Bram->GetActorLocation() + FVector(160.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			const FSGAS_SocialEdge TomToBramBefore = SocialGraph->GetEdge(Tom->NPCId, Bram->NPCId);
			const FSGAS_SocialEdge BramToTomBefore = SocialGraph->GetEdge(Bram->NPCId, Tom->NPCId);
			const FEGA_ToolExecutionOutcome TurnInOut = ToolsetReg->ExecuteToolCall(
				TomSDQCtx,
				TEXT("sdq_update_or_turnin_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\",\"action\":\"turn_in\",\"report_note\":\"苹果已送到\"}"), *S26QuestIdStr));
			const FSGAS_SocialEdge TomToBramAfter = SocialGraph->GetEdge(Tom->NPCId, Bram->NPCId);
			const FSGAS_SocialEdge BramToTomAfter = SocialGraph->GetEdge(Bram->NPCId, Tom->NPCId);

			FSDQ_DynamicQuestEntry S26FinalEntry;
			const bool bDebtFallbackTurnInOk =
				S26QuestId.IsValid()
				&& TomAcceptOut.bSuccess
				&& TurnInOut.bSuccess
				&& WorldQuestComp->FindDynamicQuest(S26QuestId, S26FinalEntry)
				&& (S26FinalEntry.Status == ESDQ_DynamicQuestStatus::Completed)
				&& (TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact) == TomApplesPreTurnIn - 2)
				&& (BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact) == BramApplesBefore + 2)
				&& (BramInv->GetMoney() == 0)
				&& (TomInv->GetMoney() == 140)
				&& (TomToBramAfter.DebtCoins >= TomToBramBefore.DebtCoins + 110)
				&& (TomToBramAfter.Trust < TomToBramBefore.Trust)
				&& TomToBramAfter.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag())
				&& (BramToTomAfter.DebtCoins <= BramToTomBefore.DebtCoins - 110);

			TMap<FString, FString> S26Extra;
			S26Extra.Add(TEXT("notice_board_actor_ok"), bNoticeBoardActorOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("notice_board_slate_ui_ok"), bNoticeBoardSlateUIOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("sdq_conversation_tools_ok"), bSDQConversationToolsOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("far_board_blocked_ok"), bFarBoardPublishBlockedOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("non_escrow_publish_ok"), bNonEscrowPublishOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("query_found_quest_ok"), bQueryFoundQuestOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("debt_fallback_turnin_ok"), bDebtFallbackTurnInOk ? TEXT("true") : TEXT("false"));
			S26Extra.Add(TEXT("debt_delta"), FString::FromInt(TomToBramAfter.DebtCoins - TomToBramBefore.DebtCoins));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_26_sdq_notice_board_lifecycle_and_debt_fallback"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 26 Unified SDQ Toolset, Public Notice Board UI, Non-Escrow Settlement & SimGAS Debt Fallback"),
				S26Extra);

			if (!bNoticeBoardActorOk || !bNoticeBoardSlateUIOk || !bSDQConversationToolsOk
				|| !bFarBoardPublishBlockedOk || !bNonEscrowPublishOk || !bQueryFoundQuestOk || !bDebtFallbackTurnInOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario26_sdq_notice_board_or_debt_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 26 failed: Board=%d SlateUI=%d Conv=%d FarBlk=%d NonEsc=%d Query=%d DebtTurnIn=%d(DebtDelta=%d)"),
						bNoticeBoardActorOk ? 1 : 0, bNoticeBoardSlateUIOk ? 1 : 0, bSDQConversationToolsOk ? 1 : 0,
						bFarBoardPublishBlockedOk ? 1 : 0, bNonEscrowPublishOk ? 1 : 0,
						bQueryFoundQuestOk ? 1 : 0, bDebtFallbackTurnInOk ? 1 : 0,
						TomToBramAfter.DebtCoins - TomToBramBefore.DebtCoins));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario26_prerequisites_missing"),
				NAME_None,
				TEXT("ToolsetRegistry, WorldQuestComp, PlayerQuestComp, SocialGraph, Bram, or Tom missing for Scenario 26"));
		}
	}

	// ============================================================================================
	// PART 5X: Scenario 27 — Player Publishes Quest via RPC -> Bottom-Up NoticeBoard Ignition -> NPC Claims & Links FEGA_AgentTask -> Turn-In & Abandon Cleanup
	// ============================================================================================
	{
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		USDQ_WorldQuestComponent* WorldQuestComp = USDQ_WorldQuestComponent::Get(PlayWorld);
		USDQ_PlayerQuestComponent* PlayerQuestComp = IsValid(PlayerPC->PlayerState)
			? PlayerPC->PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>()
			: nullptr;
		if (!IsValid(PlayerQuestComp)) PlayerQuestComp = PlayerPC->FindComponentByClass<USDQ_PlayerQuestComponent>();
		UNI_InventoryBaseComponent* S27PlayerInv = IsValid(PlayerInv) ? PlayerInv : UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerChar);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;
		UEGA_AgentComponent* BramAgent = IsValid(Bram) ? Bram->GetAgentComponent() : nullptr;

		if (IsValid(ToolsetReg) && IsValid(WorldQuestComp) && IsValid(PlayerQuestComp)
			&& IsValid(S27PlayerInv) && IsValid(Bram) && IsValid(BramInv) && IsValid(BramAgent))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}
			WorldQuestComp->ClearAllDynamicQuests();
			BramAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());

			FName CanonicalBoardId = NAME_None;
			AActor* BoardActor = UCB_EGADomainToolsets::ResolveNoticeBoardActorInWorld(
				PlayWorld,
				ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId,
				CanonicalBoardId);
			const FVector BoardLoc = IsValid(BoardActor) ? BoardActor->GetActorLocation() : PlayerStartLoc;
			Bram->SetActorLocation(BoardLoc + FVector(280.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BoardLoc + FVector(160.0f, 160.0f, 0.0f));

			S27PlayerInv->SetMoney(300);
			BramInv->SetMoney(25);
			const int32 PlayerApplesBefore = S27PlayerInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
			const int32 IgnitionsBefore = TownDirector->GetTotalNoticeBoardIgnitions();
			TickWorldForSeconds(0.6f, /*bFlushSnapshotsEvery2Sec=*/false);

			// 27A. Player publishes public quest via Server RPC -> verifies NoticeBoard bottom-up MotivationIgnition
			FSDQ_DynamicQuestPublishRequest PlayerQuestReq;
			PlayerQuestReq.Title = TEXT("玩家收购鲜苹果");
			PlayerQuestReq.Description = TEXT("请帮玩家带回2个新鲜苹果，报酬120金币。");
			PlayerQuestReq.Category = ESDQ_DynamicQuestCategory::ItemDelivery;
			PlayerQuestReq.Visibility = ESDQ_DynamicQuestVisibility::NoticeBoardPublic;
			PlayerQuestReq.BoardId = CanonicalBoardId.IsNone() ? ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId : CanonicalBoardId;
			PlayerQuestReq.ObjectiveItemQuery = TEXT("Apple");
			PlayerQuestReq.RequiredQuantity = 2;
			PlayerQuestReq.PromisedRewardGold = 120;
			PlayerQuestComp->RequestPublishDynamicQuest(PlayerQuestReq);
			TickWorldForSeconds(0.15f, /*bFlushSnapshotsEvery2Sec=*/false);

			FGuid PlayerQuestId;
			bool bIssuerMarkedPlayer = false;
			for (const FSDQ_DynamicQuestEntry& E : WorldQuestComp->GetAllDynamicQuests())
			{
				if (E.Title.Contains(TEXT("玩家收购鲜苹果")))
				{
					PlayerQuestId = E.DynamicQuestId;
					bIssuerMarkedPlayer = E.bIssuerIsPlayer;
					break;
				}
			}
			const bool bPlayerPublishAndIgniteOk =
				PlayerQuestId.IsValid()
				&& bIssuerMarkedPlayer
				&& (S27PlayerInv->GetMoney() == 300) // Non-escrow!
				&& (TownDirector->GetTotalNoticeBoardIgnitions() > IgnitionsBefore);

			// 27B. NPC inspects Notice Board & accepts Player quest -> C++ auto-creates linked FEGA_AgentTask!
			FEGA_ToolCallContext BramClaimCtx;
			BramClaimCtx.World = PlayWorld;
			BramClaimCtx.CallerNPCId = Bram->NPCId;
			BramClaimCtx.CallerActor = Bram;
			BramClaimCtx.InterlocutorEntityId = TEXT("Player");
			BramClaimCtx.InterlocutorActor = PlayerChar;
			BramClaimCtx.BrainMode = EEGA_BrainMode::Autonomous;

			const FEGA_ToolExecutionOutcome BramQueryOut = ToolsetReg->ExecuteToolCall(
				BramClaimCtx,
				TEXT("sdq_query_quests"),
				TEXT("{\"scope\":\"notice_board\"}"));
			const FString PlayerQuestIdStr = PlayerQuestId.ToString(EGuidFormats::DigitsWithHyphens);
			const FEGA_ToolExecutionOutcome BramAcceptOut = ToolsetReg->ExecuteToolCall(
				BramClaimCtx,
				TEXT("sdq_accept_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\"}"), *PlayerQuestIdStr));

			FEGA_AgentTask LinkedTask;
			const bool bAutoLinkedTaskCreatedOk =
				BramQueryOut.bSuccess
				&& BramQueryOut.ResultJson.Contains(TEXT("玩家收购鲜苹果"))
				&& BramAcceptOut.bSuccess
				&& BramAgent->FindAgentTaskByExternalQuestId(PlayerQuestId, LinkedTask, false)
				&& (LinkedTask.LinkedExternalQuestId == PlayerQuestId);

			// 27C. NPC delivers 2 real Apples to Player -> Player pays 120g + linked FEGA_AgentTask resolved!
			const int32 BramApplesExisting = BramInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
			if (BramApplesExisting < 2) BramInv->TryAddItemByTag(OakhavenTags::Item_Food_Apple, 2 - BramApplesExisting);
			Bram->SetActorLocation(PlayerChar->GetActorLocation() + FVector(160.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			const FEGA_ToolExecutionOutcome BramTurnInOut = ToolsetReg->ExecuteToolCall(
				BramClaimCtx,
				TEXT("sdq_update_or_turnin_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\",\"action\":\"turn_in\",\"report_note\":\"苹果送到\"}"), *PlayerQuestIdStr));

			FSDQ_DynamicQuestEntry S27FinalEntry;
			FEGA_AgentTask RemainingOpenTask;
			const bool bNpcTurnInAndTaskResolvedOk =
				BramTurnInOut.bSuccess
				&& WorldQuestComp->FindDynamicQuest(PlayerQuestId, S27FinalEntry)
				&& (S27FinalEntry.Status == ESDQ_DynamicQuestStatus::Completed)
				&& (S27PlayerInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact) == PlayerApplesBefore + 2)
				&& (S27PlayerInv->GetMoney() == 180)
				&& (BramInv->GetMoney() == 145)
				&& !BramAgent->FindAgentTaskByExternalQuestId(PlayerQuestId, RemainingOpenTask, false);

			// 27D. Cancel/Abandon cleanup: secondary quest accepted then abandoned reopens quest & cleans linked FEGA_AgentTask
			TickWorldForSeconds(0.6f, /*bFlushSnapshotsEvery2Sec=*/false);
			FSDQ_DynamicQuestPublishRequest AbandonReq = PlayerQuestReq;
			AbandonReq.Title = TEXT("玩家次级跑腿委托");
			AbandonReq.PromisedRewardGold = 60;
			PlayerQuestComp->RequestPublishDynamicQuest(AbandonReq);
			FGuid SecondQuestId;
			for (const FSDQ_DynamicQuestEntry& E : WorldQuestComp->GetAllDynamicQuests())
			{
				if (E.Title.Contains(TEXT("玩家次级跑腿委托")))
				{
					SecondQuestId = E.DynamicQuestId;
					break;
				}
			}
			const FString SecondQuestIdStr = SecondQuestId.ToString(EGuidFormats::DigitsWithHyphens);
			const FEGA_ToolExecutionOutcome AcceptSecondOut = ToolsetReg->ExecuteToolCall(
				BramClaimCtx,
				TEXT("sdq_accept_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\"}"), *SecondQuestIdStr));
			const FEGA_ToolExecutionOutcome AbandonSecondOut = ToolsetReg->ExecuteToolCall(
				BramClaimCtx,
				TEXT("sdq_cancel_or_abandon_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\",\"reason\":\"临时有事\"}"), *SecondQuestIdStr));
			FSDQ_DynamicQuestEntry SecondSnap;
			FEGA_AgentTask AbandonedTaskCheck;
			const bool bAbandonCleanupOk =
				SecondQuestId.IsValid()
				&& AcceptSecondOut.bSuccess
				&& AbandonSecondOut.bSuccess
				&& WorldQuestComp->FindDynamicQuest(SecondQuestId, SecondSnap)
				&& (SecondSnap.Status == ESDQ_DynamicQuestStatus::Open)
				&& SecondSnap.AssigneeEntityId.IsNone()
				&& !BramAgent->FindAgentTaskByExternalQuestId(SecondQuestId, AbandonedTaskCheck, false);

			TMap<FString, FString> S27Extra;
			S27Extra.Add(TEXT("player_publish_and_ignite_ok"), bPlayerPublishAndIgniteOk ? TEXT("true") : TEXT("false"));
			S27Extra.Add(TEXT("auto_linked_task_created_ok"), bAutoLinkedTaskCreatedOk ? TEXT("true") : TEXT("false"));
			S27Extra.Add(TEXT("npc_turnin_and_task_resolved_ok"), bNpcTurnInAndTaskResolvedOk ? TEXT("true") : TEXT("false"));
			S27Extra.Add(TEXT("abandon_cleanup_ok"), bAbandonCleanupOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_27_npc_autonomously_claims_player_quest"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 27 Player Notice Board RPC -> Bottom-Up Ignition -> NPC Claim + Linked FEGA_AgentTask -> Delivery & Abandon Cleanup"),
				S27Extra);

			if (!bPlayerPublishAndIgniteOk || !bAutoLinkedTaskCreatedOk || !bNpcTurnInAndTaskResolvedOk || !bAbandonCleanupOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario27_npc_claim_player_quest_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 27 failed: PubIgn=%d LinkTask=%d TurnIn=%d Abandon=%d"),
						bPlayerPublishAndIgniteOk ? 1 : 0, bAutoLinkedTaskCreatedOk ? 1 : 0,
						bNpcTurnInAndTaskResolvedOk ? 1 : 0, bAbandonCleanupOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario27_prerequisites_missing"),
				NAME_None,
				TEXT("ToolsetRegistry, WorldQuestComp, PlayerQuestComp, PlayerInv, or Bram missing for Scenario 27"));
		}
	}

	// ============================================================================================
	// PART 5Y: Scenario 28 — Guard Forced Interrogation, Official Bounties, Treasury Payout, Revoke & Per-Tool Civilian Pruning
	// ============================================================================================
	{
		UEGA_HarnessWorldSubsystem* HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		USDQ_WorldQuestComponent* WorldQuestComp = USDQ_WorldQuestComponent::Get(PlayWorld);
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Roderick = TownDirector->FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		UNI_InventoryBaseComponent* RoderickInv = IsValid(Roderick) ? Roderick->FindComponentByClass<UNI_InventoryBaseComponent>() : nullptr;
		UNI_InventoryBaseComponent* TomInv = IsValid(Tom) ? Tom->FindComponentByClass<UNI_InventoryBaseComponent>() : nullptr;

		if (IsValid(HarnessSub) && IsValid(ToolsetReg) && IsValid(WorldQuestComp) && IsValid(SocialGraph)
			&& IsValid(Roderick) && IsValid(Bram) && IsValid(Tom) && IsValid(RoderickInv) && IsValid(TomInv))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}
			WorldQuestComp->ClearAllDynamicQuests();

			FEGA_ToolCallContext BramCtx;
			BramCtx.World = PlayWorld;
			BramCtx.CallerNPCId = Bram->NPCId;
			BramCtx.CallerActor = Bram;
			BramCtx.InterlocutorEntityId = TEXT("Player");
			BramCtx.InterlocutorActor = PlayerChar;
			BramCtx.BrainMode = EEGA_BrainMode::Interactive;
			if (IsValid(Bram->GetAgentComponent()) && IsValid(Bram->GetAgentComponent()->CharacterCard))
			{
				BramCtx.CallerKnowledgeTags = Bram->GetAgentComponent()->CharacterCard->KnowledgePermissionTags;
			}

			FEGA_ToolCallContext GuardCtx = BramCtx;
			GuardCtx.CallerNPCId = Roderick->NPCId;
			GuardCtx.CallerActor = Roderick;
			if (IsValid(Roderick->GetAgentComponent()) && IsValid(Roderick->GetAgentComponent()->CharacterCard))
			{
				GuardCtx.CallerKnowledgeTags = Roderick->GetAgentComponent()->CharacterCard->KnowledgePermissionTags;
			}
			GuardCtx.CallerKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());

			// 28A. Strict Per-Tool Guard Pruning Proof inside Unified SDQ Toolset
			const TSet<FName> ExpandSDQ = { UCB_EGADomainToolsets::Toolset_SDQ };
			const FString CivFolded = ToolsetReg->BuildToolsetManifestForContext(BramCtx, TSet<FName>());
			const FString CivExpanded = ToolsetReg->BuildToolsetManifestForContext(BramCtx, ExpandSDQ);
			const FString CivDescSDQ = ToolsetReg->DescribeToolsetJson(UCB_EGADomainToolsets::Toolset_SDQ, BramCtx);
			const FString GuardExpanded = ToolsetReg->BuildToolsetManifestForContext(GuardCtx, ExpandSDQ);
			const FString GuardDescSDQ = ToolsetReg->DescribeToolsetJson(UCB_EGADomainToolsets::Toolset_SDQ, GuardCtx);

			const FEGA_ToolExecutionOutcome CivDenyInterro = ToolsetReg->ExecuteToolCall(BramCtx, TEXT("sdq_guard_force_interrogate"), TEXT("{\"target_entity_id\":\"Player\",\"reason\":\"Fake\",\"opening_line\":\"Stop\"}"));
			const FEGA_ToolExecutionOutcome CivDenyPost = ToolsetReg->ExecuteToolCall(BramCtx, TEXT("sdq_guard_post_bounty"), TEXT("{\"wanted_entity_id\":\"Player\",\"crime_reason\":\"Fake\",\"bounty_gold\":50}"));
			const FEGA_ToolExecutionOutcome CivDenyRevoke = ToolsetReg->ExecuteToolCall(BramCtx, TEXT("sdq_guard_revoke_bounty"), TEXT("{\"wanted_entity_id\":\"Player\",\"reason\":\"Fake\"}"));

			const bool bPerToolGuardPruningOk =
				!CivFolded.Contains(TEXT("`SDQ` (13"))
				&& !CivFolded.Contains(TEXT("SDQ (13"))
				&& CivExpanded.Contains(TEXT("sdq_query_quests"))
				&& CivExpanded.Contains(TEXT("sdq_start_conversation"))
				&& !CivExpanded.Contains(TEXT("sdq_guard_force_interrogate"))
				&& !CivExpanded.Contains(TEXT("sdq_guard_post_bounty"))
				&& !CivExpanded.Contains(TEXT("sdq_guard_revoke_bounty"))
				&& !CivDescSDQ.Contains(TEXT("sdq_guard_force_interrogate"))
				&& !CivDescSDQ.Contains(TEXT("sdq_guard_post_bounty"))
				&& !CivDescSDQ.Contains(TEXT("sdq_guard_revoke_bounty"))
				&& !CivDenyInterro.bSuccess && CivDenyInterro.ErrorCode.Equals(TEXT("ToolPermissionDenied"), ESearchCase::IgnoreCase)
				&& !CivDenyPost.bSuccess && CivDenyPost.ErrorCode.Equals(TEXT("ToolPermissionDenied"), ESearchCase::IgnoreCase)
				&& !CivDenyRevoke.bSuccess && CivDenyRevoke.ErrorCode.Equals(TEXT("ToolPermissionDenied"), ESearchCase::IgnoreCase)
				&& GuardExpanded.Contains(TEXT("sdq_guard_force_interrogate"))
				&& GuardExpanded.Contains(TEXT("sdq_guard_post_bounty"))
				&& GuardExpanded.Contains(TEXT("sdq_guard_revoke_bounty"))
				&& GuardDescSDQ.Contains(TEXT("sdq_guard_force_interrogate"));

			// 28B. Guard sdq_guard_force_interrogate (<=600cm, ForceInterrupt, blocking + auto-injected legal options)
			FName CanonicalBoardId = NAME_None;
			AActor* BoardActor = UCB_EGADomainToolsets::ResolveNoticeBoardActorInWorld(
				PlayWorld,
				ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId,
				CanonicalBoardId);
			const FVector BoardLoc = IsValid(BoardActor) ? BoardActor->GetActorLocation() : PlayerStartLoc;

			Roderick->SetActorLocation(BoardLoc + FVector(160.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BoardLoc + FVector(1200.0f, 0.0f, 0.0f));
			const FEGA_ToolExecutionOutcome FarInterroOut = ToolsetReg->ExecuteToolCall(
				GuardCtx,
				TEXT("sdq_guard_force_interrogate"),
				TEXT("{\"target_entity_id\":\"Player\",\"reason\":\"SuspectedTheft\",\"opening_line\":\"站住！\",\"severity\":\"warn\"}"));

			MicroTownAuditSimInternal::TeleportShowcasePlayer(PlayerChar, BoardLoc + FVector(340.0f, 0.0f, 0.0f));
			const int32 InterroCountBefore = TownDirector->GetTotalGuardInterrogations();
			const FEGA_ToolExecutionOutcome NearInterroOut = ToolsetReg->ExecuteToolCall(
				GuardCtx,
				TEXT("sdq_guard_force_interrogate"),
				TEXT("{\"target_entity_id\":\"Player\",\"reason\":\"SuspectedTheft\",\"opening_line\":\"站住！有人举报你涉嫌行窃，立即配合盘查！\",\"severity\":\"fine_demand\",\"fine_gold\":45}"));
			FEGA_ConversationStateSnapshot InterroSnap;
			const bool bGuardInterrogationOk =
				!FarInterroOut.bSuccess
				&& NearInterroOut.bSuccess
				&& HarnessSub->QueryConversationStateForActor(Roderick, InterroSnap)
				&& InterroSnap.bInDialogue
				&& InterroSnap.bBlockingMode
				&& (InterroSnap.InjectedOptions.Num() >= 2)
				&& (TownDirector->GetTotalGuardInterrogations() > InterroCountBefore);

			ToolsetReg->ExecuteToolCall(GuardCtx, TEXT("sdq_end_conversation"), TEXT("{\"farewell_note\":\"盘查结束\"}"));
			PlayerSession->CloseDialogueUI(false);

			// 28C. Guard sdq_guard_post_bounty -> Capture Turn-In (Official Town Treasury!) -> sdq_guard_revoke_bounty
			UCB_EGADomainToolsets::ResetTownBountyTreasuryForWorld(PlayWorld, 5000);
			RoderickInv->SetMoney(300);
			TomInv->SetMoney(100);
			Bram->SetActorLocation(BoardLoc + FVector(240.0f, 220.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
			Tom->SetActorLocation(BoardLoc + FVector(220.0f, 120.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			const FEGA_ToolExecutionOutcome PostBountyOut = ToolsetReg->ExecuteToolCall(
				GuardCtx,
				TEXT("sdq_guard_post_bounty"),
				TEXT("{\"wanted_entity_id\":\"NPC_MT_DrunkardBram\",\"crime_reason\":\"TavernBrawl\",\"bounty_gold\":200,\"title\":\"通缉酒鬼布拉姆\"}"));

			FGuid FirstBountyId;
			for (const FSDQ_DynamicQuestEntry& E : WorldQuestComp->GetAllDynamicQuests())
			{
				if (E.bIsOfficialTownBounty && E.ObjectiveTargetEntityId == Bram->NPCId && E.IsOpenForAcceptance())
				{
					FirstBountyId = E.DynamicQuestId;
					break;
				}
			}
			const FSGAS_SocialEdge GuardToBramWanted = SocialGraph->GetEdge(Roderick->NPCId, Bram->NPCId);
			const bool bBountyPostedAndWantedSyncedOk =
				PostBountyOut.bSuccess
				&& FirstBountyId.IsValid()
				&& GuardToBramWanted.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());

			// Citizen Tom accepts bounty, Bram is subdued (KnockedOut), Tom turns in -> paid 200g from Town Treasury (NOT Roderick's pocket)!
			FEGA_ToolCallContext TomBountyCtx;
			TomBountyCtx.World = PlayWorld;
			TomBountyCtx.CallerNPCId = Tom->NPCId;
			TomBountyCtx.CallerActor = Tom;
			TomBountyCtx.InterlocutorEntityId = Roderick->NPCId;
			TomBountyCtx.InterlocutorActor = Roderick;
			TomBountyCtx.BrainMode = EEGA_BrainMode::Autonomous;

			const FString FirstBountyIdStr = FirstBountyId.ToString(EGuidFormats::DigitsWithHyphens);
			const FEGA_ToolExecutionOutcome TomAcceptBountyOut = ToolsetReg->ExecuteToolCall(
				TomBountyCtx,
				TEXT("sdq_accept_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\"}"), *FirstBountyIdStr));

			if (UCB_EGACombatEscalationComponent* BramEsc = Bram->GetCombatEscalationComponent())
			{
				BramEsc->NotifyActorKnockedOut(Bram, Tom, TEXT("BountyCapture"));
			}
			const FEGA_ToolExecutionOutcome TomTurnInBountyOut = ToolsetReg->ExecuteToolCall(
				TomBountyCtx,
				TEXT("sdq_update_or_turnin_quest"),
				FString::Printf(TEXT("{\"quest_id\":\"%s\",\"action\":\"turn_in\",\"report_note\":\"嫌疑人已制服\"}"), *FirstBountyIdStr));

			FSDQ_DynamicQuestEntry CompletedBountySnap;
			const bool bBountyTreasuryTurnInOk =
				TomAcceptBountyOut.bSuccess
				&& TomTurnInBountyOut.bSuccess
				&& WorldQuestComp->FindDynamicQuest(FirstBountyId, CompletedBountySnap)
				&& (CompletedBountySnap.Status == ESDQ_DynamicQuestStatus::Completed)
				&& (TomInv->GetMoney() == 300)
				&& (RoderickInv->GetMoney() == 300) // Town treasury paid, not Roderick's personal wallet!
				&& (UCB_EGADomainToolsets::GetRemainingTownBountyTreasury(PlayWorld) == 4800);

			// Restore Bram to active, post a second bounty, then revoke via sdq_guard_revoke_bounty -> clears WantedCriminal!
			MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(Bram);
			const FEGA_ToolExecutionOutcome PostSecondBountyOut = ToolsetReg->ExecuteToolCall(
				GuardCtx,
				TEXT("sdq_guard_post_bounty"),
				TEXT("{\"wanted_entity_id\":\"NPC_MT_DrunkardBram\",\"crime_reason\":\"CurfewViolation\",\"bounty_gold\":150,\"title\":\"二次通缉布拉姆\"}"));
			FGuid SecondBountyId;
			for (const FSDQ_DynamicQuestEntry& E : WorldQuestComp->GetAllDynamicQuests())
			{
				if (E.bIsOfficialTownBounty && E.ObjectiveTargetEntityId == Bram->NPCId && E.IsOpenForAcceptance())
				{
					SecondBountyId = E.DynamicQuestId;
					break;
				}
			}
			const FEGA_ToolExecutionOutcome RevokeBountyOut = ToolsetReg->ExecuteToolCall(
				GuardCtx,
				TEXT("sdq_guard_revoke_bounty"),
				TEXT("{\"wanted_entity_id\":\"NPC_MT_DrunkardBram\",\"reason\":\"FineSettled\"}"));

			FSDQ_DynamicQuestEntry RevokedBountySnap;
			const FSGAS_SocialEdge GuardToBramCleared = SocialGraph->GetEdge(Roderick->NPCId, Bram->NPCId);
			const bool bBountyRevokedAndWantedClearedOk =
				PostSecondBountyOut.bSuccess
				&& SecondBountyId.IsValid()
				&& RevokeBountyOut.bSuccess
				&& WorldQuestComp->FindDynamicQuest(SecondBountyId, RevokedBountySnap)
				&& (RevokedBountySnap.Status == ESDQ_DynamicQuestStatus::Cancelled)
				&& !GuardToBramCleared.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());

			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}

			TMap<FString, FString> S28Extra;
			S28Extra.Add(TEXT("per_tool_guard_pruning_ok"), bPerToolGuardPruningOk ? TEXT("true") : TEXT("false"));
			S28Extra.Add(TEXT("guard_interrogation_ok"), bGuardInterrogationOk ? TEXT("true") : TEXT("false"));
			S28Extra.Add(TEXT("bounty_posted_and_wanted_ok"), bBountyPostedAndWantedSyncedOk ? TEXT("true") : TEXT("false"));
			S28Extra.Add(TEXT("bounty_treasury_turnin_ok"), bBountyTreasuryTurnInOk ? TEXT("true") : TEXT("false"));
			S28Extra.Add(TEXT("bounty_revoked_and_cleared_ok"), bBountyRevokedAndWantedClearedOk ? TEXT("true") : TEXT("false"));
			S28Extra.Add(TEXT("remaining_town_treasury"), FString::FromInt(UCB_EGADomainToolsets::GetRemainingTownBountyTreasury(PlayWorld)));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_28_guard_interrogation_bounties_and_per_tool_pruning"),
				TEXT("NPC_MT_GuardRoderick"),
				TEXT("Completed Scenario 28 Guard Forced Interrogation, Official Bounties, Treasury Payout, Revocation & Per-Tool Civilian Pruning"),
				S28Extra);

			if (!bPerToolGuardPruningOk || !bGuardInterrogationOk || !bBountyPostedAndWantedSyncedOk
				|| !bBountyTreasuryTurnInOk || !bBountyRevokedAndWantedClearedOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario28_guard_interrogation_bounty_or_pruning_failed"),
					TEXT("NPC_MT_GuardRoderick"),
					FString::Printf(TEXT("Scenario 28 failed: Prune=%d Interro=%d Post=%d Treasury=%d Revoke=%d"),
						bPerToolGuardPruningOk ? 1 : 0, bGuardInterrogationOk ? 1 : 0,
						bBountyPostedAndWantedSyncedOk ? 1 : 0, bBountyTreasuryTurnInOk ? 1 : 0,
						bBountyRevokedAndWantedClearedOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario28_prerequisites_missing"),
				NAME_None,
				TEXT("ToolsetRegistry, WorldQuestComp, SocialGraph, Roderick, Bram, or Tom missing for Scenario 28"));
		}
	}

	// ============================================================================================
	// PART 5Z: Scenario 29 — EGA v4.1.2 Live Playtest Fixes (Bilateral Debt Idempotency, Locked Door
	//          Honesty, NI-Synced Apple_Basket Zero Phantom Stock & Guard Watchpost Claim Restoration)
	// ============================================================================================
	{
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(PlayWorld);
		USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(PlayWorld);
		ACB_EGATownNPCCharacter* Bram = TownDirector->FindTownNPCById(TEXT("NPC_MT_DrunkardBram"));
		ACB_EGATownNPCCharacter* Tom = TownDirector->FindTownNPCById(TEXT("NPC_MT_InnkeeperTom"));
		ACB_EGATownNPCCharacter* Garrick = TownDirector->FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		UNI_InventoryBaseComponent* BramInv = IsValid(Bram) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Bram) : nullptr;
		UNI_InventoryBaseComponent* TomInv = IsValid(Tom) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Tom) : nullptr;
		UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? UNI_InventoryStatics::ResolveAutoResolveTargetFor(Garrick) : nullptr;

		if (IsValid(ToolsetReg) && IsValid(SocialGraph) && IsValid(Bram) && IsValid(Tom) && IsValid(Garrick)
			&& IsValid(BramInv) && IsValid(TomInv) && IsValid(GarrickInv))
		{
			for (ACB_EGATownNPCCharacter* NPC : AllTownNPCs)
			{
				if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
				MicroTownAuditSimInternal::ResetNPCEscalationToPeaceful(NPC);
				if (AController* Ctrl = NPC->GetController()) Ctrl->StopMovement();
			}

			// 29A. Bilateral Debt Idempotency: settle clears BOTH (Bram->Tom) & (Tom->Bram) + Debtor tag; 2nd settle -> NoOutstandingDebt
			const FVector S29StagePos = PlayerStartLoc;
			Tom->SetActorLocationAndRotation(S29StagePos, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
			Bram->SetActorLocationAndRotation(S29StagePos + FVector(160.0f, 0.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);

			FSGAS_SocialEdge CleanTomToBram;
			CleanTomToBram.SourceEntityId = Tom->NPCId;
			CleanTomToBram.TargetEntityId = Bram->NPCId;
			CleanTomToBram.Trust = 50.0f;
			CleanTomToBram.DebtCoins = 0;
			SocialGraph->SetEdgeAuthoritative(CleanTomToBram, TEXT("Scenario29_Baseline"));

			FSGAS_SocialEdge CleanBramToTom;
			CleanBramToTom.SourceEntityId = Bram->NPCId;
			CleanBramToTom.TargetEntityId = Tom->NPCId;
			CleanBramToTom.Trust = 50.0f;
			CleanBramToTom.DebtCoins = 0;
			SocialGraph->SetEdgeAuthoritative(CleanBramToTom, TEXT("Scenario29_Baseline"));

			BramInv->SetMoney(300);
			TomInv->SetMoney(300);

			FEGA_ToolCallContext TomCtx;
			TomCtx.World = PlayWorld;
			TomCtx.CallerNPCId = Tom->NPCId;
			TomCtx.CallerActor = Tom;
			TomCtx.InterlocutorEntityId = Bram->NPCId;
			TomCtx.InterlocutorActor = Bram;
			TomCtx.BrainMode = EEGA_BrainMode::Interactive;

			FEGA_ToolCallContext BramCtx;
			BramCtx.World = PlayWorld;
			BramCtx.CallerNPCId = Bram->NPCId;
			BramCtx.CallerActor = Bram;
			BramCtx.InterlocutorEntityId = Tom->NPCId;
			BramCtx.InterlocutorActor = Tom;
			BramCtx.BrainMode = EEGA_BrainMode::Interactive;

			const FEGA_ToolExecutionOutcome RecordDebtOut = ToolsetReg->ExecuteToolCall(
				TomCtx,
				TEXT("social_record_or_settle_debt"),
				TEXT("{\"action\":\"record\",\"target_entity_id\":\"NPC_MT_DrunkardBram\",\"amount_gold\":50,\"reason\":\"S29_TavernTab\"}"));
			const FEGA_ToolExecutionOutcome SettleFirstOut = ToolsetReg->ExecuteToolCall(
				BramCtx,
				TEXT("social_record_or_settle_debt"),
				TEXT("{\"action\":\"settle\",\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"amount_gold\":50,\"reason\":\"S29_RepayTab\"}"));

			const FSGAS_SocialEdge TomToBramAfterSettle = SocialGraph->GetEdge(Tom->NPCId, Bram->NPCId);
			const FSGAS_SocialEdge BramToTomAfterSettle = SocialGraph->GetEdge(Bram->NPCId, Tom->NPCId);

			const FEGA_ToolExecutionOutcome SettleSecondBramOut = ToolsetReg->ExecuteToolCall(
				BramCtx,
				TEXT("social_record_or_settle_debt"),
				TEXT("{\"action\":\"settle\",\"target_entity_id\":\"NPC_MT_InnkeeperTom\",\"amount_gold\":50,\"reason\":\"S29_DuplicateRepay\"}"));
			const FEGA_ToolExecutionOutcome SettleSecondTomOut = ToolsetReg->ExecuteToolCall(
				TomCtx,
				TEXT("social_record_or_settle_debt"),
				TEXT("{\"action\":\"settle\",\"target_entity_id\":\"NPC_MT_DrunkardBram\",\"amount_gold\":50,\"reason\":\"S29_DuplicateCollect\"}"));

			const bool bBilateralDebtIdempotencyOk =
				RecordDebtOut.bSuccess
				&& SettleFirstOut.bSuccess
				&& (TomToBramAfterSettle.DebtCoins == 0)
				&& (BramToTomAfterSettle.DebtCoins == 0)
				&& !TomToBramAfterSettle.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag())
				&& !BramToTomAfterSettle.RelationTags.HasTagExact(CGAS_Tags::Sim::Relation::Debtor.GetTag())
				&& !SettleSecondBramOut.bSuccess
				&& SettleSecondBramOut.ErrorCode.Equals(TEXT("NoOutstandingDebt"), ESearchCase::IgnoreCase)
				&& !SettleSecondTomOut.bSuccess
				&& SettleSecondTomOut.ErrorCode.Equals(TEXT("NoOutstandingDebt"), ESearchCase::IgnoreCase)
				&& (BramInv->GetMoney() == 250)
				&& (TomInv->GetMoney() == 350);

			// Locate key SmartProp & SmartDoor actors in L_EGA_MicroTown
			AC_SmartDoorActor* TavernDoor = nullptr;
			UEGA_SmartObjectAffordanceComponent* TavernDoorAff = nullptr;
			for (TActorIterator<AC_SmartDoorActor> It(PlayWorld); It; ++It)
			{
				AC_SmartDoorActor* Door = *It;
				if (!IsValid(Door)) continue;
				UEGA_SmartObjectAffordanceComponent* Aff = Door->GetSmartObjectAffordance();
				if ((IsValid(Aff) && Aff->ObjectId == FName(TEXT("Door_HearthTavern")))
					|| Door->GetName().Contains(TEXT("Door_HearthTavern"), ESearchCase::IgnoreCase))
				{
					TavernDoor = Door;
					TavernDoorAff = Aff;
					break;
				}
			}

			ACB_EGAMicroTownSmartPropActor* AppleBasketProp = nullptr;
			UEGA_SmartObjectAffordanceComponent* AppleBasketAff = nullptr;
			ACB_EGAMicroTownSmartPropActor* NoticeBoardProp = nullptr;
			ACB_EGAMicroTownSmartPropActor* GuardWatchPostProp = nullptr;
			UEGA_SmartObjectAffordanceComponent* GuardWatchPostAff = nullptr;

			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(PlayWorld); It; ++It)
			{
				ACB_EGAMicroTownSmartPropActor* Prop = *It;
				if (!IsValid(Prop)) continue;
				UEGA_SmartObjectAffordanceComponent* Aff = Prop->FindComponentByClass<UEGA_SmartObjectAffordanceComponent>();
				if (!IsValid(Aff)) continue;
				if (Aff->ObjectId == FName(TEXT("Apple_Basket")) || Prop->GetName().Contains(TEXT("Apple_Basket"), ESearchCase::IgnoreCase))
				{
					AppleBasketProp = Prop;
					AppleBasketAff = Aff;
				}
				else if (Aff->ObjectId == ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId)
				{
					NoticeBoardProp = Prop;
				}
				else if (Aff->ObjectId == ACB_EGAMicroTownSmartPropActor::LegacyGuardWatchPostId)
				{
					GuardWatchPostProp = Prop;
					GuardWatchPostAff = Aff;
				}
			}

			// 29B. Locked Door Honesty: Door_HearthTavern (AC_SmartDoorActor) locked -> unauthorized open returns ok=false, error="DoorLocked"; unlocked -> ok=true, is_open=true + physical swing!
			bool bLockedDoorHonestyOk = false;
			if (IsValid(TavernDoor))
			{
				const bool bWasLockedOriginally = TavernDoor->IsDoorLocked();
				const bool bWasOpenOriginally = TavernDoor->IsDoorOpen();
				Bram->SetActorLocation(TavernDoor->GetActorLocation() + FVector(150.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				TavernDoor->SetDoorOpenAuthoritative(false);
				TavernDoor->SetDoorLockedAuthoritative(true);
				if (IsValid(TavernDoorAff)) TavernDoorAff->SetLockedAuthoritative(true);

				const FEGA_ToolExecutionOutcome LockedOpenOut = ToolsetReg->ExecuteToolCall(
					BramCtx,
					TEXT("world_operate_door_or_container"),
					TEXT("{\"target_object_id\":\"Door_HearthTavern\",\"operation\":\"open\"}"));
				const bool bStayedClosedWhenLocked = !TavernDoor->IsDoorOpen();

				TavernDoor->SetDoorLockedAuthoritative(false);
				if (IsValid(TavernDoorAff)) TavernDoorAff->SetLockedAuthoritative(false);
				const FEGA_ToolExecutionOutcome UnlockedOpenOut = ToolsetReg->ExecuteToolCall(
					BramCtx,
					TEXT("world_operate_door_or_container"),
					TEXT("{\"target_object_id\":\"Door_HearthTavern\",\"operation\":\"open\"}"));
				const bool bPhysicallySwungOpen = TavernDoor->IsDoorOpen();

				bLockedDoorHonestyOk =
					!LockedOpenOut.bSuccess
					&& LockedOpenOut.ErrorCode.Equals(TEXT("DoorLocked"), ESearchCase::IgnoreCase)
					&& bStayedClosedWhenLocked
					&& UnlockedOpenOut.bSuccess
					&& UnlockedOpenOut.ResultJson.Contains(TEXT("\"ok\":true"))
					&& UnlockedOpenOut.ResultJson.Contains(TEXT("\"is_open\":true"))
					&& bPhysicallySwungOpen;

				TavernDoor->SetDoorLockedAuthoritative(bWasLockedOriginally);
				if (IsValid(TavernDoorAff)) TavernDoorAff->SetLockedAuthoritative(bWasLockedOriginally);
				TavernDoor->SetDoorOpenAuthoritative(bWasOpenOriginally);
			}

			// 29C. NI-Synced Apple_Basket Zero Phantom Stock: draining Garrick NI apples -> TrackedStockCount == 0 & refuses phantom purchase
			bool bZeroPhantomStockOk = false;
			if (IsValid(AppleBasketProp) && IsValid(AppleBasketAff))
			{
				const int32 GarrickApplesBefore = GarrickInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact);
				if (GarrickApplesBefore > 0)
				{
					GarrickInv->TryRemoveItemByTag(OakhavenTags::Item_Food_Apple, GarrickApplesBefore, ENI_InventoryTagMatch::Exact);
				}
				const int32 TrackedWhenEmpty = AppleBasketAff->GetTrackedStockCount();
				const int32 VisualWhenEmpty = AppleBasketProp->GetVisualStockCount();

				Bram->SetActorLocation(AppleBasketProp->GetActorLocation() + FVector(140.0f, 0.0f, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
				const int32 BramGoldPreBuy = BramInv->GetMoney();
				int32 PurchasedQty = -1;
				int32 TotalCost = -1;
				FString PurchaseReason;
				const bool bPhantomBuySucceeded = AppleBasketProp->TryPurchaseStockForNPCAuthoritative(
					Bram, 1, PurchasedQty, TotalCost, PurchaseReason);

				bZeroPhantomStockOk =
					(GarrickInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple, ENI_InventoryTagMatch::Exact) == 0)
					&& (TrackedWhenEmpty == 0)
					&& (VisualWhenEmpty == 0)
					&& !bPhantomBuySucceeded
					&& (PurchasedQty == 0)
					&& (TotalCost == 0)
					&& (BramInv->GetMoney() == BramGoldPreBuy);

				// Restore Garrick's apples cleanly
				GarrickInv->TryAddItemByTag(OakhavenTags::Item_Food_Apple, FMath::Max(10, GarrickApplesBefore));
			}

			// 29D. Guard Watchpost Claim Restoration: GuardPost_Watch_01 retains bRequireSmartObjectSlotClaim == true when TownNoticeBoard_01 exists
			const bool bGuardWatchpostClaimRestoredOk =
				IsValid(NoticeBoardProp)
				&& IsValid(GuardWatchPostProp)
				&& IsValid(GuardWatchPostAff)
				&& GuardWatchPostAff->bRequireSmartObjectSlotClaim;

			TMap<FString, FString> S29Extra;
			S29Extra.Add(TEXT("bilateral_debt_idempotency_ok"), bBilateralDebtIdempotencyOk ? TEXT("true") : TEXT("false"));
			S29Extra.Add(TEXT("locked_door_honesty_ok"), bLockedDoorHonestyOk ? TEXT("true") : TEXT("false"));
			S29Extra.Add(TEXT("zero_phantom_stock_ok"), bZeroPhantomStockOk ? TEXT("true") : TEXT("false"));
			S29Extra.Add(TEXT("guard_watchpost_claim_ok"), bGuardWatchpostClaimRestoredOk ? TEXT("true") : TEXT("false"));
			TelemetrySub->EmitEvent(
				TEXT("audit_scenario_29_v412_live_playtest_fixes"),
				TEXT("NPC_MT_DrunkardBram"),
				TEXT("Completed Scenario 29 EGA v4.1.2 Bilateral Debt Idempotency, Locked Door Honesty, Zero Phantom Stock & Guard Watchpost Claim"),
				S29Extra);

			if (!bBilateralDebtIdempotencyOk || !bLockedDoorHonestyOk || !bZeroPhantomStockOk || !bGuardWatchpostClaimRestoredOk)
			{
				TelemetrySub->EmitGameplayAnomaly(
					TEXT("scenario29_v412_live_playtest_fixes_failed"),
					TEXT("NPC_MT_DrunkardBram"),
					FString::Printf(TEXT("Scenario 29 failed: DebtIdemp=%d LockedDoor=%d ZeroPhantom=%d WatchpostClaim=%d"),
						bBilateralDebtIdempotencyOk ? 1 : 0,
						bLockedDoorHonestyOk ? 1 : 0,
						bZeroPhantomStockOk ? 1 : 0,
						bGuardWatchpostClaimRestoredOk ? 1 : 0));
			}
		}
		else
		{
			TelemetrySub->EmitGameplayAnomaly(
				TEXT("scenario29_prerequisites_missing"),
				NAME_None,
				TEXT("ToolsetRegistry, SocialGraph, Bram, Tom, or Garrick missing for Scenario 29"));
		}
	}

	// ============================================================================================
	// PART 5AA-5AC: Scenarios 30-32 — EGA v5 Epistemic Fog, Station Parity/Proposals/Receipts & SaveBridge Continuity
	// ============================================================================================
	MicroTownAuditSimInternal::RunScenario30_V5EpistemicFogAndScarceFlour(PlayWorld, TownDirector, TelemetrySub);
	MicroTownAuditSimInternal::RunScenario31_V5StationParityProposalAndReceipt(PlayWorld, TownDirector, TelemetrySub, PlayerChar, PlayerInv, AllTownNPCs);
	MicroTownAuditSimInternal::RunScenario32_V5SaveBridgeOrder65Continuity(PlayWorld, TownDirector, TelemetrySub, PlayerPC);

	// ============================================================================================
	// PART 6: Final Snapshot + Dump Complete Gameplay Audit Report (TXT + JSON + JSONL)
	// ============================================================================================
	TelemetrySub->ForceFlushWorldSnapshotNow(/*bAlsoAppendToJsonl=*/true);
	const FString ReportText = TelemetrySub->DumpGameplayAuditReportNow();
	const FString ReportTxtPath = TelemetrySub->GetGameplayAuditReportTxtPath();
	const FString ReportJsonPath = TelemetrySub->GetGameplayAuditReportJsonPath();
	const FString LiveJsonlPath = TelemetrySub->GetLiveJsonlFilePath();

	UE_LOG(LogOakhavenTown, Display, TEXT("[MicroTownAuditSim] REPORT_TXT=%s"), *ReportTxtPath);
	UE_LOG(LogOakhavenTown, Display, TEXT("[MicroTownAuditSim] REPORT_JSON=%s"), *ReportJsonPath);
	UE_LOG(LogOakhavenTown, Display, TEXT("[MicroTownAuditSim] LIVE_JSONL=%s"), *LiveJsonlPath);
	UE_LOG(LogOakhavenTown, Display, TEXT("[MicroTownAuditSim] TotalEmittedEvents=%d ReportChars=%d"),
		TelemetrySub->GetTotalEmittedEventCount(), ReportText.Len());

	AddInfo(FString::Printf(TEXT("MicroTown Gameplay Audit Report TXT: %s"), *ReportTxtPath));
	AddInfo(FString::Printf(TEXT("MicroTown Gameplay Audit Report JSON: %s"), *ReportJsonPath));
	AddInfo(FString::Printf(TEXT("MicroTown Gameplay Audit Live JSONL: %s"), *LiveJsonlPath));

	TestTrue(TEXT("Gameplay audit TXT report written to disk"), FPaths::FileExists(ReportTxtPath));
	TestTrue(TEXT("Gameplay audit JSON report written to disk"), FPaths::FileExists(ReportJsonPath));
	TestTrue(TEXT("Gameplay audit JSONL stream written to disk"), FPaths::FileExists(LiveJsonlPath));
	TestFalse(TEXT("Gameplay audit report text is non-empty"), ReportText.IsEmpty());
	TestTrue(TEXT("Gameplay audit report includes Section [7] Sovereignty audit"), ReportText.Contains(TEXT("[7]")));
	TestTrue(TEXT("Gameplay audit report includes Section [8] SimGAS Combat & Overnight Theft Audit"), ReportText.Contains(TEXT("[8]")));
	TestTrue(TEXT("Gameplay audit report includes Section [9] Calendar Rest Days, Corpse Loot & Emergent World Events"), ReportText.Contains(TEXT("[9]")));

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
