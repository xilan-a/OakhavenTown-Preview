// Copyright @Cooker Dev

#include "Actors/MGC_JPPlayerController.h"

#include "Solvers/MGC_InputLibrary.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_TablePawn.h"
#include "Actors/MGC_PlayingCardActor.h"
#include "Actors/MGC_JPPlayerState.h"
#include "Actors/MGC_JPTable.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

void AMGC_JPPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput) return;

	// 桌面视角上下文：主键点击选牌 + 滚轮缩放 + 右键拖拽环绕视角
	TableContext = UMGC_InputLibrary::BuildTableContext(this, IA_Zoom, IA_Primary, IA_Look, IA_Orbit);
	const AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn());
	if (!TablePawn || TablePawn->bAllowZoom)
	{
		EnhancedInput->BindAction(IA_Zoom, ETriggerEvent::Triggered, this, &AMGC_JPPlayerController::OnZoom);
	}
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandlePrimaryStarted);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Completed, this, &AMGC_JPPlayerController::OnPrimaryReleased);
	EnhancedInput->BindAction(IA_Primary, ETriggerEvent::Canceled, this, &AMGC_JPPlayerController::OnPrimaryReleased);
	if (!TablePawn || TablePawn->bAllowOrbit)
	{
		EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_JPPlayerController::OnLook);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Started, this, &AMGC_JPPlayerController::OnOrbitStarted);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Completed, this, &AMGC_JPPlayerController::OnOrbitStopped);
		EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Canceled, this, &AMGC_JPPlayerController::OnOrbitStopped);
	}

	// 牌类上下文：出牌/弃牌/商店购买 + 提前进入下一关（N / Enter / 手柄 Y）
	TObjectPtr<UInputAction> UnusedHit, UnusedStand, UnusedDouble;
	InputContext = UMGC_InputLibrary::BuildCardContext(this, IA_Play, IA_Pass,
		UnusedHit, UnusedStand, UnusedDouble, IA_ShopBuy1, IA_ShopBuy2, IA_ShopBuy3);
	IA_NextRound = NewObject<UInputAction>(this, NAME_None);
	IA_NextRound->ValueType = EInputActionValueType::Boolean;
	InputContext->MapKey(IA_NextRound, EKeys::N);
	InputContext->MapKey(IA_NextRound, EKeys::Enter);
	InputContext->MapKey(IA_NextRound, EKeys::Gamepad_FaceButton_Top);

	EnhancedInput->BindAction(IA_Play, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandlePlaySelected);
	EnhancedInput->BindAction(IA_Pass, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandleDiscardSelected);
	EnhancedInput->BindAction(IA_ShopBuy1, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandleShopBuy1);
	EnhancedInput->BindAction(IA_ShopBuy2, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandleShopBuy2);
	EnhancedInput->BindAction(IA_ShopBuy3, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandleShopBuy3);
	EnhancedInput->BindAction(IA_NextRound, ETriggerEvent::Started, this, &AMGC_JPPlayerController::HandleNextRound);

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

void AMGC_JPPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bTableDelegateBound)
	{
		if (AMGC_JPTable* Table = GetTable())
		{
			Table->OnStateChanged.RemoveDynamic(this, &AMGC_JPPlayerController::HandleTableStateChanged);
		}
		bTableDelegateBound = false;
	}
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(TableContext, this);
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, this);
	Super::EndPlay(EndPlayReason);
}

void AMGC_JPPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// BUG-6 订阅：Table 是晚到复制 Actor（客户端 BeginPlay 时未必存在）→ 就绪后幂等补挂
	if (!bTableDelegateBound)
	{
		if (AMGC_JPTable* Table = GetTable())
		{
			Table->OnStateChanged.AddDynamic(this, &AMGC_JPPlayerController::HandleTableStateChanged);
			bTableDelegateBound = true;
		}
	}
}

void AMGC_JPPlayerController::HandleTableStateChanged()
{
	const AMGC_JPTable* Table = GetTable();
	// BUG-6：跨盲注/跨阶段残留选中必须清空——整副重洗重发后新抽到的同 id 牌会带旧选中态，
	// 玩家一按出牌键就把未打算出的牌打出去（白耗 1 次出牌机会）
	if (Table &&
		(Table->RepPhase == EMGC_JPPhase::PlayingBlind || Table->RepPhase == EMGC_JPPhase::Shop))
	{
		ClearSelection();
	}
}

AMGC_JPTable* AMGC_JPPlayerController::GetTable() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AMGC_JPTable> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AMGC_JPPlayerController::HandlePrimaryStarted()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->NotifyPrimaryStarted();
	}
	HandleTableClick();
}

void AMGC_JPPlayerController::OnPrimaryReleased()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->NotifyPrimaryStopped();
	}
}

void AMGC_JPPlayerController::OnZoom(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddZoomInput(Value.GetMagnitude());
	}
}

void AMGC_JPPlayerController::OnLook(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddLookInput(Value.Get<FVector2D>());
	}
}

void AMGC_JPPlayerController::OnOrbitStarted()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(true);
	}
}

void AMGC_JPPlayerController::OnOrbitStopped()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(false);
	}
}

