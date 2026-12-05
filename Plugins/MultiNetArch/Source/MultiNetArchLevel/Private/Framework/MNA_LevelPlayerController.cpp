// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelPlayerController.h"
#include "Framework/MNA_LevelCharacter.h"
#include "Framework/MNA_LevelGameState.h"
#include "Framework/MNA_LevelShowcaseSubsystem.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Types/MNA_Tags.h"
#include "UI/MNA_HostAdminWidget.h"
#include "UI/MNA_LevelControlCenterWidget.h"
#include "UI/MNA_LevelRuntimeWidgets.h"
#include "UI/MNA_LobbyHUDWidget.h"
#include "UI/MNA_MandatoryVoteWidget.h"
#include "UI/MNA_ScoreboardWidget.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerState.h"
#include "InputCoreTypes.h"

namespace MNA_LevelPC_Private
{
	static const FName Layer_ControlCenter(TEXT("ControlCenter"));
	static constexpr double ConsoleActionCooldownSeconds = 0.35;
	static constexpr double TeleportCooldownSeconds = 0.35;
	static constexpr double ConfigOverrideCooldownSeconds = 0.15;
	static constexpr float MaxConsoleInteractDistance2D = 680.0f;
	static constexpr float TeleportLocationMatchTolerance = 180.0f;
	static constexpr int32 MaxFeatureConfigWordListEntries = 128;
	static constexpr int32 MaxFeatureConfigWordLength = 64;

	static void AddUniqueAxisMapping(UPlayerInput* InPlayerInput, const FName& AxisName, const FKey& Key, float Scale)
	{
		if (!InPlayerInput) return;
		const bool bAlreadyMapped = InPlayerInput->AxisMappings.ContainsByPredicate([&AxisName, &Key](const FInputAxisKeyMapping& Existing)
		{
			return Existing.AxisName == AxisName && Existing.Key == Key;
		});
		if (!bAlreadyMapped)
		{
			InPlayerInput->AddAxisMapping(FInputAxisKeyMapping(AxisName, Key, Scale));
		}
	}

	static void ClampFiniteFloat(float& Value, float MinVal, float MaxVal, float DefaultVal)
	{
		if (!FMath::IsFinite(Value))
		{
			Value = DefaultVal;
			return;
		}
		Value = FMath::Clamp(Value, MinVal, MaxVal);
	}

	static void SanitizeSafePackagePath(FString& InOutPath, const FString& FallbackPath)
	{
		FString Trimmed = InOutPath.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			InOutPath.Reset();
			return;
		}
		if (Trimmed.Len() > 256 ||
			!Trimmed.StartsWith(TEXT("/")) ||
			Trimmed.Contains(TEXT("..")) ||
			Trimmed.Contains(TEXT("\\")) ||
			Trimmed.Contains(TEXT(":")) ||
			Trimmed.Contains(TEXT("?")) ||
			Trimmed.Contains(TEXT("&")))
		{
			InOutPath = FallbackPath;
			return;
		}
		for (TCHAR Ch : Trimmed)
		{
			if (FChar::IsControl(Ch) || Ch == TEXT('\r') || Ch == TEXT('\n'))
			{
				InOutPath = FallbackPath;
				return;
			}
		}
		InOutPath = Trimmed;
	}

	static void SanitizeWordList(TArray<FString>& InOutWords)
	{
		TArray<FString> CleanWords;
		CleanWords.Reserve(FMath::Min(InOutWords.Num(), MaxFeatureConfigWordListEntries));
		for (const FString& RawWord : InOutWords)
		{
			if (CleanWords.Num() >= MaxFeatureConfigWordListEntries) break;
			FString Trimmed = UMNA_IdentityLibrary::TruncateUtf16Safe(RawWord.TrimStartAndEnd(), MaxFeatureConfigWordLength);
			if (!Trimmed.IsEmpty()) CleanWords.AddUnique(MoveTemp(Trimmed));
		}
		InOutWords = MoveTemp(CleanWords);
	}

	static double GetAuthorityClockSeconds(const AMNA_LevelPlayerController* PC)
	{
		if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(PC))
		{
			return LobbyState->GetServerWorldTimeSecondsSafe();
		}
		const UWorld* World = PC ? PC->GetWorld() : nullptr;
		return World ? World->GetTimeSeconds() : 0.0;
	}
}

AMNA_LevelPlayerController::AMNA_LevelPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
	bShouldPerformFullTickWhenPaused = true;

	MNAChatControllerComponent = CreateDefaultSubobject<UMNA_ChatControllerComponent>(TEXT("MNAChatControllerComponent"));
	if (MNAChatControllerComponent)
	{
		MNAChatControllerComponent->ChatWidgetClass = UMNA_LevelChatWidget::StaticClass();
		MNAChatControllerComponent->ScoreboardWidgetClass = UMNA_ScoreboardWidget::StaticClass();
		MNAChatControllerComponent->LobbyHUDWidgetClass = UMNA_LobbyHUDWidget::StaticClass();
		MNAChatControllerComponent->MandatoryVoteWidgetClass = UMNA_MandatoryVoteWidget::StaticClass();
		MNAChatControllerComponent->HostAdminWidgetClass = UMNA_HostAdminWidget::StaticClass();
	}

	LastActionFeedback = TEXT("欢迎来到 MultiNetArch 多窗口联机实操走廊！走近各站控制台按 [E] 操作，按 [H] 打开房主最高权限面板，按 [C] 打开全屏参数中心。");
}

AMNA_LevelArenaBuilder* AMNA_LevelPlayerController::GetCachedArenaBuilder() const
{
	if (CachedArenaBuilder.IsValid()) return CachedArenaBuilder.Get();
	AMNA_LevelArenaBuilder* Found = AMNA_LevelArenaBuilder::Get(this);
	CachedArenaBuilder = Found;
	return Found;
}

void AMNA_LevelPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) return;

	if (UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		if (ShowcaseSub->HasRememberedServerEndpoint())
		{
			SavedServerHost = ShowcaseSub->GetRememberedServerHost();
			SavedServerPort = ShowcaseSub->GetRememberedServerPort();
			SavedMapPath = ShowcaseSub->GetRememberedMapPath();
		}
		if (GetNetMode() == NM_Client)
		{
			ShowcaseSub->ClearDisconnectedStandalone();
			bLocalDisconnectedStandalone = false;
		}
		else if (ShowcaseSub->IsDisconnectedStandalone())
		{
			bLocalDisconnectedStandalone = true;
			SavedPIEInstanceIndex = ShowcaseSub->GetSavedPIEInstanceIndex();
			if (SavedPIEInstanceIndex >= 0)
			{
				if (UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this))
				{
					IdentitySub->SetExplicitInstanceIndex(SavedPIEInstanceIndex);
				}
			}
		}
	}

	RefreshRememberedServerEndpoint();

	if (!ShowcaseHUDWidget)
	{
		ShowcaseHUDWidget = CreateWidget<UMNA_LevelHUDWidget>(this, UMNA_LevelHUDWidget::StaticClass());
		if (ShowcaseHUDWidget) ShowcaseHUDWidget->AddToViewport(5);
	}

	if (MNAChatControllerComponent)
	{
		MNAChatControllerComponent->EnsureChatWidgetCreated(UMNA_LevelChatWidget::StaticClass());
	}

	if (!IsMandatoryVoteLockActive())
	{
		FInputModeGameOnly GameInputMode;
		SetInputMode(GameInputMode);
		bShowMouseCursor = false;
	}

	if (IsInDisconnectedStandaloneState())
	{
		SetLastActionFeedback(FString::Printf(
			TEXT("【当前窗口已断开联机】请先看房主窗口 1 确认你的角色仍留在黄色站台上 -> 然后在本窗口按 [F6] 一键重连 (%s)！"),
			*FormatSavedServerEndpoint()));
	}
}

void AMNA_LevelPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ControlCenterWidget)
	{
		ControlCenterWidget->RemoveFromParent();
		ControlCenterWidget = nullptr;
	}
	if (ShowcaseHUDWidget)
	{
		ShowcaseHUDWidget->RemoveFromParent();
		ShowcaseHUDWidget = nullptr;
	}
	if (MNAChatControllerComponent)
	{
		MNAChatControllerComponent->PopUIInputLayer(MNA_LevelPC_Private::Layer_ControlCenter);
		MNAChatControllerComponent->DestroyScoreboardWidget();
		MNAChatControllerComponent->HideLobbyHUD();
		MNAChatControllerComponent->HideHostAdminPanel();
	}

	Super::EndPlay(EndPlayReason);
}

void AMNA_LevelPlayerController::PawnLeavingGame()
{
	if (HasAuthority() && GetLocalPlayer() == nullptr)
	{
		if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
		{
			LobbyState->PreserveDisconnectedPlayerPawn_Authority(this);
		}
	}
	Super::PawnLeavingGame();
}

