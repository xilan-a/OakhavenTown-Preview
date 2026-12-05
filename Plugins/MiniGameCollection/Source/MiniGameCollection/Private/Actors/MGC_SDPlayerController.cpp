// Copyright @Cooker Dev

#include "Actors/MGC_SDPlayerController.h"

#include "Actors/MGC_FloatingTextActor.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Actors/MGC_SDCharacter.h"
#include "Actors/MGC_SDGameMode.h"
#include "Actors/MGC_SDGameState.h"
#include "Actors/MGC_SDInteractiveActors.h"
#include "Actors/MGC_SDPlayerState.h"
#include "Camera/PlayerCameraManager.h"
#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"

namespace
{
	UInputAction* MakeSDVoteAction(UObject* Outer)
	{
		UInputAction* Action = NewObject<UInputAction>(Outer, NAME_None);
		Action->ValueType = EInputActionValueType::Boolean;
		return Action;
	}

	/** 本机相机前方定位（镜头前大字演出用；与角色侧同一表现方案） */
	FVector ResolveLocalCameraFrontLocation(const APlayerController& PC, float DistanceCm)
	{
		FVector ViewLocation = FVector::ZeroVector;
		FRotator ViewRotation = FRotator::ZeroRotator;
		PC.GetPlayerViewPoint(ViewLocation, ViewRotation);
		return ViewLocation + ViewRotation.Vector() * DistanceCm;
	}
}

AMGC_SDPlayerController::AMGC_SDPlayerController()
{
	// PC 每 Tick 兜底补订 GS 委托（客户端 GS 晚于 PC 就绪；就绪后仅一次指针判空）
	PrimaryActorTick.bCanEverTick = true;
}

void AMGC_SDPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EnhancedInput) return;

	// 自建投票小上下文（照 UMGC_InputLibrary 内部做法：NewObject IA/IMC + MapKey）
	InputContext = NewObject<UInputMappingContext>(this, NAME_None);

	IA_Vote0 = MakeSDVoteAction(this);
	IA_Vote1 = MakeSDVoteAction(this);
	IA_Vote2 = MakeSDVoteAction(this);
	IA_Vote3 = MakeSDVoteAction(this);
	IA_Vote4 = MakeSDVoteAction(this);
	IA_Vote5 = MakeSDVoteAction(this);
	IA_Vote6 = MakeSDVoteAction(this);
	IA_Vote7 = MakeSDVoteAction(this);
	IA_VoteSkip = MakeSDVoteAction(this);

	InputContext->MapKey(IA_Vote0, EKeys::One);
	InputContext->MapKey(IA_Vote1, EKeys::Two);
	InputContext->MapKey(IA_Vote2, EKeys::Three);
	InputContext->MapKey(IA_Vote3, EKeys::Four);
	InputContext->MapKey(IA_Vote4, EKeys::Five);
	InputContext->MapKey(IA_Vote5, EKeys::Six);
	InputContext->MapKey(IA_Vote6, EKeys::Seven);
	InputContext->MapKey(IA_Vote7, EKeys::Eight);
	InputContext->MapKey(IA_VoteSkip, EKeys::P);

	EnhancedInput->BindAction(IA_Vote0, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat0);
	EnhancedInput->BindAction(IA_Vote1, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat1);
	EnhancedInput->BindAction(IA_Vote2, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat2);
	EnhancedInput->BindAction(IA_Vote3, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat3);
	EnhancedInput->BindAction(IA_Vote4, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat4);
	EnhancedInput->BindAction(IA_Vote5, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat5);
	EnhancedInput->BindAction(IA_Vote6, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat6);
	EnhancedInput->BindAction(IA_Vote7, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSeat7);
	EnhancedInput->BindAction(IA_VoteSkip, ETriggerEvent::Started, this, &AMGC_SDPlayerController::HandleVoteSkip);

	if (IsLocalController())
	{
		UMGC_InputLibrary::AddContextToLocalPlayer(InputContext, this, 0);
	}
}

void AMGC_SDPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	EnsureGameStateDelegatesBound();
}

void AMGC_SDPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bGameStateDelegatesBound)
	{
		if (UWorld* World = GetWorld())
		{
			if (AMGC_SDGameState* GS = World->GetGameState<AMGC_SDGameState>())
			{
				GS->OnSDPhaseChangedDyn.RemoveAll(this);
				GS->OnSabotageChangedDyn.RemoveAll(this);
			}
		}
		bGameStateDelegatesBound = false;
	}
	if (IsLocalController() && PlayerCameraManager) PlayerCameraManager->StopCameraFade();
	UMGC_InputLibrary::RemoveContextFromLocalPlayer(InputContext, this);
	Super::EndPlay(EndPlayReason);
}