void AMGC_JPPlayerController::HandleTableClick()
{
	UWorld* World = GetWorld();
	AMGC_JPTable* Table = GetTable();
	if (!World || !Table) return;

	FHitResult Hit;
	if (!GetHitResultUnderCursor(ECC_Visibility, false, Hit)) return;

	const AMGC_PlayingCardActor* Card = Cast<AMGC_PlayingCardActor>(Hit.GetActor());
	if (!Card) return;

	// 非标准牌面（无卡牌 id）先查商品货架：命中商品卡 → 按槽位购买
	//（HandleShopBuy 自动附带本地所见货品身份快照，服务端校验一致才成交，防下标前移竞态）
	if (Card->GetCardId() == INDEX_NONE)
	{
		const int32 OfferSlot = Table->FindLocalOfferSlot(Card);
		if (OfferSlot != INDEX_NONE)
		{
			HandleShopBuy(OfferSlot);
		}
		return;
	}

	// 仅本机手牌可选中
	const AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	if (!PS || !PS->HandIds.Contains(Card->GetCardId())) return;

	ToggleLocalSelection(Card->GetCardId());
}

void AMGC_JPPlayerController::ToggleLocalSelection(int32 CardId)
{
	AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	AMGC_JPTable* Table = GetTable();
	if (!PS || !Table) return;

	if (PS->SelectedIds.Contains(CardId))
	{
		PS->SelectedIds.Remove(CardId);
	}
	else
	{
		if (PS->SelectedIds.Num() >= 5)
		{
			return; // 出牌上限 5 张：超出后忽略新选中
		}
		PS->SelectedIds.Add(CardId);
	}

	if (AMGC_PlayingCardActor* Card = Table->FindLocalCard(CardId))
	{
		Card->SetSelected(PS->SelectedIds.Contains(CardId));
	}
}

void AMGC_JPPlayerController::ClearSelection()
{
	AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	AMGC_JPTable* Table = GetTable();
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

void AMGC_JPPlayerController::HandlePlaySelected()
{
	AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	if (PS && PS->SelectedIds.Num() > 0)
	{
		Server_JPPlay(PS->SelectedIds);
		ClearSelection(); // 服务端裁决后视觉重建；本地先清选中
	}
}

void AMGC_JPPlayerController::HandleDiscardSelected()
{
	AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	if (PS && PS->SelectedIds.Num() > 0)
	{
		Server_JPDiscard(PS->SelectedIds);
		ClearSelection(); // 服务端裁决后视觉重建；本地先清选中
	}
}

void AMGC_JPPlayerController::HandleShopBuy(int32 OfferIndex)
{
	// BUG-2：请求附带货品身份快照（本地所见货架），服务端校验 OfferIndex 处一致才成交；
	// 身份不符时服务端拒绝，本地选择与货架不受损
	const AMGC_JPPlayerState* PS = Cast<AMGC_JPPlayerState>(PlayerState);
	if (!PS || !PS->ShopOffers.IsValidIndex(OfferIndex)) return;
	Server_JPShopBuy(OfferIndex, PS->ShopOffers[OfferIndex]);
}

void AMGC_JPPlayerController::HandleShopBuy1()
{
	HandleShopBuy(0);
}

void AMGC_JPPlayerController::HandleShopBuy2()
{
	HandleShopBuy(1);
}

void AMGC_JPPlayerController::HandleShopBuy3()
{
	HandleShopBuy(2);
}

void AMGC_JPPlayerController::HandleNextRound()
{
	const AMGC_JPTable* Table = GetTable();
	if (Table && Table->RepPhase == EMGC_JPPhase::Shop)
	{
		Server_JPNextRound();
	}
}

int32 AMGC_JPPlayerController::ResolvePlayerIndex() const
{
	const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!PS || !PS->IsSeated()) return INDEX_NONE;
	return PS->SeatIndex;
}

bool AMGC_JPPlayerController::Server_JPPlay_Validate(const TArray<int32>& CardIds)
{
	return true;
}

void AMGC_JPPlayerController::Server_JPPlay_Implementation(const TArray<int32>& CardIds)
{
	if (AMGC_JPTable* Table = GetTable())
	{
		Table->HandlePlay(ResolvePlayerIndex(), CardIds);
	}
}

bool AMGC_JPPlayerController::Server_JPDiscard_Validate(const TArray<int32>& CardIds)
{
	return true;
}

void AMGC_JPPlayerController::Server_JPDiscard_Implementation(const TArray<int32>& CardIds)
{
	if (AMGC_JPTable* Table = GetTable())
	{
		Table->HandleDiscard(ResolvePlayerIndex(), CardIds);
	}
}

bool AMGC_JPPlayerController::Server_JPShopBuy_Validate(int32 OfferIndex, const FMGC_JPShopItem& ExpectedItem)
{
	return true;
}

void AMGC_JPPlayerController::Server_JPShopBuy_Implementation(int32 OfferIndex, const FMGC_JPShopItem& ExpectedItem)
{
	if (AMGC_JPTable* Table = GetTable())
	{
		Table->HandleShopBuy(ResolvePlayerIndex(), OfferIndex, ExpectedItem);
	}
}

bool AMGC_JPPlayerController::Server_JPNextRound_Validate()
{
	return true;
}

void AMGC_JPPlayerController::Server_JPNextRound_Implementation()
{
	if (AMGC_JPTable* Table = GetTable())
	{
		Table->HandleShopReady(ResolvePlayerIndex());
	}
}
