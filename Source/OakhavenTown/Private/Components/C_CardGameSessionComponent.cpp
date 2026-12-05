// Copyright @Cooker Dev

#include "Components/C_CardGameSessionComponent.h"

#include "Actors/C_CardGameTableActor.h"
#include "Actors/GASPCharacter.h"
#include "Animation/AnimMontage.h"
#include "Camera/C_CardTableCameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "ExampleInteraction/CB_InteractionPromptCoordinatorComponent.h"
#include "Framework/C_PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "MovementMode.h"
#include "MovementSet/GASPMoverComponent.h"
#include "MoverSimulationTypes.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "TimerManager.h"
#include "Types/CB_GameplayTags.h"
#include "UI/C_CardGameWidget.h"

#define LOCTEXT_NAMESPACE "OakhavenCardGameSession"

namespace
{
	static const FName GOakhavenCardGameBlockingSourceName(TEXT("OakhavenCardGameSession"));

	static void SetPawnSeatedPhysicsAndMover(APawn* Pawn, AC_CardGameTableActor* Table, bool bSeated)
	{
		if (!IsValid(Pawn)) return;

		if (UNI_HeldItemVisualComponent* HeldVisual = Pawn->FindComponentByClass<UNI_HeldItemVisualComponent>())
		{
			if (Pawn->HasAuthority()) HeldVisual->SetHeldItemVisualSuppressedAuthoritative(FName(TEXT("CardTableSit")), bSeated);
			else HeldVisual->SetHeldItemVisualSuppressed(FName(TEXT("CardTableSit")), bSeated);
		}

		if (IsValid(Table))
		{
			if (bSeated) Pawn->MoveIgnoreActorAdd(Table);
			else Pawn->MoveIgnoreActorRemove(Table);

			if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Pawn->GetRootComponent()))
			{
				RootPrim->IgnoreActorWhenMoving(Table, bSeated);
			}
		}

		// 入座期间关闭胶囊碰撞并将 GASP Mover 切至 NullMode，彻底阻止 FindTeleportSpot 与地面扫描把玩家顶飞至椅背上方 1.5m
		if (UCapsuleComponent* Capsule = Pawn->FindComponentByClass<UCapsuleComponent>())
		{
			Capsule->SetCollisionEnabled(bSeated ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
		}

		if (AGASPCharacter* GASPChar = Cast<AGASPCharacter>(Pawn))
		{
			if (UGASPMoverComponent* MoverComp = GASPChar->GetMoverComponent())
			{
				MoverComp->QueueNextMode(bSeated ? UNullMovementMode::NullModeName : DefaultModeNames::Walking, true);
			}
		}

		if (ACharacter* Char = Cast<ACharacter>(Pawn))
		{
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				if (bSeated)
				{
					MoveComp->StopMovementImmediately();
					MoveComp->DisableMovement();
				}
				else if (MoveComp->MovementMode == MOVE_None)
				{
					MoveComp->SetMovementMode(MOVE_Walking);
				}
			}
		}
	}
}

UC_CardGameSessionComponent::UC_CardGameSessionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);

	CardGameWidgetClass = TSoftClassPtr<UC_CardGameWidget>(
		FSoftObjectPath(TEXT("/Game/0_Cooker/OakhavenTown/UI/WBP_C_CardGameWidget.WBP_C_CardGameWidget_C")));
}

void UC_CardGameSessionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetComponentTickEnabled(false);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FirstPersonHideTimerHandle);
		World->GetTimerManager().ClearTimer(ExitUnhidePawnTimerHandle);
		World->GetTimerManager().ClearTimer(TableCameraActivateTimerHandle);
	}
	UnbindServerMotionDelegates();
	UnbindLocalMotionDelegates();

	if (GetOwner() && GetOwner()->HasAuthority() && ServerSeatedTable.IsValid())
	{
		AC_CardGameTableActor* Table = ServerSeatedTable.Get();
		APlayerController* PC = Cast<APlayerController>(GetOwner());
		RestorePawnStandingOnServer(Table, ServerSeatIndex);
		if (IsValid(Table)) Table->TryLeaveTable(PC);
		ServerSeatedTable.Reset();
	}

	if (bLocalSessionActive)
	{
		ExitLocalTableSession();
	}
	else
	{
		ApplyLocalFirstPersonMeshHidden(false);
	}

	Super::EndPlay(EndPlayReason);
}

void UC_CardGameSessionComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bLocalSessionActive)
	{
		SetComponentTickEnabled(false);
		return;
	}

	LocalSessionElapsed += DeltaTime;
	SyncLocalFirstPersonPawnVisibility();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	// 无论键盘焦点停留在卡牌 HUD、3D 视口还是外部测试输入注入，[Esc] 均 100% 触发平滑起身离桌
	if (LocalSessionElapsed >= 0.15f && PC->WasInputKeyJustPressed(EKeys::Escape))
	{
		RequestLeaveCurrentTable();
	}
}

