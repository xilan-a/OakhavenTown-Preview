// Copyright @Cooker Dev

#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"

#include "Actors/CB_EGAMicroTownActors.h"
#include "Actors/CB_EGATownNPCCharacter.h"
#include "Actors/C_SmartFurnitureActors.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/GWM_MapDataAsset.h"
#include "EmbodiedGameAgent/CB_EGACombatEscalationComponent.h"
#include "EmbodiedGameAgent/CB_EGACommitmentMapSubsystem.h"
#include "EmbodiedGameAgent/CB_EGADomainToolsets.h"
#include "EmbodiedGameAgent/CB_EGASocialGraphPortAdapter.h"
#include "EmbodiedGameAgent/CB_EmbodiedAgentAdapters.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/C_TownShowcaseGameMode.h"
#include "Framework/C_TownShowcasePlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagAssetInterface.h"
#include "HAL/IConsoleManager.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "OakhavenTownModule.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/CB_EGAWorldSovereigntyToolHandler.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_LiveTelemetryWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/SGAS_SocialGraphSubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/CGAS_Tags.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"

namespace OakhavenTownDirectorInternal
{
	static void EnsureOakhavenGWMMapBound(UWorld& InWorld)
	{
		const FString RawMapName = InWorld.GetMapName();
		const FString CleanMapName = UWorld::RemovePIEPrefix(RawMapName);
		const FString WorldName = InWorld.GetName();
		const FString OuterPkgName = InWorld.GetOutermost() ? InWorld.GetOutermost()->GetName() : FString();
		const bool bIsShowcaseGM = (InWorld.GetAuthGameMode<AC_TownShowcaseGameMode>() != nullptr);
		const bool bIsOakhavenMap = bIsShowcaseGM
			|| CleanMapName.Contains(TEXT("L_OakhavenTown"), ESearchCase::IgnoreCase)
			|| WorldName.Contains(TEXT("L_OakhavenTown"), ESearchCase::IgnoreCase)
			|| OuterPkgName.Contains(TEXT("L_OakhavenTown"), ESearchCase::IgnoreCase);

		UE_LOG(LogOakhavenTown, Display,
			TEXT("[OakhavenGWM] OnWorldBeginPlay check: RawMap='%s', CleanMap='%s', WorldName='%s', Outer='%s', IsShowcaseGM=%d, Match=%d"),
			*RawMapName, *CleanMapName, *WorldName, *OuterPkgName, bIsShowcaseGM ? 1 : 0, bIsOakhavenMap ? 1 : 0);

		if (!bIsOakhavenMap) return;

		UGWM_MapManagerSubsystem* MapSub = InWorld.GetSubsystem<UGWM_MapManagerSubsystem>();
		if (!IsValid(MapSub))
		{
			UE_LOG(LogOakhavenTown, Warning, TEXT("[OakhavenGWM] UGWM_MapManagerSubsystem unavailable in '%s'."), *RawMapName);
			return;
		}

		static const TCHAR* OakhavenMapAssetPath = TEXT("/Game/0_Cooker/OakhavenTown/Data/Map/DA_GWM_OakhavenTown.DA_GWM_OakhavenTown");
		UGWM_MapDataAsset* OakhavenMapData = LoadObject<UGWM_MapDataAsset>(nullptr, OakhavenMapAssetPath);
		if (!IsValid(OakhavenMapData))
		{
			UE_LOG(LogOakhavenTown, Warning, TEXT("[OakhavenGWM] Failed to LoadObject '%s'."), OakhavenMapAssetPath);
			return;
		}

		// 先同步预热切片贴图再触发 SetMapDataAsset，避免已构造的 MiniMap/WorldMap 在广播瞬间读不到纹理
		for (const FGWM_MapTileConfig& Tile : OakhavenMapData->MapTiles)
		{
			if (!Tile.TileTexture.IsNull()) Tile.TileTexture.LoadSynchronous();
		}
		if (!OakhavenMapData->PlaceholderTileTexture.IsNull()) OakhavenMapData->PlaceholderTileTexture.LoadSynchronous();

		MapSub->SetMapDataAsset(OakhavenMapData);
		MapSub->PreloadTileTexturesForAsset(OakhavenMapData);

		UE_LOG(LogOakhavenTown, Display,
			TEXT("[OakhavenGWM] Bound '%s' (Tiles=%d, Center=(%.0f,%.0f), Extent=(%.0f,%.0f))."),
			*OakhavenMapData->GetPathName(),
			OakhavenMapData->MapTiles.Num(),
			OakhavenMapData->GlobalMapBounds.Center.X,
			OakhavenMapData->GlobalMapBounds.Center.Y,
			OakhavenMapData->GlobalMapBounds.Extent.X,
			OakhavenMapData->GlobalMapBounds.Extent.Y);
	}
}

static FAutoConsoleCommandWithWorldAndArgs GEGAUseAgyCliConsoleCmd(
	TEXT("EGA.UseAgyCli"),
	TEXT("Toggle isolated local agy.exe CLI backend in PIE: EGA.UseAgyCli [1|0] [effort=low|medium|high] [optional_model]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World)) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		const bool bEnable = (Args.Num() == 0) || (FCString::Atoi(*Args[0]) != 0 && !Args[0].Equals(TEXT("false"), ESearchCase::IgnoreCase));
		const FString Effort = Args.IsValidIndex(1) ? Args[1] : FString();
		const FString Model = Args.IsValidIndex(2) ? Args[2] : FString();
		const bool bOk = Director->SetUseLocalAgyCliBackend(bEnable, Model, Effort);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.UseAgyCli] Enable=%d Effort='%s' Model='%s' -> Result=%d"),
			bEnable ? 1 : 0, *Effort, *Model, bOk ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGACleanupAgyCliConsoleCmd(
	TEXT("EGA.CleanupAgyCli"),
	TEXT("Flush cleanup of tracked ephemeral agy.exe conversations in the current PIE world."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& /*Args*/, UWorld* World)
	{
		if (!IsValid(World)) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		const int32 FlushedCount = Director->CleanupManagedAgyCliEphemeralConversations();
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.CleanupAgyCli] Flushed %d tracked ephemeral agy conversations."), FlushedCount);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGAAgyModelsConsoleCmd(
	TEXT("EGA.AgyModels"),
	TEXT("Print persistent agy acp status, current model/effort, and dynamically discovered models."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& /*Args*/, UWorld* World)
	{
		if (!IsValid(World)) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		UEGA_AgyCliBackendModule* Backend = IsValid(Director) ? Director->GetManagedAgyCliBackend() : nullptr;
		if (!IsValid(Backend))
		{
			UE_LOG(LogOakhavenTown, Warning, TEXT("[EGA.AgyModels] No managed agy CLI backend active. Run 'EGA.UseAgyCli 1' first."));
			return;
		}
		const FEGA_AgyCliConfigSnapshot Snap = Backend->GetLiveConfigSnapshot();
		TArray<FString> ModelIds;
		for (const FEGA_AgyCliModelOption& Opt : Snap.AvailableModels) ModelIds.Add(Opt.ModelId);
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[EGA.AgyModels] Status='%s' Ready=%d ActiveModel='%s' Effort='%s' ActiveSessions=%d CompletedTurns=%d BlockedTools=%d Models=[%s]"),
			*Snap.LastStatusText,
			Snap.bPersistentAcpReady ? 1 : 0,
			Snap.ActiveModelId.IsEmpty() ? TEXT("<default>") : *Snap.ActiveModelId,
			*Snap.ActiveEffortLevel,
			Snap.ActiveSessionCount,
			Snap.TotalCompletedAcpTurns,
			Snap.DeniedToolPermissionCount,
			*FString::Join(ModelIds, TEXT(", ")));
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGASetModelConsoleCmd(
	TEXT("EGA.SetModel"),
	TEXT("Set player-preferred AGY CLI model & optional effort: EGA.SetModel <model_id|default> [low|medium|high|xhigh]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World)) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		FString ModelArg = Args.IsValidIndex(0) ? Args[0].TrimStartAndEnd() : FString();
		if (ModelArg.Equals(TEXT("default"), ESearchCase::IgnoreCase) || ModelArg.Equals(TEXT("none"), ESearchCase::IgnoreCase))
		{
			ModelArg.Reset();
		}
		const FString EffortArg = Args.IsValidIndex(1) ? Args[1].TrimStartAndEnd() : FString();
		const bool bOk = Director->SetManagedAgyCliModelAndEffort(ModelArg, EffortArg, true);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.SetModel] Model='%s' Effort='%s' -> Ok=%d"),
			ModelArg.IsEmpty() ? TEXT("<default>") : *ModelArg, *EffortArg, bOk ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGASetEffortConsoleCmd(
	TEXT("EGA.SetEffort"),
	TEXT("Set player-preferred AGY CLI reasoning effort: EGA.SetEffort <low|medium|high|xhigh>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World) || Args.IsEmpty()) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		UEGA_AgyCliBackendModule* Backend = Director->GetManagedAgyCliBackend();
		const FString CurrentModel = IsValid(Backend) ? Backend->OptionalModelFlag : FString();
		const bool bOk = Director->SetManagedAgyCliModelAndEffort(CurrentModel, Args[0], true);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.SetEffort] Effort='%s' -> Ok=%d"), *Args[0], bOk ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGAAgySettingsOverlayConsoleCmd(
	TEXT("EGA.AgySettings"),
	TEXT("Toggle the L_EGA_MicroTown 4-mode LLM backend & Ping settings panel (also bound to F9 in L_EGA_MicroTown)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& /*Args*/, UWorld* World)
	{
		if (!IsValid(World)) return;
		if (!UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(World))
		{
			UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.AgySettings] Scoped to L_EGA_MicroTown only; ignored in map '%s'."), *World->GetMapName());
			return;
		}
		if (AC_TownShowcasePlayerController* ShowcasePC = Cast<AC_TownShowcasePlayerController>(World->GetFirstPlayerController()))
		{
			ShowcasePC->ToggleAgySettingsOverlay();
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGASetHourConsoleCmd(
	TEXT("EGA.SetHour"),
	TEXT("Set UDSC world hour of day (0-24, decimals allowed e.g. 7.5 = 07:30): EGA.SetHour <0-24>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World) || Args.IsEmpty()) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		const float TargetHour = FCString::Atof(*Args[0]);
		const bool bOk = Director->SetWorldHourOfDay(TargetHour);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.SetHour] Hour=%.2f -> Ok=%d"), TargetHour, bOk ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGASkipHoursConsoleCmd(
	TEXT("EGA.SkipHours"),
	TEXT("Skip UDSC clock forward/backward by delta hours (auto-advances day & triggers EGA sleep rumination past 24:00): EGA.SkipHours <delta>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World) || Args.IsEmpty()) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		const float DeltaHours = FCString::Atof(*Args[0]);
		const bool bOk = Director->SkipWorldHours(DeltaHours);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.SkipHours] Delta=%.2f -> Ok=%d"), DeltaHours, bOk ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GEGATimeScaleConsoleCmd(
	TEXT("EGA.TimeScale"),
	TEXT("Set UDSC clock speed multiplier (0=pause, 1=default MicroTown pace, 2=2x): EGA.TimeScale <mult>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic([](const TArray<FString>& Args, UWorld* World)
	{
		if (!IsValid(World) || Args.IsEmpty()) return;
		UCB_EGATownDirectorWorldSubsystem* Director = World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>();
		if (!IsValid(Director)) return;
		const float Scale = FCString::Atof(*Args[0]);
		const bool bOk = Director->SetWorldTimeScale(Scale);
		UE_LOG(LogOakhavenTown, Display, TEXT("[EGA.TimeScale] Scale=%.2f -> Ok=%d"), Scale, bOk ? 1 : 0);
	}));

namespace OakhavenTownDirectorClockInternal
{
	static const FName MicroTownStartupPauseReason(TEXT("EGA_MicroTownStartupOverlay"));
}

UCB_EGATownDirectorWorldSubsystem* UCB_EGATownDirectorWorldSubsystem::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	return World ? World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>() : nullptr;
}

bool UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(const UWorld* World)
{
	if (!IsValid(World)) return false;
	const FString CleanMapName = UWorld::RemovePIEPrefix(World->GetMapName());
	if (CleanMapName.Contains(TEXT("L_EGA_MicroTown"), ESearchCase::IgnoreCase)) return true;
	if (World->GetName().Contains(TEXT("L_EGA_MicroTown"), ESearchCase::IgnoreCase)) return true;
	if (World->GetOutermost() && World->GetOutermost()->GetName().Contains(TEXT("L_EGA_MicroTown"), ESearchCase::IgnoreCase)) return true;

	for (TActorIterator<ACB_EGAMicroTownDirectorActor> It(World); It; ++It)
	{
		if (IsValid(*It)) return true;
	}
	return false;
}

bool UCB_EGATownDirectorWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World) return false;
	return World->IsGameWorld();
}

void UCB_EGATownDirectorWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// 服务端与客户端统一为橡木港关卡绑定专属 GWM 地图数据资产（避免回退到主工程默认测试图）
	OakhavenTownDirectorInternal::EnsureOakhavenGWMMapBound(InWorld);

	if (InWorld.GetNetMode() == NM_Client) return;

	CachedBaselineFeatureConfig = UEGA_DeveloperSettings::GetActiveConfig();
	bAwaitingStartupBackendConfirmation = ShouldDeferStartupUntilPlayerConfirms(InWorld);
	if (IsMicroTownWorld(&InWorld) && !GIsAutomationTesting)
	{
		ConfigureMicroTownUDSCClockIfNeeded(/*bResetToMorningStart=*/true);
		if (bAwaitingStartupBackendConfirmation)
		{
			SetMicroTownStartupClockPaused(true);
		}
	}
	if (bAwaitingStartupBackendConfirmation)
	{
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[TownDirector] PIE startup LLM gate armed: deferring automatic NPC LLM startup until player confirms backend in startup overlay."));
	}

	if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(&InWorld))
	{
		DayAdvancedHandle = UDSCSub->OnDayAdvancedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleGlobalDayAdvanced);
	}

	ActorSpawnedHandle = InWorld.AddOnActorSpawnedHandler(
		FOnActorSpawned::FDelegate::CreateUObject(this, &UCB_EGATownDirectorWorldSubsystem::HandleWorldActorSpawned));
	UnseenTheftReportedHandle = UEGA_LiveTelemetryWorldSubsystem::OnUnseenTheftReported().AddWeakLambda(
		this,
		[this](UWorld* EventWorld, const FEGA_UnseenTheftReport& Report)
		{
			if (EventWorld != GetWorld() || !IsWorldAuthoritative()) return;
			RecordUnseenTheft(
				Report.OwnerNPCId,
				Report.PropOrActorId,
				Report.ItemTag,
				Report.ItemDisplayName,
				FMath::Max(1, Report.MissingQuantity),
				/*bAlsoDeductOwnerShopInventory=*/true);
		});
	BindAllSmartPropStockDelegates();
	BindWorldEconomyPortCallbacks();
	BindV4HostParityDelegates();

	// Only auto-register OakhavenTown's sovereignty handler in actual MicroTown/Oakhaven worlds
	// so isolated EmbodiedGameAgentTests transient worlds keep exact external tool handler counts
	// (RegisterTownNPC still lazily registers if an ACB_EGATownNPCCharacter spawns in a unit test).
	const FString CleanMapName = UWorld::RemovePIEPrefix(InWorld.GetMapName());
	const bool bIsTownShowcaseMap = IsMicroTownWorld(&InWorld)
		|| (InWorld.GetAuthGameMode<AC_TownShowcaseGameMode>() != nullptr)
		|| CleanMapName.Contains(TEXT("L_OakhavenTown"), ESearchCase::IgnoreCase);
	if (bIsTownShowcaseMap)
	{
		EnsureWorldSovereigntyToolHandlerRegistered();
	}
}

void UCB_EGATownDirectorWorldSubsystem::Deinitialize()
{
	StopDirectorLoop();
	SetMicroTownStartupClockPaused(false);
	UnbindMicroTownClockStopDelegate();
	bAdvancingMicroTownDay = false;
	bMicroTownClockConfigured = false;
	LastLoggedDailyPhaseIndex = INDEX_NONE;

	if (IsValid(WorldSovereigntyToolHandler))
	{
		WorldSovereigntyToolHandler->ShutdownForWorld();
		WorldSovereigntyToolHandler = nullptr;
	}
	UnbindWorldEconomyPortCallbacks();
	UnbindV4HostParityDelegates();
	UnbindAllSmartPropStockDelegates();
	UnbindPeerDialogueFollowUp();
	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		if (ACB_EGATownNPCCharacter* NPC = WeakNPC.Get()) UnbindTownNPCEscalationDelegates(NPC);
	}
	NPCIncapacitatedHandles.Reset();
	NPCWarningCalloutHandles.Reset();

	if (UnseenTheftReportedHandle.IsValid())
	{
		UEGA_LiveTelemetryWorldSubsystem::OnUnseenTheftReported().Remove(UnseenTheftReportedHandle);
		UnseenTheftReportedHandle.Reset();
	}
	if (UWorld* World = GetWorld())
	{
		if (ActorSpawnedHandle.IsValid()) World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);

		if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(World))
		{
			if (DayAdvancedHandle.IsValid()) UDSCSub->OnDayAdvancedNative.Remove(DayAdvancedHandle);
		}

		// 释放 GameInstance 级 InferencePool 上指向本 World 对象的保底后端/本地 agy CLI 后端，杜绝切图/PIE 世界 GC 泄漏
		if (UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(World))
		{
			UObject* CurrentBackendObj = PoolSub->GetCustomLLMBackend().GetObject();
			if ((IsValid(FallbackScenarioSimBackend) && CurrentBackendObj == FallbackScenarioSimBackend)
				|| (IsValid(ManagedAgyCliBackend) && CurrentBackendObj == ManagedAgyCliBackend))
			{
				PoolSub->ClearCustomLLMBackend();
			}
			if (bModifiedRuntimeApiKeyOverride)
			{
				PoolSub->ClearRuntimeApiKeyOverride();
			}
		}
	}

	if (bHasAppliedDirectorConfigOverride)
	{
		if (PriorRuntimeConfigOverride.IsSet())
		{
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(PriorRuntimeConfigOverride.GetValue());
		}
		else
		{
			UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
		}
		PriorRuntimeConfigOverride.Reset();
		bHasAppliedDirectorConfigOverride = false;
	}
	bModifiedRuntimeApiKeyOverride = false;
	bAwaitingStartupBackendConfirmation = false;
	bHasActiveLaunchPreferences = false;

	if (IsValid(ManagedAgyCliBackend))
	{
		ManagedAgyCliBackend->CancelAllActiveProcesses();
		ManagedAgyCliBackend->FlushTrackedEphemeralConversationsCleanup();
	}

	ActorSpawnedHandle.Reset();
	DayAdvancedHandle.Reset();
	RegisteredNPCs.Reset();
	PatrolCursorByNPC.Reset();
	NextRoutineWorldTimeByNPC.Reset();
	PermanentlyDeceasedNPCIds.Reset();
	LastGarrickRestockDay = 0;
	bGarrickRestockDelayedByRain = false;
	CurrentMarketPriceMultiplier = 1.0f;
	LastEconomyTickWorldSeconds = 0.0;
	LastProductionCycleWorldSeconds = -100.0;
	LastRainDelayBarkDay = 0;
	DebtSequenceCounter = 0;
	LastTomShortageBarkWorldSeconds = -100.0;
	LastOrinShortageBarkWorldSeconds = -100.0;
	PendingUnseenThefts.Reset();
	DiscoveredTheftSummaries.Reset();
	TotalPeerFollowUpActionsExecuted = 0;
	TotalUnconsciousBodyLootEvents = 0;
	TotalLawConfiscationEvents = 0;
	TotalNoticeBoardIgnitions = 0;
	TotalGuardInterrogations = 0;
	PendingEmbodiedArrivalTasks.Empty();
	FallbackScenarioSimBackend = nullptr;
	ManagedAgyCliBackend = nullptr;

	Super::Deinitialize();
}

void UCB_EGATownDirectorWorldSubsystem::RegisterTownNPC(ACB_EGATownNPCCharacter* TownNPC)
{
	if (!IsValid(TownNPC)) return;
	if (!IsWorldAuthoritative()) return;

	RegisteredNPCs.AddUnique(TownNPC);
	SyncNPCWalletToAgentVitalNeeds(TownNPC);
	BindTownNPCEscalationDelegates(TownNPC);
	BindAllSmartPropStockDelegates();
	BindWorldEconomyPortCallbacks();
	BindV4HostParityDelegates();
	EnsureWorldSovereigntyToolHandlerRegistered();
	SeedCharacterCardInitialSocialEdges(TownNPC);
	if (UCB_EGASocialGraphPortAdapter* SocialAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundSocialGraphAdapter(GetWorld()))
	{
		SocialAdapter->BindNPCSimStatIgnition(TownNPC, ResolveNPCIdForActor(TownNPC));
	}

	if (bAwaitingStartupBackendConfirmation) return;

	EnsureBackendReady(true);
	StartDirectorLoopIfNeeded();
}

void UCB_EGATownDirectorWorldSubsystem::UnregisterTownNPC(ACB_EGATownNPCCharacter* TownNPC)
{
	UnbindTownNPCEscalationDelegates(TownNPC);

	RegisteredNPCs.RemoveAll([TownNPC](const TWeakObjectPtr<ACB_EGATownNPCCharacter>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == TownNPC;
	});
	PatrolCursorByNPC.Remove(TownNPC);
	NextRoutineWorldTimeByNPC.Remove(TownNPC);

	if (RegisteredNPCs.IsEmpty()) StopDirectorLoop();
}

void UCB_EGATownDirectorWorldSubsystem::EnsureBackendReady(bool bAllowOfflineScenarioSimFallback)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;
	BindAllSmartPropStockDelegates();
	BindWorldEconomyPortCallbacks();
	BindV4HostParityDelegates();
	if (bAwaitingStartupBackendConfirmation) return;

	if (!bMemorySessionEnsured)
	{
		if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
		{
			if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();
			bMemorySessionEnsured = true;
		}
	}

	UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(World);
	if (!IsValid(PoolSub)) return;

	// Never override an explicitly mounted custom backend or automation test mock dispatch.
	if (PoolSub->GetCustomLLMBackend().GetObject() != nullptr || PoolSub->HasMockInferenceDispatch()) return;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();

	// When configured to prefer local agy.exe CLI in interactive PIE/Game (skipped during headless automation tests),
	// mount an isolated UEGA_AgyCliBackendModule with dedicated --project namespace and auto-cleanup.
	if (!GIsAutomationTesting && Config.CloudEndpoint.bPreferLocalAgyCliBackend)
	{
		if (SetUseLocalAgyCliBackend(true)) return;
	}

	if (!bAllowOfflineScenarioSimFallback) return;

	if (!Config.CloudEndpoint.ApiBaseUrl.TrimStartAndEnd().IsEmpty()) return;

	if (!IsValid(FallbackScenarioSimBackend))
	{
		FallbackScenarioSimBackend = NewObject<UEGA_ScenarioSimBackendModule>(this);
	}
	PoolSub->SetCustomLLMBackend(FallbackScenarioSimBackend);
}

bool UCB_EGATownDirectorWorldSubsystem::SetUseLocalAgyCliBackend(
	bool bEnable,
	const FString& OptionalModel,
	const FString& OptionalEffort)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return false;

	UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(World);
	if (!IsValid(PoolSub)) return false;

	if (!bEnable)
	{
		if (IsValid(ManagedAgyCliBackend))
		{
			ManagedAgyCliBackend->CancelAllActiveProcesses();
			ManagedAgyCliBackend->FlushTrackedEphemeralConversationsCleanup();
			if (PoolSub->GetCustomLLMBackend().GetObject() == ManagedAgyCliBackend)
			{
				PoolSub->ClearCustomLLMBackend();
			}
		}
		return true;
	}

	if (!UEGA_AgyCliBackendModule::IsSystemAgyCliInstalled())
	{
		UE_LOG(LogOakhavenTown, Warning,
			TEXT("[TownDirector] Cannot mount local agy CLI backend: 'agy.exe' was not found on PATH."));
		return false;
	}

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	if (!IsValid(ManagedAgyCliBackend))
	{
		ManagedAgyCliBackend = NewObject<UEGA_AgyCliBackendModule>(this, TEXT("TownDirectorAgyCliBackend"));
	}

	// Honor player-saved local preferences in GameUserSettings.ini first, falling back to DefaultGame.ini defaults.
	FString SavedModelId;
	FString SavedEffort;
	bool bSavedPersistentAcp = Config.CloudEndpoint.bUsePersistentAgyAcpServer;
	const bool bHasPlayerPrefs = UEGA_AgyCliBackendModule::LoadPlayerAgyCliPreferences(SavedModelId, SavedEffort, bSavedPersistentAcp);

	const FString DefaultModel = bHasPlayerPrefs ? SavedModelId : Config.CloudEndpoint.AgyCliOptionalModel.TrimStartAndEnd();
	const FString DefaultEffort = (bHasPlayerPrefs && !SavedEffort.IsEmpty())
		? SavedEffort
		: (Config.CloudEndpoint.AgyCliEffortLevel.TrimStartAndEnd().IsEmpty() ? TEXT("low") : Config.CloudEndpoint.AgyCliEffortLevel);

	ManagedAgyCliBackend->IsolatedProjectId = Config.CloudEndpoint.AgyCliIsolatedProjectId.TrimStartAndEnd().IsEmpty()
		? TEXT("EGA_Ephemeral_Runtime")
		: Config.CloudEndpoint.AgyCliIsolatedProjectId.TrimStartAndEnd();
	ManagedAgyCliBackend->IsolatedAcpAppDataDirName = Config.CloudEndpoint.AgyAcpIsolatedAppDataDirName.TrimStartAndEnd().IsEmpty()
		? TEXT("antigravity-ega-ephemeral")
		: Config.CloudEndpoint.AgyAcpIsolatedAppDataDirName.TrimStartAndEnd();
	ManagedAgyCliBackend->bUsePersistentAcpServer = bHasPlayerPrefs ? bSavedPersistentAcp : Config.CloudEndpoint.bUsePersistentAgyAcpServer;
	ManagedAgyCliBackend->bDenyAllAcpToolPermissionRequests = true;
	ManagedAgyCliBackend->EffortLevel = OptionalEffort.TrimStartAndEnd().IsEmpty() ? DefaultEffort : OptionalEffort.TrimStartAndEnd();
	ManagedAgyCliBackend->OptionalModelFlag = OptionalModel.TrimStartAndEnd().IsEmpty() ? DefaultModel : OptionalModel.TrimStartAndEnd();
	ManagedAgyCliBackend->bAutoCleanupEphemeralConversations = Config.CloudEndpoint.bAgyCliAutoCleanupEphemeralConversations;
	ManagedAgyCliBackend->bCleanupDiskArtifactsWhenApiUnavailable = true;
	ManagedAgyCliBackend->bRecordEphemeralLedger = true;
	ManagedAgyCliBackend->bUseStreamJsonOutputFormat = true;
	ManagedAgyCliBackend->bEnforceJsonSchemaFlag = false;

	PoolSub->SetCustomLLMBackend(ManagedAgyCliBackend);

	// Pre-warm the persistent `agy acp --stdio` server silently off GameThread so the 1-time warmup finishes
	// before the player interacts with the first NPC (~22ms per subsequent isolated session!).
	if (ManagedAgyCliBackend->bUsePersistentAcpServer)
	{
		ManagedAgyCliBackend->WarmupPersistentAcpServerAsync();
	}

	ActiveLaunchPreferences = GetInitialLaunchPreferences();
	ActiveLaunchPreferences.SelectedMode = EEGA_LLMBackendLaunchMode::LocalAgyCli;
	ActiveLaunchPreferences.AgyModelId = ManagedAgyCliBackend->OptionalModelFlag;
	ActiveLaunchPreferences.AgyEffortLevel = ManagedAgyCliBackend->EffortLevel;
	ActiveLaunchPreferences.bAgyUsePersistentAcp = ManagedAgyCliBackend->bUsePersistentAcpServer;
	bHasActiveLaunchPreferences = true;
	if (bAwaitingStartupBackendConfirmation)
	{
		ReleaseStartupGateAndStartDirectorIfNeeded();
	}

	UE_LOG(LogOakhavenTown, Display,
		TEXT("[TownDirector] Mounted isolated agy CLI backend (PersistentACP=%d, AppData='%s', Project='%s', Effort='%s', Model='%s', AutoCleanup=%d)."),
		ManagedAgyCliBackend->bUsePersistentAcpServer ? 1 : 0,
		*ManagedAgyCliBackend->IsolatedAcpAppDataDirName,
		*ManagedAgyCliBackend->IsolatedProjectId,
		*ManagedAgyCliBackend->EffortLevel,
		ManagedAgyCliBackend->OptionalModelFlag.IsEmpty() ? TEXT("<default>") : *ManagedAgyCliBackend->OptionalModelFlag,
		ManagedAgyCliBackend->bAutoCleanupEphemeralConversations ? 1 : 0);
	return true;
}

int32 UCB_EGATownDirectorWorldSubsystem::CleanupManagedAgyCliEphemeralConversations()
{
	if (!IsValid(ManagedAgyCliBackend)) return 0;
	return ManagedAgyCliBackend->FlushTrackedEphemeralConversationsCleanup();
}

bool UCB_EGATownDirectorWorldSubsystem::SetManagedAgyCliModelAndEffort(
	const FString& InModelId,
	const FString& InEffortLevel,
	bool bPersistToUserSettings)
{
	if (!IsValid(ManagedAgyCliBackend))
	{
		UEGA_AgyCliBackendModule::SavePlayerAgyCliPreferences(InModelId, InEffortLevel, true);
		return SetUseLocalAgyCliBackend(true, InModelId, InEffortLevel);
	}
	return ManagedAgyCliBackend->SetSelectedModelAndEffort(InModelId, InEffortLevel, bPersistToUserSettings);
}

