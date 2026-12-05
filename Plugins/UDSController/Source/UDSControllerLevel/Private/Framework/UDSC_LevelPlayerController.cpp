// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Framework/UDSC_LevelPlayerController.h"
#include "Actors/UDSC_LevelArenaBuilder.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "UI/UDSC_LevelControlCenterWidget.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "UI/UDSC_LevelRuntimeWidgets.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Camera/PlayerCameraManager.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Components/InputComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "Misc/App.h"
#include "Data/UDSC_UserSettings.h"

AUDSC_LevelPlayerController::AUDSC_LevelPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AUDSC_LevelPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (IsLocalController() && !IsRunningCommandlet() && !FApp::IsUnattended())
	{
		EnsureRuntimeWidgetsCreated();
		RefreshInputModeForModals();
	}
}

void AUDSC_LevelPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority())
	{
		ReleaseCalendarPauseTokenOnServer();
	}

	if (ControlCenterWidget)
	{
		ControlCenterWidget->OnRequestClose.RemoveAll(this);
		ControlCenterWidget->RemoveFromParent();
		ControlCenterWidget = nullptr;
	}
	if (CalendarForecastWidget)
	{
		CalendarForecastWidget->OnRequestClose.RemoveAll(this);
		CalendarForecastWidget->RemoveFromParent();
		CalendarForecastWidget = nullptr;
	}
	if (WeatherSettingsWidget)
	{
		WeatherSettingsWidget->OnRequestClose.RemoveAll(this);
		WeatherSettingsWidget->OnClosed.RemoveDynamic(this, &AUDSC_LevelPlayerController::HandleSettingsModalCloseRequested);
		WeatherSettingsWidget->RemoveFromParent();
		WeatherSettingsWidget = nullptr;
	}
	if (HUDWidget)
	{
		HUDWidget->RemoveFromParent();
		HUDWidget = nullptr;
	}

	bIsControlCenterOpen = false;
	bIsForecastOpen = false;
	bIsSettingsOpen = false;
	Super::EndPlay(EndPlayReason);
}

FName AUDSC_LevelPlayerController::MakeCalendarPauseTokenForPlayer(const APlayerState* InPlayerState)
{
	if (InPlayerState) return FName(*FString::Printf(TEXT("CalendarForecastModal_%d"), InPlayerState->GetPlayerId()));
	return FName(TEXT("CalendarForecastModal_Local"));
}

void AUDSC_LevelPlayerController::ReleaseCalendarPauseTokenOnServer()
{
	if (!HasAuthority()) return;

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			if (!ActiveCalendarPauseToken.IsNone())
			{
				TW->ServerSetClockPaused(ActiveCalendarPauseToken, false);
			}
			const FName CurrentPlayerToken = MakeCalendarPauseTokenForPlayer(PlayerState);
			if (CurrentPlayerToken != ActiveCalendarPauseToken)
			{
				TW->ServerSetClockPaused(CurrentPlayerToken, false);
			}
		}
	}
	ActiveCalendarPauseToken = NAME_None;
}

void AUDSC_LevelPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (const AUDSC_LevelPlayerState* LPS = GetPlayerState<AUDSC_LevelPlayerState>())
	{
		if (LPS->IsWantsToSleep())
		{
			bObservedServerSleeping = true;
			bLocalSleepModeActive = true;
		}
		else if (bObservedServerSleeping)
		{
			bObservedServerSleeping = false;
			bLocalSleepModeActive = false;
		}
	}

	if (IsLocalController())
	{
		UpdateInteractionFocus();
	}
}

void AUDSC_LevelPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleControlCenter).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleCalendarForecastUI).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleCalendarForecastUI).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::O, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleWeatherSettingsUI).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleWeatherSettingsUI).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleDisplayLanguage).bExecuteWhenPaused = true;
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AUDSC_LevelPlayerController::TryInteractWithFocusedActor);
	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AUDSC_LevelPlayerController::TryInteractWithFocusedActor);
	InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AUDSC_LevelPlayerController::ToggleQuickClockPause);
	InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AUDSC_LevelPlayerController::RequestAdvanceNextDay);

	using FTeleportKeyHandler = void (AUDSC_LevelPlayerController::*)();
	struct FZoneTeleportKeyBinding
	{
		FKey PrimaryKey;
		FKey NumPadKey;
		FTeleportKeyHandler Handler;
	};
	const FZoneTeleportKeyBinding ZoneBindings[] = {
		{ EKeys::Zero,  EKeys::NumPadZero,  &AUDSC_LevelPlayerController::TeleportToZone0 },
		{ EKeys::One,   EKeys::NumPadOne,   &AUDSC_LevelPlayerController::TeleportToZone1 },
		{ EKeys::Two,   EKeys::NumPadTwo,   &AUDSC_LevelPlayerController::TeleportToZone2 },
		{ EKeys::Three, EKeys::NumPadThree, &AUDSC_LevelPlayerController::TeleportToZone3 },
		{ EKeys::Four,  EKeys::NumPadFour,  &AUDSC_LevelPlayerController::TeleportToZone4 },
		{ EKeys::Five,  EKeys::NumPadFive,  &AUDSC_LevelPlayerController::TeleportToZone5 },
		{ EKeys::Six,   EKeys::NumPadSix,   &AUDSC_LevelPlayerController::TeleportToZone6 },
		{ EKeys::Seven, EKeys::NumPadSeven, &AUDSC_LevelPlayerController::TeleportToZone7 },
		{ EKeys::Eight, EKeys::NumPadEight, &AUDSC_LevelPlayerController::TeleportToZone8 }
	};
	for (const FZoneTeleportKeyBinding& Binding : ZoneBindings)
	{
		InputComponent->BindKey(Binding.PrimaryKey, IE_Pressed, this, Binding.Handler);
		InputComponent->BindKey(Binding.NumPadKey, IE_Pressed, this, Binding.Handler);
	}
}

