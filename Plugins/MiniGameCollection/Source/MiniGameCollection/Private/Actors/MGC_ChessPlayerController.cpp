// Copyright @Cooker Dev

#include "Actors/MGC_ChessPlayerController.h"

#include "Solvers/MGC_InputLibrary.h"
#include "Actors/MGC_TablePawn.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_ChessBoardActor.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

AMGC_ChessPlayerController::AMGC_ChessPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AMGC_ChessPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// PC 的输入组件由引擎保证存在（所有本地端）——输入绑定在此，不依赖 Pawn 占有流程
	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput) return;

	// 代码构建上下文：滚轮缩放 + 主键点击 + 右键拖拽旋转，无需项目侧任何 IMC/IA 资产
	InputContext = UMGC_InputLibrary::BuildTableContext(this, IA_Zoom, IA_Primary, IA_Look, IA_Orbit);

	const AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	const bool bAllowZoom = !TablePawn || TablePawn->bAllowZoom;
	const bool bAllowOrbit = !TablePawn || TablePawn->bAllowOrbit;

	if (bAllowZoom)
	{
		EnhancedInput->BindAction(IA_Zoom, ETriggerEvent::Triggered, this, &AMGC_ChessPlayerController::OnZoom);
	}
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::HandlePrimaryStarted);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Completed, this, &AMGC_ChessPlayerController::OnPrimaryReleased);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Canceled, this, &AMGC_ChessPlayerController::OnPrimaryReleased);
	if (bAllowOrbit)
	{
		EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_ChessPlayerController::OnLook);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::OnOrbitStarted);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Completed, this, &AMGC_ChessPlayerController::OnOrbitStopped);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Canceled, this, &AMGC_ChessPlayerController::OnOrbitStopped);
	}

	// 升变数字上下文（1=Q 2=R 3=B 4=N）：代码构建，与桌面上下文并存（同 BuildCardContext 下注档手法）
	PromotionContext = NewObject<UInputMappingContext>(this, NAME_None);
	auto MakePromoteAction = [this]()
	{
		UInputAction* Action = NewObject<UInputAction>(this, NAME_None);
		Action->ValueType = EInputActionValueType::Boolean;
		return Action;
	};
	IA_PromoteQ = MakePromoteAction();
	IA_PromoteR = MakePromoteAction();
	IA_PromoteB = MakePromoteAction();
	IA_PromoteN = MakePromoteAction();
	PromotionContext->MapKey(IA_PromoteQ, EKeys::One);
	PromotionContext->MapKey(IA_PromoteR, EKeys::Two);
	PromotionContext->MapKey(IA_PromoteB, EKeys::Three);
	PromotionContext->MapKey(IA_PromoteN, EKeys::Four);
	// 手柄十字键等效映射（沿用牌局下注档惯例，第四档补 DPad_Up）
	PromotionContext->MapKey(IA_PromoteQ, EKeys::Gamepad_DPad_Left);
	PromotionContext->MapKey(IA_PromoteR, EKeys::Gamepad_DPad_Down);
	PromotionContext->MapKey(IA_PromoteB, EKeys::Gamepad_DPad_Right);
	PromotionContext->MapKey(IA_PromoteN, EKeys::Gamepad_DPad_Up);

	EnhancedInput->BindAction(IA_PromoteQ, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::HandlePromoteQ);
	EnhancedInput->BindAction(IA_PromoteR, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::HandlePromoteR);
	EnhancedInput->BindAction(IA_PromoteB, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::HandlePromoteB);
	EnhancedInput->BindAction(IA_PromoteN, ETriggerEvent::Started, this, &AMGC_ChessPlayerController::HandlePromoteN);

	if (IsLocalController())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, this, 0);
		UMGC_InputLibrary::AddContextToLocalPlayer(PromotionContext, this, 1);
		bShowMouseCursor = true;
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
	}
}

void AMGC_ChessPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (InputContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, this);
	}
	if (PromotionContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(PromotionContext, this);
	}
	if (bBoardStateObserverBound)
	{
		if (AMGC_ChessBoardActor* Board = GetBoard())
		{
			Board->OnStateChanged.RemoveAll(this);
		}
		bBoardStateObserverBound = false;
	}
	if (IsValid(PromotionHint.Get())) PromotionHint->Destroy();
	PromotionHint = nullptr;
	Super::EndPlay(EndPlayReason);
}

void AMGC_ChessPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsLocalController())
	{
		return; // 专用服务器的远端代理 PC 不生成本地表现
	}

	// 惰性绑定棋盘 OnStateChanged（开局后棋盘才生成；0.5s 节流重试），绑定后升变提示显隐由事件驱动
	if (!bBoardStateObserverBound)
	{
		BoardBindRetryElapsed += DeltaSeconds;
		if (BoardBindRetryElapsed >= 0.5f)
		{
			BoardBindRetryElapsed = 0.f;
			if (AMGC_ChessBoardActor* Board = GetBoard())
			{
				Board->OnStateChanged.AddDynamic(this, &AMGC_ChessPlayerController::HandleBoardStateChangedLocal);
				bBoardStateObserverBound = true;
				UpdatePromotionHint();
			}
		}
	}
}