bool UCB_EGATownDirectorWorldSubsystem::ShouldDeferStartupUntilPlayerConfirms(const UWorld& InWorld) const
{
	if (GIsAutomationTesting) return false;
	if (!InWorld.IsGameWorld()) return false;
	if (InWorld.GetNetMode() == NM_Client || InWorld.GetNetMode() == NM_DedicatedServer) return false;
	return IsMicroTownWorld(&InWorld);
}

FEGA_PlayerLLMBackendPreferences UCB_EGATownDirectorWorldSubsystem::GetInitialLaunchPreferences() const
{
	if (bHasActiveLaunchPreferences) return ActiveLaunchPreferences;

	const FEGA_FeatureConfig& BaseCfg = bHasAppliedDirectorConfigOverride
		? CachedBaselineFeatureConfig
		: UEGA_DeveloperSettings::GetActiveConfig();
	FEGA_PlayerLLMBackendPreferences Prefs = UEGA_AgyCliBackendModule::BuildDefaultLaunchPreferencesFromConfig(BaseCfg);
	UEGA_AgyCliBackendModule::LoadPlayerLLMLaunchPreferences(Prefs);
	return Prefs;
}

FString UCB_EGATownDirectorWorldSubsystem::GetActiveBackendSummaryText() const
{
	if (bAwaitingStartupBackendConfirmation) return TEXT("启动状态：等待玩家确认后端配置（NPC 自动推理已暂挂，零额外 LLM 调用；可先 Ping 测试）");
	if (!bHasActiveLaunchPreferences) return TEXT("当前状态：默认后端运行中（可随时切换模式并实时生效）");
	switch (ActiveLaunchPreferences.SelectedMode)
	{
	case EEGA_LLMBackendLaunchMode::OfflineNoLLM:
		return TEXT("当前后端：1. 无 LLM（离线 ScenarioSim 仿真，零网络/零CLI）");
	case EEGA_LLMBackendLaunchMode::LocalAgyCli:
		return FString::Printf(TEXT("当前后端：2. 本地 agy cli（模型=%s，思考=%s，常驻ACP=%s）"),
			ActiveLaunchPreferences.AgyModelId.IsEmpty() ? TEXT("<本机默认>") : *ActiveLaunchPreferences.AgyModelId,
			*ActiveLaunchPreferences.AgyEffortLevel,
			ActiveLaunchPreferences.bAgyUsePersistentAcp ? TEXT("开") : TEXT("关"));
	case EEGA_LLMBackendLaunchMode::RemoteColab:
		return FString::Printf(TEXT("当前后端：3. 远端 Colab（%s | 模型=%s）"),
			*ActiveLaunchPreferences.ColabApiBaseUrl,
			*ActiveLaunchPreferences.ColabModelName);
	case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:
		return FString::Printf(TEXT("当前后端：4. APIKey OpenAI 兼容（%s | 模型=%s）"),
			*ActiveLaunchPreferences.ApiKeyBaseUrl,
			*ActiveLaunchPreferences.ApiKeyModelName);
	default:
		return TEXT("当前后端：离线仿真");
	}
}

UEGA_AgyCliBackendModule* UCB_EGATownDirectorWorldSubsystem::EnsureManagedAgyCliBackendInstance(bool bApplyCurrentPrefs)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return nullptr;

	if (!IsValid(ManagedAgyCliBackend))
	{
		ManagedAgyCliBackend = NewObject<UEGA_AgyCliBackendModule>(this, TEXT("TownDirectorAgyCliBackend"));
	}
	if (!IsValid(ManagedAgyCliBackend)) return nullptr;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	ManagedAgyCliBackend->IsolatedProjectId = Config.CloudEndpoint.AgyCliIsolatedProjectId.TrimStartAndEnd().IsEmpty()
		? TEXT("EGA_Ephemeral_Runtime")
		: Config.CloudEndpoint.AgyCliIsolatedProjectId.TrimStartAndEnd();
	ManagedAgyCliBackend->IsolatedAcpAppDataDirName = Config.CloudEndpoint.AgyAcpIsolatedAppDataDirName.TrimStartAndEnd().IsEmpty()
		? TEXT("antigravity-ega-ephemeral")
		: Config.CloudEndpoint.AgyAcpIsolatedAppDataDirName.TrimStartAndEnd();
	ManagedAgyCliBackend->bDenyAllAcpToolPermissionRequests = true;
	ManagedAgyCliBackend->bAutoCleanupEphemeralConversations = Config.CloudEndpoint.bAgyCliAutoCleanupEphemeralConversations;
	ManagedAgyCliBackend->bCleanupDiskArtifactsWhenApiUnavailable = true;
	ManagedAgyCliBackend->bRecordEphemeralLedger = true;
	ManagedAgyCliBackend->bUseStreamJsonOutputFormat = true;
	ManagedAgyCliBackend->bEnforceJsonSchemaFlag = false;

	if (bApplyCurrentPrefs)
	{
		const FEGA_PlayerLLMBackendPreferences CurrentPrefs = GetInitialLaunchPreferences();
		ManagedAgyCliBackend->bUsePersistentAcpServer = CurrentPrefs.bAgyUsePersistentAcp;
		ManagedAgyCliBackend->OptionalModelFlag = CurrentPrefs.AgyModelId;
		ManagedAgyCliBackend->EffortLevel = CurrentPrefs.AgyEffortLevel.IsEmpty() ? TEXT("low") : CurrentPrefs.AgyEffortLevel;
	}
	return ManagedAgyCliBackend;
}

bool UCB_EGATownDirectorWorldSubsystem::ApplyLaunchBackendConfiguration(
	const FEGA_PlayerLLMBackendPreferences& InPrefs,
	const FString& OptionalTransientApiKey,
	bool bPersistNonSecretPreferences,
	FString& OutFeedbackMessage)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		OutFeedbackMessage = TEXT("仅服务端/房主允许修改权威 LLM 后端配置。");
		return false;
	}

	UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(World);
	if (!IsValid(PoolSub))
	{
		OutFeedbackMessage = TEXT("UEGA_InferencePoolSubsystem 不可用，无法应用后端配置。");
		return false;
	}

	// Validate prerequisites before mutating runtime state
	if (InPrefs.SelectedMode == EEGA_LLMBackendLaunchMode::LocalAgyCli)
	{
		if (!UEGA_AgyCliBackendModule::IsSystemAgyCliInstalled())
		{
			OutFeedbackMessage = TEXT("未在本机 PATH 或默认目录检测到 agy.exe，请安装后重试或改选其他模式。");
			return false;
		}
	}
	else if (InPrefs.SelectedMode == EEGA_LLMBackendLaunchMode::RemoteColab)
	{
		if (InPrefs.ColabApiBaseUrl.TrimStartAndEnd().IsEmpty())
		{
			OutFeedbackMessage = TEXT("请填写远端 Colab 的 ApiBaseUrl（例如 https://xxxx.trycloudflare.com/v1）。");
			return false;
		}
	}
	else if (InPrefs.SelectedMode == EEGA_LLMBackendLaunchMode::ApiKeyOpenAI)
	{
		if (InPrefs.ApiKeyBaseUrl.TrimStartAndEnd().IsEmpty())
		{
			OutFeedbackMessage = TEXT("请填写 OpenAI 兼容接口的 ApiBaseUrl（例如 https://api.openai.com/v1）。");
			return false;
		}
	}

	if (!bHasAppliedDirectorConfigOverride)
	{
		PriorRuntimeConfigOverride = UEGA_DeveloperSettings::GetRuntimeConfigOverride();
		CachedBaselineFeatureConfig = UEGA_DeveloperSettings::GetActiveConfig();
		bHasAppliedDirectorConfigOverride = true;
	}

	const FEGA_FeatureConfig NewConfig = UEGA_AgyCliBackendModule::BuildFeatureConfigForLaunchPreferences(
		CachedBaselineFeatureConfig,
		InPrefs);
	UEGA_DeveloperSettings::SetRuntimeConfigOverride(NewConfig);

	// Stop managed AGY backend cleanly if switching away from LocalAgyCli
	if (InPrefs.SelectedMode != EEGA_LLMBackendLaunchMode::LocalAgyCli && IsValid(ManagedAgyCliBackend))
	{
		ManagedAgyCliBackend->CancelAllActiveProcesses();
		ManagedAgyCliBackend->FlushTrackedEphemeralConversationsCleanup();
		if (PoolSub->GetCustomLLMBackend().GetObject() == ManagedAgyCliBackend)
		{
			PoolSub->ClearCustomLLMBackend();
		}
	}

	switch (InPrefs.SelectedMode)
	{
	case EEGA_LLMBackendLaunchMode::OfflineNoLLM:
		UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
			PoolSub, InPrefs.SelectedMode, FString(), FString(),
			bHasActiveLaunchPreferences, ActiveLaunchPreferences.SelectedMode, ActiveLaunchPreferences.ApiKeyBaseUrl);
		bModifiedRuntimeApiKeyOverride = true;
		if (!IsValid(FallbackScenarioSimBackend))
		{
			FallbackScenarioSimBackend = NewObject<UEGA_ScenarioSimBackendModule>(this, TEXT("TownDirectorOfflineScenarioSim"));
		}
		PoolSub->SetCustomLLMBackend(FallbackScenarioSimBackend);
		OutFeedbackMessage = TEXT("已切换至「无 LLM (离线仿真 ScenarioSim)」，零外呼且已启动小镇体验。");
		break;

	case EEGA_LLMBackendLaunchMode::LocalAgyCli:
	{
		UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
			PoolSub, InPrefs.SelectedMode, FString(), FString(),
			bHasActiveLaunchPreferences, ActiveLaunchPreferences.SelectedMode, ActiveLaunchPreferences.ApiKeyBaseUrl);
		bModifiedRuntimeApiKeyOverride = true;
		UEGA_AgyCliBackendModule* Agy = EnsureManagedAgyCliBackendInstance(/*bApplyCurrentPrefs=*/false);
		if (!IsValid(Agy))
		{
			OutFeedbackMessage = TEXT("创建本地 agy CLI 后端实例失败。");
			return false;
		}
		Agy->SetSelectedModelAndEffort(InPrefs.AgyModelId, InPrefs.AgyEffortLevel, /*bPersistToUserSettings=*/false);
		Agy->SetPersistentAcpModeEnabled(InPrefs.bAgyUsePersistentAcp, /*bPersistToUserSettings=*/false);
		PoolSub->SetCustomLLMBackend(Agy);
		if (Agy->bUsePersistentAcpServer)
		{
			Agy->WarmupPersistentAcpServerAsync();
		}
		OutFeedbackMessage = FString::Printf(
			TEXT("已切换至「本地 agy cli」（模型=%s，思考=%s，常驻ACP=%s）。"),
			Agy->OptionalModelFlag.IsEmpty() ? TEXT("<本机默认>") : *Agy->OptionalModelFlag,
			*Agy->EffortLevel,
			Agy->bUsePersistentAcpServer ? TEXT("开") : TEXT("关"));
		break;
	}

	case EEGA_LLMBackendLaunchMode::RemoteColab:
		PoolSub->ClearCustomLLMBackend();
		UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
			PoolSub, InPrefs.SelectedMode, NewConfig.CloudEndpoint.ApiBaseUrl, FString(),
			bHasActiveLaunchPreferences, ActiveLaunchPreferences.SelectedMode, ActiveLaunchPreferences.ApiKeyBaseUrl);
		bModifiedRuntimeApiKeyOverride = true;
		OutFeedbackMessage = FString::Printf(
			TEXT("已切换至「远端 Colab」（%s | 模型=%s | System1=%s）。"),
			*NewConfig.CloudEndpoint.ApiBaseUrl,
			*NewConfig.CloudEndpoint.ModelName,
			*UEGA_AgyCliBackendModule::System1ModeToConfigString(NewConfig.SensoryAndAntiAbuse.System1BackendMode));
		break;

	case EEGA_LLMBackendLaunchMode::ApiKeyOpenAI:
	{
		PoolSub->ClearCustomLLMBackend();
		const FString TrimmedKey = OptionalTransientApiKey.TrimStartAndEnd();
		const bool bPreservedExisting = UEGA_AgyCliBackendModule::ApplyTransientApiKeyPolicyForLaunchMode(
			PoolSub, InPrefs.SelectedMode, NewConfig.CloudEndpoint.ApiBaseUrl, TrimmedKey,
			bHasActiveLaunchPreferences, ActiveLaunchPreferences.SelectedMode, ActiveLaunchPreferences.ApiKeyBaseUrl);
		bModifiedRuntimeApiKeyOverride = true;
		const bool bHasResolvedKey = !PoolSub->ResolveEffectiveApiKeyForUrl(NewConfig.CloudEndpoint.ApiBaseUrl, NewConfig).IsEmpty();
		const FString KeyLabel = !TrimmedKey.IsEmpty()
			? TEXT("已内存瞬态绑定")
			: (bPreservedExisting && bHasResolvedKey
				? TEXT("保留当前源已绑定密钥")
				: FString::Printf(TEXT("环境变量 %s"), *NewConfig.CloudEndpoint.ApiKeyEnvVarName));
		OutFeedbackMessage = FString::Printf(
			TEXT("已切换至「APIKey OpenAI 兼容」（%s | 模型=%s | 密钥=%s）。"),
			*NewConfig.CloudEndpoint.ApiBaseUrl,
			*NewConfig.CloudEndpoint.ModelName,
			*KeyLabel);
		break;
	}
	}

	if (bPersistNonSecretPreferences)
	{
		// Strictly non-secret preferences only — OptionalTransientApiKey is NEVER passed or saved!
		UEGA_AgyCliBackendModule::SavePlayerLLMLaunchPreferences(InPrefs);
	}

	ActiveLaunchPreferences = InPrefs;
	bHasActiveLaunchPreferences = true;
	ReleaseStartupGateAndStartDirectorIfNeeded();

	UE_LOG(LogOakhavenTown, Display, TEXT("[TownDirector] ApplyLaunchBackendConfiguration -> %s"), *OutFeedbackMessage);
	return true;
}

void UCB_EGATownDirectorWorldSubsystem::ConfirmStartupWithOfflineFallbackIfAwaiting()
{
	if (!bAwaitingStartupBackendConfirmation) return;

	FEGA_PlayerLLMBackendPreferences OfflinePrefs = GetInitialLaunchPreferences();
	OfflinePrefs.SelectedMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;
	FString IgnoredFeedback;
	ApplyLaunchBackendConfiguration(OfflinePrefs, FString(), /*bPersistNonSecretPreferences=*/false, IgnoredFeedback);
}

void UCB_EGATownDirectorWorldSubsystem::ReleaseStartupGateAndStartDirectorIfNeeded()
{
	bAwaitingStartupBackendConfirmation = false;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;

	if (IsMicroTownWorld(World) && !GIsAutomationTesting)
	{
		ConfigureMicroTownUDSCClockIfNeeded(/*bResetToMorningStart=*/!bMicroTownClockConfigured);
		SetMicroTownStartupClockPaused(false);
	}

	if (!bMemorySessionEnsured)
	{
		if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
		{
			if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();
			bMemorySessionEnsured = true;
		}
	}
	if (!RegisteredNPCs.IsEmpty())
	{
		StartDirectorLoopIfNeeded();
	}
}

UUDSC_TimeWeatherComponent* UCB_EGATownDirectorWorldSubsystem::ResolveAuthoritativeTimeWeatherComponent() const
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return nullptr;

	if (UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World))
	{
		if (UUDSC_TimeWeatherComponent* Registered = ControlSub->GetTimeWeatherComponent(); IsValid(Registered)) return Registered;
	}
	if (AGameStateBase* GS = World->GetGameState())
	{
		if (UUDSC_TimeWeatherComponent* GSComp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>(); IsValid(GSComp)) return GSComp;
	}
	return nullptr;
}

void UCB_EGATownDirectorWorldSubsystem::ConfigureMicroTownUDSCClockIfNeeded(bool bResetToMorningStart)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || GIsAutomationTesting) return;
	if (!IsMicroTownWorld(World)) return;

	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return;

	const float ClampedRate = FMath::Clamp(MicroTownMinutesPerRealSecond, 0.1f, 60.0f);
	const float FullDayRealSeconds = FMath::Max(24.0f, 1440.0f / ClampedRate);
	TimeComp->ServerSetClockWindow(
		MicroTownStartTimeOfDayHHMM,
		MicroTownClockStopTimeOfDayHHMM,
		/*bPreserveCurrentTime=*/!bResetToMorningStart,
		FullDayRealSeconds,
		/*MinuteStep=*/1.0f);
	TimeComp->ServerSetClockAdvancementEnabled(true);
	TimeComp->ServerSetTimeSpeed(1.0f);
	if (BoundClockTimeWeatherComp.Get() != TimeComp || !ClockStopReachedHandle.IsValid())
	{
		UnbindMicroTownClockStopDelegate();
		BoundClockTimeWeatherComp = TimeComp;
		ClockStopReachedHandle = TimeComp->OnClockStopTimeReachedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleMicroTownClockStopReached);
	}
	bMicroTownClockConfigured = true;

	UE_LOG(LogOakhavenTown, Display,
		TEXT("[TownDirector][MicroTown] Configured UDSC clock: Start=%.0f (07:30), Stop=%.0f, Rate=%.2f game-min/real-s (FullDay=%.1fs, Step=1m)."),
		MicroTownStartTimeOfDayHHMM,
		MicroTownClockStopTimeOfDayHHMM,
		ClampedRate,
		FullDayRealSeconds);
}

void UCB_EGATownDirectorWorldSubsystem::UnbindMicroTownClockStopDelegate()
{
	if (UUDSC_TimeWeatherComponent* BoundComp = BoundClockTimeWeatherComp.Get(); IsValid(BoundComp) && ClockStopReachedHandle.IsValid())
	{
		BoundComp->OnClockStopTimeReachedNative.Remove(ClockStopReachedHandle);
	}
	ClockStopReachedHandle.Reset();
	BoundClockTimeWeatherComp.Reset();
}

void UCB_EGATownDirectorWorldSubsystem::HandleMicroTownClockStopReached(const FUDSC_TimeWeatherState& /*State*/)
{
	if (GIsAutomationTesting || !IsWorldAuthoritative() || bAdvancingMicroTownDay) return;
	UWorld* World = GetWorld();
	if (!IsValid(World) || !IsMicroTownWorld(World)) return;

	UUDSC_TimeWeatherComponent* TimeComp = BoundClockTimeWeatherComp.Get();
	if (!IsValid(TimeComp)) TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return;

	TGuardValue<bool> ReentryGuard(bAdvancingMicroTownDay, true);
	if (TimeComp->ServerAdvanceToNextDay())
	{
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[TownDirector][MicroTown] UDSC clock reached daily stop (24:00) -> seamlessly advanced to next day (Day=%d, TimeOfDay=%.0f)."),
			TimeComp->GetCurrentDate().Day,
			TimeComp->GetTimeOfDay());
	}
}

void UCB_EGATownDirectorWorldSubsystem::SetMicroTownStartupClockPaused(bool bPaused)
{
	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return;
	TimeComp->ServerSetClockPaused(OakhavenTownDirectorClockInternal::MicroTownStartupPauseReason, bPaused);
}

FString UCB_EGATownDirectorWorldSubsystem::DescribeDailyPhaseForHour(float HourOfDay, int32* OutPhaseIndex)
{
	float Wrapped = FMath::Fmod(HourOfDay, 24.0f);
	if (Wrapped < 0.0f) Wrapped += 24.0f;

	int32 PhaseIdx = 5;
	FString Label = TEXT("Night_HomeAndSleep");
	if (Wrapped >= 6.0f && Wrapped < 8.5f)
	{
		PhaseIdx = 0;
		Label = TEXT("EarlyMorning_WakeAndCommute");
	}
	else if (Wrapped >= 8.5f && Wrapped < 12.0f)
	{
		PhaseIdx = 1;
		Label = TEXT("Morning_Work");
	}
	else if (Wrapped >= 12.0f && Wrapped < 13.5f)
	{
		PhaseIdx = 2;
		Label = TEXT("Midday_LunchAndBreak");
	}
	else if (Wrapped >= 13.5f && Wrapped < 17.5f)
	{
		PhaseIdx = 3;
		Label = TEXT("Afternoon_WorkAndErrands");
	}
	else if (Wrapped >= 17.5f && Wrapped < 20.5f)
	{
		PhaseIdx = 4;
		Label = TEXT("Evening_DinnerAndSocial");
	}

	if (OutPhaseIndex) *OutPhaseIndex = PhaseIdx;
	return Label;
}

bool UCB_EGATownDirectorWorldSubsystem::SetWorldHourOfDay(float TargetHourOfDay)
{
	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return false;

	float WrappedHour = FMath::Fmod(TargetHourOfDay, 24.0f);
	if (WrappedHour < 0.0f) WrappedHour += 24.0f;

	const int32 TargetMinutes = FMath::Clamp(FMath::RoundToInt(WrappedHour * 60.0f), 0, 24 * 60 - 1);
	const float TargetHHMM = UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(TargetMinutes);
	const bool bOk = TimeComp->ServerSetTimeOfDay(TargetHHMM, /*bForceSync=*/true);
	if (bOk)
	{
		int32 PhaseIdx = INDEX_NONE;
		const FString PhaseName = DescribeDailyPhaseForHour(WrappedHour, &PhaseIdx);
		LastLoggedDailyPhaseIndex = PhaseIdx;
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[TownDirector] SetWorldHourOfDay -> %02d:%02d (UDSC %.0f, Phase=%s)."),
			TargetMinutes / 60, TargetMinutes % 60, TargetHHMM, *PhaseName);
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			int32 DayIdx = 1;
			float IgnoredHr = WrappedHour;
			ResolveCurrentDayAndHour(DayIdx, IgnoredHr);
			Telemetry->EmitGameplayPhaseEvent(
				DayIdx,
				WrappedHour,
				PhaseName,
				FString::Printf(TEXT("SetWorldHourOfDay UDSC=%.0f"), TargetHHMM));
		}
	}
	return bOk;
}

bool UCB_EGATownDirectorWorldSubsystem::SkipWorldHours(float DeltaHours)
{
	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return false;

	const int32 CurrentMinutes = UUDSC_TimeWeatherComponent::TimeOfDayToMinutes(TimeComp->GetState().TimeOfDay);
	const int32 DeltaMinutes = FMath::RoundToInt(DeltaHours * 60.0f);
	int32 TotalMinutes = CurrentMinutes + DeltaMinutes;

	int32 DaysToAdvance = 0;
	while (TotalMinutes >= 1440)
	{
		TotalMinutes -= 1440;
		++DaysToAdvance;
	}
	while (TotalMinutes < 0)
	{
		TotalMinutes += 1440;
	}

	for (int32 DayIdx = 0; DayIdx < DaysToAdvance; ++DayIdx)
	{
		TimeComp->ServerAdvanceToNextDay();
	}

	const float TargetHHMM = UUDSC_TimeWeatherComponent::MinutesToTimeOfDay(TotalMinutes);
	const bool bOk = TimeComp->ServerSetTimeOfDay(TargetHHMM, /*bForceSync=*/true);
	if (bOk)
	{
		const float NewHour = static_cast<float>(TotalMinutes) / 60.0f;
		int32 PhaseIdx = INDEX_NONE;
		const FString PhaseName = DescribeDailyPhaseForHour(NewHour, &PhaseIdx);
		LastLoggedDailyPhaseIndex = PhaseIdx;
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[TownDirector] SkipWorldHours(%.2f) -> +%d day(s), %02d:%02d (UDSC %.0f, Phase=%s)."),
			DeltaHours, DaysToAdvance, TotalMinutes / 60, TotalMinutes % 60, TargetHHMM, *PhaseName);
	}
	return bOk;
}

bool UCB_EGATownDirectorWorldSubsystem::SetWorldTimeScale(float TimeScaleMultiplier)
{
	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return false;

	const float ClampedScale = FMath::Clamp(TimeScaleMultiplier, 0.0f, 60.0f);
	TimeComp->ServerSetTimeSpeed(ClampedScale);
	UE_LOG(LogOakhavenTown, Display, TEXT("[TownDirector] SetWorldTimeScale -> %.2fx"), ClampedScale);
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::SetMicroTownMinutesPerRealSecond(float InMinutesPerRealSecond)
{
	MicroTownMinutesPerRealSecond = FMath::Clamp(InMinutesPerRealSecond, 0.1f, 60.0f);
	UUDSC_TimeWeatherComponent* TimeComp = ResolveAuthoritativeTimeWeatherComponent();
	if (!IsValid(TimeComp)) return false;

	const float FullDayRealSeconds = FMath::Max(24.0f, 1440.0f / MicroTownMinutesPerRealSecond);
	TimeComp->ServerSetClockWindow(
		MicroTownStartTimeOfDayHHMM,
		MicroTownClockStopTimeOfDayHHMM,
		/*bPreserveCurrentTime=*/true,
		FullDayRealSeconds,
		/*MinuteStep=*/1.0f);
	return true;
}

void UCB_EGATownDirectorWorldSubsystem::StartDirectorLoopIfNeeded()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;
	BindAllSmartPropStockDelegates();
	BindWorldEconomyPortCallbacks();
	BindV4HostParityDelegates();
	EnsurePeerDialogueFollowUpBound();
	if (World->GetTimerManager().IsTimerActive(DirectorTimerHandle)) return;

	World->GetTimerManager().SetTimer(
		DirectorTimerHandle,
		this,
		&UCB_EGATownDirectorWorldSubsystem::TickDirector,
		0.25f,
		true,
		0.5f);
}

void UCB_EGATownDirectorWorldSubsystem::StopDirectorLoop()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DirectorTimerHandle);
	}
}

void UCB_EGATownDirectorWorldSubsystem::TickDirector()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;
	if (bAwaitingStartupBackendConfirmation) return;

	RegisteredNPCs.RemoveAll([](const TWeakObjectPtr<ACB_EGATownNPCCharacter>& Entry)
	{
		return !Entry.IsValid();
	});
	for (auto It = PatrolCursorByNPC.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (auto It = NextRoutineWorldTimeByNPC.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	if (RegisteredNPCs.IsEmpty())
	{
		StopDirectorLoop();
		return;
	}

	TickCognitiveLODAndSpatialSync();

	int32 CurrentDay = 1;
	float HourOfDay = 10.0f;
	FString WeatherSummary = TEXT("Clear");
	bool bIsNight = false;

	if (const UCB_EGATimeWeatherPortAdapter* TimeAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundTimeWeatherAdapter(World))
	{
		const FEGA_TimeWeatherSnapshot Snap = TimeAdapter->GetTimeWeatherSnapshot();
		CurrentDay = Snap.DayIndex;
		HourOfDay = Snap.HourOfDay;
		WeatherSummary = Snap.WeatherSummary;
		bIsNight = Snap.bIsNight;
	}

	EnsurePeerDialogueFollowUpBound();
	TickProximityGossip(CurrentDay);
	TickWeatherAndDailySchedule(HourOfDay, WeatherSummary, bIsNight);
	TickTownEconomyAndCommitments(CurrentDay, HourOfDay, WeatherSummary);
	TickPendingEmbodiedArrivalTasks();

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
	{
		Harness->TickAutonomousWorldSimulation(0.25f);
	}
}

void UCB_EGATownDirectorWorldSubsystem::TickCognitiveLODAndSpatialSync()
{
	UWorld* World = GetWorld();
	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	if (!World || !IsValid(Harness)) return;

	TArray<FVector> PlayerLocations;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!IsValid(PC)) continue;
		if (const APawn* Pawn = PC->GetPawn())
		{
			PlayerLocations.Add(Pawn->GetActorLocation());
		}
	}

	TMap<FName, ACB_EGATownNPCCharacter*> NPCById;
	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
		if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
		NPC->SyncSpatialStateToHarness(false);
		if (const UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent())
		{
			NPCById.Add(AgentComp->ResolveEffectiveNPCId(), NPC);
		}
	}

	TMap<FName, EEGA_CognitiveLOD> LODAssignments;
	Harness->RecomputeAllNPCCognitiveLODs(PlayerLocations, LODAssignments);
	for (const TPair<FName, EEGA_CognitiveLOD>& Pair : LODAssignments)
	{
		if (ACB_EGATownNPCCharacter** FoundNPC = NPCById.Find(Pair.Key))
		{
			if (IsValid(*FoundNPC)) (*FoundNPC)->ApplyCognitiveLODSettings(Pair.Value);
		}
	}
}

void UCB_EGATownDirectorWorldSubsystem::TickProximityGossip(int32 CurrentDay)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetTimeSeconds();
	if (Now - LastGossipTickWorldSeconds < 4.0) return;
	LastGossipTickWorldSeconds = Now;

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
	{
		Harness->TickAndPropagateThrottledProximityGossip(CurrentDay, 450.0f, Now);
	}
}