void AUDSC_LevelPlayerController::EnsureRuntimeWidgetsCreated()
{
	if (!IsLocalController()) return;

	if (!HUDWidget)
	{
		HUDWidget = CreateWidget<UUDSC_LevelHUDWidget>(this, UUDSC_LevelHUDWidget::StaticClass());
		if (HUDWidget && !IsRunningCommandlet() && !FApp::IsUnattended())
		{
			HUDWidget->AddToViewport(0);
		}
	}

	if (!ControlCenterWidget)
	{
		ControlCenterWidget = CreateWidget<UUDSC_LevelControlCenterWidget>(this, UUDSC_LevelControlCenterWidget::StaticClass());
		if (ControlCenterWidget)
		{
			ControlCenterWidget->OnRequestClose.RemoveAll(this);
			ControlCenterWidget->OnRequestClose.AddUObject(this, &AUDSC_LevelPlayerController::HandleControlCenterCloseRequested);
			if (!IsRunningCommandlet() && !FApp::IsUnattended())
			{
				ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
				ControlCenterWidget->AddToViewport(20);
			}
		}
	}

	if (!CalendarForecastWidget)
	{
		CalendarForecastWidget = CreateWidget<UUDSC_LevelCalendarForecastWidget>(this, UUDSC_LevelCalendarForecastWidget::StaticClass());
		if (CalendarForecastWidget)
		{
			CalendarForecastWidget->OnRequestClose.RemoveAll(this);
			CalendarForecastWidget->OnRequestClose.AddUObject(this, &AUDSC_LevelPlayerController::HandleForecastModalCloseRequested);
			if (!IsRunningCommandlet() && !FApp::IsUnattended())
			{
				CalendarForecastWidget->SetVisibility(ESlateVisibility::Collapsed);
				CalendarForecastWidget->AddToViewport(30);
			}
		}
	}

	if (!WeatherSettingsWidget)
	{
		WeatherSettingsWidget = CreateWidget<UUDSC_LevelWeatherSettingsWidget>(this, UUDSC_LevelWeatherSettingsWidget::StaticClass());
		if (WeatherSettingsWidget)
		{
			WeatherSettingsWidget->OnRequestClose.RemoveAll(this);
			WeatherSettingsWidget->OnRequestClose.AddUObject(this, &AUDSC_LevelPlayerController::HandleSettingsModalCloseRequested);
			WeatherSettingsWidget->OnClosed.RemoveDynamic(this, &AUDSC_LevelPlayerController::HandleSettingsModalCloseRequested);
			WeatherSettingsWidget->OnClosed.AddDynamic(this, &AUDSC_LevelPlayerController::HandleSettingsModalCloseRequested);
			if (!IsRunningCommandlet() && !FApp::IsUnattended())
			{
				WeatherSettingsWidget->SetVisibility(ESlateVisibility::Collapsed);
				WeatherSettingsWidget->AddToViewport(35);
			}
		}
	}
}

