// Copyright @Cooker Dev

#include "Actors/MGC_GameModeBase.h"

#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_HUD.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Actors/MGC_PlayerStart.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Solvers/MGC_ReplayLibrary.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

AMGC_GameModeBase::AMGC_GameModeBase()
{
	PrimaryActorTick.bCanEverTick = false;
	GameStateClass = AMGC_GameStateBase::StaticClass();
	PlayerStateClass = AMGC_PlayerStateBase::StaticClass();
	PlayerControllerClass = AMGC_PlayerControllerBase::StaticClass();
	HUDClass = AMGC_HUD::StaticClass();
	bDelayedStart = true;
	bHandleDedicatedServerReplays = false;
	InactivePlayerStateLifeSpan = 600.f;
	MaxInactivePlayers = 32;
}

void AMGC_GameModeBase::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	if (!HasAuthority()) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	RoomPtr = GetWorld()->SpawnActor<AMGC_RoomState>(SpawnParams);
	if (RoomPtr.IsValid())
	{
		RoomPtr->InitRoom(DefaultSeats);
		RoomPtr->MinPlayers = FMath::Max(MinPlayersToStart, 1);
	}

	if (AMGC_GameStateBase* MGCGameState = GetGameState<AMGC_GameStateBase>())
	{
		MGCGameState->Room = RoomPtr.Get();
	}

	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	const float EffectiveGrace = FeatureCfg.bEnableReconnectRestore ? (ReconnectGraceSeconds * FMath::Max(FeatureCfg.GlobalReconnectGraceScale, 0.f)) : 0.f;
	InactivePlayerStateLifeSpan = EffectiveGrace > 0.f ? EffectiveGrace + 30.f : 600.f;
}

void AMGC_GameModeBase::InitGameState()
{
	Super::InitGameState();

	if (RoomPtr.IsValid()) RoomPtr->MinPlayers = FMath::Max(MinPlayersToStart, 1);
	if (AMGC_GameStateBase* MGCGameState = GetGameState<AMGC_GameStateBase>())
	{
		MGCGameState->Room = RoomPtr.Get();
	}
}

void AMGC_GameModeBase::ParseOptions(const FString& Options, int32 DefaultExpectedPlayers)
{
	bAutoStartPending = UGameplayStatics::HasOption(Options, TEXT("MGCStart"));

	const FString PlayersOption = UGameplayStatics::ParseOption(Options, TEXT("MGCPlayers"));
	ExpectedPlayers = PlayersOption.IsNumeric() ? FMath::Max(FCString::Atoi(*PlayersOption), 1) : FMath::Max(DefaultExpectedPlayers, 1);

	const FString ReturnOption = UGameplayStatics::ParseOption(Options, TEXT("MGCReturn"));
	if (!ReturnOption.IsEmpty()) ReturnLobbyURL = ReturnOption;
}

void AMGC_GameModeBase::LoadSettings(const FString& Options)
{
	LoadedSettings = nullptr;
	const FString SettingsPath = UGameplayStatics::ParseOption(Options, TEXT("MGCSettings"));
	if (!SettingsPath.IsEmpty()) LoadedSettings = LoadObject<UMGC_MinigameSettings>(nullptr, *SettingsPath);
	if (!LoadedSettings && DefaultSettings) LoadedSettings = DefaultSettings;
	if (!LoadedSettings)
	{
		const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
		if (!FeatureCfg.DefaultMinigameSettings.IsNull()) LoadedSettings = FeatureCfg.DefaultMinigameSettings.LoadSynchronous();
	}
	if (!LoadedSettings) LoadedSettings = LoadObject<UMGC_MinigameSettings>(nullptr, UMGC_MinigameSettings::DefaultCollectionPath);
}

bool AMGC_GameModeBase::CanAutoStartMatch() const
{
	return !bResultSettled && RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Lobby;
}

