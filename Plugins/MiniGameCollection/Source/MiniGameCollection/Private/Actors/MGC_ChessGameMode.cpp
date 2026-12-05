// Copyright @Cooker Dev

#include "Actors/MGC_ChessGameMode.h"

#include "Actors/MGC_ChessBoardActor.h"
#include "Actors/MGC_ChessPlayerController.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Actors/MGC_TablePawn.h"
#include "AI/MGC_ChessAI.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_ChessSettingSection.h"
#include "Solvers/MGC_ChessRules.h"
#include "Async/Async.h"
#include "Engine/World.h"
#include "TimerManager.h"

AMGC_ChessGameMode::AMGC_ChessGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = AMGC_GameStateBase::StaticClass();
	PlayerStateClass = AMGC_PlayerStateBase::StaticClass();
	PlayerControllerClass = AMGC_ChessPlayerController::StaticClass();
	DefaultPawnClass = AMGC_TablePawn::StaticClass();

	// 国际象棋：0=白 1=黑 两席；单人可先入厅等待对手
	DefaultSeats = 2;
	MinPlayersToStart = 1;
	bRequireAllReady = true;
	SetTableViewOverride(720.f, 260.f, 1050.f, -58.f);
}

void AMGC_ChessGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AIMoveTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AMGC_ChessGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	ParseOptions(Options, 1);
	LoadSettings(Options);
	Section = LoadedSettings ? LoadedSettings->FindSection<UMGC_ChessSettingSection>() : nullptr;

	UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 比赛配置就绪（C++ 引擎，设置来源 %s）"),
		LoadedSettings ? *LoadedSettings->GetName() : TEXT("内置默认"));
}

bool AMGC_ChessGameMode::CanAutoStartMatch() const
{
	return Super::CanAutoStartMatch() && !BoardPtr.IsValid();
}

void AMGC_ChessGameMode::PostLogin(APlayerController* NewPlayer)
{
	// BUG-3：基类 PostLogin 内部才执行 TryRestoreConnection（重连恢复），派生层拿不到 bRestored 标志。
	// 先按框架同一 NetId 匹配规则预扫描断线席位，Super 返回后若该玩家确实落座在预扫描席位上，
	// 即重连恢复成功路径 → 清除该席位在棋盘上的选中残留（防一次误点直接走子）
	int32 PendingRestoreSeat = INDEX_NONE;
	if (RoomPtr.IsValid() && NewPlayer)
	{
		if (const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState))
		{
			const FUniqueNetIdRepl& NetId = PS->GetUniqueId();
			if (NetId.IsValid())
			{
				for (int32 Index = 0; Index < RoomPtr->Seats.Num(); ++Index)
				{
					const FMGC_PlayerSlot& Slot = RoomPtr->Seats[Index];
					if (Slot.State == EMGC_PlayerSlotState::Disconnected && Slot.NetId.IsValid() && Slot.NetId == NetId)
					{
						PendingRestoreSeat = Index;
						break;
					}
				}
			}
		}
	}

	Super::PostLogin(NewPlayer);
	if (!RoomPtr.IsValid()) return;

	// 重连恢复成功：清掉该席位的棋盘选中残留与高亮（BUG-3）
	const AMGC_PlayerStateBase* RestoredPS = NewPlayer ? Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState) : nullptr;
	if (PendingRestoreSeat != INDEX_NONE && BoardPtr.IsValid() &&
		RestoredPS && RestoredPS->SeatIndex == PendingRestoreSeat)
	{
		BoardPtr->ClearSeatSelection(PendingRestoreSeat);
	}

	// 棋类没有就绪 UI：入座即就绪
	if (AMGC_PlayerStateBase* PS = NewPlayer ? Cast<AMGC_PlayerStateBase>(NewPlayer->PlayerState) : nullptr)
	{
		RoomPtr->SetReady(PS, true);
	}
}

void AMGC_ChessGameMode::HandleMatchHasStarted()
{
	bAutoStartPending = false;
	AutoStartDeadline = -1.f;

	Super::HandleMatchHasStarted();
	if (!HasAuthority()) return;

	SpawnBoard();
}