// ---------------- 本机阶段/破坏演出（纯本地） ----------------

void AMGC_SDPlayerController::EnsureGameStateDelegatesBound()
{
	if (bGameStateDelegatesBound) return;
	UWorld* World = GetWorld();
	AMGC_SDGameState* GS = World ? World->GetGameState<AMGC_SDGameState>() : nullptr;
	if (!GS) return;
	GS->OnSDPhaseChangedDyn.AddUniqueDynamic(this, &AMGC_SDPlayerController::HandleSDPhaseChanged);
	GS->OnSabotageChangedDyn.AddUniqueDynamic(this, &AMGC_SDPlayerController::HandleSabotageChanged);
	bGameStateDelegatesBound = true;

	// 晚绑时序补齐：绑定时破坏可能已在进行（重连/晚就绪）
	HandleSabotageChanged(GS->IsSabotageActive());
}

void AMGC_SDPlayerController::HandleSDPhaseChanged(EMGC_SDPhase NewPhase)
{
	// 镜头前大字为本地演出：专用服务器无观察者直接跳过
	if (!IsLocalController()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	switch (NewPhase)
	{
	case EMGC_SDPhase::Meeting:
		AMGC_FloatingTextActor::SpawnFloatingText(
			World, ResolveLocalCameraFrontLocation(*this, 320.f),
			FText::FromString(TEXT("MEETING!")), FLinearColor(0.95f, 0.25f, 0.25f), 2.5f, 0.f, 20.f);
		break;

	case EMGC_SDPhase::Ejection:
	{
		const AMGC_SDGameState* GS = World->GetGameState<AMGC_SDGameState>();
		if (!GS)
		{
			break;
		}
		const int32 EjectedSeat = GS->GetLastEjectedSeat();
		FString Text = (EjectedSeat != INDEX_NONE)
			? FString::Printf(TEXT("P%d EJECTED"), EjectedSeat + 1)
			: FString(TEXT("NO ONE EJECTED"));
		// "(IMPOSTOR)" 仅在开票公布后、且本机合法可知身份时附加（GS 无公开身份通道，见 LocalKnowsEjectedImpostor）
		if (EjectedSeat != INDEX_NONE && GS->AreVotesRevealed() && LocalKnowsEjectedImpostor(GS, EjectedSeat))
		{
			Text += TEXT(" (IMPOSTOR)");
		}
		// 展示时长 = 放逐阶段时长（GS 阶段起止推导；开局瞬间 GetPhaseTimeRemaining 即全时长）
		const float Duration = FMath::Clamp(GS->GetPhaseTimeRemaining(), 1.5f, 4.f);
		AMGC_FloatingTextActor::SpawnFloatingText(
			World, ResolveLocalCameraFrontLocation(*this, 320.f),
			FText::FromString(Text), FLinearColor::White, Duration, 0.f, 18.f);
		break;
	}

	default:
		break;
	}
}

void AMGC_SDPlayerController::HandleSabotageChanged(bool bActive)
{
	if (!IsLocalController() || !PlayerCameraManager) return;
	// UE 5.8 无 SetFade：等价 API 为手动淡变 SetManualCameraFade / StopCameraFade（引擎头 PlayerCameraManager.h）
	if (bActive)
	{
		PlayerCameraManager->SetManualCameraFade(0.35f, FLinearColor(0.85f, 0.06f, 0.06f), false);
	}
	else
	{
		PlayerCameraManager->StopCameraFade();
	}
}

bool AMGC_SDPlayerController::LocalKnowsEjectedImpostor(const AMGC_SDGameState* GS, int32 EjectedSeat) const
{
	const AMGC_SDPlayerState* PS = Cast<AMGC_SDPlayerState>(PlayerState);
	if (!GS || !PS || !PS->IsSeated()) return false;
	if (PS->SeatIndex == EjectedSeat) return PS->SecretRole == EMGC_SDRole::Impostor;
	return PS->SecretRole == EMGC_SDRole::Impostor && PS->KnownImpostorSeats.Contains(EjectedSeat);
}

int32 AMGC_SDPlayerController::ResolveSeat() const
{
	const AMGC_SDPlayerState* PS = Cast<AMGC_SDPlayerState>(PlayerState);
	return (PS && PS->IsSeated()) ? PS->SeatIndex : INDEX_NONE;
}

// ---------------- 投票键处理 ----------------

void AMGC_SDPlayerController::HandleVote(int32 TargetSeat)
{
	Server_SDVote(TargetSeat);
}

void AMGC_SDPlayerController::HandleVoteSeat0() { HandleVote(0); }
void AMGC_SDPlayerController::HandleVoteSeat1() { HandleVote(1); }
void AMGC_SDPlayerController::HandleVoteSeat2() { HandleVote(2); }
void AMGC_SDPlayerController::HandleVoteSeat3() { HandleVote(3); }
void AMGC_SDPlayerController::HandleVoteSeat4() { HandleVote(4); }
void AMGC_SDPlayerController::HandleVoteSeat5() { HandleVote(5); }
void AMGC_SDPlayerController::HandleVoteSeat6() { HandleVote(6); }
void AMGC_SDPlayerController::HandleVoteSeat7() { HandleVote(7); }
void AMGC_SDPlayerController::HandleVoteSkip() { HandleVote(INDEX_NONE); }

// ---------------- 服务端 RPC ----------------

bool AMGC_SDPlayerController::Server_SDTryKill_Validate()
{
	return true;
}

void AMGC_SDPlayerController::Server_SDTryKill_Implementation()
{
	const int32 Seat = ResolveSeat();
	if (Seat == INDEX_NONE) return;

	UWorld* World = GetWorld();
	if (AMGC_SDGameMode* GameMode = World ? Cast<AMGC_SDGameMode>(World->GetAuthGameMode()) : nullptr)
	{
		GameMode->SubmitKill(Seat);
	}
}

bool AMGC_SDPlayerController::Server_SDVote_Validate(int32 TargetSeat)
{
	return true;
}

void AMGC_SDPlayerController::Server_SDVote_Implementation(int32 TargetSeat)
{
	const int32 Seat = ResolveSeat();
	if (Seat == INDEX_NONE) return;

	UWorld* World = GetWorld();
	if (AMGC_SDGameMode* GameMode = World ? Cast<AMGC_SDGameMode>(World->GetAuthGameMode()) : nullptr)
	{
		GameMode->SubmitVote(Seat, TargetSeat);
	}
}

bool AMGC_SDPlayerController::Server_SDSabotage_Validate()
{
	return true;
}

void AMGC_SDPlayerController::Server_SDSabotage_Implementation()
{
	const int32 Seat = ResolveSeat();
	if (Seat == INDEX_NONE) return;

	UWorld* World = GetWorld();
	if (AMGC_SDGameMode* GameMode = World ? Cast<AMGC_SDGameMode>(World->GetAuthGameMode()) : nullptr)
	{
		GameMode->SubmitSabotage(Seat);
	}
}

bool AMGC_SDPlayerController::Server_SDInteractActor_Validate(AActor* TargetActor)
{
	return TargetActor != nullptr;
}

void AMGC_SDPlayerController::Server_SDInteractActor_Implementation(AActor* TargetActor)
{
	const int32 Seat = ResolveSeat();
	if (Seat == INDEX_NONE || !TargetActor) return;

	UWorld* World = GetWorld();
	AMGC_SDGameMode* GameMode = World ? Cast<AMGC_SDGameMode>(World->GetAuthGameMode()) : nullptr;
	const APawn* MyPawn = GetPawn();
	if (!GameMode || !MyPawn) return;
	if (FVector::Dist2D(MyPawn->GetActorLocation(), TargetActor->GetActorLocation()) > 360.f) return;

	if (const AMGC_SDTaskStation* Station = Cast<AMGC_SDTaskStation>(TargetActor))
	{
		GameMode->SubmitTask(Seat, Station->TaskId);
	}
	else if (const AMGC_SDCorpseActor* Corpse = Cast<AMGC_SDCorpseActor>(TargetActor))
	{
		GameMode->SubmitReport(Seat, Corpse->VictimSeat);
	}
	else if (Cast<AMGC_SDEmergencyButton>(TargetActor))
	{
		GameMode->SubmitEmergency(Seat);
	}
	else if (Cast<AMGC_SDReactorStation>(TargetActor))
	{
		GameMode->SubmitReactorFix(Seat);
	}
}
