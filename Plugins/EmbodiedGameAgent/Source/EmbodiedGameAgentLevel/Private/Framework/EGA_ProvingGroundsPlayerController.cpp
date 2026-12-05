// Copyright Cooker Project. All Rights Reserved.

#include "Framework/EGA_ProvingGroundsPlayerController.h"

#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/InputComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/Character.h"
#include "InputCoreTypes.h"
#include "RHI.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "TimerManager.h"
#include "UI/EGA_UIStyle.h"
#include "UI/SEGA_BrainInspectorOverlay.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"

namespace
{
	/**
	 * PIE-scoped Slate input preprocessor ensuring `Tab` (cursor/UI mode) and `F10` (collapse/expand side panels)
	 * are never swallowed by Slate widget Tab-navigation, without ever intercepting Editor windows outside PIE.
	 */
	class FEGA_ShowcaseInputPreProcessor final : public IInputProcessor
	{
	public:
		explicit FEGA_ShowcaseInputPreProcessor(AEGA_ProvingGroundsPlayerController* InPC)
			: OwningPC(InPC)
		{
		}

		virtual void Tick(const float /*DeltaTime*/, FSlateApplication& /*SlateApp*/, TSharedRef<ICursor> /*Cursor*/) override {}

		virtual bool HandleKeyDownEvent(FSlateApplication& /*SlateApp*/, const FKeyEvent& InKeyEvent) override
		{
			if (InKeyEvent.IsRepeat()) return false;

			const FKey Key = InKeyEvent.GetKey();
			if (Key != EKeys::Tab && Key != EKeys::F10 && Key != EKeys::Escape) return false;
			if (InKeyEvent.IsAltDown() || InKeyEvent.IsControlDown() || InKeyEvent.IsCommandDown()) return false;

			AEGA_ProvingGroundsPlayerController* PC = OwningPC.Get();
			if (!IsValid(PC) || !PC->IsLocalController()) return false;
			UWorld* WorldPtr = PC->GetWorld();
			if (!IsValid(WorldPtr) || !WorldPtr->IsGameWorld()) return false;

			UGameViewportClient* GVC = WorldPtr->GetGameViewport();
			const TSharedPtr<SViewport> ViewportWidget = IsValid(GVC) ? GVC->GetGameViewportWidget() : nullptr;
			const TSharedPtr<SEGA_BrainInspectorOverlay> Overlay = PC->GetBrainInspectorOverlay();

			const bool bViewportFocused = ViewportWidget.IsValid() && (ViewportWidget->HasKeyboardFocus() || ViewportWidget->HasFocusedDescendants());
			const bool bOverlayFocused = Overlay.IsValid() && (Overlay->HasKeyboardFocus() || Overlay->HasFocusedDescendants());
			const bool bGameViewportActive = IsValid(GVC) && GVC->Viewport && GVC->Viewport->HasFocus();
			if (!bViewportFocused && !bOverlayFocused && !bGameViewportActive) return false;

			if (Key == EKeys::Tab)
			{
				PC->ToggleMouseCursorMode();
				return true;
			}

			if (Key == EKeys::Escape)
			{
				if (PC->bShowMouseCursor || PC->IsChatTextBoxFocused())
				{
					PC->EndActiveNPCDialogueSession();
					return true;
				}
				return false;
			}

			if (Key == EKeys::F10 && Overlay.IsValid())
			{
				Overlay->SetSidePanelsCollapsed(!Overlay->AreSidePanelsCollapsed());
				return true;
			}

			return false;
		}

		virtual const TCHAR* GetDebugName() const override { return TEXT("EGA_ShowcaseInputPreProcessor"); }

	private:
		TWeakObjectPtr<AEGA_ProvingGroundsPlayerController> OwningPC;
	};
}

AEGA_ProvingGroundsPlayerController::AEGA_ProvingGroundsPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bShowMouseCursor = false;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;

	PlayerDialogueComponent = CreateDefaultSubobject<UEGA_PlayerDialogueComponent>(TEXT("PlayerDialogueComponent"));
}