void AMGC_ChessGameMode::SpawnBoard()
{
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform BoardTransform = Section ? Section->BoardSpawnTransform : FTransform::Identity;
	BoardPtr = GetWorld()->SpawnActor<AMGC_ChessBoardActor>(AMGC_ChessBoardActor::StaticClass(), BoardTransform, Params);
	if (!BoardPtr.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("[MGC][Chess] 棋盘生成失败"));
		return;
	}

	// 设置分区 → 棋盘表现配置（分区缺省即 CGC 美术）
	if (Section)
	{
		BoardPtr->SquareSize = Section->SquareSize;
		BoardPtr->PieceScale = Section->PieceScale;
		BoardPtr->SquareMesh = Section->SquareMesh;
		BoardPtr->WhitePieceMeshes = Section->WhitePieceMeshes;
		BoardPtr->BlackPieceMeshes = Section->BlackPieceMeshes;
	}
	BoardPtr->bEnableWizardChess3D = UMGC_DeveloperSettings::GetActiveConfig().bEnableChessWizard3DVisuals;

	BoardPtr->OnGameOver.AddDynamic(this, &AMGC_ChessGameMode::HandleBoardGameOver);
	BoardPtr->InitBoard();

	// 席位 0（白方，-Y 侧面向 +Y）与席位 1（黑方，+Y 侧面向 -Y），枢轴位于棋盘中心
	const FVector Center = BoardPtr->GetActorLocation();
	EnsureTableSeatStartsAndRespawn({
		FTransform(FRotator(0.f, 90.f, 0.f), Center),
		FTransform(FRotator(0.f, -90.f, 0.f), Center)
	});

	UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 棋盘已就位（8×8，方格 %.0fcm）"), BoardPtr->SquareSize);
}

AMGC_ChessBoardActor* AMGC_ChessGameMode::GetBoard() const
{
	return BoardPtr.Get();
}

void AMGC_ChessGameMode::HandleBoardGameOver(EMGC_ChessGameOverReason Reason, int32 WinnerPlayer)
{
	GetWorldTimerManager().ClearTimer(AIMoveTimerHandle);
	if (bResultSettled || !RoomPtr.IsValid()) return;
	bResultSettled = true;

	UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 终局：原因 %d，胜方席位 %d"),
		static_cast<int32>(Reason), WinnerPlayer);

	FMGC_MatchResult Result;
	Result.Outcome = (Reason == EMGC_ChessGameOverReason::Abort) ? EMGC_MatchOutcome::Aborted : EMGC_MatchOutcome::Completed;

	AMGC_RoomState* Room = RoomPtr.Get();
	if (!Room) return;

	for (int32 Seat = 0; Seat < Room->Seats.Num(); ++Seat)
	{
		const FMGC_PlayerSlot& Slot = Room->Seats[Seat];
		if (Slot.State != EMGC_PlayerSlotState::Occupied && Slot.State != EMGC_PlayerSlotState::Ready) continue;

		FMGC_PlayerResult Entry;
		Entry.Player = Room->GetPlayerAtSeat(Seat);
		Entry.SeatIndex = Seat;
		if (WinnerPlayer != INDEX_NONE)
		{
			Entry.bWinner = (Seat == WinnerPlayer);
			Entry.Rank = Entry.bWinner ? 1 : 2;
			Entry.Score = Entry.bWinner ? 100 : 0;
		}
		else
		{
			Entry.bWinner = false;
			Entry.Rank = 1;
			Entry.Score = 50;
		}
		Result.PlayerResults.Add(Entry);
	}

	SettleMatch(Result);
}

void AMGC_ChessGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) return;

	// 单人/断线补位：当前行动方席位无人（未入座或断线释放）时挂 AI 自动行棋
	if (UMGC_DeveloperSettings::GetActiveConfig().bEnableChessSinglePlayerAI &&
		BoardPtr.IsValid() && !bResultSettled && RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Playing)
	{
		const int32 CurrentSeat = BoardPtr->RepCurrentPlayer;
		const bool bSeatNeedsAI = (CurrentSeat == 0 || CurrentSeat == 1) &&
			(!RoomPtr->IsSeatOccupied(CurrentSeat) ||
			(RoomPtr->Seats.IsValidIndex(CurrentSeat) && RoomPtr->Seats[CurrentSeat].State == EMGC_PlayerSlotState::Disconnected)) &&
			!BoardPtr->RepGameOver;
		if (bSeatNeedsAI)
		{
			PendingAISeat = CurrentSeat;
			if (!GetWorldTimerManager().IsTimerActive(AIMoveTimerHandle))
			{
				GetWorldTimerManager().SetTimer(AIMoveTimerHandle, this, &AMGC_ChessGameMode::ExecuteAIMove, AIMoveDelaySeconds, false);
			}
		}
	}

	// 直接开局回退（直接 PIE/关卡直载，无 MGCStart）：入座即延时开局
	if (!bAutoStartPending && RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Lobby && !bResultSettled)
	{
		DirectStartElapsed += DeltaSeconds;
		if (DirectStartElapsed >= DirectStartDelaySeconds)
		{
			FString Error;
			if (TryStartMatchFromLobby(Error))
			{
				UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 直接开局回退触发（入座 %d 人）"), RoomPtr->NumActiveSeated());
				StartMatchFromLobby();
			}
		}
	}

	TickAutoStartTimeout();
}