void AMNA_LevelPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	if (PlayerInput)
	{
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveForward"), EKeys::W, 1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveForward"), EKeys::S, -1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveForward"), EKeys::Up, 1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveForward"), EKeys::Down, -1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveRight"), EKeys::D, 1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveRight"), EKeys::A, -1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveRight"), EKeys::Right, 1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("MoveRight"), EKeys::Left, -1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("Turn"), EKeys::MouseX, 1.0f);
		MNA_LevelPC_Private::AddUniqueAxisMapping(PlayerInput, TEXT("LookUp"), EKeys::MouseY, -1.0f);
	}

	// Interact with station consoles [E] or [F]
	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AMNA_LevelPlayerController::HandleInteractPressed);
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AMNA_LevelPlayerController::HandleInteractPressed);

	// 3D Tactical World Ping [G] / [MiddleMouseButton], Hold-V 5-Sector Radial Wheel [V], Cycle Ping Type [T], Direct Ping Types [1]~[5]
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePlacePingPressed);
	InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePlacePingPressed);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AMNA_LevelPlayerController::HandleRadialPingWheelPressed);
	InputComponent->BindKey(EKeys::V, IE_Released, this, &AMNA_LevelPlayerController::HandleRadialPingWheelReleased);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AMNA_LevelPlayerController::HandleCyclePingTypePressed);
	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePingType1Pressed);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePingType2Pressed);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePingType3Pressed);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePingType4Pressed);
	InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AMNA_LevelPlayerController::HandlePingType5Pressed);

	// Spectator Mode Toggle [B] & Previous Teammate View [Q] ([E] cycles Next Teammate while spectating)
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleSpectatorPressed);
	InputComponent->BindKey(EKeys::Q, IE_Pressed, this, &AMNA_LevelPlayerController::HandleSpectatorPrevTargetPressed);

	// Full-Screen Settings & Playtest Guide Control Center UI [C] or [F1], Host Supreme Authority Admin Panel [H]
	InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleControlCenterPressed);
	InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleControlCenterPressed);
	InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleHostAdminPressed);

	// Hold-Tab Scoreboard [Tab]
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AMNA_LevelPlayerController::HandleScoreboardPressed);
	InputComponent->BindKey(EKeys::Tab, IE_Released, this, &AMNA_LevelPlayerController::HandleScoreboardReleased);

	// Chat Input [Enter]
	InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AMNA_LevelPlayerController::HandleChatPressed);

	// Ready Toggle [R], AFK Toggle [K], Lobby HUD [L], Lobby Cursor Toggle [M]
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleReadyPressed);
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleAFKPressed);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleLobbyHUDPressed);
	InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AMNA_LevelPlayerController::HandleToggleLobbyCursorPressed);

	// One-click Reconnect [F6]
	InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AMNA_LevelPlayerController::HandleReconnectHotkeyPressed);

	// Standard Timed Vote Yes [F8] / [Y] and No [F9] / [N]
	InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AMNA_LevelPlayerController::HandleVoteYesPressed);
	InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &AMNA_LevelPlayerController::HandleVoteYesPressed);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AMNA_LevelPlayerController::HandleVoteNoPressed);
	InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AMNA_LevelPlayerController::HandleVoteNoPressed);
}

void AMNA_LevelPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (!IsLocalController()) return;

	EndpointRefreshAccumulator += DeltaTime;
	if (SavedServerPort <= 0 || EndpointRefreshAccumulator >= 1.0f)
	{
		EndpointRefreshAccumulator = 0.0f;
		RefreshRememberedServerEndpoint();
	}

	// If a Mandatory Blocking Vote starts while secondary overlays were open, auto-close them without stealing UIOnly focus
	if (IsMandatoryVoteLockActive())
	{
		CancelActiveSprintOnPawn();
		if (bIsControlCenterOpen)
		{
			bIsControlCenterOpen = false;
			if (ControlCenterWidget) ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
			if (MNAChatControllerComponent) MNAChatControllerComponent->PopUIInputLayer(MNA_LevelPC_Private::Layer_ControlCenter);
		}
		if (MNAChatControllerComponent)
		{
			if (MNAChatControllerComponent->IsPingRadialWheelOpen()) MNAChatControllerComponent->CancelPingRadialWheel();
			if (MNAChatControllerComponent->IsChatInputActive()) MNAChatControllerComponent->CloseChatInput();
			if (MNAChatControllerComponent->IsScoreboardOpen()) MNAChatControllerComponent->HideScoreboard();
			if (MNAChatControllerComponent->IsLobbyHUDOpen()) MNAChatControllerComponent->HideLobbyHUD();
			if (MNAChatControllerComponent->IsHostAdminPanelOpen()) MNAChatControllerComponent->HideHostAdminPanel();
		}
		return;
	}
}

void AMNA_LevelPlayerController::UpdateRotation(float DeltaTime)
{
	if (IsGameplayHotkeyBlocked()) return;
	Super::UpdateRotation(DeltaTime);
}

bool AMNA_LevelPlayerController::IsMandatoryVoteLockActive() const
{
	const UMNA_LobbyStateComponent* LobbyComp = UMNA_LobbyStateComponent::Get(this);
	return LobbyComp && LobbyComp->IsMandatoryVoteActive();
}

bool AMNA_LevelPlayerController::IsGameplayHotkeyBlocked() const
{
	if (IsMandatoryVoteLockActive()) return true;
	if (bIsControlCenterOpen) return true;
	if (MNAChatControllerComponent)
	{
		if (MNAChatControllerComponent->IsChatInputActive()) return true;
		if (MNAChatControllerComponent->IsHostAdminPanelOpen()) return true;
		if (MNAChatControllerComponent->IsLobbyHUDOpen()) return true;
		if (MNAChatControllerComponent->IsPingRadialWheelOpen()) return true;
	}
	return false;
}

void AMNA_LevelPlayerController::CancelActiveSprintOnPawn()
{
	if (AMNA_LevelCharacter* LevelChar = Cast<AMNA_LevelCharacter>(GetPawn()))
	{
		LevelChar->ForceStopSprinting();
	}
}

void AMNA_LevelPlayerController::RefreshRememberedServerEndpoint()
{
	UWorld* World = GetWorld();
	if (!World) return;

	const FString CurrentMapPath = UMNA_LevelShowcaseSubsystem::ResolveCleanMapPath(World);
	if (!CurrentMapPath.IsEmpty() && CurrentMapPath.StartsWith(TEXT("/")))
	{
		SavedMapPath = CurrentMapPath;
	}

	FString DetectedHost;
	int32 DetectedPort = 0;

	if (World->GetNetMode() == NM_Client)
	{
		if (const UNetDriver* ND = World->GetNetDriver())
		{
			if (ND->ServerConnection)
			{
				if (!ND->ServerConnection->URL.Host.IsEmpty())
				{
					DetectedHost = UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(ND->ServerConnection->URL.Host);
				}
				if (ND->ServerConnection->URL.Port > 0)
				{
					DetectedPort = ND->ServerConnection->URL.Port;
				}
			}
		}
		if (DetectedHost.IsEmpty() && !World->URL.Host.IsEmpty())
		{
			DetectedHost = UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(World->URL.Host);
		}
		if (DetectedPort <= 0 && World->URL.Port > 0)
		{
			DetectedPort = World->URL.Port;
		}
		if (DetectedPort <= 0)
		{
			if (const AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>())
			{
				DetectedPort = LevelGS->GetReplicatedServerListenPort();
			}
		}
	}
	else if (World->GetNetMode() == NM_ListenServer && World->URL.Port > 0)
	{
		DetectedPort = World->URL.Port;
		if (!World->URL.Host.IsEmpty())
		{
			DetectedHost = UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(World->URL.Host);
		}
	}

	if (!DetectedHost.IsEmpty()) SavedServerHost = DetectedHost;
	if (DetectedPort > 0) SavedServerPort = DetectedPort;

	if (DetectedPort > 0 || !DetectedHost.IsEmpty())
	{
		if (UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
		{
			ShowcaseSub->RememberServerEndpoint(SavedServerHost, SavedServerPort, SavedMapPath);
		}
	}
}

void AMNA_LevelPlayerController::ConfigureDisconnectedStandaloneState(
	int32 InSavedPort,
	int32 InSavedPIEInstance,
	const FString& InSavedHost)
{
	bLocalDisconnectedStandalone = true;
	const FString CleanHost = UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(InSavedHost);
	if (!CleanHost.IsEmpty()) SavedServerHost = CleanHost;
	if (InSavedPort > 0 && InSavedPort <= 65535) SavedServerPort = InSavedPort;

	if (InSavedPIEInstance >= 0)
	{
		SavedPIEInstanceIndex = InSavedPIEInstance;
		if (UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this))
		{
			IdentitySub->SetExplicitInstanceIndex(InSavedPIEInstance);
		}
	}

	const FString CleanMap = UMNA_LevelShowcaseSubsystem::ResolveCleanMapPath(GetWorld());
	if (!CleanMap.IsEmpty() && CleanMap.StartsWith(TEXT("/"))) SavedMapPath = CleanMap;

	if (UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		ShowcaseSub->MarkDisconnectedStandalone(SavedServerHost, SavedServerPort, SavedMapPath, InSavedPIEInstance);
	}
}

bool AMNA_LevelPlayerController::IsInDisconnectedStandaloneState() const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Standalone) return false;
	if (bLocalDisconnectedStandalone) return true;
	if (const AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>())
	{
		if (LevelGS->IsDisconnectedStandalonePreview()) return true;
	}
	if (const UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		if (ShowcaseSub->IsDisconnectedStandalone()) return true;
	}
	return false;
}

FString AMNA_LevelPlayerController::ResolveSavedServerHost() const
{
	if (!SavedServerHost.IsEmpty()) return SavedServerHost;
	if (const UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		return ShowcaseSub->GetRememberedServerHost();
	}
	return TEXT("127.0.0.1");
}

int32 AMNA_LevelPlayerController::ResolveSavedServerPort() const
{
	if (SavedServerPort > 0) return SavedServerPort;
	if (const UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		if (ShowcaseSub->GetRememberedServerPort() > 0) return ShowcaseSub->GetRememberedServerPort();
	}
	if (const UWorld* World = GetWorld())
	{
		if (const AMNA_LevelGameState* LevelGS = World->GetGameState<AMNA_LevelGameState>())
		{
			if (LevelGS->GetReplicatedServerListenPort() > 0) return LevelGS->GetReplicatedServerListenPort();
		}
		if (World->WorldType == EWorldType::PIE) return 17777;
	}
	return 7777;
}

