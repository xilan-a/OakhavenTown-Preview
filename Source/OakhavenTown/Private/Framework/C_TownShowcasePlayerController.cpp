// Copyright @Cooker Dev

#include "Framework/C_TownShowcasePlayerController.h"

#include "Actors/C_TownShowcasePlayerCharacter.h"
#include "Components/CB_EGAPlayerSessionComponent.h"
#include "Components/C_CardGameSessionComponent.h"
#include "Components/InputComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "InputCoreTypes.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/CB_EGATownDirectorWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "UI/SEGA_AgyCliSettingsOverlay.h"
#include "UI/SOakhavenNoticeBoardOverlay.h"
#include "UI/SOakhavenStationCraftOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWeakWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace OakhavenShowcasePCInternal
{
	static const FName MicroTownLaunchSettingsBlockingSource(TEXT("EGA_LLMLaunchSettings"));
	static const FName TownNoticeBoardBlockingSource(TEXT("Oakhaven_TownNoticeBoard"));
	static const FName StationCraftBlockingSource(TEXT("Oakhaven_StationCraft"));
}

AC_TownShowcasePlayerController::AC_TownShowcasePlayerController()
{
	EGASessionComponent = CreateDefaultSubobject<UCB_EGAPlayerSessionComponent>(TEXT("EGASessionComponent"));
	CardGameSessionComponent = CreateDefaultSubobject<UC_CardGameSessionComponent>(TEXT("CardGameSessionComponent"));
}

void AC_TownShowcasePlayerController::BeginPlay()
{
	Super::BeginPlay();

	// Interactive PIE/Game startup: automatically open the 4-mode LLM Launch & Ping overlay ONLY in L_EGA_MicroTown
	// on the local host before automatic NPC LLM loops start (L_OakhavenTown, all other maps, and automation tests remain untouched).
	if (!IsLocalController() || !HasAuthority() || GIsAutomationTesting || bHasShownStartupOverlay) return;
	UWorld* World = GetWorld();
	if (!UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(World)) return;

	TWeakObjectPtr<AC_TownShowcasePlayerController> WeakThis(this);
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakThis]()
	{
		AC_TownShowcasePlayerController* StrongThis = WeakThis.Get();
		if (!IsValid(StrongThis) || !StrongThis->IsLocalController() || StrongThis->bHasShownStartupOverlay || GIsAutomationTesting) return;
		if (!UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(StrongThis->GetWorld())) return;
		StrongThis->bHasShownStartupOverlay = true;
		StrongThis->OpenLLMLaunchSettingsOverlay(/*bInStartupLaunchMode=*/true);
	}));
}

void AC_TownShowcasePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		if (UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(GetWorld()))
		{
			InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AC_TownShowcasePlayerController::ToggleAgySettingsOverlay);
		}
		FInputKeyBinding& EscBinding = InputComponent->BindKey(
			EKeys::Escape, IE_Pressed, this, &AC_TownShowcasePlayerController::HandleCardGameEscapeKey);
		EscBinding.bConsumeInput = false;

		auto BindNonBlockingDialogueShiftKey = [this](const FKey& Key, TFunction<void()> Handler)
		{
			FInputKeyBinding KeyBinding(FInputChord(Key, /*bInShift=*/true, /*bInCtrl=*/false, /*bInAlt=*/false, /*bInCmd=*/false), IE_Pressed);
			KeyBinding.bConsumeInput = true;
			KeyBinding.KeyDelegate = FInputActionUnifiedDelegate(
				FInputActionHandlerSignature::CreateWeakLambda(this, [Handler = MoveTemp(Handler)]()
				{
					Handler();
				}));
			InputComponent->KeyBindings.Emplace(MoveTemp(KeyBinding));
		};

		auto DispatchDialogueQuickOption = [this](int32 OptionIndex)
		{
			if (!IsValid(EGASessionComponent)) return;
			const bool bCanDispatch = EGASessionComponent->IsNonBlockingDialogueOpen()
				|| (EGASessionComponent->IsBlockingModalDialogueOpen() && !EGASessionComponent->GetActiveQuickReplyOptions().IsEmpty());
			if (bCanDispatch)
			{
				EGASessionComponent->HandleNonBlockingQuickOptionKey(OptionIndex);
			}
		};

		BindNonBlockingDialogueShiftKey(EKeys::One, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(0); });
		BindNonBlockingDialogueShiftKey(EKeys::NumPadOne, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(0); });
		BindNonBlockingDialogueShiftKey(EKeys::Two, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(1); });
		BindNonBlockingDialogueShiftKey(EKeys::NumPadTwo, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(1); });
		BindNonBlockingDialogueShiftKey(EKeys::Three, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(2); });
		BindNonBlockingDialogueShiftKey(EKeys::NumPadThree, [DispatchDialogueQuickOption]() { DispatchDialogueQuickOption(2); });
		BindNonBlockingDialogueShiftKey(EKeys::Enter, [this]()
		{
			if (IsValid(EGASessionComponent) && EGASessionComponent->IsNonBlockingDialogueOpen())
			{
				EGASessionComponent->ToggleInlineFreeTextBar();
			}
		});
		// EGA Charter #7 & #10: Shift+R anti-stuck emergency cottage wake while KnockedOut.
		BindNonBlockingDialogueShiftKey(EKeys::R, [this]()
		{
			HandleEmergencyCottageWakeKey();
		});
	}
}