void AUDSC_LevelPlayerController::SetControlCenterOpen(bool bOpen, int32 TabIndex)
{
	EnsureRuntimeWidgetsCreated();
	if (bOpen)
	{
		if (bIsForecastOpen) SetCalendarForecastOpen(false);
		if (bIsSettingsOpen) SetWeatherSettingsOpen(false);

		bIsControlCenterOpen = true;
		if (ControlCenterWidget)
		{
			if (TabIndex >= 0) ControlCenterWidget->SetActiveTab(TabIndex);
			ControlCenterWidget->RefreshControlCenterData();
			ControlCenterWidget->SetVisibility(ESlateVisibility::Visible);
		}
	}
	else
	{
		bIsControlCenterOpen = false;
		if (ControlCenterWidget)
		{
			ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	UpdateInputModeForVisiblePanels();
}

void AUDSC_LevelPlayerController::ToggleControlCenter()
{
	EnsureRuntimeWidgetsCreated();
	if (bIsControlCenterOpen) SetControlCenterOpen(false);
	else SetControlCenterOpen(true, ControlCenterWidget ? ControlCenterWidget->GetActiveTab() : 0);
}

void AUDSC_LevelPlayerController::OpenControlCenterAtTab(int32 TabIndex)
{
	SetControlCenterOpen(true, TabIndex);
}

void AUDSC_LevelPlayerController::CloseControlCenter()
{
	SetControlCenterOpen(false);
}

void AUDSC_LevelPlayerController::SetCalendarForecastOpen(bool bOpen)
{
	EnsureRuntimeWidgetsCreated();
	if (bOpen == bIsForecastOpen)
	{
		if (bOpen && CalendarForecastWidget)
		{
			CalendarForecastWidget->OpenForCurrentDate();
			CalendarForecastWidget->SetVisibility(ESlateVisibility::Visible);
		}
		UpdateInputModeForVisiblePanels();
		return;
	}

	if (bOpen)
	{
		if (bIsControlCenterOpen) SetControlCenterOpen(false);
		if (bIsSettingsOpen) SetWeatherSettingsOpen(false);

		bIsForecastOpen = true;
		if (CalendarForecastWidget)
		{
			CalendarForecastWidget->OpenForCurrentDate();
			CalendarForecastWidget->SetVisibility(ESlateVisibility::Visible);
		}
		Server_SetPauseToken(MakeCalendarPauseTokenForPlayer(PlayerState), true);
	}
	else
	{
		bIsForecastOpen = false;
		if (CalendarForecastWidget)
		{
			CalendarForecastWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
		const FName ReleaseToken = !ActiveCalendarPauseToken.IsNone() ? ActiveCalendarPauseToken : MakeCalendarPauseTokenForPlayer(PlayerState);
		Server_SetPauseToken(ReleaseToken, false);
	}
	UpdateInputModeForVisiblePanels();
}

void AUDSC_LevelPlayerController::ToggleCalendarForecastUI()
{
	SetCalendarForecastOpen(!bIsForecastOpen);
}

void AUDSC_LevelPlayerController::CloseCalendarForecastUI()
{
	SetCalendarForecastOpen(false);
}

void AUDSC_LevelPlayerController::SetWeatherSettingsOpen(bool bOpen)
{
	EnsureRuntimeWidgetsCreated();
	if (bOpen == bIsSettingsOpen)
	{
		if (bOpen && WeatherSettingsWidget)
		{
			WeatherSettingsWidget->LoadSettings();
			WeatherSettingsWidget->SetVisibility(ESlateVisibility::Visible);
		}
		UpdateInputModeForVisiblePanels();
		return;
	}

	if (bOpen)
	{
		if (bIsControlCenterOpen) SetControlCenterOpen(false);
		if (bIsForecastOpen) SetCalendarForecastOpen(false);

		bIsSettingsOpen = true;
		if (WeatherSettingsWidget)
		{
			WeatherSettingsWidget->LoadSettings();
			WeatherSettingsWidget->SetVisibility(ESlateVisibility::Visible);
		}
	}
	else
	{
		bIsSettingsOpen = false;
		if (WeatherSettingsWidget)
		{
			WeatherSettingsWidget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	UpdateInputModeForVisiblePanels();
}

void AUDSC_LevelPlayerController::ToggleWeatherSettingsUI()
{
	SetWeatherSettingsOpen(!bIsSettingsOpen);
}

void AUDSC_LevelPlayerController::CloseWeatherSettingsUI()
{
	SetWeatherSettingsOpen(false);
}

void AUDSC_LevelPlayerController::HandleControlCenterCloseRequested()
{
	SetControlCenterOpen(false);
}

void AUDSC_LevelPlayerController::HandleForecastModalCloseRequested()
{
	SetCalendarForecastOpen(false);
}

void AUDSC_LevelPlayerController::HandleSettingsModalCloseRequested()
{
	SetWeatherSettingsOpen(false);
}

void AUDSC_LevelPlayerController::UpdateInputModeForVisiblePanels()
{
	const bool bAnyModalOpen = IsAnyModalOpen();
	bShowMouseCursor = bAnyModalOpen;

	if (bAnyModalOpen)
	{
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(GetPawn()))
		{
			Char->ResetSprintSpeed();
		}
	}

	if (IsRunningCommandlet() || FApp::IsUnattended()) return;

	if (bAnyModalOpen)
	{
		UUserWidget* ActiveModal = nullptr;
		if (bIsControlCenterOpen && ControlCenterWidget) ActiveModal = ControlCenterWidget;
		else if (bIsForecastOpen && CalendarForecastWidget) ActiveModal = CalendarForecastWidget;
		else if (bIsSettingsOpen && WeatherSettingsWidget) ActiveModal = WeatherSettingsWidget;

		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		if (ActiveModal)
		{
			Mode.SetWidgetToFocus(ActiveModal->TakeWidget());
		}
		SetInputMode(Mode);

		if (ActiveModal)
		{
			ActiveModal->SetKeyboardFocus();
		}
	}
	else
	{
		FInputModeGameOnly Mode;
		SetInputMode(Mode);
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
}

void AUDSC_LevelPlayerController::ToggleDisplayLanguage()
{
	bUseChineseLanguage = !bUseChineseLanguage;
	if (!HasAuthority()) Server_SetDisplayLanguage(bUseChineseLanguage);
	if (HUDWidget) HUDWidget->RefreshLanguage(bUseChineseLanguage);
	if (ControlCenterWidget) ControlCenterWidget->RefreshLanguage(bUseChineseLanguage);
	if (CalendarForecastWidget) CalendarForecastWidget->RefreshLanguage(bUseChineseLanguage);
	if (WeatherSettingsWidget) WeatherSettingsWidget->RefreshLanguage(bUseChineseLanguage);

	AUDSC_LevelArenaBuilder::RefreshWorldArenaLanguage(GetWorld(), bUseChineseLanguage);

	ShowToastMessage(
		bUseChineseLanguage
			? TEXT("已切换为中文界面与 3D 展板")
			: TEXT("Switched UI & 3D Signboards to English"));
}

void AUDSC_LevelPlayerController::Server_SetDisplayLanguage_Implementation(bool bInUseChinese)
{
	bUseChineseLanguage = bInUseChinese;
}

void AUDSC_LevelPlayerController::ShowToastMessage(const FString& InMessage, const FLinearColor& InColor)
{
	EnsureRuntimeWidgetsCreated();
	if (HUDWidget) HUDWidget->ShowActionToast(InMessage, InColor);
	if (ControlCenterWidget) ControlCenterWidget->SetStatusFeedback(InMessage, InColor);
}

static bool TryResolveInteractablePrompt(AActor* HitActor, bool bUseChinese, bool bViewerIsSleeping, AActor*& OutInteractActor, FString& OutPrompt)
{
	if (!IsValid(HitActor)) return false;

	if (AUDSC_LevelInteractPedestal* Pedestal = Cast<AUDSC_LevelInteractPedestal>(HitActor))
	{
		OutInteractActor = Pedestal;
		OutPrompt = Pedestal->GetPromptText(bUseChinese);
		return true;
	}
	if (AUDSC_LevelTeleportPillar* Pillar = Cast<AUDSC_LevelTeleportPillar>(HitActor))
	{
		OutInteractActor = Pillar;
		OutPrompt = Pillar->GetPromptText(bUseChinese);
		return true;
	}
	if (AUDSC_LevelCalendarForecastActor* Board = Cast<AUDSC_LevelCalendarForecastActor>(HitActor))
	{
		OutInteractActor = Board;
		OutPrompt = Board->GetPromptText(bUseChinese);
		return true;
	}
	if (AUDSC_LevelBedExhibitActor* BedExhibit = Cast<AUDSC_LevelBedExhibitActor>(HitActor))
	{
		OutInteractActor = BedExhibit;
		OutPrompt = BedExhibit->GetPromptText(bUseChinese, bViewerIsSleeping);
		return true;
	}
	if (AUDSC_BedActor* Bed = Cast<AUDSC_BedActor>(HitActor))
	{
		OutInteractActor = Bed;
		OutPrompt = bUseChinese ? TEXT("[F/E] 上床入睡 / 起床") : TEXT("[F/E] Enter / Leave Bed");
		return true;
	}
	return false;
}

void AUDSC_LevelPlayerController::UpdateInteractionFocus()
{
	FocusedInteractActor = nullptr;
	FString PromptStr;

	if (IsAnyModalOpen())
	{
		if (HUDWidget)
		{
			HUDWidget->SetInteractionPrompt(TEXT(""));
			HUDWidget->SetCrosshairVisible(false, false);
		}
		return;
	}

	const bool bViewerSleeping = IsLocalPlayerSleeping();
	UWorld* World = GetWorld();
	if (PlayerCameraManager && World)
	{
		const FVector Start = PlayerCameraManager->GetCameraLocation();
		const FVector End = Start + PlayerCameraManager->GetCameraRotation().Vector() * FMath::Max(200.0f, InteractionTraceDistance);

		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(UDSCLevelInteractTrace), false, GetPawn());
		AActor* ResolvedActor = nullptr;
		bool bResolved = false;

		if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
		{
			bResolved = TryResolveInteractablePrompt(Hit.GetActor(), bUseChineseLanguage, bViewerSleeping, ResolvedActor, PromptStr);
		}

		if (!bResolved && InteractionSweepRadius > 1.0f)
		{
			FHitResult SweepHit;
			if (World->SweepSingleByChannel(
				SweepHit,
				Start,
				End,
				FQuat::Identity,
				ECC_Visibility,
				FCollisionShape::MakeSphere(InteractionSweepRadius),
				Params))
			{
				bResolved = TryResolveInteractablePrompt(SweepHit.GetActor(), bUseChineseLanguage, bViewerSleeping, ResolvedActor, PromptStr);
			}
		}

		if (bResolved && ResolvedActor)
		{
			FocusedInteractActor = ResolvedActor;
		}
	}

	if (HUDWidget)
	{
		HUDWidget->SetInteractionPrompt(PromptStr);
		HUDWidget->SetCrosshairVisible(true, FocusedInteractActor.IsValid());
	}
}

void AUDSC_LevelPlayerController::TryInteractWithFocusedActor()
{
	if (IsAnyModalOpen()) return;

	AActor* Target = FocusedInteractActor.Get();
	if (!Target)
	{
		if (IsLocalPlayerSleeping())
		{
			RequestLeaveBed();
		}
		return;
	}

	if (AUDSC_BedActor* Bed = Cast<AUDSC_BedActor>(Target))
	{
		if (IsLocalPlayerSleeping()) RequestLeaveBed();
		else RequestEnterBedAt(Bed);
		return;
	}

	if (IsLocalPlayerSleeping())
	{
		RequestLeaveBed();
		return;
	}

	if (AUDSC_LevelInteractPedestal* Pedestal = Cast<AUDSC_LevelInteractPedestal>(Target))
	{
		Pedestal->Interact(this);
	}
	else if (AUDSC_LevelTeleportPillar* Pillar = Cast<AUDSC_LevelTeleportPillar>(Target))
	{
		Pillar->Interact(this);
	}
	else if (AUDSC_LevelCalendarForecastActor* Board = Cast<AUDSC_LevelCalendarForecastActor>(Target))
	{
		ToggleCalendarForecastUI();
	}
}

void AUDSC_LevelPlayerController::RequestEnterBedAt(AUDSC_BedActor* BedActor)
{
	if (!IsValid(BedActor)) return;
	bLocalSleepModeActive = true;
	Server_SetSleepAtBed(BedActor, true);
}

void AUDSC_LevelPlayerController::RequestLeaveBed()
{
	bLocalSleepModeActive = false;
	bObservedServerSleeping = false;
	Server_SetSleepAtBed(nullptr, false);
}

void AUDSC_LevelPlayerController::ClientSetSleepModeInputActive_Implementation(bool bActive)
{
	ApplySleepModeInputActivePayload(bActive);
}

void AUDSC_LevelPlayerController::ApplySleepModeInputActivePayload(bool bActive)
{
	bLocalSleepModeActive = bActive;
	if (!bActive) bObservedServerSleeping = false;
}

bool AUDSC_LevelPlayerController::IsLocalPlayerSleeping() const
{
	if (const AUDSC_LevelPlayerState* LPS = GetPlayerState<AUDSC_LevelPlayerState>())
	{
		if (LPS->IsWantsToSleep()) return true;
	}
	return bLocalSleepModeActive;
}

void AUDSC_LevelPlayerController::ExecutePedestalAction(EUDSC_PedestalActionType ActionType, AUDSC_LevelInteractPedestal* OptionalPedestal)
{
	// Handle local client modal / sensor / user settings actions immediately
	switch (ActionType)
	{
	case EUDSC_PedestalActionType::OpenControlCenter:
		OpenControlCenterAtTab(0);
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::OpenCalendarForecast:
		ToggleCalendarForecastUI();
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::OpenWeatherSettings:
		ToggleWeatherSettingsUI();
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Sensor_ToggleMockSensorOverride:
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(GetPawn()))
		{
			if (UUDSC_WeatherSensorComponent* Sensor = Char->GetWeatherSensorComponent())
			{
				Char->bMockSensorActive = !Char->bMockSensorActive;
				FUDSC_LocalWeatherSample MockS;
				MockS.TemperatureCelsius = -12.5f;
				MockS.Wetness = 0.85f;
				MockS.DirectRainHit = 0.0f;
				MockS.WindExposure = 0.95f;
				MockS.InteriorAlpha = 1.0f;
				MockS.bValid = true;
				Sensor->SetMockMode(Char->bMockSensorActive, MockS);
				ShowToastMessage(bUseChineseLanguage
					? FString::Printf(TEXT("局部气象传感器模拟模式 -> %s"), Char->bMockSensorActive ? TEXT("已开启 (-12.5°C, 室内遮蔽)") : TEXT("已关闭 (恢复实时环境采样)"))
					: FString::Printf(TEXT("Local WeatherSensor Mock Mode -> %s"), Char->bMockSensorActive ? TEXT("ENABLED (-12.5C, Sheltered)") : TEXT("DISABLED (Live World Query)")));
			}
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Sensor_ApplyFrostFeedback:
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(GetPawn()))
		{
			Char->SetManualScreenThermalFeedback(0.85f, 0.0f);
			ShowToastMessage(
				bUseChineseLanguage ? TEXT("已应用屏幕寒霜视觉反馈 (结霜强度 = 0.85)") : TEXT("Applied Local Screen Frost Feedback (FrostAlpha = 0.85)"),
				FLinearColor(0.35f, 0.85f, 1.0f, 1.0f));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Sensor_ApplyHeatFeedback:
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(GetPawn()))
		{
			Char->SetManualScreenThermalFeedback(0.0f, 0.85f);
			ShowToastMessage(
				bUseChineseLanguage ? TEXT("已应用屏幕热浪视觉反馈 (热浪强度 = 0.85)") : TEXT("Applied Local Screen Heat Distortion Feedback (HeatAlpha = 0.85)"),
				FLinearColor(1.0f, 0.55f, 0.25f, 1.0f));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Sensor_ClearThermalFeedback:
		if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(GetPawn()))
		{
			Char->ClearManualScreenThermalFeedback();
			ShowToastMessage(
				bUseChineseLanguage ? TEXT("已清除屏幕冷热视觉反馈 (寒霜=0.0, 热浪=0.0)") : TEXT("Cleared Local Screen Thermal Feedback (Frost=0.0, Heat=0.0)"));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Scalability_PresetLow:
	case EUDSC_PedestalActionType::Scalability_PresetMedium:
	case EUDSC_PedestalActionType::Scalability_PresetHigh:
	case EUDSC_PedestalActionType::Scalability_PresetEpic:
		if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
		{
			EUDSC_WeatherQualityPreset Preset = EUDSC_WeatherQualityPreset::High;
			const TCHAR* PresetLabelZh = TEXT("高");
			const TCHAR* PresetLabelEn = TEXT("High");
			if (ActionType == EUDSC_PedestalActionType::Scalability_PresetLow) { Preset = EUDSC_WeatherQualityPreset::Low; PresetLabelZh = TEXT("低"); PresetLabelEn = TEXT("Low"); }
			else if (ActionType == EUDSC_PedestalActionType::Scalability_PresetMedium) { Preset = EUDSC_WeatherQualityPreset::Medium; PresetLabelZh = TEXT("中"); PresetLabelEn = TEXT("Medium"); }
			else if (ActionType == EUDSC_PedestalActionType::Scalability_PresetEpic) { Preset = EUDSC_WeatherQualityPreset::Epic; PresetLabelZh = TEXT("史诗"); PresetLabelEn = TEXT("Epic"); }
			US->ApplyQualityPreset(Preset);
			US->ValidateAndClampSettings();
			US->SaveUserSettings();
			if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this)) Subsys->ApplyUserSettings(US);
			ShowToastMessage(bUseChineseLanguage
				? FString::Printf(TEXT("已应用气象画质预设 -> %s (粒子倍率=%.2f, 体积雾=%s)"), PresetLabelZh, US->ParticleDensityScale, US->bEnableVolumetricFog ? TEXT("开启") : TEXT("关闭"))
				: FString::Printf(TEXT("Applied UDSC UserSettings Quality Preset -> %s (ParticleScale=%.2f, Fog=%s)"), PresetLabelEn, US->ParticleDensityScale, US->bEnableVolumetricFog ? TEXT("ON") : TEXT("OFF")));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Scalability_TogglePhotosensitiveClamp:
		if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
		{
			US->bReduceLightningFlashes = !US->bReduceLightningFlashes;
			US->ValidateAndClampSettings();
			US->SaveUserSettings();
			if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this)) Subsys->ApplyUserSettings(US);
			ShowToastMessage(bUseChineseLanguage
				? FString::Printf(TEXT("光敏防闪保护 -> %s"), US->bReduceLightningFlashes ? TEXT("已开启 (闪电闪光限制 <= 0.10)") : TEXT("已关闭 (恢复全强度闪光)"))
				: FString::Printf(TEXT("Photosensitive Protection (bReduceLightningFlashes) -> %s"), US->bReduceLightningFlashes ? TEXT("ON (Lightning Flash clamped <= 0.10)") : TEXT("OFF (Full Flash Intensity)")));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	case EUDSC_PedestalActionType::Scalability_ToggleVolumetricFog:
		if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
		{
			US->bEnableVolumetricFog = !US->bEnableVolumetricFog;
			US->ValidateAndClampSettings();
			US->SaveUserSettings();
			if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this)) Subsys->ApplyUserSettings(US);
			ShowToastMessage(bUseChineseLanguage
				? FString::Printf(TEXT("环境体积雾 -> %s"), US->bEnableVolumetricFog ? TEXT("已开启") : TEXT("已关闭"))
				: FString::Printf(TEXT("Volumetric Fog -> %s"), US->bEnableVolumetricFog ? TEXT("ENABLED") : TEXT("DISABLED")));
		}
		if (OptionalPedestal) Server_ExecutePedestalAction(ActionType, OptionalPedestal);
		return;
	default:
		break;
	}

	Server_ExecutePedestalAction(ActionType, OptionalPedestal);
}