void AEGA_ProvingGroundsPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && IsValid(PlayerDialogueComponent))
	{
		PlayerDialogueComponent->SetServerCanonicalSubjectKey(TEXT("Player"));
	}

	if (IsValid(PlayerDialogueComponent) && !PrivateSessionUpdatedHandle.IsValid())
	{
		PrivateSessionUpdatedHandle = PlayerDialogueComponent->OnPrivateSessionUpdated.AddUObject(
			this,
			&AEGA_ProvingGroundsPlayerController::HandlePrivateSessionUpdated);
	}

	if (!IsLocalController() || IsRunningDedicatedServer() || IsRunningCommandlet() || GUsingNullRHI) return;
	UWorld* WorldPtr = GetWorld();
	UGameViewportClient* WorldViewport = IsValid(WorldPtr) ? WorldPtr->GetGameViewport() : nullptr;
	if (!FSlateApplication::IsInitialized() || !IsValid(WorldViewport)) return;

	if (!BrainInspectorOverlay.IsValid())
	{
		BrainInspectorOverlay = SNew(SEGA_BrainInspectorOverlay)
			.OwningController(this);
		WorldViewport->AddViewportWidgetContent(BrainInspectorOverlay.ToSharedRef(), 45);
		MountedViewportClient = WorldViewport;
	}

	if (!ShowcaseInputPreProcessor.IsValid())
	{
		ShowcaseInputPreProcessor = MakeShared<FEGA_ShowcaseInputPreProcessor>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(ShowcaseInputPreProcessor, 0);
	}

	SetUICursorMode(false, false);

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		if (AEGA_ProvingGroundsBuilder* Builder = Arena->GetBoundProvingGroundsBuilder(); IsValid(Builder))
		{
			if (AEGA_TavernNPCCharacter* Tom = Builder->GetInnkeeperTomNPC(); IsValid(Tom))
			{
				SelectedDialogueNPC = Tom;
				if (IsValid(Tom->GetAgentComponent()))
				{
					Arena->NotifyPlayerFocusedDialogueNPC(Tom->GetAgentComponent()->ResolveEffectiveNPCId());
				}
			}
		}
	}
}

void AEGA_ProvingGroundsPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* WorldPtr = GetWorld())
	{
		WorldPtr->GetTimerManager().ClearTimer(PendingFocusChatTimer);
	}

	if (IsValid(PlayerDialogueComponent) && PrivateSessionUpdatedHandle.IsValid())
	{
		PlayerDialogueComponent->OnPrivateSessionUpdated.Remove(PrivateSessionUpdatedHandle);
	}
	PrivateSessionUpdatedHandle.Reset();

	if (ShowcaseInputPreProcessor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(ShowcaseInputPreProcessor);
	}
	ShowcaseInputPreProcessor.Reset();

	if (BrainInspectorOverlay.IsValid())
	{
		UGameViewportClient* ViewportToClean = MountedViewportClient.Get();
		if (!IsValid(ViewportToClean))
		{
			if (UWorld* WorldPtr = GetWorld()) ViewportToClean = WorldPtr->GetGameViewport();
		}
		if (IsValid(ViewportToClean))
		{
			ViewportToClean->RemoveViewportWidgetContent(BrainInspectorOverlay.ToSharedRef());
		}
	}
	MountedViewportClient.Reset();
	BrainInspectorOverlay.Reset();

	Super::EndPlay(EndPlayReason);
}

void AEGA_ProvingGroundsPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	APawn* ControlledPawn = GetPawn();
	if (!IsValid(ControlledPawn) || IsChatTextBoxFocused()) return;

	float ForwardScale = 0.0f;
	if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) ForwardScale += 1.0f;
	if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) ForwardScale -= 1.0f;

	float RightScale = 0.0f;
	if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) RightScale += 1.0f;
	if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) RightScale -= 1.0f;

	if (!FMath::IsNearlyZero(ForwardScale) || !FMath::IsNearlyZero(RightScale))
	{
		const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
		const FRotationMatrix YawMat(YawRot);
		if (!FMath::IsNearlyZero(ForwardScale)) ControlledPawn->AddMovementInput(YawMat.GetUnitAxis(EAxis::X), ForwardScale);
		if (!FMath::IsNearlyZero(RightScale)) ControlledPawn->AddMovementInput(YawMat.GetUnitAxis(EAxis::Y), RightScale);
	}
}