void UCB_EGATownDirectorWorldSubsystem::TickWeatherAndDailySchedule(
	float HourOfDay,
	const FString& WeatherSummary,
	bool bIsNight)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const bool bIsMicroTown = IsMicroTownWorld(World);
	if (bIsMicroTown && !bMicroTownClockConfigured && !GIsAutomationTesting)
	{
		ConfigureMicroTownUDSCClockIfNeeded(/*bResetToMorningStart=*/true);
	}

	if (bIsMicroTown)
	{
		int32 PhaseIdx = INDEX_NONE;
		const FString PhaseName = DescribeDailyPhaseForHour(HourOfDay, &PhaseIdx);
		if (PhaseIdx != LastLoggedDailyPhaseIndex)
		{
			LastLoggedDailyPhaseIndex = PhaseIdx;
			UE_LOG(LogOakhavenTown, Display,
				TEXT("[TownDirector][MicroTown] Daily phase -> %s (Hour=%.2f, Weather=%s)."),
				*PhaseName, HourOfDay, *WeatherSummary);
			if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				int32 DayIdx = 1;
				float IgnoredHr = HourOfDay;
				ResolveCurrentDayAndHour(DayIdx, IgnoredHr);
				Telemetry->EmitGameplayPhaseEvent(
					DayIdx,
					HourOfDay,
					PhaseName,
					FString::Printf(TEXT("Weather=%s Night=%d"), *WeatherSummary, bIsNight ? 1 : 0));
			}
		}
	}

	const double Now = World->GetTimeSeconds();
	const bool bBadWeather = IsBadWeatherSummary(WeatherSummary);
	const bool bNightRest = bIsNight || HourOfDay >= 20.5f || HourOfDay < 6.0f;

	// 1. 天气骤变 -> 触发室内避雨行动计划（不打断正在对话或已运行自主计划的居民）+ LOD 1 群体旁观天气反应
	if (bBadWeather && !bWasBadWeather && (Now - LastWeatherBatchWorldSeconds > 20.0))
	{
		LastWeatherBatchWorldSeconds = Now;
		TArray<FName> OutdoorNPCIds;
		for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
		{
			ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased() || !NPC->bSeeksShelterInBadWeather) continue;

			const UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
			if (IsValid(AgentComp))
			{
				const FName EffectiveId = AgentComp->ResolveEffectiveNPCId();
				if (PermanentlyDeceasedNPCIds.Contains(EffectiveId)) continue;
				OutdoorNPCIds.Add(EffectiveId);
				if (!bIsMicroTown || (!AgentComp->IsInActiveDialogue() && !AgentComp->HasExecutableActionPlan() && !AgentComp->HasPausedActionPlan()))
				{
					EnqueueShelterRoutine(NPC, TEXT("Seek_Weather_Shelter"));
				}
			}
		}

		if (OutdoorNPCIds.Num() > 0)
		{
			if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
			{
				const FString EventSummary = FString::Printf(
					TEXT("Oakhaven weather suddenly shifted to %s; townsfolk hurry under shelter."), *WeatherSummary);
				Harness->DispatchLOD1DirectorBatch(
					EventSummary,
					OutdoorNPCIds,
					FOnEGADirectorBatchCompleted::CreateWeakLambda(this, [this](bool bOk, const FEGA_DirectorBatchOutput& Output)
					{
						if (!bOk) return;
						for (const FEGA_DirectorBystanderReaction& Reaction : Output.Reactions)
						{
							const FName TargetNpcId(*Reaction.NpcId);
							for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
							{
								ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
								if (!IsValid(NPC) || NPC->IsPermanentlyDeceased() || !IsValid(NPC->GetAgentComponent())) continue;
								if (NPC->GetAgentComponent()->ResolveEffectiveNPCId() == TargetNpcId)
								{
									NPC->TriggerAmbientBark(Reaction.ShortBark, Reaction.FaceEmotion, Reaction.Gesture);
									break;
								}
							}
						}
					}),
					NAME_None,
					EGA_Tags::Location_TownSquare);
			}
		}
	}
	bWasBadWeather = bBadWeather;

	// 在 L_EGA_MicroTown 中，由 EGA 6 阶段人类日常作息（起床/上班/午餐/下午事务/晚餐社交/回家睡床）自主驱动，
	// 不再用 18s 固定 TownStroll_* 或纯站立 Night_Return_Home 覆盖居民的真实工作/进食/睡床 AutoPlan_*！
	if (bIsMicroTown)
	{
		if (bWasNightRestHours && !bNightRest)
		{
			AuditAllUnseenTheftsOnDawn();
		}
		else if (!bNightRest && PendingUnseenThefts.Num() > 0)
		{
			TSet<FName> PendingOwners;
			for (const FCB_UnseenTheftRecord& Rec : PendingUnseenThefts)
			{
				if (!Rec.bDiscoveredByOwner && !Rec.OwnerNPCId.IsNone()) PendingOwners.Add(Rec.OwnerNPCId);
			}
			for (const FName& OwnerId : PendingOwners)
			{
				AuditUnseenTheftsForOwner(OwnerId, /*bForceEvenIfSleeping=*/false);
			}
		}
		bWasNightRestHours = bNightRest;
		return;
	}

	// 2. 非微缩小镇（如 L_OakhavenTown）夜间归巢作息切换
	if (bNightRest && !bWasNightRestHours)
	{
		for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
		{
			ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
			if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
			EnqueueShelterRoutine(NPC, TEXT("Night_Return_Home"));
		}
	}
	bWasNightRestHours = bNightRest;

	// 3. 非微缩小镇白天晴好时段驱动自由巡游/巡逻居民在不同地标间鲜活生活
	if (bBadWeather || bNightRest) return;

	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
		if (!IsValid(NPC) || NPC->IsPermanentlyDeceased() || NPC->DaytimePatrolLocations.IsEmpty()) continue;

		UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
		if (!IsValid(AgentComp)) continue;
		if (AgentComp->IsInActiveDialogue() || AgentComp->HasExecutableActionPlan() || AgentComp->HasPausedActionPlan()) continue;

		const double* NextAllowedTime = NextRoutineWorldTimeByNPC.Find(NPC);
		if (NextAllowedTime && Now < *NextAllowedTime) continue;

		EnqueueNextPatrolRoutine(NPC);
		NextRoutineWorldTimeByNPC.Add(NPC, Now + 18.0);
	}
}

void UCB_EGATownDirectorWorldSubsystem::EnqueueNextPatrolRoutine(ACB_EGATownNPCCharacter* NPC)
{
	if (!IsValid(NPC) || NPC->DaytimePatrolLocations.IsEmpty()) return;
	UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
	if (!IsValid(AgentComp)) return;

	int32& Cursor = PatrolCursorByNPC.FindOrAdd(NPC, 0);
	const FGameplayTag TargetAnchorTag = NPC->DaytimePatrolLocations[Cursor % NPC->DaytimePatrolLocations.Num()];
	Cursor = (Cursor + 1) % NPC->DaytimePatrolLocations.Num();
	if (!TargetAnchorTag.IsValid()) return;

	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::Low_Routine;
	Plan.ActionName = FString::Printf(TEXT("TownStroll_%s"), *TargetAnchorTag.GetTagName().ToString());

	FEGA_ActionStep ResolveStep;
	ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
	ResolveStep.TargetSelector = EEGA_ActionTargetSelector::LocationAnchorTag;
	ResolveStep.TargetLocationTag = TargetAnchorTag;
	ResolveStep.SearchRadiusCm = 25000.0f;
	Plan.Steps.Add(ResolveStep);

	FEGA_ActionStep MoveStep;
	MoveStep.StepType = EEGA_ActionStepType::MoveTo;
	MoveStep.AcceptableRadiusCm = 180.0f;
	MoveStep.bAllowPartialPath = true;
	Plan.Steps.Add(MoveStep);

	FEGA_ActionStep EmoteStep;
	EmoteStep.StepType = EEGA_ActionStepType::PlayEmoteOrMontage;
	EmoteStep.FaceEmotion = EEGA_FaceEmotion::Joy;
	EmoteStep.Gesture = EEGA_GestureIntent::WaveHand;
	EmoteStep.bOptionalStep = true;
	Plan.Steps.Add(EmoteStep);

	FEGA_ActionStep WaitStep;
	WaitStep.StepType = EEGA_ActionStepType::WaitOrHold;
	WaitStep.DurationSeconds = 9.0f;
	Plan.Steps.Add(WaitStep);

	AgentComp->EnqueueActionPlan(Plan, true);
}

void UCB_EGATownDirectorWorldSubsystem::EnqueueShelterRoutine(ACB_EGATownNPCCharacter* NPC, const FString& ReasonActionName)
{
	if (!IsValid(NPC)) return;
	UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
	if (!IsValid(AgentComp) || AgentComp->IsInActiveDialogue() || AgentComp->HasRunningHighPriorityActionPlan()) return;

	const FGameplayTag ShelterTag = NPC->ShelterOrHomeLocationTag.IsValid()
		? NPC->ShelterOrHomeLocationTag
		: EGA_Tags::Location_Tavern;

	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::Low_Routine;
	Plan.ActionName = ReasonActionName;

	FEGA_ActionStep ResolveStep;
	ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
	ResolveStep.TargetSelector = EEGA_ActionTargetSelector::LocationAnchorTag;
	ResolveStep.TargetLocationTag = ShelterTag;
	ResolveStep.SearchRadiusCm = 25000.0f;
	Plan.Steps.Add(ResolveStep);

	FEGA_ActionStep MoveStep;
	MoveStep.StepType = EEGA_ActionStepType::MoveTo;
	MoveStep.AcceptableRadiusCm = 200.0f;
	MoveStep.bAllowPartialPath = true;
	Plan.Steps.Add(MoveStep);

	FEGA_ActionStep WaitStep;
	WaitStep.StepType = EEGA_ActionStepType::WaitOrHold;
	WaitStep.DurationSeconds = 12.0f;
	Plan.Steps.Add(WaitStep);

	AgentComp->EnqueueActionPlan(Plan, true);
}

void UCB_EGATownDirectorWorldSubsystem::HandleGlobalDayAdvanced(
	int32 DaysAdvanced,
	FName SeasonId,
	bool bIsRainyWeather)
{
	if (DaysAdvanced <= 0) return;
	if (bAwaitingStartupBackendConfirmation) return;

	UWorld* World = GetWorld();
	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	if (!World || World->GetNetMode() == NM_Client || !IsValid(Harness)) return;

	// Dawn day rollover: unlock any night-locked house SmartDoors so morning traffic is never stuck.
	for (TActorIterator<AC_SmartDoorActor> DoorIt(World); DoorIt; ++DoorIt)
	{
		AC_SmartDoorActor* SmartDoor = *DoorIt;
		if (!IsValid(SmartDoor)) continue;
		const UEGA_SmartObjectAffordanceComponent* DoorAff = SmartDoor->GetSmartObjectAffordance();
		if (SmartDoor->IsDoorLocked() || (IsValid(DoorAff) && DoorAff->bIsLocked))
		{
			SmartDoor->SetDoorLockedAuthoritative(false);
		}
	}
	// Evaluate perishable crate spoilage on day rollover.
	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> PropIt(World); PropIt; ++PropIt)
	{
		ACB_EGAMicroTownSmartPropActor* Prop = *PropIt;
		if (IsValid(Prop) && Prop->bPerishableStock) Prop->EvaluatePerishableSpoilageAuthoritative();
	}

	const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	int32 NewDayIndex = IsValid(MemSub)
		? (FMath::Max(1, MemSub->GetCurrentDayIndex()) + DaysAdvanced)
		: (1 + DaysAdvanced);
	if (const UCB_EGATimeWeatherPortAdapter* TimeAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundTimeWeatherAdapter(World))
	{
		const int32 AdapterDay = TimeAdapter->GetCurrentDayIndex();
		if (AdapterDay > 0) NewDayIndex = AdapterDay;
	}

	// 收集所有已连接玩家的规范 SubjectKey（禁止硬编码 Player_Default 导致多人关系错位）
	TArray<FName> ConnectedPlayerSubjectKeys;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!IsValid(PC)) continue;

		FName SubjectKey = NAME_None;
		if (const UEGA_PlayerDialogueComponent* DialogueComp = PC->FindComponentByClass<UEGA_PlayerDialogueComponent>())
		{
			SubjectKey = DialogueComp->ResolveCanonicalServerSubjectKey();
		}
		else if (const APlayerState* PS = PC->PlayerState)
		{
			const int32 PlayerNumericId = PS->GetPlayerId();
			if (PlayerNumericId != 0)
			{
				SubjectKey = FName(*FString::Printf(TEXT("Player_%d"), PlayerNumericId));
			}
			else
			{
				const FString TrimmedName = PS->GetPlayerName().TrimStartAndEnd();
				if (!TrimmedName.IsEmpty()) SubjectKey = FName(*FString::Printf(TEXT("Player_%s"), *TrimmedName));
			}
		}

		if (!SubjectKey.IsNone()) ConnectedPlayerSubjectKeys.AddUnique(SubjectKey);
	}

	TArray<TPair<FName, FName>> CandidatePairs;
	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		const ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
		if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
		const UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
		if (!IsValid(AgentComp)) continue;

		const FName EffectiveNPCId = AgentComp->ResolveEffectiveNPCId();
		if (PermanentlyDeceasedNPCIds.Contains(EffectiveNPCId)) continue;
		TArray<FName> NPCSubjectKeys;

		const FName ActiveKey = AgentComp->GetActiveDialogueSubjectKey();
		if (!ActiveKey.IsNone()) NPCSubjectKeys.AddUnique(ActiveKey);

		const FName AttitudeKey = AgentComp->GetReplicatedAttitudeSnapshot().SubjectKey;
		if (!AttitudeKey.IsNone()) NPCSubjectKeys.AddUnique(AttitudeKey);

		for (const FName& ConnectedKey : ConnectedPlayerSubjectKeys)
		{
			NPCSubjectKeys.AddUnique(ConnectedKey);
		}

		if (NPCSubjectKeys.IsEmpty())
		{
			NPCSubjectKeys.Add(FName(TEXT("Player_Default")));
		}

		for (const FName& SubjectKey : NPCSubjectKeys)
		{
			CandidatePairs.Emplace(EffectiveNPCId, SubjectKey);
		}
	}

	bWasBadWeather = false;
	bWasNightRestHours = false;
	LastLoggedDailyPhaseIndex = INDEX_NONE;
	LastRainDelayBarkDay = 0;

	if (UEGA_MemorySubsystem* MutableMemSub = UEGA_MemorySubsystem::Get(World))
	{
		TArray<FEGA_CommitmentRow> NewlyBrokenCommitments;
		const int32 BrokenCount = MutableMemSub->EvaluateOverdueCommitments(NewDayIndex, 0.0f, NewlyBrokenCommitments);
		if (BrokenCount > 0)
		{
			if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
			{
				MapSub->RefreshCommitmentMarkers();
			}
		}
	}
	ProcessOverdueDebtCollections(NewDayIndex);
	AuditAllUnseenTheftsOnDawn();

	if (CandidatePairs.Num() > 0)
	{
		UE_LOG(LogOakhavenTown, Display,
			TEXT("[TownDirector] Global day advanced (+%d -> Day %d, Season=%s, Rain=%d); triggering EGA sleep rumination for %d NPC-player pair(s)."),
			DaysAdvanced, NewDayIndex, *SeasonId.ToString(), bIsRainyWeather ? 1 : 0, CandidatePairs.Num());
		Harness->TriggerAuthoritativeDayAdvanceAndSleepRumination(NewDayIndex, CandidatePairs);
	}
}

bool UCB_EGATownDirectorWorldSubsystem::IsBadWeatherSummary(const FString& WeatherSummary)
{
	return WeatherSummary.Contains(TEXT("Rain"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Storm"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Blizzard"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Thunder"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Snow"), ESearchCase::IgnoreCase);
}

bool UCB_EGATownDirectorWorldSubsystem::IsWorldAuthoritative() const
{
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() != NM_Client;
}

FName UCB_EGATownDirectorWorldSubsystem::ResolveNPCIdForActor(const ACB_EGATownNPCCharacter* NPC) const
{
	if (!IsValid(NPC)) return NAME_None;
	if (!NPC->NPCId.IsNone()) return NPC->NPCId;
	if (const UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent())
	{
		const FName EffectiveId = AgentComp->ResolveEffectiveNPCId();
		if (!EffectiveId.IsNone()) return EffectiveId;
	}
	return NPC->GetFName();
}

FName UCB_EGATownDirectorWorldSubsystem::ResolveActorSubjectKey(const AActor* Actor) const
{
	if (!IsValid(Actor)) return NAME_None;

	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(Actor))
	{
		return ResolveNPCIdForActor(TownNPC);
	}

	const APlayerController* PC = Cast<APlayerController>(Actor);
	const APawn* Pawn = Cast<APawn>(Actor);
	if (!IsValid(PC) && IsValid(Pawn))
	{
		PC = Cast<APlayerController>(Pawn->GetController());
	}

	if (IsValid(PC))
	{
		if (const UEGA_PlayerDialogueComponent* DialogueComp = PC->FindComponentByClass<UEGA_PlayerDialogueComponent>())
		{
			const FName CanonicalKey = DialogueComp->ResolveCanonicalServerSubjectKey();
			if (!CanonicalKey.IsNone()) return CanonicalKey;
		}
		if (const APlayerState* PS = PC->PlayerState)
		{
			if (PS->GetPlayerId() != 0) return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
			const FString TrimmedName = PS->GetPlayerName().TrimStartAndEnd();
			if (!TrimmedName.IsEmpty()) return FName(*FString::Printf(TEXT("Player_%s"), *TrimmedName));
		}
	}
	else if (IsValid(Pawn))
	{
		if (const APlayerState* PS = Pawn->GetPlayerState())
		{
			if (PS->GetPlayerId() != 0) return FName(*FString::Printf(TEXT("Player_%d"), PS->GetPlayerId()));
			const FString TrimmedName = PS->GetPlayerName().TrimStartAndEnd();
			if (!TrimmedName.IsEmpty()) return FName(*FString::Printf(TEXT("Player_%s"), *TrimmedName));
		}
	}

	return Actor->GetFName();
}

void UCB_EGATownDirectorWorldSubsystem::ResolveCurrentDayAndHour(int32& OutDay, float& OutHour) const
{
	OutDay = 1;
	OutHour = 8.0f;

	const UWorld* World = GetWorld();
	if (!World) return;

	if (const UCB_EGATimeWeatherPortAdapter* TimeAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundTimeWeatherAdapter(World))
	{
		const FEGA_TimeWeatherSnapshot Snap = TimeAdapter->GetTimeWeatherSnapshot();
		if (Snap.DayIndex > 0) OutDay = Snap.DayIndex;
		OutHour = Snap.HourOfDay;
		return;
	}

	if (const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
	{
		if (MemSub->GetCurrentDayIndex() > 0) OutDay = MemSub->GetCurrentDayIndex();
	}
}

void UCB_EGATownDirectorWorldSubsystem::SyncNPCWalletToAgentVitalNeeds(ACB_EGATownNPCCharacter* NPC) const
{
	if (!IsValid(NPC)) return;
	const UNI_InventoryBaseComponent* Inv = NPC->GetNPCInventoryComponent();
	UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent();
	if (!IsValid(Inv) || !IsValid(AgentComp)) return;

	const int32 AuthoritativeCoins = FMath::Max(0, Inv->GetMoney());
	if (AgentComp->VitalNeeds.GoldCoins != AuthoritativeCoins)
	{
		const int32 OldVitalCoins = AgentComp->VitalNeeds.GoldCoins;
		AgentComp->VitalNeeds.GoldCoins = AuthoritativeCoins;
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TMap<FString, FString> Extra;
			Extra.Add(TEXT("old_vital_gold"), FString::FromInt(OldVitalCoins));
			Telemetry->EmitGameplayEconomyEvent(
				ResolveNPCIdForActor(NPC),
				TEXT("wallet_sync"),
				TEXT(""),
				0,
				0,
				AuthoritativeCoins,
				AuthoritativeCoins,
				FString::Printf(TEXT("vital_gold=%d->%d"), OldVitalCoins, AuthoritativeCoins),
				Extra);
		}
	}
}

bool UCB_EGATownDirectorWorldSubsystem::HasActiveCraftOrderForPromisor(FName PromisorId) const
{
	if (PromisorId.IsNone()) return false;
	const UWorld* World = GetWorld();
	if (!World) return false;

	const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub) || !MemSub->IsSessionOpen()) return false;

	const TArray<FEGA_CommitmentRow> OpenOrders = MemSub->GetCommitmentsForPromisor(PromisorId, true);
	for (const FEGA_CommitmentRow& Order : OpenOrders)
	{
		if (Order.Kind == EEGA_CommitmentKind::CraftOrder && Order.Status == EEGA_CommitmentStatus::Active) return true;
	}
	return false;
}

void UCB_EGATownDirectorWorldSubsystem::BindTownNPCEscalationDelegates(ACB_EGATownNPCCharacter* TownNPC)
{
	if (!IsValid(TownNPC) || !IsWorldAuthoritative()) return;
	UCB_EGACombatEscalationComponent* CombatComp = TownNPC->GetCombatEscalationComponent();
	if (!IsValid(CombatComp)) return;

	if (!NPCIncapacitatedHandles.Contains(TownNPC))
	{
		const FDelegateHandle Handle = CombatComp->OnNPCIncapacitated.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleNPCIncapacitated);
		NPCIncapacitatedHandles.Add(TownNPC, Handle);
	}
	if (!NPCWarningCalloutHandles.Contains(TownNPC))
	{
		const FDelegateHandle Handle = CombatComp->OnNonBlockingWarningCallout.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleNPCWarningCallout);
		NPCWarningCalloutHandles.Add(TownNPC, Handle);
	}
}

void UCB_EGATownDirectorWorldSubsystem::UnbindTownNPCEscalationDelegates(ACB_EGATownNPCCharacter* TownNPC)
{
	if (!IsValid(TownNPC)) return;

	UCB_EGACombatEscalationComponent* CombatComp = TownNPC->GetCombatEscalationComponent();
	if (FDelegateHandle* IncapHandle = NPCIncapacitatedHandles.Find(TownNPC))
	{
		if (IsValid(CombatComp) && IncapHandle->IsValid()) CombatComp->OnNPCIncapacitated.Remove(*IncapHandle);
		NPCIncapacitatedHandles.Remove(TownNPC);
	}
	if (FDelegateHandle* WarnHandle = NPCWarningCalloutHandles.Find(TownNPC))
	{
		if (IsValid(CombatComp) && WarnHandle->IsValid()) CombatComp->OnNonBlockingWarningCallout.Remove(*WarnHandle);
		NPCWarningCalloutHandles.Remove(TownNPC);
	}
}

void UCB_EGATownDirectorWorldSubsystem::BindSmartPropStockDelegate(ACB_EGAMicroTownSmartPropActor* Prop)
{
	if (!IsValid(Prop) || !IsWorldAuthoritative()) return;
	if (SmartPropStockHandles.Contains(Prop)) return;

	const FDelegateHandle Handle = Prop->OnStockMutated.AddUObject(
		this, &UCB_EGATownDirectorWorldSubsystem::HandleSmartPropStockMutated);
	SmartPropStockHandles.Add(Prop, Handle);
}

void UCB_EGATownDirectorWorldSubsystem::BindAllSmartPropStockDelegates()
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	for (auto It = SmartPropStockHandles.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}

	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
	{
		if (ACB_EGAMicroTownSmartPropActor* Prop = *It)
		{
			BindSmartPropStockDelegate(Prop);
		}
	}
}

void UCB_EGATownDirectorWorldSubsystem::UnbindAllSmartPropStockDelegates()
{
	for (TPair<TWeakObjectPtr<ACB_EGAMicroTownSmartPropActor>, FDelegateHandle>& Pair : SmartPropStockHandles)
	{
		if (ACB_EGAMicroTownSmartPropActor* Prop = Pair.Key.Get())
		{
			if (Pair.Value.IsValid()) Prop->OnStockMutated.Remove(Pair.Value);
		}
	}
	SmartPropStockHandles.Reset();
}

void UCB_EGATownDirectorWorldSubsystem::BindWorldEconomyPortCallbacks()
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	UCB_EGAWorldEconomyPortAdapter* EconomyAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundWorldEconomyAdapter(World);
	if (!IsValid(EconomyAdapter))
	{
		UCB_EmbodiedAgentBridgeWiring::BindHostPortsToWorld(World);
		EconomyAdapter = UCB_EmbodiedAgentBridgeWiring::FindBoundWorldEconomyAdapter(World);
	}
	if (!IsValid(EconomyAdapter)) return;

	if (BoundEconomyAdapter.Get() == EconomyAdapter && EconomyAdapter->OnQueryStationStock.IsBound()) return;

	if (UCB_EGAWorldEconomyPortAdapter* OldAdapter = BoundEconomyAdapter.Get())
	{
		if (OldAdapter != EconomyAdapter)
		{
			OldAdapter->OnQueryStationStock.Unbind();
			OldAdapter->OnConsumeStationStock.Unbind();
			OldAdapter->OnProduceStationStock.Unbind();
			OldAdapter->OnCheckShopClosed.Unbind();
			OldAdapter->OnQueryPublicShopCatalog.Unbind();
		}
	}

	BoundEconomyAdapter = EconomyAdapter;
	EconomyAdapter->OnQueryStationStock.BindUObject(this, &UCB_EGATownDirectorWorldSubsystem::HandleEconomyQueryStationStock);
	EconomyAdapter->OnConsumeStationStock.BindUObject(this, &UCB_EGATownDirectorWorldSubsystem::HandleEconomyConsumeStationStock);
	EconomyAdapter->OnProduceStationStock.BindUObject(this, &UCB_EGATownDirectorWorldSubsystem::HandleEconomyProduceStationStock);
	EconomyAdapter->OnCheckShopClosed.BindUObject(this, &UCB_EGATownDirectorWorldSubsystem::HandleEconomyCheckShopClosed);
	EconomyAdapter->OnQueryPublicShopCatalog.BindUObject(this, &UCB_EGATownDirectorWorldSubsystem::QueryMerchantPublicShopCatalog);
}

void UCB_EGATownDirectorWorldSubsystem::UnbindWorldEconomyPortCallbacks()
{
	if (UCB_EGAWorldEconomyPortAdapter* EconomyAdapter = BoundEconomyAdapter.Get())
	{
		EconomyAdapter->OnQueryStationStock.Unbind();
		EconomyAdapter->OnConsumeStationStock.Unbind();
		EconomyAdapter->OnProduceStationStock.Unbind();
		EconomyAdapter->OnCheckShopClosed.Unbind();
		EconomyAdapter->OnQueryPublicShopCatalog.Unbind();
	}
	BoundEconomyAdapter.Reset();
}

void UCB_EGATownDirectorWorldSubsystem::EnsureWorldSovereigntyToolHandlerRegistered()
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (!IsValid(WorldSovereigntyToolHandler))
	{
		WorldSovereigntyToolHandler = NewObject<UCB_EGAWorldSovereigntyToolHandler>(this, TEXT("TownDirectorWorldSovereigntyToolHandler"));
	}
	if (IsValid(WorldSovereigntyToolHandler))
	{
		WorldSovereigntyToolHandler->InitializeForWorld(World);
	}
	if (!UCB_EmbodiedAgentBridgeWiring::FindBoundSocialGraphAdapter(World))
	{
		UCB_EmbodiedAgentBridgeWiring::BindHostPortsToWorld(World);
	}
	UCB_EGADomainToolsets::RegisterDefaultDomainToolsets(World);
	BindV4HostParityDelegates();
}

void UCB_EGATownDirectorWorldSubsystem::HandleWorldActorSpawned(AActor* SpawnedActor)
{
	if (!IsWorldAuthoritative() || !IsValid(SpawnedActor)) return;
	if (ACB_EGAMicroTownSmartPropActor* Prop = Cast<ACB_EGAMicroTownSmartPropActor>(SpawnedActor))
	{
		BindSmartPropStockDelegate(Prop);
	}
}

void UCB_EGATownDirectorWorldSubsystem::HandleNPCIncapacitated(
	AActor* NPC,
	EEGA_CombatIncapacitationState NewState,
	AActor* Instigator)
{
	if (!IsWorldAuthoritative() || !IsValid(NPC)) return;
	if (NewState != EEGA_CombatIncapacitationState::PermanentlyDead) return;

	FName DeceasedNPCId = NPC->GetFName();
	if (const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(NPC))
	{
		DeceasedNPCId = ResolveNPCIdForActor(TownNPC);
	}
	NotifyVillagerPermanentlyDeceased(DeceasedNPCId, Instigator, NPC->GetActorLocation());
}

void UCB_EGATownDirectorWorldSubsystem::HandleNPCWarningCallout(
	AActor* NPC,
	AActor* TargetPlayer,
	const FString& WarningLine)
{
	if (!IsWorldAuthoritative() || !IsValid(NPC) || !IsValid(TargetPlayer)) return;

	APlayerController* TargetPC = Cast<APlayerController>(TargetPlayer);
	if (!IsValid(TargetPC))
	{
		if (const APawn* TargetPawn = Cast<APawn>(TargetPlayer))
		{
			TargetPC = Cast<APlayerController>(TargetPawn->GetController());
		}
	}
	if (!IsValid(TargetPC)) return;

	UCB_EGAPlayerSessionComponent* SessionComp = TargetPC->FindComponentByClass<UCB_EGAPlayerSessionComponent>();
	if (!IsValid(SessionComp)) return;

	bool bIsSeriousWarning = false;
	if (const UCB_EGACombatEscalationComponent* EscComp = NPC->FindComponentByClass<UCB_EGACombatEscalationComponent>())
	{
		bIsSeriousWarning = (EscComp->GetCombatEscalationLevel(NPC) != EEGA_CombatEscalationLevel::Peaceful)
			|| (EscComp->DemandedFineCoins > 0);
	}
	SessionComp->NotifyServerDialogueSessionStarted(NPC);
	SessionComp->Client_OpenNonBlockingDialogueWithNPC(NPC, WarningLine, bIsSeriousWarning);
}