void AUDSC_LevelPlayerController::TeleportToZoneByIndex(int32 ZoneIndex)
{
	const int32 ClampedZone = FMath::Clamp(ZoneIndex, 0, 8);
	if (HasAuthority())
	{
		Server_TeleportToZone_Implementation(ClampedZone);
		return;
	}
	Server_TeleportToZone(ClampedZone);
}

void AUDSC_LevelPlayerController::TeleportPlayer(const FVector& TargetLocation, const FRotator& TargetRotation, const FString& ZoneLabel)
{
	if (HasAuthority())
	{
		Server_TeleportPlayer_Implementation(TargetLocation, TargetRotation, ZoneLabel);
		return;
	}
	Server_TeleportPlayer(TargetLocation, TargetRotation, ZoneLabel);
}

bool AUDSC_LevelPlayerController::CanTriggerOverlapTeleport(double CooldownSeconds) const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	return (World->GetTimeSeconds() - LastTeleportServerTime) >= CooldownSeconds;
}

void AUDSC_LevelPlayerController::RecordTeleportTimestamp()
{
	if (const UWorld* World = GetWorld()) LastTeleportServerTime = World->GetTimeSeconds();
}

bool AUDSC_LevelPlayerController::PassesRemoteRpcRateLimit(double WindowSeconds, int32 MaxBurst)
{
	if (IsLocalController() || GetNetMode() == NM_Standalone) return true;
	const UWorld* World = GetWorld();
	if (!World) return false;
	const double Now = World->GetTimeSeconds();
	if ((Now - RemoteRpcWindowStartTime) > WindowSeconds)
	{
		RemoteRpcWindowStartTime = Now;
		RemoteRpcWindowCount = 0;
	}
	++RemoteRpcWindowCount;
	return RemoteRpcWindowCount <= MaxBurst;
}