AMGC_ChessBoardActor* AMGC_ChessPlayerController::GetBoard() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;
	for (TActorIterator<AMGC_ChessBoardActor> It(World); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}
	return nullptr;
}

void AMGC_ChessPlayerController::HandlePrimaryStarted()
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->NotifyPrimaryStarted();
	}
	HandleTableClick();
}

void AMGC_ChessPlayerController::OnZoom(const FInputActionValue& Value)
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->AddZoomInput(Value.GetMagnitude());
	}
}

void AMGC_ChessPlayerController::OnLook(const FInputActionValue& Value)
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->AddLookInput(Value.Get<FVector2D>());
	}
}

void AMGC_ChessPlayerController::OnOrbitStarted()
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->SetOrbitHeld(true);
	}
}

void AMGC_ChessPlayerController::OnOrbitStopped()
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->SetOrbitHeld(false);
	}
}

void AMGC_ChessPlayerController::OnPrimaryReleased()
{
	AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (TablePawn)
	{
		TablePawn->NotifyPrimaryStopped();
	}
}

void AMGC_ChessPlayerController::HandleTableClick()
{
	if (GetNetMode() == NM_Client || IsLocalController())
	{
		const int32 SquareIndex = TraceSquareUnderCursor();
		if (SquareIndex == INDEX_NONE) return;

		// 升变待发中：重复点击同一待发格维持待发；点击其他位置取消待发后走普通点击路径
		if (PendingPromotionSquare != INDEX_NONE)
		{
			if (SquareIndex == PendingPromotionSquare) return;
			PendingPromotionSquare = INDEX_NONE;
		}

		// 招牌功能：点击"己方兵 → 末行高亮格"的走子点击进入本地待发（不发普通 RPC），等数字键选升变等级
		if (ShouldEnterPromotionPending(SquareIndex))
		{
			PendingPromotionSquare = SquareIndex;
			return;
		}

		Server_TableClick(SquareIndex);
	}
}

// ---------------- 升变选择（招牌功能：本地检测 + 数字键待发） ----------------

void AMGC_ChessPlayerController::HandlePromoteDigit(int32 Digit)
{
	if (!IsLocalController() || PendingPromotionSquare == INDEX_NONE)
	{
		return; // 无待发时数字键无操作（不做全局抢占，避免干扰其他键位语义）
	}

	static const EMGC_ChessRank DigitRanks[4] =
	{
		EMGC_ChessRank::Queen, EMGC_ChessRank::Rook, EMGC_ChessRank::Bishop, EMGC_ChessRank::Knight
	};
	const int32 Index = FMath::Clamp(Digit, 0, 3);

	// 待发格 + 数字键选择的升变等级一并发出；待发随即清除（服务端拒绝时重新点击目标即可再次待发）
	const int32 TargetSquare = PendingPromotionSquare;
	PendingPromotionSquare = INDEX_NONE;
	Server_TableClickWithPromotion(TargetSquare, DigitRanks[Index]);
}

void AMGC_ChessPlayerController::HandlePromoteQ() { HandlePromoteDigit(0); }
void AMGC_ChessPlayerController::HandlePromoteR() { HandlePromoteDigit(1); }
void AMGC_ChessPlayerController::HandlePromoteB() { HandlePromoteDigit(2); }
void AMGC_ChessPlayerController::HandlePromoteN() { HandlePromoteDigit(3); }

bool AMGC_ChessPlayerController::ShouldEnterPromotionPending(int32 SquareIndex) const
{
	const AMGC_ChessBoardActor* Board = GetBoard();
	if (!Board || Board->RepGameOver || !Board->RepHighlights.Contains(SquareIndex)) return false;

	// 仅行动方本人（本地检测：SeatIndex 已随 PlayerState 复制到客户端）
	const int32 Seat = ResolveBoardPlayerIndex();
	if (Seat == INDEX_NONE || Board->RepCurrentPlayer != Seat) return false;

	// 选中格必须是己方兵（RepSquares/RepSelectedIndex 为复制态，各端本地可读）
	if (!Board->RepSquares.IsValidIndex(Board->RepSelectedIndex)) return false;
	const FMGC_ChessPiece& Selected = Board->RepSquares[Board->RepSelectedIndex];
	if (Selected.IsEmpty() || Selected.PlayerIndex != Seat || Selected.Rank != EMGC_ChessRank::Pawn) return false;

	// 目标格位于己方末行（白=行 0，黑=末行）即兵升变走子
	const int32 LastRankRow = (Seat == 0) ? 0 : Board->GetRows() - 1;
	return SquareIndex / Board->GetCols() == LastRankRow;
}

