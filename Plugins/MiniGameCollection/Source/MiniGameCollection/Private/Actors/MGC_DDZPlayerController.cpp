// Copyright @Cooker Dev

#include "Actors/MGC_DDZPlayerController.h"

#include "Solvers/MGC_InputLibrary.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_TablePawn.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_PlayingCardActor.h"
#include "Actors/MGC_DDZPlayerState.h"
#include "Actors/MGC_DDZTable.h"
#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

void AMGC_DDZPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput) return;

	// 桌面视角上下文：主键点击选牌 + 滚轮缩放 + 右键拖拽环绕视角（平滑趋近由 TablePawn 执行体负责）
	TableContext = UMGC_InputLibrary::BuildTableContext(this, IA_Zoom, IA_Primary, IA_Look, IA_Orbit);
	const AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (!TablePawn || TablePawn->bAllowZoom)
	{
		EnhancedInput->BindAction(IA_Zoom, ETriggerEvent::Triggered, this, &AMGC_DDZPlayerController::OnZoom);
	}
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandlePrimaryStarted);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Completed, this, &AMGC_DDZPlayerController::OnPrimaryReleased);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Canceled, this, &AMGC_DDZPlayerController::OnPrimaryReleased);
	if (!TablePawn || TablePawn->bAllowOrbit)
	{
		EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_DDZPlayerController::OnLook);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::OnOrbitStarted);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Completed, this, &AMGC_DDZPlayerController::OnOrbitStopped);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Canceled, this, &AMGC_DDZPlayerController::OnOrbitStopped);
	}

	// 牌类上下文：出牌/过牌/叫分
	TObjectPtr<UInputAction> UnusedHit, UnusedStand, UnusedDouble;
	InputContext = UMGC_InputLibrary::BuildCardContext(this, IA_Play, IA_Pass,
		UnusedHit, UnusedStand, UnusedDouble, IA_Bid1, IA_Bid2, IA_Bid3);
	EnhancedInput->BindAction(IA_Play, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandlePlay);
	EnhancedInput->BindAction(IA_Pass, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandlePass);
	EnhancedInput->BindAction(IA_Bid1, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandleBid1);
	EnhancedInput->BindAction(IA_Bid2, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandleBid2);
	EnhancedInput->BindAction(IA_Bid3, ETriggerEvent::Started, this, &AMGC_DDZPlayerController::HandleBid3);

	if (IsLocalController())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(TableContext, this, 0);
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, this, 1);
		bShowMouseCursor = true;
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
	}
}

void AMGC_DDZPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bBoundTableStateChanged)
	{
		if (AMGC_DDZTable* Table = GetTable())
		{
			Table->OnStateChanged.RemoveDynamic(this, &AMGC_DDZPlayerController::HandleTableStateChanged);
		}
		bBoundTableStateChanged = false;
	}
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(TableContext, this);
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, this);
	Super::EndPlay(EndPlayReason);
}

AMGC_DDZTable* AMGC_DDZPlayerController::GetTable() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AMGC_DDZTable> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AMGC_DDZPlayerController::HandlePrimaryStarted()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->NotifyPrimaryStarted();
	}
	HandleTableClick();
}

void AMGC_DDZPlayerController::OnZoom(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddZoomInput(Value.GetMagnitude());
	}
}

void AMGC_DDZPlayerController::OnLook(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddLookInput(Value.Get<FVector2D>());
	}
}

void AMGC_DDZPlayerController::OnOrbitStarted()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(true);
	}
}

void AMGC_DDZPlayerController::OnOrbitStopped()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(false);
	}
}

void AMGC_DDZPlayerController::OnPrimaryReleased()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->NotifyPrimaryStopped();
	}
}

void AMGC_DDZPlayerController::HandleTableClick()
{
	UWorld* World = GetWorld();
	AMGC_DDZTable* Table = GetTable();
	if (!World || !Table) return;

	FHitResult Hit;
	if (!GetHitResultUnderCursor(ECC_Visibility, false, Hit)) return;

	const AMGC_PlayingCardActor* Card = Cast<AMGC_PlayingCardActor>(Hit.GetActor());
	if (!Card || Card->GetCardId() == INDEX_NONE) return;

	// 仅本机手牌可选中
	const AMGC_DDZPlayerState* PS = Cast<AMGC_DDZPlayerState>(PlayerState);
	if (!PS || !PS->HandIds.Contains(Card->GetCardId())) return;

	ToggleLocalSelection(Card->GetCardId());
}

void AMGC_DDZPlayerController::ToggleLocalSelection(int32 CardId)
{
	AMGC_DDZPlayerState* PS = Cast<AMGC_DDZPlayerState>(PlayerState);
	AMGC_DDZTable* Table = GetTable();
	if (!PS || !Table) return;

	if (PS->SelectedIds.Contains(CardId))
	{
		PS->SelectedIds.Remove(CardId);
	}
	else
	{
		PS->SelectedIds.Add(CardId);
	}

	if (AMGC_PlayingCardActor* Card = Table->FindLocalCard(CardId))
	{
		Card->SetSelected(PS->SelectedIds.Contains(CardId));
	}
}

void AMGC_DDZPlayerController::ClearSelection()
{
	AMGC_DDZPlayerState* PS = Cast<AMGC_DDZPlayerState>(PlayerState);
	AMGC_DDZTable* Table = GetTable();
	if (!PS || !Table) return;

	for (int32 CardId : PS->SelectedIds)
	{
		if (AMGC_PlayingCardActor* Card = Table->FindLocalCard(CardId))
		{
			Card->SetSelected(false);
		}
	}
	PS->SelectedIds.Reset();
}