void AEGA_ProvingGroundsPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindAxisKey(EKeys::MouseX, this, &AEGA_ProvingGroundsPlayerController::HandleMouseTurn);
	InputComponent->BindAxisKey(EKeys::MouseY, this, &AEGA_ProvingGroundsPlayerController::HandleMouseLookUp);

	InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleJumpPressed);
	InputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &AEGA_ProvingGroundsPlayerController::HandleJumpReleased);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleToggleCameraPressed);

	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleInteractPressed);
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::EndActiveNPCDialogueSession);

	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF1);
	InputComponent->BindKey(EKeys::F2, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF2);
	InputComponent->BindKey(EKeys::F3, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF3);
	InputComponent->BindKey(EKeys::F4, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF4);
	InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF5);
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF6);
	InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleExperimentF7);
	InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleTagGoodSampleF8);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AEGA_ProvingGroundsPlayerController::HandleTagBadSampleF9);
}

AEGA_ProvingGroundsCharacter* AEGA_ProvingGroundsPlayerController::GetShowcaseCharacter() const
{
	return Cast<AEGA_ProvingGroundsCharacter>(GetPawn());
}

bool AEGA_ProvingGroundsPlayerController::IsChatTextBoxFocused() const
{
	return BrainInspectorOverlay.IsValid() && BrainInspectorOverlay->HasChatInputKeyboardFocus();
}

void AEGA_ProvingGroundsPlayerController::HandleMouseTurn(float AxisValue)
{
	if (bShowMouseCursor || FMath::IsNearlyZero(AxisValue)) return;
	if (!IsLookInputIgnored()) RotationInput.Yaw += AxisValue * MouseLookSensitivity * 2.5f;
}

void AEGA_ProvingGroundsPlayerController::HandleMouseLookUp(float AxisValue)
{
	if (bShowMouseCursor || FMath::IsNearlyZero(AxisValue)) return;
	if (!IsLookInputIgnored()) RotationInput.Pitch += AxisValue * MouseLookSensitivity * 2.5f;
}

void AEGA_ProvingGroundsPlayerController::HandleJumpPressed()
{
	if (IsChatTextBoxFocused()) return;
	if (ACharacter* ControlledChar = Cast<ACharacter>(GetPawn()); IsValid(ControlledChar)) ControlledChar->Jump();
}

void AEGA_ProvingGroundsPlayerController::HandleJumpReleased()
{
	if (ACharacter* ControlledChar = Cast<ACharacter>(GetPawn()); IsValid(ControlledChar)) ControlledChar->StopJumping();
}

void AEGA_ProvingGroundsPlayerController::HandleToggleCameraPressed()
{
	if (IsChatTextBoxFocused()) return;
	if (AEGA_ProvingGroundsCharacter* ShowcaseChar = GetShowcaseCharacter(); IsValid(ShowcaseChar))
	{
		ShowcaseChar->ToggleCameraView();
	}
}

void AEGA_ProvingGroundsPlayerController::ToggleMouseCursorMode()
{
	SetUICursorMode(!bShowMouseCursor, false);
	if (IsLocalController() && !GUsingNullRHI && !IsRunningCommandlet())
	{
		if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
		{
			Arena->PushShowcaseToast(
				bShowMouseCursor
					? TEXT("[UI 模式] 鼠标已释放：可点击顶栏、实验台与对话栏，再按 Tab 返回镜头")
					: TEXT("[漫游模式] WASD 移动 · 鼠标转向 · F 交互 · F10 收起侧栏"),
				bShowMouseCursor ? FEGA_UIStyle::FPalette::Warning : FEGA_UIStyle::FPalette::Success,
				2.8f);
		}
	}
}