void UCB_EGATownDirectorWorldSubsystem::HandleSmartPropStockMutated(
	ACB_EGAMicroTownSmartPropActor* Prop,
	int32 NewStock,
	int32 MaxStock,
	AActor* ConsumerActor,
	bool bIsTheft)
{
	if (!IsWorldAuthoritative() || !bIsTheft || !IsValid(Prop) || !IsValid(ConsumerActor)) return;
	UWorld* World = GetWorld();
	if (!World) return;

	constexpr float TheftWitnessRangeCm = 1400.0f;
	const FVector PropLoc = Prop->GetActorLocation();
	const FVector ThiefLoc = ConsumerActor->GetActorLocation();
	const int32 FineCoins = FMath::Max(15, Prop->UnitPriceCoins * 3);

	struct FWitnessCandidate
	{
		ACB_EGATownNPCCharacter* NPC = nullptr;
		int32 Priority = 2;
		float DistanceCm = 0.0f;
		bool bIsOwner = false;
		bool bIsGuard = false;
	};

	TSet<ACB_EGATownNPCCharacter*> SeenNPCs;
	TArray<FWitnessCandidate> Witnesses;
	auto ConsiderWitness = [&](ACB_EGATownNPCCharacter* Candidate)
	{
		if (!IsValid(Candidate) || Candidate == ConsumerActor || SeenNPCs.Contains(Candidate)) return;
		SeenNPCs.Add(Candidate);
		if (Candidate->IsPermanentlyDeceased()) return;

		const FName CandidateId = ResolveNPCIdForActor(Candidate);
		if (PermanentlyDeceasedNPCIds.Contains(CandidateId)) return;

		if (const UCB_EGACombatEscalationComponent* CombatComp = Candidate->GetCombatEscalationComponent())
		{
			if (CombatComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) return;
		}

		// Honor LOS, solid-wall occlusion, forward FOV cone, close peripheral awareness, and sleep radius
		if (!UCB_EGACombatEscalationComponent::CanActorWitnessTheft(Candidate, ConsumerActor, PropLoc, TheftWitnessRangeCm)) return;

		const float DistToProp = FVector::Dist(Candidate->GetActorLocation(), PropLoc);
		const float DistToThief = FVector::Dist(Candidate->GetActorLocation(), ThiefLoc);
		const float MinDist = FMath::Min(DistToProp, DistToThief);

		const bool bIsOwner = (!Prop->OwnerShopNPCId.IsNone() && CandidateId == Prop->OwnerShopNPCId);
		const bool bIsGuard = (Candidate->bRoleIsTownGuard || CandidateId == TEXT("NPC_MT_GuardRoderick"));
		FWitnessCandidate Entry;
		Entry.NPC = Candidate;
		Entry.DistanceCm = MinDist;
		Entry.bIsOwner = bIsOwner;
		Entry.bIsGuard = bIsGuard;
		Entry.Priority = bIsOwner ? 0 : (bIsGuard ? 1 : 2);
		Witnesses.Add(Entry);
	};

	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		ConsiderWitness(WeakNPC.Get());
	}
	for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
	{
		ConsiderWitness(*It);
	}

	const FName CulpritKey = ResolveActorSubjectKey(ConsumerActor);
	const FName PropObjectId = (Prop->GetAffordanceComponent() && !Prop->GetAffordanceComponent()->ObjectId.IsNone())
		? Prop->GetAffordanceComponent()->ObjectId
		: Prop->GetFName();
	const FGameplayTag LocationTag = (Prop->GetAffordanceComponent() && Prop->GetAffordanceComponent()->StationLocationTag.IsValid())
		? Prop->GetAffordanceComponent()->StationLocationTag
		: EGA_Tags::Location_TownSquare;

	if (Witnesses.IsEmpty())
	{
		if (!Prop->OwnerShopNPCId.IsNone())
		{
			FString ItemDisplayName;
			if (Prop->StockItemTag.IsValid())
			{
				ItemDisplayName = OakhavenTags::GetItemDisplayName(Prop->StockItemTag).ToString().TrimStartAndEnd();
			}
			if (ItemDisplayName.IsEmpty() && !Prop->StockItemId.IsNone()) ItemDisplayName = Prop->StockItemId.ToString();
			if (ItemDisplayName.IsEmpty()) ItemDisplayName = PropObjectId.ToString();

			RecordUnseenTheft(
				Prop->OwnerShopNPCId,
				PropObjectId,
				Prop->StockItemTag,
				ItemDisplayName,
				/*MissingQty=*/1,
				/*bAlsoDeductOwnerShopInventory=*/true);
		}

		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TMap<FString, FString> Extra;
			Extra.Add(TEXT("culprit"), CulpritKey.ToString());
			Extra.Add(TEXT("fine_gold"), FString::FromInt(FineCoins));
			Extra.Add(TEXT("witness_count"), TEXT("0"));
			Extra.Add(TEXT("location_tag"), LocationTag.ToString());
			Extra.Add(TEXT("new_stock"), FString::FromInt(NewStock));
			Extra.Add(TEXT("max_stock"), FString::FromInt(MaxStock));
			Telemetry->EmitGameplayDecisionEvent(
				Prop->OwnerShopNPCId.IsNone() ? FName(TEXT("TownDirector")) : Prop->OwnerShopNPCId,
				TEXT("theft_dispatch"),
				TEXT("unseen_stealth"),
				PropObjectId.ToString(),
				TEXT("zero_witnesses_passed_los_fov_sleep"),
				Extra);
		}
		return;
	}

	Witnesses.Sort([](const FWitnessCandidate& A, const FWitnessCandidate& B)
	{
		if (A.Priority != B.Priority) return A.Priority < B.Priority;
		return A.DistanceCm < B.DistanceCm;
	});

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	FGameplayTagContainer CulpritAppearanceTags;
	FGameplayTagContainer CulpritStateTags;
	if (const IGameplayTagAssetInterface* TagAsset = Cast<IGameplayTagAssetInterface>(ConsumerActor))
	{
		FGameplayTagContainer OwnedTags;
		TagAsset->GetOwnedGameplayTags(OwnedTags);
		for (const FGameplayTag& Tag : OwnedTags)
		{
			if (Tag.ToString().StartsWith(TEXT("EGA.Appearance."))) CulpritAppearanceTags.AddTag(Tag);
			else if (Tag.ToString().StartsWith(TEXT("EGA.State."))) CulpritStateTags.AddTag(Tag);
		}
	}

	TArray<ACB_EGATownNPCCharacter*> EscalationTargets;
	TSet<ACB_EGATownNPCCharacter*> EscalationTargetSet;
	for (const FWitnessCandidate& Witness : Witnesses)
	{
		if (Witness.bIsOwner || Witness.bIsGuard)
		{
			EscalationTargets.Add(Witness.NPC);
			EscalationTargetSet.Add(Witness.NPC);
		}
	}

	if (EscalationTargets.IsEmpty())
	{
		EscalationTargets.Add(Witnesses[0].NPC);
		EscalationTargetSet.Add(Witnesses[0].NPC);
	}

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		TArray<FString> EscalatedNames;
		for (const ACB_EGATownNPCCharacter* TargetNPC : EscalationTargets)
		{
			if (IsValid(TargetNPC)) EscalatedNames.Add(ResolveNPCIdForActor(TargetNPC).ToString());
		}
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("culprit"), CulpritKey.ToString());
		Extra.Add(TEXT("fine_gold"), FString::FromInt(FineCoins));
		Extra.Add(TEXT("witness_count"), FString::FromInt(Witnesses.Num()));
		Extra.Add(TEXT("escalated_count"), FString::FromInt(EscalationTargets.Num()));
		Extra.Add(TEXT("escalated_npcs"), FString::Join(EscalatedNames, TEXT(",")));
		Extra.Add(TEXT("closest_witness_cm"), FString::Printf(TEXT("%.1f"), Witnesses[0].DistanceCm));
		Extra.Add(TEXT("location_tag"), LocationTag.ToString());
		Telemetry->EmitGameplayDecisionEvent(
			ResolveNPCIdForActor(EscalationTargets[0]),
			TEXT("theft_dispatch"),
			TEXT("escalate_witnesses"),
			PropObjectId.ToString(),
			FString::Printf(TEXT("witnesses=%d escalated=%d fine=%d"), Witnesses.Num(), EscalationTargets.Num(), FineCoins),
			Extra);
	}

	// Authoritative SimGAS Social Graph update for ALL real theft eyewitnesses (Owner, Guard, Bystanders)
	if (!CulpritKey.IsNone())
	{
		if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
			IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority())
		{
			for (const FWitnessCandidate& Witness : Witnesses)
			{
				if (!IsValid(Witness.NPC)) continue;
				const FName WitnessId = ResolveNPCIdForActor(Witness.NPC);
				if (WitnessId.IsNone() || WitnessId == CulpritKey) continue;

				FSGAS_SocialEdgeDelta Delta;
				if (Witness.bIsOwner)
				{
					Delta.AffinityDelta = -35.0f;
					Delta.TrustDelta = -30.0f;
					Delta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());
				}
				else if (Witness.bIsGuard)
				{
					Delta.AffinityDelta = -25.0f;
					Delta.TrustDelta = -25.0f;
					Delta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());
				}
				else
				{
					Delta.AffinityDelta = -18.0f;
					Delta.TrustDelta = -18.0f;
				}
				SocialGraph->ModifyEdgeAuthoritative(WitnessId, CulpritKey, Delta, FName(TEXT("WitnessedTheft")));
			}
		}
	}

	// Bystander witnesses record the theft memory atom without duplicate escalation
	for (const FWitnessCandidate& Witness : Witnesses)
	{
		if (EscalationTargetSet.Contains(Witness.NPC)) continue;
		if (UEGA_SensoryTranscriberComponent* Sensory = Witness.NPC->FindComponentByClass<UEGA_SensoryTranscriberComponent>())
		{
			Sensory->TranscribeWitnessedEvent(
				CulpritKey,
				CulpritAppearanceTags,
				CulpritStateTags,
				EGA_Tags::Verb_Steal,
				PropObjectId,
				FGameplayTag(),
				LocationTag,
				CurrentDay);
		}
	}

	// Escalate Guard before Owner so the shop owner retains non-blocking warning dialogue focus when both witness the theft.
	for (int32 Index = EscalationTargets.Num() - 1; Index >= 0; --Index)
	{
		ACB_EGATownNPCCharacter* WitnessNPC = EscalationTargets[Index];
		if (!IsValid(WitnessNPC)) continue;
		if (UCB_EGACombatEscalationComponent* CombatComp = WitnessNPC->GetCombatEscalationComponent())
		{
			CombatComp->NotifyWitnessedTheft(
				ConsumerActor,
				PropObjectId,
				FineCoins,
				PropLoc,
				/*bCheckLineOfSight=*/false);
		}
		else if (UEGA_SensoryTranscriberComponent* Sensory = WitnessNPC->FindComponentByClass<UEGA_SensoryTranscriberComponent>())
		{
			Sensory->TranscribeWitnessedEvent(
				CulpritKey,
				CulpritAppearanceTags,
				CulpritStateTags,
				EGA_Tags::Verb_Steal,
				PropObjectId,
				FGameplayTag(),
				LocationTag,
				CurrentDay);
		}
	}
}

bool UCB_EGATownDirectorWorldSubsystem::HandleEconomyQueryStationStock(
	FName StationId,
	FName ItemId,
	FEGA_EconomyStockQuery& OutStock) const
{
	ACB_EGAMicroTownSmartPropActor* Prop = FindSmartPropByObjectId(StationId);
	if (!IsValid(Prop) && !ItemId.IsNone())
	{
		if (const UWorld* World = GetWorld())
		{
			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->bEnableVisibleStock && (*It)->StockItemId == ItemId)
				{
					Prop = *It;
					break;
				}
			}
		}
	}
	if (!IsValid(Prop)) return false;

	const UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent();
	OutStock.StationId = (IsValid(Affordance) && !Affordance->ObjectId.IsNone()) ? Affordance->ObjectId : StationId;
	OutStock.ItemId = !Prop->StockItemId.IsNone() ? Prop->StockItemId : ItemId;
	OutStock.AvailableStock = Prop->GetVisualStockCount();
	OutStock.MaxStock = Prop->GetMaxVisualStock();
	OutStock.UnitPriceCoins = Prop->UnitPriceCoins > 0
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(Prop->UnitPriceCoins) * CurrentMarketPriceMultiplier))
		: 0;
	OutStock.bOwnerDeceasedOrClosed = (!Prop->OwnerShopNPCId.IsNone() && IsNPCOrShopPermanentlyHalted(Prop->OwnerShopNPCId))
		|| (IsValid(Affordance) && Affordance->IsShopPermanentlyClosed());
	OutStock.bSoldOut = Prop->IsSoldOutOrEmpty() || OutStock.bOwnerDeceasedOrClosed;
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::HandleEconomyConsumeStationStock(
	FName StationId,
	FName ItemId,
	int32 Quantity,
	AActor* ConsumerActor)
{
	if (!IsWorldAuthoritative() || Quantity <= 0) return false;
	ACB_EGAMicroTownSmartPropActor* Prop = FindSmartPropByObjectId(StationId);
	if (!IsValid(Prop) && !ItemId.IsNone())
	{
		if (const UWorld* World = GetWorld())
		{
			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->bEnableVisibleStock && (*It)->StockItemId == ItemId)
				{
					Prop = *It;
					break;
				}
			}
		}
	}
	if (!IsValid(Prop)) return false;
	if (!Prop->OwnerShopNPCId.IsNone() && IsNPCOrShopPermanentlyHalted(Prop->OwnerShopNPCId)) return false;
	if (Prop->GetAffordanceComponent() && Prop->GetAffordanceComponent()->IsShopPermanentlyClosed()) return false;

	return Prop->TryConsumeStockAuthoritative(Quantity, ConsumerActor, true, false);
}

bool UCB_EGATownDirectorWorldSubsystem::HandleEconomyProduceStationStock(
	FName StationId,
	FName ItemId,
	int32 Quantity,
	AActor* ProducerActor)
{
	if (!IsWorldAuthoritative() || Quantity <= 0) return false;
	ACB_EGAMicroTownSmartPropActor* Prop = FindSmartPropByObjectId(StationId);
	if (!IsValid(Prop) && !ItemId.IsNone())
	{
		if (const UWorld* World = GetWorld())
		{
			for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->bEnableVisibleStock && (*It)->StockItemId == ItemId)
				{
					Prop = *It;
					break;
				}
			}
		}
	}
	if (!IsValid(Prop)) return false;
	if (!Prop->OwnerShopNPCId.IsNone() && IsNPCOrShopPermanentlyHalted(Prop->OwnerShopNPCId)) return false;
	if (Prop->GetAffordanceComponent() && Prop->GetAffordanceComponent()->IsShopPermanentlyClosed()) return false;

	return Prop->TryAddStockAuthoritative(Quantity, ProducerActor);
}

bool UCB_EGATownDirectorWorldSubsystem::HandleEconomyCheckShopClosed(FName ShopLocationOrNPCId) const
{
	return IsNPCOrShopPermanentlyHalted(ShopLocationOrNPCId);
}

void UCB_EGATownDirectorWorldSubsystem::TickTownEconomyAndCommitments(
	int32 CurrentDay,
	float HourOfDay,
	const FString& WeatherSummary)
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetTimeSeconds();
	if (Now - LastEconomyTickWorldSeconds < 2.0) return;
	LastEconomyTickWorldSeconds = Now;

	BindAllSmartPropStockDelegates();
	BindWorldEconomyPortCallbacks();
	BindV4HostParityDelegates();

	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
		if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
		SyncNPCWalletToAgentVitalNeeds(NPC);
	}

	ProcessGarrickMorningRestock(CurrentDay, HourOfDay, WeatherSummary);

	const bool bIsWorkingHours = (HourOfDay >= 6.5f && HourOfDay < 20.5f);
	if (bIsWorkingHours && (Now - LastProductionCycleWorldSeconds >= 12.0))
	{
		LastProductionCycleWorldSeconds = Now;

		auto IsArtisanAwakeAndActive = [this](FName ArtisanId) -> bool
		{
			ACB_EGATownNPCCharacter* Artisan = FindTownNPCById(ArtisanId);
			if (!IsValid(Artisan) || Artisan->IsPermanentlyDeceased()) return false;
			if (const UCB_EGACombatEscalationComponent* CombatComp = Artisan->GetCombatEscalationComponent())
			{
				if (CombatComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) return false;
			}
			if (const UEGA_AgentComponent* AgentComp = Artisan->GetAgentComponent())
			{
				if (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) return false;
			}
			return true;
		};

		if (IsArtisanAwakeAndActive(TEXT("NPC_MT_InnkeeperTom"))) ProcessTomTavernCookingCycle();
		if (IsArtisanAwakeAndActive(TEXT("NPC_MT_BlacksmithOrin"))) ProcessOrinForgeCraftingCycle();
	}

	if (const ACB_EGAMicroTownSmartPropActor* BreadProp = FindSmartPropByObjectId(TEXT("Bread_Loaf")))
	{
		if (BreadProp->GetVisualStockCount() > 0)
		{
			for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
			{
				ACB_EGATownNPCCharacter* Diner = WeakNPC.Get();
				if (!IsValid(Diner) || Diner->IsPermanentlyDeceased()) continue;
				if (ResolveNPCIdForActor(Diner) == TEXT("NPC_MT_InnkeeperTom")) continue;
				const UEGA_AgentComponent* AgentComp = Diner->GetAgentComponent();
				if (!IsValid(AgentComp) || AgentComp->VitalNeeds.Hunger01 < 0.65f) continue;

				if (ProcessVillagerMealOrCredit(Diner, CurrentDay)) break;
			}
		}
	}

	ProcessOverdueDebtCollections(CurrentDay);

	if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
	{
		if (MemSub->IsSessionOpen())
		{
			TArray<FEGA_CommitmentRow> NewlyBroken;
			if (MemSub->EvaluateOverdueCommitments(CurrentDay, HourOfDay, NewlyBroken) > 0)
			{
				if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
				{
					MapSub->RefreshCommitmentMarkers();
				}
			}
		}

		// Passive corpse discovery for living, awake villagers walking within real sight range (<=800cm + LOS) of a deceased body.
		if (!PermanentlyDeceasedNPCIds.IsEmpty())
		{
			constexpr float CorpseDiscoveryRangeCm = 800.0f;
			TArray<ACB_EGATownNPCCharacter*> LivingCandidates;
			for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
			{
				ACB_EGATownNPCCharacter* Candidate = WeakNPC.Get();
				if (!IsValid(Candidate) || Candidate->IsPermanentlyDeceased()) continue;
				const FName CandidateId = ResolveNPCIdForActor(Candidate);
				if (PermanentlyDeceasedNPCIds.Contains(CandidateId)) continue;
				if (const UCB_EGACombatEscalationComponent* CombatComp = Candidate->GetCombatEscalationComponent())
				{
					if (CombatComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) continue;
				}
				if (const UEGA_AgentComponent* CandidateAgent = Candidate->GetAgentComponent())
				{
					if (CandidateAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) continue;
				}
				LivingCandidates.Add(Candidate);
			}

			for (const FName& DeceasedId : PermanentlyDeceasedNPCIds)
			{
				ACB_EGATownNPCCharacter* CorpseNPC = FindTownNPCById(DeceasedId);
				if (!IsValid(CorpseNPC)) continue;
				const FVector CorpseLoc = CorpseNPC->GetActorLocation();
				FGameplayTag CorpseLocationTag = EGA_Tags::Location_TownSquare;
				if (IsValid(CorpseNPC->GetAgentComponent()) && CorpseNPC->GetAgentComponent()->CurrentLocationTag.IsValid())
				{
					CorpseLocationTag = CorpseNPC->GetAgentComponent()->CurrentLocationTag;
				}

				for (ACB_EGATownNPCCharacter* Candidate : LivingCandidates)
				{
					if (!IsValid(Candidate) || Candidate == CorpseNPC) continue;
					const FName CandidateId = ResolveNPCIdForActor(Candidate);
					if (CandidateId == DeceasedId) continue;

					const FVector CandidateLoc = Candidate->GetActorLocation();
					if (FVector::Dist(CandidateLoc, CorpseLoc) > CorpseDiscoveryRangeCm) continue;

					FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(EGA_CorpseDiscoveryLOS), false);
					TraceParams.AddIgnoredActor(Candidate);
					TraceParams.AddIgnoredActor(CorpseNPC);
					FHitResult Hit;
					const bool bBlocked = World->LineTraceSingleByChannel(
						Hit,
						CandidateLoc + FVector(0.0f, 0.0f, 145.0f),
						CorpseLoc + FVector(0.0f, 0.0f, 45.0f),
						ECC_Visibility,
						TraceParams);
					if (bBlocked) continue;

					TArray<FEGA_EpisodicMemorySlot> ExistingSlots;
					MemSub->GetEpisodicMemories(CandidateId, ExistingSlots);
					bool bAlreadyKnowsDeath = false;
					const FString VictimSuffix = DeceasedId.ToString();
					for (const FEGA_EpisodicMemorySlot& Slot : ExistingSlots)
					{
						if (Slot.VerbTag == EGA_Tags::Verb_Murder && Slot.EventId.EndsWith(VictimSuffix))
						{
							bAlreadyKnowsDeath = true;
							break;
						}
					}
					if (bAlreadyKnowsDeath) continue;

					if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();
					if (UEGA_AgentComponent* CandidateAgent = Candidate->GetAgentComponent())
					{
						CandidateAgent->ActiveStateTags.AddTag(EGA_Tags::State_Bereaved);
						CandidateAgent->SyncAuthoritativeMotionStyle();
					}

					FEGA_EpisodicMemorySlot CorpseSlot;
					CorpseSlot.NPCId = CandidateId;
					CorpseSlot.EventId = FString::Printf(TEXT("CorpseFound_D%d_%s"), CurrentDay, *VictimSuffix);
					CorpseSlot.SubjectKey = NAME_None;
					CorpseSlot.SummaryText = FString::Printf(TEXT("发现了 %s 的遗体，现场凶手不明。"), *VictimSuffix);
					CorpseSlot.InitialImportance = 90.0f;
					CorpseSlot.CurrentRetentionScore = 90.0f;
					CorpseSlot.bPermanentLocked = true;
					CorpseSlot.SourceType = EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
					CorpseSlot.SourceCredibilityWeight = 0.85f;
					CorpseSlot.VerbTag = EGA_Tags::Verb_Murder;
					CorpseSlot.LocationTag = CorpseLocationTag;
					CorpseSlot.CreatedDay = CurrentDay;
					CorpseSlot.LastReinforcedDay = CurrentDay;
					MemSub->RecordEpisodicMemory(CandidateId, CorpseSlot);
				}
			}
		}
	}
}

ACB_EGATownNPCCharacter* UCB_EGATownDirectorWorldSubsystem::FindTownNPCById(FName NPCId) const
{
	if (NPCId.IsNone()) return nullptr;

	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		ACB_EGATownNPCCharacter* NPC = WeakNPC.Get();
		if (!IsValid(NPC)) continue;
		if (NPC->NPCId == NPCId || ResolveNPCIdForActor(NPC) == NPCId) return NPC;
	}

	if (const UWorld* World = GetWorld())
	{
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			ACB_EGATownNPCCharacter* NPC = *It;
			if (!IsValid(NPC)) continue;
			if (NPC->NPCId == NPCId || ResolveNPCIdForActor(NPC) == NPCId) return NPC;
		}
	}

	return nullptr;
}

ACB_EGAMicroTownSmartPropActor* UCB_EGATownDirectorWorldSubsystem::FindSmartPropByObjectId(FName ObjectId) const
{
	if (ObjectId.IsNone()) return nullptr;
	const UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
	{
		ACB_EGAMicroTownSmartPropActor* Prop = *It;
		if (!IsValid(Prop)) continue;
		if (const UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent())
		{
			if (Affordance->ObjectId == ObjectId) return Prop;
		}
		if (Prop->GetFName() == ObjectId) return Prop;
	}
	return nullptr;
}

bool UCB_EGATownDirectorWorldSubsystem::IsNPCOrShopPermanentlyHalted(FName NPCOrLocationId) const
{
	if (NPCOrLocationId.IsNone()) return false;
	if (PermanentlyDeceasedNPCIds.Contains(NPCOrLocationId)) return true;

	if (const ACB_EGATownNPCCharacter* NPC = FindTownNPCById(NPCOrLocationId))
	{
		if (NPC->IsPermanentlyDeceased()) return true;
	}

	if (const ACB_EGAMicroTownSmartPropActor* Prop = FindSmartPropByObjectId(NPCOrLocationId))
	{
		if (!Prop->OwnerShopNPCId.IsNone() && PermanentlyDeceasedNPCIds.Contains(Prop->OwnerShopNPCId)) return true;
		if (const UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent())
		{
			if (Affordance->IsShopPermanentlyClosed()) return true;
		}
	}

	if (NPCOrLocationId == TEXT("EGA.Location.Tavern") || NPCOrLocationId == TEXT("Tavern"))
	{
		return PermanentlyDeceasedNPCIds.Contains(TEXT("NPC_MT_InnkeeperTom"));
	}
	if (NPCOrLocationId == TEXT("EGA.Location.Market") || NPCOrLocationId == TEXT("Market"))
	{
		return PermanentlyDeceasedNPCIds.Contains(TEXT("NPC_MT_MerchantGarrick"));
	}
	if (NPCOrLocationId == TEXT("EGA.Location.Blacksmith") || NPCOrLocationId == TEXT("Blacksmith"))
	{
		return PermanentlyDeceasedNPCIds.Contains(TEXT("NPC_MT_BlacksmithOrin"));
	}

	if (const UWorld* World = GetWorld())
	{
		for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
		{
			const ACB_EGAMicroTownSmartPropActor* Prop = *It;
			if (!IsValid(Prop)) continue;
			const UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent();
			if (!IsValid(Affordance)) continue;
			if (Affordance->StationLocationTag.GetTagName() == NPCOrLocationId)
			{
				if (Affordance->IsShopPermanentlyClosed()) return true;
				if (!Prop->OwnerShopNPCId.IsNone() && PermanentlyDeceasedNPCIds.Contains(Prop->OwnerShopNPCId)) return true;
			}
		}
	}

	return false;
}

