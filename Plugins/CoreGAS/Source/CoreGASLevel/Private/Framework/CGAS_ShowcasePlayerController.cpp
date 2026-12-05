// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Framework/CGAS_ShowcasePlayerController.h"
#include "InputCoreTypes.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "DrawDebugHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"

#include "Framework/CGAS_ShowcaseCharacter.h"
#include "Actors/CGAS_ShowcaseDummy.h"
#include "Actors/CGAS_ShowcaseConsole.h"
#include "UI/SCGAS_ShowcaseHUD.h"
#include "UI/SCGAS_ShowcaseConsoleUI.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Actors/CGAS_ShowcaseLevelArchitect.h"
#include "Actors/CGAS_ShowcaseZoneRigs.h"
#include "Camera/PlayerCameraManager.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_Tags.h"
#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Modules/CGAS_GameplayEffect_Healing.h"

ACGAS_ShowcasePlayerController::ACGAS_ShowcasePlayerController()
{
	bShowMouseCursor = false;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

void ACGAS_ShowcasePlayerController::BeginPlay()
{
	Super::BeginPlay();

	// [P1-41 Fix] 仅在本地控制器绑定至本世界 GetWorld()->GetGameViewport()，避免多开 PIE 串窗与 SetInputMode 越权
	if (IsLocalController())
	{
		if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			AttachedViewport = Viewport;

			ShowcaseHUD = SNew(SCGAS_ShowcaseHUD).PlayerController(this);
			Viewport->AddViewportWidgetContent(ShowcaseHUD.ToSharedRef(), 0);

			ShowcaseConsoleUI = SNew(SCGAS_ShowcaseConsoleUI).PlayerController(this);
			ShowcaseConsoleUI->SetVisibility(EVisibility::Collapsed);
			Viewport->AddViewportWidgetContent(ShowcaseConsoleUI.ToSharedRef(), 20);
		}

		FInputModeGameOnly InputMode;
		SetInputMode(InputMode);

		EnsureArchitectQABound();
	}
}

void ACGAS_ShowcasePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BoundQAArchitect.IsValid() && QARecordsDelegateHandle.IsValid())
	{
		BoundQAArchitect->OnShowcaseQARecordsUpdated.Remove(QARecordsDelegateHandle);
	}
	QARecordsDelegateHandle.Reset();
	BoundQAArchitect.Reset();

	UGameViewportClient* Viewport = AttachedViewport.Get();
	if (ShowcaseConsoleUI.IsValid())
	{
		if (Viewport) Viewport->RemoveViewportWidgetContent(ShowcaseConsoleUI.ToSharedRef());
		ShowcaseConsoleUI.Reset();
	}
	if (ShowcaseHUD.IsValid())
	{
		if (Viewport) Viewport->RemoveViewportWidgetContent(ShowcaseHUD.ToSharedRef());
		ShowcaseHUD.Reset();
	}
	AttachedViewport.Reset();
	Super::EndPlay(EndPlayReason);
}

void ACGAS_ShowcasePlayerController::EnsureArchitectQABound()
{
	if (!IsLocalController()) return;
	if (BoundQAArchitect.IsValid() && QARecordsDelegateHandle.IsValid()) return;

	if (ACGAS_ShowcaseLevelArchitect* Arch = GetShowcaseArchitect())
	{
		BoundQAArchitect = Arch;
		QARecordsDelegateHandle = Arch->OnShowcaseQARecordsUpdated.AddUObject(
			this, &ACGAS_ShowcasePlayerController::HandleArchitectQARecordsUpdated);
	}
}

void ACGAS_ShowcasePlayerController::HandleArchitectQARecordsUpdated(const TArray<FCGAS_QATestRecord>& InRecords)
{
	if (ShowcaseHUD.IsValid())
	{
		ShowcaseHUD->SetQAResults(InRecords, !bConsoleUIOpen);
	}
	if (ShowcaseConsoleUI.IsValid() && ShowcaseConsoleUI->GetActiveZoneIndex() == 8)
	{
		ShowcaseConsoleUI->RefreshInspectorPanel();
	}
}