bool UC_CardGameSessionComponent::IsCardTableCameraOrUIActive() const
{
	return bLocalTableCameraActivated || IsValid(ActiveCardWidget);
}

bool UC_CardGameSessionComponent::WasRecentlyLeft(double GraceSeconds) const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return false;
	return (World->GetRealTimeSeconds() - LastCardTableLeaveRealTime) <= GraceSeconds;
}

void UC_CardGameSessionComponent::ServerEnterTableFromInteract(AC_CardGameTableActor* Table)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->HasAuthority() || !IsValid(Table)) return;

	if (ServerSeatedTable.Get() == Table)
	{
		const int32 ExistingSeat = FMath::Max(0, Table->GetSeatIndexForActor(PC));
		ServerSeatIndex = ExistingSeat;
		Client_EnterTableSession(Table, ExistingSeat);
		return;
	}

	if (ServerSeatedTable.IsValid() && ServerSeatedTable.Get() != Table)
	{
		AC_CardGameTableActor* OldTable = ServerSeatedTable.Get();
		RestorePawnStandingOnServer(OldTable, ServerSeatIndex);
		OldTable->TryLeaveTable(PC);
		ServerSeatedTable.Reset();
	}

	FText FailReason;
	if (!Table->TrySeatPlayer(PC, FailReason))
	{
		Client_ShowTableNotice(FailReason);
		return;
	}

	ServerSeatedTable = Table;
	ServerSeatIndex = FMath::Max(0, Table->GetSeatIndexForActor(PC));
	SnapPawnToSeatOnServer(Table, ServerSeatIndex);
	Client_EnterTableSession(Table, ServerSeatIndex);
}

void UC_CardGameSessionComponent::RequestLeaveCurrentTable()
{
	if (!bLocalSessionActive && !LocalSeatedTable.IsValid()) return;
	ExitLocalTableSession();
	Server_RequestLeaveTable();
}

void UC_CardGameSessionComponent::RequestSelectGameType(EC_CardGameType NewGameType)
{
	Server_SelectGameType(NewGameType);
}

void UC_CardGameSessionComponent::RequestSelectBlackjackOpponent(int32 TargetSeatIndex)
{
	Server_SelectBlackjackOpponent(TargetSeatIndex);
}

void UC_CardGameSessionComponent::RequestPlaceBet(int32 BetAmount)
{
	if (BetAmount <= 0) return;
	Server_PlaceBet(BetAmount);
}

void UC_CardGameSessionComponent::RequestHit()
{
	Server_Hit();
}

void UC_CardGameSessionComponent::RequestStand()
{
	Server_Stand();
}

void UC_CardGameSessionComponent::RequestDoubleDown()
{
	Server_DoubleDown();
}

void UC_CardGameSessionComponent::RequestPrepareNextRound()
{
	Server_PrepareNextRound();
}

void UC_CardGameSessionComponent::RequestStartDDZMatch(int32 BaseStake)
{
	if (BaseStake <= 0) return;
	Server_StartDDZMatch(BaseStake);
}

void UC_CardGameSessionComponent::RequestDDZBid(int32 BidScore)
{
	Server_DDZBid(BidScore);
}

void UC_CardGameSessionComponent::RequestDDZPlayCards(const TArray<int32>& CardIds)
{
	Server_DDZPlayCards(CardIds);
}

void UC_CardGameSessionComponent::RequestDDZPass()
{
	Server_DDZPass();
}

void UC_CardGameSessionComponent::ToggleTableCameraFocus()
{
	if (IsValid(LocalTableCamera)) LocalTableCamera->CycleFocusTarget();
}

void UC_CardGameSessionComponent::SetTableCameraFocusTarget(EC_CardCameraFocusTarget Target)
{
	if (IsValid(LocalTableCamera)) LocalTableCamera->SetFocusTarget(Target);
}

EC_CardCameraFocusTarget UC_CardGameSessionComponent::GetTableCameraFocusTarget() const
{
	return IsValid(LocalTableCamera) ? LocalTableCamera->GetFocusTarget() : EC_CardCameraFocusTarget::TableSurface;
}

bool UC_CardGameSessionComponent::IsFocusingOpponentCamera() const
{
	return IsValid(LocalTableCamera) && LocalTableCamera->IsFocusingOpponent();
}

// ── Server RPC 实现 ──