bool UCB_EGATownDirectorWorldSubsystem::ProcessGarrickMorningRestock(
	int32 CurrentDay,
	float CurrentHour,
	const FString& WeatherSummary)
{
	if (!IsWorldAuthoritative()) return false;

	static const FName GarrickId(TEXT("NPC_MT_MerchantGarrick"));
	if (IsNPCOrShopPermanentlyHalted(GarrickId)) return false;

	ACB_EGATownNPCCharacter* Garrick = FindTownNPCById(GarrickId);
	if (IsValid(Garrick) && Garrick->IsPermanentlyDeceased()) return false;

	const int32 EffectiveDay = FMath::Max(1, CurrentDay);
	if (EffectiveDay == LastGarrickRestockDay) return false;
	if (CurrentHour < 7.5f) return false;

	const bool bWeatherDelaysRestock = WeatherSummary.Contains(TEXT("Rain"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Storm"), ESearchCase::IgnoreCase)
		|| WeatherSummary.Contains(TEXT("Blizzard"), ESearchCase::IgnoreCase);

	if (bWeatherDelaysRestock && CurrentHour < 10.5f)
	{
		const bool bShouldBarkDelay = !bGarrickRestockDelayedByRain || (LastRainDelayBarkDay != EffectiveDay);
		bGarrickRestockDelayedByRain = true;
		CurrentMarketPriceMultiplier = 1.35f;
		if (bShouldBarkDelay)
		{
			LastRainDelayBarkDay = EffectiveDay;
			if (IsValid(Garrick))
			{
				Garrick->TriggerAmbientBark(
					TEXT("大雨耽误了清晨补给车队，货物紧俏，今天市价只能暂涨三成半！"),
					EEGA_FaceEmotion::Sadness,
					EEGA_GestureIntent::Shrug);
			}
			if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
			{
				const ACB_EGAMicroTownSmartPropActor* MarketStall = FindSmartPropByObjectId(TEXT("MarketStall_01"));
				const int32 NIGold = (IsValid(Garrick) && IsValid(Garrick->GetNPCInventoryComponent())) ? Garrick->GetNPCInventoryComponent()->GetMoney() : 0;
				const int32 VitalGold = (IsValid(Garrick) && IsValid(Garrick->GetAgentComponent())) ? Garrick->GetAgentComponent()->VitalNeeds.GoldCoins : 0;
				TMap<FString, FString> Extra;
				Extra.Add(TEXT("day"), FString::FromInt(EffectiveDay));
				Extra.Add(TEXT("hour"), FString::Printf(TEXT("%.2f"), CurrentHour));
				Extra.Add(TEXT("weather"), WeatherSummary);
				Extra.Add(TEXT("price_mult"), FString::Printf(TEXT("%.2f"), CurrentMarketPriceMultiplier));
				Telemetry->EmitGameplayEconomyEvent(
					GarrickId,
					TEXT("morning_restock"),
					TEXT("MarketStall_01"),
					IsValid(MarketStall) ? MarketStall->GetVisualStockCount() : 0,
					IsValid(MarketStall) ? MarketStall->GetMaxVisualStock() : 0,
					NIGold,
					VitalGold,
					TEXT("delayed_by_weather"),
					Extra);
			}
		}
		return false;
	}

	LastGarrickRestockDay = EffectiveDay;
	bGarrickRestockDelayedByRain = false;
	CurrentMarketPriceMultiplier = 1.0f;

	if (IsValid(Garrick))
	{
		if (UNI_InventoryBaseComponent* GarrickInv = Garrick->GetNPCInventoryComponent())
		{
			GarrickInv->TryAddItemByTag(OakhavenTags::Item_Flour, 6);
			GarrickInv->TryAddItemByTag(OakhavenTags::Item_IronIngot, 6);
			GarrickInv->TryAddItemByTag(OakhavenTags::Item_Coal, 6);
			GarrickInv->TryAddItemByTag(OakhavenTags::Item_Food_Apple, 6);
		}
		SyncNPCWalletToAgentVitalNeeds(Garrick);
		Garrick->SyncHeldItemVisualForActivity(TEXT("flour"));
		Garrick->TriggerAmbientBark(
			TEXT("清晨补给车队按时进镇，面粉、铁锭、煤炭和鲜苹果全都补齐啦！"),
			EEGA_FaceEmotion::Joy,
			EEGA_GestureIntent::WaveHand);
	}

	ACB_EGAMicroTownSmartPropActor* MarketStall = FindSmartPropByObjectId(TEXT("MarketStall_01"));
	if (IsValid(MarketStall))
	{
		const int32 Deficit = FMath::Max(0, MarketStall->GetMaxVisualStock() - MarketStall->GetVisualStockCount());
		if (Deficit > 0) MarketStall->TryAddStockAuthoritative(Deficit, Garrick);
	}
	ACB_EGAMicroTownSmartPropActor* AppleBasket = FindSmartPropByObjectId(TEXT("Apple_Basket"));
	if (IsValid(AppleBasket))
	{
		const int32 Deficit = FMath::Max(0, AppleBasket->GetMaxVisualStock() - AppleBasket->GetVisualStockCount());
		if (Deficit > 0) AppleBasket->TryAddStockAuthoritative(Deficit, Garrick);
	}

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		const UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? Garrick->GetNPCInventoryComponent() : nullptr;
		const int32 NIGold = IsValid(GarrickInv) ? GarrickInv->GetMoney() : 0;
		const int32 VitalGold = (IsValid(Garrick) && IsValid(Garrick->GetAgentComponent())) ? Garrick->GetAgentComponent()->VitalNeeds.GoldCoins : 0;
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("day"), FString::FromInt(EffectiveDay));
		Extra.Add(TEXT("hour"), FString::Printf(TEXT("%.2f"), CurrentHour));
		Extra.Add(TEXT("weather"), WeatherSummary);
		Extra.Add(TEXT("flour"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_Flour) : 0));
		Extra.Add(TEXT("iron"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_IronIngot) : 0));
		Extra.Add(TEXT("coal"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_Coal) : 0));
		Extra.Add(TEXT("apple"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple) : 0));
		Extra.Add(TEXT("apple_stock"), FString::Printf(TEXT("%d/%d"),
			IsValid(AppleBasket) ? AppleBasket->GetVisualStockCount() : 0,
			IsValid(AppleBasket) ? AppleBasket->GetMaxVisualStock() : 0));
		Telemetry->EmitGameplayEconomyEvent(
			GarrickId,
			TEXT("morning_restock"),
			TEXT("MarketStall_01"),
			IsValid(MarketStall) ? MarketStall->GetVisualStockCount() : 0,
			IsValid(MarketStall) ? MarketStall->GetMaxVisualStock() : 0,
			NIGold,
			VitalGold,
			TEXT("restocked_ok"),
			Extra);
	}

	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::TryMerchantPurchaseForNPC(
	ACB_EGATownNPCCharacter* Buyer,
	ACB_EGATownNPCCharacter* Seller,
	FGameplayTag ItemTag,
	int32 Quantity,
	int32 UnitPriceCoins,
	FName HeldVisualId)
{
	if (!IsWorldAuthoritative()) return false;
	if (!IsValid(Buyer) || !IsValid(Seller) || !ItemTag.IsValid() || Quantity <= 0 || UnitPriceCoins < 0) return false;
	if (Buyer->IsPermanentlyDeceased() || Seller->IsPermanentlyDeceased()) return false;
	if (IsNPCOrShopPermanentlyHalted(ResolveNPCIdForActor(Buyer)) || IsNPCOrShopPermanentlyHalted(ResolveNPCIdForActor(Seller))) return false;

	UNI_InventoryBaseComponent* BuyerInv = Buyer->GetNPCInventoryComponent();
	UNI_InventoryBaseComponent* SellerInv = Seller->GetNPCInventoryComponent();
	if (!IsValid(BuyerInv) || !IsValid(SellerInv)) return false;

	if (SellerInv->GetItemCountByTag(ItemTag) < Quantity) return false;

	const int32 TotalCost = Quantity * UnitPriceCoins;
	if (TotalCost > 0 && BuyerInv->GetMoney() < TotalCost) return false;

	const FNI_InventoryOperationResult TransferRes = SellerInv->TransferItemsByTag(BuyerInv, ItemTag, Quantity);
	if (!TransferRes.bSuccess) return false;

	if (TotalCost > 0)
	{
		if (!BuyerInv->ConsumeMoney(TotalCost))
		{
			BuyerInv->TransferItemsByTag(SellerInv, ItemTag, Quantity);
			return false;
		}
		SellerInv->AddMoney(TotalCost);
	}

	SyncNPCWalletToAgentVitalNeeds(Buyer);
	SyncNPCWalletToAgentVitalNeeds(Seller);
	Buyer->SyncHeldItemVisualForActivity(HeldVisualId);
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::ProcessTomTavernCookingCycle()
{
	if (!IsWorldAuthoritative()) return false;

	static const FName TomId(TEXT("NPC_MT_InnkeeperTom"));
	if (IsNPCOrShopPermanentlyHalted(TomId)) return false;

	ACB_EGATownNPCCharacter* Tom = FindTownNPCById(TomId);
	if (!IsValid(Tom) || Tom->IsPermanentlyDeceased()) return false;

	ACB_EGAMicroTownSmartPropActor* BreadProp = FindSmartPropByObjectId(TEXT("Bread_Loaf"));
	if (!IsValid(BreadProp)) return false;

	UNI_InventoryBaseComponent* TomInv = Tom->GetNPCInventoryComponent();
	if (!IsValid(TomInv)) return false;

	auto EmitTomEconomy = [&](const FString& SubType, const FString& Detail, const TMap<FString, FString>& Extra = TMap<FString, FString>())
	{
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			const int32 VitalGold = IsValid(Tom->GetAgentComponent()) ? Tom->GetAgentComponent()->VitalNeeds.GoldCoins : 0;
			Telemetry->EmitGameplayEconomyEvent(
				TomId,
				SubType,
				TEXT("Bread_Loaf"),
				BreadProp->GetVisualStockCount(),
				BreadProp->GetMaxVisualStock(),
				TomInv->GetMoney(),
				VitalGold,
				Detail,
				Extra);
		}
	};

	if (BreadProp->GetMaxVisualStock() > 0 && BreadProp->GetVisualStockCount() >= BreadProp->GetMaxVisualStock())
	{
		EmitTomEconomy(TEXT("craft_skipped_full"), TEXT("bread_rack_full"));
		return false;
	}

	FGameplayTag IngredientTag;
	if (TomInv->GetItemCountByTag(OakhavenTags::Item_Flour) >= 1)
	{
		IngredientTag = OakhavenTags::Item_Flour;
	}
	else if (TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple) >= 1)
	{
		IngredientTag = OakhavenTags::Item_Food_Apple;
	}

	if (IngredientTag.IsValid())
	{
		const FNI_InventoryOperationResult RemoveRes = TomInv->TryRemoveItemByTag(IngredientTag, 1);
		if (!RemoveRes.bSuccess) return false;

		Tom->SyncHeldItemVisualForActivity(TEXT("cook"));
		SyncNPCWalletToAgentVitalNeeds(Tom);
		const bool bAdded = BreadProp->TryAddStockAuthoritative(2, Tom);
		if (bAdded)
		{
			TMap<FString, FString> Extra;
			Extra.Add(TEXT("ingredient"), IngredientTag.ToString());
			Extra.Add(TEXT("flour_left"), FString::FromInt(TomInv->GetItemCountByTag(OakhavenTags::Item_Flour)));
			Extra.Add(TEXT("apple_left"), FString::FromInt(TomInv->GetItemCountByTag(OakhavenTags::Item_Food_Apple)));
			EmitTomEconomy(TEXT("craft_produced"), TEXT("baked_tavern_bread"), Extra);
		}
		return bAdded;
	}

	ACB_EGATownNPCCharacter* Garrick = FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
	const int32 FlourUnitPrice = FMath::Max(1, FMath::RoundToInt(10.0f * CurrentMarketPriceMultiplier));
	int32 BoughtFlourQty = 0;
	if (TryMerchantPurchaseForNPC(Tom, Garrick, OakhavenTags::Item_Flour, 2, FlourUnitPrice, TEXT("haul_flour")))
	{
		BoughtFlourQty = 2;
	}
	else if (TryMerchantPurchaseForNPC(Tom, Garrick, OakhavenTags::Item_Flour, 1, FlourUnitPrice, TEXT("haul_flour")))
	{
		BoughtFlourQty = 1;
	}

	const int32 GarrickFlourLeft = (IsValid(Garrick) && IsValid(Garrick->GetNPCInventoryComponent()))
		? Garrick->GetNPCInventoryComponent()->GetItemCountByTag(OakhavenTags::Item_Flour)
		: 0;

	if (BoughtFlourQty > 0)
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("bought_flour"), FString::FromInt(BoughtFlourQty));
		Extra.Add(TEXT("unit_price"), FString::FromInt(FlourUnitPrice));
		Extra.Add(TEXT("tom_flour"), FString::FromInt(TomInv->GetItemCountByTag(OakhavenTags::Item_Flour)));
		Extra.Add(TEXT("garrick_flour"), FString::FromInt(GarrickFlourLeft));
		EmitTomEconomy(TEXT("restock_ok"), FString::Printf(TEXT("bought_flour_qty=%d"), BoughtFlourQty), Extra);
		return true;
	}

	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("unit_price"), FString::FromInt(FlourUnitPrice));
		Extra.Add(TEXT("garrick_flour"), FString::FromInt(GarrickFlourLeft));
		EmitTomEconomy(TEXT("restock_failed"), TEXT("flour_unavailable_or_insufficient_gold"), Extra);
	}

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (CurrentHour >= 6.5f && CurrentHour < 20.5f && (Now - LastTomShortageBarkWorldSeconds >= 90.0))
	{
		LastTomShortageBarkWorldSeconds = Now;
		Tom->TriggerAmbientBark(TEXT("面粉断供了，酒馆烤不出新面包了！"), EEGA_FaceEmotion::Sadness, EEGA_GestureIntent::Shrug);
		EmitTomEconomy(TEXT("shortage_bark"), TEXT("flour_shortage_bark"));
	}
	return false;
}

bool UCB_EGATownDirectorWorldSubsystem::ProcessOrinForgeCraftingCycle()
{
	if (!IsWorldAuthoritative()) return false;

	static const FName OrinId(TEXT("NPC_MT_BlacksmithOrin"));
	if (IsNPCOrShopPermanentlyHalted(OrinId)) return false;

	ACB_EGATownNPCCharacter* Orin = FindTownNPCById(OrinId);
	if (!IsValid(Orin) || Orin->IsPermanentlyDeceased()) return false;

	UNI_InventoryBaseComponent* OrinInv = Orin->GetNPCInventoryComponent();
	if (!IsValid(OrinInv)) return false;

	const bool bHasActiveCraftOrder = HasActiveCraftOrderForPromisor(OrinId);
	ACB_EGAMicroTownSmartPropActor* ForgeProp = FindSmartPropByObjectId(TEXT("Workbench_Forge_01"));

	auto EmitOrinEconomy = [&](const FString& SubType, const FString& Detail, const TMap<FString, FString>& ExtraIn = TMap<FString, FString>())
	{
		if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
		{
			TMap<FString, FString> Extra = ExtraIn;
			Extra.Add(TEXT("iron"), FString::FromInt(OrinInv->GetItemCountByTag(OakhavenTags::Item_IronIngot)));
			Extra.Add(TEXT("coal"), FString::FromInt(OrinInv->GetItemCountByTag(OakhavenTags::Item_Coal)));
			Extra.Add(TEXT("swords"), FString::FromInt(OrinInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword)));
			Extra.Add(TEXT("active_craft_order"), bHasActiveCraftOrder ? TEXT("1") : TEXT("0"));
			const int32 VitalGold = IsValid(Orin->GetAgentComponent()) ? Orin->GetAgentComponent()->VitalNeeds.GoldCoins : 0;
			Telemetry->EmitGameplayEconomyEvent(
				OrinId,
				SubType,
				TEXT("Workbench_Forge_01"),
				IsValid(ForgeProp) ? ForgeProp->GetVisualStockCount() : 0,
				IsValid(ForgeProp) ? ForgeProp->GetMaxVisualStock() : 0,
				OrinInv->GetMoney(),
				VitalGold,
				Detail,
				Extra);
		}
	};

	if (IsValid(ForgeProp)
		&& ForgeProp->GetMaxVisualStock() > 0
		&& ForgeProp->GetVisualStockCount() >= ForgeProp->GetMaxVisualStock()
		&& !bHasActiveCraftOrder)
	{
		SyncNPCWalletToAgentVitalNeeds(Orin);
		EmitOrinEconomy(TEXT("craft_skipped_full"), TEXT("forge_rack_full_no_craft_order"));
		return false;
	}

	const bool bHasIron = OrinInv->GetItemCountByTag(OakhavenTags::Item_IronIngot) >= 1;
	const bool bHasCoal = OrinInv->GetItemCountByTag(OakhavenTags::Item_Coal) >= 1;

	if (bHasIron && bHasCoal)
	{
		const FNI_InventoryOperationResult IronRem = OrinInv->TryRemoveItemByTag(OakhavenTags::Item_IronIngot, 1);
		if (!IronRem.bSuccess) return false;

		const FNI_InventoryOperationResult CoalRem = OrinInv->TryRemoveItemByTag(OakhavenTags::Item_Coal, 1);
		if (!CoalRem.bSuccess)
		{
			OrinInv->TryAddItemByTag(OakhavenTags::Item_IronIngot, 1);
			return false;
		}

		Orin->SyncHeldItemVisualForActivity(TEXT("forge"));

		const FNI_InventoryOperationResult SwordAdd = OrinInv->TryAddItemByTag(OakhavenTags::Item_Weapon_Longsword, 1);
		if (!SwordAdd.bSuccess)
		{
			OrinInv->TryAddItemByTag(OakhavenTags::Item_Hammer, 1);
		}

		if (IsValid(ForgeProp)
			&& ForgeProp->GetMaxVisualStock() > 0
			&& ForgeProp->GetVisualStockCount() < ForgeProp->GetMaxVisualStock())
		{
			ForgeProp->TryAddStockAuthoritative(1, Orin);
		}

		bool bMarkedOrderReady = false;
		if (UWorld* World = GetWorld())
		{
			if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
			{
				if (MemSub->IsSessionOpen())
				{
					const TArray<FEGA_CommitmentRow> OpenOrders = MemSub->GetCommitmentsForPromisor(OrinId, true);
					for (const FEGA_CommitmentRow& Order : OpenOrders)
					{
						if (Order.Kind == EEGA_CommitmentKind::CraftOrder && Order.Status == EEGA_CommitmentStatus::Active)
						{
							if (MemSub->MarkCommitmentReadyToClaim(Order.CommitmentId))
							{
								bMarkedOrderReady = true;
								if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
								{
									MapSub->RefreshCommitmentMarkers();
								}
							}
							break;
						}
					}
				}
			}
		}

		SyncNPCWalletToAgentVitalNeeds(Orin);
		EmitOrinEconomy(
			TEXT("craft_produced"),
			bMarkedOrderReady ? TEXT("forged_and_marked_craft_order_ready") : TEXT("forged_weapon_and_stocked_workbench"));
		return true;
	}

	Orin->SyncHeldItemVisualForActivity(NAME_None);

	ACB_EGATownNPCCharacter* Garrick = FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
	const int32 IronPrice = FMath::Max(1, FMath::RoundToInt(18.0f * CurrentMarketPriceMultiplier));
	const int32 CoalPrice = FMath::Max(1, FMath::RoundToInt(8.0f * CurrentMarketPriceMultiplier));
	const int32 MinNeededCoins = (!bHasIron ? IronPrice : 0) + (!bHasCoal ? CoalPrice : 0);

	// Closed-loop wholesale: sell surplus finished swords to Garrick when low on working capital
	if (IsValid(Garrick) && OrinInv->GetMoney() < MinNeededCoins)
	{
		const int32 SpareSwordsRequired = bHasActiveCraftOrder ? 2 : 1;
		if (OrinInv->GetItemCountByTag(OakhavenTags::Item_Weapon_Longsword) >= SpareSwordsRequired)
		{
			const int32 SwordWholesalePrice = FMath::Max(1, FMath::RoundToInt(42.0f * CurrentMarketPriceMultiplier));
			if (TryMerchantPurchaseForNPC(
				Garrick,
				Orin,
				OakhavenTags::Item_Weapon_Longsword,
				1,
				SwordWholesalePrice,
				TEXT("longsword")))
			{
				TMap<FString, FString> SaleExtra;
				SaleExtra.Add(TEXT("wholesale_price"), FString::FromInt(SwordWholesalePrice));
				SaleExtra.Add(TEXT("garrick_gold"), FString::FromInt(IsValid(Garrick->GetNPCInventoryComponent()) ? Garrick->GetNPCInventoryComponent()->GetMoney() : 0));
				EmitOrinEconomy(TEXT("wholesale_sale"), TEXT("sold_surplus_longsword_to_garrick"), SaleExtra);
			}
		}
	}

	int32 BoughtIronQty = 0;
	int32 BoughtCoalQty = 0;
	if (!bHasIron)
	{
		if (TryMerchantPurchaseForNPC(Orin, Garrick, OakhavenTags::Item_IronIngot, 2, IronPrice, TEXT("iron_ingot"))) BoughtIronQty = 2;
		else if (TryMerchantPurchaseForNPC(Orin, Garrick, OakhavenTags::Item_IronIngot, 1, IronPrice, TEXT("iron_ingot"))) BoughtIronQty = 1;
	}
	if (!bHasCoal)
	{
		if (TryMerchantPurchaseForNPC(Orin, Garrick, OakhavenTags::Item_Coal, 2, CoalPrice, TEXT("coal"))) BoughtCoalQty = 2;
		else if (TryMerchantPurchaseForNPC(Orin, Garrick, OakhavenTags::Item_Coal, 1, CoalPrice, TEXT("coal"))) BoughtCoalQty = 1;
	}

	const bool bPurchasedAny = (BoughtIronQty > 0 || BoughtCoalQty > 0);
	const UNI_InventoryBaseComponent* GarrickInv = IsValid(Garrick) ? Garrick->GetNPCInventoryComponent() : nullptr;
	SyncNPCWalletToAgentVitalNeeds(Orin);
	if (bPurchasedAny)
	{
		TMap<FString, FString> RestockExtra;
		RestockExtra.Add(TEXT("bought_iron"), FString::FromInt(BoughtIronQty));
		RestockExtra.Add(TEXT("bought_coal"), FString::FromInt(BoughtCoalQty));
		RestockExtra.Add(TEXT("garrick_iron"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_IronIngot) : 0));
		RestockExtra.Add(TEXT("garrick_coal"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_Coal) : 0));
		EmitOrinEconomy(
			TEXT("restock_ok"),
			FString::Printf(TEXT("bought_iron=%d_coal=%d"), BoughtIronQty, BoughtCoalQty),
			RestockExtra);
		return true;
	}

	{
		TMap<FString, FString> FailExtra;
		FailExtra.Add(TEXT("need_iron"), bHasIron ? TEXT("0") : TEXT("1"));
		FailExtra.Add(TEXT("need_coal"), bHasCoal ? TEXT("0") : TEXT("1"));
		FailExtra.Add(TEXT("min_needed_gold"), FString::FromInt(MinNeededCoins));
		FailExtra.Add(TEXT("garrick_iron"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_IronIngot) : 0));
		FailExtra.Add(TEXT("garrick_coal"), FString::FromInt(IsValid(GarrickInv) ? GarrickInv->GetItemCountByTag(OakhavenTags::Item_Coal) : 0));
		EmitOrinEconomy(TEXT("restock_failed"), TEXT("missing_materials_or_gold_at_merchant"), FailExtra);
	}

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (CurrentHour >= 6.5f && CurrentHour < 20.5f && (Now - LastOrinShortageBarkWorldSeconds >= 90.0))
	{
		LastOrinShortageBarkWorldSeconds = Now;
		Orin->TriggerAmbientBark(TEXT("铁锭和煤炭断货了，锻造台只能先停火！"), EEGA_FaceEmotion::Sadness, EEGA_GestureIntent::CrossArms);
		EmitOrinEconomy(TEXT("shortage_bark"), TEXT("iron_or_coal_shortage_bark"));
	}

	return false;
}

bool UCB_EGATownDirectorWorldSubsystem::ProcessVillagerMealOrCredit(ACB_EGATownNPCCharacter* Diner, int32 CurrentDay)
{
	if (!IsWorldAuthoritative()) return false;

	static const FName TomId(TEXT("NPC_MT_InnkeeperTom"));
	if (IsNPCOrShopPermanentlyHalted(TomId)) return false;

	ACB_EGATownNPCCharacter* Tom = FindTownNPCById(TomId);
	if (!IsValid(Tom) || Tom->IsPermanentlyDeceased()) return false;
	if (!IsValid(Diner) || Diner->IsPermanentlyDeceased() || Diner == Tom) return false;
	if (IsNPCOrShopPermanentlyHalted(ResolveNPCIdForActor(Diner))) return false;

	ACB_EGAMicroTownSmartPropActor* BreadProp = FindSmartPropByObjectId(TEXT("Bread_Loaf"));
	if (!IsValid(BreadProp) || BreadProp->GetVisualStockCount() <= 0) return false;

	UNI_InventoryBaseComponent* DinerInv = Diner->GetNPCInventoryComponent();
	UNI_InventoryBaseComponent* TomInv = Tom->GetNPCInventoryComponent();
	if (!IsValid(DinerInv) || !IsValid(TomInv)) return false;

	constexpr int32 MealCostCoins = 8;
	const int32 EffectiveDay = FMath::Max(1, CurrentDay);

	if (DinerInv->GetMoney() >= MealCostCoins)
	{
		if (!BreadProp->TryConsumeStockAuthoritative(1, Diner, false, false)) return false;
		DinerInv->ConsumeMoney(MealCostCoins);
		TomInv->AddMoney(MealCostCoins);
		Diner->SyncHeldItemVisualForActivity(TEXT("bread"));
		if (UEGA_AgentComponent* DinerAgent = Diner->GetAgentComponent())
		{
			DinerAgent->AdjustVitalNeedsAuthoritative(-0.35f, 0.0f, 0.05f, 0.0f, -MealCostCoins);
		}
		SyncNPCWalletToAgentVitalNeeds(Diner);
		SyncNPCWalletToAgentVitalNeeds(Tom);
		return true;
	}

	UWorld* World = GetWorld();
	UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub)) return false;
	if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

	if (!BreadProp->TryConsumeStockAuthoritative(1, Diner, false, false)) return false;

	const FName DebtorId = ResolveNPCIdForActor(Diner);
	++DebtSequenceCounter;

	FEGA_DebtLedgerRow DebtRow;
	DebtRow.DebtId = FString::Printf(TEXT("Debt_D%d_%s_%s_%d"), EffectiveDay, *DebtorId.ToString(), *TomId.ToString(), DebtSequenceCounter);
	DebtRow.DebtorId = DebtorId;
	DebtRow.CreditorId = TomId;
	DebtRow.AmountCoins = MealCostCoins;
	DebtRow.ItemReason = TEXT("TavernMealTab");
	DebtRow.CreatedDay = EffectiveDay;
	DebtRow.DueDay = EffectiveDay + 1;
	DebtRow.Status = EEGA_DebtStatus::Open;
	MemSub->RecordDebt(DebtRow);

	Diner->SyncHeldItemVisualForActivity(TEXT("ale_mug"));
	if (UEGA_AgentComponent* DinerAgent = Diner->GetAgentComponent())
	{
		DinerAgent->AdjustVitalNeedsAuthoritative(-0.35f, 0.0f, 0.05f, 0.0f, 0);
	}
	Diner->TriggerAmbientBark(TEXT("老汤姆，今天手头紧，先记账上！"), EEGA_FaceEmotion::Guilt, EEGA_GestureIntent::Shrug);
	return true;
}

int32 UCB_EGATownDirectorWorldSubsystem::ProcessOverdueDebtCollections(int32 CurrentDay)
{
	if (!IsWorldAuthoritative()) return 0;
	UWorld* World = GetWorld();
	UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub)) return 0;
	if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

	const int32 EffectiveDay = FMath::Max(1, CurrentDay);
	TArray<FEGA_DebtLedgerRow> NewlyOverdue;
	MemSub->EvaluateOverdueDebts(EffectiveDay, NewlyOverdue);

	TMap<FString, FEGA_DebtLedgerRow> OverdueById;
	for (const FEGA_DebtLedgerRow& Row : NewlyOverdue)
	{
		if (Row.Status == EEGA_DebtStatus::Overdue) OverdueById.Add(Row.DebtId, Row);
	}

	auto CollectCreditorOverdue = [&](const ACB_EGATownNPCCharacter* CandidateCreditor)
	{
		if (!IsValid(CandidateCreditor) || CandidateCreditor->IsPermanentlyDeceased()) return;
		const FName CreditorId = ResolveNPCIdForActor(CandidateCreditor);
		const TArray<FEGA_DebtLedgerRow> UnpaidRows = MemSub->GetDebtsForCreditor(CreditorId, true);
		for (const FEGA_DebtLedgerRow& Row : UnpaidRows)
		{
			if (Row.Status == EEGA_DebtStatus::Overdue) OverdueById.Add(Row.DebtId, Row);
		}
	};

	for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
	{
		CollectCreditorOverdue(WeakNPC.Get());
	}
	if (World)
	{
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			CollectCreditorOverdue(*It);
		}
	}

	int32 ProcessedCollections = 0;
	for (const TPair<FString, FEGA_DebtLedgerRow>& Pair : OverdueById)
	{
		const FEGA_DebtLedgerRow& Debt = Pair.Value;
		ACB_EGATownNPCCharacter* Creditor = FindTownNPCById(Debt.CreditorId);
		ACB_EGATownNPCCharacter* Debtor = FindTownNPCById(Debt.DebtorId);
		if (!IsValid(Creditor) || !IsValid(Debtor)) continue;
		if (Creditor->IsPermanentlyDeceased() || Debtor->IsPermanentlyDeceased()) continue;

		++ProcessedCollections;
		Creditor->TriggerAmbientBark(TEXT("欠我的账到期了，今天必须还！"), EEGA_FaceEmotion::Anger, EEGA_GestureIntent::PointFinger);

		UNI_InventoryBaseComponent* DebtorInv = Debtor->GetNPCInventoryComponent();
		UNI_InventoryBaseComponent* CreditorInv = Creditor->GetNPCInventoryComponent();
		if (IsValid(DebtorInv) && IsValid(CreditorInv) && DebtorInv->GetMoney() >= Debt.AmountCoins)
		{
			if (DebtorInv->ConsumeMoney(Debt.AmountCoins))
			{
				CreditorInv->AddMoney(Debt.AmountCoins);
				MemSub->RepayDebt(Debt.DebtId, EffectiveDay);
				Debtor->TriggerAmbientBark(TEXT("别动怒，我这就把欠款全数还上！"), EEGA_FaceEmotion::Guilt, EEGA_GestureIntent::WaveHand);
				continue;
			}
		}

		if (UCB_EGACombatEscalationComponent* CreditorCombat = Creditor->GetCombatEscalationComponent())
		{
			const bool bAlreadyBrawlingDebtor = (CreditorCombat->EscalationLevel >= EEGA_CombatEscalationLevel::L2_UnarmedBrawl
				&& CreditorCombat->ActiveOpponentActor == Debtor);
			if (!bAlreadyBrawlingDebtor)
			{
				CreditorCombat->RequestEscalateConflict(
					Creditor,
					Debtor,
					EEGA_CombatEscalationLevel::L2_UnarmedBrawl,
					TEXT("UnpaidDebt"),
					Debt.AmountCoins);
			}
		}
	}

	return ProcessedCollections;
}

