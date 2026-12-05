// Copyright @Cooker Dev

#include "Actors/MGC_DDZGameMode.h"

#include "Actors/MGC_DDZPlayerController.h"
#include "Actors/MGC_DDZPlayerState.h"
#include "Actors/MGC_DDZTable.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_DDZSettingSection.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

AMGC_DDZGameMode::AMGC_DDZGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AMGC_GameStateBase::StaticClass();
	PlayerStateClass = AMGC_DDZPlayerState::StaticClass();
	PlayerControllerClass = AMGC_DDZPlayerController::StaticClass();
	DefaultPawnClass = AMGC_TablePawn::StaticClass();

	// 斗地主固定 3 人
	DefaultSeats = 3;
	MinPlayersToStart = 3;
	bRequireAllReady = true;
	ExpectedPlayers = 3;
	SetTableViewOverride(310.f, 150.f, 650.f, -56.f);
}

void AMGC_DDZGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 3);
	ExpectedPlayers = 3;
	LoadSettings(Options);
	Section = LoadedSettings ? LoadedSettings->GetOrCreateSection<UMGC_DDZSettingSection>() : nullptr;

	UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 比赛配置就绪（设置来源 %s）"),
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_DDZGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !TablePtr.IsValid();
}

void AMGC_DDZGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	if (!NewPlayer) return;

	if (const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState))
	{
		// 断线重连时，权威端重新同步手牌与桌面状态
		if (TablePtr.IsValid() && PS->SeatIndex != INDEX_NONE && PS->SeatIndex < DefaultSeats)
		{
			TablePtr->SyncHandsToPlayers();
			TablePtr->SyncRepState();

			// 重连者机位对齐牌桌席位基准（BUG-2）
			FVector SeatPos;
			FVector Forward;
			TablePtr->GetSeatBasis(PS->SeatIndex, SeatPos, Forward);
			const FTransform SeatTransform(Forward.Rotation(), TablePtr->GetActorLocation() + SeatPos * 0.35f);
			if (APawn* Pawn = NewPlayer->GetPawn())
			{
				Pawn->SetActorLocationAndRotation(SeatTransform.GetLocation(), SeatTransform.GetRotation().Rotator());
				ApplyTableViewOverrideIfNeeded(Pawn);
			}
			NewPlayer->SetControlRotation(SeatTransform.GetRotation().Rotator());
			NewPlayer->ClientSetRotation(SeatTransform.GetRotation().Rotator(), true);
		}
	}
}

void AMGC_DDZGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	SpawnTable();
}

void AMGC_DDZGameMode::SpawnTable()
{
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TablePtr = GetWorld()->SpawnActor<AMGC_DDZTable>(AMGC_DDZTable::StaticClass(), FTransform::Identity, Params);
	if (!TablePtr.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[MGC][DDZ] 牌桌生成失败"));
		return;
	}

	if (Section)
	{
		TablePtr->SeatRadius = Section->SeatRadius;
		TablePtr->HandSpacing = Section->HandSpacing;
	}

	TablePtr->OnGameOver.AddDynamic(this, &AMGC_DDZGameMode::HandleTableGameOver);

	// 新一局重置断线代打状态；种子落日志便于牌谱复现（BUG-7）
	DisconnectedSeats.Reset();
	ProxyActCountdown = -1.f;
	const int32 MatchSeed = FMath::Rand();
	TablePtr->InitGame(MatchSeed);
	UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 本局洗牌种子：%d（可据此复现牌谱）"), MatchSeed);

	TArray<FTransform> SeatTransforms;
	for (int32 Seat = 0; Seat < DefaultSeats; ++Seat)
	{
		FVector SeatPos, Forward;
		TablePtr->GetSeatBasis(Seat, SeatPos, Forward);
		SeatTransforms.Add(FTransform(Forward.Rotation(), TablePtr->GetActorLocation() + SeatPos * 0.35f));
	}
	EnsureTableSeatStartsAndRespawn(SeatTransforms);

	UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 牌桌已就位"));
}

AMGC_DDZTable* AMGC_DDZGameMode::GetTable() const
{
	return TablePtr.Get();
}

void AMGC_DDZGameMode::HandleTableGameOver(const TArray<int32>& Scores, int32 WinnerPlayer)
{
	AMGC_RoomState* Room = GetRoom();
	if (bResultSettled || !Room) return;
	bResultSettled = true;

	UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 终局：首个出完席位 %d，净分 %s"), WinnerPlayer, *FString::JoinBy(Scores, TEXT(","), [](int32 S) { return FString::FromInt(S); }));

	FMGC_MatchResult Result;
	Result.Outcome = EMGC_MatchOutcome::Completed;

	for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = Room->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		FMGC_PlayerResult Entry;
		Entry.Player = Room->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		Entry.Score = Scores.IsValidIndex(Seat) ? Scores[Seat] : 0;
		Entry.bWinner = Entry.Score > 0;
		Entry.Rank = Entry.bWinner ? 1 : 2;
		Result.PlayerResults.Add(Entry);
	}

	SettleMatch(Result);
}

void AMGC_DDZGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;

	TickAutoStartTimeout();

	// 断线代打（BUG-1）：当前行动席位断线时延迟自动叫不叫/过牌，避免整局冻结
	TickProxyPlayForDisconnectedSeats(DeltaSeconds);
}

void AMGC_DDZGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);
	if (SeatIndex == INDEX_NONE || DisconnectedSeats.Contains(SeatIndex)) return;

	DisconnectedSeats.Add(SeatIndex);
	ProxyActCountdown = -1.f;
	UE_LOG(LogTemp, Log, TEXT("[MGC][DDZ] 席位 %d 断线，轮到该席位将延迟 %.1f 秒代打"), SeatIndex, ProxyActDelaySeconds);
}

void AMGC_DDZGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);
}

void AMGC_DDZGameMode::TickProxyPlayForDisconnectedSeats(float DeltaSeconds)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableDDZDisconnectAutoPlay) return;
	const AMGC_DDZTable* Table = TablePtr.Get();
	if (!Table || DisconnectedSeats.Num() == 0) return;

	const FMGC_DDZState& State = Table->GetState();
	if (State.bOver || State.Phase == EMGC_DDZPhase::Over || !DisconnectedSeats.Contains(State.CurrentPlayer))
	{
		ProxyActCountdown = -1.f;
		return;
	}

	if (ProxyActCountdown < 0.f)
	{
		ProxyActCountdown = ProxyActDelaySeconds;
		return;
	}

	ProxyActCountdown -= DeltaSeconds;
	if (ProxyActCountdown > 0.f) return;
	ProxyActCountdown = -1.f;

	const int32 Seat = State.CurrentPlayer;
	if (State.Phase == EMGC_DDZPhase::Bidding)
	{
		TablePtr->HandleBid(Seat, 0);
	}
	else if (State.Phase == EMGC_DDZPhase::Playing)
	{
		if (!TablePtr->HandlePass(Seat))
		{
			const TArray<int32>& Hand = State.Hands[Seat];
			int32 LowestId = INDEX_NONE;
			int32 LowestWeight = TNumericLimits<int32>::Max();
			for (int32 CardId : Hand)
			{
				const int32 Weight = State.Deck.IsValidIndex(CardId) ? State.Deck[CardId].GetWeight() : TNumericLimits<int32>::Max();
				if (Weight < LowestWeight)
				{
					LowestWeight = Weight;
					LowestId = CardId;
				}
			}
			if (LowestId != INDEX_NONE)
			{
				TablePtr->HandlePlay(Seat, {LowestId});
			}
		}
	}
}