void AMGC_DDZPlayerController::EnsureTableStateChangedBound()
{
	if (bBoundTableStateChanged) return;
	if (AMGC_DDZTable* Table = GetTable())
	{
		Table->OnStateChanged.AddDynamic(this, &AMGC_DDZPlayerController::HandleTableStateChanged);
		bBoundTableStateChanged = true;
	}
}

void AMGC_DDZPlayerController::HandleTableStateChanged()
{
	// 服务端状态变化即裁决落地（只有成功的服务端动作会推进状态）：
	// 我方在途出牌请求被确认，此刻才清本地选中（原 HandlePlay 抢先清除的时序后移）
	if (bPendingPlayResult)
	{
		bPendingPlayResult = false;
		ClearSelection();
	}
}

void AMGC_DDZPlayerController::Client_DDZRejected_Implementation(const FString& Reason)
{
	bPendingPlayResult = false;

	// 服务端拒绝 = 状态未变：本地选中的牌保持抬起（清选中已后移到成功确认），此处兜底恢复抬起显示
	if (AMGC_DDZPlayerState* PS = Cast<AMGC_DDZPlayerState>(PlayerState))
	{
		if (const AMGC_DDZTable* Table = GetTable())
		{
			for (int32 CardId : PS->SelectedIds)
			{
				if (AMGC_PlayingCardActor* Card = Table->FindLocalCard(CardId))
				{
					Card->SetSelected(true);
				}
			}
		}
	}

	if (!IsLocalController() || Reason.IsEmpty()) return;

	// 红色拒绝提示：锚在本机手牌区上沿（视线焦点）；无席位/无牌桌时回退本机 Pawn 头顶
	UWorld* World = GetWorld();
	if (!World) return;

	FVector Anchor = FVector::ZeroVector;
	bool bHasAnchor = false;
	if (const AMGC_DDZTable* Table = GetTable())
	{
		bHasAnchor = Table->GetLocalHandAnchor(Anchor);
	}
	if (!bHasAnchor)
	{
		if (const APawn* MyPawn = GetPawn())
		{
			Anchor = MyPawn->GetActorLocation() + FVector(0.f, 0.f, 40.f);
			bHasAnchor = true;
		}
	}
	if (bHasAnchor)
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			World, Anchor, FText::FromString(Reason),
			FLinearColor(0.95f, 0.25f, 0.25f), // 警示红
			1.2f, 60.f, 6.f);
	}
}

void AMGC_DDZPlayerController::HandlePlay()
{
	AMGC_DDZPlayerState* PS = Cast<AMGC_DDZPlayerState>(PlayerState);
	if (PS && PS->SelectedIds.Num() > 0)
	{
		EnsureTableStateChangedBound();
		// 选中保留待裁决（服务端权威）：出牌成功（OnStateChanged 确认）此刻才清选中，
		// 失败由 Client_DDZRejected 恢复抬起显示——本地不再抢先清除
		bPendingPlayResult = true;
		Server_DDZPlay(PS->SelectedIds);
	}
}

void AMGC_DDZPlayerController::HandlePass()
{
	if (const AMGC_DDZTable* Table = GetTable())
	{
		if (Table->RepPhase == EMGC_DDZPhase::Bidding)
		{
			Server_DDZBid(0);
			return;
		}
	}
	Server_DDZPass();
}

void AMGC_DDZPlayerController::HandleBid(int32 Score)
{
	if (Score >= 0 && Score <= 3)
	{
		Server_DDZBid(Score);
	}
}

void AMGC_DDZPlayerController::HandleBid1()
{
	HandleBid(1);
}

void AMGC_DDZPlayerController::HandleBid2()
{
	HandleBid(2);
}

void AMGC_DDZPlayerController::HandleBid3()
{
	HandleBid(3);
}

int32 AMGC_DDZPlayerController::ResolvePlayerIndex() const
{
	const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!PS || !PS->IsSeated() || PS->SeatIndex > 2) return INDEX_NONE;
	return PS->SeatIndex;
}

bool AMGC_DDZPlayerController::Server_DDZPlay_Validate(const TArray<int32>& CardIds)
{
	// 廉价检查（BUG-11）：手牌上限 20 张且 id 非负；持牌/牌型重校验留给 Implementation
	return CardIds.Num() <= 20 && !CardIds.ContainsByPredicate([](int32 Id) { return Id < 0; });
}

void AMGC_DDZPlayerController::Server_DDZPlay_Implementation(const TArray<int32>& CardIds)
{
	if (AMGC_DDZTable* Table = GetTable())
	{
		if (!Table->HandlePlay(ResolvePlayerIndex(), CardIds))
		{
			Client_DDZRejected(TEXT("INVALID PLAY")); // 权威拒绝：回执该 PC（ASCII 文案）
		}
	}
}

bool AMGC_DDZPlayerController::Server_DDZPass_Validate()
{
	return true;
}

void AMGC_DDZPlayerController::Server_DDZPass_Implementation()
{
	if (AMGC_DDZTable* Table = GetTable())
	{
		Table->HandlePass(ResolvePlayerIndex());
	}
}

bool AMGC_DDZPlayerController::Server_DDZBid_Validate(int32 Score)
{
	// 廉价检查（BUG-11）：叫分区间 0-3
	return Score >= 0 && Score <= 3;
}

void AMGC_DDZPlayerController::Server_DDZBid_Implementation(int32 Score)
{
	if (AMGC_DDZTable* Table = GetTable())
	{
		if (!Table->HandleBid(ResolvePlayerIndex(), Score))
		{
			Client_DDZRejected(TEXT("INVALID BID")); // 权威拒绝：回执该 PC（ASCII 文案）
		}
	}
}