void AUDSC_LevelPlayerController::ExecuteServerTeleport(
	const FVector& TargetLocation,
	const FRotator& TargetRotation,
	const FString& ZoneLabel)
{
	// Record before moving the pawn so synchronous overlap callbacks cannot bounce back to another pillar.
	RecordTeleportTimestamp();

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			if (TW->IsPlayerWaitingForSleep(PlayerState))
			{
				TW->ServerSetPlayerWantsToSleepAtBed(this, false, FGuid(), nullptr);
				ClientSetSleepModeInputActive(false);
			}
		}
	}

	FVector FinalLocation = TargetLocation;
	if (APawn* P = GetPawn())
	{
		P->ConsumeMovementInputVector();
		bool bTeleported = P->TeleportTo(TargetLocation, TargetRotation, false, false);
		if (!bTeleported)
		{
			// Try collision-safe radial offsets around landing pad so co-op players never overlap capsules.
			for (int32 Step = 0; Step < 8 && !bTeleported; ++Step)
			{
				const float AngleRad = FMath::DegreesToRadians(Step * 45.0f);
				const FVector Candidate = TargetLocation + FVector(FMath::Cos(AngleRad) * 110.0f, FMath::Sin(AngleRad) * 110.0f, 20.0f);
				if (P->TeleportTo(Candidate, TargetRotation, false, false))
				{
					FinalLocation = Candidate;
					bTeleported = true;
				}
			}
		}
		if (!bTeleported && !P->TeleportTo(TargetLocation, TargetRotation, false, true))
		{
			P->SetActorLocationAndRotation(TargetLocation, TargetRotation, false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (ACharacter* Char = Cast<ACharacter>(P))
		{
			if (UCharacterMovementComponent* MoveComp = Char->GetCharacterMovement())
			{
				MoveComp->StopMovementImmediately();
				MoveComp->OnTeleported();
			}
		}
	}
	SetControlRotation(TargetRotation);
	ClientSetRotation(TargetRotation, true);

	const FString ToastMsg = bUseChineseLanguage
		? FString::Printf(TEXT("已传送 -> %s (%.0f, %.0f, %.0f)"), *ZoneLabel, FinalLocation.X, FinalLocation.Y, FinalLocation.Z)
		: FString::Printf(TEXT("Teleported -> %s (%.0f, %.0f, %.0f)"), *ZoneLabel, FinalLocation.X, FinalLocation.Y, FinalLocation.Z);
	Client_NotifyActionResult(ToastMsg, FLinearColor(0.3f, 0.88f, 1.0f, 1.0f));
}

void AUDSC_LevelPlayerController::ToggleQuickClockPause()
{
	if (IsAnyModalOpen()) return;
	Server_TogglePauseToken(FName(TEXT("Hotkey_P")));
}

void AUDSC_LevelPlayerController::RequestAdvanceNextDay()
{
	if (IsAnyModalOpen()) return;
	Server_AdvanceToNextDay();
}

// ============================================================================
// Server RPC Implementations
// ============================================================================

void AUDSC_LevelPlayerController::Server_ExecutePedestalAction_Implementation(
	EUDSC_PedestalActionType ActionType,
	AUDSC_LevelInteractPedestal* OptionalPedestal)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (static_cast<uint8>(ActionType) > static_cast<uint8>(EUDSC_PedestalActionType::Heat_RelightOutdoorBrazier)) return;

	if (IsValid(OptionalPedestal) && OptionalPedestal->GetWorld() == GetWorld())
	{
		OptionalPedestal->InteractCount++;
	}

	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		const FString Result = LevelGS->ExecuteServerAction(ActionType, bUseChineseLanguage);
		if (!Result.IsEmpty())
		{
			Client_NotifyActionResult(Result, FLinearColor(0.25f, 0.95f, 0.55f, 1.0f));
		}
	}
}

void AUDSC_LevelPlayerController::Server_TeleportToZone_Implementation(int32 ZoneIndex)
{
	if (!PassesRemoteRpcRateLimit()) return;
	FString LabelZh, LabelEn;
	const FTransform Dest = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(FMath::Clamp(ZoneIndex, 0, 8), LabelZh, LabelEn);
	ExecuteServerTeleport(Dest.GetLocation(), Dest.Rotator(), bUseChineseLanguage ? LabelZh : LabelEn);
}