void ACGAS_ShowcasePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	// 鼠标转动视角
	InputComponent->BindAxisKey(EKeys::MouseX, this, &ACGAS_ShowcasePlayerController::OnTurn);
	InputComponent->BindAxisKey(EKeys::MouseY, this, &ACGAS_ShowcasePlayerController::OnLookUp);

	// 便携式全屏控制台 UI 开关 (Tab 键 / 波浪号键)
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionToggleConsoleUI);
	InputComponent->BindKey(EKeys::Tilde, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionToggleConsoleUI);

	// 动作控制按键
	InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionJump);
	InputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ACGAS_ShowcasePlayerController::OnActionStopJumping);

	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionInteractOrFire);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionSecondarySkill);
	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionInteractOrFire);
	InputComponent->BindKey(EKeys::Q, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionSelfHeal);
	InputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionDash);
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionToggleInspect);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ACGAS_ShowcasePlayerController::OnActionToggleQAReport);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &ACGAS_ShowcasePlayerController::ToggleTimeDilation);

	// 0 ~ 8 快速展区传送快捷键
	InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
	InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &ACGAS_ShowcasePlayerController::TeleportToZoneByKey);
}

void ACGAS_ShowcasePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (IsLocalController() && !BoundQAArchitect.IsValid())
	{
		EnsureArchitectQABound();
	}

	// 控制台 UI 打开时暂停漫游移动与准星射线扫描，保证纯正的 UI 鼠标交互体验
	if (bConsoleUIOpen) return;

	if (IsLocalController() && GetPawn())
	{
		float ForwardVal = 0.0f;
		if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) ForwardVal += 1.0f;
		if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) ForwardVal -= 1.0f;
		if (ForwardVal != 0.0f) OnMoveForward(ForwardVal);

		float RightVal = 0.0f;
		if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) RightVal += 1.0f;
		if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) RightVal -= 1.0f;
		if (RightVal != 0.0f) OnMoveRight(RightVal);
	}

	PerformCrosshairInspection();
}

void ACGAS_ShowcasePlayerController::OnActionToggleConsoleUI()
{
	ToggleConsoleUI();
}

void ACGAS_ShowcasePlayerController::ToggleConsoleUI()
{
	if (bConsoleUIOpen)
	{
		HideConsoleUI();
	}
	else
	{
		ShowConsoleUI();
	}
}

void ACGAS_ShowcasePlayerController::ShowConsoleUI()
{
	if (!ShowcaseConsoleUI.IsValid()) return;

	bConsoleUIOpen = true;
	ShowcaseConsoleUI->SetVisibility(EVisibility::Visible);
	ShowcaseConsoleUI->RefreshInspectorPanel();

	bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(ShowcaseConsoleUI);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(ShowcaseConsoleUI);
	}
}

