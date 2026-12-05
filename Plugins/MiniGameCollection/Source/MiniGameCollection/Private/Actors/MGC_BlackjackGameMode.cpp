// Copyright @Cooker Dev

#include "Actors/MGC_BlackjackGameMode.h"

#include "Actors/MGC_BlackjackPlayerController.h"
#include "Actors/MGC_BlackjackTable.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_BlackjackSettingSection.h"
#include "Engine/World.h"

AMGC_BlackjackGameMode::AMGC_BlackjackGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AMGC_GameStateBase::StaticClass();
	PlayerStateClass = AMGC_PlayerStateBase::StaticClass();
	PlayerControllerClass = AMGC_BlackjackPlayerController::StaticClass();
	DefaultPawnClass = AMGC_TablePawn::StaticClass();

	// 21点：最多 5 席，1 人即可开庄
	DefaultSeats = 5;
	MinPlayersToStart = 1;
	bRequireAllReady = true;
	SetTableViewOverride(310.f, 150.f, 650.f, -56.f);
}

void AMGC_BlackjackGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);
	Section = LoadedSettings ? LoadedSettings->GetOrCreateSection<UMGC_BlackjackSettingSection>() : nullptr;

	UE_LOG(LogTemp, Log, TEXT("[MGC][BJ] 比赛配置就绪（设置来源 %s）"),
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_BlackjackGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !TablePtr.IsValid();
}

void AMGC_BlackjackGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	SpawnTable();
}

void AMGC_BlackjackGameMode::SpawnTable()
{
	const int32 MaxSeats = RoomPtr.IsValid() ? RoomPtr->Seats.Num() : DefaultSeats;
	const int32 ActiveBettors = RoomPtr.IsValid() ? FMath::Max(RoomPtr->NumActiveSeated(), 1) : 1;

	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TablePtr = GetWorld()->SpawnActor<AMGC_BlackjackTable>(AMGC_BlackjackTable::StaticClass(), FTransform::Identity, Params);
	if (!TablePtr.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[MGC][BJ] 牌桌生成失败"));
		return;
	}

	if (Section)
	{
		TablePtr->SeatRadius = Section->SeatRadius;
		TablePtr->HandSpacing = Section->HandSpacing;
	}
	// BlackjackMinBetScale 由 FMGC_BlackjackState::PlaceBet 与 AMGC_BlackjackTable::HandleBet 统一折算，避免二次乘算
	const int32 BaseMinBet = Section ? Section->MinBet : 50;
	TablePtr->SetMinBet(FMath::Max(1, BaseMinBet));

	TablePtr->OnRoundOver.AddDynamic(this, &AMGC_BlackjackGameMode::HandleRoundOver);

	// 种子落日志便于牌谱复现（BUG-10）
	const int32 MatchSeed = FMath::Rand();
	TablePtr->InitGame(MaxSeats, ActiveBettors, MatchSeed);
	UE_LOG(LogTemp, Log, TEXT("[MGC][BJ] 本局洗牌种子：%d（可据此复现牌谱）"), MatchSeed);

	TArray<FTransform> SeatTransforms;
	for (int32 Seat = 0; Seat < DefaultSeats; ++Seat)
	{
		FVector SeatPos, Forward;
		TablePtr->GetSeatBasis(Seat, SeatPos, Forward);
		SeatTransforms.Add(FTransform(Forward.Rotation(), TablePtr->GetActorLocation() + SeatPos * 0.35f));
	}
	EnsureTableSeatStartsAndRespawn(SeatTransforms);

	UE_LOG(LogTemp, Log, TEXT("[MGC][BJ] 牌桌已就位：%d 席位，%d 位活跃玩家"), MaxSeats, ActiveBettors);
}

AMGC_BlackjackTable* AMGC_BlackjackGameMode::GetTable() const
{
	return TablePtr.Get();
}

void AMGC_BlackjackGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);

	AMGC_BlackjackTable* Table = TablePtr.Get();
	if (!Table || SeatIndex == INDEX_NONE) return;

	const FMGC_BlackjackState& State = Table->GetState();
	if (State.Phase == EMGC_BJPhase::Betting)
	{
		// 下注期断线（BUG-1）：视作放弃下注，凑齐人数立即发牌（已下注者由规则层拒绝重复计数）
		Table->HandleSkipBettor(SeatIndex);
	}
	else if (State.Phase == EMGC_BJPhase::PlayerTurns)
	{
		// 行动期断线（BUG-1）：强制停牌；恰为其回合则立即推进，未轮到则预标记跳过
		Table->HandleForceStand(SeatIndex);
	}
}

void AMGC_BlackjackGameMode::HandleRoundOver(const TArray<int32>& Net)
{
	AMGC_RoomState* Room = GetRoom();
	if (bResultSettled || !Room) return;
	bResultSettled = true;

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = Room->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		FMGC_PlayerResult Entry;
		Entry.Player = Room->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		Entry.Score = Net.IsValidIndex(Seat) ? Net[Seat] : 0;
		Result.PlayerResults.Add(Entry);
	}

	// 名次按净分降序，并列同名次（名次 = 1 + 净分严格更高的人数，BUG-9）
	Result.PlayerResults.Sort([](const FMGC_PlayerResult& A, const FMGC_PlayerResult& B)
	{
		return A.Score > B.Score;
	});
	for (FMGC_PlayerResult& Entry : Result.PlayerResults)
	{
		Entry.bWinner = Entry.Score > 0;
		Entry.Rank = 1;
		for (const FMGC_PlayerResult& Other : Result.PlayerResults)
		{
			if (Other.Score > Entry.Score)
			{
				++Entry.Rank;
			}
		}
	}

	SettleMatch(Result);
}

void AMGC_BlackjackGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;

	TickAutoStartTimeout();
}