void AUDSC_LevelPlayerController::Server_TeleportPlayer_Implementation(
	FVector TargetLocation,
	FRotator TargetRotation,
	const FString& ZoneLabel)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (TargetLocation.ContainsNaN() || TargetRotation.ContainsNaN()) return;
	if (TargetLocation.SizeSquared2D() > FMath::Square(25000.0f) || FMath::Abs(TargetLocation.Z) > 5000.0f) return;

	const FString SafeLabel = ZoneLabel.Left(128);
	ExecuteServerTeleport(TargetLocation, TargetRotation.GetNormalized(), SafeLabel);
}

void AUDSC_LevelPlayerController::Server_SetTimeOfDay_Implementation(float NewTimeOfDay)
{
	if (!PassesRemoteRpcRateLimit() || !FMath::IsFinite(NewTimeOfDay)) return;
	const float ClampedTime = FMath::Clamp(NewTimeOfDay, 0.0f, 2600.0f);
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			TW->ServerSetTimeOfDay(ClampedTime);
			const FString WeatherStr = FUDSC_LevelFontUtils::LocalizeWeatherPresetName(TW->GetWeatherPresetId(), bUseChineseLanguage);
			const FString ToastMsg = bUseChineseLanguage
				? FString::Printf(TEXT("当前时刻 -> %.0f | 天气=%s (%.1f°C)"),
					TW->GetTimeOfDay(), *WeatherStr, TW->GetState().CurrentTemperatureCelsius)
				: FString::Printf(TEXT("TimeOfDay -> %.0f | Weather=%s (%.1fC)"),
					TW->GetTimeOfDay(), *WeatherStr, TW->GetState().CurrentTemperatureCelsius);
			Client_NotifyActionResult(ToastMsg, FLinearColor(0.35f, 0.92f, 0.65f, 1.0f));
		}
	}
}

void AUDSC_LevelPlayerController::Server_SetClockWindowAndCadence_Implementation(
	float StartTime,
	float StopTime,
	float FullDaySeconds,
	float CadenceMinutes,
	float TimeSpeed,
	bool bAdvancementEnabled)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (!FMath::IsFinite(StartTime) || !FMath::IsFinite(StopTime) || !FMath::IsFinite(FullDaySeconds)
		|| !FMath::IsFinite(CadenceMinutes) || !FMath::IsFinite(TimeSpeed))
	{
		return;
	}

	const float ClampedStart = FMath::Clamp(StartTime, 0.0f, 2359.0f);
	const float ClampedStop = FMath::Clamp(StopTime, ClampedStart + 10.0f, 2600.0f);
	const float ClampedFullDay = FMath::Clamp(FullDaySeconds, 10.0f, 86400.0f);
	const float ClampedCadence = FMath::Clamp(CadenceMinutes, 1.0f, 120.0f);
	const float ClampedSpeed = FMath::Clamp(TimeSpeed, 0.05f, 100.0f);

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			TW->ServerSetClockWindow(ClampedStart, ClampedStop, true, ClampedFullDay, ClampedCadence);
			TW->ServerSetTimeSpeed(ClampedSpeed);
			TW->ServerSetClockAdvancementEnabled(bAdvancementEnabled);
		}
	}
}

void AUDSC_LevelPlayerController::Server_TogglePauseToken_Implementation(FName ReasonToken)
{
	if (!PassesRemoteRpcRateLimit() || ReasonToken.IsNone()) return;
	const FString TokenStr = ReasonToken.ToString();
	if (TokenStr.Len() > 64) return;
	// Prevent remote clients from toggling another player's per-player calendar pause token.
	const FName EffectiveToken = TokenStr.StartsWith(TEXT("CalendarForecastModal"))
		? MakeCalendarPauseTokenForPlayer(PlayerState)
		: ReasonToken;

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			const bool bCurrentlyHas = TW->HasPauseReason(EffectiveToken);
			TW->ServerSetClockPaused(EffectiveToken, !bCurrentlyHas);
			if (TokenStr.StartsWith(TEXT("CalendarForecastModal")))
			{
				ActiveCalendarPauseToken = !bCurrentlyHas ? EffectiveToken : NAME_None;
			}
			const FString ToastMsg = bUseChineseLanguage
				? FString::Printf(TEXT("暂停令牌 '%s' -> %s | 时钟暂停=%s (当前令牌数=%d)"),
					*EffectiveToken.ToString(),
					!bCurrentlyHas ? TEXT("已添加") : TEXT("已移除"),
					TW->IsClockPaused() ? TEXT("是") : TEXT("否"),
					TW->GetActivePauseReasons().Num())
				: FString::Printf(TEXT("Pause Token '%s' -> %s | ClockPaused=%s (Active Tokens=%d)"),
					*EffectiveToken.ToString(),
					!bCurrentlyHas ? TEXT("ADDED") : TEXT("REMOVED"),
					TW->IsClockPaused() ? TEXT("TRUE") : TEXT("FALSE"),
					TW->GetActivePauseReasons().Num());
			Client_NotifyActionResult(ToastMsg, FLinearColor(1.0f, 0.85f, 0.35f, 1.0f));
		}
	}
}

void AUDSC_LevelPlayerController::Server_SetPauseToken_Implementation(FName ReasonToken, bool bPaused)
{
	if (!PassesRemoteRpcRateLimit() || ReasonToken.IsNone()) return;
	const FString TokenStr = ReasonToken.ToString();
	if (TokenStr.Len() > 64) return;

	FName EffectiveToken = ReasonToken;
	const bool bIsCalendarModalToken = TokenStr.StartsWith(TEXT("CalendarForecastModal"));
	if (bIsCalendarModalToken)
	{
		EffectiveToken = MakeCalendarPauseTokenForPlayer(PlayerState);
	}

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			if (bIsCalendarModalToken)
			{
				if (!bPaused && !ActiveCalendarPauseToken.IsNone() && ActiveCalendarPauseToken != EffectiveToken)
				{
					TW->ServerSetClockPaused(ActiveCalendarPauseToken, false);
				}
				ActiveCalendarPauseToken = bPaused ? EffectiveToken : NAME_None;
			}
			TW->ServerSetClockPaused(EffectiveToken, bPaused);
		}
	}
}