void AEGA_ProvingGroundsPlayerController::SetUICursorMode(bool bEnableCursor, bool bFocusChatInput)
{
	bShowMouseCursor = bEnableCursor;
	if (UWorld* WorldPtr = GetWorld())
	{
		WorldPtr->GetTimerManager().ClearTimer(PendingFocusChatTimer);
	}
	if (GUsingNullRHI || IsRunningCommandlet() || !IsLocalController()) return;

	if (bShowMouseCursor)
	{
		FInputModeGameAndUI Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetHideCursorDuringCapture(false);
		if (BrainInspectorOverlay.IsValid()) Mode.SetWidgetToFocus(BrainInspectorOverlay);
		SetInputMode(Mode);

		if (bFocusChatInput && BrainInspectorOverlay.IsValid())
		{
			if (UWorld* WorldPtr = GetWorld(); IsValid(WorldPtr) && WorldPtr->IsGameWorld())
			{
				const TWeakPtr<SEGA_BrainInspectorOverlay> WeakOverlay(BrainInspectorOverlay);
				PendingFocusChatTimer = WorldPtr->GetTimerManager().SetTimerForNextTick(
					[WeakOverlay]()
					{
						if (TSharedPtr<SEGA_BrainInspectorOverlay> OverlayPin = WeakOverlay.Pin())
						{
							OverlayPin->FocusChatInputBox();
						}
					});
			}
			else
			{
				BrainInspectorOverlay->FocusChatInputBox();
			}
		}
	}
	else
	{
		FInputModeGameOnly GameOnlyMode;
		GameOnlyMode.SetConsumeCaptureMouseDown(false);
		SetInputMode(GameOnlyMode);
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
}

void AEGA_ProvingGroundsPlayerController::SelectTargetDialogueNPC(
	AEGA_TavernNPCCharacter* NewTargetNPC,
	bool bEnterDialogueUIMode)
{
	if (!IsValid(NewTargetNPC)) return;
	SelectedDialogueNPC = NewTargetNPC;

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		if (UEGA_AgentComponent* AgentComp = NewTargetNPC->GetAgentComponent())
		{
			Arena->NotifyPlayerFocusedDialogueNPC(AgentComp->ResolveEffectiveNPCId());
		}
	}

	if (HasAuthority()) NewTargetNPC->SyncSpatialStateToHarness(true);

	if (AEGA_ProvingGroundsCharacter* ShowcaseChar = GetShowcaseCharacter(); IsValid(ShowcaseChar) && bEnterDialogueUIMode)
	{
		ShowcaseChar->SetDialogueCloseUpView(true);
	}

	if (bEnterDialogueUIMode)
	{
		SetUICursorMode(true, true);
	}
}

void AEGA_ProvingGroundsPlayerController::HandleInteractPressed()
{
	if (IsChatTextBoxFocused()) return;

	AEGA_ProvingGroundsCharacter* ShowcaseChar = GetShowcaseCharacter();
	if (!IsValid(ShowcaseChar)) return;

	ShowcaseChar->ScanNearestInteractable();

	if (AEGA_TavernNPCCharacter* FocusedNPC = ShowcaseChar->GetFocusedNPC(); IsValid(FocusedNPC))
	{
		SelectTargetDialogueNPC(FocusedNPC, true);
		return;
	}

	if (AEGA_InteractivePedestalActor* FocusedPedestal = ShowcaseChar->GetFocusedPedestal(); IsValid(FocusedPedestal))
	{
		if (HasAuthority())
		{
			FocusedPedestal->InteractWithPedestal(ShowcaseChar);
		}
		else
		{
			Server_InteractWithPedestal(FocusedPedestal);
		}
	}
}

void AEGA_ProvingGroundsPlayerController::Server_InteractWithPedestal_Implementation(AEGA_InteractivePedestalActor* PedestalActor)
{
	if (!IsValid(PedestalActor)) return;
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena) || !Arena->IsCallerAuthorizedForAdminConfig(this)) return;
	PedestalActor->InteractWithPedestal(GetPawn());
}

bool AEGA_ProvingGroundsPlayerController::SendUtteranceToSelectedNPC(
	const FString& RawUtterance,
	AEGA_TavernNPCCharacter* OptionalFallbackNPC)
{
	if (!IsValid(PlayerDialogueComponent)) return false;

	AEGA_TavernNPCCharacter* TargetNPC = SelectedDialogueNPC.Get();
	if (!IsValid(TargetNPC)) TargetNPC = OptionalFallbackNPC;
	if (!IsValid(TargetNPC))
	{
		if (AEGA_ProvingGroundsCharacter* ShowcaseChar = GetShowcaseCharacter())
		{
			TargetNPC = ShowcaseChar->GetFocusedNPC();
		}
	}
	if (!IsValid(TargetNPC)) return false;

	SelectedDialogueNPC = TargetNPC;
	const FName TargetNPCId = IsValid(TargetNPC->GetAgentComponent())
		? TargetNPC->GetAgentComponent()->ResolveEffectiveNPCId()
		: TargetNPC->GetFName();

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		Arena->NotifyDialogueTurnSubmitted(TargetNPCId);
	}

	const bool bSent = PlayerDialogueComponent->RequestSendDialogueToNPC(TargetNPC, RawUtterance);
	if (!bSent)
	{
		if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
		{
			const FString WarnMsg = PlayerDialogueComponent->GetLastLocalPreCheckWarning();
			Arena->RecordLocalTurnDiagnostics(
				TargetNPCId,
				0.0f,
				EEGA_InputSanitizeVerdict::RejectedLowEntropySpam,
				FString::Printf(TEXT("[System 0 客户端0ms拦截] %s"), *WarnMsg));
			Arena->PushShowcaseToast(
				FString::Printf(TEXT("[System 0 拦截] %s（本地 0ms 拦截，未发送 RPC / LLM）"), *WarnMsg),
				FEGA_UIStyle::FPalette::Warning,
				4.2f);
		}
	}
	return bSent;
}