void AC_TownShowcasePlayerController::HandleCardGameEscapeKey()
{
	if (IsValid(CardGameSessionComponent) && CardGameSessionComponent->IsCardSessionActive())
	{
		CardGameSessionComponent->RequestLeaveCurrentTable();
	}
}

bool AC_TownShowcasePlayerController::TryHandleExternalEscapeKey()
{
	if (bStationCraftOverlayOpen)
	{
		CloseStationCraftOverlay();
		return true;
	}
	if (bNoticeBoardOverlayOpen)
	{
		CloseNoticeBoardOverlay();
		return true;
	}
	if (IsValid(EGASessionComponent))
	{
		if (EGASessionComponent->IsInlineFreeTextOpen())
		{
			EGASessionComponent->CloseInlineFreeTextBar(true);
			return true;
		}
		if (EGASessionComponent->IsDialogueOpen())
		{
			EGASessionComponent->CloseDialogueUI(true);
			return true;
		}
	}
	if (IsValid(CardGameSessionComponent))
	{
		if (CardGameSessionComponent->IsCardSessionActive())
		{
			CardGameSessionComponent->RequestLeaveCurrentTable();
			return true;
		}
		if (CardGameSessionComponent->WasRecentlyLeft(0.25)) return true;
	}
	return Super::TryHandleExternalEscapeKey();
}

bool AC_TownShowcasePlayerController::HasActiveBridgeBlockingUI() const
{
	if (bAgySettingsOverlayOpen) return true;
	if (bNoticeBoardOverlayOpen) return true;
	if (bStationCraftOverlayOpen) return true;
	if (IsValid(EGASessionComponent) && EGASessionComponent->IsBlockingModalDialogueOpen()) return true;
	if (IsValid(CardGameSessionComponent) && CardGameSessionComponent->IsCardTableCameraOrUIActive()) return true;
	return Super::HasActiveBridgeBlockingUI();
}

void AC_TownShowcasePlayerController::ToggleAgySettingsOverlay()
{
	if (!bAgySettingsOverlayOpen && !UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(GetWorld())) return;
	SetAgySettingsOverlayVisible(!bAgySettingsOverlayOpen);
}

void AC_TownShowcasePlayerController::SetAgySettingsOverlayVisible(bool bVisible)
{
	if (!IsLocalController()) return;
	if (bVisible)
	{
		OpenLLMLaunchSettingsOverlay(/*bInStartupLaunchMode=*/false);
		return;
	}
	if (!bAgySettingsOverlayOpen) return;

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (ViewportClient && AgySettingsViewportWrapper.IsValid())
	{
		ViewportClient->RemoveViewportWidgetContent(AgySettingsViewportWrapper.ToSharedRef());
	}
	AgySettingsViewportWrapper.Reset();
	AgySettingsOverlay.Reset();
	bAgySettingsOverlayOpen = false;
	bCurrentOverlayIsStartupMode = false;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::MicroTownLaunchSettingsBlockingSource, false);
}

