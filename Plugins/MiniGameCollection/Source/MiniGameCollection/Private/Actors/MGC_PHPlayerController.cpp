// Copyright @Cooker Dev

#include "Actors/MGC_PHPlayerController.h"

#include "Actors/MGC_HUD.h"
#include "Actors/MGC_PHCharacter.h"
#include "Actors/MGC_PHGameMode.h"
#include "Actors/MGC_PHGameState.h"
#include "Actors/MGC_PHPlayerState.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

void AMGC_PHPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsLocalController() || !PlayerCameraManager) return;

	const AMGC_PHGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AMGC_PHGameState>() : nullptr;
	const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();

	// 躲藏期猎人黑屏（不许偷看变身过程）；AMGC_HUD 存在时由 HUD 先画全屏纯黑底再绘倒计时指引，避免 CameraFade 盖住 HUD
	const bool bBlackout = GameState && PS &&
		PS->TeamId == 1 && GameState->GetPHPhase() == EMGC_PHPhase::Hiding;
	const bool bHudDrawsBlackout = GetHUD<AMGC_HUD>() != nullptr;
	PlayerCameraManager->SetManualCameraFade((bBlackout && !bHudDrawsBlackout) ? 1.f : 0.f, FLinearColor::Black, false);

	// 受击/击杀反馈（打磨波，本地轮询复制血量——零新增复制通道）
	PollHealthFeedback();
}

void AMGC_PHPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsLocalController() && PlayerCameraManager) PlayerCameraManager->StopCameraFade();
	Super::EndPlay(EndPlayReason);
}

// ---------------- 服务端 RPC ----------------

void AMGC_PHPlayerController::Server_PHFire_Implementation()
{
	if (AMGC_PHGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_PHGameMode>() : nullptr)
	{
		const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
		if (PS && PS->SeatIndex != INDEX_NONE)
		{
			GameMode->SubmitFire(PS->SeatIndex);
		}
	}
}

bool AMGC_PHPlayerController::Server_PHFire_Validate()
{
	return true;
}

void AMGC_PHPlayerController::Server_PHMorph_Implementation(AActor* TargetProp)
{
	if (AMGC_PHGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_PHGameMode>() : nullptr)
	{
		const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
		if (PS && PS->SeatIndex != INDEX_NONE)
		{
			GameMode->SubmitMorph(PS->SeatIndex, TargetProp);
		}
	}
}

bool AMGC_PHPlayerController::Server_PHMorph_Validate(AActor* TargetProp)
{
	return TargetProp != nullptr;
}

void AMGC_PHPlayerController::Server_PHSetPropLocked_Implementation(bool bLocked)
{
	if (AMGC_PHGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_PHGameMode>() : nullptr)
	{
		const AMGC_PHPlayerState* PS = GetPlayerState<AMGC_PHPlayerState>();
		if (PS && PS->SeatIndex != INDEX_NONE)
		{
			GameMode->SubmitPropLocked(PS->SeatIndex, bLocked);
		}
	}
}

bool AMGC_PHPlayerController::Server_PHSetPropLocked_Validate(bool bLocked)
{
	return true;
}

// ---------------- 客户端回执 ----------------

void AMGC_PHPlayerController::Client_PHMorphRejected_Implementation()
{
	// 控制台/日志留痕（引擎 ClientMessage 在客户端输出到视口控制台）
	ClientMessage(TEXT("TOO FAR"));

	// 本地头顶提示（实际可见反馈，1s 后自隐）
	if (AMGC_PHCharacter* PHCharacter = Cast<AMGC_PHCharacter>(GetPawn()))
	{
		PHCharacter->ShowMorphHint();
	}
}

// ---------------- 受击/击杀反馈（本地轮询复制血量，零新增复制通道） ----------------

void AMGC_PHPlayerController::PollHealthFeedback()
{
	UWorld* World = GetWorld();
	const AMGC_PHGameState* GameState = World ? World->GetGameState<AMGC_PHGameState>() : nullptr;
	if (!GameState) return;

	for (APlayerState* BasePS : GameState->PlayerArray)
	{
		const AMGC_PHPlayerState* PS = Cast<AMGC_PHPlayerState>(BasePS);
		if (!PS || PS->TeamId != 0)
		{
			// 仅伪装者：受击/击杀反馈（猎人误射自罚走本机预测 MISS 字，不在此重复出）
			continue;
		}

		FPHHealthSnapshot& Snap = HealthSnapshots.FindOrAdd(PS);
		if (!Snap.bValid)
		{
			Snap.Hp = PS->GetHp();
			Snap.MaxHp = PS->GetMaxHp();
			Snap.bAlive = PS->IsAlive();
			Snap.bValid = true;
			continue;
		}

		const float NewHp = PS->GetHp();
		const float NewMaxHp = PS->GetMaxHp();
		const bool bNowAlive = PS->IsAlive();

		// 阵亡（存活→否）：其位置红大字 "CAUGHT!"（各端各自本地生成 → 全场可见；
		// Pawn 已销毁的场合无从定位则跳过）。致死一击不再另出 "-N"/HP 条，避免三点叠字
		if (Snap.bAlive && !bNowAlive)
		{
			if (const APawn* VictimPawn = PS->GetPawn())
			{
				AMGC_FloatingTextActor::SpawnFloatingText(
					World,
					VictimPawn->GetActorLocation() + FVector(0.f, 0.f, 150.f),
					FText::AsCultureInvariant(TEXT("CAUGHT!")),
					FLinearColor(0.95f, 0.25f, 0.25f), // 警示红
					2.f,
					30.f,
					16.f);
			}
		}
		else if (NewHp < Snap.Hp - KINDA_SMALL_NUMBER)
		{
			// 受击：头顶红 "-N"；变身换血量上限（MaxHp 同步变化）按比例折算 HP，不算受击伤害字
			const bool bMorphRescaled = FMath::Abs(NewMaxHp - Snap.MaxHp) > KINDA_SMALL_NUMBER;
			if (const APawn* VictimPawn = PS->GetPawn())
			{
				const FVector HeadLoc = VictimPawn->GetActorLocation() +
					FVector(0.f, 0.f, VictimPawn->GetSimpleCollisionHalfHeight() + 40.f);

				if (!bMorphRescaled)
				{
					AMGC_FloatingTextActor::SpawnFloatingText(
						World,
						HeadLoc,
						FText::AsCultureInvariant(FString::Printf(TEXT("-%d"), FMath::RoundToInt(Snap.Hp - NewHp))),
						FLinearColor(0.95f, 0.25f, 0.25f), // 警示红
						1.1f,
						60.f,
						8.f);
				}

				// 血条字（打磨波）：白 "HP cur/max" 1.5s，比 -N 高一档避免同点叠字
				AMGC_FloatingTextActor::SpawnFloatingText(
					World,
					HeadLoc + FVector(0.f, 0.f, 30.f),
					FText::AsCultureInvariant(FString::Printf(TEXT("HP %d/%d"),
						FMath::RoundToInt(NewHp), FMath::RoundToInt(NewMaxHp))),
					FLinearColor::White,
					1.5f,
					60.f,
					8.f);
			}
		}

		Snap.Hp = NewHp;
		Snap.MaxHp = NewMaxHp;
		Snap.bAlive = bNowAlive;
	}
}