void AEGA_ProvingGroundsPlayerController::EndActiveNPCDialogueSession()
{
	AEGA_TavernNPCCharacter* TargetNPC = SelectedDialogueNPC.Get();
	if (IsValid(PlayerDialogueComponent))
	{
		PlayerDialogueComponent->RequestEndDialogueWithNPC(TargetNPC);
	}

	if (HasAuthority() && IsValid(TargetNPC))
	{
		TargetNPC->SyncSpatialStateToHarness(false);
	}

	if (AEGA_ProvingGroundsCharacter* ShowcaseChar = GetShowcaseCharacter(); IsValid(ShowcaseChar))
	{
		ShowcaseChar->SetDialogueCloseUpView(false);
	}

	SetUICursorMode(false, false);

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this); IsValid(Arena) && IsValid(TargetNPC))
	{
		const FName EndedNPCId = IsValid(TargetNPC->GetAgentComponent())
			? TargetNPC->GetAgentComponent()->ResolveEffectiveNPCId()
			: TargetNPC->GetFName();
		Arena->NotifyDialogueTurnResolvedOrBlocked(EndedNPCId);
		Arena->PushShowcaseToast(
			FString::Printf(TEXT("[离场结算] 已结束与 %s 的对话，正在后台整合记忆"), *TargetNPC->GetEffectiveRoleTitleText().ToString()),
			FEGA_UIStyle::FPalette::Accent,
			4.2f);
	}
}

void AEGA_ProvingGroundsPlayerController::HandlePrivateSessionUpdated(const FEGA_PrivateDialogueSessionState& NewSessionState)
{
	if (NewSessionState.ActiveNPCId.IsNone()) return;
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena)) return;

	if (NewSessionState.LastRejectionOrStatusMessage.Equals(TEXT("StreamingInProgress"), ESearchCase::IgnoreCase))
	{
		Arena->NotifyDialogueTurnSubmitted(NewSessionState.ActiveNPCId, NewSessionState.LastTurnId);
	}
	else
	{
		Arena->NotifyDialogueTurnResolvedOrBlocked(NewSessionState.ActiveNPCId, NewSessionState.LastRejectionOrStatusMessage);
	}
}

void AEGA_ProvingGroundsPlayerController::TriggerShowcaseExperiment(int32 ExperimentIndex1To7)
{
	if (IsChatTextBoxFocused()) return;

	if (HasAuthority())
	{
		if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
		{
			Arena->ExecuteShowcaseExperimentByIndex(ExperimentIndex1To7, GetPawn());
		}
	}
	else
	{
		Server_TriggerShowcaseExperiment(ExperimentIndex1To7);
	}
}

void AEGA_ProvingGroundsPlayerController::Server_TriggerShowcaseExperiment_Implementation(int32 ExperimentIndex1To7)
{
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena) || !Arena->IsCallerAuthorizedForAdminConfig(this)) return;
	Arena->ExecuteShowcaseExperimentByIndex(ExperimentIndex1To7, GetPawn());
}

void AEGA_ProvingGroundsPlayerController::Server_SwitchBackendMode_Implementation(
	EEGA_ShowcaseBackendMode NewMode,
	const FString& EndpointUrl,
	const FString& ModelName,
	const FString& TransientApiKey)
{
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena) || !Arena->IsCallerAuthorizedForAdminConfig(this)) return;
	Arena->SwitchActiveLLMBackendMode(NewMode, EndpointUrl, ModelName, TransientApiKey);
}