void ACGAS_ShowcasePlayerController::HideConsoleUI()
{
	if (!ShowcaseConsoleUI.IsValid()) return;

	bConsoleUIOpen = false;
	ShowcaseConsoleUI->ResetPeekState();
	ShowcaseConsoleUI->SetVisibility(EVisibility::Collapsed);

	bShowMouseCursor = false;
	FInputModeGameOnly InputMode;
	SetInputMode(InputMode);

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

ACGAS_ShowcaseLevelArchitect* ACGAS_ShowcasePlayerController::GetShowcaseArchitect()
{
	if (CachedArchitect.IsValid() && CachedArchitect->GetWorld() == GetWorld()) return CachedArchitect.Get();

	CachedArchitect = ACGAS_ShowcaseLevelArchitect::Get(this);
	return CachedArchitect.Get();
}

void ACGAS_ShowcasePlayerController::TeleportCameraToView(int32 ZoneIndex, int32 ViewPresetIndex)
{
	const int32 ClampedPreset = FMath::Clamp(ViewPresetIndex, 0, 2);
	const int32 EffectiveZone = (ClampedPreset == 2) ? 0 : FMath::Clamp(ZoneIndex, 0, 8);

	// [P1-44 Fix] 客户端直接发送带真实 ViewPreset 的 Server RPC，同时更新本地 CurrentZoneIndex
	if (!HasAuthority())
	{
		CurrentZoneIndex = EffectiveZone;
		Server_TeleportToZone(EffectiveZone, ClampedPreset);
		return;
	}

	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	// Preset 2: 中央大厅总览
	if (ClampedPreset == 2)
	{
		TeleportToZone(0);
		return;
	}

	// Preset 0: 展台正面交互特写
	if (ClampedPreset == 0)
	{
		TeleportToZone(EffectiveZone);
		return;
	}

	// Preset 1: 高空 45° 俯瞰全景机位 (退后并抬高视角俯视展台全貌)
	TeleportToZone(EffectiveZone);
	const FVector BaseLoc = ControlledPawn->GetActorLocation();
	const FRotator BaseRot = GetControlRotation();
	const FVector BackwardDir = -BaseRot.Vector();

	const FVector OverviewLoc = BaseLoc + BackwardDir * 550.f + FVector(0.f, 0.f, 220.f);
	const FRotator OverviewRot = FRotator(-22.f, BaseRot.Yaw, 0.f);

	ControlledPawn->TeleportTo(OverviewLoc, FRotator(0.f, OverviewRot.Yaw, 0.f));
	SetControlRotation(OverviewRot);
}

void ACGAS_ShowcasePlayerController::OnMoveForward(float Value)
{
	if (bConsoleUIOpen) return;
	if (Value != 0.0f && GetPawn())
	{
		const FRotator YawRotation(0.f, GetControlRotation().Yaw, 0.f);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
		GetPawn()->AddMovementInput(Direction, (Value > 0.f ? 1.f : -1.f));
	}
}

void ACGAS_ShowcasePlayerController::OnMoveRight(float Value)
{
	if (bConsoleUIOpen) return;
	if (Value != 0.0f && GetPawn())
	{
		const FRotator YawRotation(0.f, GetControlRotation().Yaw, 0.f);
		const FVector Direction = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
		GetPawn()->AddMovementInput(Direction, (Value > 0.f ? 1.f : -1.f));
	}
}

void ACGAS_ShowcasePlayerController::OnTurn(float Value)
{
	if (bConsoleUIOpen) return;
	if (Value != 0.0f) AddYawInput(Value);
}

void ACGAS_ShowcasePlayerController::OnLookUp(float Value)
{
	if (bConsoleUIOpen) return;
	if (Value != 0.0f) AddPitchInput(-Value);
}

void ACGAS_ShowcasePlayerController::OnActionJump()
{
	if (bConsoleUIOpen) return;
	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->StartJumping();
	}
}

void ACGAS_ShowcasePlayerController::OnActionStopJumping()
{
	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->StopJumping();
	}
}

void ACGAS_ShowcasePlayerController::OnActionInteractOrFire()
{
	if (bConsoleUIOpen) return;

	if (!HasAuthority())
	{
		FHitResult Hit;
		if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
		{
			FVector TraceStart = Char->GetActorLocation();
			FVector TraceEnd = TraceStart + Char->GetActorForwardVector() * 3000.0f;
			if (APlayerCameraManager* CamMgr = PlayerCameraManager)
			{
				TraceStart = CamMgr->GetCameraLocation();
				TraceEnd = TraceStart + CamMgr->GetCameraRotation().Vector() * 3000.0f;
			}
			FCollisionQueryParams Params;
			Params.AddIgnoredActor(Char);
			if (UWorld* World = GetWorld())
			{
				const bool bHit = World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Visibility, Params);
				if (bHit)
				{
					DrawDebugLine(World, TraceStart + FVector(0.f, 0.f, -15.f), Hit.ImpactPoint, FColor::Cyan, false, 0.35f, 0, 2.5f);
					// [P1-43 Fix] 命中可复制 3D 操作台时解析命令 ID 走 Server_ExecuteShowcaseCommand，绝不在客户端本地篡改状态
					if (ACGAS_ShowcaseConsole* Console = Cast<ACGAS_ShowcaseConsole>(Hit.GetActor()))
					{
						FName CmdId = NAME_None;
						float CmdParam = 0.0f;
						FText BtnLabel;
						if (Console->GetButtonCommandAtHit(Hit, CmdId, CmdParam, BtnLabel) && !CmdId.IsNone())
						{
							Server_ExecuteShowcaseCommand(CmdId, CmdParam);
							return;
						}
					}
				}
				else
				{
					DrawDebugLine(World, TraceStart + FVector(0.f, 0.f, -15.f), TraceEnd, FColor(0, 120, 255), false, 0.2f, 0, 1.5f);
				}
			}
		}
		Server_PerformPlayerSkill(0, Hit);
		return;
	}

	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->PerformLaserInteraction();
	}
}

void ACGAS_ShowcasePlayerController::OnActionSecondarySkill()
{
	if (bConsoleUIOpen) return;
	if (!HasAuthority())
	{
		Server_PerformPlayerSkill(1, FHitResult());
		return;
	}
	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->PerformSecondarySkill();
	}
}

