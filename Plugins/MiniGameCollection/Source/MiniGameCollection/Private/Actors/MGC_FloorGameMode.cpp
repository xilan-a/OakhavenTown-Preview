// Copyright @Cooker Dev

#include "Actors/MGC_FloorGameMode.h"

#include "Actors/MGC_FloorArena.h"
#include "Actors/MGC_FloorCharacter.h"
#include "Actors/MGC_FloorGameState.h"
#include "Actors/MGC_FloorTile.h"
#include "Actors/MGC_PlayerControllerBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_FloorSettingSection.h"
#include "Solvers/MGC_FloorRules.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

AMGC_FloorGameMode::AMGC_FloorGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = AMGC_FloorCharacter::StaticClass();
	GameStateClass = AMGC_FloorGameState::StaticClass();

	// 大厅入口流程可单人开局（街机交互即为门槛）；派对目标 2-8 人由设计把控
	DefaultSeats = 8;
	MinPlayersToStart = 1;
}

AMGC_FloorGameMode::~AMGC_FloorGameMode() = default;

void AMGC_FloorGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);

	if (HasAuthority())
	{
		AMGC_FloorArena* Arena = EnsureArena();
		if (const UMGC_FloorSettingSection* FloorSection = LoadedSettings ? LoadedSettings->FindSection<UMGC_FloorSettingSection>() : nullptr)
		{
			Arena->Config = FloorSection->Config;
			UE_LOG(LogTemp, Log, TEXT("[MGC][Floor] 设置 Section 已应用：%s"), *FloorSection->DisplayName.ToString());
		}
		Arena->Config.MoveSpeed *= FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().FloorMoveSpeedScale, 0.1f);
		if (AMGC_FloorGameState* FloorGS = GetGameState<AMGC_FloorGameState>())
		{
			FloorGS->FloorArena = Arena;
		}
	}
}

void AMGC_FloorGameMode::InitGameState()
{
	Super::InitGameState();

	if (AMGC_FloorGameState* FloorGS = GetGameState<AMGC_FloorGameState>())
	{
		FloorGS->FloorArena = AMGC_FloorArena::Get(GetWorld());
	}
}

bool AMGC_FloorGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !Rules;
}

void AMGC_FloorGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	// 竞技场（含席位出生点）必须先于玩家重生就位
	AMGC_FloorArena* Arena = EnsureArena();

	Super::HandleMatchHasStarted();

	// 大厅阶段生成的 Pawn 在原出生点，重定位到地砖外圈
	RespawnSeatedPlayersToGrid();

	if (!HasAuthority() || !Arena) return;

	ServerConfig = Arena->Config;
	TArray<int32> SeatIds;
	if (RoomPtr.IsValid())
	{
		for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
		{
			const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Seat];
			if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
			{
				SeatIds.Add(Seat);
			}
		}
	}

	Rules = MakeUnique<FMGC_FloorRules>(ServerConfig, Arena->GetTileCount(), SeatIds, FMath::Rand());

	AMGC_FloorGameState* FloorGS = GetGameState<AMGC_FloorGameState>();
	Rules->OnTileTriggered.AddLambda([this, FloorGS](int32 TileId, float TriggerTime, float Delay)
	{
		if (FloorGS) FloorGS->AddTriggeredTile(TileId, TriggerTime, Delay);
	});
	Rules->OnPlayerEliminated.AddLambda([this, FloorGS](int32 SeatIndex, float)
	{
		if (FloorGS) FloorGS->AddEliminatedSeat(SeatIndex);

		// Bug#2：淘汰者切观战状态 + 冻结 Pawn
		if (RoomPtr.IsValid())
		{
			if (const AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(SeatIndex))
			{
				if (APlayerController* PC = Cast<APlayerController>(PS->GetOwner()))
				{
					PC->ClientGotoState(AMGC_PlayerControllerBase::SpectatingStateName);

					if (APawn* Pawn = PC->GetPawn())
					{
						if (UCharacterMovementComponent* Movement = Cast<UCharacterMovementComponent>(Pawn->GetMovementComponent()))
						{
							Movement->DisableMovement();
						}
						Pawn->SetActorHiddenInGame(true);
						Pawn->SetActorEnableCollision(false);
					}
				}
			}
		}
	});
	Rules->OnFinished.AddLambda([this](const TArray<TArray<int32>>& Ranking)
	{
		HandleFloorFinished(Ranking);
	});

	if (FloorGS)
	{
		FloorGS->SetFloorPhase(Rules->GetPhase());
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][Floor] 规则层初始化：%d 块地砖，%d 名玩家"), Arena->GetTileCount(), SeatIds.Num());
}