bool AEGA_ProvingGroundsPlayerController::Server_ApplyBackendSettingsExtended_Validate(
	EEGA_ShowcaseBackendMode /*NewMode*/,
	const FString& EndpointUrl,
	const FString& ModelName,
	const FString& TransientApiKey,
	bool /*bAllowEmptyApiKey*/,
	float System1TimeoutMs,
	bool /*bTriggerHealthProbe*/)
{
	return EndpointUrl.Len() <= 512 && ModelName.Len() <= 256 && TransientApiKey.Len() <= 512
		&& System1TimeoutMs >= 0.0f && System1TimeoutMs <= 30000.0f;
}

void AEGA_ProvingGroundsPlayerController::Server_ApplyBackendSettingsExtended_Implementation(
	EEGA_ShowcaseBackendMode NewMode,
	const FString& EndpointUrl,
	const FString& ModelName,
	const FString& TransientApiKey,
	bool bAllowEmptyApiKey,
	float System1TimeoutMs,
	bool bTriggerHealthProbe)
{
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena) || !Arena->IsCallerAuthorizedForAdminConfig(this)) return;

	Arena->SetCloudAllowEmptyApiKeyEnabled(bAllowEmptyApiKey);
	if (System1TimeoutMs > 0.0f) Arena->SetSystem1HttpTimeoutMsRuntime(System1TimeoutMs);
	Arena->SwitchActiveLLMBackendMode(NewMode, EndpointUrl, ModelName, TransientApiKey);
	if (bTriggerHealthProbe && NewMode == EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint)
	{
		Arena->ProbeActiveEndpointHealth(false);
	}
}

bool AEGA_ProvingGroundsPlayerController::Server_SetShowcaseToggle_Validate(uint8 ToggleKind, bool /*bEnabled*/)
{
	return ToggleKind <= 5;
}

void AEGA_ProvingGroundsPlayerController::Server_SetShowcaseToggle_Implementation(uint8 ToggleKind, bool bEnabled)
{
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena) || !Arena->IsCallerAuthorizedForAdminConfig(this)) return;

	switch (ToggleKind)
	{
	case 0:
		Arena->SetMasterEmergentEngineEnabled(bEnabled);
		break;
	case 1:
		Arena->SetStructuredOutputsJsonSchemaEnabled(bEnabled);
		break;
	case 2:
		Arena->SetCloudAllowEmptyApiKeyEnabled(bEnabled);
		break;
	case 3:
		Arena->CycleSystem1BackendModeRuntime();
		break;
	case 4:
		Arena->ProbeActiveEndpointHealth(false);
		break;
	case 5:
		{
			const FEGA_FeatureConfig& Cfg = UEGA_DeveloperSettings::GetActiveConfig();
			Arena->SaveCloudEndpointSettingsPersistent(
				Cfg.CloudEndpoint.ApiBaseUrl,
				Cfg.CloudEndpoint.ModelName,
				Cfg.CloudEndpoint.bAllowEmptyApiKey,
				Cfg.SensoryAndAntiAbuse.System1BackendMode,
				Cfg.SensoryAndAntiAbuse.System1HttpTimeoutMs);
			break;
		}
	default:
		break;
	}
}

bool AEGA_ProvingGroundsPlayerController::Server_SelectBackendProfile_Validate(FName ProfileId, bool /*bTriggerHealthProbe*/)
{
	return !ProfileId.IsNone();
}

void AEGA_ProvingGroundsPlayerController::Server_SelectBackendProfile_Implementation(FName ProfileId, bool bTriggerHealthProbe)
{
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this);
	if (!IsValid(Arena)) return;
	Arena->SelectAllowedBackendProfileForCaller(this, ProfileId, bTriggerHealthProbe);
}

void AEGA_ProvingGroundsPlayerController::TagLastTurnTelemetrySample(bool bGoodSample)
{
	if (IsChatTextBoxFocused()) return;
	if (!IsValid(PlayerDialogueComponent)) return;

	PlayerDialogueComponent->Server_MarkLastTurnQuality(bGoodSample);

	if (AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(this))
	{
		Arena->PushShowcaseToast(
			bGoodSample
				? TEXT("[F8 打标] 最近一轮对话已标记为 GoodSample（SFT 正样本），已写入 .jsonl")
				: TEXT("[F9 打标] 最近一轮对话已标记为 BadSample（DPO 负样本），已写入 .jsonl"),
			bGoodSample ? FEGA_UIStyle::FPalette::Success : FEGA_UIStyle::FPalette::Danger,
			3.8f);
	}
}