FString AMNA_LevelPlayerController::FormatSavedServerEndpoint() const
{
	return FString::Printf(TEXT("%s:%d"), *ResolveSavedServerHost(), ResolveSavedServerPort());
}

void AMNA_LevelPlayerController::ClientRememberServerEndpoint_Implementation(int32 InServerPort)
{
	if (InServerPort <= 0 || InServerPort > 65535) return;
	SavedServerPort = InServerPort;
	RefreshRememberedServerEndpoint();
	if (UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		ShowcaseSub->RememberServerEndpoint(SavedServerHost, SavedServerPort, SavedMapPath);
	}
}

void AMNA_LevelPlayerController::TriggerRealClientDisconnect(bool bRearStationDisconnect)
{
	if (IsMandatoryVoteLockActive()) return;

	if (IsInDisconnectedStandaloneState())
	{
		SetLastActionFeedback(FString::Printf(
			TEXT("提示：当前窗口已处于断线独立状态！请直接按 [F6] 键重连回服务器 (%s)。"),
			*FormatSavedServerEndpoint()));
		return;
	}

	if (HasAuthority())
	{
		SetLastActionFeedback(TEXT("提示：当前窗口是【房主服务器】！请切换到【客户端窗口 2】走上测试站台并按 [E] 触发断线测试。"));
		return;
	}

	RefreshRememberedServerEndpoint();
	const FString HostToSave = ResolveSavedServerHost();
	const int32 PortToSave = ResolveSavedServerPort();
	FString MapToLoad = SavedMapPath;
	if (MapToLoad.IsEmpty()) MapToLoad = UMNA_LevelShowcaseSubsystem::ResolveCleanMapPath(GetWorld());
	if (MapToLoad.IsEmpty()) MapToLoad = TEXT("/MultiNetArch/MultiNetArchLevel/L_MNA_Showcase");

	UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this);
	const int32 ActiveInstIdx = IdentitySub ? IdentitySub->ResolveActiveInstanceIndex() : INDEX_NONE;

	if (UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		ShowcaseSub->MarkDisconnectedStandalone(HostToSave, PortToSave, MapToLoad, ActiveInstIdx);
	}

	const FString HostOpt = !HostToSave.IsEmpty() ? FString::Printf(TEXT("?MNAHost=%s"), *HostToSave) : FString();
	const FString RearOpt = bRearStationDisconnect ? TEXT("?MNARearSnap=1") : FString();
	const FString LocalDisconnectedURL = FString::Printf(
		TEXT("%s?MNADisconnected=1?MNAPort=%d?MNAInst=%d%s%s"),
		*MapToLoad,
		PortToSave,
		ActiveInstIdx,
		*HostOpt,
		*RearOpt);
	ClientTravel(LocalDisconnectedURL, TRAVEL_Absolute);
}

void AMNA_LevelPlayerController::ReconnectToLastServer()
{
	if (IsMandatoryVoteLockActive()) return;

	const UWorld* World = GetWorld();
	if (!World) return;

	if (World->GetNetMode() == NM_Client || (World->GetNetMode() == NM_ListenServer && !IsInDisconnectedStandaloneState()))
	{
		SetLastActionFeedback(TEXT("提示：当前窗口已处于联机状态！如需体验断线重连，请让【客户端窗口 2】在第 3 站按断线控制台后再按 [F6]。"));
		return;
	}

	const UMNA_LevelShowcaseSubsystem* ShowcaseSub = UMNA_LevelShowcaseSubsystem::Get(this);
	const bool bHasEndpoint = (SavedServerPort > 0) || (ShowcaseSub && ShowcaseSub->HasRememberedServerEndpoint());
	if (!IsInDisconnectedStandaloneState() && !bHasEndpoint)
	{
		SetLastActionFeedback(TEXT("提示：当前为单机窗口且尚未记录联机服务器地址。请在编辑器开启 2~4 个监听服务器窗口进行测试！"));
		return;
	}

	const FString TargetHost = ResolveSavedServerHost();
	const int32 TargetPort = ResolveSavedServerPort();
	UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this);
	if (IdentitySub && SavedPIEInstanceIndex >= 0)
	{
		IdentitySub->SetExplicitInstanceIndex(SavedPIEInstanceIndex);
	}

	bLocalDisconnectedStandalone = false;
	if (UMNA_LevelShowcaseSubsystem* MutableSub = UMNA_LevelShowcaseSubsystem::Get(this))
	{
		MutableSub->ClearDisconnectedStandalone();
	}

	const FString IdentityOptions = IdentitySub ? IdentitySub->BuildConnectIdentityOptions() : FString();
	const FString Endpoint = FString::Printf(TEXT("%s:%d"), *TargetHost, TargetPort);
	const FString ReconnectURL = FString::Printf(TEXT("%s%s"), *Endpoint, *IdentityOptions);
	SetLastActionFeedback(FString::Printf(TEXT("正在重连回服务器 (%s) 并夺回保留中的原角色..."), *Endpoint));
	ClientTravel(ReconnectURL, TRAVEL_Absolute);
}

void AMNA_LevelPlayerController::ToggleControlCenterUI()
{
	if (IsMandatoryVoteLockActive()) return;
	SetControlCenterUIOpen(!bIsControlCenterOpen);
}

void AMNA_LevelPlayerController::SetControlCenterUIOpen(bool bOpen)
{
	if (!IsLocalController()) return;
	if (bOpen && IsMandatoryVoteLockActive()) return;
	if (bIsControlCenterOpen == bOpen && ControlCenterWidget) return;

	bIsControlCenterOpen = bOpen;

	if (bIsControlCenterOpen)
	{
		CancelActiveSprintOnPawn();
		if (MNAChatControllerComponent)
		{
			if (MNAChatControllerComponent->IsPingRadialWheelOpen()) MNAChatControllerComponent->CancelPingRadialWheel();
			MNAChatControllerComponent->CloseChatInput();
			MNAChatControllerComponent->HideScoreboard();
			MNAChatControllerComponent->HideHostAdminPanel();
			MNAChatControllerComponent->PushUIInputLayer(
				MNA_LevelPC_Private::Layer_ControlCenter,
				/*bUIOnly=*/false,
				/*bShowCursor=*/true,
				/*bIgnoreLook=*/true,
				/*bIgnoreMove=*/true);
		}
		FlushPressedKeys();

		if (!ControlCenterWidget)
		{
			ControlCenterWidget = CreateWidget<UMNA_LevelControlCenterWidget>(this, UMNA_LevelControlCenterWidget::StaticClass());
		}
		if (ControlCenterWidget)
		{
			if (!ControlCenterWidget->IsInViewport())
			{
				ControlCenterWidget->AddToViewport(100);
			}
			ControlCenterWidget->SetVisibility(ESlateVisibility::Visible);
			ControlCenterWidget->RefreshFromActiveSettings();

			FInputModeGameAndUI UIMode;
			UIMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			UIMode.SetHideCursorDuringCapture(false);
			UIMode.SetWidgetToFocus(ControlCenterWidget->TakeWidget());
			SetInputMode(UIMode);
			bShowMouseCursor = true;
		}
		else if (!MNAChatControllerComponent)
		{
			FInputModeGameAndUI UIMode;
			UIMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			UIMode.SetHideCursorDuringCapture(false);
			SetInputMode(UIMode);
			bShowMouseCursor = true;
		}
	}
	else
	{
		if (ControlCenterWidget) ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (MNAChatControllerComponent)
		{
			MNAChatControllerComponent->PopUIInputLayer(MNA_LevelPC_Private::Layer_ControlCenter);
			return;
		}
		if (IsMandatoryVoteLockActive()) return;

		FInputModeGameOnly GameMode;
		SetInputMode(GameMode);
		bShowMouseCursor = false;
	}
}

void AMNA_LevelPlayerController::ToggleHostAdminUI()
{
	if (!IsLocalController() || IsMandatoryVoteLockActive() || !MNAChatControllerComponent) return;

	const bool bWasControlCenterOpen = bIsControlCenterOpen;
	if (bWasControlCenterOpen)
	{
		bIsControlCenterOpen = false;
		if (ControlCenterWidget) ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (MNAChatControllerComponent->IsPingRadialWheelOpen()) MNAChatControllerComponent->CancelPingRadialWheel();
	if (MNAChatControllerComponent->IsChatInputActive()) MNAChatControllerComponent->CloseChatInput();
	if (MNAChatControllerComponent->IsScoreboardOpen()) MNAChatControllerComponent->HideScoreboard();

	MNAChatControllerComponent->ToggleHostAdminPanel();
	if (bWasControlCenterOpen)
	{
		MNAChatControllerComponent->PopUIInputLayer(MNA_LevelPC_Private::Layer_ControlCenter);
	}

	const bool bAdminOpen = MNAChatControllerComponent->IsHostAdminPanelOpen();
	if (bAdminOpen)
	{
		CancelActiveSprintOnPawn();
		FlushPressedKeys();
		SetLastActionFeedback(TEXT("已打开【👑 房主最高权限与房间管控中心】（可踢出/拉黑封禁/禁言禁标点/修改房间设置，按 [H] 或 [Esc] 关闭）。"));
	}
	else
	{
		SetLastActionFeedback(TEXT("已关闭房主最高权限管控中心。"));
	}
}

void AMNA_LevelPlayerController::OpenHostAdminFromControlCenter()
{
	if (!IsLocalController() || IsMandatoryVoteLockActive() || !MNAChatControllerComponent) return;

	const bool bWasControlCenterOpen = bIsControlCenterOpen;
	if (bWasControlCenterOpen)
	{
		bIsControlCenterOpen = false;
		if (ControlCenterWidget) ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (MNAChatControllerComponent->IsPingRadialWheelOpen()) MNAChatControllerComponent->CancelPingRadialWheel();
	if (MNAChatControllerComponent->IsChatInputActive()) MNAChatControllerComponent->CloseChatInput();

	CancelActiveSprintOnPawn();
	// Push HostAdmin layer first before popping ControlCenter layer to prevent a 1-frame GameOnly flicker
	MNAChatControllerComponent->ShowHostAdminPanel(UMNA_HostAdminWidget::StaticClass());
	if (bWasControlCenterOpen)
	{
		MNAChatControllerComponent->PopUIInputLayer(MNA_LevelPC_Private::Layer_ControlCenter);
	}
	FlushPressedKeys();
	SetLastActionFeedback(TEXT("已切换至【👑 房主最高权限与房间管控中心】（快捷键 [H] / [Esc] 关闭）。"));
}

bool AMNA_LevelPlayerController::HasLocalHostSettingsPrivilege() const
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bRestrictSettingsChangesToHost) return true;
	if (IsInDisconnectedStandaloneState()) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		return LobbyState->HasControllerManagePrivilege(this, true);
	}
	// Fail-Closed when LobbyState == nullptr
	return HasAuthority() && IsLocalController();
}