bool UC_CardGameSessionComponent::Server_RequestSitAtTable_Validate(AC_CardGameTableActor* Table) { return IsValid(Table); }
void UC_CardGameSessionComponent::Server_RequestSitAtTable_Implementation(AC_CardGameTableActor* Table) { ServerEnterTableFromInteract(Table); }

bool UC_CardGameSessionComponent::Server_RequestLeaveTable_Validate() { return true; }
void UC_CardGameSessionComponent::Server_RequestLeaveTable_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->HasAuthority()) return;

	if (AC_CardGameTableActor* Table = ServerSeatedTable.Get())
	{
		RestorePawnStandingOnServer(Table, ServerSeatIndex);
		Table->TryLeaveTable(PC);
	}
	ServerSeatedTable.Reset();
	ServerSeatIndex = 0;
	Client_ExitTableSession();
}

bool UC_CardGameSessionComponent::Server_SelectGameType_Validate(EC_CardGameType NewGameType) { return true; }
void UC_CardGameSessionComponent::Server_SelectGameType_Implementation(EC_CardGameType NewGameType)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerSelectGameType(PC, NewGameType, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_SelectBlackjackOpponent_Validate(int32 TargetSeatIndex) { return TargetSeatIndex >= 0 && TargetSeatIndex < AC_CardGameTableActor::MaxSeats; }
void UC_CardGameSessionComponent::Server_SelectBlackjackOpponent_Implementation(int32 TargetSeatIndex)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerSelectBlackjackOpponentSeat(PC, TargetSeatIndex, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_PlaceBet_Validate(int32 BetAmount) { return BetAmount > 0 && BetAmount <= 100000; }
void UC_CardGameSessionComponent::Server_PlaceBet_Implementation(int32 BetAmount)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerPlaceBetAndDeal(PC, BetAmount, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_Hit_Validate() { return true; }
void UC_CardGameSessionComponent::Server_Hit_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;
	Table->PlayerHit(PC->GetPawn());
}

bool UC_CardGameSessionComponent::Server_Stand_Validate() { return true; }
void UC_CardGameSessionComponent::Server_Stand_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;
	Table->PlayerStand(PC->GetPawn());
}

bool UC_CardGameSessionComponent::Server_DoubleDown_Validate() { return true; }
void UC_CardGameSessionComponent::Server_DoubleDown_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->PlayerDoubleDown(PC, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_PrepareNextRound_Validate() { return true; }
void UC_CardGameSessionComponent::Server_PrepareNextRound_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerPrepareNextRound(PC, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_StartDDZMatch_Validate(int32 BaseStake) { return BaseStake > 0 && BaseStake <= 100000; }
void UC_CardGameSessionComponent::Server_StartDDZMatch_Implementation(int32 BaseStake)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerStartDDZMatch(PC, BaseStake, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_DDZBid_Validate(int32 BidScore) { return BidScore >= 0 && BidScore <= 3; }
void UC_CardGameSessionComponent::Server_DDZBid_Implementation(int32 BidScore)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerDDZBid(PC, BidScore, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_DDZPlayCards_Validate(const TArray<int32>& CardIds) { return CardIds.Num() <= 20; }
void UC_CardGameSessionComponent::Server_DDZPlayCards_Implementation(const TArray<int32>& CardIds)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerDDZPlayCards(PC, CardIds, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

bool UC_CardGameSessionComponent::Server_DDZPass_Validate() { return true; }
void UC_CardGameSessionComponent::Server_DDZPass_Implementation()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = ServerSeatedTable.Get();
	if (!IsValid(PC) || !IsValid(Table)) return;

	FText FailReason;
	if (!Table->ServerDDZPass(PC, FailReason) && !FailReason.IsEmpty())
	{
		Client_ShowTableNotice(FailReason);
	}
}

// ── Client RPC 实现 ──

void UC_CardGameSessionComponent::Client_EnterTableSession_Implementation(AC_CardGameTableActor* Table, int32 AssignedSeatIndex)
{
	EnterLocalTableSession(Table, AssignedSeatIndex);
}

void UC_CardGameSessionComponent::Client_ExitTableSession_Implementation()
{
	ExitLocalTableSession();
}

void UC_CardGameSessionComponent::Client_ShowTableNotice_Implementation(const FText& NoticeText)
{
	if (IsValid(ActiveCardWidget))
	{
		ActiveCardWidget->ShowTransientNotice(NoticeText);
		return;
	}

	if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(GetOwner()))
	{
		BridgePC->ReceiveBridgeInfoMessage(NoticeText);
	}
}

void UC_CardGameSessionComponent::Client_SyncPrivateDDZHand_Implementation(const FC_DDZPrivateHandSnapshot& Snapshot)
{
	LocalPrivateDDZHand = Snapshot;
	OnPrivateDDZHandUpdated.Broadcast(LocalPrivateDDZHand);
}

// ── 本地会话与物理坐姿 ──

void UC_CardGameSessionComponent::UnbindLocalMotionDelegates()
{
	if (UCB_InteractionMotionComponent* BoundComp = BoundLocalMotionComponent.Get(); IsValid(BoundComp))
	{
		if (LocalFurnitureTransitionHandle.IsValid()) BoundComp->OnFurnitureTransitionFinished.Remove(LocalFurnitureTransitionHandle);
		if (LocalFurnitureCanceledHandle.IsValid()) BoundComp->OnFurnitureTransitionCanceled.Remove(LocalFurnitureCanceledHandle);
	}
	LocalFurnitureTransitionHandle.Reset();
	LocalFurnitureCanceledHandle.Reset();
	BoundLocalMotionComponent.Reset();
}

void UC_CardGameSessionComponent::UnbindServerMotionDelegates()
{
	if (UCB_InteractionMotionComponent* BoundComp = BoundServerMotionComponent.Get(); IsValid(BoundComp))
	{
		if (ServerFurnitureCanceledHandle.IsValid()) BoundComp->OnFurnitureTransitionCanceled.Remove(ServerFurnitureCanceledHandle);
	}
	ServerFurnitureCanceledHandle.Reset();
	BoundServerMotionComponent.Reset();
}

void UC_CardGameSessionComponent::EnterLocalTableSession(AC_CardGameTableActor* Table, int32 AssignedSeatIndex)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController() || !IsValid(Table)) return;

	if (bLocalSessionActive && LocalSeatedTable.Get() == Table) return;
	if (bLocalSessionActive) ExitLocalTableSession();

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ExitUnhidePawnTimerHandle);
	ApplyLocalFirstPersonMeshHidden(false);

	LocalSeatedTable = Table;
	LocalSeatIndex = FMath::Clamp(AssignedSeatIndex, 0, AC_CardGameTableActor::MaxSeats - 1);
	LocalPrivateDDZHand = FC_DDZPrivateHandSnapshot();
	bLocalSessionActive = true;
	bLocalTableCameraActivated = false;
	bFirstPersonPawnHideArmed = false;
	LocalSessionElapsed = 0.0f;
	SetComponentTickEnabled(true);
	Table->SetLocalSeatedViewActive(true);

	APawn* LocalPawn = PC->GetPawn();
	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(LocalPawn))
	{
		// 彻底废除冰面滑移与跳过过渡段：阶段 1 真实 GASP 步行走到椅侧 EntryAnchor（支持 WASD/Esc 优雅取消），
		// 阶段 2 从 GASP 原版站→坐过渡段（SitEnterRight/Left/Default）第 0 帧开始完整播放并同步曲线落座，坐稳后再 Cubic 平滑推镜！
		if (!MotionComp->IsInFurnitureMode())
		{
			int32 EntrySideSign = 0;
			FCB_FurnitureTransitionParams SitParams;
			SitParams.EntryTransform = Table->ResolveBestSeatEntryWithSide(LocalSeatIndex, LocalPawn, EntrySideSign);
			SitParams.SeatTransform = Table->GetSeatWorldTransform(LocalSeatIndex);
			SitParams.ApproachDuration = 2.2f;
			SitParams.SettleDuration = (EntrySideSign != 0) ? 1.38f : 1.26f;
			SitParams.FurnitureActor = Table;
			SitParams.TransitionMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
				TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_SitChair.AM_C_Interact_SitChair")));
			SitParams.TransitionMontageStartSection = (EntrySideSign > 0)
				? FName(TEXT("SitEnterRight"))
				: ((EntrySideSign < 0) ? FName(TEXT("SitEnterLeft")) : NAME_None);
			SitParams.TransitionMontageBlendIn = 0.20f;
			SitParams.GlideCurveMode = ECB_FurnitureGlideMode::ChairStepInSit;
			SitParams.HeldItemSuppressReason = TEXT("CardTableSit");
			SitParams.LockReason = TEXT("CardTableSit");
			SitParams.bSyncControlRotation = false;
			SitParams.bPlayTransitionMontage = true;
			MotionComp->BeginSmoothFurnitureEnter(SitParams);
		}

		// 等待角色自然走到位并完整播完站→坐动画坐稳椅面后再切入牌桌镜头与 UI，绝不提前硬切
		if (MotionComp->GetLockMode() == ECB_MotionLockMode::FurnitureSeated)
		{
			ActivateLocalTableCameraAndWidget();
		}
		else
		{
			UnbindLocalMotionDelegates();
			BoundLocalMotionComponent = MotionComp;
			LocalFurnitureTransitionHandle = MotionComp->OnFurnitureTransitionFinished.AddUObject(
				this, &UC_CardGameSessionComponent::HandleLocalFurnitureTransitionFinished);
			LocalFurnitureCanceledHandle = MotionComp->OnFurnitureTransitionCanceled.AddUObject(
				this, &UC_CardGameSessionComponent::HandleLocalFurnitureTransitionCanceled);

			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(TableCameraActivateTimerHandle);
				World->GetTimerManager().SetTimer(
					TableCameraActivateTimerHandle,
					this,
					&UC_CardGameSessionComponent::ActivateLocalTableCameraAndWidget,
					4.8f,
					false);
			}
		}
		return;
	}

	// 无 UCB_InteractionMotionComponent 时的保底兼容路径（如自动化测试裸 Pawn）
	if (IsValid(LocalPawn))
	{
		SetPawnSeatedPhysicsAndMover(LocalPawn, Table, true);
		const FTransform SeatTx = Table->GetSeatWorldTransform(LocalSeatIndex);
		const FRotator SeatRot(0.0f, SeatTx.GetRotation().Rotator().Yaw, 0.0f);
		LocalPawn->TeleportTo(SeatTx.GetLocation(), SeatRot, false, true);
	}
	Table->SyncSeatedVisualPostures();
	ActivateLocalTableCameraAndWidget();
}