void AC_TownShowcasePlayerController::OpenLLMLaunchSettingsOverlay(bool bInStartupLaunchMode)
{
	if (!IsLocalController()) return;
	if (bAgySettingsOverlayOpen) return;
	UWorld* World = GetWorld();
	if (!UCB_EGATownDirectorWorldSubsystem::IsMicroTownWorld(World)) return;

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (!ViewportClient) return;

	UCB_EGATownDirectorWorldSubsystem* Director = World ? World->GetSubsystem<UCB_EGATownDirectorWorldSubsystem>() : nullptr;
	UEGA_AgyCliBackendModule* Backend = IsValid(Director) ? Director->GetManagedAgyCliBackend() : nullptr;
	UEGA_InferencePoolSubsystem* InferencePool = World ? UEGA_InferencePoolSubsystem::Get(World) : nullptr;
	const bool bEffectiveStartupMode = bInStartupLaunchMode
		|| (IsValid(Director) && Director->IsAwaitingStartupBackendConfirmation());

	TOptional<FEGA_PlayerLLMBackendPreferences> InitialPrefs;
	FString ActiveSummary;
	if (IsValid(Director))
	{
		InitialPrefs = Director->GetInitialLaunchPreferences();
		ActiveSummary = Director->GetActiveBackendSummaryText();
	}

	bCurrentOverlayIsStartupMode = bEffectiveStartupMode;
	TWeakObjectPtr<AC_TownShowcasePlayerController> WeakThis(this);
	TWeakObjectPtr<UCB_EGATownDirectorWorldSubsystem> WeakDirector(Director);

	SAssignNew(AgySettingsOverlay, SEGA_AgyCliSettingsOverlay)
		.BackendModule(Backend)
		.InferencePool(InferencePool)
		.InitialPreferences(InitialPrefs)
		.IsStartupLaunchMode(bEffectiveStartupMode)
		.CanModifyServerBackend(HasAuthority())
		.ActiveBackendSummary(ActiveSummary)
		.OnEnsureAgyBackend(FEGA_OnEnsureAgyBackendForAction::CreateLambda([WeakDirector]() -> UEGA_AgyCliBackendModule*
		{
			UCB_EGATownDirectorWorldSubsystem* StrongDir = WeakDirector.Get();
			return IsValid(StrongDir) ? StrongDir->EnsureManagedAgyCliBackendInstance(/*bApplyCurrentPrefs=*/true) : nullptr;
		}))
		.OnApplyConfiguration(FEGA_OnLLMLaunchConfigApplied::CreateLambda([WeakThis, WeakDirector](
			const FEGA_PlayerLLMBackendPreferences& InPrefs,
			const FString& TransientApiKey,
			FString& OutFeedback) -> bool
		{
			UCB_EGATownDirectorWorldSubsystem* StrongDir = WeakDirector.Get();
			if (!IsValid(StrongDir))
			{
				OutFeedback = TEXT("当前世界未挂载 TownDirector 子系统，无法切换后端。");
				return false;
			}
			const bool bApplied = StrongDir->ApplyLaunchBackendConfiguration(
				InPrefs,
				TransientApiKey,
				/*bPersistNonSecretPreferences=*/true,
				OutFeedback);
			if (bApplied)
			{
				AC_TownShowcasePlayerController* StrongPC = WeakThis.Get();
				if (IsValid(StrongPC) && StrongPC->bCurrentOverlayIsStartupMode)
				{
					if (UWorld* PCWorld = StrongPC->GetWorld())
					{
						PCWorld->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakThis]()
						{
							if (AC_TownShowcasePlayerController* DelayedPC = WeakThis.Get(); IsValid(DelayedPC) && DelayedPC->bAgySettingsOverlayOpen)
							{
								DelayedPC->SetAgySettingsOverlayVisible(false);
							}
						}));
					}
					else
					{
						StrongPC->SetAgySettingsOverlayVisible(false);
					}
				}
			}
			return bApplied;
		}))
		.OnRequestClose(FEGA_OnAgySettingsOverlayClosed::CreateLambda([WeakThis, WeakDirector]()
		{
			AC_TownShowcasePlayerController* StrongPC = WeakThis.Get();
			if (!IsValid(StrongPC)) return;
			const bool bWasStartup = StrongPC->bCurrentOverlayIsStartupMode;
			StrongPC->SetAgySettingsOverlayVisible(false);
			if (bWasStartup)
			{
				if (UCB_EGATownDirectorWorldSubsystem* StrongDir = WeakDirector.Get();
					IsValid(StrongDir) && StrongDir->IsAwaitingStartupBackendConfirmation())
				{
					StrongDir->ConfirmStartupWithOfflineFallbackIfAwaiting();
				}
			}
		}));

	SAssignNew(AgySettingsViewportWrapper, SWeakWidget)
		.PossiblyNullContent(AgySettingsOverlay.ToSharedRef());
	ViewportClient->AddViewportWidgetContent(AgySettingsViewportWrapper.ToSharedRef(), 220);
	bAgySettingsOverlayOpen = true;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::MicroTownLaunchSettingsBlockingSource, true);

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(AgySettingsOverlay);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	SetInputMode(InputMode);
	SetShowMouseCursor(true);
}