bool AMNA_LevelPlayerController::HasServerHostSettingsPrivilege_Authority(bool bAlwaysRequireStrictHost) const
{
	if (!HasAuthority()) return false;
	if (!bAlwaysRequireStrictHost && !UMNA_DeveloperSettings::GetActiveConfig().bRestrictSettingsChangesToHost) return true;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		return LobbyState->HasControllerManagePrivilege(this, true);
	}
	// Fail-Closed when LobbyState == nullptr: allow ONLY the local host server controller
	return IsLocalController();
}

void AMNA_LevelPlayerController::SanitizeFeatureConfig(FMNA_FeatureConfig& InOutConfig)
{
	const FMNA_FeatureConfig DefaultCfg = UMNA_DeveloperSettings::Get()
		? UMNA_DeveloperSettings::Get()->DefaultConfig
		: FMNA_FeatureConfig::MakeDefaultPreset();

	// 01_Identity
	InOutConfig.MaxNicknameLength = FMath::Clamp(InOutConfig.MaxNicknameLength, 3, 64);
	{
		FString CleanPrefix;
		for (TCHAR Ch : InOutConfig.DefaultNicknamePrefix.TrimStartAndEnd())
		{
			if (CleanPrefix.Len() >= 24) break;
			if (FChar::IsControl(Ch) || Ch == TEXT('?') || Ch == TEXT('&') || Ch == TEXT('=') || Ch == TEXT('#')) continue;
			CleanPrefix.AppendChar(Ch);
		}
		InOutConfig.DefaultNicknamePrefix = CleanPrefix.IsEmpty() ? TEXT("Player_") : CleanPrefix;
	}

	// 02_SessionAndLobby
	MNA_LevelPC_Private::SanitizeSafePackagePath(InOutConfig.DefaultLobbyMapPath, DefaultCfg.DefaultLobbyMapPath);
	MNA_LevelPC_Private::SanitizeSafePackagePath(InOutConfig.DefaultGameMapPath, DefaultCfg.DefaultGameMapPath);
	MNA_LevelPC_Private::SanitizeSafePackagePath(InOutConfig.PlayGameModeClassPath, DefaultCfg.PlayGameModeClassPath);
	InOutConfig.DefaultLobbyMaxPlayers = FMath::Clamp(InOutConfig.DefaultLobbyMaxPlayers, 1, 64);
	InOutConfig.LobbyReadyCountdownSeconds = FMath::Clamp(InOutConfig.LobbyReadyCountdownSeconds, 0, 30);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.LobbyCountdownDurationScale, 0.0f, 5.0f, 1.0f);
	if (!InOutConfig.DefaultLobbyModeTag.IsValid() ||
		!InOutConfig.DefaultLobbyModeTag.MatchesTag(FGameplayTag(MNA_Tags::Lobby_Mode_Standard).RequestDirectParent()))
	{
		InOutConfig.DefaultLobbyModeTag = MNA_Tags::Lobby_Mode_Standard;
	}

	// 03_ReconnectGrace
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.ReconnectGracePeriodSeconds, 0.0f, 600.0f, 60.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.ReconnectGraceDurationScale, 0.1f, 5.0f, 1.0f);
	InOutConfig.MaxConcurrentDisconnectedPawns = FMath::Clamp(InOutConfig.MaxConcurrentDisconnectedPawns, 1, 64);

	// 04_WorldPingAndVote
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.WorldPingEdgeMarginPx, 16.0f, 240.0f, 64.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.WorldPingRadialDeadzonePx, 12.0f, 160.0f, 38.0f);
	if (InOutConfig.WorldPingTypeStyles.Num() > 8) InOutConfig.WorldPingTypeStyles.SetNum(8);
	for (FMNA_WorldPingTypeStyle& Style : InOutConfig.WorldPingTypeStyles)
	{
		Style.DisplayLabel = UMNA_IdentityLibrary::TruncateUtf16Safe(Style.DisplayLabel.TrimStartAndEnd(), 48);
		Style.SubtitleText = UMNA_IdentityLibrary::TruncateUtf16Safe(Style.SubtitleText.TrimStartAndEnd(), 64);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.BeaconScale, 0.25f, 3.0f, 1.0f);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.LabelHeightOffset, 60.0f, 1000.0f, 368.0f);
		if (Style.MeshScale.ContainsNaN()) Style.MeshScale = FVector::OneVector;
		Style.MeshScale.X = FMath::Clamp(Style.MeshScale.X, 0.1, 10.0);
		Style.MeshScale.Y = FMath::Clamp(Style.MeshScale.Y, 0.1, 10.0);
		Style.MeshScale.Z = FMath::Clamp(Style.MeshScale.Z, 0.1, 10.0);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.ThemeColor.R, 0.0f, 4.0f, 1.0f);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.ThemeColor.G, 0.0f, 4.0f, 1.0f);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.ThemeColor.B, 0.0f, 4.0f, 1.0f);
		MNA_LevelPC_Private::ClampFiniteFloat(Style.ThemeColor.A, 0.0f, 1.0f, 1.0f);
	}
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.DefaultWorldPingDurationSeconds, 1.0f, 60.0f, 10.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.WorldPingDurationScale, 0.1f, 5.0f, 1.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.WorldPingMaxTraceDistance, 500.0f, 50000.0f, 10000.0f);
	InOutConfig.MaxActiveWorldPings = FMath::Clamp(InOutConfig.MaxActiveWorldPings, 1, 32);
	InOutConfig.DefaultVoteDurationSeconds = FMath::Clamp(InOutConfig.DefaultVoteDurationSeconds, 5, 180);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.VoteDurationScale, 0.1f, 5.0f, 1.0f);

	// 05_ChatAndModeration
	InOutConfig.MaxChatHistoryCapacity = FMath::Clamp(InOutConfig.MaxChatHistoryCapacity, 10, 500);
	InOutConfig.MaxChatMessageLength = FMath::Clamp(InOutConfig.MaxChatMessageLength, 16, 1024);
	InOutConfig.MaxChatMessageLines = FMath::Clamp(InOutConfig.MaxChatMessageLines, 1, 32);
	if (!UMNA_ChatStateComponent::IsPlayerSendableChannelTag(InOutConfig.DefaultChatChannelTag) || !InOutConfig.DefaultChatChannelTag.IsValid())
	{
		InOutConfig.DefaultChatChannelTag = MNA_Tags::Chat_Channel_Global;
	}
	InOutConfig.ChatRateLimitBurstCapacity = FMath::Clamp(InOutConfig.ChatRateLimitBurstCapacity, 1, 30);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.ChatRateLimitRefillRatePerSecond, 0.1f, 20.0f, 1.5f);
	MNA_LevelPC_Private::SanitizeWordList(InOutConfig.BlockedProfanityWords);
	MNA_LevelPC_Private::SanitizeWordList(InOutConfig.AllowlistedWords);

	// Prevent arbitrary file-system probing via ExternalSensitiveLexiconPath over RPC
	{
		const FString RawLexicon = InOutConfig.ExternalSensitiveLexiconPath.TrimStartAndEnd();
		if (RawLexicon.Len() > 256 ||
			RawLexicon.Contains(TEXT("..")) ||
			RawLexicon.Contains(TEXT(":")) ||
			RawLexicon.StartsWith(TEXT("\\")) ||
			RawLexicon.StartsWith(TEXT("/")))
		{
			InOutConfig.ExternalSensitiveLexiconPath.Reset();
		}
		else
		{
			InOutConfig.ExternalSensitiveLexiconPath = RawLexicon;
		}
	}
	InOutConfig.ProfanityMaskString = UMNA_IdentityLibrary::TruncateUtf16Safe(InOutConfig.ProfanityMaskString.TrimStartAndEnd(), 16);
	if (InOutConfig.ProfanityMaskString.IsEmpty()) InOutConfig.ProfanityMaskString = TEXT("***");

	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.DuplicateMessageWindowSeconds, 1.0f, 300.0f, 15.0f);
	InOutConfig.MaxIdenticalMessagesInWindow = FMath::Clamp(InOutConfig.MaxIdenticalMessagesInWindow, 1, 20);
	InOutConfig.FloodMessageCount = FMath::Clamp(InOutConfig.FloodMessageCount, 2, 60);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.FloodWindowSeconds, 1.0f, 120.0f, 8.0f);
	InOutConfig.MaxRepeatedCharRun = FMath::Clamp(InOutConfig.MaxRepeatedCharRun, 0, 128);
	InOutConfig.SpamStrikesBeforeAutoMute = FMath::Clamp(InOutConfig.SpamStrikesBeforeAutoMute, 1, 20);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.SpamAutoMuteBaseSeconds, 5.0f, 3600.0f, 30.0f);

	// 06_PersistenceAndUI
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.ScoreboardPingRefreshIntervalSeconds, 0.1f, 5.0f, 0.5f);
	InOutConfig.ScoreboardGoodPingThresholdMs = FMath::Clamp(InOutConfig.ScoreboardGoodPingThresholdMs, 10, 200);
	InOutConfig.ScoreboardFairPingThresholdMs = FMath::Clamp(
		InOutConfig.ScoreboardFairPingThresholdMs,
		FMath::Max(30, InOutConfig.ScoreboardGoodPingThresholdMs),
		500);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.ChatWidgetFadeDelayScale, 0.1f, 5.0f, 1.0f);
	InOutConfig.NetWarningPingMs = FMath::Clamp(InOutConfig.NetWarningPingMs, 30, 1000);
	InOutConfig.NetCriticalPingMs = FMath::Clamp(
		InOutConfig.NetCriticalPingMs,
		FMath::Max(60, InOutConfig.NetWarningPingMs),
		2000);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.NetWarningJitterMs, 5.0f, 500.0f, 35.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.NetWarningPacketLossPercent, 0.5f, 50.0f, 2.0f);
	MNA_LevelPC_Private::ClampFiniteFloat(
		InOutConfig.NetCriticalPacketLossPercent,
		FMath::Max(1.0f, InOutConfig.NetWarningPacketLossPercent),
		80.0f,
		8.0f);

	// 07_HostAuthority
	MNA_LevelPC_Private::ClampFiniteFloat(InOutConfig.DefaultHostMuteSeconds, 5.0f, 86400.0f, 300.0f);
}