void AMGC_GameModeBase::TryAutoStart()
{
	if (!bAutoStartPending || !CanAutoStartMatch() || !RoomPtr.IsValid()) return;
	if (RoomPtr->NumActiveSeated() < ExpectedPlayers) return;

	FString Error;
	if (TryStartMatchFromLobby(Error))
	{
		bAutoStartPending = false;
		StartMatchFromLobby();
	}
}

void AMGC_GameModeBase::TickAutoStartTimeout()
{
	if (!bAutoStartPending || !CanAutoStartMatch()) return;
	UWorld* World = GetWorld();
	if (!World || AutoStartDeadline <= 0.f || World->GetTimeSeconds() < AutoStartDeadline) return;

	bAutoStartPending = false;
	FString Error;
	if (TryStartMatchFromLobby(Error))
	{
		StartMatchFromLobby();
	}
	else if (!Error.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] 自动开局超时但无法开局：%s"), *Error);
	}
}

AActor* AMGC_GameModeBase::FindSeatStart(int32 Seat) const
{
	const UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FName SeatTag = FName(*FString::Printf(TEXT("MGCSeat%d"), Seat));
	AActor* TaggedStart = nullptr;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (AMGC_PlayerStart* MGCStart = Cast<AMGC_PlayerStart>(*It))
		{
			if (!MGCStart->bSpectatorStart && MGCStart->SeatIndex == Seat) return MGCStart;
		}
		else if (It->PlayerStartTag == SeatTag)
		{
			TaggedStart = *It;
		}
	}
	return TaggedStart;
}

APawn* AMGC_GameModeBase::GetPawnAtSeat(int32 Seat) const
{
	if (!RoomPtr.IsValid()) return nullptr;
	AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(Seat);
	if (!PS) return nullptr;
	if (const APlayerController* PC = Cast<APlayerController>(PS->GetOwner()))
	{
		if (APawn* Pawn = PC->GetPawn()) return Pawn;
	}
	return PS->GetPawn();
}

AMGC_PlayerStateBase* AMGC_GameModeBase::GetBasePlayerStateAtSeat(int32 Seat) const
{
	return RoomPtr.IsValid() ? RoomPtr->GetPlayerAtSeat(Seat) : nullptr;
}

void AMGC_GameModeBase::EnsureTableSeatStartsAndRespawn(const TArray<FTransform>& SeatTransforms)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || !RoomPtr.IsValid()) return;

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 Seat = 0; Seat < SeatTransforms.Num(); ++Seat)
	{
		bool bExists = false;
		const FName SeatTag = FName(*FString::Printf(TEXT("MGCSeat%d"), Seat));
		for (TActorIterator<APlayerStart> It(World); It; ++It)
		{
			if (const AMGC_PlayerStart* MGCStart = Cast<AMGC_PlayerStart>(*It))
			{
				if (!MGCStart->bSpectatorStart && MGCStart->SeatIndex == Seat) { bExists = true; break; }
			}
			else if (It->PlayerStartTag == SeatTag)
			{
				bExists = true;
				break;
			}
		}

		if (!bExists)
		{
			if (AMGC_PlayerStart* NewStart = World->SpawnActor<AMGC_PlayerStart>(
				SeatTransforms[Seat].GetLocation(), SeatTransforms[Seat].GetRotation().Rotator(), Params))
			{
				NewStart->SeatIndex = Seat;
				NewStart->PlayerStartTag = SeatTag;
			}
		}

		if (const AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(Seat))
		{
			if (APlayerController* PC = Cast<APlayerController>(PS->GetOwner()))
			{
				if (APawn* Pawn = PC->GetPawn())
				{
					Pawn->SetActorLocationAndRotation(
						SeatTransforms[Seat].GetLocation(),
						SeatTransforms[Seat].GetRotation().Rotator());
					ApplyTableViewOverrideIfNeeded(Pawn);
				}
				PC->SetControlRotation(SeatTransforms[Seat].GetRotation().Rotator());
				PC->ClientSetRotation(SeatTransforms[Seat].GetRotation().Rotator(), true);
			}
		}
	}
}