void AC_TownShowcasePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UpdateKnockedOutCountdownOverlay(false, 0.0f);
	if (bStationCraftOverlayOpen)
	{
		CloseStationCraftOverlay();
	}
	if (bNoticeBoardOverlayOpen)
	{
		CloseNoticeBoardOverlay();
	}
	if (bAgySettingsOverlayOpen)
	{
		SetAgySettingsOverlayVisible(false);
	}
	if (IsValid(EGASessionComponent) && EGASessionComponent->IsDialogueUIOpen())
	{
		EGASessionComponent->CloseDialogueUI(false);
	}
	if (IsValid(CardGameSessionComponent) && CardGameSessionComponent->IsCardSessionActive())
	{
		CardGameSessionComponent->RequestLeaveCurrentTable();
	}
	Super::EndPlay(EndPlayReason);
}

void AC_TownShowcasePlayerController::CloseActiveDialogueForModal()
{
	if (bStationCraftOverlayOpen)
	{
		CloseStationCraftOverlay();
	}
	if (bNoticeBoardOverlayOpen)
	{
		CloseNoticeBoardOverlay();
	}
	if (bAgySettingsOverlayOpen)
	{
		SetAgySettingsOverlayVisible(false);
	}
	if (IsValid(EGASessionComponent) && EGASessionComponent->IsDialogueUIOpen())
	{
		EGASessionComponent->CloseDialogueUIForModalHandoff(true);
	}
	if (IsValid(CardGameSessionComponent) && CardGameSessionComponent->IsCardSessionActive())
	{
		CardGameSessionComponent->RequestLeaveCurrentTable();
	}
	Super::CloseActiveDialogueForModal();
}

void AC_TownShowcasePlayerController::HandleEmergencyCottageWakeKey()
{
	if (!IsLocalController()) return;
	AC_TownShowcasePlayerCharacter* ShowcaseChar = Cast<AC_TownShowcasePlayerCharacter>(GetPawn());
	if (!IsValid(ShowcaseChar) || !ShowcaseChar->IsPlayerKnockedOut()) return;
	ShowcaseChar->Server_RequestEmergencyCottageWakeUp();
}