void AMGC_FloorGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	TickAutoStartTimeout();

	if (!Rules || !RoomPtr.IsValid()) return;
	if (Rules->GetPhase() == EMGC_FloorPhase::Finished) return;

	Rules->Tick(DeltaSeconds);

	if (AMGC_FloorGameState* FloorGS = GetGameState<AMGC_FloorGameState>())
	{
		FloorGS->SyncMatchClock(Rules->GetTime());
		FloorGS->SetFloorPhase(Rules->GetPhase());
	}

	if (Rules->GetPhase() != EMGC_FloorPhase::Playing) return;

	if (!PendingDisconnectFalls.IsEmpty())
	{
		const TArray<int32> PendingList = PendingDisconnectFalls.Array();
		PendingDisconnectFalls.Reset();
		for (const int32 DisconnectedSeat : PendingList)
		{
			const AMGC_PlayerStateBase* SeatPS = RoomPtr->GetPlayerAtSeat(DisconnectedSeat);
			if ((!SeatPS || SeatPS->bDisconnected) && Rules->IsAlive(DisconnectedSeat))
			{
				Rules->ReportFell(DisconnectedSeat);
			}
		}
		if (Rules->GetPhase() != EMGC_FloorPhase::Playing) return;
	}

	// 1) 脚下探针（服务器权威：对服务器模拟的玩家位置上报踩踏）
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
		if (!PS || PS->bDisconnected || PS->SeatIndex == INDEX_NONE || !Rules->IsAlive(PS->SeatIndex)) continue;

		const APawn* Pawn = PC->GetPawn();
		if (!Pawn) continue;
		ProbeAndReportTilesUnder(PS->SeatIndex, Pawn);
	}

	// 2) 掉落淘汰（同帧合并为并列组）
	TArray<int32> Fell;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		const AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
		if (!PS || PS->SeatIndex == INDEX_NONE || !Rules->IsAlive(PS->SeatIndex)) continue;

		const APawn* Pawn = PC->GetPawn();
		if (Pawn && Pawn->GetActorLocation().Z < ServerConfig.KillZ)
		{
			Fell.Add(PS->SeatIndex);
		}
	}
	if (Fell.Num() > 0)
	{
		Rules->ReportFellMany(Fell);
	}
}

void AMGC_FloorGameMode::Logout(AController* Exiting)
{
	APlayerController* PC = Cast<APlayerController>(Exiting);
	AMGC_PlayerStateBase* PS = PC ? Cast<AMGC_PlayerStateBase>(PC->PlayerState) : nullptr;
	const int32 ExitingSeat = PS ? PS->SeatIndex : INDEX_NONE;

	Super::Logout(Exiting);

	if (Rules && Rules->GetPhase() == EMGC_FloorPhase::Playing &&
		ExitingSeat != INDEX_NONE && Rules->IsAlive(ExitingSeat))
	{
		Rules->ReportFell(ExitingSeat);
	}
}

void AMGC_FloorGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);

	if (!Rules || Rules->GetPhase() == EMGC_FloorPhase::Finished || !Rules->IsAlive(SeatIndex)) return;

	if (Rules->GetPhase() == EMGC_FloorPhase::Playing)
	{
		Rules->ReportFell(SeatIndex);
	}
	else
	{
		PendingDisconnectFalls.Add(SeatIndex);
	}
}

void AMGC_FloorGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);

	PendingDisconnectFalls.Remove(SeatIndex);

	if (RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Finished) return;

	if (Rules && Rules->GetPhase() != EMGC_FloorPhase::Finished && Rules->IsAlive(SeatIndex))
	{
		Rules->ReportFell(SeatIndex);
	}
}

AMGC_FloorArena* AMGC_FloorGameMode::EnsureArena()
{
	if (AMGC_FloorArena* Existing = AMGC_FloorArena::Get(GetWorld())) return Existing;

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return GetWorld()->SpawnActor<AMGC_FloorArena>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

void AMGC_FloorGameMode::ProbeAndReportTilesUnder(int32 SeatIndex, const APawn* Pawn)
{
	const UWorld* World = GetWorld();
	if (!World || !Pawn || !Rules) return;

	const FVector Origin = Pawn->GetActorLocation();
	const float HalfHeight = Pawn->GetSimpleCollisionHalfHeight();
	const float Radius = FMath::Max(Pawn->GetSimpleCollisionRadius() * 0.85f, 28.f);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MGC_FloorProbe), false);
	QueryParams.AddIgnoredActor(Pawn);

	TArray<FHitResult> Hits;
	const bool bHit = World->SweepMultiByChannel(
		Hits,
		Origin,
		Origin - FVector(0.f, 0.f, HalfHeight + 30.f),
		FQuat::Identity,
		ECC_WorldStatic,
		FCollisionShape::MakeSphere(Radius),
		QueryParams);

	if (bHit)
	{
		for (const FHitResult& Hit : Hits)
		{
			if (const AMGC_FloorTile* Tile = Cast<AMGC_FloorTile>(Hit.GetActor()))
			{
				Rules->ReportStep(SeatIndex, Tile->TileId);
			}
		}
	}
}

void AMGC_FloorGameMode::HandleFloorFinished(const TArray<TArray<int32>>& Ranking)
{
	if (bResultSettled || !RoomPtr.IsValid()) return;
	bResultSettled = true;

	int32 TotalPlayers = 0;
	for (const TArray<int32>& Group : Ranking)
	{
		TotalPlayers += Group.Num();
	}

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	int32 Rank = 1;
	for (const TArray<int32>& Group : Ranking)
	{
		for (const int32 Seat : Group)
		{
			FMGC_PlayerResult Entry;
			Entry.Player = RoomPtr->GetPlayerAtSeat(Seat);
			Entry.SeatIndex = Seat;
			Entry.Rank = Rank;
			Entry.Score = (TotalPlayers - Rank + 1) * 100;
			Entry.bWinner = (Rank == 1);
			Result.PlayerResults.Add(Entry);
		}
		Rank += Group.Num();
	}

	SettleMatch(Result);
}

void AMGC_FloorGameMode::RespawnSeatedPlayersToGrid()
{
	if (!RoomPtr.IsValid()) return;

	for (int32 Seat = 0; Seat < RoomPtr->Seats.Num(); ++Seat)
	{
		const AMGC_PlayerStateBase* PS = RoomPtr->GetPlayerAtSeat(Seat);
		APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
		if (!PC) continue;

		if (APawn* OldPawn = PC->GetPawn())
		{
			PC->UnPossess();
			OldPawn->Destroy();
		}
		RestartPlayer(PC);
	}
}

bool AMGC_FloorGameMode::ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const
{
	if (Rules && PS && PS->SeatIndex != INDEX_NONE && Rules->IsAlive(PS->SeatIndex)) return true;
	return false;
}