void AMGC_GameModeBase::SetTableViewOverride(float InArmLength, float InZoomMin, float InZoomMax, float InTablePitch)
{
	bOverrideTableView = true;
	TableViewArmLength = InArmLength;
	TableViewZoomMin = InZoomMin;
	TableViewZoomMax = InZoomMax;
	TableViewPitch = InTablePitch;
}

void AMGC_GameModeBase::ApplyTableViewOverrideIfNeeded(APawn* Pawn) const
{
	if (!bOverrideTableView) return;
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(Pawn))
	{
		TablePawn->ConfigureTableView(TableViewArmLength, TableViewZoomMin, TableViewZoomMax, TableViewPitch);
	}
}

AMGC_RoomState* AMGC_GameModeBase::GetRoom() const
{
	return RoomPtr.Get();
}

void AMGC_GameModeBase::PostLogin(APlayerController* NewPlayer)
{
	AMGC_PlayerStateBase* PS = NewPlayer ? Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState) : nullptr;

	bool bRestored = false;
	bool bSeated = false;
	int32 RestoredSeatIndex = INDEX_NONE;
	int32 SeatedSeatIndex = INDEX_NONE;

	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();

	if (RoomPtr.IsValid() && PS)
	{
		bRestored = FeatureCfg.bEnableReconnectRestore && RoomPtr->TryRestoreConnection(PS);
		if (bRestored)
		{
			RestoredSeatIndex = PS->SeatIndex;
		}
		else if (RoomPtr->Phase == EMGC_RoomPhase::Lobby && RoomPtr->AssignSeat(PS))
		{
			bSeated = true;
			SeatedSeatIndex = PS->SeatIndex;
		}

		if (!bRestored && !bSeated)
		{
			RoomPtr->MakeSpectator(PS);
			PS->SetIsOnlyASpectator(true);
			PS->SetIsSpectator(true);
		}
	}

	Super::PostLogin(NewPlayer);

	if (!RoomPtr.IsValid() || !NewPlayer) return;
	ApplyTableViewOverrideIfNeeded(NewPlayer->GetPawn());

	AMGC_PlayerStateBase* EffectivePS = Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState);
	if (!EffectivePS) return;

	AMGC_PlayerControllerBase* MGC_PC = Cast<AMGC_PlayerControllerBase>(NewPlayer);

	if (bRestored)
	{
		RoomPtr->RebindSeatToPlayerState(RestoredSeatIndex, EffectivePS);

		if (FTimerHandle* Found = ReconnectTimers.Find(EffectivePS->SeatIndex))
		{
			GetWorldTimerManager().ClearTimer(*Found);
			ReconnectTimers.Remove(EffectivePS->SeatIndex);
		}
		if (RoomPtr->Phase == EMGC_RoomPhase::Playing)
		{
			if (!ShouldSpawnPawnForReconnectingPlayer(EffectivePS))
			{
				if (APawn* SpawnedPawn = NewPlayer->GetPawn()) SpawnedPawn->Destroy();
				NewPlayer->ClientGotoState(AMGC_PlayerControllerBase::SpectatingStateName);
			}
		}
		if (MGC_PC)
		{
			MGC_PC->Client_OnReconnected(EffectivePS->SeatIndex);
			MGC_PC->LastSpectateSeatIndex = EffectivePS->SeatIndex;
		}
	}
	else if (bSeated)
	{
		if (EffectivePS != PS)
		{
			RoomPtr->RebindSeatToPlayerState(SeatedSeatIndex, EffectivePS);
		}
		if (MGC_PC)
		{
			MGC_PC->Client_OnSeatAssigned(EffectivePS->SeatIndex);
		}
	}
	else
	{
		if (EffectivePS != PS)
		{
			RoomPtr->RemoveSpectator(PS);
			RoomPtr->MakeSpectator(EffectivePS);
			EffectivePS->SetIsOnlyASpectator(true);
			EffectivePS->SetIsSpectator(true);
		}
		NewPlayer->ClientGotoState(AMGC_PlayerControllerBase::SpectatingStateName);
	}

	if (bAutoStartPending && RoomPtr.IsValid())
	{
		RoomPtr->SetReady(EffectivePS, true);
		if (AutoStartDeadline < 0.f && GetWorld())
		{
			const float EffectiveWait = AutoStartWaitSeconds * FMath::Max(FeatureCfg.GlobalAutoStartWaitScale, 0.1f);
			AutoStartDeadline = GetWorld()->GetTimeSeconds() + FMath::Max(EffectiveWait, 1.f);
		}
		TryAutoStart();
	}
	else if (UWorld* World = GetWorld())
	{
		if (World->IsPlayInEditor() && RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Lobby && RoomPtr->IsSeated(EffectivePS))
		{
			RoomPtr->SetReady(EffectivePS, true);
			const float StartDelay = RoomPtr->IsFull() ? 0.25f : 1.5f;
			World->GetTimerManager().SetTimer(DirectPIEStartTimerHandle, this, &AMGC_GameModeBase::HandleDirectPIEAutoStart, StartDelay, false);
		}
	}
}