void AC_TownShowcasePlayerController::UpdateKnockedOutCountdownOverlay(bool bKnockedOut, float RemainingSeconds)
{
	UWorld* World = GetWorld();
	if (!bKnockedOut)
	{
		if (IsValid(World)) World->GetTimerManager().ClearTimer(KnockedOutOverlayTickHandle);
		if (KnockedOutOverlayWrapper.IsValid() && GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(KnockedOutOverlayWrapper.ToSharedRef());
		}
		KnockedOutOverlayWrapper.Reset();
		KnockedOutCountdownText.Reset();
		bKnockedOutOverlayVisible = false;
		return;
	}

	if (!IsLocalController()) return;

	const FText CountdownLabel = FText::FromString(FString::Printf(
		TEXT("你已重伤昏迷 — %.1f 秒后原地苏醒  |  [Shift+R] 紧急脱离回小屋"),
		FMath::Max(0.0f, RemainingSeconds)));

	if (KnockedOutCountdownText.IsValid())
	{
		KnockedOutCountdownText->SetText(CountdownLabel);
	}
	else if (GEngine && GEngine->GameViewport && !GIsAutomationTesting)
	{
		SAssignNew(KnockedOutCountdownText, STextBlock)
			.Text(CountdownLabel)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
			.ColorAndOpacity(FLinearColor(1.0f, 0.86f, 0.56f, 1.0f));

		TSharedRef<SWidget> Banner = SNew(SOverlay)
			.Visibility(EVisibility::HitTestInvisible)
			+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
			.Padding(FMargin(0.0f, 72.0f, 0.0f, 0.0f))
			[
				SNew(SBorder)
				.Visibility(EVisibility::HitTestInvisible)
				.Padding(FMargin(22.0f, 12.0f))
				.BorderBackgroundColor(FLinearColor(0.14f, 0.04f, 0.04f, 0.88f))
				[
					KnockedOutCountdownText.ToSharedRef()
				]
			];

		// Hold Banner strongly (NOT via SWeakWidget!) so the HUD survives past this scope until explicitly removed.
		KnockedOutOverlayWrapper = Banner;
		GEngine->GameViewport->AddViewportWidgetContent(KnockedOutOverlayWrapper.ToSharedRef(), 210);
	}

	bKnockedOutOverlayVisible = true;
	if (IsValid(World) && !World->GetTimerManager().IsTimerActive(KnockedOutOverlayTickHandle))
	{
		World->GetTimerManager().SetTimer(
			KnockedOutOverlayTickHandle,
			this,
			&AC_TownShowcasePlayerController::TickKnockedOutOverlayCountdown,
			0.25f,
			true);
	}
}

void AC_TownShowcasePlayerController::TickKnockedOutOverlayCountdown()
{
	const AC_TownShowcasePlayerCharacter* ShowcaseChar = Cast<AC_TownShowcasePlayerCharacter>(GetPawn());
	if (!IsValid(ShowcaseChar) || !ShowcaseChar->IsPlayerKnockedOut())
	{
		UpdateKnockedOutCountdownOverlay(false, 0.0f);
		return;
	}
	UpdateKnockedOutCountdownOverlay(true, ShowcaseChar->GetKnockedOutRemainingSeconds());
}

void AC_TownShowcasePlayerController::Client_OpenNoticeBoardOverlay_Implementation(FName BoardId)
{
	OpenNoticeBoardOverlay(BoardId);
}

void AC_TownShowcasePlayerController::OpenNoticeBoardOverlay(FName BoardId)
{
	if (!IsLocalController()) return;

	if (bNoticeBoardOverlayOpen)
	{
		if (NoticeBoardOverlay.IsValid()) NoticeBoardOverlay->RefreshBoardEntries();
		return;
	}

	if (bAgySettingsOverlayOpen)
	{
		SetAgySettingsOverlayVisible(false);
	}
	if (IsValid(EGASessionComponent) && EGASessionComponent->IsDialogueUIOpen())
	{
		EGASessionComponent->CloseDialogueUIForModalHandoff(true);
	}

	UWorld* World = GetWorld();
	USDQ_WorldQuestComponent* WorldQuestComp = USDQ_WorldQuestComponent::Get(World);
	USDQ_PlayerQuestComponent* PlayerQuestComp = IsValid(PlayerState)
		? PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>()
		: nullptr;
	if (!IsValid(PlayerQuestComp)) PlayerQuestComp = FindComponentByClass<USDQ_PlayerQuestComponent>();

	FText LocalDisplayName = NSLOCTEXT("OakhavenTown", "DefaultLocalPlayerName", "旅行者");
	FName LocalEntityId = FName(TEXT("Player_Default"));
	if (IsValid(WorldQuestComp) && IsValid(PlayerState))
	{
		const FName ResolvedId = WorldQuestComp->ResolvePlayerEntityId(PlayerState, LocalDisplayName);
		if (!ResolvedId.IsNone()) LocalEntityId = ResolvedId;
	}
	else if (IsValid(PlayerState))
	{
		LocalEntityId = PlayerState->GetFName();
		if (!PlayerState->GetPlayerName().IsEmpty())
		{
			LocalDisplayName = FText::FromString(PlayerState->GetPlayerName());
		}
	}

	const FName EffectiveBoardId = BoardId.IsNone() ? FName(TEXT("TownNoticeBoard_01")) : BoardId;
	TWeakObjectPtr<AC_TownShowcasePlayerController> WeakThis(this);

	SAssignNew(NoticeBoardOverlay, SOakhavenNoticeBoardOverlay)
		.OwningPlayerController(this)
		.WorldQuestComponent(WorldQuestComp)
		.PlayerQuestComponent(PlayerQuestComp)
		.BoardId(EffectiveBoardId)
		.LocalPlayerEntityId(LocalEntityId)
		.LocalPlayerDisplayName(LocalDisplayName)
		.InitialTab(EOakhavenNoticeBoardTab::Bounties)
		.OnRequestClose_Lambda([WeakThis]()
		{
			if (AC_TownShowcasePlayerController* StrongThis = WeakThis.Get())
			{
				StrongThis->CloseNoticeBoardOverlay();
			}
		});

	// Hold overlay strongly (no dangling SWeakWidget!) until explicitly removed in CloseNoticeBoardOverlay / EndPlay.
	NoticeBoardViewportWrapper = NoticeBoardOverlay;
	bNoticeBoardOverlayOpen = true;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::TownNoticeBoardBlockingSource, true);

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (ViewportClient && !GIsAutomationTesting && NoticeBoardViewportWrapper.IsValid())
	{
		ViewportClient->AddViewportWidgetContent(NoticeBoardViewportWrapper.ToSharedRef(), 205);
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(NoticeBoardOverlay);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
	}
}