void UC_CardGameSessionComponent::HandleLocalFurnitureTransitionFinished(bool bEntered, FName LockReason)
{
	(void)LockReason;
	if (!bEntered || !bLocalSessionActive) return;
	ActivateLocalTableCameraAndWidget();
}

void UC_CardGameSessionComponent::HandleLocalFurnitureTransitionCanceled(FName LockReason)
{
	if (LockReason != TEXT("CardTableSit") || !bLocalSessionActive) return;
	RequestLeaveCurrentTable();
}

void UC_CardGameSessionComponent::HandleServerFurnitureTransitionCanceled(FName LockReason)
{
	if (LockReason != TEXT("CardTableSit")) return;
	UnbindServerMotionDelegates();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->HasAuthority()) return;

	if (AC_CardGameTableActor* Table = ServerSeatedTable.Get())
	{
		Table->TryLeaveTable(PC);
	}
	ServerSeatedTable.Reset();
	ServerSeatIndex = 0;
	bHasSavedPreSitTransform = false;
	Client_ExitTableSession();
}

void UC_CardGameSessionComponent::ActivateLocalTableCameraAndWidget()
{
	if (!bLocalSessionActive || bLocalTableCameraActivated) return;

	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TableCameraActivateTimerHandle);
	UnbindLocalMotionDelegates();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* Table = LocalSeatedTable.Get();
	if (!IsValid(PC) || !PC->IsLocalController() || !IsValid(Table)) return;

	bLocalTableCameraActivated = true;
	ApplyLocalSeatedInputAndSuppression(true);
	Table->SyncSeatedVisualPostures();

	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.Owner = PC->GetPawn() ? static_cast<AActor*>(PC->GetPawn()) : static_cast<AActor*>(PC);
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		LocalTableCamera = World->SpawnActor<AC_CardTableCameraActor>(
			AC_CardTableCameraActor::StaticClass(),
			Table->GetSeatCameraEyeWorldTransform(LocalSeatIndex),
			SpawnParams);
		if (IsValid(LocalTableCamera))
		{
			LocalTableCamera->ConfigureForTableSeat(Table, LocalSeatIndex);
			LocalTableCamera->ActivateForPlayer(PC, 0.50f);
		}
	}

	// 立即布防近距防穿头监测：镜头在 0.50s Cubic 推进中一旦进入头部 78cm 内立即平滑隐藏本机角色，零穿头帧！
	ApplyLocalFirstPersonMeshHidden(true);

	TSubclassOf<UC_CardGameWidget> WidgetClass = CardGameWidgetClass.LoadSynchronous();
	if (IsValid(WidgetClass))
	{
		ActiveCardWidget = CreateWidget<UC_CardGameWidget>(PC, WidgetClass);
		if (IsValid(ActiveCardWidget))
		{
			ActiveCardWidget->BindSessionAndTable(this, Table);
			ActiveCardWidget->AddToViewport(60);
			// 将已创建的卡牌面板注册为阻塞 UI 焦点控件，确保 Slate 键盘焦点与 [Esc] 离桌快捷键 100% 生效
			if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
			{
				CookerPC->SetExternalBlockingUIInputActive(GOakhavenCardGameBlockingSourceName, true, ActiveCardWidget);
			}
			ActiveCardWidget->SetKeyboardFocus();
		}
	}
	else
	{
		UE_LOG(LogOakhavenTown, Warning, TEXT("[CardGame] WBP_C_CardGameWidget could not be loaded: %s"), *CardGameWidgetClass.ToString());
	}
}