void ACGAS_ShowcasePlayerController::OnActionSelfHeal()
{
	if (bConsoleUIOpen) return;
	if (!HasAuthority())
	{
		Server_PerformPlayerSkill(2, FHitResult());
		return;
	}
	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->PerformSelfHeal();
	}
}

void ACGAS_ShowcasePlayerController::OnActionDash()
{
	if (bConsoleUIOpen) return;
	if (!HasAuthority())
	{
		Server_PerformPlayerSkill(3, FHitResult());
		return;
	}
	if (ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn()))
	{
		Char->PerformDash();
	}
}

void ACGAS_ShowcasePlayerController::OnActionToggleInspect()
{
	if (bConsoleUIOpen) return;
	bTargetLocked = !bTargetLocked;
	if (!bTargetLocked)
	{
		LockedInspectedActor.Reset();
		if (ShowcaseHUD.IsValid()) ShowcaseHUD->SetInspectedActor(nullptr);
	}
}

void ACGAS_ShowcasePlayerController::OnActionToggleQAReport()
{
	RunAutomatedQASuite();
	if (bConsoleUIOpen && ShowcaseConsoleUI.IsValid())
	{
		ShowcaseConsoleUI->SelectZone(8);
	}
	else if (ShowcaseHUD.IsValid())
	{
		ShowcaseHUD->ToggleQAReport();
	}
}