void AC_TownShowcasePlayerController::CloseNoticeBoardOverlay()
{
	if (!bNoticeBoardOverlayOpen) return;

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (ViewportClient && NoticeBoardViewportWrapper.IsValid())
	{
		ViewportClient->RemoveViewportWidgetContent(NoticeBoardViewportWrapper.ToSharedRef());
	}
	NoticeBoardViewportWrapper.Reset();
	NoticeBoardOverlay.Reset();
	bNoticeBoardOverlayOpen = false;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::TownNoticeBoardBlockingSource, false);
}

void AC_TownShowcasePlayerController::Client_OpenStationCraftOverlay_Implementation(AActor* StationActor)
{
	OpenStationCraftOverlay(StationActor);
}

void AC_TownShowcasePlayerController::OpenStationCraftOverlay(AActor* StationActor)
{
	if (!IsLocalController() || !IsValid(StationActor)) return;
	if (!Cast<IEGA_ParameterizedStationPort>(StationActor)) return;

	if (bStationCraftOverlayOpen)
	{
		CloseStationCraftOverlay();
	}
	if (bNoticeBoardOverlayOpen)
	{
		CloseNoticeBoardOverlay();
	}
	if (bAgySettingsOverlayOpen)
	{
		SetAgySettingsOverlayVisible(false);
	}
	if (IsValid(EGASessionComponent) && EGASessionComponent->IsDialogueUIOpen())
	{
		EGASessionComponent->CloseDialogueUIForModalHandoff(true);
	}

	UNI_InventoryBaseComponent* PlayerInv = UNI_InventoryStatics::ResolveAutoResolveTargetFor(this);
	if (!IsValid(PlayerInv)) PlayerInv = FindComponentByClass<UNI_InventoryBaseComponent>();
	if (!IsValid(PlayerInv) && IsValid(GetPawn())) PlayerInv = GetPawn()->FindComponentByClass<UNI_InventoryBaseComponent>();
	if (!IsValid(PlayerInv) && IsValid(PlayerState)) PlayerInv = PlayerState->FindComponentByClass<UNI_InventoryBaseComponent>();

	FName LocalEntityId = FName(TEXT("Player_Default"));
	if (IsValid(EGASessionComponent))
	{
		const FName CanonicalId = EGASessionComponent->ResolveCanonicalServerSubjectKey();
		if (!CanonicalId.IsNone()) LocalEntityId = CanonicalId;
	}
	else if (IsValid(PlayerState))
	{
		LocalEntityId = PlayerState->GetFName();
	}

	const FText LocalDisplayName = (IsValid(PlayerState) && !PlayerState->GetPlayerName().IsEmpty())
		? FText::FromString(PlayerState->GetPlayerName())
		: NSLOCTEXT("OakhavenTown", "DefaultLocalPlayerName", "旅行者");

	TWeakObjectPtr<AC_TownShowcasePlayerController> WeakThis(this);
	SAssignNew(StationCraftOverlay, SOakhavenStationCraftOverlay)
		.OwningPlayerController(this)
		.StationActor(StationActor)
		.PlayerInventory(PlayerInv)
		.LocalPlayerEntityId(LocalEntityId)
		.LocalPlayerDisplayName(LocalDisplayName)
		.OnRequestClose_Lambda([WeakThis]()
		{
			if (AC_TownShowcasePlayerController* StrongThis = WeakThis.Get())
			{
				StrongThis->CloseStationCraftOverlay();
			}
		})
		.OnExecuteRecipe_Lambda([WeakThis](AActor* TargetStation, FName RecipeId)
		{
			if (AC_TownShowcasePlayerController* StrongThis = WeakThis.Get())
			{
				StrongThis->Server_ExecuteStationRecipe(TargetStation, RecipeId);
			}
		});

	StationCraftViewportWrapper = StationCraftOverlay;
	bStationCraftOverlayOpen = true;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::StationCraftBlockingSource, true);

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (ViewportClient && !GIsAutomationTesting && StationCraftViewportWrapper.IsValid())
	{
		ViewportClient->AddViewportWidgetContent(StationCraftViewportWrapper.ToSharedRef(), 206);
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(StationCraftOverlay);
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
	}
}