void AMGC_GameModeBase::HandleDirectPIEAutoStart()
{
	if (bAutoStartPending || !CanAutoStartMatch() || !RoomPtr.IsValid()) return;
	FString Error;
	if (TryStartMatchFromLobby(Error))
	{
		StartMatchFromLobby();
	}
}

void AMGC_GameModeBase::Logout(AController* Exiting)
{
	APlayerController* PC = Cast<APlayerController>(Exiting);
	AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;

	if (PC && PC->GetPawn()) PC->GetPawn()->Destroy();

	Super::Logout(Exiting);

	if (!RoomPtr.IsValid() || !PS) return;

	if (RoomPtr->IsSpectator(PS))
	{
		RoomPtr->RemoveSpectator(PS);
		return;
	}

	if (!RoomPtr->IsSeated(PS)) return;

	RoomPtr->MarkDisconnected(PS);

	HandleSeatDisconnected(PS->SeatIndex);

	if (DisconnectPolicy == EMGC_DisconnectPolicy::EndMatch &&
		RoomPtr->Phase == EMGC_RoomPhase::Playing &&
		RoomPtr->NumActiveSeated() == 0)
	{
		AbortMatchWithReason(TEXT("所有入座玩家均已断线"));
		return;
	}

	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	const float EffectiveGrace = FeatureCfg.bEnableReconnectRestore
		? (ReconnectGraceSeconds * FMath::Max(FeatureCfg.GlobalReconnectGraceScale, 0.f))
		: 0.f;

	if (EffectiveGrace > 0.f)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(
			Handle,
			FTimerDelegate::CreateUObject(this, &AMGC_GameModeBase::HandleReconnectTimeout, PS->SeatIndex),
			EffectiveGrace,
			false);
		ReconnectTimers.Add(PS->SeatIndex, Handle);
	}
	else
	{
		HandleReconnectTimeout(PS->SeatIndex);
	}
}

void AMGC_GameModeBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TM = World->GetTimerManager();
		TM.ClearTimer(SettleCloseTimerHandle);
		TM.ClearTimer(DirectPIEStartTimerHandle);
		for (TPair<int32, FTimerHandle>& Pair : ReconnectTimers)
		{
			TM.ClearTimer(Pair.Value);
		}
	}
	ReconnectTimers.Empty();
	Super::EndPlay(EndPlayReason);
}

namespace
{
	const FName MGCSpectatorStartTag(TEXT("MGCSpectator"));
}