void UC_CardGameSessionComponent::ExitLocalTableSession()
{
	if (!bLocalSessionActive && !IsValid(ActiveCardWidget) && !IsValid(LocalTableCamera) && !LocalSeatedTable.IsValid()) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	AC_CardGameTableActor* PrevTable = LocalSeatedTable.Get();
	const int32 PrevSeatIdx = LocalSeatIndex;
	const bool bHadTableCamera = bLocalTableCameraActivated || IsValid(LocalTableCamera);

	if (UWorld* World = GetWorld())
	{
		LastCardTableLeaveRealTime = World->GetRealTimeSeconds();
		World->GetTimerManager().ClearTimer(TableCameraActivateTimerHandle);
		World->GetTimerManager().ClearTimer(FirstPersonHideTimerHandle);
		World->GetTimerManager().ClearTimer(ExitUnhidePawnTimerHandle);
	}
	SetComponentTickEnabled(false);
	bFirstPersonPawnHideArmed = false;
	LocalSessionElapsed = 0.0f;
	UnbindLocalMotionDelegates();

	if (IsValid(ActiveCardWidget))
	{
		ActiveCardWidget->UnbindSessionAndTable();
		ActiveCardWidget->RemoveFromParent();
		ActiveCardWidget = nullptr;
	}

	if (IsValid(PrevTable))
	{
		PrevTable->SetLocalSeatedViewActive(false);
		if (IsValid(PC))
		{
			APawn* LocalPawn = PC->GetPawn();
			// 若角色挂载 UCB_InteractionMotionComponent，碰撞与 Mover 恢复交由平滑起身过渡结束时精准执行（避免起身中途被椅面顶飞）
			if (IsValid(LocalPawn) && !IsValid(UCB_InteractionMotionComponent::ResolveForActor(LocalPawn)))
			{
				SetPawnSeatedPhysicsAndMover(LocalPawn, PrevTable, false);
			}
		}
	}
	LocalSeatedTable.Reset();
	LocalSeatIndex = 0;
	LocalPrivateDDZHand = FC_DDZPrivateHandSnapshot();
	bLocalTableCameraActivated = false;

	if (bHadTableCamera)
	{
		if (IsValid(PC) && PC->IsLocalController())
		{
			if (IsValid(PrevTable))
			{
				const FRotator SeatFaceRot = PrevTable->GetSeatWorldTransform(PrevSeatIdx).GetRotation().Rotator();
				// 略偏侧后 3/4 视角平滑拉回，确保玩家清晰观看角色完整播完 GASP 起身步出木椅动画，不垂直俯拍头顶
				PC->SetControlRotation(FRotator(-16.0f, SeatFaceRot.Yaw + 18.0f, 0.0f));
			}
			if (APawn* Pawn = PC->GetPawn())
			{
				PC->SetViewTargetWithBlend(Pawn, 0.45f, VTBlend_Cubic, 2.0f, true);
			}
		}

		if (IsValid(LocalTableCamera))
		{
			LocalTableCamera->SetLifeSpan(0.60f);
			LocalTableCamera = nullptr;
		}

		// 镜头平滑拉离头部后再显现角色（~0.15s），避免起身拉镜首帧穿过脑后，随后完整展示自然起身站稳！
		if (UWorld* World = GetWorld(); IsValid(World) && LocallyCameraHiddenPawn.IsValid())
		{
			World->GetTimerManager().SetTimer(
				ExitUnhidePawnTimerHandle,
				this,
				&UC_CardGameSessionComponent::RestoreLocalPawnVisibleAfterExit,
				0.15f,
				false);
		}
		else
		{
			ApplyLocalFirstPersonMeshHidden(false);
		}
	}
	else
	{
		ApplyLocalFirstPersonMeshHidden(false);
		if (IsValid(LocalTableCamera))
		{
			LocalTableCamera->Destroy();
			LocalTableCamera = nullptr;
		}
	}

	bLocalSessionActive = false;
	ApplyLocalSeatedInputAndSuppression(false);
}