void ACGAS_ShowcasePlayerController::PerformCrosshairInspection()
{
	if (!ShowcaseHUD.IsValid()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	FVector CamLoc;
	FRotator CamRot;
	GetPlayerViewPoint(CamLoc, CamRot);

	const FVector TraceEnd = CamLoc + CamRot.Vector() * 3000.0f;
	FCollisionQueryParams Params;
	if (GetPawn()) Params.AddIgnoredActor(GetPawn());

	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(Hit, CamLoc, TraceEnd, ECC_Visibility, Params);

	if (bHit && Hit.GetActor())
	{
		if (ACGAS_ShowcaseConsole* Console = Cast<ACGAS_ShowcaseConsole>(Hit.GetActor()))
		{
			const int32 HoveredBtnIdx = Console->GetButtonIndexAtHit(Hit);
			if (HoveredBtnIdx != INDEX_NONE)
			{
				FText BtnLabel, BtnTooltip;
				Console->GetButtonInfo(HoveredBtnIdx, BtnLabel, BtnTooltip);
				ShowcaseHUD->SetCrosshairHint(FText::FromString(FString::Printf(
					TEXT("👉 [按 E 或 鼠标左键] 触发: 【%s】  (推荐按 [Tab] 打开全屏鼠标控制台)"),
					*BtnLabel.ToString())));
			}
			else
			{
				ShowcaseHUD->SetCrosshairHint(FText::FromString(FString::Printf(
					TEXT("👉 [按 E 或 鼠标左键] 触发操作台: %s  (瞄准具体彩色按钮按 [E/左键]，或按 [Tab] 打开控制台)"),
					*Console->ConsoleTitle.ToString())));
			}
		}
		else if (ACGAS_ShowcaseDummy* Dummy = Cast<ACGAS_ShowcaseDummy>(Hit.GetActor()))
		{
			ShowcaseHUD->SetCrosshairHint(FText::FromString(FString::Printf(
				TEXT("🎯 [鼠标左键: 射击(25伤害) | 右键: 冲击波(40伤害) | F: 锁定检视] %s"),
				*Dummy->DummyDisplayName.ToString())));
			if (!bTargetLocked)
			{
				ShowcaseHUD->SetInspectedActor(Dummy);
			}
		}
		else
		{
			ShowcaseHUD->SetCrosshairHint(FText::GetEmpty());
			if (!bTargetLocked) ShowcaseHUD->SetInspectedActor(nullptr);
		}
	}
	else
	{
		ShowcaseHUD->SetCrosshairHint(FText::GetEmpty());
		if (!bTargetLocked) ShowcaseHUD->SetInspectedActor(nullptr);
	}
}

void ACGAS_ShowcasePlayerController::RunAutomatedQASuite()
{
	EnsureArchitectQABound();
	if (!HasAuthority())
	{
		Server_ExecuteShowcaseCommand(FName(TEXT("RunAllQATests")), 0.0f);
		return;
	}

	if (ACGAS_ShowcaseLevelArchitect* Arch = GetShowcaseArchitect())
	{
		TArray<FCGAS_QATestRecord> Records;
		Arch->RunAllQATests(Records);
		if (ShowcaseHUD.IsValid())
		{
			ShowcaseHUD->SetQAResults(Records, !bConsoleUIOpen);
		}
	}
}

void ACGAS_ShowcasePlayerController::TeleportToZoneByKey(FKey Key)
{
	int32 TargetZone = -1;
	if (Key == EKeys::Zero) TargetZone = 0;
	else if (Key == EKeys::One) TargetZone = 1;
	else if (Key == EKeys::Two) TargetZone = 2;
	else if (Key == EKeys::Three) TargetZone = 3;
	else if (Key == EKeys::Four) TargetZone = 4;
	else if (Key == EKeys::Five) TargetZone = 5;
	else if (Key == EKeys::Six) TargetZone = 6;
	else if (Key == EKeys::Seven) TargetZone = 7;
	else if (Key == EKeys::Eight) TargetZone = 8;
	if (TargetZone < 0) return;

	if (bConsoleUIOpen && ShowcaseConsoleUI.IsValid())
	{
		ShowcaseConsoleUI->SelectZone(TargetZone);
	}
	else
	{
		TeleportToZone(TargetZone);
	}
}

void ACGAS_ShowcasePlayerController::SetCurrentZoneIndex(int32 InZoneIndex)
{
	CurrentZoneIndex = FMath::Clamp(InZoneIndex, 0, 8);
	if (ShowcaseConsoleUI.IsValid() && ShowcaseConsoleUI->GetActiveZoneIndex() != CurrentZoneIndex)
	{
		ShowcaseConsoleUI->SelectZone(CurrentZoneIndex);
	}
}

void ACGAS_ShowcasePlayerController::TeleportToZone(int32 ZoneIndex)
{
	const int32 ClampedZone = FMath::Clamp(ZoneIndex, 0, 8);
	// [P1-44 Fix] 客户端先同步更新 CurrentZoneIndex，保证左上角实操指南立即切换不卡在 Zone 0
	CurrentZoneIndex = ClampedZone;
	if (ShowcaseConsoleUI.IsValid() && ShowcaseConsoleUI->GetActiveZoneIndex() != CurrentZoneIndex)
	{
		ShowcaseConsoleUI->SelectZone(CurrentZoneIndex);
	}

	if (!HasAuthority())
	{
		Server_TeleportToZone(ClampedZone, 0);
		return;
	}

	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	FVector TargetLoc = FVector::ZeroVector;
	FRotator TargetRot = FRotator::ZeroRotator;

	switch (ClampedZone)
	{
	case 0: TargetLoc = FVector(150.f, 0.f, 100.f); break;
	case 1: TargetLoc = FVector(1950.f, 2800.f, 120.f); break;
	case 2: TargetLoc = FVector(-650.f, 4400.f, 120.f); break;
	case 3: TargetLoc = FVector(-3950.f, 1850.f, 120.f); break;
	case 4: TargetLoc = FVector(-3950.f, -2500.f, 120.f); break;
	case 5: TargetLoc = FVector(-1200.f, -4500.f, 120.f); break;
	case 6: TargetLoc = FVector(1900.f, -3650.f, 120.f); break;
	case 7: TargetLoc = FVector(3750.f, -400.f, 120.f); break;
	case 8: TargetLoc = FVector(6200.f, 0.f, 120.f); break;
	default: return;
	}

	ControlledPawn->TeleportTo(TargetLoc, TargetRot);
	SetControlRotation(TargetRot);
}

void ACGAS_ShowcasePlayerController::ToggleTimeDilation()
{
	TimeDilationStep = (TimeDilationStep + 1) % 4;

	// [P1-44 Fix] 客户端统一走 Server RPC 调整服务端模拟时钟，绝不在本地私改 USGAS_SimulationSubsystem
	if (!HasAuthority())
	{
		switch (TimeDilationStep)
		{
		case 0: Server_ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 1.0f); break;
		case 1: Server_ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 5.0f); break;
		case 2: Server_ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimDilation")), 20.0f); break;
		case 3: Server_ExecuteShowcaseCommand(FName(TEXT("Zone0_SetSimPaused")), 1.0f); break;
		default: break;
		}
		return;
	}

	if (ACGAS_ShowcaseLevelArchitect* Arch = GetShowcaseArchitect())
	{
		switch (TimeDilationStep)
		{
		case 0: Arch->ExecuteZone0_SetSimDilation(1.0f); break;
		case 1: Arch->ExecuteZone0_SetSimDilation(5.0f); break;
		case 2: Arch->ExecuteZone0_SetSimDilation(20.0f); break;
		case 3: Arch->ExecuteZone0_SetSimPaused(true); break;
		default: break;
		}
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	USGAS_SimulationSubsystem* SimSub = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!SimSub) return;

	switch (TimeDilationStep)
	{
	case 0: SimSub->SetPaused(false); SimSub->SetTimeDilation(1.0f); break;
	case 1: SimSub->SetPaused(false); SimSub->SetTimeDilation(5.0f); break;
	case 2: SimSub->SetPaused(false); SimSub->SetTimeDilation(20.0f); break;
	case 3: SimSub->SetPaused(true); break;
	default: break;
	}
}