AActor* AMGC_GameModeBase::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
	const AMGC_PlayerStateBase* PS = Player ? Cast<AMGC_PlayerStateBase>(Player->PlayerState) : nullptr;
	if (PS && PS->SeatIndex != INDEX_NONE)
	{
		const FName SeatTag = FName(*FString::Printf(TEXT("MGCSeat%d"), PS->SeatIndex));

		AActor* TaggedStart = nullptr;
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		{
			if (AMGC_PlayerStart* MGCStart = Cast<AMGC_PlayerStart>(*It))
			{
				if (!MGCStart->bSpectatorStart && MGCStart->SeatIndex == PS->SeatIndex) return MGCStart;
			}
			else if (It->PlayerStartTag == SeatTag)
			{
				TaggedStart = *It;
			}
		}

		if (TaggedStart) return TaggedStart;
	}
	else if (PS)
	{
		AActor* TaggedSpectatorStart = nullptr;
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		{
			if (AMGC_PlayerStart* MGCStart = Cast<AMGC_PlayerStart>(*It))
			{
				if (MGCStart->bSpectatorStart) return MGCStart;
			}
			else if (It->PlayerStartTag == MGCSpectatorStartTag)
			{
				TaggedSpectatorStart = *It;
			}
		}

		if (TaggedSpectatorStart) return TaggedSpectatorStart;
	}

	return Super::FindPlayerStart_Implementation(Player, IncomingName);
}

// ---------------- 流程控制 ----------------

bool AMGC_GameModeBase::TryStartMatchFromLobby(FString& OutError)
{
	if (!RoomPtr.IsValid())
	{
		OutError = TEXT("ROOM NOT READY");
		return false;
	}

	if (RoomPtr->Phase != EMGC_RoomPhase::Lobby)
	{
		OutError = TEXT("MATCH ALREADY STARTED");
		return false;
	}

	if (RoomPtr->NumActiveSeated() < MinPlayersToStart)
	{
		OutError = FString::Printf(TEXT("NEED %d/%d PLAYERS"), RoomPtr->NumActiveSeated(), MinPlayersToStart);
		return false;
	}

	if (bRequireAllReady && RoomPtr->NumReady() < RoomPtr->NumActiveSeated())
	{
		OutError = TEXT("PLAYERS NOT READY");
		return false;
	}

	return true;
}

void AMGC_GameModeBase::StartMatchFromLobby()
{
	if (!RoomPtr.IsValid() || RoomPtr->Phase != EMGC_RoomPhase::Lobby)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] StartMatchFromLobby 被拒绝：房间不在大厅阶段"));
		return;
	}

	RoomPtr->SetPhase(EMGC_RoomPhase::Starting);

	StartMatch();

	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	if (FeatureCfg.bEnableReplayRecording && (bAutoRecordReplay || FeatureCfg.bForceAutoRecordReplay))
	{
		UMGC_ReplayLibrary::StartReplayRecording(GetWorld(), BuildReplayName(), ReplayNamePrefix);
	}

	RoomPtr->SetPhase(EMGC_RoomPhase::Playing);
}

void AMGC_GameModeBase::SettleMatch(const FMGC_MatchResult& Result)
{
	if (!RoomPtr.IsValid() ||
		(RoomPtr->Phase != EMGC_RoomPhase::Starting && RoomPtr->Phase != EMGC_RoomPhase::Playing))
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] SettleMatch 被拒绝：不在比赛阶段"));
		return;
	}

	if (UMGC_ReplayLibrary::IsRecordingReplay(GetWorld()))
	{
		UMGC_ReplayLibrary::StopReplayRecording(GetWorld());
	}

	RoomPtr->SettleMatch(Result);

	HandleGrantRewards(RoomPtr->MatchResult);

	if (RoomPtr->Phase == EMGC_RoomPhase::Settling)
	{
		RoomPtr->SetPhase(EMGC_RoomPhase::Finished);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] 结算回调把阶段推进至 %d（预期 Settling），跳过 Finished 回写"),
			static_cast<int32>(RoomPtr->Phase));
	}

	const float CloseDelayScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().GlobalSettleToCloseDelayScale, 0.1f);
	const float EffectiveCloseDelay = FMath::Max(0.05f, SettleToCloseDelaySeconds * CloseDelayScale);
	GetWorldTimerManager().SetTimer(SettleCloseTimerHandle, this, &AMGC_GameModeBase::CloseRoom, EffectiveCloseDelay, false);
}