void UC_CardGameSessionComponent::ApplyLocalSeatedInputAndSuppression(bool bSeated)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (bSeated && !bAppliedMoveIgnoreLock)
	{
		PC->SetIgnoreMoveInput(true);
		PC->SetIgnoreLookInput(true);
		bAppliedMoveIgnoreLock = true;
	}
	else if (!bSeated && bAppliedMoveIgnoreLock)
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
		bAppliedMoveIgnoreLock = false;
	}

	if (UCB_InteractionPromptCoordinatorComponent* PromptCoord = PC->FindComponentByClass<UCB_InteractionPromptCoordinatorComponent>())
	{
		PromptCoord->SetSuppressionByTag(CookerBridgeTags::Interaction_Suppression_Dialogue, bSeated);
	}

	if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
	{
		CookerPC->SetExternalBlockingUIInputActive(GOakhavenCardGameBlockingSourceName, bSeated);
		CookerPC->SetGameplayHUDHiddenByModal(bSeated || CookerPC->IsAnyBlockingUIOpen());
	}
}

void UC_CardGameSessionComponent::ApplyLocalFirstPersonMeshHidden(bool bHideForFirstPerson)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FirstPersonHideTimerHandle);
		World->GetTimerManager().ClearTimer(ExitUnhidePawnTimerHandle);
	}

	if (bHideForFirstPerson)
	{
		// 立即开启近距防穿头监测：镜头平滑推进过程中贴近头部 <78cm 时自动隐身，彻底杜绝穿脑后帧
		ApplyLocalCameraPawnHideNow();
	}
	else
	{
		bFirstPersonPawnHideArmed = false;
		if (AActor* PrevHidden = LocallyCameraHiddenPawn.Get())
		{
			PC->HiddenActors.Remove(PrevHidden);
		}
		if (APawn* CurPawn = PC->GetPawn())
		{
			PC->HiddenActors.Remove(CurPawn);
		}
		LocallyCameraHiddenPawn.Reset();
	}
}

