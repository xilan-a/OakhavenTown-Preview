// Copyright @Cooker Dev

#include "Actors/MGC_JPGameMode.h"

#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_JPPlayerController.h"
#include "Actors/MGC_JPPlayerState.h"
#include "Actors/MGC_JPTable.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_JPSettingSection.h"
#include "Engine/World.h"

AMGC_JPGameMode::AMGC_JPGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AMGC_GameStateBase::StaticClass();
	PlayerStateClass = AMGC_JPPlayerState::StaticClass();
	PlayerControllerClass = AMGC_JPPlayerController::StaticClass();
	DefaultPawnClass = AMGC_TablePawn::StaticClass();

	// 小丑扑克：4 席，1 人即可开局
	DefaultSeats = 4;
	MinPlayersToStart = 1;
	bRequireAllReady = true;
	SetTableViewOverride(310.f, 150.f, 650.f, -56.f);
}

void AMGC_JPGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);
	Section = LoadedSettings ? LoadedSettings->GetOrCreateSection<UMGC_JPSettingSection>() : nullptr;

	UE_LOG(LogTemp, Log, TEXT("[MGC][JP] 比赛配置就绪（设置来源 %s）"),
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_JPGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !TablePtr.IsValid();
}

void AMGC_JPGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);

	// 断线重连/晚到：牌桌已在局中则补发私有状态（手牌/小丑/货架走 PS OwnerOnly 通道）
	if (HasAuthority() && TablePtr.IsValid())
	{
		TablePtr->SyncPrivateStates();
	}
}

void AMGC_JPGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	SpawnTable();
}

void AMGC_JPGameMode::SpawnTable()
{
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TablePtr = GetWorld()->SpawnActor<AMGC_JPTable>(AMGC_JPTable::StaticClass(), FTransform::Identity, Params);
	if (!TablePtr.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[MGC][JP] 牌桌生成失败"));
		return;
	}

	if (Section)
	{
		TablePtr->SeatRadius = Section->SeatRadius;
		TablePtr->HandSpacing = Section->HandSpacing;
	}

	// 入座席位列表（参赛者）
	TArray<int32> SeatedPlayers;
	if (AMGC_RoomState* Room = GetRoom())
	{
		for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
		{
			const FMGC_PlayerSlot& Slot = Room->Seats[Seat];
			if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
			{
				SeatedPlayers.Add(Seat);
			}
		}
	}

	TablePtr->OnMatchFinished.AddDynamic(this, &AMGC_JPGameMode::HandleTableMatchFinished);
	TablePtr->InitGame(Section ? Section->Config : FMGC_JPConfig::MakeDefaultConfig(), SeatedPlayers, FMath::Rand());

	TArray<FTransform> SeatTransforms;
	SeatTransforms.Reserve(DefaultSeats);
	for (int32 Seat = 0; Seat < DefaultSeats; ++Seat)
	{
		FVector SeatPos, Forward;
		TablePtr->GetSeatBasis(Seat, SeatPos, Forward);
		SeatTransforms.Add(FTransform(Forward.Rotation(), TablePtr->GetActorLocation() + SeatPos * 0.35f));
	}
	EnsureTableSeatStartsAndRespawn(SeatTransforms);

	UE_LOG(LogTemp, Log, TEXT("[MGC][JP] 牌桌已就位：%d 席位，%d 位参赛玩家"), DefaultSeats, SeatedPlayers.Num());
}

AMGC_JPTable* AMGC_JPGameMode::GetTable() const
{
	return TablePtr.Get();
}

void AMGC_JPGameMode::HandleTableMatchFinished(const TArray<FMGC_JPRankGroup>& Ranking)
{
	AMGC_RoomState* Room = GetRoom();
	if (bResultSettled || !Room) return;
	bResultSettled = true;

	// 分组序 → 席位名次（Rank 从 1 起，同分组并列）
	TMap<int32, int32> SeatRanks;
	for (const FMGC_JPRankGroup& Group : Ranking)
	{
		for (const int32 Seat : Group.SeatIndices)
		{
			SeatRanks.Add(Seat, Group.Rank);
		}
	}

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = Room->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		const int32* RankPtr = SeatRanks.Find(Seat);
		const FMGC_JPPlayerRun* Run = TablePtr.IsValid() ? TablePtr->GetRules().FindRun(Seat) : nullptr;

		FMGC_PlayerResult Entry;
		Entry.Player = Room->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		Entry.Score = Run ? static_cast<int32>(Run->TotalScore) : 0;
		Entry.Rank = RankPtr ? *RankPtr : Ranking.Num() + 1;
		Entry.bWinner = Entry.Rank == 1;
		Result.PlayerResults.Add(Entry);
	}

	SettleMatch(Result);
}

void AMGC_JPGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);

	// 断线=弃权（BUG-1）：立即把席位翻译成规则层淘汰+收手
	if (HasAuthority() && TablePtr.IsValid())
	{
		TablePtr->HandleForfeit(SeatIndex);
		UE_LOG(LogTemp, Log, TEXT("[MGC][JP] 席位 %d 断线弃权"), SeatIndex);
	}
}

void AMGC_JPGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);

	if (HasAuthority() && TablePtr.IsValid())
	{
		TablePtr->HandleForfeit(SeatIndex);
		UE_LOG(LogTemp, Log, TEXT("[MGC][JP] 席位 %d 释放，弃权生效"), SeatIndex);
	}
}

void AMGC_JPGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;

	TickAutoStartTimeout();
}