void AUDSC_LevelPlayerController::Server_SetSleepAtBed_Implementation(AUDSC_BedActor* BedActor, bool bWantsToSleep)
{
	if (!PassesRemoteRpcRateLimit()) return;
	AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this);
	if (!GS) return;
	UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent();
	if (!TW) return;

	if (bWantsToSleep)
	{
		if (TW->IsSleepBlocked())
		{
			ClientSetSleepModeInputActive(TW->IsPlayerWaitingForSleep(PlayerState));
			Client_NotifyActionResult(
				bUseChineseLanguage
					? TEXT("当前规则禁止就寝，无法进入睡眠。")
					: TEXT("Sleep is currently blocked by an active rule."),
				FLinearColor(1.0f, 0.45f, 0.35f, 1.0f));
			return;
		}

		APawn* P = GetPawn();
		const float MaxDist = FMath::Max(100.0f, TW->BedInteractionBindingMaxDistance);
		if (!IsValid(BedActor)
			|| BedActor->GetWorld() != GetWorld()
			|| !IsValid(P)
			|| FVector::DistSquared(P->GetActorLocation(), BedActor->GetActorLocation()) > FMath::Square(MaxDist))
		{
			ClientSetSleepModeInputActive(TW->IsPlayerWaitingForSleep(PlayerState));
			Client_NotifyActionResult(
				bUseChineseLanguage
					? TEXT("距离床铺过远或床铺无效，请靠近床铺后重试。")
					: TEXT("Too far from bed or invalid bed target. Move closer and try again."),
				FLinearColor(1.0f, 0.45f, 0.35f, 1.0f));
			return;
		}
	}

	const bool bAccepted = TW->ServerSetPlayerWantsToSleepAtBed(
		this,
		bWantsToSleep,
		BedActor ? BedActor->GetPlacedObjectId() : FGuid(),
		BedActor);
	const bool bStillWaiting = TW->IsPlayerWaitingForSleep(PlayerState);
	ClientSetSleepModeInputActive(bStillWaiting);

	if (bWantsToSleep && !bAccepted)
	{
		Client_NotifyActionResult(
			bUseChineseLanguage
				? TEXT("入睡请求被服务器拒绝（床铺校验失败或状态不满足）。")
				: TEXT("Sleep request rejected by server (bed validation or state check failed)."),
			FLinearColor(1.0f, 0.45f, 0.35f, 1.0f));
		return;
	}

	if (bWantsToSleep && bStillWaiting)
	{
		// Only place pawn onto bed while waiting for multiplayer sleep consensus (never overwrite WakeTransform after day advance).
		if (IsValid(BedActor))
		{
			if (APawn* P = GetPawn())
			{
				P->SetActorLocationAndRotation(
					BedActor->GetActorLocation() + FVector(0.0f, 0.0f, 95.0f),
					BedActor->GetActorRotation(),
					false,
					nullptr,
					ETeleportType::TeleportPhysics);
			}
		}

		const int32 ActiveCount = FMath::Max(1, TW->GetActivePlayerCount());
		Client_NotifyActionResult(
			bUseChineseLanguage
				? FString::Printf(
					TEXT("已躺下等待全员就寝共识 (%d / %d)... 按 [F] 或 [Space] 可起床取消"),
					TW->GetPlayersWaitingForSleepCount(),
					ActiveCount)
				: FString::Printf(
					TEXT("Sleeping in bed, waiting for consensus (%d / %d)... Press [F] or [Space] to get up"),
					TW->GetPlayersWaitingForSleepCount(),
					ActiveCount),
			FLinearColor(0.45f, 0.85f, 1.0f, 1.0f));
	}
	else if (bWantsToSleep)
	{
		Client_NotifyActionResult(
			bUseChineseLanguage
				? TEXT("全员达成入睡共识！已跳过长夜进入次日清晨。")
				: TEXT("All players asleep! Advanced to the next morning."),
			FLinearColor(0.25f, 0.98f, 0.55f, 1.0f));
	}
	else
	{
		Client_NotifyActionResult(
			bUseChineseLanguage ? TEXT("已起床取消就寝等待。") : TEXT("Left bed & cancelled sleep vote."),
			FLinearColor(0.95f, 0.78f, 0.3f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_ClearAllPauseTokens_Implementation()
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			TW->ServerClearAllPauseReasons();
			ActiveCalendarPauseToken = NAME_None;
			Client_NotifyActionResult(
				bUseChineseLanguage
					? TEXT("已清除所有时钟暂停原因令牌 -> 时钟恢复运行！")
					: TEXT("Cleared all Pause Reason Tokens -> Clock Running!"),
				FLinearColor(0.3f, 0.95f, 0.55f, 1.0f));
		}
	}
}