bool UCB_EGATownDirectorWorldSubsystem::CreateValidatedCommitment(
	const FEGA_CommitmentProposal& Proposal,
	FString& OutCommitmentId,
	FString& OutRejectionReason)
{
	OutCommitmentId.Reset();
	OutRejectionReason.Reset();

	if (!IsWorldAuthoritative())
	{
		OutRejectionReason = TEXT("NoAuthority");
		return false;
	}
	if (IsNPCOrShopPermanentlyHalted(Proposal.PromisorId))
	{
		OutRejectionReason = TEXT("PromisorPermanentlyDeceased");
		return false;
	}

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	FGameplayTagContainer PromisorKnowledgeTags;
	if (const ACB_EGATownNPCCharacter* PromisorNPC = FindTownNPCById(Proposal.PromisorId))
	{
		PromisorKnowledgeTags.AppendTags(PromisorNPC->InitialKnowledgeTags);
		if (const UEGA_AgentComponent* AgentComp = PromisorNPC->GetAgentComponent())
		{
			PromisorKnowledgeTags.AppendTags(AgentComp->AuthorizedKnowledgeTags);
			if (IsValid(AgentComp->CharacterCard))
			{
				PromisorKnowledgeTags.AppendTags(AgentComp->CharacterCard->KnowledgePermissionTags);
			}
		}
		else if (IsValid(PromisorNPC->CharacterCard))
		{
			PromisorKnowledgeTags.AppendTags(PromisorNPC->CharacterCard->KnowledgePermissionTags);
		}
	}

	FEGA_CommitmentRow ValidatedRow;
	if (!FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(
		Proposal,
		CurrentDay,
		CurrentHour,
		PromisorKnowledgeTags,
		ValidatedRow,
		OutRejectionReason))
	{
		return false;
	}

	UWorld* World = GetWorld();
	UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub))
	{
		OutRejectionReason = TEXT("MemorySubsystemUnavailable");
		return false;
	}
	if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

	if (!MemSub->UpsertCommitment(ValidatedRow))
	{
		OutRejectionReason = TEXT("CommitmentUpsertFailed");
		return false;
	}

	OutCommitmentId = ValidatedRow.CommitmentId;
	if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
	{
		MapSub->RefreshCommitmentMarkers();
	}
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::TryFulfillPlayerCommitment(
	const FString& CommitmentId,
	APlayerController* PlayerController,
	FString& OutOutcomeMessage)
{
	OutOutcomeMessage.Reset();

	if (!IsWorldAuthoritative())
	{
		OutOutcomeMessage = TEXT("NoAuthority");
		return false;
	}
	if (CommitmentId.IsEmpty() || !IsValid(PlayerController))
	{
		OutOutcomeMessage = TEXT("InvalidCommitmentOrPlayer");
		return false;
	}

	UWorld* World = GetWorld();
	UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub))
	{
		OutOutcomeMessage = TEXT("MemorySubsystemUnavailable");
		return false;
	}
	if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

	FEGA_CommitmentRow TargetRow;
	bool bFoundOpen = false;
	const TArray<FEGA_CommitmentRow> OpenCommitments = MemSub->GetAllOpenCommitments();
	for (const FEGA_CommitmentRow& Row : OpenCommitments)
	{
		if (Row.CommitmentId == CommitmentId)
		{
			TargetRow = Row;
			bFoundOpen = true;
			break;
		}
	}
	if (!bFoundOpen || !TargetRow.IsOpenCommitment())
	{
		OutOutcomeMessage = TEXT("CommitmentNotOpenOrNotFound");
		return false;
	}

	if (IsNPCOrShopPermanentlyHalted(TargetRow.PromisorId))
	{
		OutOutcomeMessage = TEXT("PromisorPermanentlyDeceased");
		return false;
	}

	ACB_EGATownNPCCharacter* PromisorNPC = FindTownNPCById(TargetRow.PromisorId);
	if (!IsValid(PromisorNPC) || PromisorNPC->IsPermanentlyDeceased())
	{
		OutOutcomeMessage = TEXT("PromisorUnavailable");
		return false;
	}

	UNI_InventoryBaseComponent* PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerController);
	if (!IsValid(PlayerInv) && IsValid(PlayerController->GetPawn()))
	{
		PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(PlayerController->GetPawn());
	}
	UNI_InventoryBaseComponent* PromisorInv = PromisorNPC->GetNPCInventoryComponent();
	if (!IsValid(PlayerInv) || !IsValid(PromisorInv))
	{
		OutOutcomeMessage = TEXT("InventoryUnavailable");
		return false;
	}

	FGameplayTag ItemTag = UCB_EmbodiedAgentBridgeWiring::ResolveRegisteredItemTag(TargetRow.ItemId, &PromisorNPC->SymbolicItemTagAliases);
	if (!ItemTag.IsValid() && !TargetRow.ItemId.IsNone())
	{
		const FString LowerItem = TargetRow.ItemId.ToString().ToLower();
		if (LowerItem.Contains(TEXT("longsword")) || LowerItem.Contains(TEXT("sword"))) ItemTag = OakhavenTags::Item_Weapon_Longsword;
		else if (LowerItem.Contains(TEXT("hammer"))) ItemTag = OakhavenTags::Item_Hammer;
		else if (LowerItem.Contains(TEXT("flour"))) ItemTag = OakhavenTags::Item_Flour;
		else if (LowerItem.Contains(TEXT("bread"))) ItemTag = OakhavenTags::Item_Food_Bread;
		else if (LowerItem.Contains(TEXT("apple"))) ItemTag = OakhavenTags::Item_Food_Apple;
		else if (LowerItem.Contains(TEXT("iron"))) ItemTag = OakhavenTags::Item_IronIngot;
		else if (LowerItem.Contains(TEXT("coal"))) ItemTag = OakhavenTags::Item_Coal;
		else if (LowerItem.Contains(TEXT("ale"))) ItemTag = OakhavenTags::Item_Drink_AleMug;
	}

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	switch (TargetRow.Kind)
	{
	case EEGA_CommitmentKind::CraftOrder:
	{
		if (TargetRow.Status != EEGA_CommitmentStatus::ReadyToClaim)
		{
			OutOutcomeMessage = TEXT("CraftOrderNotReadyToClaim");
			return false;
		}
		if (!ItemTag.IsValid())
		{
			OutOutcomeMessage = TEXT("UnknownCraftItemTag");
			return false;
		}
		if (TargetRow.AgreedPrice > 0 && PlayerInv->GetMoney() < TargetRow.AgreedPrice)
		{
			OutOutcomeMessage = TEXT("InsufficientPlayerCoins");
			return false;
		}

		bool bGoldDeducted = false;
		if (TargetRow.AgreedPrice > 0)
		{
			if (!PlayerInv->ConsumeMoney(TargetRow.AgreedPrice))
			{
				OutOutcomeMessage = TEXT("PlayerGoldDeductionFailed");
				return false;
			}
			bGoldDeducted = true;
		}

		FNI_InventoryOperationResult GrantRes;
		if (PromisorInv->GetItemCountByTag(ItemTag) >= TargetRow.Quantity)
		{
			GrantRes = PromisorInv->TransferItemsByTag(PlayerInv, ItemTag, TargetRow.Quantity);
		}
		else
		{
			GrantRes = PlayerInv->TryAddItemByTag(ItemTag, TargetRow.Quantity);
		}
		if (!GrantRes.bSuccess)
		{
			if (bGoldDeducted && TargetRow.AgreedPrice > 0) PlayerInv->AddMoney(TargetRow.AgreedPrice);
			OutOutcomeMessage = TEXT("PlayerInventoryAddFailed");
			return false;
		}

		if (bGoldDeducted && TargetRow.AgreedPrice > 0)
		{
			PromisorInv->AddMoney(TargetRow.AgreedPrice);
			SyncNPCWalletToAgentVitalNeeds(PromisorNPC);
		}
		OutOutcomeMessage = FString::Printf(TEXT("Claimed %dx %s for %d coins."), TargetRow.Quantity, *TargetRow.ItemId.ToString(), TargetRow.AgreedPrice);
		break;
	}
	case EEGA_CommitmentKind::DeliverItem:
	{
		if (!ItemTag.IsValid())
		{
			OutOutcomeMessage = TEXT("UnknownDeliveryItemTag");
			return false;
		}
		if (PlayerInv->GetItemCountByTag(ItemTag) < TargetRow.Quantity)
		{
			OutOutcomeMessage = TEXT("InsufficientDeliveryItems");
			return false;
		}
		if (TargetRow.AgreedPrice > 0 && PromisorInv->GetMoney() < TargetRow.AgreedPrice)
		{
			OutOutcomeMessage = TEXT("PromisorInsufficientCoins");
			return false;
		}

		const FNI_InventoryOperationResult TransferRes = PlayerInv->TransferItemsByTag(PromisorInv, ItemTag, TargetRow.Quantity);
		if (!TransferRes.bSuccess)
		{
			OutOutcomeMessage = TEXT("DeliveryItemTransferFailed");
			return false;
		}
		if (TargetRow.AgreedPrice > 0)
		{
			PromisorInv->ConsumeMoney(TargetRow.AgreedPrice);
			PlayerInv->AddMoney(TargetRow.AgreedPrice);
			SyncNPCWalletToAgentVitalNeeds(PromisorNPC);
		}
		OutOutcomeMessage = FString::Printf(TEXT("Delivered %dx %s for %d coins."), TargetRow.Quantity, *TargetRow.ItemId.ToString(), TargetRow.AgreedPrice);
		break;
	}
	case EEGA_CommitmentKind::RepayDebt:
	{
		if (TargetRow.AgreedPrice > 0)
		{
			if (PlayerInv->GetMoney() < TargetRow.AgreedPrice)
			{
				OutOutcomeMessage = TEXT("InsufficientPlayerCoins");
				return false;
			}
			PlayerInv->ConsumeMoney(TargetRow.AgreedPrice);
			PromisorInv->AddMoney(TargetRow.AgreedPrice);
			SyncNPCWalletToAgentVitalNeeds(PromisorNPC);
		}
		OutOutcomeMessage = FString::Printf(TEXT("Settled debt commitment (%d coins)."), TargetRow.AgreedPrice);
		break;
	}
	default:
		OutOutcomeMessage = TEXT("Commitment fulfilled.");
		break;
	}

	if (!MemSub->FulfillCommitment(CommitmentId, CurrentDay))
	{
		OutOutcomeMessage = TEXT("CommitmentFulfillFailed");
		return false;
	}

	if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
	{
		MapSub->RefreshCommitmentMarkers();
	}
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::FindOpenCraftOrderCommitment(
	FName PromisorId,
	FName PromiseeKey,
	FEGA_CommitmentRow& OutCommitment) const
{
	OutCommitment = FEGA_CommitmentRow();
	if (PromisorId.IsNone()) return false;
	const UWorld* World = GetWorld();
	if (!World) return false;

	const UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (!IsValid(MemSub) || !MemSub->IsSessionOpen()) return false;

	const TArray<FEGA_CommitmentRow> OpenOrders = MemSub->GetCommitmentsForPromisor(PromisorId, true);
	const FEGA_CommitmentRow* ReadyMatch = nullptr;
	const FEGA_CommitmentRow* ActiveMatch = nullptr;
	for (const FEGA_CommitmentRow& Row : OpenOrders)
	{
		if (Row.Kind != EEGA_CommitmentKind::CraftOrder || !Row.IsOpenCommitment()) continue;
		const bool bPromiseeMatches = PromiseeKey.IsNone()
			|| Row.PromiseeKey == PromiseeKey
			|| Row.PromiseeKey == TEXT("Player_Local");
		if (!bPromiseeMatches) continue;

		if (Row.Status == EEGA_CommitmentStatus::ReadyToClaim && !ReadyMatch) ReadyMatch = &Row;
		else if (Row.Status == EEGA_CommitmentStatus::Active && !ActiveMatch) ActiveMatch = &Row;
	}

	if (ReadyMatch)
	{
		OutCommitment = *ReadyMatch;
		return true;
	}
	if (ActiveMatch)
	{
		OutCommitment = *ActiveMatch;
		return true;
	}
	return false;
}

bool UCB_EGATownDirectorWorldSubsystem::FindOpenCraftOrderForPlayer(
	FName PromisorId,
	const AActor* PlayerOrPC,
	FEGA_CommitmentRow& OutCommitment) const
{
	const FName PlayerKey = ResolveActorSubjectKey(PlayerOrPC);
	return FindOpenCraftOrderCommitment(PromisorId, PlayerKey, OutCommitment);
}

void UCB_EGATownDirectorWorldSubsystem::RecordUnseenTheft(
	FName OwnerNPCId,
	FName PropId,
	FGameplayTag ItemTag,
	const FString& ItemDisplayName,
	int32 MissingQty,
	bool bAlsoDeductOwnerShopInventory)
{
	if (!IsWorldAuthoritative()) return;
	if (OwnerNPCId.IsNone() || MissingQty <= 0) return;

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	FString CleanDisplayName = ItemDisplayName.TrimStartAndEnd();
	if (CleanDisplayName.IsEmpty() && ItemTag.IsValid())
	{
		CleanDisplayName = OakhavenTags::GetItemDisplayName(ItemTag).ToString().TrimStartAndEnd();
	}
	if (CleanDisplayName.IsEmpty()) CleanDisplayName = !PropId.IsNone() ? PropId.ToString() : TEXT("货物");

	int32 DeductedFromShopInv = 0;
	if (bAlsoDeductOwnerShopInventory && ItemTag.IsValid())
	{
		if (ACB_EGATownNPCCharacter* OwnerNPC = FindTownNPCById(OwnerNPCId))
		{
			if (UNI_InventoryBaseComponent* OwnerInv = OwnerNPC->GetNPCInventoryComponent())
			{
				const int32 Available = OwnerInv->GetItemCountByTag(ItemTag);
				const int32 ToRemove = FMath::Min(Available, MissingQty);
				if (ToRemove > 0)
				{
					const FNI_InventoryOperationResult RemRes = OwnerInv->TryRemoveItemByTag(ItemTag, ToRemove);
					if (RemRes.bSuccess) DeductedFromShopInv = ToRemove;
				}
			}
		}
	}

	bool bMerged = false;
	for (FCB_UnseenTheftRecord& Existing : PendingUnseenThefts)
	{
		if (!Existing.bDiscoveredByOwner
			&& Existing.OwnerNPCId == OwnerNPCId
			&& Existing.PropId == PropId
			&& Existing.ItemTag == ItemTag
			&& Existing.DayStolen == CurrentDay)
		{
			Existing.MissingQty += MissingQty;
			Existing.HourStolen = CurrentHour;
			if (!CleanDisplayName.IsEmpty()) Existing.ItemDisplayName = CleanDisplayName;
			bMerged = true;
			break;
		}
	}

	if (!bMerged)
	{
		FCB_UnseenTheftRecord Record;
		Record.OwnerNPCId = OwnerNPCId;
		Record.PropId = PropId;
		Record.ItemTag = ItemTag;
		Record.ItemDisplayName = CleanDisplayName;
		Record.MissingQty = MissingQty;
		Record.DayStolen = CurrentDay;
		Record.HourStolen = CurrentHour;
		Record.bDiscoveredByOwner = false;
		Record.DayDiscovered = 0;
		PendingUnseenThefts.Add(MoveTemp(Record));
	}

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("prop_id"), PropId.ToString());
		Extra.Add(TEXT("item_tag"), ItemTag.ToString());
		Extra.Add(TEXT("hour_stolen"), FString::Printf(TEXT("%.2f"), CurrentHour));
		Extra.Add(TEXT("deducted_owner_shop_qty"), FString::FromInt(DeductedFromShopInv));
		Telemetry->EmitGameplayTheftAuditEvent(
			OwnerNPCId,
			TEXT("unseen_logged"),
			CleanDisplayName,
			MissingQty,
			CurrentDay,
			FString::Printf(TEXT("unseen_theft_recorded prop=%s deducted_shop=%d"), *PropId.ToString(), DeductedFromShopInv),
			Extra);
	}
}

int32 UCB_EGATownDirectorWorldSubsystem::AuditAllUnseenTheftsOnDawn()
{
	if (!IsWorldAuthoritative()) return 0;

	TSet<FName> OwnersWithPending;
	for (const FCB_UnseenTheftRecord& Rec : PendingUnseenThefts)
	{
		if (!Rec.bDiscoveredByOwner && !Rec.OwnerNPCId.IsNone()) OwnersWithPending.Add(Rec.OwnerNPCId);
	}

	int32 TotalDiscovered = 0;
	for (const FName& OwnerId : OwnersWithPending)
	{
		TotalDiscovered += AuditUnseenTheftsForOwner(OwnerId, /*bForceEvenIfSleeping=*/true);
	}
	return TotalDiscovered;
}

int32 UCB_EGATownDirectorWorldSubsystem::AuditUnseenTheftsForOwner(FName OwnerNPCId, bool bForceEvenIfSleeping)
{
	if (!IsWorldAuthoritative() || OwnerNPCId.IsNone()) return 0;
	if (IsNPCOrShopPermanentlyHalted(OwnerNPCId)) return 0;

	ACB_EGATownNPCCharacter* OwnerNPC = FindTownNPCById(OwnerNPCId);
	if (IsValid(OwnerNPC) && OwnerNPC->IsPermanentlyDeceased()) return 0;

	bool bOwnerIsSleeping = false;
	if (IsValid(OwnerNPC))
	{
		if (const UEGA_AgentComponent* AgentComp = OwnerNPC->GetAgentComponent())
		{
			bOwnerIsSleeping = (AgentComp->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping);
		}
	}
	if (bOwnerIsSleeping && !bForceEvenIfSleeping) return 0;

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);
	const bool bIsNightWindow = (CurrentHour >= 20.5f || CurrentHour < 6.0f);

	TArray<int32> MatchingIndices;
	for (int32 Idx = 0; Idx < PendingUnseenThefts.Num(); ++Idx)
	{
		const FCB_UnseenTheftRecord& Rec = PendingUnseenThefts[Idx];
		if (Rec.bDiscoveredByOwner || Rec.OwnerNPCId != OwnerNPCId || Rec.MissingQty <= 0) continue;

		// Unless forced by dawn rollover, avoid instant telepathic discovery during the exact same night while still night.
		const bool bOvernightOrNextDay = (CurrentDay > Rec.DayStolen)
			|| (!bIsNightWindow && (Rec.HourStolen >= 20.0f || Rec.HourStolen < 6.0f));
		if (!bForceEvenIfSleeping && !bOvernightOrNextDay && bIsNightWindow) continue;

		MatchingIndices.Add(Idx);
	}
	if (MatchingIndices.IsEmpty()) return 0;

	TMap<FString, int32> MissingByItemName;
	int32 TotalMissingQty = 0;
	TArray<FString> PropNames;
	for (const int32 Idx : MatchingIndices)
	{
		FCB_UnseenTheftRecord& Rec = PendingUnseenThefts[Idx];
		Rec.bDiscoveredByOwner = true;
		Rec.DayDiscovered = CurrentDay;

		const FString Label = Rec.ItemDisplayName.IsEmpty() ? Rec.PropId.ToString() : Rec.ItemDisplayName;
		MissingByItemName.FindOrAdd(Label) += Rec.MissingQty;
		TotalMissingQty += Rec.MissingQty;
		if (!Rec.PropId.IsNone()) PropNames.AddUnique(Rec.PropId.ToString());
	}

	TArray<FString> ItemParts;
	for (const TPair<FString, int32>& Pair : MissingByItemName)
	{
		ItemParts.Add(FString::Printf(TEXT("%d份%s"), Pair.Value, *Pair.Key));
	}
	const FString CombinedItemsStr = FString::Join(ItemParts, TEXT("、"));
	const FString PropListStr = PropNames.IsEmpty() ? TEXT("货摊") : FString::Join(PropNames, TEXT("/"));
	const FString DiscoverySummary = FString::Printf(
		TEXT("清点货摊（%s）时发现少了 %s，账上却一文没进，肯定是昨晚遭贼了！"),
		*PropListStr,
		*CombinedItemsStr);

	if (FString* ExistingSummary = DiscoveredTheftSummaries.Find(OwnerNPCId))
	{
		if (!ExistingSummary->Contains(CombinedItemsStr))
		{
			*ExistingSummary = *ExistingSummary + TEXT(" ") + DiscoverySummary;
		}
	}
	else
	{
		DiscoveredTheftSummaries.Add(OwnerNPCId, DiscoverySummary);
	}

	UWorld* World = GetWorld();
	FGameplayTag ShopLocationTag = EGA_Tags::Location_TownSquare;
	if (IsValid(OwnerNPC) && IsValid(OwnerNPC->GetAgentComponent()) && OwnerNPC->GetAgentComponent()->CurrentLocationTag.IsValid())
	{
		ShopLocationTag = OwnerNPC->GetAgentComponent()->CurrentLocationTag;
	}

	if (UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World))
	{
		if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

		FEGA_EpisodicMemorySlot DiscoverySlot;
		DiscoverySlot.NPCId = OwnerNPCId;
		DiscoverySlot.EventId = FString::Printf(TEXT("TheftAudit_D%d_%s_%d"), CurrentDay, *OwnerNPCId.ToString(), TotalMissingQty);
		DiscoverySlot.SubjectKey = FName(TEXT("UnknownNightThief"));
		DiscoverySlot.SummaryText = DiscoverySummary;
		DiscoverySlot.InitialImportance = 86.0f;
		DiscoverySlot.CurrentRetentionScore = 86.0f;
		DiscoverySlot.bPermanentLocked = false;
		DiscoverySlot.SourceType = EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
		DiscoverySlot.SourceCredibilityWeight = 0.85f;
		DiscoverySlot.VerbTag = EGA_Tags::Verb_Steal;
		DiscoverySlot.LocationTag = ShopLocationTag;
		DiscoverySlot.CreatedDay = CurrentDay;
		DiscoverySlot.LastReinforcedDay = CurrentDay;
		MemSub->RecordEpisodicMemory(OwnerNPCId, DiscoverySlot);

		// Also pass word to Guard Roderick so the town guard knows a night break-in happened
		static const FName GuardRoderickId(TEXT("NPC_MT_GuardRoderick"));
		if (OwnerNPCId != GuardRoderickId && !IsNPCOrShopPermanentlyHalted(GuardRoderickId))
		{
			FEGA_EpisodicMemorySlot GuardReportSlot = DiscoverySlot;
			GuardReportSlot.NPCId = GuardRoderickId;
			GuardReportSlot.EventId = FString::Printf(TEXT("TheftReport_D%d_%s_%d"), CurrentDay, *OwnerNPCId.ToString(), TotalMissingQty);
			GuardReportSlot.SummaryText = FString::Printf(TEXT("%s报案称：%s"), *OwnerNPCId.ToString(), *DiscoverySummary);
			GuardReportSlot.InitialImportance = 74.0f;
			GuardReportSlot.CurrentRetentionScore = 74.0f;
			GuardReportSlot.SourceType = EEGA_EpistemicSourceType::TrustedOfficialReport;
			GuardReportSlot.SourceCredibilityWeight = 0.75f;
			MemSub->RecordEpisodicMemory(GuardRoderickId, GuardReportSlot);
		}
	}

	if (IsValid(OwnerNPC) && !bOwnerIsSleeping)
	{
		OwnerNPC->TriggerAmbientBark(DiscoverySummary, EEGA_FaceEmotion::Anger, EEGA_GestureIntent::SlamTable);
	}

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(this))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("props"), PropListStr);
		Extra.Add(TEXT("owner_sleeping"), bOwnerIsSleeping ? TEXT("1") : TEXT("0"));
		Extra.Add(TEXT("summary"), DiscoverySummary);
		Telemetry->EmitGameplayTheftAuditEvent(
			OwnerNPCId,
			TEXT("dawn_discovered"),
			CombinedItemsStr,
			TotalMissingQty,
			CurrentDay,
			DiscoverySummary,
			Extra);
	}

	return MatchingIndices.Num();
}

FString UCB_EGATownDirectorWorldSubsystem::GetDiscoveredTheftAuditSummary(FName OwnerNPCId) const
{
	if (OwnerNPCId.IsNone()) return FString();
	if (const FString* Found = DiscoveredTheftSummaries.Find(OwnerNPCId)) return *Found;
	return FString();
}

int32 UCB_EGATownDirectorWorldSubsystem::GetPendingUnseenTheftCount(FName OwnerNPCId) const
{
	int32 Count = 0;
	for (const FCB_UnseenTheftRecord& Rec : PendingUnseenThefts)
	{
		if (Rec.bDiscoveredByOwner) continue;
		if (!OwnerNPCId.IsNone() && Rec.OwnerNPCId != OwnerNPCId) continue;
		Count += FMath::Max(1, Rec.MissingQty);
	}
	return Count;
}

void UCB_EGATownDirectorWorldSubsystem::NotifyVillagerPermanentlyDeceased(
	FName NPCId,
	AActor* KillerActor,
	const FVector& DeathLocation)
{
	if (!IsWorldAuthoritative() || NPCId.IsNone()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const bool bAlreadyRecorded = PermanentlyDeceasedNPCIds.Contains(NPCId);
	PermanentlyDeceasedNPCIds.Add(NPCId);

	// Cancel any queued/in-flight LLM inference turns for the deceased NPC immediately so zero slots are wasted on corpses.
	if (UEGA_InferencePoolSubsystem* PoolSub = UEGA_InferencePoolSubsystem::Get(World); IsValid(PoolSub))
	{
		PoolSub->CancelRequestsForNPC(NPCId);
	}

	ACB_EGATownNPCCharacter* VictimNPC = FindTownNPCById(NPCId);
	if (IsValid(VictimNPC))
	{
		if (UNI_InventoryBaseComponent* VictimInv = VictimNPC->GetNPCInventoryComponent(); IsValid(VictimInv))
		{
			VictimInv->SetShopInventoryEnabled(false);
			VictimInv->SetAllowExternalInteraction(true);
		}
	}

	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
	{
		ACB_EGAMicroTownSmartPropActor* Prop = *It;
		if (!IsValid(Prop) || Prop->OwnerShopNPCId != NPCId) continue;
		if (UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent())
		{
			Affordance->SetShopClosedAuthoritative(true);
		}
		Prop->RefreshInteractionPrompt();
	}

	UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
	if (IsValid(MemSub))
	{
		if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();

		const TArray<FEGA_CommitmentRow> OpenCommitments = MemSub->GetCommitmentsForPromisor(NPCId, true);
		for (FEGA_CommitmentRow Row : OpenCommitments)
		{
			Row.Status = EEGA_CommitmentStatus::Broken;
			Row.Notes = Row.Notes.IsEmpty()
				? TEXT("PromisorPermanentlyDeceased")
				: (Row.Notes + TEXT(" [PromisorPermanentlyDeceased]"));
			MemSub->UpsertCommitment(Row);
		}
		if (OpenCommitments.Num() > 0)
		{
			if (UCB_EGACommitmentMapSubsystem* MapSub = UCB_EGACommitmentMapSubsystem::Get(World))
			{
				MapSub->RefreshCommitmentMarkers();
			}
		}
	}

	int32 CurrentDay = 1;
	float CurrentHour = 8.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	FGameplayTag MurderLocationTag = EGA_Tags::Location_TownSquare;
	if (IsValid(VictimNPC) && IsValid(VictimNPC->GetAgentComponent()) && VictimNPC->GetAgentComponent()->CurrentLocationTag.IsValid())
	{
		MurderLocationTag = VictimNPC->GetAgentComponent()->CurrentLocationTag;
	}
	const FName KillerSubjectKey = ResolveActorSubjectKey(KillerActor);

	TArray<ACB_EGATownNPCCharacter*> FirstHandWitnesses;
	TSet<FName> FirstHandWitnessIds;

	if (!bAlreadyRecorded)
	{
		constexpr float CloseProximityWitnessRangeCm = 500.0f;
		constexpr float VisualWitnessRangeCm = 1600.0f;

		auto CanWitnessMurderAtLocation = [&](const ACB_EGATownNPCCharacter* Candidate) -> bool
		{
			if (!IsValid(Candidate) || Candidate == VictimNPC || Candidate == KillerActor) return false;
			if (Candidate->IsPermanentlyDeceased()) return false;
			const FName CandidateId = ResolveNPCIdForActor(Candidate);
			if (CandidateId == NPCId || PermanentlyDeceasedNPCIds.Contains(CandidateId)) return false;

			if (const UCB_EGACombatEscalationComponent* CombatComp = Candidate->GetCombatEscalationComponent())
			{
				if (CombatComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) return false;
			}
			if (const UEGA_AgentComponent* CandidateAgent = Candidate->GetAgentComponent())
			{
				if (CandidateAgent->GetReplicatedPosture() == EEGA_NPCPosture::Sleeping) return false;
			}

			const FVector CandidateLoc = Candidate->GetActorLocation();
			const float DistToDeath = FVector::Dist(CandidateLoc, DeathLocation);
			const float DistToKiller = IsValid(KillerActor)
				? FVector::Dist(CandidateLoc, KillerActor->GetActorLocation())
				: BIG_NUMBER;
			const float MinDist = FMath::Min(DistToDeath, DistToKiller);
			if (MinDist > VisualWitnessRangeCm) return false;
			if (MinDist <= CloseProximityWitnessRangeCm) return true;

			FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(EGA_MurderWitnessLOS), false);
			TraceParams.AddIgnoredActor(Candidate);
			if (IsValid(VictimNPC)) TraceParams.AddIgnoredActor(VictimNPC);
			if (IsValid(KillerActor)) TraceParams.AddIgnoredActor(KillerActor);

			const FVector EyeStart = CandidateLoc + FVector(0.0f, 0.0f, 145.0f);
			FHitResult Hit;
			if (DistToDeath <= VisualWitnessRangeCm)
			{
				const bool bBlocked = World->LineTraceSingleByChannel(
					Hit,
					EyeStart,
					DeathLocation + FVector(0.0f, 0.0f, 80.0f),
					ECC_Visibility,
					TraceParams);
				if (!bBlocked) return true;
			}
			if (IsValid(KillerActor) && DistToKiller <= VisualWitnessRangeCm)
			{
				const bool bBlocked = World->LineTraceSingleByChannel(
					Hit,
					EyeStart,
					KillerActor->GetActorLocation() + FVector(0.0f, 0.0f, 110.0f),
					ECC_Visibility,
					TraceParams);
				if (!bBlocked) return true;
			}
			return false;
		};

		TSet<ACB_EGATownNPCCharacter*> EvaluatedNPCs;
		auto EvaluateMurderWitness = [&](ACB_EGATownNPCCharacter* Candidate)
		{
			if (!IsValid(Candidate) || EvaluatedNPCs.Contains(Candidate)) return;
			EvaluatedNPCs.Add(Candidate);
			if (!CanWitnessMurderAtLocation(Candidate)) return;

			const FName WitnessId = ResolveNPCIdForActor(Candidate);
			FirstHandWitnesses.Add(Candidate);
			FirstHandWitnessIds.Add(WitnessId);

			if (UEGA_AgentComponent* WitnessAgent = Candidate->GetAgentComponent())
			{
				WitnessAgent->ActiveStateTags.AddTag(EGA_Tags::State_Bereaved);
				WitnessAgent->SyncAuthoritativeMotionStyle();
			}

			if (IsValid(MemSub))
			{
				FEGA_EpisodicMemorySlot MurderSlot;
				MurderSlot.NPCId = WitnessId;
				MurderSlot.EventId = FString::Printf(TEXT("Murder_D%d_%s"), CurrentDay, *NPCId.ToString());
				MurderSlot.SubjectKey = KillerSubjectKey;
				MurderSlot.SummaryText = !KillerSubjectKey.IsNone()
					? FString::Printf(TEXT("亲眼目击 %s 杀害了 %s。"), *KillerSubjectKey.ToString(), *NPCId.ToString())
					: FString::Printf(TEXT("亲眼目击 %s 在镇上遇害。"), *NPCId.ToString());
				MurderSlot.InitialImportance = 100.0f;
				MurderSlot.CurrentRetentionScore = 100.0f;
				MurderSlot.bPermanentLocked = true;
				MurderSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
				MurderSlot.SourceCredibilityWeight = 1.0f;
				MurderSlot.VerbTag = EGA_Tags::Verb_Murder;
				MurderSlot.LocationTag = MurderLocationTag;
				MurderSlot.CreatedDay = CurrentDay;
				MurderSlot.LastReinforcedDay = CurrentDay;
				MemSub->RecordEpisodicMemory(WitnessId, MurderSlot);
			}

			if (!KillerSubjectKey.IsNone() && KillerSubjectKey != WitnessId)
			{
				if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
					IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority())
				{
					FSGAS_SocialEdgeDelta MurderDelta;
					MurderDelta.AffinityDelta = -80.0f;
					MurderDelta.TrustDelta = -50.0f;
					MurderDelta.FearDelta = 45.0f;
					MurderDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Enemy.GetTag());
					MurderDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());
					SocialGraph->ModifyEdgeAuthoritative(WitnessId, KillerSubjectKey, MurderDelta, FName(TEXT("WitnessedMurder")));
				}
			}
		};

		for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
		{
			EvaluateMurderWitness(WeakNPC.Get());
		}
		for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
		{
			EvaluateMurderWitness(*It);
		}
	}

	// Only dispatch / notify Town Guard if Guard directly witnessed the murder OR a real eyewitness is present to report it!
	if (!FirstHandWitnesses.IsEmpty())
	{
		ACB_EGATownNPCCharacter* GuardNPC = FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		if (!IsValid(GuardNPC) || GuardNPC->IsPermanentlyDeceased() || GuardNPC == KillerActor)
		{
			GuardNPC = nullptr;
			for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && (*It)->bRoleIsTownGuard && !(*It)->IsPermanentlyDeceased() && *It != KillerActor)
				{
					GuardNPC = *It;
					break;
				}
			}
		}

		if (IsValid(GuardNPC))
		{
			const FName GuardId = ResolveNPCIdForActor(GuardNPC);
			const bool bGuardWitnessedFirstHand = FirstHandWitnessIds.Contains(GuardId);
			if (!bGuardWitnessedFirstHand)
			{
				const FName ReporterId = ResolveNPCIdForActor(FirstHandWitnesses[0]);
				if (UEGA_AgentComponent* GuardAgent = GuardNPC->GetAgentComponent())
				{
					GuardAgent->ActiveStateTags.AddTag(EGA_Tags::State_Bereaved);
					GuardAgent->SyncAuthoritativeMotionStyle();
				}
				if (IsValid(MemSub))
				{
					FEGA_EpisodicMemorySlot ReportSlot;
					ReportSlot.NPCId = GuardId;
					ReportSlot.EventId = FString::Printf(TEXT("MurderReport_D%d_%s"), CurrentDay, *NPCId.ToString());
					ReportSlot.SubjectKey = KillerSubjectKey;
					ReportSlot.SummaryText = FString::Printf(
						TEXT("目击者 %s 紧急报案：%s 在镇上杀害了 %s！"),
						*ReporterId.ToString(),
						!KillerSubjectKey.IsNone() ? *KillerSubjectKey.ToString() : TEXT("凶手"),
						*NPCId.ToString());
					ReportSlot.InitialImportance = 96.0f;
					ReportSlot.CurrentRetentionScore = 96.0f;
					ReportSlot.bPermanentLocked = true;
					ReportSlot.SourceType = EEGA_EpistemicSourceType::TrustedOfficialReport;
					ReportSlot.SourceCredibilityWeight = 0.75f;
					ReportSlot.VerbTag = EGA_Tags::Verb_Murder;
					ReportSlot.LocationTag = MurderLocationTag;
					ReportSlot.CreatedDay = CurrentDay;
					ReportSlot.LastReinforcedDay = CurrentDay;
					MemSub->RecordEpisodicMemory(GuardId, ReportSlot);
				}
				if (!KillerSubjectKey.IsNone() && KillerSubjectKey != GuardId)
				{
					if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
						IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority())
					{
						FSGAS_SocialEdgeDelta ReportDelta;
						ReportDelta.AffinityDelta = -65.0f;
						ReportDelta.TrustDelta = -45.0f;
						ReportDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Enemy.GetTag());
						ReportDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::WantedCriminal.GetTag());
						SocialGraph->ModifyEdgeAuthoritative(GuardId, KillerSubjectKey, ReportDelta, FName(TEXT("ReportedMurder")));
					}
				}
			}

			if (IsValid(KillerActor))
			{
				if (UCB_EGACombatEscalationComponent* GuardCombat = GuardNPC->GetCombatEscalationComponent())
				{
					GuardCombat->ReceiveGuardCrimeDispatch(VictimNPC, KillerActor, TEXT("Murder"), DeathLocation);
				}
			}
		}
	}

	UE_LOG(LogOakhavenTown, Warning,
		TEXT("[TownDirector] Villager '%s' permanently deceased at (%.0f,%.0f,%.0f); killer='%s', real eyewitnesses=%d, shop props closed, open commitments broken."),
		*NPCId.ToString(), DeathLocation.X, DeathLocation.Y, DeathLocation.Z,
		*KillerSubjectKey.ToString(), FirstHandWitnesses.Num());
}