bool AMNA_LevelPlayerController::IsClientLocalOnlyConsoleAction(EMNA_LevelConsoleAction Action)
{
	switch (Action)
	{
	case EMNA_LevelConsoleAction::OpenControlCenterUI:
	case EMNA_LevelConsoleAction::ToggleLobbyHUDPanel:
	case EMNA_LevelConsoleAction::ToggleLocalPlayerAFK:
	case EMNA_LevelConsoleAction::ToggleLocalPlayerReady:
	case EMNA_LevelConsoleAction::OpenHostAdminPanel:
	case EMNA_LevelConsoleAction::RearOpenHostAdminCenter:
	case EMNA_LevelConsoleAction::OpenChatModerationSampleGuide:
	case EMNA_LevelConsoleAction::ClientDisconnectSelf:
	case EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest:
	case EMNA_LevelConsoleAction::ReconnectToSavedServer:
	case EMNA_LevelConsoleAction::ToggleLocalSpectatorMode:
	case EMNA_LevelConsoleAction::StartMandatoryUnanimousVote:
	case EMNA_LevelConsoleAction::StartMandatoryMajorityVote:
	case EMNA_LevelConsoleAction::StartStandardTimedVote:
		return true;
	default:
		return false;
	}
}

bool AMNA_LevelPlayerController::IsGlobalControlCenterServerAction(EMNA_LevelConsoleAction Action)
{
	switch (Action)
	{
	case EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck:
	case EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase:
	case EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset:
	case EMNA_LevelConsoleAction::GrantReconnectTestGameplayState:
	case EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow:
	case EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset:
	case EMNA_LevelConsoleAction::SendFadeTestAnnouncement:
	case EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck:
		return true;
	default:
		return false;
	}
}

void AMNA_LevelPlayerController::RequestTeleportToZone(int32 ZoneIndex)
{
	if (IsMandatoryVoteLockActive()) return;
	if (MNAChatControllerComponent && MNAChatControllerComponent->IsChatInputActive()) return;

	ServerTeleportToZone(ZoneIndex);
}

void AMNA_LevelPlayerController::RequestExecuteConsoleAction(EMNA_LevelConsoleAction Action, AMNA_LevelActionConsole* SourceConsole)
{
	if (IsMandatoryVoteLockActive()) return;

	switch (Action)
	{
	case EMNA_LevelConsoleAction::OpenControlCenterUI:
		ToggleControlCenterUI();
		SetLastActionFeedback(TEXT("已打开全屏插件设置中心（快捷键 [C] / [Esc] 关闭）。"));
		return;

	case EMNA_LevelConsoleAction::ToggleLobbyHUDPanel:
		HandleToggleLobbyHUDPressed();
		return;

	case EMNA_LevelConsoleAction::ToggleLocalPlayerAFK:
		HandleToggleAFKPressed();
		if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, true);
		return;

	case EMNA_LevelConsoleAction::ToggleLocalPlayerReady:
		HandleToggleReadyPressed();
		if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, true);
		return;

	case EMNA_LevelConsoleAction::OpenHostAdminPanel:
	case EMNA_LevelConsoleAction::RearOpenHostAdminCenter:
		OpenHostAdminFromControlCenter();
		if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, true);
		return;

	case EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck:
		if (MNAChatControllerComponent)
		{
			FMNA_ChatMessageItem SampleGuide;
			SampleGuide.SequenceId = -1;
			SampleGuide.ChannelTag = MNA_Tags::Chat_Channel_System;
			SampleGuide.SenderNickname = TEXT("后1站·商业风控实测指引");
			SampleGuide.MessageType = EMNA_ChatMessageType::CommandFeedback;
			SampleGuide.Timestamp = FDateTime::UtcNow();
			SampleGuide.MessageContent =
				TEXT("【后 1 站 · 商业级聊天风控实测词条（可直接复制粘贴测试）】\n")
				TEXT("① 变形敏感词：f.u.c.k 、 傻 逼 -> 精准打码 ***（正常英文 assassin / class / spice / spicy 零误伤放行）\n")
				TEXT("② 外语拦截：Привет 、 안녕 、 こんにちは -> 立即拦截（中文/英文/Emoji 😀🔥 正常发送）\n")
				TEXT("③ 严禁网址 URL：https://a.com 、 www.baidu.com 、 test。com -> 立即拦截（v1.2.5 正常放行）\n")
				TEXT("④ 反刷屏机制：连续重复发同一句或超长复读字符 -> 自动触发升级禁言！");
			MNAChatControllerComponent->ClientReceivePrivateChatMessage(SampleGuide);
			MNAChatControllerComponent->OpenChatInput();
		}
		ServerExecuteConsoleAction(Action);
		return;

	case EMNA_LevelConsoleAction::OpenChatModerationSampleGuide:
		if (MNAChatControllerComponent)
		{
			FMNA_ChatMessageItem SampleGuide;
			SampleGuide.SequenceId = -1;
			SampleGuide.ChannelTag = MNA_Tags::Chat_Channel_System;
			SampleGuide.SenderNickname = TEXT("商业风控实测指引");
			SampleGuide.MessageType = EMNA_ChatMessageType::CommandFeedback;
			SampleGuide.Timestamp = FDateTime::UtcNow();
			SampleGuide.MessageContent =
				TEXT("【第 5 站 · 商业级聊天风控 4 项实测样例（现已打开输入框）】\n")
				TEXT("① 敏感词与变形拆字：试发 f.u.c.k、傻 逼、草泥马 -> 自动精准打码 ***（正常英文 class/pass/spice 不误伤）\n")
				TEXT("② 严格语言白名单：中文/英文/Emoji(😀🔥) 正常发送；复制俄文 Привет、韩文 안녕、日文 こんにちは -> 立即拦截\n")
				TEXT("③ 严禁网址链接：输入 https://a.com、www.baidu.com、test。com -> 立即拦截（版本号 v1.2 正常放行）\n")
				TEXT("④ 反刷屏与多行触底：连续重复发同一句话或 aaaaaaaaa 触发自动禁言；发送多行长文本自动滚到最底部！");
			MNAChatControllerComponent->ClientReceivePrivateChatMessage(SampleGuide);
			MNAChatControllerComponent->OpenChatInput();
			SetLastActionFeedback(TEXT("已在左下角聊天框输出 4 项商业级风控测试样例并激活深色高对比度输入框！"));
			if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, true);
		}
		return;

	case EMNA_LevelConsoleAction::ClientDisconnectSelf:
	case EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest:
		if (HasAuthority() && !IsInDisconnectedStandaloneState())
		{
			const FString Msg = (Action == EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest)
				? TEXT("提示：当前窗口是【房主服务器】！请让【客户端窗口 2】先在 1 号台领积分装备，再在本 2 号台按 [E] 主动断线、按 [F6] 重连后去 3 号台核验快照恢复！")
				: TEXT("提示：当前窗口是【房主服务器】！请切换到【客户端窗口 2】走上黄色站台并按 [E] 触发断线测试。");
			SetLastActionFeedback(Msg);
			if (SourceConsole) SourceConsole->SetResultDisplay(Msg, false);
			return;
		}
		TriggerRealClientDisconnect(Action == EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest);
		return;

	case EMNA_LevelConsoleAction::ToggleLocalSpectatorMode:
		HandleToggleSpectatorPressed();
		if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, true);
		return;

	case EMNA_LevelConsoleAction::ReconnectToSavedServer:
		ReconnectToLastServer();
		if (SourceConsole) SourceConsole->SetResultDisplay(LastActionFeedback, IsInDisconnectedStandaloneState());
		return;

	case EMNA_LevelConsoleAction::StartMandatoryUnanimousVote:
		if (MNAChatControllerComponent)
		{
			MNAChatControllerComponent->ServerStartMandatoryVote(
				EMNA_VoteType::ReadyCheck,
				TEXT("全员就位确认：是否全体同意进入下一阶段？"));
			SetLastActionFeedback(TEXT("已向服务端请求发起【强制暂停投票：全员一致同意】，等待权威确认。"));
		}
		return;

	case EMNA_LevelConsoleAction::StartMandatoryMajorityVote:
		if (MNAChatControllerComponent)
		{
			MNAChatControllerComponent->ServerStartMandatoryVote(
				EMNA_VoteType::Custom,
				TEXT("团队路线表决：是否同意开启高难度挑战？"));
			SetLastActionFeedback(TEXT("已向服务端请求发起【强制暂停投票：过半数通过】，等待权威确认。"));
		}
		return;

	case EMNA_LevelConsoleAction::StartStandardTimedVote:
		if (MNAChatControllerComponent)
		{
			MNAChatControllerComponent->ServerStartVote(
				EMNA_VoteType::Custom,
				TEXT("常规限时表决：是否切换下一挑战路线？（不暂停时间，按 F8 赞成 / F9 反对）"));
			SetLastActionFeedback(TEXT("已向服务端请求发起【常规限时投票】，等待权威确认。"));
		}
		return;

	default:
		break;
	}

	ServerExecuteConsoleAction(Action);
}