void AMGC_GameModeBase::AbortMatchWithReason(const FString& Reason)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC] 比赛中止：%s"), *Reason);

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Aborted;
	if (RoomPtr.IsValid())
	{
		for (int32 Index = 0; Index < RoomPtr->Seats.Num(); ++Index)
		{
			const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Index];
			if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
			{
				FMGC_PlayerResult Entry;
				Entry.Player = Slot.Player;
				Entry.SeatIndex = Index;
				Entry.Score = Slot.Player ? FMath::TruncToInt32(Slot.Player->GetScore()) : 0;
				Result.PlayerResults.Add(Entry);
			}
		}
	}

	SettleMatch(Result);
}

void AMGC_GameModeBase::CloseRoom()
{
	if (!RoomPtr.IsValid()) return;

	GetWorldTimerManager().ClearTimer(SettleCloseTimerHandle);

	if (RoomPtr->Phase == EMGC_RoomPhase::Closed) return;

	RoomPtr->CloseRoom();
	OnRoomClosed.Broadcast();
	HandleRoomClosed();
}

// ---------------- 结算与奖励回调 ----------------

void AMGC_GameModeBase::HandleGrantRewards_Implementation(const FMGC_MatchResult& Result)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableMatchRewards) return;

	if (Result.Outcome != EMGC_MatchOutcome::Completed)
	{
		UE_LOG(LogTemp, Log, TEXT("[MGC] 比赛为中止结局，跳过奖励发放"));
		return;
	}

	OnRewardsRequested.Broadcast(Result);
}

void AMGC_GameModeBase::HandleRoomClosed_Implementation()
{
	if (!HasAuthority()) return;
	const FString EffectiveOverride = !LobbyTravelURL.IsEmpty() ? LobbyTravelURL : ReturnLobbyURL;
	const FString TargetLobbyURL = UMGC_MinigameSettings::ResolveLobbyTravelURL(EffectiveOverride, LoadedSettings);
	if (bReturnToLobbyOnClose && !TargetLobbyURL.IsEmpty())
	{
		if (UWorld* World = GetWorld())
		{
			UE_LOG(LogTemp, Log, TEXT("[MGC] 房间关闭，ServerTravel 返回大厅：%s"), *TargetLobbyURL);
			World->ServerTravel(TargetLobbyURL);
		}
	}
}

// ---------------- 内部 ----------------

void AMGC_GameModeBase::HandleReconnectTimeout(int32 SeatIndex)
{
	ReconnectTimers.Remove(SeatIndex);

	if (!RoomPtr.IsValid()) return;

	if (RoomPtr->Seats.IsValidIndex(SeatIndex) &&
		RoomPtr->Seats[SeatIndex].State == EMGC_PlayerSlotState::Disconnected)
	{
		UE_LOG(LogTemp, Log, TEXT("[MGC] 座位 %d 重连宽限到期，释放"), SeatIndex);
		RoomPtr->ReleaseDisconnectedSeat(SeatIndex);
		HandleSeatReleased(SeatIndex);
	}
}

void AMGC_GameModeBase::HandleSeatDisconnected(int32 SeatIndex)
{
}

void AMGC_GameModeBase::HandleSeatReleased(int32 SeatIndex)
{
	if (RoomPtr.IsValid() &&
		RoomPtr->Phase == EMGC_RoomPhase::Playing &&
		RoomPtr->NumActiveSeated() == 0)
	{
		AbortMatchWithReason(TEXT("所有玩家均已离线"));
	}
}

FString AMGC_GameModeBase::BuildReplayName() const
{
	return FString::Printf(TEXT("%s_%s"), *ReplayNamePrefix, *FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S")));
}

bool AMGC_GameModeBase::ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const
{
	if (DefaultPawnClass && DefaultPawnClass->IsChildOf(AMGC_TablePawn::StaticClass())) return true;
	return false;
}