bool AMGC_ChessPlayerController::IsPromotionAvailable() const
{
	const AMGC_ChessBoardActor* Board = GetBoard();
	if (!Board || Board->RepGameOver) return false;

	const int32 Seat = ResolveBoardPlayerIndex();
	if (Seat == INDEX_NONE || Board->RepCurrentPlayer != Seat ||
		!Board->RepSquares.IsValidIndex(Board->RepSelectedIndex))
	{
		return false;
	}
	const FMGC_ChessPiece& Selected = Board->RepSquares[Board->RepSelectedIndex];
	if (Selected.IsEmpty() || Selected.PlayerIndex != Seat || Selected.Rank != EMGC_ChessRank::Pawn) return false;

	// 选中己方兵且高亮含末行格 → 提示可见
	const int32 LastRankRow = (Seat == 0) ? 0 : Board->GetRows() - 1;
	for (const int32 Target : Board->RepHighlights)
	{
		if (Board->RepSquares.IsValidIndex(Target) && Target / Board->GetCols() == LastRankRow) return true;
	}
	return false;
}

void AMGC_ChessPlayerController::UpdatePromotionHint()
{
	const bool bShouldShow = IsPromotionAvailable();
	if (!IsValid(PromotionHint.Get())) PromotionHint = nullptr;

	if (bShouldShow && !PromotionHint.IsValid())
	{
		const AMGC_ChessBoardActor* Board = GetBoard();
		UWorld* World = GetWorld();
		if (!Board || !World) return;

		// 常驻提示：棋盘中心上方（RiseSpeed=0 不上浮），显隐随选择状态，金色弱于横幅
		PromotionHint = AMGC_FloatingTextActor::SpawnFloatingText(World,
			Board->GetActorLocation() + FVector(0.f, 0.f, Board->SquareSize * 1.15f),
			FText::FromString(TEXT("PROMOTE: 1=Q 2=R 3=B 4=N")),
			FLinearColor(1.0f, 0.82f, 0.25f), 600.f, 0.f, 10.f);
	}
	else if (!bShouldShow && PromotionHint.IsValid())
	{
		PromotionHint->Destroy();
		PromotionHint = nullptr;
	}
}

void AMGC_ChessPlayerController::HandleBoardStateChangedLocal()
{
	UpdatePromotionHint();
}

int32 AMGC_ChessPlayerController::TraceSquareUnderCursor() const
{
	UWorld* World = GetWorld();
	if (!World) return INDEX_NONE;

	FHitResult Hit;
	const bool bHit = GetHitResultUnderCursor(ECC_Visibility, false, Hit);
	if (!bHit) return INDEX_NONE;

	AMGC_ChessBoardActor* Board = GetBoard();
	if (!Board) return INDEX_NONE;

	// 命中棋盘根/子组件：统一用命中位置换算
	return Board->GetIndexFromWorldLocation(Hit.ImpactPoint);
}

int32 AMGC_ChessPlayerController::ResolveBoardPlayerIndex() const
{
	const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!PS || !PS->IsSeated()) return INDEX_NONE;
	// 席位 0=白方 1=黑方；其余席位（扩展布局）不支持
	return PS->SeatIndex <= 1 ? PS->SeatIndex : INDEX_NONE;
}

bool AMGC_ChessPlayerController::Server_TableClick_Validate(int32 SquareIndex)
{
	return true;
}

void AMGC_ChessPlayerController::Server_TableClick_Implementation(int32 SquareIndex)
{
	AMGC_ChessBoardActor* Board = GetBoard();
	if (!Board) return;

	const int32 PlayerIndex = ResolveBoardPlayerIndex();
	Board->ServerTryMove(PlayerIndex, SquareIndex);
}

bool AMGC_ChessPlayerController::Server_TableClickWithPromotion_Validate(int32 SquareIndex, EMGC_ChessRank Promotion)
{
	// 仅接受四种升变等级（其余视为非法 RPC，直接掐断连接级验证）
	return Promotion == EMGC_ChessRank::Queen || Promotion == EMGC_ChessRank::Rook ||
		Promotion == EMGC_ChessRank::Bishop || Promotion == EMGC_ChessRank::Knight;
}

void AMGC_ChessPlayerController::Server_TableClickWithPromotion_Implementation(int32 SquareIndex, EMGC_ChessRank Promotion)
{
	AMGC_ChessBoardActor* Board = GetBoard();
	if (!Board) return;

	const int32 PlayerIndex = ResolveBoardPlayerIndex();
	Board->ServerTryMove(PlayerIndex, SquareIndex, Promotion);
}