void AMGC_ChessGameMode::ExecuteAIMove()
{
	const FMGC_FeatureConfig& FeatureCfg = UMGC_DeveloperSettings::GetActiveConfig();
	if (!FeatureCfg.bEnableChessSinglePlayerAI) return;
	if (!BoardPtr.IsValid() || bResultSettled) return;
	if (PendingAISeat != 0 && PendingAISeat != 1) return;
	if (BoardPtr->RepCurrentPlayer != PendingAISeat || BoardPtr->RepGameOver) return;
	if (RoomPtr.IsValid() && RoomPtr->IsSeatOccupied(PendingAISeat) && RoomPtr->Seats[PendingAISeat].State != EMGC_PlayerSlotState::Disconnected) return;

	const int32 AISeat = PendingAISeat;
	const int32 SearchDepth = FMath::Clamp(FeatureCfg.ChessAISearchDepth, 1, 5);

	FMGC_ChessRules Snapshot = BoardPtr->GetRules();
	Snapshot.MoveList.Empty();
	TWeakObjectPtr<AMGC_ChessGameMode> WeakThis(this);

	Async(EAsyncExecution::ThreadPool, [WeakThis, Snapshot, AISeat, SearchDepth]()
	{
		int32 BestFrom = INDEX_NONE;
		int32 BestTo = INDEX_NONE;
		const bool bFound = FMGC_ChessAI::FindBestMove(Snapshot, SearchDepth, BestFrom, BestTo);

		AsyncTask(ENamedThreads::GameThread, [WeakThis, AISeat, bFound, BestFrom, BestTo]()
		{
			AMGC_ChessGameMode* Self = WeakThis.Get();
			if (!Self || !Self->BoardPtr.IsValid() || Self->bResultSettled) return;
			if (Self->BoardPtr->RepCurrentPlayer != AISeat || Self->BoardPtr->RepGameOver) return;
			if (Self->RoomPtr.IsValid() && Self->RoomPtr->IsSeatOccupied(AISeat) && Self->RoomPtr->Seats[AISeat].State != EMGC_PlayerSlotState::Disconnected) return;

			if (bFound)
			{
				Self->BoardPtr->ClearSeatSelection(AISeat);
				Self->BoardPtr->ServerTryMove(AISeat, BestFrom);
				Self->BoardPtr->ServerTryMove(AISeat, BestTo);
			}
		});
	});
}

// ---------------- 框架断线契约 ----------------

void AMGC_ChessGameMode::HandleSeatDisconnected(int32 SeatIndex)
{
	Super::HandleSeatDisconnected(SeatIndex);
	if (BoardPtr.IsValid() && (SeatIndex == 0 || SeatIndex == 1))
	{
		BoardPtr->ClearSeatSelection(SeatIndex);
	}

	UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 席位 %d 断线，宽限 %.0f 秒内可重连；棋局保持，不终局"),
		SeatIndex, ReconnectGraceSeconds);
}

void AMGC_ChessGameMode::HandleSeatReleased(int32 SeatIndex)
{
	Super::HandleSeatReleased(SeatIndex);

	if (bResultSettled || !BoardPtr.IsValid() || (SeatIndex != 0 && SeatIndex != 1)) return;
	if (RoomPtr.IsValid() && RoomPtr->IsSeatOccupied(SeatIndex)) return;

	if (RoomPtr.IsValid() && RoomPtr->Phase == EMGC_RoomPhase::Playing && !BoardPtr->RepGameOver)
	{
		UE_LOG(LogTemp, Log, TEXT("[MGC][Chess] 席位 %d 重连宽限到期被释放，判定认输（胜方 = 对方）"), SeatIndex);
		BoardPtr->ClearSeatSelection(SeatIndex);
		BoardPtr->ServerResignSeat(SeatIndex);
	}
}