bool ACGAS_ShowcasePlayerController::Server_TeleportToZone_Validate(int32 ZoneIndex, int32 ViewPreset)
{
	return ZoneIndex >= 0 && ZoneIndex <= 8 && ViewPreset >= 0 && ViewPreset <= 2;
}

void ACGAS_ShowcasePlayerController::Server_TeleportToZone_Implementation(int32 ZoneIndex, int32 ViewPreset)
{
	APawn* ControlledPawn = GetPawn();
	if (!ControlledPawn) return;

	CurrentZoneIndex = FMath::Clamp(ZoneIndex, 0, 8);

	FVector TargetLoc = FVector::ZeroVector;
	FRotator TargetRot = FRotator::ZeroRotator;

	switch (CurrentZoneIndex)
	{
	case 0: TargetLoc = FVector(150.f, 0.f, 100.f); break;
	case 1: TargetLoc = FVector(1950.f, 2800.f, 120.f); break;
	case 2: TargetLoc = FVector(-650.f, 4400.f, 120.f); break;
	case 3: TargetLoc = FVector(-3950.f, 1850.f, 120.f); break;
	case 4: TargetLoc = FVector(-3950.f, -2500.f, 120.f); break;
	case 5: TargetLoc = FVector(-1200.f, -4500.f, 120.f); break;
	case 6: TargetLoc = FVector(1900.f, -3650.f, 120.f); break;
	case 7: TargetLoc = FVector(3750.f, -400.f, 120.f); break;
	case 8: TargetLoc = FVector(6200.f, 0.f, 120.f); break;
	default: return;
	}

	if (ViewPreset == 1)
	{
		TargetLoc += FVector(-400.f, 0.f, 300.f);
		TargetRot = FRotator(-30.f, 0.f, 0.f);
	}

	ControlledPawn->TeleportTo(TargetLoc, TargetRot);
	ClientSetRotation(TargetRot);
}

bool ACGAS_ShowcasePlayerController::Server_PerformPlayerSkill_Validate(uint8 SkillType, const FHitResult& ClientHit)
{
	if (SkillType > 3) return false;
	if (ClientHit.ImpactPoint.ContainsNaN() || ClientHit.Location.ContainsNaN()) return false;
	return true;
}

void ACGAS_ShowcasePlayerController::Server_PerformPlayerSkill_Implementation(uint8 SkillType, const FHitResult& ClientHit)
{
	ACGAS_ShowcaseCharacter* Char = Cast<ACGAS_ShowcaseCharacter>(GetPawn());
	if (!Char) return;

	switch (SkillType)
	{
	case 0:
		{
			if (AActor* HitActor = ClientHit.GetActor())
			{
				// [P2-38 Fix] 服务端距离与防自击复核，防止盲信客户端跨图伪造命中包
				constexpr float MaxServerInteractRange = 3500.0f;
				if (HitActor == Char) return;
				if (FVector::DistSquared(Char->GetActorLocation(), HitActor->GetActorLocation()) > FMath::Square(MaxServerInteractRange)) return;

				if (ACGAS_ShowcaseConsole* Console = Cast<ACGAS_ShowcaseConsole>(HitActor))
				{
					FText TriggeredLabel;
					Console->TriggerButtonByHit(ClientHit, TriggeredLabel);
					return;
				}

				UAbilitySystemComponent* SourceASC = Char->GetAbilitySystemComponent();
				UAbilitySystemComponent* TargetASC = HitActor->FindComponentByClass<UAbilitySystemComponent>();
				if (SourceASC && TargetASC)
				{
					FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
					Context.AddHitResult(ClientHit);
					Context.AddSourceObject(Char);

					FGameplayEffectSpec Spec(UCGAS_GameplayEffect_Damage::StaticClass()->GetDefaultObject<UGameplayEffect>(), Context, 1.f);
					Spec.SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, 25.0f);
					SourceASC->ApplyGameplayEffectSpecToTarget(Spec, TargetASC);
				}
			}
			else
			{
				Char->PerformLaserInteraction();
			}
			break;
		}
	case 1:
		{
			Char->PerformSecondarySkill();
			break;
		}
	case 2:
		{
			Char->PerformSelfHeal();
			break;
		}
	case 3:
		{
			Char->PerformDash();
			break;
		}
	default:
		break;
	}
}

