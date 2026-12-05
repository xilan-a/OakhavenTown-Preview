// Copyright @Cooker Dev

#include "Actors/MGC_ShooterPlayerController.h"

#include "Actors/MGC_ShooterGameMode.h"
#include "Actors/MGC_ShooterGameState.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Solvers/MGC_InputLibrary.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Pawn.h"
#include "InputAction.h"
#include "InputMappingContext.h"

void AMGC_ShooterPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* Enhanced = Cast<UEnhancedInputComponent>(InputComponent);
	if (!Enhanced || !IsLocalController()) return;

	LoadoutContext = NewObject<UInputMappingContext>(this);
	LoadoutActions.Reset();

	struct FWeaponHotKey
	{
		FKey Key;
		FName WeaponId;
	};
	static const FWeaponHotKey HotKeys[6] = {
		{ EKeys::One, TEXT("pistol") },
		{ EKeys::Two, TEXT("rifle") },
		{ EKeys::Three, TEXT("lmg") },
		{ EKeys::Four, TEXT("shotgun") },
		{ EKeys::Five, TEXT("sniper") },
		{ EKeys::Six, TEXT("rpg") }
	};

	for (const FWeaponHotKey& Entry : HotKeys)
	{
		UInputAction* Action = NewObject<UInputAction>(this);
		Action->ValueType = EInputActionValueType::Boolean;
		LoadoutActions.Add(Action);
		LoadoutContext->MapKey(Action, Entry.Key);
		const FName TargetWeapon = Entry.WeaponId;
		Enhanced->BindActionValueLambda(Action, ETriggerEvent::Started, [this, TargetWeapon](const FInputActionValue&)
		{
			const AMGC_ShooterGameState* ShooterGS = GetWorld() ? GetWorld()->GetGameState<AMGC_ShooterGameState>() : nullptr;
			if (!ShooterGS || ShooterGS->GetShooterPhase() == EMGC_ShooterPhase::Loadout)
			{
				SelectWeapon(TargetWeapon);
			}
		});
	}

	UMGC_InputLibrary::AddContextToLocalPlayer(LoadoutContext, this, 1);
}

void AMGC_ShooterPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (LoadoutContext)
	{
		UMGC_InputLibrary::RemoveContextFromLocalPlayer(LoadoutContext, this);
	}
	Super::EndPlay(EndPlayReason);
}

void AMGC_ShooterPlayerController::Server_Fire_Implementation(const FMGC_ShooterFireCommand& Command)
{
	if (AMGC_ShooterGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_ShooterGameMode>() : nullptr)
	{
		GameMode->SubmitFireCommand(this, Command);
	}
}

bool AMGC_ShooterPlayerController::Server_Fire_Validate(const FMGC_ShooterFireCommand& Command)
{
	return !Command.Aim.ContainsNaN();
}

void AMGC_ShooterPlayerController::Server_FireKeepalive_Implementation(const FMGC_ShooterFireCommand& Command)
{
	Server_Fire_Implementation(Command);
}

bool AMGC_ShooterPlayerController::Server_FireKeepalive_Validate(const FMGC_ShooterFireCommand& Command)
{
	return !Command.Aim.ContainsNaN();
}

void AMGC_ShooterPlayerController::Server_Reload_Implementation()
{
	if (AMGC_ShooterGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_ShooterGameMode>() : nullptr)
	{
		GameMode->SubmitReload(this);
	}
}

bool AMGC_ShooterPlayerController::Server_Reload_Validate()
{
	return true;
}

void AMGC_ShooterPlayerController::Server_SelectWeapon_Implementation(FName WeaponId)
{
	if (AMGC_ShooterGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_ShooterGameMode>() : nullptr)
	{
		GameMode->SubmitSelectWeapon(this, WeaponId);
	}
}

bool AMGC_ShooterPlayerController::Server_SelectWeapon_Validate(FName WeaponId)
{
	return !WeaponId.IsNone();
}

void AMGC_ShooterPlayerController::Server_SetAds_Implementation(bool bNewAds)
{
	if (AMGC_ShooterGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_ShooterGameMode>() : nullptr)
	{
		GameMode->SubmitAdsState(this, bNewAds);
	}
}

bool AMGC_ShooterPlayerController::Server_SetAds_Validate(bool bNewAds)
{
	return true;
}

// ---------------- 命中反馈（本地漂浮文字表现；全部 ASCII 短句） ----------------

void AMGC_ShooterPlayerController::Client_HitConfirm_Implementation(const FMGC_ShooterDamageFeedback& Feedback)
{
	// 致命一击（HpAfter<=0）由 Client_TookDamage 的 ELIMINATED 接管，避免同屏双字
	if (Feedback.HpAfter <= 0.f || !GetWorld()) return;

	// 准星方向命中点（服务器裁决的真实弹着点回传）：金 "HIT -X"
	AMGC_FloatingTextActor::SpawnFloatingText(
		GetWorld(),
		Feedback.HitLocation,
		FText::AsCultureInvariant(FString::Printf(TEXT("HIT -%d"), FMath::RoundToInt(Feedback.Damage))),
		FLinearColor(1.0f, 0.82f, 0.25f),
		0.9f,
		80.f,
		8.f);
}

void AMGC_ShooterPlayerController::Client_TookDamage_Implementation(const FMGC_ShooterDamageFeedback& Feedback)
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (Feedback.bKilled)
	{
		// 击杀：受害者位置 "ELIMINATED" 红大字
		// （本机为受害者用自己 Pawn 的实时位置；攻击者/其他收听方用服务器弹着点 ≈ 受害者位置）
		FVector Location = Feedback.HitLocation;
		const AMGC_PlayerStateBase* MyPS = Cast<AMGC_PlayerStateBase>(PlayerState);
		if (MyPS && MyPS->SeatIndex == Feedback.VictimSeat)
		{
			if (const APawn* MyPawn = GetPawn())
			{
				Location = MyPawn->GetActorLocation();
			}
		}
		AMGC_FloatingTextActor::SpawnFloatingText(
			World,
			Location + FVector(0.f, 0.f, 90.f),
			NSLOCTEXT("MGC", "ShooterEliminated", "ELIMINATED"),
			FLinearColor(0.95f, 0.25f, 0.25f),
			2.f,
			30.f,
			16.f);
		return;
	}

	// 普通受击：自己头顶红字 "-X HP"
	if (const APawn* MyPawn = GetPawn())
	{
		const float HeadUp = MyPawn->GetSimpleCollisionHalfHeight() + 40.f;
		AMGC_FloatingTextActor::SpawnFloatingText(
			World,
			MyPawn->GetActorLocation() + FVector(0.f, 0.f, HeadUp),
			FText::AsCultureInvariant(FString::Printf(TEXT("-%d HP"), FMath::RoundToInt(Feedback.Damage))),
			FLinearColor(0.95f, 0.25f, 0.25f),
			1.1f,
			60.f,
			8.f);
	}
}