void UCB_EGATownDirectorWorldSubsystem::EnsurePeerDialogueFollowUpBound()
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	if (!IsValid(Harness)) return;
	if (BoundHarnessForFollowUp.Get() == Harness && PeerDialogueFollowUpHandle.IsValid()) return;

	UnbindPeerDialogueFollowUp();
	BoundHarnessForFollowUp = Harness;
	PeerDialogueFollowUpHandle = Harness->OnPeerDialogueFollowUpAction.AddUObject(
		this,
		&UCB_EGATownDirectorWorldSubsystem::HandlePeerDialogueFollowUpAction);
}

void UCB_EGATownDirectorWorldSubsystem::UnbindPeerDialogueFollowUp()
{
	if (UEGA_HarnessWorldSubsystem* Harness = BoundHarnessForFollowUp.Get(); IsValid(Harness))
	{
		if (PeerDialogueFollowUpHandle.IsValid())
		{
			Harness->OnPeerDialogueFollowUpAction.Remove(PeerDialogueFollowUpHandle);
		}
	}
	PeerDialogueFollowUpHandle.Reset();
	BoundHarnessForFollowUp.Reset();
}

void UCB_EGATownDirectorWorldSubsystem::HandlePeerDialogueFollowUpAction(
	FName SpeakerNPCId,
	FName ListenerNPCId,
	const FString& FollowUpAction,
	const FString& TargetId,
	const FString& Topic)
{
	if (!IsWorldAuthoritative()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FString NormalizedAction = FollowUpAction.TrimStartAndEnd().ToLower();
	if (NormalizedAction.IsEmpty() || NormalizedAction == TEXT("none")) return;

	ACB_EGATownNPCCharacter* Speaker = FindTownNPCById(SpeakerNPCId);
	if (!IsValid(Speaker) || Speaker->IsPermanentlyDeceased()) return;
	ACB_EGATownNPCCharacter* Listener = FindTownNPCById(ListenerNPCId);
	ACB_EGATownNPCCharacter* TargetNPC = !TargetId.IsEmpty() ? FindTownNPCById(FName(*TargetId)) : Listener;
	if (!IsValid(TargetNPC)) TargetNPC = Listener;

	int32 CurrentDay = 1;
	float CurrentHour = 10.0f;
	ResolveCurrentDayAndHour(CurrentDay, CurrentHour);

	UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(World);
	TMap<FString, FString> Extra;
	Extra.Add(TEXT("listener"), ListenerNPCId.ToString());
	Extra.Add(TEXT("topic"), Topic.Left(80));
	if (!TargetId.IsEmpty()) Extra.Add(TEXT("target_id"), TargetId);

	bool bExecuted = false;
	FName ReportedTargetId = IsValid(TargetNPC) ? ResolveNPCIdForActor(TargetNPC) : ListenerNPCId;
	FString ActionDetail;

	if (NormalizedAction == TEXT("start_brawl") || NormalizedAction == TEXT("brawl") || NormalizedAction == TEXT("fight"))
	{
		if (IsValid(TargetNPC) && TargetNPC != Speaker && !TargetNPC->IsPermanentlyDeceased())
		{
			if (UCB_EGACombatEscalationComponent* SpeakerCombat = Speaker->GetCombatEscalationComponent())
			{
				bExecuted = SpeakerCombat->RequestEscalateConflict(
					Speaker,
					TargetNPC,
					EEGA_CombatEscalationLevel::L2_UnarmedBrawl,
					TEXT("EmergentPeerDispute"),
					0);
				Speaker->TriggerAmbientBark(TEXT("废话少说，有本事过两招！"), EEGA_FaceEmotion::Anger, EEGA_GestureIntent::PointFinger);
				ActionDetail = FString::Printf(TEXT("%s escalated dispute into L2 brawl with %s"), *SpeakerNPCId.ToString(), *ReportedTargetId.ToString());
				if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
					IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority())
				{
					FSGAS_SocialEdgeDelta BrawlDelta;
					BrawlDelta.AffinityDelta = -30.0f;
					BrawlDelta.TrustDelta = -20.0f;
					BrawlDelta.TagsToAdd.AddTag(CGAS_Tags::Sim::Relation::Rival.GetTag());
					SocialGraph->ModifyEdgeAuthoritative(SpeakerNPCId, ReportedTargetId, BrawlDelta, FName(TEXT("PeerBrawl")));
					SocialGraph->ModifyEdgeAuthoritative(ReportedTargetId, SpeakerNPCId, BrawlDelta, FName(TEXT("PeerBrawl")));
				}
			}
		}
	}
	else if (NormalizedAction == TEXT("call_guard") || NormalizedAction == TEXT("report_guard") || NormalizedAction == TEXT("alert_guard"))
	{
		ACB_EGATownNPCCharacter* GuardNPC = FindTownNPCById(TEXT("NPC_MT_GuardRoderick"));
		if (!IsValid(GuardNPC) || GuardNPC->IsPermanentlyDeceased())
		{
			GuardNPC = nullptr;
			for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
			{
				if (ACB_EGATownNPCCharacter* Candidate = WeakNPC.Get();
					IsValid(Candidate) && Candidate->bRoleIsTownGuard && !Candidate->IsPermanentlyDeceased())
				{
					GuardNPC = Candidate;
					break;
				}
			}
		}
		if (IsValid(GuardNPC))
		{
			ReportedTargetId = ResolveNPCIdForActor(GuardNPC);
			Speaker->TriggerAmbientBark(TEXT("警卫！罗德里克，快过来管管这边的纠纷！"), EEGA_FaceEmotion::Fear, EEGA_GestureIntent::WaveHand);
			if (IsValid(TargetNPC) && TargetNPC != GuardNPC && !TargetNPC->IsPermanentlyDeceased())
			{
				if (UCB_EGACombatEscalationComponent* GuardCombat = GuardNPC->GetCombatEscalationComponent())
				{
					GuardCombat->ReceiveGuardCrimeDispatch(Speaker, TargetNPC, TEXT("EmergentDisputeReport"), Speaker->GetActorLocation());
				}
				const FName SuspectId = ResolveNPCIdForActor(TargetNPC);
				if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
					IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority() && !SuspectId.IsNone() && SuspectId != SpeakerNPCId)
				{
					FSGAS_SocialEdgeDelta ReportDelta;
					ReportDelta.AffinityDelta = -15.0f;
					ReportDelta.TrustDelta = -15.0f;
					SocialGraph->ModifyEdgeAuthoritative(SpeakerNPCId, SuspectId, ReportDelta, FName(TEXT("PeerReportedToGuard")));
				}
			}
			bExecuted = true;
			ActionDetail = FString::Printf(TEXT("%s summoned guard %s over topic '%s'"), *SpeakerNPCId.ToString(), *ReportedTargetId.ToString(), *Topic.Left(48));
		}
	}
	else if (NormalizedAction == TEXT("trade_exchange") || NormalizedAction == TEXT("trade") || NormalizedAction == TEXT("barter"))
	{
		if (IsValid(Listener) && !Listener->IsPermanentlyDeceased())
		{
			UNI_InventoryBaseComponent* BuyerInv = Speaker->GetNPCInventoryComponent();
			UNI_InventoryBaseComponent* SellerInv = Listener->GetNPCInventoryComponent();
			constexpr int32 TradePriceCoins = 8;
			if (IsValid(BuyerInv) && IsValid(SellerInv))
			{
				if (BuyerInv->GetMoney() < TradePriceCoins && SellerInv->GetMoney() >= TradePriceCoins)
				{
					Swap(BuyerInv, SellerInv);
				}
				if (BuyerInv->GetMoney() >= TradePriceCoins)
				{
					const FGameplayTag CandidateTags[] = {
						OakhavenTags::Item_Food_Apple.GetTag(),
						OakhavenTags::Item_Food_Bread.GetTag(),
						OakhavenTags::Item_Flour.GetTag(),
						OakhavenTags::Item_IronIngot.GetTag()
					};
					FGameplayTag TradedTag;
					for (const FGameplayTag& Tag : CandidateTags)
					{
						if (SellerInv->GetItemCountByTag(Tag, ENI_InventoryTagMatch::Exact) > 0)
						{
							TradedTag = Tag;
							break;
						}
					}
					if (!TradedTag.IsValid()) TradedTag = OakhavenTags::Item_Food_Apple.GetTag();

					if (BuyerInv->ConsumeMoney(TradePriceCoins))
					{
						SellerInv->AddMoney(TradePriceCoins);
						if (SellerInv->GetItemCountByTag(TradedTag, ENI_InventoryTagMatch::Exact) > 0)
						{
							SellerInv->TryRemoveItemByTag(TradedTag, 1);
						}
						BuyerInv->TryAddItemByTag(TradedTag, 1);
						SyncNPCWalletToAgentVitalNeeds(Speaker);
						SyncNPCWalletToAgentVitalNeeds(Listener);
						Speaker->TriggerAmbientBark(TEXT("成交！这笔买卖划算。"), EEGA_FaceEmotion::Joy, EEGA_GestureIntent::WaveHand);
						if (USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
							IsValid(SocialGraph) && SocialGraph->HasSocialGraphAuthority())
						{
							FSGAS_SocialEdgeDelta TradeDelta;
							TradeDelta.AffinityDelta = 8.0f;
							TradeDelta.TrustDelta = 6.0f;
							SocialGraph->ModifyEdgeAuthoritative(SpeakerNPCId, ListenerNPCId, TradeDelta, FName(TEXT("PeerTrade")));
							SocialGraph->ModifyEdgeAuthoritative(ListenerNPCId, SpeakerNPCId, TradeDelta, FName(TEXT("PeerTrade")));
						}
						bExecuted = true;
						ActionDetail = FString::Printf(TEXT("Exchanged 1x %s for %dg between %s and %s"), *TradedTag.ToString(), TradePriceCoins, *SpeakerNPCId.ToString(), *ListenerNPCId.ToString());
					}
				}
			}
		}
	}
	else if (NormalizedAction == TEXT("attempt_petty_theft") || NormalizedAction == TEXT("steal") || NormalizedAction == TEXT("petty_theft"))
	{
		static const FName TheftProps[] = { TEXT("Apple_Basket"), TEXT("Bread_Loaf"), TEXT("MarketStall_01") };
		ACB_EGAMicroTownSmartPropActor* TargetProp = !TargetId.IsEmpty() ? FindSmartPropByObjectId(FName(*TargetId)) : nullptr;
		if (!IsValid(TargetProp) || TargetProp->GetVisualStockCount() <= 0 || TargetProp->OwnerShopNPCId == SpeakerNPCId)
		{
			TargetProp = nullptr;
			for (const FName& PropId : TheftProps)
			{
				ACB_EGAMicroTownSmartPropActor* Candidate = FindSmartPropByObjectId(PropId);
				if (IsValid(Candidate) && Candidate->GetVisualStockCount() > 0 && Candidate->OwnerShopNPCId != SpeakerNPCId)
				{
					TargetProp = Candidate;
					break;
				}
			}
		}
		if (IsValid(TargetProp))
		{
			ReportedTargetId = (TargetProp->GetAffordanceComponent() && !TargetProp->GetAffordanceComponent()->ObjectId.IsNone())
				? TargetProp->GetAffordanceComponent()->ObjectId
				: TargetProp->GetFName();
			bool bExecutedImmediately = false;
			bExecuted = ExecuteEmbodiedTakeOwnedItem(SpeakerNPCId, ReportedTargetId, bExecutedImmediately);
			ActionDetail = FString::Printf(
				TEXT("%s embodied petty theft toward %s (ok=%d immediate=%d)"),
				*SpeakerNPCId.ToString(),
				*ReportedTargetId.ToString(),
				bExecuted ? 1 : 0,
				bExecutedImmediately ? 1 : 0);
		}
	}
	else if (NormalizedAction == TEXT("spread_rumor") || NormalizedAction == TEXT("gossip") || NormalizedAction == TEXT("rumor"))
	{
		UEGA_MemorySubsystem* MemSub = UEGA_MemorySubsystem::Get(World);
		int32 RumorRecipients = 0;
		const FString RumorText = Topic.IsEmpty()
			? FString::Printf(TEXT("听 %s 说镇上最近有些风声值得留心。"), *SpeakerNPCId.ToString())
			: FString::Printf(TEXT("听 %s 传言：%s"), *SpeakerNPCId.ToString(), *Topic.Left(96));

		for (const TWeakObjectPtr<ACB_EGATownNPCCharacter>& WeakNPC : RegisteredNPCs)
		{
			ACB_EGATownNPCCharacter* Candidate = WeakNPC.Get();
			if (!IsValid(Candidate) || Candidate == Speaker || Candidate->IsPermanentlyDeceased()) continue;
			const FName CandidateId = ResolveNPCIdForActor(Candidate);
			const bool bIsListener = (Candidate == Listener);
			if (!bIsListener && FVector::Dist(Candidate->GetActorLocation(), Speaker->GetActorLocation()) > 1000.0f) continue;

			if (IsValid(MemSub))
			{
				if (!MemSub->IsSessionOpen()) MemSub->StartIsolatedSession();
				FEGA_EpisodicMemorySlot RumorSlot;
				RumorSlot.NPCId = CandidateId;
				RumorSlot.EventId = FString::Printf(TEXT("EmergentRumor_D%d_%d_%s"), CurrentDay, TotalPeerFollowUpActionsExecuted + 1, *SpeakerNPCId.ToString());
				RumorSlot.SubjectKey = SpeakerNPCId;
				RumorSlot.SummaryText = RumorText;
				RumorSlot.InitialImportance = 52.0f;
				RumorSlot.CurrentRetentionScore = 52.0f;
				RumorSlot.bPermanentLocked = false;
				RumorSlot.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
				RumorSlot.SourceCredibilityWeight = 0.50f;
				RumorSlot.VerbTag = FGameplayTag();
				RumorSlot.LocationTag = EGA_Tags::Location_Tavern;
				RumorSlot.CreatedDay = CurrentDay;
				RumorSlot.LastReinforcedDay = CurrentDay;
				MemSub->RecordEpisodicMemory(CandidateId, RumorSlot);
				++RumorRecipients;
			}
		}
		Speaker->TriggerAmbientBark(TEXT("嘘，听说镇上刚出了件新鲜事……"), EEGA_FaceEmotion::Surprise, EEGA_GestureIntent::WaveHand);
		bExecuted = (RumorRecipients > 0);
		ActionDetail = FString::Printf(TEXT("%s spread rumor to %d villagers"), *SpeakerNPCId.ToString(), RumorRecipients);
	}
	else if (NormalizedAction == TEXT("announce_promo") || NormalizedAction == TEXT("promo") || NormalizedAction == TEXT("flash_sale"))
	{
		ACB_EGATownNPCCharacter* Merchant = Speaker;
		if (!IsValid(Merchant->GetNPCInventoryComponent()) || !Merchant->GetNPCInventoryComponent()->IsShopInventory())
		{
			Merchant = FindTownNPCById(TEXT("NPC_MT_MerchantGarrick"));
		}
		if (IsValid(Merchant) && !Merchant->IsPermanentlyDeceased())
		{
			if (UNI_InventoryBaseComponent* ShopInv = Merchant->GetNPCInventoryComponent(); IsValid(ShopInv) && ShopInv->IsShopInventory())
			{
				ShopInv->SetDynamicShopItemPrice(OakhavenTags::Item_Food_Apple.GetTag(), 7);
				ShopInv->SetDynamicShopItemPrice(OakhavenTags::Item_Flour.GetTag(), 10);
				ShopInv->SetDynamicShopItemPrice(OakhavenTags::Item_IronIngot.GetTag(), 15);
				CurrentMarketPriceMultiplier = 0.85f;
				ReportedTargetId = ResolveNPCIdForActor(Merchant);
				Merchant->TriggerAmbientBark(TEXT("限时特惠！今天市集全场八五折，快来瞧瞧！"), EEGA_FaceEmotion::Joy, EEGA_GestureIntent::WaveHand);
				bExecuted = true;
				ActionDetail = FString::Printf(TEXT("%s activated -15%% flash promo (price_mult=0.85)"), *ReportedTargetId.ToString());
			}
		}
	}
	else if (NormalizedAction == TEXT("storm_off") || NormalizedAction == TEXT("retreat") || NormalizedAction == TEXT("walk_away"))
	{
		if (UEGA_AgentComponent* SpeakerAgent = Speaker->GetAgentComponent(); IsValid(SpeakerAgent))
		{
			const FGameplayTag DestTag = Speaker->ShelterOrHomeLocationTag.IsValid()
				? Speaker->ShelterOrHomeLocationTag
				: EGA_Tags::Location_TownSquare;
			FEGA_QueuedActionPlan Plan;
			Plan.PlanId = FGuid::NewGuid();
			Plan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
			Plan.ActionName = TEXT("EmergentStormOff");

			FEGA_ActionStep ResolveStep;
			ResolveStep.StepType = EEGA_ActionStepType::ResolveTarget;
			ResolveStep.TargetSelector = EEGA_ActionTargetSelector::LocationAnchorTag;
			ResolveStep.TargetLocationTag = DestTag;
			ResolveStep.SearchRadiusCm = 25000.0f;
			Plan.Steps.Add(ResolveStep);

			FEGA_ActionStep MoveStep;
			MoveStep.StepType = EEGA_ActionStepType::MoveTo;
			MoveStep.AcceptableRadiusCm = 180.0f;
			MoveStep.bAllowPartialPath = true;
			Plan.Steps.Add(MoveStep);

			SpeakerAgent->EnqueueActionPlan(Plan, true);
			Speaker->TriggerAmbientBark(TEXT("哼，道不同不相为谋，我走！"), EEGA_FaceEmotion::Anger, EEGA_GestureIntent::Shrug);
			bExecuted = true;
			ActionDetail = FString::Printf(TEXT("%s stormed off toward %s"), *SpeakerNPCId.ToString(), *DestTag.GetTagName().ToString());
		}
	}
	else if (NormalizedAction == TEXT("go_tavern") || NormalizedAction == TEXT("invite_follow"))
	{
		bExecuted = true;
		ActionDetail = FString::Printf(TEXT("%s followed up social invite '%s' with %s"), *SpeakerNPCId.ToString(), *NormalizedAction, *ListenerNPCId.ToString());
	}

	if (bExecuted)
	{
		++TotalPeerFollowUpActionsExecuted;
		if (IsValid(Telemetry))
		{
			Telemetry->EmitGameplayEmergentEvent(
				SpeakerNPCId,
				TEXT("peer_follow_up"),
				NormalizedAction,
				ReportedTargetId,
				ActionDetail,
				Extra);
		}
		UE_LOG(LogOakhavenTown, Display, TEXT("[TownDirector][EmergentFollowUp] %s"), *ActionDetail);
	}
}

int32 UCB_EGATownDirectorWorldSubsystem::SeedCharacterCardInitialSocialEdges(ACB_EGATownNPCCharacter* TownNPC)
{
	if (!IsWorldAuthoritative() || !IsValid(TownNPC)) return 0;
	UWorld* World = GetWorld();
	if (!World) return 0;

	USGAS_SocialGraphSubsystem* SocialGraph = USGAS_SocialGraphSubsystem::Get(World);
	if (!IsValid(SocialGraph) || !SocialGraph->HasSocialGraphAuthority()) return 0;

	const UEGA_CharacterCardDataAsset* Card = TownNPC->GetEffectiveCharacterCard();
	if (!IsValid(Card) || Card->InitialSocialEdges.IsEmpty()) return 0;

	const FName SourceId = ResolveNPCIdForActor(TownNPC);
	if (SourceId.IsNone()) return 0;

	int32 SeededCount = 0;
	for (const FEGA_InitialSocialEdgeSpec& Spec : Card->InitialSocialEdges)
	{
		if (Spec.TargetEntityId.IsNone() || Spec.TargetEntityId == SourceId) continue;
		// Idempotent: never overwrite saved or live-mutated relationship edges!
		if (SocialGraph->HasEdge(SourceId, Spec.TargetEntityId)) continue;

		FSGAS_SocialEdge Edge;
		Edge.SourceEntityId = SourceId;
		Edge.TargetEntityId = Spec.TargetEntityId;
		Edge.Affinity = Spec.InitialAffinity;
		Edge.Trust = Spec.InitialTrust;
		Edge.Fear = Spec.InitialFear;
		Edge.DebtCoins = Spec.InitialDebtCoins;
		Edge.RelationTags = Spec.InitialRelationTags;
		if (SocialGraph->SetEdgeAuthoritative(Edge, FName(TEXT("CharacterCardInitialSeed"))))
		{
			++SeededCount;
		}
	}
	return SeededCount;
}