bool ACGAS_ShowcasePlayerController::Server_ExecuteShowcaseCommand_Validate(FName CommandId, float Param)
{
	if (CommandId.IsNone() || !FMath::IsFinite(Param)) return false;

	// [P1-48 Fix] 对所有带数值参数的命令校验合理范围，防止客户端恶意传参卡死/溢出服务端
	if (CommandId == FName(TEXT("Zone7_SpawnCrowd")))
	{
		return Param >= 0.0f && Param <= static_cast<float>(ACGAS_ShowcaseCrowdRig::MaxCrowdCount);
	}
	if (CommandId == FName(TEXT("Zone0_SetSimDilation")))
	{
		return Param >= 0.0f && Param <= 100.0f;
	}
	if (CommandId == FName(TEXT("Zone0_SetTemperature")))
	{
		return Param >= 0.0f && Param <= 20.0f;
	}
	if (CommandId == FName(TEXT("Zone1_SetDummyHealth")) ||
		CommandId == FName(TEXT("Zone1_SetDummyMaxHealth")) ||
		CommandId == FName(TEXT("Zone1_SetDummyMoveSpeed")) ||
		CommandId == FName(TEXT("Zone2_SetDummyShield")))
	{
		return Param >= 0.0f && Param <= 100000.0f;
	}
	if (CommandId == FName(TEXT("Zone2_SetDummyArmor")))
	{
		return Param >= -1000.0f && Param <= 10000.0f;
	}
	if (CommandId == FName(TEXT("Zone4_SetSatiety")) ||
		CommandId == FName(TEXT("Zone4_SetEnergy")) ||
		CommandId == FName(TEXT("Zone4_SetMood")))
	{
		return Param >= 0.0f && Param <= 255.0f;
	}
	if (CommandId == FName(TEXT("Zone4_DeltaSatiety")))
	{
		return Param >= -255.0f && Param <= 255.0f;
	}

	return true;
}