void UC_CardGameSessionComponent::ApplyLocalCameraPawnHideNow()
{
	if (!bLocalSessionActive) return;
	bFirstPersonPawnHideArmed = true;
	SyncLocalFirstPersonPawnVisibility();
}

void UC_CardGameSessionComponent::RestoreLocalPawnVisibleAfterExit()
{
	if (bLocalSessionActive && bLocalTableCameraActivated) return;
	ApplyLocalFirstPersonMeshHidden(false);
}

void UC_CardGameSessionComponent::SyncLocalFirstPersonPawnVisibility()
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	APawn* Pawn = PC->GetPawn();
	bool bShouldHide = false;
	// 仅在真正处于本机第一人称牌桌镜头（含 Cubic 推镜过程）且相机贴近角色头部（< 78cm）时隐藏自身防穿头；
	// 一旦切换至外部特写相机/旁观相机/调试镜头或拉远视角，立刻自动恢复角色可见！
	if (bLocalSessionActive
		&& bFirstPersonPawnHideArmed
		&& IsValid(Pawn)
		&& IsValid(LocalTableCamera)
		&& PC->GetViewTarget() == LocalTableCamera.Get())
	{
		if (const APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			const FVector CamLoc = CamMgr->GetCameraLocation();
			const FVector PawnHeadApprox = Pawn->GetActorLocation() + FVector(0.0f, 0.0f, 44.0f);
			bShouldHide = FVector::DistSquared(CamLoc, PawnHeadApprox) < FMath::Square(78.0f);
		}
		else
		{
			bShouldHide = true;
		}
	}

	if (bShouldHide)
	{
		PC->HiddenActors.AddUnique(Pawn);
		LocallyCameraHiddenPawn = Pawn;
		return;
	}

	if (AActor* PrevHidden = LocallyCameraHiddenPawn.Get())
	{
		PC->HiddenActors.Remove(PrevHidden);
	}
	if (IsValid(Pawn))
	{
		PC->HiddenActors.Remove(Pawn);
	}
	LocallyCameraHiddenPawn.Reset();
}