bool UCB_EGATownDirectorWorldSubsystem::ExecuteEmbodiedWalkAndTalkToEntity(
	FName SpeakerNPCId,
	FName TargetNPCId,
	const FString& Topic,
	FName TalkMode,
	int32 RequestedMaxTurns)
{
	if (!IsWorldAuthoritative() || SpeakerNPCId.IsNone() || TargetNPCId.IsNone() || SpeakerNPCId == TargetNPCId) return false;
	UWorld* World = GetWorld();
	if (!World) return false;

	ACB_EGATownNPCCharacter* Speaker = FindTownNPCById(SpeakerNPCId);
	ACB_EGATownNPCCharacter* Target = FindTownNPCById(TargetNPCId);
	if (!IsValid(Speaker) || !IsValid(Target)) return false;
	if (Speaker->IsPermanentlyDeceased() || Target->IsPermanentlyDeceased()) return false;

	const float DistCm = FVector::Dist(Speaker->GetActorLocation(), Target->GetActorLocation());
	if (DistCm <= EmbodiedInteractionProximityCm)
	{
		UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
		if (!IsValid(Harness)) return false;
		const FGuid SessionId = Harness->StartMultiTurnNPCDialogue(
			Speaker,
			Target,
			Topic,
			TalkMode.IsNone() ? FName(TEXT("chat")) : TalkMode,
			FMath::Clamp(RequestedMaxTurns, 2, 6));
		return SessionId.IsValid();
	}

	// Farther than physical conversational distance -> enqueue real MoveTo first, never telepathic chat!
	UEGA_AgentComponent* SpeakerAgent = Speaker->GetAgentComponent();
	if (!IsValid(SpeakerAgent)) return false;

	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
	Plan.ActionName = FString::Printf(TEXT("EmbodiedWalkAndTalk_%s"), *TargetNPCId.ToString());
	Plan.Steps = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(TargetNPCId, FGameplayTag(), EEGA_MovementGait::Walk);
	for (FEGA_ActionStep& Step : Plan.Steps)
	{
		if (Step.StepType == EEGA_ActionStepType::MoveTo)
		{
			Step.AcceptableRadiusCm = 200.0f;
			Step.bTrackMovingGoal = true;
		}
	}
	SpeakerAgent->EnqueueActionPlan(Plan, true);

	PendingEmbodiedArrivalTasks.RemoveAll([SpeakerNPCId](const FPendingEmbodiedArrivalTask& Existing)
	{
		return Existing.ActorNPCId == SpeakerNPCId;
	});

	FPendingEmbodiedArrivalTask Task;
	Task.Kind = EPendingEmbodiedTaskKind::WalkAndTalkToEntity;
	Task.ActorNPCId = SpeakerNPCId;
	Task.TargetId = TargetNPCId;
	Task.Topic = Topic;
	Task.TalkMode = TalkMode.IsNone() ? FName(TEXT("chat")) : TalkMode;
	Task.RequestedMaxTurns = FMath::Clamp(RequestedMaxTurns, 2, 6);
	Task.CreatedWorldSeconds = World->GetTimeSeconds();
	Task.TimeoutSeconds = 30.0;
	PendingEmbodiedArrivalTasks.Add(MoveTemp(Task));
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::ExecuteEmbodiedTakeOwnedItem(
	FName ThiefNPCId,
	FName TargetPropId,
	bool& bOutExecutedImmediately)
{
	bOutExecutedImmediately = false;
	if (!IsWorldAuthoritative() || ThiefNPCId.IsNone() || TargetPropId.IsNone()) return false;
	UWorld* World = GetWorld();
	if (!World) return false;

	ACB_EGATownNPCCharacter* Thief = FindTownNPCById(ThiefNPCId);
	ACB_EGAMicroTownSmartPropActor* TargetProp = FindSmartPropByObjectId(TargetPropId);
	if (!IsValid(Thief) || !IsValid(TargetProp) || Thief->IsPermanentlyDeceased()) return false;
	if (TargetProp->GetVisualStockCount() <= 0 || TargetProp->OwnerShopNPCId == ThiefNPCId) return false;

	const float DistCm = FVector::Dist(Thief->GetActorLocation(), TargetProp->GetActorLocation());
	if (DistCm <= EmbodiedInteractionProximityCm)
	{
		bOutExecutedImmediately = TargetProp->TryConsumeStockAuthoritative(1, Thief, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/true);
		return bOutExecutedImmediately;
	}

	// Strictly refuse remote teleport stealing -> physically sneak to target prop first!
	UEGA_AgentComponent* ThiefAgent = Thief->GetAgentComponent();
	if (!IsValid(ThiefAgent)) return false;

	FEGA_QueuedActionPlan Plan;
	Plan.PlanId = FGuid::NewGuid();
	Plan.Priority = EEGA_ActionPlanPriority::High_MCP_Command;
	Plan.ActionName = FString::Printf(TEXT("EmbodiedApproachOwnedItem_%s"), *TargetPropId.ToString());
	Plan.Steps = FEGA_ActionPlanBuilder::BuildUniversalMoveToSteps(TargetPropId, FGameplayTag(), EEGA_MovementGait::Sneak);
	for (FEGA_ActionStep& Step : Plan.Steps)
	{
		if (Step.StepType == EEGA_ActionStepType::MoveTo)
		{
			Step.AcceptableRadiusCm = 180.0f;
		}
	}
	ThiefAgent->EnqueueActionPlan(Plan, true);

	PendingEmbodiedArrivalTasks.RemoveAll([ThiefNPCId](const FPendingEmbodiedArrivalTask& Existing)
	{
		return Existing.ActorNPCId == ThiefNPCId;
	});

	FPendingEmbodiedArrivalTask Task;
	Task.Kind = EPendingEmbodiedTaskKind::TakeOwnedItem;
	Task.ActorNPCId = ThiefNPCId;
	Task.TargetId = TargetPropId;
	Task.CreatedWorldSeconds = World->GetTimeSeconds();
	Task.TimeoutSeconds = 30.0;
	PendingEmbodiedArrivalTasks.Add(MoveTemp(Task));
	return true;
}

bool UCB_EGATownDirectorWorldSubsystem::ExecuteEmbodiedAdjustShopPrice(
	FName MerchantNPCId,
	const FGameplayTag& ItemTag,
	int32 NewPriceCoins,
	const FString& Reason)
{
	if (!IsWorldAuthoritative() || MerchantNPCId.IsNone() || NewPriceCoins < 1) return false;
	UWorld* World = GetWorld();
	if (!World) return false;

	ACB_EGATownNPCCharacter* Merchant = FindTownNPCById(MerchantNPCId);
	if (!IsValid(Merchant) || Merchant->IsPermanentlyDeceased()) return false;

	UNI_InventoryBaseComponent* ShopInv = Merchant->GetNPCInventoryComponent();
	if (!IsValid(ShopInv) || !ShopInv->IsShopInventory()) return false;

	if (ItemTag.IsValid())
	{
		ShopInv->SetDynamicShopItemPrice(ItemTag, NewPriceCoins);
	}
	else
	{
		ShopInv->SetDynamicShopItemPrice(OakhavenTags::Item_Food_Apple.GetTag(), NewPriceCoins);
	}

	const FString BarkText = Reason.IsEmpty()
		? FString::Printf(TEXT("货价刚调整为 %d 金币，童叟无欺！"), NewPriceCoins)
		: FString::Printf(TEXT("因%s，现价调整为 %d 金币！"), *Reason.Left(24), NewPriceCoins);
	Merchant->TriggerAmbientBark(BarkText, EEGA_FaceEmotion::Neutral, EEGA_GestureIntent::WaveHand);

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(World))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("item_tag"), ItemTag.IsValid() ? ItemTag.ToString() : TEXT("default"));
		Extra.Add(TEXT("new_price_coins"), FString::FromInt(NewPriceCoins));
		Telemetry->EmitGameplayDecisionEvent(
			MerchantNPCId,
			TEXT("adjust_shop_price"),
			TEXT("embodied_price_change"),
			ItemTag.IsValid() ? ItemTag.ToString() : MerchantNPCId.ToString(),
			Reason.Left(64),
			Extra);
	}
	return true;
}

void UCB_EGATownDirectorWorldSubsystem::TickPendingEmbodiedArrivalTasks()
{
	if (PendingEmbodiedArrivalTasks.IsEmpty()) return;
	UWorld* World = GetWorld();
	if (!World || !IsWorldAuthoritative()) return;

	const double NowSec = World->GetTimeSeconds();
	for (int32 Index = PendingEmbodiedArrivalTasks.Num() - 1; Index >= 0; --Index)
	{
		const FPendingEmbodiedArrivalTask Task = PendingEmbodiedArrivalTasks[Index];
		if ((NowSec - Task.CreatedWorldSeconds) > Task.TimeoutSeconds)
		{
			PendingEmbodiedArrivalTasks.RemoveAt(Index);
			continue;
		}

		ACB_EGATownNPCCharacter* ActorNPC = FindTownNPCById(Task.ActorNPCId);
		if (!IsValid(ActorNPC) || ActorNPC->IsPermanentlyDeceased())
		{
			PendingEmbodiedArrivalTasks.RemoveAt(Index);
			continue;
		}

		if (Task.Kind == EPendingEmbodiedTaskKind::WalkAndTalkToEntity)
		{
			ACB_EGATownNPCCharacter* TargetNPC = FindTownNPCById(Task.TargetId);
			if (!IsValid(TargetNPC) || TargetNPC->IsPermanentlyDeceased())
			{
				PendingEmbodiedArrivalTasks.RemoveAt(Index);
				continue;
			}
			if (FVector::Dist(ActorNPC->GetActorLocation(), TargetNPC->GetActorLocation()) <= EmbodiedInteractionProximityCm)
			{
				PendingEmbodiedArrivalTasks.RemoveAt(Index);
				if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
				{
					Harness->StartMultiTurnNPCDialogue(
						ActorNPC,
						TargetNPC,
						Task.Topic,
						Task.TalkMode,
						Task.RequestedMaxTurns);
				}
			}
		}
		else if (Task.Kind == EPendingEmbodiedTaskKind::TakeOwnedItem)
		{
			ACB_EGAMicroTownSmartPropActor* TargetProp = FindSmartPropByObjectId(Task.TargetId);
			if (!IsValid(TargetProp) || TargetProp->GetVisualStockCount() <= 0 || TargetProp->OwnerShopNPCId == Task.ActorNPCId)
			{
				PendingEmbodiedArrivalTasks.RemoveAt(Index);
				continue;
			}
			if (FVector::Dist(ActorNPC->GetActorLocation(), TargetProp->GetActorLocation()) <= EmbodiedInteractionProximityCm)
			{
				PendingEmbodiedArrivalTasks.RemoveAt(Index);
				TargetProp->TryConsumeStockAuthoritative(1, ActorNPC, /*bGrantToConsumerInventory=*/true, /*bIsTheft=*/true);
			}
		}
	}
}

void UCB_EGATownDirectorWorldSubsystem::BindV4HostParityDelegates()
{
	if (!IsWorldAuthoritative()) return;

	if (!PlayerKnockedOutGlobalHandle.IsValid())
	{
		PlayerKnockedOutGlobalHandle = UCB_EGACombatEscalationComponent::OnPlayerKnockedOutGlobal.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandlePlayerKnockedOutGlobal);
	}
	if (!PublicShopCatalogQueryHandle.IsValid())
	{
		PublicShopCatalogQueryHandle = UCB_EGADomainToolsets::OnPublicShopCatalogQueryNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandlePublicShopCatalogQuery);
	}
	if (!DomainBodyLootedHandle.IsValid())
	{
		DomainBodyLootedHandle = UCB_EGADomainToolsets::OnBodyLootedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleDomainBodyLooted);
	}
	if (!DomainLawConfiscateHandle.IsValid())
	{
		DomainLawConfiscateHandle = UCB_EGADomainToolsets::OnLawConfiscateOrFineNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleDomainLawConfiscateOrFine);
	}
	if (!ResolveNoticeBoardActorHandle.IsValid())
	{
		ResolveNoticeBoardActorHandle = UCB_EGADomainToolsets::OnResolveNoticeBoardActorNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleResolveNoticeBoardActor);
	}
	if (!NoticeBoardQuestPublishedHandle.IsValid())
	{
		NoticeBoardQuestPublishedHandle = UCB_EGADomainToolsets::OnNoticeBoardDynamicQuestPublishedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleNoticeBoardDynamicQuestPublished);
	}
	if (!GuardInterrogationStartedHandle.IsValid())
	{
		GuardInterrogationStartedHandle = UCB_EGADomainToolsets::OnGuardInterrogationStartedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleGuardInterrogationStarted);
	}
	if (!DoorOrContainerOperateHandle.IsValid())
	{
		DoorOrContainerOperateHandle = UCB_EGADomainToolsets::OnDoorOrContainerOperateNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleDoorOrContainerOperate);
	}
	if (!MerchantStockChangedHandle.IsValid())
	{
		MerchantStockChangedHandle = UCB_EGADomainToolsets::OnMerchantStockChangedNative.AddUObject(
			this, &UCB_EGATownDirectorWorldSubsystem::HandleMerchantStockChanged);
	}
}

void UCB_EGATownDirectorWorldSubsystem::UnbindV4HostParityDelegates()
{
	if (PlayerKnockedOutGlobalHandle.IsValid())
	{
		UCB_EGACombatEscalationComponent::OnPlayerKnockedOutGlobal.Remove(PlayerKnockedOutGlobalHandle);
		PlayerKnockedOutGlobalHandle.Reset();
	}
	if (PublicShopCatalogQueryHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnPublicShopCatalogQueryNative.Remove(PublicShopCatalogQueryHandle);
		PublicShopCatalogQueryHandle.Reset();
	}
	if (DomainBodyLootedHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnBodyLootedNative.Remove(DomainBodyLootedHandle);
		DomainBodyLootedHandle.Reset();
	}
	if (DomainLawConfiscateHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnLawConfiscateOrFineNative.Remove(DomainLawConfiscateHandle);
		DomainLawConfiscateHandle.Reset();
	}
	if (ResolveNoticeBoardActorHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnResolveNoticeBoardActorNative.Remove(ResolveNoticeBoardActorHandle);
		ResolveNoticeBoardActorHandle.Reset();
	}
	if (NoticeBoardQuestPublishedHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnNoticeBoardDynamicQuestPublishedNative.Remove(NoticeBoardQuestPublishedHandle);
		NoticeBoardQuestPublishedHandle.Reset();
	}
	if (GuardInterrogationStartedHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnGuardInterrogationStartedNative.Remove(GuardInterrogationStartedHandle);
		GuardInterrogationStartedHandle.Reset();
	}
	if (DoorOrContainerOperateHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnDoorOrContainerOperateNative.Remove(DoorOrContainerOperateHandle);
		DoorOrContainerOperateHandle.Reset();
	}
	if (MerchantStockChangedHandle.IsValid())
	{
		UCB_EGADomainToolsets::OnMerchantStockChangedNative.Remove(MerchantStockChangedHandle);
		MerchantStockChangedHandle.Reset();
	}
}

void UCB_EGATownDirectorWorldSubsystem::NotifyPlayerKnockedOutInTown(AActor* KnockedOutPlayer, AActor* InstigatorActor)
{
	if (!IsWorldAuthoritative() || !IsValid(KnockedOutPlayer)) return;
	UWorld* World = GetWorld();
	if (!IsValid(World)) return;

	UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World);
	const FVector PlayerLoc = KnockedOutPlayer->GetActorLocation();
	const FName PlayerKey = ResolveActorSubjectKey(KnockedOutPlayer);
	constexpr float NearbyKOAwarenessCm = 1400.0f;

	int32 AlertedCount = 0;
	for (TActorIterator<ACB_EGATownNPCCharacter> It(World); It; ++It)
	{
		ACB_EGATownNPCCharacter* NPC = *It;
		if (!IsValid(NPC) || NPC->IsPermanentlyDeceased()) continue;
		if (const UCB_EGACombatEscalationComponent* EscComp = NPC->GetCombatEscalationComponent())
		{
			if (EscComp->IncapacitationState != EEGA_CombatIncapacitationState::Active) continue;
		}
		if (const UEGA_AgentComponent* AgentComp = NPC->GetAgentComponent())
		{
			if (AgentComp->ReplicatedPosture == EEGA_NPCPosture::Sleeping) continue;
		}

		const float DistCm = FVector::Dist(NPC->GetActorLocation(), PlayerLoc);
		if (DistCm > NearbyKOAwarenessCm) continue;

		const FName NPCId = ResolveNPCIdForActor(NPC);
		if (IsValid(Harness))
		{
			Harness->NotifyMotivationIgnition(
				NPCId,
				FName(TEXT("NearbyPlayerKnockedOut")),
				FString::Printf(TEXT("Player '%s' is KnockedOut in-place %.0fcm away (instigator=%s)."),
					*PlayerKey.ToString(),
					DistCm,
					IsValid(InstigatorActor) ? *InstigatorActor->GetName() : TEXT("None")),
				0.90f);
		}
		++AlertedCount;
	}

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(World))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("player_key"), PlayerKey.ToString());
		Extra.Add(TEXT("alerted_nearby_npcs"), FString::FromInt(AlertedCount));
		Telemetry->EmitGameplayDecisionEvent(
			FName(TEXT("TownDirector")),
			TEXT("player_knocked_out"),
			TEXT("in_place_ko_ignition"),
			PlayerKey.ToString(),
			FString::Printf(TEXT("alerted=%d"), AlertedCount),
			Extra);
	}
}

bool UCB_EGATownDirectorWorldSubsystem::QueryMerchantPublicShopCatalog(
	const AActor* MerchantActor,
	TArray<FEGA_PublicShopCatalogEntry>& InOutCatalog) const
{
	if (!IsValid(MerchantActor)) return false;

	const ACB_EGATownNPCCharacter* TownNPC = Cast<ACB_EGATownNPCCharacter>(MerchantActor);
	if (IsValid(TownNPC))
	{
		if (TownNPC->IsPermanentlyDeceased() || !TownNPC->IsMerchantShopEnabled()) return false;
		TownNPC->BuildPublicShopCatalog(InOutCatalog);
	}

	const FName MerchantId = IsValid(TownNPC) ? ResolveNPCIdForActor(TownNPC) : MerchantActor->GetFName();
	if (IsNPCOrShopPermanentlyHalted(MerchantId)) return false;

	// Also append open front-of-house MicroTown shelf props owned by this merchant (strictly public shelves, never backroom).
	UWorld* World = GetWorld();
	if (IsValid(World) && !MerchantId.IsNone())
	{
		TMap<FName, int32> IndexByItemId;
		for (int32 Idx = 0; Idx < InOutCatalog.Num(); ++Idx)
		{
			if (!InOutCatalog[Idx].ItemId.IsNone()) IndexByItemId.Add(InOutCatalog[Idx].ItemId, Idx);
		}

		for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
		{
			const ACB_EGAMicroTownSmartPropActor* Prop = *It;
			if (!IsValid(Prop) || !Prop->bEnableVisibleStock || Prop->OwnerShopNPCId != MerchantId) continue;
			if (Prop->GetAffordanceComponent() && Prop->GetAffordanceComponent()->IsShopPermanentlyClosed()) continue;

			const FName ItemKey = Prop->StockItemTag.IsValid()
				? Prop->StockItemTag.GetTagName()
				: Prop->StockItemId;
			if (ItemKey.IsNone()) continue;

			const int32 EffectivePrice = Prop->UnitPriceCoins > 0
				? FMath::Max(1, FMath::RoundToInt(static_cast<float>(Prop->UnitPriceCoins) * CurrentMarketPriceMultiplier))
				: 1;
			if (int32* ExistingIdx = IndexByItemId.Find(ItemKey))
			{
				InOutCatalog[*ExistingIdx].AvailableStock = FMath::Max(InOutCatalog[*ExistingIdx].AvailableStock, Prop->GetVisualStockCount());
				if (Prop->UnitPriceCoins > 0) InOutCatalog[*ExistingIdx].UnitPriceCoins = EffectivePrice;
				continue;
			}

			FEGA_PublicShopCatalogEntry Entry;
			Entry.ItemId = ItemKey;
			Entry.DisplayName = Prop->StockItemTag.IsValid()
				? OakhavenTags::GetItemDisplayName(Prop->StockItemTag).ToString().TrimStartAndEnd()
				: ItemKey.ToString();
			Entry.AvailableStock = FMath::Max(0, Prop->GetVisualStockCount());
			Entry.UnitPriceCoins = EffectivePrice;
			Entry.bInfiniteStock = (Prop->GetMaxVisualStock() <= 0);
			IndexByItemId.Add(ItemKey, InOutCatalog.Add(Entry));
		}
	}

	return !InOutCatalog.IsEmpty();
}

void UCB_EGATownDirectorWorldSubsystem::HandlePlayerKnockedOutGlobal(
	UWorld* InWorld,
	AActor* KnockedOutPlayer,
	AActor* InstigatorActor)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative()) return;
	NotifyPlayerKnockedOutInTown(KnockedOutPlayer, InstigatorActor);
}

void UCB_EGATownDirectorWorldSubsystem::HandlePublicShopCatalogQuery(
	const AActor* MerchantActor,
	TArray<FEGA_PublicShopCatalogEntry>& InOutCatalog) const
{
	if (!IsValid(MerchantActor) || MerchantActor->GetWorld() != GetWorld()) return;
	QueryMerchantPublicShopCatalog(MerchantActor, InOutCatalog);
}

void UCB_EGATownDirectorWorldSubsystem::HandleDomainBodyLooted(
	UWorld* InWorld,
	AActor* LooterActor,
	AActor* DownedTargetActor,
	int32 LootedGold,
	const FString& LootedItemSummary,
	bool bWitnessed)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative()) return;
	++TotalUnconsciousBodyLootEvents;

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(InWorld))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("looted_gold"), FString::FromInt(LootedGold));
		Extra.Add(TEXT("looted_items"), LootedItemSummary.Left(80));
		Extra.Add(TEXT("witnessed"), bWitnessed ? TEXT("true") : TEXT("false"));
		Telemetry->EmitGameplayDecisionEvent(
			ResolveActorSubjectKey(LooterActor),
			TEXT("inv_loot_body"),
			TEXT("body_looted"),
			ResolveActorSubjectKey(DownedTargetActor).ToString(),
			FString::Printf(TEXT("gold=%d items=%s witnessed=%d"), LootedGold, *LootedItemSummary.Left(48), bWitnessed ? 1 : 0),
			Extra);
	}
}

void UCB_EGATownDirectorWorldSubsystem::HandleDomainLawConfiscateOrFine(
	UWorld* InWorld,
	AActor* GuardActor,
	AActor* SuspectActor,
	int32 CollectedFineGold,
	int32 ConfiscatedItemCount,
	bool bHostilityCleared)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative()) return;
	++TotalLawConfiscationEvents;

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(InWorld))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("fine_gold"), FString::FromInt(CollectedFineGold));
		Extra.Add(TEXT("confiscated_items"), FString::FromInt(ConfiscatedItemCount));
		Extra.Add(TEXT("hostility_cleared"), bHostilityCleared ? TEXT("true") : TEXT("false"));
		Telemetry->EmitGameplayDecisionEvent(
			ResolveActorSubjectKey(GuardActor),
			TEXT("law_confiscate_or_fine"),
			TEXT("law_settlement"),
			ResolveActorSubjectKey(SuspectActor).ToString(),
			FString::Printf(TEXT("fine=%d confiscated=%d cleared=%d"), CollectedFineGold, ConfiscatedItemCount, bHostilityCleared ? 1 : 0),
			Extra);
	}
}

ACB_EGAMicroTownSmartPropActor* UCB_EGATownDirectorWorldSubsystem::FindTownNoticeBoardActor(FName OptionalBoardId) const
{
	UWorld* World = GetWorld();
	if (!IsValid(World)) return nullptr;

	ACB_EGAMicroTownSmartPropActor* DedicatedMatch = nullptr;
	ACB_EGAMicroTownSmartPropActor* LegacyFallback = nullptr;

	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(World); It; ++It)
	{
		ACB_EGAMicroTownSmartPropActor* Prop = *It;
		if (!IsValid(Prop) || !Prop->IsTownNoticeBoardProp()) continue;

		const UEGA_SmartObjectAffordanceComponent* Affordance = Prop->GetAffordanceComponent();
		const FName ObjId = IsValid(Affordance) ? Affordance->ObjectId : NAME_None;
		const FName PropBoardId = Prop->GetTownNoticeBoardId();

		if (!OptionalBoardId.IsNone())
		{
			if (PropBoardId == OptionalBoardId || ObjId == OptionalBoardId) return Prop;
		}

		if (ObjId == ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId
			|| (Prop->bIsTownNoticeBoard && ObjId != ACB_EGAMicroTownSmartPropActor::LegacyGuardWatchPostId))
		{
			if (!IsValid(DedicatedMatch)) DedicatedMatch = Prop;
		}
		else if (!IsValid(LegacyFallback))
		{
			LegacyFallback = Prop;
		}
	}

	return IsValid(DedicatedMatch) ? DedicatedMatch : LegacyFallback;
}

bool UCB_EGATownDirectorWorldSubsystem::ResolveTownNoticeBoardLocation(
	FName OptionalBoardId,
	FVector& OutWorldLocation,
	FName& OutCanonicalBoardId) const
{
	ACB_EGAMicroTownSmartPropActor* BoardActor = FindTownNoticeBoardActor(OptionalBoardId);
	if (!IsValid(BoardActor)) return false;

	OutWorldLocation = BoardActor->GetActorLocation();
	OutCanonicalBoardId = BoardActor->GetTownNoticeBoardId();
	return true;
}

int32 UCB_EGATownDirectorWorldSubsystem::NotifyNoticeBoardQuestPublishedInTown(
	const FGuid& DynamicQuestId,
	FName BoardId,
	FName IssuerEntityId,
	bool bIssuerIsPlayer,
	bool bIsOfficialTownBounty,
	int32 PromisedRewardGold,
	const FString& Title)
{
	if (!IsWorldAuthoritative()) return 0;
	UWorld* World = GetWorld();
	if (!IsValid(World)) return 0;

	FVector BoardLocation = FVector::ZeroVector;
	FName CanonicalBoardId = BoardId.IsNone() ? ACB_EGAMicroTownSmartPropActor::DefaultTownNoticeBoardId : BoardId;
	const bool bResolvedBoard = ResolveTownNoticeBoardLocation(BoardId, BoardLocation, CanonicalBoardId);
	if (!bResolvedBoard)
	{
		// Fallback to town square center if a minimal unit test world has no placed SmartProp actor.
		BoardLocation = FVector::ZeroVector;
	}

	int32 IgnitedCount = 0;
	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(World))
	{
		const FString Summary = FString::Printf(
			TEXT("%s '%s' (%dg) posted by %s on %s"),
			bIsOfficialTownBounty ? TEXT("[Bounty]") : TEXT("[Commission]"),
			*Title.Left(64),
			PromisedRewardGold,
			*IssuerEntityId.ToString(),
			*CanonicalBoardId.ToString());
		IgnitedCount = Harness->NotifyNoticeBoardQuestPublishedInWorld(
			CanonicalBoardId,
			BoardLocation,
			Summary,
			PromisedRewardGold,
			bIsOfficialTownBounty,
			2400.0f);
	}

	++TotalNoticeBoardIgnitions;

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(World))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("quest_id"), DynamicQuestId.ToString(EGuidFormats::DigitsWithHyphens));
		Extra.Add(TEXT("board_id"), CanonicalBoardId.ToString());
		Extra.Add(TEXT("issuer_is_player"), bIssuerIsPlayer ? TEXT("true") : TEXT("false"));
		Extra.Add(TEXT("is_bounty"), bIsOfficialTownBounty ? TEXT("true") : TEXT("false"));
		Extra.Add(TEXT("reward_gold"), FString::FromInt(PromisedRewardGold));
		Extra.Add(TEXT("ignited_npcs"), FString::FromInt(IgnitedCount));
		Telemetry->EmitGameplayDecisionEvent(
			IssuerEntityId.IsNone() ? FName(TEXT("TownDirector")) : IssuerEntityId,
			TEXT("notice_board_publish"),
			bIsOfficialTownBounty ? TEXT("bounty_posted") : TEXT("commission_posted"),
			CanonicalBoardId.ToString(),
			FString::Printf(TEXT("title=%s gold=%d ignited=%d"), *Title.Left(48), PromisedRewardGold, IgnitedCount),
			Extra);
	}

	return IgnitedCount;
}

void UCB_EGATownDirectorWorldSubsystem::HandleResolveNoticeBoardActor(
	UWorld* InWorld,
	FName RequestedBoardId,
	AActor*& InOutBoardActor,
	FName& InOutCanonicalBoardId) const
{
	if (InWorld != GetWorld() || IsValid(InOutBoardActor)) return;
	if (ACB_EGAMicroTownSmartPropActor* BoardProp = FindTownNoticeBoardActor(RequestedBoardId))
	{
		InOutBoardActor = BoardProp;
		InOutCanonicalBoardId = BoardProp->GetTownNoticeBoardId();
	}
}

void UCB_EGATownDirectorWorldSubsystem::HandleNoticeBoardDynamicQuestPublished(
	UWorld* InWorld,
	FGuid DynamicQuestId,
	FName BoardId,
	FName IssuerEntityId,
	bool bIssuerIsPlayer,
	bool bIsOfficialTownBounty,
	int32 PromisedRewardGold,
	const FString& Title)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative()) return;
	NotifyNoticeBoardQuestPublishedInTown(
		DynamicQuestId,
		BoardId,
		IssuerEntityId,
		bIssuerIsPlayer,
		bIsOfficialTownBounty,
		PromisedRewardGold,
		Title);
}

void UCB_EGATownDirectorWorldSubsystem::HandleGuardInterrogationStarted(
	UWorld* InWorld,
	AActor* GuardActor,
	AActor* TargetActor,
	const FString& OpeningLine,
	int32 DemandedFineGold)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative()) return;
	++TotalGuardInterrogations;

	if (UEGA_LiveTelemetryWorldSubsystem* Telemetry = UEGA_LiveTelemetryWorldSubsystem::Get(InWorld))
	{
		TMap<FString, FString> Extra;
		Extra.Add(TEXT("demanded_fine_gold"), FString::FromInt(DemandedFineGold));
		Extra.Add(TEXT("opening_line"), OpeningLine.Left(80));
		Telemetry->EmitGameplayDecisionEvent(
			ResolveActorSubjectKey(GuardActor),
			TEXT("sdq_guard_force_interrogate"),
			TEXT("guard_interrogation_started"),
			ResolveActorSubjectKey(TargetActor).ToString(),
			FString::Printf(TEXT("fine=%d"), DemandedFineGold),
			Extra);
	}
}

void UCB_EGATownDirectorWorldSubsystem::HandleDoorOrContainerOperate(
	UWorld* InWorld,
	AActor* CallerActor,
	FName CallerEntityId,
	AActor* TargetActor,
	FName TargetObjectId,
	FName Operation,
	FCB_EGADoorOperationResult& InOutResult)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative() || InOutResult.bHandled) return;

	AC_SmartDoorActor* TargetDoor = Cast<AC_SmartDoorActor>(TargetActor);
	if (!IsValid(TargetDoor) && !TargetObjectId.IsNone())
	{
		for (TActorIterator<AC_SmartDoorActor> It(InWorld); It; ++It)
		{
			AC_SmartDoorActor* Candidate = *It;
			if (!IsValid(Candidate)) continue;
			const UEGA_SmartObjectAffordanceComponent* DoorAff = Candidate->GetSmartObjectAffordance();
			const FName CandidateObjId = IsValid(DoorAff) ? DoorAff->ObjectId : NAME_None;
			const FName HouseDoorId = !Candidate->HouseId.IsNone()
				? FName(*FString::Printf(TEXT("Door_%s"), *Candidate->HouseId.ToString()))
				: NAME_None;
			if (CandidateObjId == TargetObjectId || HouseDoorId == TargetObjectId || Candidate->GetFName() == TargetObjectId)
			{
				TargetDoor = Candidate;
				break;
			}
		}
	}
	if (IsValid(TargetDoor))
	{
		TargetDoor->ExecuteAuthoritativeDoorOperation(CallerActor, CallerEntityId, Operation, InOutResult);
		return;
	}

	ACB_EGAMicroTownSmartPropActor* TargetProp = Cast<ACB_EGAMicroTownSmartPropActor>(TargetActor);
	if (!IsValid(TargetProp) && !TargetObjectId.IsNone())
	{
		TargetProp = FindSmartPropByObjectId(TargetObjectId);
	}
	if (!IsValid(TargetProp)) return;

	TargetProp->ExecuteAuthoritativeDoorOperation(CallerActor, CallerEntityId, Operation, InOutResult);
}

void UCB_EGATownDirectorWorldSubsystem::HandleMerchantStockChanged(
	UWorld* InWorld,
	AActor* /*MerchantActor*/,
	FName MerchantEntityId,
	FGameplayTag ItemTag)
{
	if (InWorld != GetWorld() || !IsWorldAuthoritative() || MerchantEntityId.IsNone()) return;

	for (TActorIterator<ACB_EGAMicroTownSmartPropActor> It(InWorld); It; ++It)
	{
		ACB_EGAMicroTownSmartPropActor* Prop = *It;
		if (!IsValid(Prop) || !Prop->bEnableVisibleStock || Prop->OwnerShopNPCId != MerchantEntityId) continue;
		if (ItemTag.IsValid() && Prop->StockItemTag.IsValid() && Prop->StockItemTag != ItemTag) continue;
		Prop->SyncVisibleStockFromOwnerNI();
	}
}