void ACGAS_ShowcasePlayerController::Server_ExecuteShowcaseCommand_Implementation(FName CommandId, float Param)
{
	ACGAS_ShowcaseLevelArchitect* Arch = GetShowcaseArchitect();
	if (!Arch) return;

	if (CommandId == FName(TEXT("Zone0_ToggleSimPause"))) Arch->ExecuteZone0_ToggleSimPause();
	else if (CommandId == FName(TEXT("Zone0_SetSimPaused"))) Arch->ExecuteZone0_SetSimPaused(Param > 0.5f);
	else if (CommandId == FName(TEXT("Zone0_SetSimDilation"))) Arch->ExecuteZone0_SetSimDilation(Param);
	else if (CommandId == FName(TEXT("Zone0_SetTemperature"))) Arch->ExecuteZone0_SetTemperature(Param);
	else if (CommandId == FName(TEXT("RunAllQATests")))
	{
		TArray<FCGAS_QATestRecord> Records;
		Arch->RunAllQATests(Records);
	}
	else if (CommandId == FName(TEXT("Zone1_DoubleMaxHealth"))) Arch->ExecuteZone1_DoubleMaxHealth();
	else if (CommandId == FName(TEXT("Zone1_ReduceMaxHealth"))) Arch->ExecuteZone1_ReduceMaxHealth();
	else if (CommandId == FName(TEXT("Zone1_CheckBuffBake"))) Arch->ExecuteZone1_CheckBuffBake();
	else if (CommandId == FName(TEXT("Zone1_BoostMoveSpeed"))) Arch->ExecuteZone1_BoostMoveSpeed();
	else if (CommandId == FName(TEXT("Zone1_ResetMoveSpeed"))) Arch->ExecuteZone1_ResetMoveSpeed();
	else if (CommandId == FName(TEXT("Zone1_SetDummyHealth"))) Arch->ExecuteZone1_SetDummyHealth(Param);
	else if (CommandId == FName(TEXT("Zone1_SetDummyMaxHealth"))) Arch->ExecuteZone1_SetDummyMaxHealth(Param);
	else if (CommandId == FName(TEXT("Zone1_SetDummyMoveSpeed"))) Arch->ExecuteZone1_SetDummyMoveSpeed(Param);
	else if (CommandId == FName(TEXT("Zone2_ApplyShieldAbsorbDamage"))) Arch->ExecuteZone2_ApplyShieldAbsorbDamage();
	else if (CommandId == FName(TEXT("Zone2_ApplyPierceDamage"))) Arch->ExecuteZone2_ApplyPierceDamage();
	else if (CommandId == FName(TEXT("Zone2_ApplyCritDamage"))) Arch->ExecuteZone2_ApplyCritDamage();
	else if (CommandId == FName(TEXT("Zone2_ResetDummy2A"))) Arch->ExecuteZone2_ResetDummy2A();
	else if (CommandId == FName(TEXT("Zone2_ToggleInvincible"))) Arch->ExecuteZone2_ToggleInvincible();
	else if (CommandId == FName(TEXT("Zone2_SetDummyShield"))) Arch->ExecuteZone2_SetDummyShield(Param);
	else if (CommandId == FName(TEXT("Zone2_SetDummyArmor"))) Arch->ExecuteZone2_SetDummyArmor(Param);
	else if (CommandId == FName(TEXT("Zone3_ToggleBlockerWall"))) Arch->ExecuteZone3_ToggleBlockerWall();
	else if (CommandId == FName(TEXT("Zone3_SimulateLegitHit"))) Arch->ExecuteZone3_SimulateLegitHit();
	else if (CommandId == FName(TEXT("Zone3_SimulateCheatPacket"))) Arch->ExecuteZone3_SimulateCheatPacket();
	else if (CommandId == FName(TEXT("Zone4_DeltaSatiety"))) Arch->ExecuteZone4_DeltaSatiety(Param);
	else if (CommandId == FName(TEXT("Zone4_TestMutexTags"))) Arch->ExecuteZone4_TestMutexTags();
	else if (CommandId == FName(TEXT("Zone4_TestSettleDecay"))) Arch->ExecuteZone4_TestSettleDecay();
	else if (CommandId == FName(TEXT("Zone4_SetSatiety"))) Arch->ExecuteZone4_SetSatiety(Param);
	else if (CommandId == FName(TEXT("Zone4_SetEnergy"))) Arch->ExecuteZone4_SetEnergy(Param);
	else if (CommandId == FName(TEXT("Zone4_SetMood"))) Arch->ExecuteZone4_SetMood(Param);
	else if (CommandId == FName(TEXT("Zone5_PromoteGuard"))) Arch->ExecuteZone5_PromoteGuard();
	else if (CommandId == FName(TEXT("Zone5_ReloadSchema"))) Arch->ExecuteZone5_ReloadSchema();
	else if (CommandId == FName(TEXT("Zone5_TestFallbackHealth"))) Arch->ExecuteZone5_TestFallbackHealth();
	else if (CommandId == FName(TEXT("Zone6_SaveFullGAS"))) Arch->ExecuteZone6_SaveFullGAS();
	else if (CommandId == FName(TEXT("Zone6_SaveSimGAS"))) Arch->ExecuteZone6_SaveSimGAS();
	else if (CommandId == FName(TEXT("Zone6_LoadV1ToV2"))) Arch->ExecuteZone6_LoadV1ToV2();
	else if (CommandId == FName(TEXT("Zone7_SpawnCrowd"))) Arch->ExecuteZone7_SpawnCrowd(FMath::RoundToInt(Param));
	else if (CommandId == FName(TEXT("Zone7_ChaosUnregister"))) Arch->ExecuteZone7_ChaosUnregister();
	else if (CommandId == FName(TEXT("Zone7_ClearCrowd"))) Arch->ExecuteZone7_ClearCrowd();
	else if (CommandId == FName(TEXT("ResetAllShowcaseEntities"))) Arch->ResetAllShowcaseEntities();
}