void AMNA_LevelPlayerController::ApplyLiveFeatureConfigOverride(const FMNA_FeatureConfig& NewConfig)
{
	if (!HasLocalHostSettingsPrivilege())
	{
		SetLastActionFeedback(TEXT("【权限受限】全局设置已受房主最高权限保护，仅房主窗口可修改全局参数！"));
		return;
	}

	if (HasAuthority())
	{
		FMNA_FeatureConfig SanitizedConfig = NewConfig;
		SanitizeFeatureConfig(SanitizedConfig);
		if (AMNA_LevelGameState* LevelGS = GetWorld() ? GetWorld()->GetGameState<AMNA_LevelGameState>() : nullptr)
		{
			LevelGS->SetShowcaseFeatureConfigOverride_Authority(SanitizedConfig);
		}
		else
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(SanitizedConfig);
		}
		SetLastActionFeedback(TEXT("已将实时参数配置同步生效至服务端与全部联机客户端窗口！"));
		return;
	}

	// Client never mutates UMNA_DeveloperSettings locally before server authority confirms & replicates
	ServerApplyFeatureConfigOverride(NewConfig);
	SetLastActionFeedback(TEXT("已向服务端提交参数修改请求，等待房主权威同步..."));
}

void AMNA_LevelPlayerController::ResetLiveFeatureConfigToDefault()
{
	if (!HasLocalHostSettingsPrivilege())
	{
		SetLastActionFeedback(TEXT("【权限受限】全局设置已受房主最高权限保护，仅房主窗口可执行重置！"));
		return;
	}

	if (HasAuthority())
	{
		if (AMNA_LevelGameState* LevelGS = GetWorld() ? GetWorld()->GetGameState<AMNA_LevelGameState>() : nullptr)
		{
			LevelGS->ClearShowcaseFeatureConfigOverride_Authority();
		}
		else
		{
			UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
		}
		SetLastActionFeedback(TEXT("已将全部插件参数恢复为默认配置。"));
		return;
	}

	ServerResetFeatureConfigOverride();
	SetLastActionFeedback(TEXT("已向服务端提交重置默认配置请求，等待权威同步..."));
}

void AMNA_LevelPlayerController::RequestSetShowcaseNetSimPreset(EMNA_NetSimPreset NewPreset)
{
	if (IsInDisconnectedStandaloneState())
	{
		SetLastActionFeedback(TEXT("提示：当前处于断线独立预览态，无法修改联机房间弱网模拟预设。"));
		return;
	}
	if (HasAuthority())
	{
		ServerSetShowcaseNetSimPreset_Implementation(NewPreset);
		return;
	}
	ServerSetShowcaseNetSimPreset(NewPreset);
}

void AMNA_LevelPlayerController::SetLastActionFeedback(const FString& InFeedback)
{
	if (LastActionFeedback == InFeedback) return;
	LastActionFeedback = InFeedback;
	if (ShowcaseHUDWidget) ShowcaseHUDWidget->RefreshHUDTelemetry();
}

// ============================================================================
// Server / Client RPC Implementations (Shipping-Guarded & Validated)
// ============================================================================

bool AMNA_LevelPlayerController::ServerExecuteConsoleAction_Validate(EMNA_LevelConsoleAction Action)
{
	return static_cast<uint8>(Action) <= static_cast<uint8>(EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset);
}

void AMNA_LevelPlayerController::ServerExecuteConsoleAction_Implementation(EMNA_LevelConsoleAction Action)
{
#if !UE_BUILD_SHIPPING
	if (IsMandatoryVoteLockActive())
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：强制暂停投票进行中，暂不可操作控制台。"), false);
		return;
	}

	if (IsClientLocalOnlyConsoleAction(Action))
	{
		ClientNotifyShowcaseFeedback(TEXT("【安全拦截】该本地交互操作不允许经由服务端控制台 RPC 执行。"), false);
		return;
	}

	const double ServerNow = MNA_LevelPC_Private::GetAuthorityClockSeconds(this);
	if (ServerNow - LastConsoleActionServerTime >= 0.0 &&
		ServerNow - LastConsoleActionServerTime < MNA_LevelPC_Private::ConsoleActionCooldownSeconds)
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：控制台操作过于频繁，请稍后再试。"), false);
		return;
	}
	LastConsoleActionServerTime = ServerNow;

	AMNA_LevelArenaBuilder* Builder = GetCachedArenaBuilder();
	if (!Builder)
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：服务端未找到场景构建器 AMNA_LevelArenaBuilder。"), false);
		return;
	}

	AMNA_LevelActionConsole* MatchingConsole = Builder->FindConsoleByAction(Action);
	if (!IsGlobalControlCenterServerAction(Action) && MatchingConsole)
	{
		const AActor* RefActor = GetPawn() ? static_cast<const AActor*>(GetPawn()) : static_cast<const AActor*>(GetViewTarget());
		const FVector RefLoc = RefActor ? RefActor->GetActorLocation() : GetFocalLocation();
		const float Dist2D = FVector::Dist2D(RefLoc, MatchingConsole->GetActorLocation());
		if (Dist2D > MNA_LevelPC_Private::MaxConsoleInteractDistance2D)
		{
			ClientNotifyShowcaseFeedback(TEXT("【距离校验拦截】请走近对应站点控制台后再按 [E] 操作！"), false);
			return;
		}
	}

	bool bSuccess = true;
	const FString Report = Builder->ExecuteServerConsoleAction(Action, this, bSuccess);

	if (MatchingConsole)
	{
		MatchingConsole->SetResultDisplay(Report, bSuccess);
	}

	if (bSuccess && Action != EMNA_LevelConsoleAction::SendFadeTestAnnouncement)
	{
		if (UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this))
		{
			ChatState->SendSystemAnnouncement_Authority(Report, false);
		}
	}

	ClientReceiveConsoleActionResult(Action, Report, bSuccess);
#else
	ClientNotifyShowcaseFeedback(TEXT("Showcase debug RPC disabled in Shipping build."), false);
#endif
}

void AMNA_LevelPlayerController::ClientReceiveConsoleActionResult_Implementation(
	EMNA_LevelConsoleAction Action,
	const FString& ReportText,
	bool bSuccess)
{
	SetLastActionFeedback(ReportText);

	if (bIsControlCenterOpen && ControlCenterWidget)
	{
		ControlCenterWidget->SetStatusBannerMessage(ReportText);
		ControlCenterWidget->RefreshFromActiveSettings();
	}
}

void AMNA_LevelPlayerController::ClientNotifyShowcaseFeedback_Implementation(const FString& FeedbackMessage, bool bIsSuccess)
{
	SetLastActionFeedback(FeedbackMessage);

	if (bIsControlCenterOpen && ControlCenterWidget)
	{
		ControlCenterWidget->SetStatusBannerMessage(FeedbackMessage);
		if (!bIsSuccess) ControlCenterWidget->RefreshFromActiveSettings();
	}
}

bool AMNA_LevelPlayerController::TryExecuteAuthoritativeTeleportToZone(int32 ZoneIndex)
{
	if (IsMandatoryVoteLockActive())
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：强制暂停投票锁屏期间禁止传送！"), false);
		return false;
	}

	const double ServerNow = MNA_LevelPC_Private::GetAuthorityClockSeconds(this);
	if (ServerNow - LastTeleportServerTime >= 0.0 &&
		ServerNow - LastTeleportServerTime < MNA_LevelPC_Private::TeleportCooldownSeconds)
	{
		return false;
	}
	LastTeleportServerTime = ServerNow;

	AMNA_LevelArenaBuilder* Builder = GetCachedArenaBuilder();
	const TArray<FMNA_ShowcaseZoneDescriptor>& Zones = (Builder && Builder->GetZoneDescriptors().Num() > 0)
		? Builder->GetZoneDescriptors()
		: AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors();

	const FMNA_ShowcaseZoneDescriptor* TargetZone = nullptr;
	for (const FMNA_ShowcaseZoneDescriptor& Zone : Zones)
	{
		if (Zone.ZoneIndex == ZoneIndex)
		{
			TargetZone = &Zone;
			break;
		}
	}
	if (!TargetZone)
	{
		ClientNotifyShowcaseFeedback(TEXT("【传送拦截】目标站点编号无效。"), false);
		return false;
	}

	APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：当前处于观战无实体状态，无法执行站点传送。"), false);
		return false;
	}

	const FVector BaseLoc = TargetZone->TeleportLandingLocation;
	const FRotator BaseRot = TargetZone->TeleportLandingRotation;
	static const FVector CandidateOffsets[5] = {
		FVector::ZeroVector,
		FVector(0.0f, 110.0f, 10.0f),
		FVector(0.0f, -110.0f, 10.0f),
		FVector(0.0f, 220.0f, 16.0f),
		FVector(0.0f, -220.0f, 16.0f)
	};

	bool bTeleported = false;
	for (const FVector& Offset : CandidateOffsets)
	{
		if (MyPawn->TeleportTo(BaseLoc + Offset, BaseRot, false, /*bNoCheck=*/false))
		{
			bTeleported = true;
			break;
		}
	}

	if (!bTeleported)
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：目标站点落点暂时被占用，请稍后再试。"), false);
		return false;
	}

	SetControlRotation(BaseRot);
	ClientSetRotation(BaseRot, true);
	ClientNotifyShowcaseFeedback(FString::Printf(TEXT("已传送至 -> %s"), *TargetZone->ZoneTitle), true);
	return true;
}