void UC_CardGameSessionComponent::SnapPawnToSeatOnServer(AC_CardGameTableActor* Table, int32 SeatIndex)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->HasAuthority() || !IsValid(Table)) return;

	APawn* Pawn = PC->GetPawn();
	if (!IsValid(Pawn)) return;

	SavedPreSitTransform = Pawn->GetActorTransform();
	bHasSavedPreSitTransform = true;

	int32 EntrySideSign = 0;
	const FTransform EntryTx = Table->ResolveBestSeatEntryWithSide(SeatIndex, Pawn, EntrySideSign);
	const FTransform SeatTx = Table->GetSeatWorldTransform(SeatIndex);

	// 统一两段式自然步行入座状态机：阶段 1 真实 GASP 迈步至 EntryAnchor -> 阶段 2 从 GASP 原版站→坐过渡段第 0 帧起播并匹配曲线落稳，自动衔接 SitLoop！
	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Pawn))
	{
		UnbindServerMotionDelegates();
		BoundServerMotionComponent = MotionComp;
		ServerFurnitureCanceledHandle = MotionComp->OnFurnitureTransitionCanceled.AddUObject(
			this, &UC_CardGameSessionComponent::HandleServerFurnitureTransitionCanceled);

		FCB_FurnitureTransitionParams SitParams;
		SitParams.EntryTransform = EntryTx;
		SitParams.SeatTransform = SeatTx;
		SitParams.ApproachDuration = 2.2f;
		SitParams.SettleDuration = (EntrySideSign != 0) ? 1.38f : 1.26f;
		SitParams.FurnitureActor = Table;
		SitParams.TransitionMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
			TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_SitChair.AM_C_Interact_SitChair")));
		SitParams.TransitionMontageStartSection = (EntrySideSign > 0)
			? FName(TEXT("SitEnterRight"))
			: ((EntrySideSign < 0) ? FName(TEXT("SitEnterLeft")) : NAME_None);
		SitParams.TransitionMontageBlendIn = 0.20f;
		SitParams.GlideCurveMode = ECB_FurnitureGlideMode::ChairStepInSit;
		SitParams.HeldItemSuppressReason = TEXT("CardTableSit");
		SitParams.LockReason = TEXT("CardTableSit");
		SitParams.bSyncControlRotation = false;
		SitParams.bPlayTransitionMontage = true;
		MotionComp->BeginSmoothFurnitureEnter(SitParams);
		return;
	}

	SetPawnSeatedPhysicsAndMover(Pawn, Table, true);
	const FRotator SeatRot(0.0f, SeatTx.GetRotation().Rotator().Yaw, 0.0f);
	Pawn->TeleportTo(SeatTx.GetLocation(), SeatRot, false, true);
}

void UC_CardGameSessionComponent::RestorePawnStandingOnServer(AC_CardGameTableActor* Table, int32 SeatIndex)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!IsValid(PC) || !PC->HasAuthority()) return;
	UnbindServerMotionDelegates();

	APawn* Pawn = PC->GetPawn();
	if (!IsValid(Pawn)) return;

	// 起身目标优先使用椅前侧安全 EntryAnchor（就近顺滑起身离开椅子，绝不飞越房间瞬移）
	FTransform TargetExitTx = IsValid(Table)
		? Table->ResolveBestSeatEntryWorldTransform(SeatIndex, Pawn)
		: (bHasSavedPreSitTransform ? SavedPreSitTransform : Pawn->GetActorTransform());
	bHasSavedPreSitTransform = false;

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Pawn))
	{
		// 若角色仍在阶段 1 自然步行接近椅子（尚未落座），直接取消步行并保持原地站立自由行走，绝不播起身动画！
		if (MotionComp->IsWalkingApproachActive())
		{
			MotionComp->ForceUnlockAll(TEXT("CardTableWalkCanceled"));
			return;
		}
		if (!MotionComp->IsInFurnitureMode()) return;

		// 已落座或正在落座：完整播完 GASP AM_C_Interact_StandUp（1.53s）并按两段式起立步出曲线站稳到 EntryAnchor，完成后无缝恢复自由行走！
		FCB_FurnitureTransitionParams StandParams;
		StandParams.EntryTransform = TargetExitTx;
		StandParams.SeatTransform = Pawn->GetActorTransform();
		StandParams.ApproachDuration = 0.0f;
		StandParams.SettleDuration = 1.48f;
		StandParams.FurnitureActor = Table;
		StandParams.TransitionMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
			TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_StandUp.AM_C_Interact_StandUp")));
		StandParams.StopMontageOnExit = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
			TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_SitChair.AM_C_Interact_SitChair")));
		StandParams.TransitionMontageBlendIn = 0.18f;
		StandParams.GlideCurveMode = ECB_FurnitureGlideMode::ChairStandStepOut;
		StandParams.HeldItemSuppressReason = TEXT("CardTableSit");
		StandParams.LockReason = TEXT("CardTableStand");
		StandParams.bSyncControlRotation = false;
		StandParams.bPlayTransitionMontage = true;
		MotionComp->BeginSmoothFurnitureExit(StandParams);
		return;
	}

	FVector SafeLoc = TargetExitTx.GetLocation();
	const FRotator SafeRot = FRotator(0.0f, TargetExitTx.GetRotation().Rotator().Yaw, 0.0f);
	if (UWorld* World = GetWorld())
	{
		World->FindTeleportSpot(Pawn, SafeLoc, SafeRot);
	}

	SetPawnSeatedPhysicsAndMover(Pawn, Table, false);
	Pawn->TeleportTo(SafeLoc, SafeRot, false, true);
	PC->SetControlRotation(SafeRot);
}

#undef LOCTEXT_NAMESPACE