void AUDSC_LevelPlayerController::Server_SetCalendarModeAndSchedule_Implementation(
	uint8 ModeByte,
	int32 FixedDays,
	bool bRandomizeTown,
	int32 RandomSeed)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (ModeByte > static_cast<uint8>(EUDSC_CalendarMode::CustomDateSequence)) return;
	const int32 ClampedFixedDays = FMath::Clamp(FixedDays, 1, 31);

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		GS->EnsureRuntimeCalendarAndClimateAssets();
		if (UUDSC_CalendarConfigAsset* Cal = GS->GetRuntimeCalendarConfig())
		{
			Cal->DefaultRandomDaysWithoutEvents = bRandomizeTown ? 5 : 0;
			if (RandomSeed >= 0)
			{
				GS->SetScheduleRandomSeed(RandomSeed);
				for (FUDSC_MonthCalendarRule& Rule : Cal->MonthRules)
				{
					Rule.RandomSeed = RandomSeed + Rule.Month;
				}
			}
		}
		const FString Msg = GS->SetCalendarModeAuthoritative(static_cast<EUDSC_CalendarMode>(ModeByte), ClampedFixedDays, bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.35f, 0.9f, 1.0f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_JumpToDate_Implementation(int32 Year, int32 Month, int32 Day, float TimeOfDay)
{
	if (!PassesRemoteRpcRateLimit() || !FMath::IsFinite(TimeOfDay)) return;
	const int32 SafeYear = FMath::Clamp(Year, 1, 9999);
	const int32 SafeMonth = FMath::Clamp(Month, 1, 12);
	const int32 SafeDay = FMath::Clamp(Day, 1, 31);
	const float SafeTime = FMath::Clamp(TimeOfDay, 0.0f, 2600.0f);

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		const FString Msg = GS->JumpToCalendarDateAuthoritative(SafeYear, SafeMonth, SafeDay, SafeTime, bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.35f, 0.95f, 0.65f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_AdvanceToNextDay_Implementation()
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		const FString Msg = GS->ExecuteServerAction(EUDSC_PedestalActionType::Calendar_AdvanceNextDay, bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.35f, 0.95f, 0.65f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_SetClimateSourceAndGranularity_Implementation(
	uint8 SourceByte,
	uint8 GranularityByte,
	bool bRecompileBaked)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (SourceByte > static_cast<uint8>(EUDSC_ClimateSourceType::BakedAssetData)) return;
	if (GranularityByte > static_cast<uint8>(EUDSC_WeatherGranularity::Hourly)) return;

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		GS->EnsureRuntimeCalendarAndClimateAssets();
		if (bRecompileBaked && GS->GetRuntimeClimateProfile())
		{
			FString Err;
			UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
				GS->RuntimeClimateDataTable,
				GS->GetRuntimeClimateProfile()->WeatherPalette,
				static_cast<EUDSC_WeatherGranularity>(GranularityByte),
				GS->GetRuntimeClimateProfile()->CompiledEntries,
				Err);
		}
		GS->SetClimateSourceAuthoritative(static_cast<EUDSC_ClimateSourceType>(SourceByte), bUseChineseLanguage);
		const FString Msg = GS->SetGranularityAuthoritative(static_cast<EUDSC_WeatherGranularity>(GranularityByte), bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.35f, 0.9f, 1.0f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_ResampleCurrentSlotWeather_Implementation()
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		const FString Msg = GS->ResampleCurrentSlotWeatherAuthoritative(bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.35f, 0.92f, 1.0f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_UpdateContinuityAndSolar_Implementation(
	FUDSC_WeatherContinuityRules ContinuityRules,
	FUDSC_SolarSimulationSettings SolarSettings)
{
	if (!PassesRemoteRpcRateLimit()) return;
	auto SanitizeFinite = [](float Val, float Fallback, float MinVal, float MaxVal) -> float
	{
		return FMath::IsFinite(Val) ? FMath::Clamp(Val, MinVal, MaxVal) : Fallback;
	};

	ContinuityRules.DryMinSlots = FMath::Clamp(ContinuityRules.DryMinSlots, 1, 24);
	ContinuityRules.PrecipitationMinSlots = FMath::Clamp(ContinuityRules.PrecipitationMinSlots, 1, 24);
	ContinuityRules.SoftMaxSlots = FMath::Clamp(ContinuityRules.SoftMaxSlots, 1, 48);
	ContinuityRules.StayWeightMultiplier = SanitizeFinite(ContinuityRules.StayWeightMultiplier, 2.2f, 0.1f, 20.0f);
	ContinuityRules.PrecipitationStayWeightMultiplier = SanitizeFinite(ContinuityRules.PrecipitationStayWeightMultiplier, 2.2f, 0.1f, 20.0f);
	ContinuityRules.AbruptChangeChance = SanitizeFinite(ContinuityRules.AbruptChangeChance, 0.12f, 0.0f, 1.0f);
	ContinuityRules.CloudBridgeWeightMultiplier = SanitizeFinite(ContinuityRules.CloudBridgeWeightMultiplier, 1.65f, 0.1f, 20.0f);

	SolarSettings.Latitude = SanitizeFinite(SolarSettings.Latitude, 35.0f, -90.0f, 90.0f);
	SolarSettings.Longitude = SanitizeFinite(SolarSettings.Longitude, 120.0f, -180.0f, 180.0f);
	SolarSettings.TimeZone = SanitizeFinite(SolarSettings.TimeZone, 8.0f, -12.0f, 14.0f);

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		GS->EnsureRuntimeCalendarAndClimateAssets();
		if (UUDSC_ClimateProfileAsset* Clim = GS->GetRuntimeClimateProfile())
		{
			Clim->ContinuityRules = ContinuityRules;
			Clim->Geography = SolarSettings;
			if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
			{
				TW->ServerSetClimateProfile(Clim);
			}
			GS->SyncShowcaseConfigSnapshotFromRuntime();
		}
	}
}

void AUDSC_LevelPlayerController::Server_ForceWeatherById_Implementation(FName WeatherId, float TransitionSeconds)
{
	if (!PassesRemoteRpcRateLimit() || WeatherId.IsNone() || !FMath::IsFinite(TransitionSeconds)) return;
	const float ClampedTransition = FMath::Clamp(TransitionSeconds, 0.0f, 60.0f);

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent())
		{
			TW->ServerSetWeatherByPresetId(WeatherId, ClampedTransition);
			const FString WeatherStr = FUDSC_LevelFontUtils::LocalizeWeatherPresetName(WeatherId, bUseChineseLanguage);
			Client_NotifyActionResult(
				bUseChineseLanguage
					? FString::Printf(TEXT("已强制切换天气 -> %s (过渡=%.1f秒, 温度=%.1f°C, 湿度=%.0f%%)"),
						*WeatherStr, ClampedTransition, TW->GetState().CurrentTemperatureCelsius, TW->GetState().CurrentHumidityPercent)
					: FString::Printf(TEXT("Forced Weather -> %s (Transition=%.1fs, Temp=%.1fC, Humidity=%.0f%%)"),
						*WeatherStr, ClampedTransition, TW->GetState().CurrentTemperatureCelsius, TW->GetState().CurrentHumidityPercent),
				FLinearColor(0.35f, 0.92f, 1.0f, 1.0f));
		}
	}
}

void AUDSC_LevelPlayerController::Server_LoadPresetProfileByIndex_Implementation(int32 PresetIndex)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		const FString Msg = GS->LoadSkyPresetByIndex(FMath::Clamp(PresetIndex, 0, 4), bUseChineseLanguage);
		Client_NotifyActionResult(Msg, FLinearColor(0.45f, 0.92f, 1.0f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Server_ApplyCustomSkyProfile_Implementation(
	bool bVisualsActive,
	bool bRealSun,
	bool bRealMoon,
	bool bRealStars,
	float CloudCoverage,
	float CloudSpeed,
	float LayerHeightScale,
	float WispsOpacityScale,
	float MoonScale,
	float StarsIntensity,
	float AuroraIntensity,
	float FogExtinction,
	float MaxDustCoverage,
	float WindIntensity,
	float AbsorptionScale,
	float MaxSnowCoverage,
	float MaxMaterialWetness,
	float LightningFlashScale)
{
	if (!PassesRemoteRpcRateLimit()) return;
	auto SafeFloat = [](float V, float Fallback) -> float { return FMath::IsFinite(V) ? V : Fallback; };

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		GS->ApplyCustomSkyProfileValues(
			bVisualsActive, bRealSun, bRealMoon, bRealStars,
			SafeFloat(CloudCoverage, 0.8f),
			SafeFloat(CloudSpeed, 0.2f),
			SafeFloat(LayerHeightScale, 1.0f),
			SafeFloat(WispsOpacityScale, 1.0f),
			SafeFloat(MoonScale, 1.0f),
			SafeFloat(StarsIntensity, 0.2f),
			SafeFloat(AuroraIntensity, 0.0f),
			SafeFloat(FogExtinction, 1.0f),
			SafeFloat(MaxDustCoverage, 0.0f),
			SafeFloat(WindIntensity, 0.2f),
			SafeFloat(AbsorptionScale, 1.0f),
			SafeFloat(MaxSnowCoverage, 0.0f),
			SafeFloat(MaxMaterialWetness, 0.0f),
			SafeFloat(LightningFlashScale, 1.0f),
			bUseChineseLanguage);
	}
}

void AUDSC_LevelPlayerController::Server_RunQAStressSuite_Implementation(int32 SuiteIndex)
{
	if (!PassesRemoteRpcRateLimit()) return;
	if (SuiteIndex < 1 || SuiteIndex > 10) return;

	if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
	{
		bool bAllPass = false;
		const FString Report = GS->RunQAStressSuite(SuiteIndex, &bAllPass);
		Client_NotifyActionResult(
			Report,
			bAllPass ? FLinearColor(0.25f, 0.98f, 0.55f, 1.0f) : FLinearColor(1.0f, 0.35f, 0.35f, 1.0f));
	}
}

void AUDSC_LevelPlayerController::Client_NotifyActionResult_Implementation(
	const FString& ResultMessage,
	FLinearColor ToastColor)
{
	ShowToastMessage(ResultMessage, ToastColor);
}