bool AMNA_LevelPlayerController::ServerTeleportToZone_Validate(int32 ZoneIndex)
{
	return ZoneIndex >= 0 && ZoneIndex < 64;
}

void AMNA_LevelPlayerController::ServerTeleportToZone_Implementation(int32 ZoneIndex)
{
#if !UE_BUILD_SHIPPING
	TryExecuteAuthoritativeTeleportToZone(ZoneIndex);
#else
	ClientNotifyShowcaseFeedback(TEXT("Showcase teleport RPC disabled in Shipping build."), false);
#endif
}

bool AMNA_LevelPlayerController::ServerTeleportToLocation_Validate(
	FVector TargetLocation,
	FRotator TargetRotation,
	const FString& ZoneTitle)
{
	if (TargetLocation.ContainsNaN() || TargetRotation.ContainsNaN()) return false;
	if (ZoneTitle.Len() > 128) return false;
	return true;
}

void AMNA_LevelPlayerController::ServerTeleportToLocation_Implementation(
	FVector TargetLocation,
	FRotator TargetRotation,
	const FString& ZoneTitle)
{
#if !UE_BUILD_SHIPPING
	if (TargetLocation.ContainsNaN() || TargetRotation.ContainsNaN()) return;
	if (IsMandatoryVoteLockActive())
	{
		ClientNotifyShowcaseFeedback(TEXT("提示：强制暂停投票锁屏期间禁止传送！"), false);
		return;
	}

	AMNA_LevelArenaBuilder* Builder = GetCachedArenaBuilder();
	const TArray<FMNA_ShowcaseZoneDescriptor>& Zones = (Builder && Builder->GetZoneDescriptors().Num() > 0)
		? Builder->GetZoneDescriptors()
		: AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors();

	int32 MatchedZoneIdx = INDEX_NONE;
	for (const FMNA_ShowcaseZoneDescriptor& Zone : Zones)
	{
		if (FVector::Dist(TargetLocation, Zone.TeleportLandingLocation) <= MNA_LevelPC_Private::TeleportLocationMatchTolerance)
		{
			MatchedZoneIdx = Zone.ZoneIndex;
			break;
		}
	}

	if (MatchedZoneIdx == INDEX_NONE)
	{
		ClientNotifyShowcaseFeedback(TEXT("【安全拦截】服务端拒绝非法坐标瞬移：仅允许传送至合法演示站点！"), false);
		return;
	}

	TryExecuteAuthoritativeTeleportToZone(MatchedZoneIdx);
#else
	ClientNotifyShowcaseFeedback(TEXT("Showcase teleport RPC disabled in Shipping build."), false);
#endif
}

bool AMNA_LevelPlayerController::ServerApplyFeatureConfigOverride_Validate(const FMNA_FeatureConfig& NewConfig)
{
	if (NewConfig.BlockedProfanityWords.Num() > 512 || NewConfig.AllowlistedWords.Num() > 512) return false;
	if (NewConfig.WorldPingTypeStyles.Num() > 32) return false;
	return true;
}

void AMNA_LevelPlayerController::ServerApplyFeatureConfigOverride_Implementation(const FMNA_FeatureConfig& NewConfig)
{
#if !UE_BUILD_SHIPPING
	if (!HasServerHostSettingsPrivilege_Authority(false))
	{
		const FString RejectMsg = TEXT("【权限拦截】服务端拒绝修改：全局设置受房主权限保护，仅房主可修改！");
		SetLastActionFeedback(RejectMsg);
		ClientNotifyShowcaseFeedback(RejectMsg, false);
		return;
	}

	const double ServerNow = MNA_LevelPC_Private::GetAuthorityClockSeconds(this);
	if (ServerNow - LastConfigOverrideServerTime >= 0.0 &&
		ServerNow - LastConfigOverrideServerTime < MNA_LevelPC_Private::ConfigOverrideCooldownSeconds)
	{
		return;
	}
	LastConfigOverrideServerTime = ServerNow;

	FMNA_FeatureConfig SanitizedConfig = NewConfig;
	SanitizeFeatureConfig(SanitizedConfig);

	if (AMNA_LevelGameState* LevelGS = GetWorld() ? GetWorld()->GetGameState<AMNA_LevelGameState>() : nullptr)
	{
		LevelGS->SetShowcaseFeatureConfigOverride_Authority(SanitizedConfig);
	}
	else
	{
		UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(SanitizedConfig);
	}
#else
	ClientNotifyShowcaseFeedback(TEXT("Showcase config override RPC disabled in Shipping build."), false);
#endif
}

bool AMNA_LevelPlayerController::ServerResetFeatureConfigOverride_Validate()
{
	return true;
}

void AMNA_LevelPlayerController::ServerResetFeatureConfigOverride_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (!HasServerHostSettingsPrivilege_Authority(false))
	{
		const FString RejectMsg = TEXT("【权限拦截】服务端拒绝重置：全局设置受房主权限保护，仅房主可重置！");
		SetLastActionFeedback(RejectMsg);
		ClientNotifyShowcaseFeedback(RejectMsg, false);
		return;
	}

	if (AMNA_LevelGameState* LevelGS = GetWorld() ? GetWorld()->GetGameState<AMNA_LevelGameState>() : nullptr)
	{
		LevelGS->ClearShowcaseFeatureConfigOverride_Authority();
	}
	else
	{
		UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
	}
#else
	ClientNotifyShowcaseFeedback(TEXT("Showcase config reset RPC disabled in Shipping build."), false);
#endif
}

bool AMNA_LevelPlayerController::ServerSetShowcaseNetSimPreset_Validate(EMNA_NetSimPreset NewPreset)
{
	return static_cast<uint8>(NewPreset) <= static_cast<uint8>(EMNA_NetSimPreset::SeverePacketLoss);
}

void AMNA_LevelPlayerController::ServerSetShowcaseNetSimPreset_Implementation(EMNA_NetSimPreset NewPreset)
{
#if !UE_BUILD_SHIPPING
	if (!HasServerHostSettingsPrivilege_Authority(true))
	{
		const FString RejectMsg = TEXT("【权限拦截】仅房主可切换全局弱网模拟预设！");
		SetLastActionFeedback(RejectMsg);
		ClientNotifyShowcaseFeedback(RejectMsg, false);
		return;
	}

	if (AMNA_LevelGameState* LevelGS = GetWorld() ? GetWorld()->GetGameState<AMNA_LevelGameState>() : nullptr)
	{
		LevelGS->SetShowcaseNetSimPreset_Authority(NewPreset);
	}
	else
	{
		UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(this, NewPreset);
	}

	const FString Feedback = FString::Printf(
		TEXT("📡 已切换弱网模拟档位：%s（关闭控制中心后可在屏幕右上角观察弱网健康度告警胶囊）"),
		*UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(NewPreset));
	ClientNotifyShowcaseFeedback(Feedback, true);
#else
	ClientNotifyShowcaseFeedback(TEXT("Weak-network simulation RPC disabled in Shipping build."), false);
#endif
}

// ============================================================================
// Hotkeys & Local Interaction Handlers
// ============================================================================

FString AMNA_LevelPlayerController::GetNumberedPingTypeBadge(EMNA_PingType InPingType)
{
	switch (InPingType)
	{
	case EMNA_PingType::Location:    return TEXT("1 · 位置标记");
	case EMNA_PingType::Danger:      return TEXT("2 · 危险警报");
	case EMNA_PingType::Item:        return TEXT("3 · 物资标记");
	case EMNA_PingType::Help:        return TEXT("4 · 请求支援");
	case EMNA_PingType::Acknowledge: return TEXT("5 · 收到确认");
	default:                         return UMNA_LobbyStateComponent::GetPingTypeDisplayName(InPingType);
	}
}

void AMNA_LevelPlayerController::SelectPingTypeOnly(EMNA_PingType InPingType)
{
	if (IsGameplayHotkeyBlocked()) return;
	SelectedPingType = InPingType;
	SetLastActionFeedback(FString::Printf(
		TEXT("已切换 3D 标点类型为：【%s】 -> 请将准星对准目标按 [G] 或鼠标中键放置标点！"),
		*GetNumberedPingTypeBadge(SelectedPingType)));
}

