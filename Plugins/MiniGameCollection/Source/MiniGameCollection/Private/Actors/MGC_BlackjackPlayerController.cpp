// Copyright @Cooker Dev

#include "Actors/MGC_BlackjackPlayerController.h"

#include "Solvers/MGC_InputLibrary.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_TablePawn.h"
#include "Actors/MGC_BlackjackTable.h"
#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"

void AMGC_BlackjackPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput) return;

	// 桌面视角上下文（BUG-4）：滚轮缩放 + 右键环绕驱动 TablePawn（主键占位不绑定，21点无点击拾取）
	TableContext = UMGC_InputLibrary::BuildTableContext(this, IA_Zoom, IA_Primary, IA_Look, IA_Orbit);
	EnhancedInput->BindAction(IA_Zoom, ETriggerEvent::Triggered, this, &AMGC_BlackjackPlayerController::HandleZoom);
	EnhancedInput->BindAction(IA_Look, ETriggerEvent::Triggered, this, &AMGC_BlackjackPlayerController::HandleLook);
	EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleOrbitStarted);
	EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Completed, this, &AMGC_BlackjackPlayerController::HandleOrbitStopped);
	EnhancedInput->BindAction(IA_Orbit, ETriggerEvent::Canceled, this, &AMGC_BlackjackPlayerController::HandleOrbitStopped);

	// 牌类上下文：要牌/停牌/双倍/下注档（Play/Pass 为独立未绑定占位——
	// 修复 BUG-3：旧写法把 IA_Hit 同时当 Play/Pass 占位，B 键（Stand+Pass 同键）一次按下连发要牌+停牌）
	InputContext = UMGC_InputLibrary::BuildCardContext(this,
		IA_Play, IA_Pass, IA_Hit, IA_Stand, IA_Double, IA_Bet1, IA_Bet2, IA_Bet3);

	EnhancedInput->BindAction(IA_Hit, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleHit);
	EnhancedInput->BindAction(IA_Stand, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleStand);
	EnhancedInput->BindAction(IA_Double, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleDouble);
	EnhancedInput->BindAction(IA_Bet1, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleBet1);
	EnhancedInput->BindAction(IA_Bet2, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleBet2);
	EnhancedInput->BindAction(IA_Bet3, ETriggerEvent::Started, this, &AMGC_BlackjackPlayerController::HandleBet3);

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

void AMGC_BlackjackPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(TableContext, this);
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, this);
	Super::EndPlay(EndPlayReason);
}

AMGC_BlackjackTable* AMGC_BlackjackPlayerController::GetTable() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AMGC_BlackjackTable> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AMGC_BlackjackPlayerController::HandleHit()
{
	Server_BJHit();
}

void AMGC_BlackjackPlayerController::HandleStand()
{
	Server_BJStand();
}

void AMGC_BlackjackPlayerController::HandleDouble()
{
	Server_BJDouble();
}

void AMGC_BlackjackPlayerController::HandleBet(int32 Tier)
{
	Server_BJBet(FMath::Clamp(Tier, 0, 2));
}

void AMGC_BlackjackPlayerController::HandleBet1()
{
	HandleBet(0);
}

void AMGC_BlackjackPlayerController::HandleBet2()
{
	HandleBet(1);
}

void AMGC_BlackjackPlayerController::HandleBet3()
{
	HandleBet(2);
}

void AMGC_BlackjackPlayerController::HandleZoom(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddZoomInput(Value.GetMagnitude());
	}
}

void AMGC_BlackjackPlayerController::HandleLook(const FInputActionValue& Value)
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->AddLookInput(Value.Get<FVector2D>());
	}
}

void AMGC_BlackjackPlayerController::HandleOrbitStarted()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(true);
	}
}

void AMGC_BlackjackPlayerController::HandleOrbitStopped()
{
	if (AMGC_TablePawn* TablePawn = Cast<AMGC_TablePawn>(GetPawn()))
	{
		TablePawn->SetOrbitHeld(false);
	}
}

int32 AMGC_BlackjackPlayerController::ResolvePlayerIndex() const
{
	const AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!PS || !PS->IsSeated()) return INDEX_NONE;
	return PS->SeatIndex;
}

bool AMGC_BlackjackPlayerController::Server_BJHit_Validate()
{
	return true;
}

void AMGC_BlackjackPlayerController::Server_BJHit_Implementation()
{
	if (AMGC_BlackjackTable* Table = GetTable())
	{
		Table->HandleHit(ResolvePlayerIndex());
	}
}

bool AMGC_BlackjackPlayerController::Server_BJStand_Validate()
{
	return true;
}

void AMGC_BlackjackPlayerController::Server_BJStand_Implementation()
{
	if (AMGC_BlackjackTable* Table = GetTable())
	{
		Table->HandleStand(ResolvePlayerIndex());
	}
}

bool AMGC_BlackjackPlayerController::Server_BJDouble_Validate()
{
	return true;
}

void AMGC_BlackjackPlayerController::Server_BJDouble_Implementation()
{
	if (AMGC_BlackjackTable* Table = GetTable())
	{
		Table->HandleDouble(ResolvePlayerIndex());
	}
}

bool AMGC_BlackjackPlayerController::Server_BJBet_Validate(int32 Tier)
{
	return true;
}

void AMGC_BlackjackPlayerController::Server_BJBet_Implementation(int32 Tier)
{
	if (AMGC_BlackjackTable* Table = GetTable())
	{
		Table->HandleBet(ResolvePlayerIndex(), Tier);
	}
}