void AC_TownShowcasePlayerController::CloseStationCraftOverlay()
{
	if (!bStationCraftOverlayOpen) return;

	UGameViewportClient* ViewportClient = GEngine ? GEngine->GameViewport : nullptr;
	if (ViewportClient && StationCraftViewportWrapper.IsValid())
	{
		ViewportClient->RemoveViewportWidgetContent(StationCraftViewportWrapper.ToSharedRef());
	}
	StationCraftViewportWrapper.Reset();
	StationCraftOverlay.Reset();
	bStationCraftOverlayOpen = false;
	SetExternalBlockingUIInputActive(OakhavenShowcasePCInternal::StationCraftBlockingSource, false);
}

void AC_TownShowcasePlayerController::Server_ExecuteStationRecipe_Implementation(AActor* StationActor, FName RecipeId)
{
	if (!HasAuthority()) return;
	if (!IsValid(StationActor))
	{
		Client_NotifyStationCraftResult(StationActor, RecipeId, false, TEXT("工位无效或已不存在。"));
		return;
	}

	IEGA_ParameterizedStationPort* StationPort = Cast<IEGA_ParameterizedStationPort>(StationActor);
	if (!StationPort)
	{
		Client_NotifyStationCraftResult(StationActor, RecipeId, false, TEXT("该设施未支持参数化配方加工。"));
		return;
	}

	AActor* InstigatorActor = IsValid(GetPawn()) ? static_cast<AActor*>(GetPawn()) : static_cast<AActor*>(this);
	FName PlayerEntityId = FName(TEXT("Player_Default"));
	if (IsValid(EGASessionComponent))
	{
		const FName CanonicalId = EGASessionComponent->ResolveCanonicalServerSubjectKey();
		if (!CanonicalId.IsNone()) PlayerEntityId = CanonicalId;
	}
	else if (IsValid(PlayerState))
	{
		PlayerEntityId = PlayerState->GetFName();
	}

	const FEGA_StationExecutionResult Result = StationPort->ExecuteStationRecipeAuthoritative(
		InstigatorActor, PlayerEntityId, RecipeId, 1);
	const FString FeedbackMsg = Result.Detail.IsEmpty()
		? (Result.bSucceeded ? TEXT("制作成功，成品已放入背包并签发权威回执。") : FString::Printf(TEXT("制作受阻：%s"), *Result.ErrorCode))
		: Result.Detail;

	ReceiveBridgeInfoMessage(FText::FromString(FeedbackMsg));
	Client_NotifyStationCraftResult(StationActor, RecipeId, Result.bSucceeded, FeedbackMsg);
}

void AC_TownShowcasePlayerController::Client_NotifyStationCraftResult_Implementation(
	AActor* /*StationActor*/,
	FName /*RecipeId*/,
	bool bSucceeded,
	const FString& FeedbackMessage)
{
	if (bStationCraftOverlayOpen && StationCraftOverlay.IsValid())
	{
		StationCraftOverlay->ShowServerResultFeedback(bSucceeded, FeedbackMessage);
	}
}