bool AMNA_LevelPlayerController::PlaceSelectedPingFromView()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return false;
	const float MaxDist = UMNA_DeveloperSettings::GetActiveConfig().WorldPingMaxTraceDistance;
	const bool bPlaced = MNAChatControllerComponent->RequestWorldPingFromView(SelectedPingType, MaxDist);
	SetLastActionFeedback(bPlaced
		? FString::Printf(
			TEXT("已请求放置【%s】3D 战术标点！（按 [1]~[5] 或 [T] 仅切换标点类型）"),
			*GetNumberedPingTypeBadge(SelectedPingType))
		: TEXT("3D 标点放置失败：请将准星对准前方地面或靶墙表面再按 [G] 或鼠标中键（或检查是否被房主禁标点）。"));
	return bPlaced;
}

void AMNA_LevelPlayerController::HandleInteractPressed()
{
	if (IsGameplayHotkeyBlocked()) return;

	if (const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState))
	{
		if (LobbyComp->IsSpectating())
		{
			if (MNAChatControllerComponent)
			{
				MNAChatControllerComponent->RequestCycleSpectatorTarget(1);
				SetLastActionFeedback(TEXT("【观战视角】已请求切换至下一位在场队友视角（[Q] 上一位 / [E] 下一位 / [B] 退出观战）。"));
			}
			return;
		}
	}

	AMNA_LevelCharacter* MyChar = Cast<AMNA_LevelCharacter>(GetPawn());
	if (!MyChar) return;

	AActor* Focused = MyChar->FindFocusedInteractActor(420.0f);
	if (!Focused)
	{
		SetLastActionFeedback(TEXT("请走近当前测试站右侧的交互控制台，对准后按 [E] 键操作！"));
		return;
	}

	if (AMNA_LevelActionConsole* Console = Cast<AMNA_LevelActionConsole>(Focused))
	{
		RequestExecuteConsoleAction(Console->GetConsoleAction(), Console);
	}
}

void AMNA_LevelPlayerController::HandlePlacePingPressed()
{
	PlaceSelectedPingFromView();
}

void AMNA_LevelPlayerController::HandleCyclePingTypePressed()
{
	if (IsGameplayHotkeyBlocked()) return;
	const uint8 NextIdx = (static_cast<uint8>(SelectedPingType) + 1) % 5;
	SelectPingTypeOnly(static_cast<EMNA_PingType>(NextIdx));
}

void AMNA_LevelPlayerController::HandleToggleControlCenterPressed()
{
	if (IsMandatoryVoteLockActive()) return;
	if (MNAChatControllerComponent &&
		(MNAChatControllerComponent->IsChatInputActive() ||
		 MNAChatControllerComponent->IsHostAdminPanelOpen() ||
		 MNAChatControllerComponent->IsPingRadialWheelOpen()))
	{
		return;
	}
	ToggleControlCenterUI();
}

void AMNA_LevelPlayerController::HandleToggleHostAdminPressed()
{
	if (IsMandatoryVoteLockActive()) return;
	if (MNAChatControllerComponent &&
		(MNAChatControllerComponent->IsChatInputActive() ||
		 MNAChatControllerComponent->IsPingRadialWheelOpen()))
	{
		return;
	}
	ToggleHostAdminUI();
}

void AMNA_LevelPlayerController::HandleScoreboardPressed()
{
	if (IsGameplayHotkeyBlocked()) return;
	if (MNAChatControllerComponent) MNAChatControllerComponent->ShowScoreboard();
}

void AMNA_LevelPlayerController::HandleScoreboardReleased()
{
	if (MNAChatControllerComponent) MNAChatControllerComponent->HideScoreboard();
}

void AMNA_LevelPlayerController::HandleChatPressed()
{
	if (IsMandatoryVoteLockActive() || bIsControlCenterOpen || !MNAChatControllerComponent) return;
	if (MNAChatControllerComponent->IsHostAdminPanelOpen() || MNAChatControllerComponent->IsPingRadialWheelOpen()) return;
	MNAChatControllerComponent->ToggleChatInput();
}

void AMNA_LevelPlayerController::HandleToggleReadyPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
	if (LobbyComp && LobbyComp->IsSpectating())
	{
		SetLastActionFeedback(TEXT("提示：观战席玩家无法切换大厅准备状态。"));
		return;
	}
	const bool bNewReady = !(LobbyComp && LobbyComp->IsLobbyReady());
	MNAChatControllerComponent->ServerSetLobbyReady(bNewReady);
	SetLastActionFeedback(FString::Printf(TEXT("已向服务端请求切换准备状态为：【%s】"), bNewReady ? TEXT("已准备") : TEXT("未准备")));
}

void AMNA_LevelPlayerController::HandleToggleAFKPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableAFKStatusToggle)
	{
		SetLastActionFeedback(TEXT("提示：当前房间已关闭暂离 (AFK) 状态切换功能。"));
		return;
	}
	bool bCurrentlyAFK = false;
	if (UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState))
	{
		bCurrentlyAFK = LobbyComp->IsPlayerAFK();
	}
	const EMNA_PlayerOnlineStatus TargetStatus = bCurrentlyAFK ? EMNA_PlayerOnlineStatus::Online : EMNA_PlayerOnlineStatus::AFK;
	MNAChatControllerComponent->ServerSetOnlineStatus(TargetStatus);
	SetLastActionFeedback(FString::Printf(
		TEXT("已向服务端请求切换在线状态为：【%s】"),
		TargetStatus == EMNA_PlayerOnlineStatus::AFK ? TEXT("暂离 AFK") : TEXT("正常在线")));
}

void AMNA_LevelPlayerController::HandleVoteYesPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState || !LobbyState->IsVoteInProgress() || LobbyState->IsMandatoryVoteActive()) return;
	MNAChatControllerComponent->ServerCastVote(true);
	SetLastActionFeedback(TEXT("已向服务端提交【赞成票】（F8 / Y），等待统计更新..."));
}

void AMNA_LevelPlayerController::HandleVoteNoPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState || !LobbyState->IsVoteInProgress() || LobbyState->IsMandatoryVoteActive()) return;
	MNAChatControllerComponent->ServerCastVote(false);
	SetLastActionFeedback(TEXT("已向服务端提交【反对票】（F9 / N），等待统计更新..."));
}

void AMNA_LevelPlayerController::HandleToggleLobbyHUDPressed()
{
	if (IsMandatoryVoteLockActive() || bIsControlCenterOpen || !MNAChatControllerComponent) return;
	if (MNAChatControllerComponent->IsChatInputActive() ||
		MNAChatControllerComponent->IsHostAdminPanelOpen() ||
		MNAChatControllerComponent->IsPingRadialWheelOpen())
	{
		return;
	}

	if (MNAChatControllerComponent->IsLobbyHUDOpen())
	{
		MNAChatControllerComponent->HideLobbyHUD();
		FInputModeGameOnly GameMode;
		SetInputMode(GameMode);
		bShowMouseCursor = false;
		SetLastActionFeedback(TEXT("已关闭准备大厅面板。"));
	}
	else
	{
		CancelActiveSprintOnPawn();
		MNAChatControllerComponent->ShowLobbyHUD(UMNA_LobbyHUDWidget::StaticClass());
		FInputModeGameAndUI LobbyMode;
		LobbyMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		LobbyMode.SetHideCursorDuringCapture(false);
		SetInputMode(LobbyMode);
		bShowMouseCursor = true;
		SetLastActionFeedback(TEXT("已打开准备大厅面板（鼠标已激活，按 [M] 可切换自由视角/光标，按 [L] 关闭）。"));
	}
}

void AMNA_LevelPlayerController::HandleToggleLobbyCursorPressed()
{
	if (IsMandatoryVoteLockActive() || bIsControlCenterOpen || !MNAChatControllerComponent) return;
	if (MNAChatControllerComponent->IsChatInputActive() ||
		MNAChatControllerComponent->IsHostAdminPanelOpen() ||
		MNAChatControllerComponent->IsPingRadialWheelOpen())
	{
		return;
	}
	MNAChatControllerComponent->ToggleLobbyCursor();
}

void AMNA_LevelPlayerController::HandleReconnectHotkeyPressed()
{
	if (IsGameplayHotkeyBlocked()) return;
	ReconnectToLastServer();
}

void AMNA_LevelPlayerController::HandleRadialPingWheelPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	CancelActiveSprintOnPawn();
	MNAChatControllerComponent->OpenPingRadialWheel();
}

void AMNA_LevelPlayerController::HandleRadialPingWheelReleased()
{
	if (!MNAChatControllerComponent) return;
	if (MNAChatControllerComponent->CloseAndCommitPingRadialWheel())
	{
		SetLastActionFeedback(TEXT("已通过 [V] 5 扇区战术标点轮盘请求放置 3D 战术标点！（背对标点可观察屏幕边缘方向箭头）"));
	}
}

void AMNA_LevelPlayerController::HandleToggleSpectatorPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableSpectatorSystem)
	{
		SetLastActionFeedback(TEXT("提示：当前房间未启用多人观战系统。"));
		return;
	}
	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
	if (LobbyComp && LobbyComp->IsWaitingForLateJoinDeploy())
	{
		SetLastActionFeedback(TEXT("提示：你正处于【观战待部署】席位，无法自行退出观战，请等待房主一键部署上场！"));
		return;
	}
	MNAChatControllerComponent->ToggleSpectating();
	SetLastActionFeedback(TEXT("已向服务端提交观战模式切换请求..."));
}

void AMNA_LevelPlayerController::HandleSpectatorPrevTargetPressed()
{
	if (IsGameplayHotkeyBlocked() || !MNAChatControllerComponent) return;
	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
	if (!LobbyComp || !LobbyComp->IsSpectating()) return;
	MNAChatControllerComponent->RequestCycleSpectatorTarget(-1);
	SetLastActionFeedback(TEXT("【观战视角】已请求切换至上一位在场队友视角（[Q] 上一位 / [E] 下一位 / [B] 退出观战）。"));
}
