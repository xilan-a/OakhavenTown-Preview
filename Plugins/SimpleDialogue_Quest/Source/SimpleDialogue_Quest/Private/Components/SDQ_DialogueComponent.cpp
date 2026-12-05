// Copyright @Xilan

#include "Components/SDQ_DialogueComponent.h"

#include "Components/AudioComponent.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Components/SDQ_WorldQuestComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interfaces/SDQ_DialogueInputInterface.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "SimpleDialogue_Quest.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"
#include "UI/SDQ_DialogueWidget.h"
#include "UI/SDQ_NonBlockingDialogueWidget.h"

namespace
{
const TCHAR* DefaultDialogueWidgetClassPath =
	TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget.WBP_DialogueWidget_C");
const TCHAR* DefaultNonBlockingDialogueWidgetClassPath =
	TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget.WBP_NonBlockingDialogueWidget_C");

APlayerController* ResolveInteractorPlayerController(AActor* Interactor)
{
	if (!IsValid(Interactor)) return nullptr;
	if (APlayerController* PlayerController = Cast<APlayerController>(Interactor)) return PlayerController;
	if (APawn* Pawn = Cast<APawn>(Interactor)) return Cast<APlayerController>(Pawn->GetController());
	if (APlayerState* PlayerState = Cast<APlayerState>(Interactor)) return PlayerState->GetPlayerController();
	return nullptr;
}

AActor* ResolveInteractorFromWidget(const USDQ_DialogueWidget* Widget)
{
	if (!IsValid(Widget)) return nullptr;
	APlayerController* PC = Widget->GetOwningPlayer();
	if (!IsValid(PC)) return nullptr;
	if (APawn* Pawn = PC->GetPawn(); IsValid(Pawn)) return Pawn;
	return PC;
}

USDQ_PlayerQuestComponent* ResolvePlayerQuestComponentFromInteractorOrWidget(
	AActor* Interactor,
	const USDQ_DialogueWidget* Widget)
{
	if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor); IsValid(PQC)) return PQC;
	if (!IsValid(Widget)) return nullptr;

	if (APlayerController* PC = Widget->GetOwningPlayer(); IsValid(PC))
	{
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(PC); IsValid(PQC)) return PQC;
		if (USDQ_PlayerQuestComponent* PQC = PC->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
		if (PC->PlayerState)
		{
			if (USDQ_PlayerQuestComponent* PQC = PC->PlayerState->FindComponentByClass<USDQ_PlayerQuestComponent>(); IsValid(PQC)) return PQC;
		}
	}
	return nullptr;
}

bool ResolveDialogueLocation(AActor* Actor, FVector& OutLocation)
{
	if (APlayerController* PlayerController = Cast<APlayerController>(Actor))
	{
		if (APawn* Pawn = PlayerController->GetPawn(); IsValid(Pawn))
		{
			OutLocation = Pawn->GetActorLocation();
			return true;
		}
	}

	if (IsValid(Actor))
	{
		OutLocation = Actor->GetActorLocation();
		return true;
	}

	return false;
}

void SetDialoguePathFailure(FText& OutFailureReason, const TCHAR* Message)
{
	OutFailureReason = FText::FromString(Message);
}

FName ResolveDialogueTargetNodeID(
	const USDQ_DialogueAsset* Dialogue,
	FName LegacyNodeID,
	const FGuid& StableNodeGuid)
{
	if (!IsValid(Dialogue)) return NAME_None;

	if (StableNodeGuid.IsValid())
	{
		const FName StableNodeID = Dialogue->ResolveNodeID(StableNodeGuid);
		if (!StableNodeID.IsNone()) return StableNodeID;
	}

	return LegacyNodeID;
}
}

USDQ_DialogueComponent::USDQ_DialogueComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	DialogueWidgetClass = USDQ_DialogueWidget::StaticClass();
	NonBlockingDialogueWidgetClass = USDQ_NonBlockingDialogueWidget::StaticClass();
}

void USDQ_DialogueComponent::SetExclusiveInteractor(AActor* Interactor)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	ActiveExclusiveInteractor = IsValid(Interactor) ? Interactor : nullptr;
}

void USDQ_DialogueComponent::ClearExclusiveInteractor(AActor* ExpectedInteractor)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (ExpectedInteractor && ActiveExclusiveInteractor.IsValid() && ActiveExclusiveInteractor.Get() != ExpectedInteractor) return;
	ActiveExclusiveInteractor.Reset();
}

AActor* USDQ_DialogueComponent::GetExclusiveInteractor() const
{
	return ActiveExclusiveInteractor.IsValid() ? ActiveExclusiveInteractor.Get() : nullptr;
}

void USDQ_DialogueComponent::BeginPlay()
{
	Super::BeginPlay();

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->RegisterDialogueComponent(this);
				for (USDQ_DialogueAsset* Asset : AvailableDialogues)
				{
					if (IsValid(Asset)) Subsystem->RegisterDialogueAssetGuid(Asset);
				}
			}
		}
	}

	RestoreDialogueStateFromSubsystem();
}

void USDQ_DialogueComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->UnregisterDialogueComponent(this);
			}
		}
	}

	ActiveExclusiveInteractor.Reset();
	StopActiveVoice();

	const bool bSkipServerNotify =
		EndPlayReason == EEndPlayReason::Quit ||
		EndPlayReason == EEndPlayReason::EndPlayInEditor ||
		EndPlayReason == EEndPlayReason::LevelTransition ||
		IsEngineExitRequested() ||
		(GetWorld() && GetWorld()->bIsTearingDown);

	APlayerController* FallbackPC = IsValid(ActiveDialogueWidget) ? ActiveDialogueWidget->GetOwningPlayer() : nullptr;
	if (CurrentDialogue || ActiveDialogueWidget || CurrentInteractor)
	{
		EndDialogueInternal(bSkipServerNotify, FallbackPC, false);
	}

	Super::EndPlay(EndPlayReason);
}

void USDQ_DialogueComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!IsCurrentDialogueNonBlocking() || !IsValid(CurrentDialogue) || !IsValid(GetOwner()))
	{
		UpdateDialogueTickState();
		return;
	}

	if (!IsValid(CurrentInteractor))
	{
		EndDialogue();
		return;
	}

	FVector OwnerLocation;
	FVector InteractorLocation;
	if (!ResolveDialogueLocation(GetOwner(), OwnerLocation) ||
		!ResolveDialogueLocation(CurrentInteractor, InteractorLocation))
	{
		return;
	}

	const float DistanceSquared = FVector::DistSquared(OwnerLocation, InteractorLocation);
	if (!bDialoguePaused)
	{
		const float BreakDistance = GetNonBlockingBreakDistance();
		if (DistanceSquared > FMath::Square(BreakDistance))
		{
			PauseDialogue();
		}
		return;
	}

	const float ResumeDistance = GetNonBlockingResumeDistance();
	if (DistanceSquared <= FMath::Square(ResumeDistance))
	{
		ResumeDialogue();
	}
}

void USDQ_DialogueComponent::SetPlayerInputMode(bool bUIOnly)
{
	APlayerController* PC = ResolveInteractorPlayerController(CurrentInteractor);
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (PC->GetClass()->ImplementsInterface(USDQ_DialogueInputInterface::StaticClass()))
	{
		if (IsCurrentDialogueNonBlocking())
		{
			if (bUIOnly)
			{
				const bool bOptionsVisible = IsValid(ActiveDialogueWidget) && ActiveDialogueWidget->IsShowingOptions();
				ISDQ_DialogueInputInterface::Execute_SDQ_SetNonBlockingDialogueInputActive(
					PC, this, ActiveDialogueWidget, bOptionsVisible);
			}
			else
			{
				ISDQ_DialogueInputInterface::Execute_SDQ_ClearNonBlockingDialogueInput(PC, this);
			}
			return;
		}

		ISDQ_DialogueInputInterface::Execute_SDQ_SetDialogueInputMode(PC, bUIOnly, ActiveDialogueWidget);
		return;
	}

	if (IsCurrentDialogueNonBlocking())
	{
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(false);
		return;
	}

	if (bUIOnly)
	{
		FInputModeUIOnly InputMode;
		if (IsValid(ActiveDialogueWidget))
		{
			InputMode.SetWidgetToFocus(ActiveDialogueWidget->TakeWidget());
		}
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(true);
	}
	else
	{
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(false);
	}
}

TSubclassOf<USDQ_DialogueWidget> USDQ_DialogueComponent::ResolveDialogueWidgetClass() const
{
	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (IsCurrentDialogueNonBlocking())
	{
		if (NonBlockingDialogueWidgetClass &&
			NonBlockingDialogueWidgetClass != USDQ_NonBlockingDialogueWidget::StaticClass())
		{
			return NonBlockingDialogueWidgetClass;
		}

		if (!IsRunningCommandlet())
		{
			const FSoftObjectPath ConfiguredPath = Config.DefaultNonBlockingDialogueWidgetClass.ToSoftObjectPath();
			if (CachedNonBlockingWidgetClass.IsValid() && CachedNonBlockingWidgetClassPath == ConfiguredPath) return CachedNonBlockingWidgetClass.Get();

			UClass* ResolvedClass = nullptr;
			if (!Config.DefaultNonBlockingDialogueWidgetClass.IsNull())
			{
				ResolvedClass = Config.DefaultNonBlockingDialogueWidgetClass.LoadSynchronous();
			}
			if (!ResolvedClass)
			{
				ResolvedClass = LoadClass<USDQ_DialogueWidget>(nullptr, DefaultNonBlockingDialogueWidgetClassPath);
			}
			if (ResolvedClass)
			{
				CachedNonBlockingWidgetClassPath = ConfiguredPath;
				CachedNonBlockingWidgetClass = ResolvedClass;
				return ResolvedClass;
			}
		}

		return NonBlockingDialogueWidgetClass;
	}

	if (DialogueWidgetClass &&
		DialogueWidgetClass != USDQ_DialogueWidget::StaticClass())
	{
		return DialogueWidgetClass;
	}

	if (!IsRunningCommandlet())
	{
		const FSoftObjectPath ConfiguredPath = Config.DefaultBlockingDialogueWidgetClass.ToSoftObjectPath();
		if (CachedBlockingWidgetClass.IsValid() && CachedBlockingWidgetClassPath == ConfiguredPath) return CachedBlockingWidgetClass.Get();

		UClass* ResolvedClass = nullptr;
		if (!Config.DefaultBlockingDialogueWidgetClass.IsNull())
		{
			ResolvedClass = Config.DefaultBlockingDialogueWidgetClass.LoadSynchronous();
		}
		if (!ResolvedClass)
		{
			ResolvedClass = LoadClass<USDQ_DialogueWidget>(nullptr, DefaultDialogueWidgetClassPath);
		}
		if (ResolvedClass)
		{
			CachedBlockingWidgetClassPath = ConfiguredPath;
			CachedBlockingWidgetClass = ResolvedClass;
			return ResolvedClass;
		}
	}

	if (DialogueWidgetClass) return DialogueWidgetClass;
	return USDQ_DialogueWidget::StaticClass();
}

void USDQ_DialogueComponent::CreateDialogueWidget(
	AActor* Interactor,
	TSubclassOf<USDQ_DialogueWidget> ResolvedWidgetClassOverride)
{
	APlayerController* PC = ResolveInteractorPlayerController(Interactor);
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	TSubclassOf<USDQ_DialogueWidget> WidgetClass = ResolvedWidgetClassOverride ? ResolvedWidgetClassOverride : ResolveDialogueWidgetClass();
	if (!WidgetClass)
	{
		UE_LOG(LogSDQ, Warning, TEXT("CreateDialogueWidget: Dialogue widget class is null. Owner=%s"),
			*GetNameSafe(GetOwner()));
		return;
	}

	ActiveDialogueWidget = CreateWidget<USDQ_DialogueWidget>(PC, WidgetClass);
	if (ActiveDialogueWidget)
	{
		ActiveDialogueWidget->InitializeDialogue(this);
		const int32 ZOrder = IsCurrentDialogueNonBlocking() ? 20 : 10;
		if (!ActiveDialogueWidget->AddToPlayerScreen(ZOrder)) ActiveDialogueWidget->AddToViewport(ZOrder);
		ActiveDialogueWidget->ApplyDialogueLayoutPolicy();
	}
	else
	{
		UE_LOG(LogSDQ, Warning, TEXT("CreateDialogueWidget: CreateWidget returned null. WidgetClass=%s PC=%s"),
			*WidgetClass->GetName(), *GetNameSafe(PC));
	}
}

void USDQ_DialogueComponent::StartDialogue(AActor* Interactor)
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return;

	if (bDialoguePaused && CurrentDialogue && IsCurrentDialogueNonBlocking())
	{
		ResumeDialogue();
		return;
	}

	// 只检查 ActiveDialogueWidget，因为在 Listen Server 下，
	// 服务端 RPC 的 BeginAuthoritativeDialogueSession 会在此方法前同步执行，
	// 导致 CurrentDialogue 已经被提前设置为权威会话的值。
	if (ActiveDialogueWidget != nullptr)
	{
		UE_LOG(LogSDQ, Warning, TEXT("StartDialogue: Already showing dialogue widget. ActiveWidget=%s Owner=%s"),
			*ActiveDialogueWidget->GetName(),
			*GetNameSafe(GetOwner()));
		return;
	}

	CurrentInteractor = Interactor;

	USDQ_DialogueAsset* BestDialogue = CurrentDialogue ? CurrentDialogue.Get() : GetBestDialogue(Interactor);
	if (!BestDialogue)
	{
		UE_LOG(LogSDQ, Warning, TEXT("StartDialogue: No available dialogue. AvailableDialogues.Num=%d Owner=%s"),
			AvailableDialogues.Num(), *GetNameSafe(GetOwner()));
		CurrentInteractor = nullptr;
		return;
	}

	if (!HasAuthoritativeDialogueSession() &&
		GetOwner() &&
		!GetOwner()->HasAuthority())
	{
		if (const UWorld* World = GetWorld(); World && World->GetNetMode() != NM_Standalone)
		{
			UE_LOG(LogSDQ, Verbose, TEXT("StartDialogue: Waiting for authoritative session. Owner=%s"),
				*GetNameSafe(GetOwner()));
			CurrentInteractor = nullptr;
			return;
		}
	}

	CurrentDialogue = BestDialogue;
	bDialoguePaused = false;
	UpdateDialogueTickState();

	const TSubclassOf<USDQ_DialogueWidget> WidgetClass = ResolveDialogueWidgetClass();
	UE_LOG(LogSDQ, Log, TEXT("StartDialogue: BestDialogue=%s DialogueWidgetClass=%s Owner=%s"),
		*BestDialogue->GetName(),
		WidgetClass ? *WidgetClass->GetName() : TEXT("null"),
		*GetNameSafe(GetOwner()));

	APlayerController* PC = ResolveInteractorPlayerController(Interactor);
	const bool bIsLocalPlayer = IsValid(PC) && PC->IsLocalController();

	if (bIsLocalPlayer)
	{
		CreateDialogueWidget(Interactor, WidgetClass);
		if (!ActiveDialogueWidget)
		{
			UE_LOG(LogSDQ, Warning, TEXT("StartDialogue: Failed to create dialogue widget for local player. Rolling back session. Owner=%s"),
				*GetNameSafe(GetOwner()));
			EndDialogueInternal(false, PC, false);
			return;
		}

		SetPlayerInputMode(true);
	}

	SetInteractionPromptSuppressedForDialogue(true);

	FName StartNode = CurrentNodeID;
	if (StartNode.IsNone())
	{
		FGuid StartNodeGuid;
		if (!ResolveDialogueStartNode(CurrentDialogue, Interactor, StartNodeGuid))
		{
			UE_LOG(LogSDQ, Warning, TEXT("StartDialogue: Could not resolve a valid start node. Dialogue=%s"),
				*GetNameSafe(CurrentDialogue));
			EndDialogueInternal(false, PC, false);
			return;
		}
		StartNode = CurrentDialogue->ResolveNodeID(StartNodeGuid);
	}

	if (!bSuppressNextStartServerNotify)
	{
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(CurrentInteractor))
		{
			PQC->Server_NotifyStartDialogueByGuid(this, CurrentDialogueSessionGuid);
		}
	}

	PlayNode(StartNode);
}

void USDQ_DialogueComponent::HandleDialogueWidgetDestroyed(USDQ_DialogueWidget* DestroyedWidget)
{
	if (!DestroyedWidget || ActiveDialogueWidget != DestroyedWidget || bIsEndingDialogue) return;

	APlayerController* WidgetOwnerPC = DestroyedWidget->GetOwningPlayer();
	ActiveDialogueWidget = nullptr;

	const bool bSkipServerNotify =
		IsEngineExitRequested() ||
		(GetWorld() && GetWorld()->bIsTearingDown);
	EndDialogueInternal(bSkipServerNotify, WidgetOwnerPC, false);
}

void USDQ_DialogueComponent::EndDialogue()
{
	EndDialogueInternal(false, nullptr, true);
}

void USDQ_DialogueComponent::EndDialogueInternal(
	bool bSkipServerNotify,
	APlayerController* FallbackPCOverride,
	bool bReportInteraction)
{
	if (bIsEndingDialogue) return;
	TGuardValue<bool> EndingGuard(bIsEndingDialogue, true);

	AActor* SavedInteractor = CurrentInteractor;
	const bool bWasNonBlocking = IsCurrentDialogueNonBlocking();
	const FGuid SavedSessionGuid = CurrentDialogueSessionGuid;
	APlayerController* FallbackPC = IsValid(ActiveDialogueWidget) ? ActiveDialogueWidget->GetOwningPlayer() : FallbackPCOverride;

	StopActiveVoice();

	CurrentDialogue = nullptr;
	CurrentNodeID = NAME_None;
	bDialoguePaused = false;
	CurrentDialogueSessionGuid.Invalidate();
	VisibleOptionGuids.Reset();

	if (USDQ_DialogueWidget* WidgetToRemove = ActiveDialogueWidget)
	{
		// 先清空成员指针，避免 RemoveFromParent -> NativeDestruct 再次触发 HandleDialogueWidgetDestroyed
		ActiveDialogueWidget = nullptr;
		WidgetToRemove->RemoveFromParent();
	}

	CurrentInteractor = nullptr;
	UpdateDialogueTickState();

	if (GetOwner() && GetOwner()->HasAuthority() && SavedInteractor)
	{
		ClearExclusiveInteractor(SavedInteractor);
	}

	if (!bSkipServerNotify && IsValid(SavedInteractor))
	{
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(SavedInteractor))
		{
			if (bReportInteraction && NPCTag.IsValid())
			{
				PQC->Server_ReportNPCInteractionByGuid(NPCTag, SavedSessionGuid);
			}
			PQC->Server_NotifyEndDialogueByGuid(this, SavedSessionGuid);
		}
	}

	APlayerController* PC = ResolveInteractorPlayerController(SavedInteractor);
	if (!IsValid(PC)) PC = FallbackPC;
	if (IsValid(PC) && PC->IsLocalController())
	{
		if (PC->GetClass()->ImplementsInterface(USDQ_DialogueInputInterface::StaticClass()))
		{
			if (bWasNonBlocking)
			{
				ISDQ_DialogueInputInterface::Execute_SDQ_ClearNonBlockingDialogueInput(PC, this);
			}
			else
			{
				ISDQ_DialogueInputInterface::Execute_SDQ_SetDialogueInputMode(PC, false, nullptr);
			}
			ISDQ_DialogueInputInterface::Execute_SDQ_SetInteractionPromptSuppressed(PC, false);
		}
		else
		{
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
			PC->SetShowMouseCursor(false);
		}
	}
}

void USDQ_DialogueComponent::PauseDialogue()
{
	PauseDialogueInternal(true);
}

void USDQ_DialogueComponent::PauseDialogueInternal(bool bNotifyServer)
{
	if (!IsCurrentDialogueNonBlocking() || bDialoguePaused || !CurrentDialogue) return;

	bDialoguePaused = true;
	StopActiveVoice();

	if (USDQ_DialogueWidget* WidgetToRemove = ActiveDialogueWidget)
	{
		// 先清空成员指针，避免暂停移除 UI 时触发 HandleDialogueWidgetDestroyed 误终止对话
		ActiveDialogueWidget = nullptr;
		WidgetToRemove->NotifyDialoguePaused();
		WidgetToRemove->RemoveFromParent();
	}

	SetPlayerInputMode(false);
	SetInteractionPromptSuppressedForDialogue(false);
	UpdateDialogueTickState();

	if (bNotifyServer)
	{
		if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(CurrentInteractor))
		{
			PQC->Server_NotifyPauseDialogueByGuid(this, CurrentDialogueSessionGuid);
		}
	}
}

void USDQ_DialogueComponent::ApplyAuthoritativeDialoguePause(const FGuid& SessionGuid)
{
	if (!SessionGuid.IsValid() || SessionGuid != CurrentDialogueSessionGuid) return;
	PauseDialogueInternal(false);
}

void USDQ_DialogueComponent::ResumeDialogue()
{
	if (!IsCurrentDialogueNonBlocking() || !bDialoguePaused || !CurrentDialogue || !IsValid(CurrentInteractor)) return;

	APlayerController* PC = ResolveInteractorPlayerController(CurrentInteractor);
	const bool bIsLocalPlayer = IsValid(PC) && PC->IsLocalController();

	if (bIsLocalPlayer)
	{
		CreateDialogueWidget(CurrentInteractor);
		if (!ActiveDialogueWidget) return;
	}

	bDialoguePaused = false;
	if (IsValid(ActiveDialogueWidget))
	{
		ActiveDialogueWidget->NotifyDialogueResumed(CurrentDialogue->NonBlockingResumeText);
		SetPlayerInputMode(true);
		SetInteractionPromptSuppressedForDialogue(true);
		DisplayCurrentNodeWithoutActions();
	}
	UpdateDialogueTickState();

	if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(CurrentInteractor))
	{
		PQC->Server_NotifyResumeDialogueByGuid(this, CurrentDialogueSessionGuid);
	}
}

void USDQ_DialogueComponent::SetInteractionPromptSuppressedForDialogue(bool bSuppressed, AActor* InteractorOverride) const
{
	AActor* TargetInteractor = InteractorOverride ? InteractorOverride : CurrentInteractor.Get();
	APlayerController* PC = ResolveInteractorPlayerController(TargetInteractor);
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (PC->GetClass()->ImplementsInterface(USDQ_DialogueInputInterface::StaticClass()))
	{
		ISDQ_DialogueInputInterface::Execute_SDQ_SetInteractionPromptSuppressed(PC, bSuppressed);
	}
}

void USDQ_DialogueComponent::SetPlayedDialogueGuids(const TSet<FGuid>& InGuids)
{
	PlayedDialogueGuids = InGuids;
	if (!NPCTag.IsValid()) return;

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				Subsystem->RecordNPCDialogueState(NPCTag, PlayedDialogueGuids);
			}
		}
	}
}

void USDQ_DialogueComponent::RestoreDialogueStateFromSubsystem()
{
	if (!NPCTag.IsValid()) return;

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (USDQ_NarrativeSubsystem* Subsystem = GI->GetSubsystem<USDQ_NarrativeSubsystem>())
			{
				TSet<FGuid> CachedGuids;
				if (Subsystem->GetCachedNPCDialogueState(NPCTag, CachedGuids))
				{
					PlayedDialogueGuids = PlayedDialogueGuids.Union(CachedGuids);
				}
			}
		}
	}
}

void USDQ_DialogueComponent::SetDialogueSessionState(
	AActor* InInteractor,
	USDQ_DialogueAsset* InDialogue,
	FName InNodeID,
	bool bRegisterInAvailableDialogues)
{
	CurrentInteractor = InInteractor;
	CurrentDialogue = InDialogue;
	if (InDialogue && bRegisterInAvailableDialogues)
	{
		AvailableDialogues.AddUnique(InDialogue);
	}
	CurrentNodeID = InNodeID;
	VisibleOptionGuids.Reset();
	if (!CurrentDialogue)
	{
		bDialoguePaused = false;
		CurrentDialogueSessionGuid.Invalidate();
	}

	RefreshDialogueInputMode();
	UpdateDialogueTickState();
}

void USDQ_DialogueComponent::StartAuthoritativeDialogueSession(
	AActor* Interactor,
	USDQ_DialogueAsset* Dialogue,
	const FGuid& StartNodeGuid,
	const FGuid& SessionGuid,
	bool bRegisterInAvailableDialogues,
	bool bSkipRedundantServerNotify)
{
	if (!IsValid(Interactor) || !IsValid(Dialogue) || !StartNodeGuid.IsValid() || !SessionGuid.IsValid()) return;

	const FName StartNodeID = Dialogue->ResolveNodeID(StartNodeGuid);
	if (StartNodeID.IsNone()) return;

	SetDialogueSessionState(Interactor, Dialogue, StartNodeID, bRegisterInAvailableDialogues);
	CurrentDialogueSessionGuid = SessionGuid;

	TGuardValue<bool> SuppressNotifyGuard(bSuppressNextStartServerNotify, bSkipRedundantServerNotify);
	StartDialogue(Interactor);
}

FGuid USDQ_DialogueComponent::GetCurrentNodeGuid() const
{
	return CurrentDialogue ? CurrentDialogue->ResolveNodeGuid(CurrentNodeID) : FGuid();
}

bool USDQ_DialogueComponent::HasAuthoritativeDialogueSession() const
{
	return CurrentDialogueSessionGuid.IsValid();
}

void USDQ_DialogueComponent::RefreshDialogueInputMode()
{
	const bool bActiveWidget = CurrentDialogue != nullptr && ActiveDialogueWidget != nullptr && !bDialoguePaused;
	SetPlayerInputMode(bActiveWidget);
	SetInteractionPromptSuppressedForDialogue(bActiveWidget);
	UpdateDialogueTickState();
}

ESDQ_DialoguePresentationMode USDQ_DialogueComponent::GetCurrentDialoguePresentationMode() const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNonBlockingDialogue) return ESDQ_DialoguePresentationMode::Blocking;
	return CurrentDialogue ? CurrentDialogue->PresentationMode : ESDQ_DialoguePresentationMode::Blocking;
}

bool USDQ_DialogueComponent::IsCurrentDialogueNonBlocking() const
{
	return GetCurrentDialoguePresentationMode() == ESDQ_DialoguePresentationMode::NonBlocking;
}

float USDQ_DialogueComponent::GetNonBlockingBreakDistance() const
{
	const float BaseDistance = CurrentDialogue ? FMath::Max(100.f, CurrentDialogue->NonBlockingBreakDistance) : 800.f;
	const float Scale = FMath::Max(0.1f, USDQ_DeveloperSettings::GetActiveConfig().GlobalNonBlockingDistanceScale);
	return FMath::Max(100.f, BaseDistance * Scale);
}

float USDQ_DialogueComponent::GetNonBlockingResumeDistance() const
{
	const float BaseDistance = CurrentDialogue ? CurrentDialogue->NonBlockingResumeDistance : 650.f;
	const float Scale = FMath::Max(0.1f, USDQ_DeveloperSettings::GetActiveConfig().GlobalNonBlockingDistanceScale);
	return FMath::Clamp(BaseDistance * Scale, 100.f, GetNonBlockingBreakDistance());
}

float USDQ_DialogueComponent::GetNonBlockingAutoAdvanceDelay() const
{
	const float BaseDelay = CurrentDialogue ? FMath::Max(0.1f, CurrentDialogue->NonBlockingAutoAdvanceDelay) : 2.5f;
	const float Scale = FMath::Max(0.1f, USDQ_DeveloperSettings::GetActiveConfig().GlobalNonBlockingAutoAdvanceDelayScale);
	return FMath::Max(0.05f, BaseDelay * Scale);
}

int32 USDQ_DialogueComponent::GetMaxVisibleOptionsForCurrentDialogue() const
{
	if (!IsCurrentDialogueNonBlocking() || !CurrentDialogue) return MAX_int32;
	return FMath::Max(1, CurrentDialogue->NonBlockingMaxOptions);
}

bool USDQ_DialogueComponent::ShouldAutoContinueCurrentNode() const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableNonBlockingAutoAdvance) return false;
	return IsCurrentDialogueNonBlocking() && !bDialoguePaused;
}

bool USDQ_DialogueComponent::ShouldWaitForAuthoritativeAdvance() const
{
	return HasAuthoritativeDialogueSession();
}

void USDQ_DialogueComponent::StopActiveVoice()
{
	if (IsValid(ActiveVoiceAudioComponent))
	{
		ActiveVoiceAudioComponent->Stop();
	}
	ActiveVoiceAudioComponent = nullptr;
}

void USDQ_DialogueComponent::RequestDialogueSoftFocus() const
{
	APlayerController* PC = ResolveInteractorPlayerController(CurrentInteractor);
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	if (PC->GetClass()->ImplementsInterface(USDQ_DialogueInputInterface::StaticClass()))
	{
		ISDQ_DialogueInputInterface::Execute_SDQ_RequestDialogueSoftFocus(PC, GetOwner());
	}
}

void USDQ_DialogueComponent::UpdateDialogueTickState()
{
	if (!IsCurrentDialogueNonBlocking() || !IsValid(CurrentDialogue) || !IsValid(CurrentInteractor))
	{
		SetComponentTickEnabled(false);
		return;
	}

	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_DedicatedServer)
	{
		SetComponentTickEnabled(false);
		return;
	}

	if (const APlayerController* PC = ResolveInteractorPlayerController(CurrentInteractor))
	{
		SetComponentTickEnabled(PC->IsLocalController());
		return;
	}

	// 无 PlayerController 时（如无头单测）仅在 Standalone 下允许 Tick，防止服务端幽灵 Tick
	SetComponentTickEnabled(!World || World->GetNetMode() == NM_Standalone);
}

bool USDQ_DialogueComponent::CanPlayDialogueAssetWithContext(
	const USDQ_DialogueAsset* Asset,
	AActor* Interactor,
	const FSDQ_NarrativeExecutionContext* PrebuiltContext,
	bool bEvaluateConditions) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return false;
	if (!IsValid(Asset)) return false;

	if (Asset->bPlayOnce)
	{
		const FGuid DialogueGuid = Asset->GetStableDialogueGuid();
		bool bHasPlayedDialogue = false;
		if (DialogueGuid.IsValid())
		{
			if (Asset->MemoryScope == ESDQ_DialogueMemoryScope::PerPlayer)
			{
				const USDQ_PlayerQuestComponent* PlayerQuestComponent =
					(PrebuiltContext && IsValid(PrebuiltContext->PlayerQuestComponent))
						? PrebuiltContext->PlayerQuestComponent.Get()
						: SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor);
				if (IsValid(PlayerQuestComponent))
				{
					// PerPlayer 统一以已复制的 PQC 记忆为唯一真相源，严禁被 NPC 局部字段跨玩家污染
					bHasPlayedDialogue = PlayerQuestComponent->HasPlayedDialogue(DialogueGuid);
				}
				else
				{
					bHasPlayedDialogue = PlayedDialogueGuids.Contains(DialogueGuid);
				}
			}
			else
			{
				const USDQ_WorldQuestComponent* WorldQuestComponent =
					(PrebuiltContext && IsValid(PrebuiltContext->WorldQuestComponent))
						? PrebuiltContext->WorldQuestComponent.Get()
						: nullptr;
				if (!IsValid(WorldQuestComponent))
				{
					if (const UWorld* World = GetWorld())
					{
						if (const AGameStateBase* GameState = World->GetGameState())
						{
							WorldQuestComponent = GameState->FindComponentByClass<USDQ_WorldQuestComponent>();
						}
					}
				}
				if (IsValid(WorldQuestComponent))
				{
					bHasPlayedDialogue = WorldQuestComponent->HasPlayedDialogue(DialogueGuid);
				}
				else
				{
					bHasPlayedDialogue = PlayedDialogueGuids.Contains(DialogueGuid);
				}
			}
		}

		if (bHasPlayedDialogue) return false;
	}

	if (bEvaluateConditions && Asset->AvailabilityConditions.Num() > 0)
	{
		if (PrebuiltContext)
		{
			FSDQ_NarrativeExecutionContext AssetContext = *PrebuiltContext;
			AssetContext.DialogueAsset = const_cast<USDQ_DialogueAsset*>(Asset);
			AssetContext.DialogueGuid = Asset->GetStableDialogueGuid();
			AssetContext.NodeGuid.Invalidate();
			if (!AreDialogueConditionsSatisfiedWithContext(Asset->AvailabilityConditions, AssetContext)) return false;
		}
		else if (!AreDialogueConditionsSatisfied(Asset->AvailabilityConditions, Asset, FGuid(), Interactor))
		{
			return false;
		}
	}

	return true;
}

bool USDQ_DialogueComponent::CanPlayDialogueAsset(const USDQ_DialogueAsset* Asset, AActor* Interactor, bool bEvaluateConditions) const
{
	return CanPlayDialogueAssetWithContext(Asset, Interactor, nullptr, bEvaluateConditions);
}

USDQ_DialogueAsset* USDQ_DialogueComponent::GetBestDialogue() const
{
	return GetBestDialogue(CurrentInteractor);
}

USDQ_DialogueAsset* USDQ_DialogueComponent::GetBestDialogue(AActor* Interactor) const
{
	if (!USDQ_DeveloperSettings::GetActiveConfig().bEnableDialogueSystem) return nullptr;
	if (AvailableDialogues.IsEmpty()) return nullptr;

	// 在候选遍历外构造一次共享基础上下文，避免每次评估重复 FindComponentByClass
	const FSDQ_NarrativeExecutionContext BaseContext = BuildNarrativeExecutionContext(
		nullptr,
		FGuid(),
		FGuid(),
		CurrentDialogueSessionGuid,
		Interactor);

	TArray<USDQ_DialogueAsset*> CandidateAssets;
	int32 HighestPriority = MIN_int32;

	for (USDQ_DialogueAsset* Asset : AvailableDialogues)
	{
		if (!CanPlayDialogueAssetWithContext(Asset, Interactor, &BaseContext, true)) continue;

		if (Asset->Priority > HighestPriority)
		{
			HighestPriority = Asset->Priority;
			CandidateAssets.Reset();
			CandidateAssets.Add(Asset);
		}
		else if (Asset->Priority == HighestPriority)
		{
			CandidateAssets.Add(Asset);
		}
	}

	if (CandidateAssets.Num() > 0) return CandidateAssets[FMath::RandRange(0, CandidateAssets.Num() - 1)];
	return nullptr;
}

FSDQ_NarrativeExecutionContext USDQ_DialogueComponent::BuildNarrativeExecutionContext(
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& NodeGuid,
	const FGuid& OptionGuid,
	const FGuid& SessionGuid,
	AActor* Interactor) const
{
	FSDQ_NarrativeExecutionContext Context;
	Context.Interactor = Interactor;
	Context.Speaker = GetOwner();
	Context.DialogueComponent = const_cast<USDQ_DialogueComponent*>(this);
	Context.DialogueAsset = const_cast<USDQ_DialogueAsset*>(Dialogue);
	Context.DialogueGuid = Dialogue ? Dialogue->GetStableDialogueGuid() : FGuid();
	Context.NodeGuid = NodeGuid;
	Context.OptionGuid = OptionGuid;
	Context.SessionGuid = SessionGuid;
	Context.PlayerController = ResolveInteractorPlayerController(Interactor);
	Context.PlayerState = SDQ_DialogueResolvers::ResolvePlayerState(Interactor);
	Context.PlayerQuestComponent = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Interactor);
	Context.bAuthority = GetOwner() && GetOwner()->HasAuthority();

	if (const UWorld* World = GetWorld())
	{
		if (AGameStateBase* GameState = World->GetGameState())
		{
			Context.WorldQuestComponent = GameState->FindComponentByClass<USDQ_WorldQuestComponent>();
		}
	}

	return Context;
}

bool USDQ_DialogueComponent::AreDialogueConditionsSatisfiedWithContext(
	const TArray<FInstancedStruct>& Conditions,
	const FSDQ_NarrativeExecutionContext& Context) const
{
	for (const FInstancedStruct& ConditionStruct : Conditions)
	{
		const FSDQ_DialogueConditionBase* Condition =
			ConditionStruct.GetPtr<FSDQ_DialogueConditionBase>();
		if (!Condition || !Condition->IsSatisfied(Context)) return false;
	}
	return true;
}

bool USDQ_DialogueComponent::AreDialogueConditionsSatisfied(
	const TArray<FInstancedStruct>& Conditions,
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& NodeGuid,
	AActor* Interactor) const
{
	if (Conditions.IsEmpty()) return true;

	const FSDQ_NarrativeExecutionContext Context = BuildNarrativeExecutionContext(
		Dialogue,
		NodeGuid,
		FGuid(),
		CurrentDialogueSessionGuid,
		Interactor);
	return AreDialogueConditionsSatisfiedWithContext(Conditions, Context);
}

bool USDQ_DialogueComponent::ResolveDialogueStartNode(
	const USDQ_DialogueAsset* Dialogue,
	AActor* Interactor,
	FGuid& OutStartNodeGuid) const
{
	OutStartNodeGuid.Invalidate();
	if (!IsValid(Dialogue) || !IsValid(Interactor)) return false;

	FName StartNodeID = Dialogue->StartNodeID;
	if (!Dialogue->bRandomizeStartNode)
	{
		if (!Dialogue->ConditionalStartNodes.IsEmpty())
		{
			FSDQ_NarrativeExecutionContext EntryContext = BuildNarrativeExecutionContext(
				Dialogue,
				FGuid(),
				FGuid(),
				CurrentDialogueSessionGuid,
				Interactor);

			for (const FSDQ_DialogueEntryPoint& Entry : Dialogue->ConditionalStartNodes)
			{
				const FName EntryNodeID = ResolveDialogueTargetNodeID(
					Dialogue,
					Entry.StartNodeID,
					Entry.StartNodeGuid);
				const FGuid EntryNodeGuid = Dialogue->ResolveNodeGuid(EntryNodeID);
				if (!EntryNodeGuid.IsValid()) continue;

				EntryContext.NodeGuid = EntryNodeGuid;
				if (AreDialogueConditionsSatisfiedWithContext(Entry.Conditions, EntryContext))
				{
					StartNodeID = EntryNodeID;
					break;
				}
			}
		}
	}
	else if (Dialogue->RandomStartNodeIDs.Num() > 0)
	{
		TArray<FName> ValidRandomStarts;
		for (const FName CandidateNodeID : Dialogue->RandomStartNodeIDs)
		{
			if (Dialogue->GraphNodes.Contains(CandidateNodeID))
			{
				ValidRandomStarts.Add(CandidateNodeID);
			}
		}

		if (ValidRandomStarts.Num() > 0)
		{
			StartNodeID = ValidRandomStarts[FMath::RandRange(0, ValidRandomStarts.Num() - 1)];
		}
	}

	if (!Dialogue->GraphNodes.Contains(StartNodeID)) return false;

	OutStartNodeGuid = Dialogue->ResolveNodeGuid(StartNodeID);
	return OutStartNodeGuid.IsValid();
}

bool USDQ_DialogueComponent::ResolvePathFromNodeID(
	const USDQ_DialogueAsset* Dialogue,
	FName FirstNodeID,
	FSDQ_ResolvedDialoguePath& InOutPath,
	FText& OutFailureReason) const
{
	if (!IsValid(Dialogue) || FirstNodeID.IsNone())
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("对话路径缺少有效资产或起始节点。"));
		return false;
	}

	TSet<FName> VisitedNodeIDs;
	FName NodeID = FirstNodeID;
	while (!NodeID.IsNone())
	{
		const FSDQ_DialogueNode* Node = Dialogue->GraphNodes.Find(NodeID);
		if (!Node)
		{
			SetDialoguePathFailure(OutFailureReason, TEXT("对话路径包含不存在的节点。"));
			return false;
		}

		if (VisitedNodeIDs.Contains(NodeID))
		{
			SetDialoguePathFailure(OutFailureReason, TEXT("对话 AutoSkip 路径形成循环。"));
			return false;
		}
		VisitedNodeIDs.Add(NodeID);

		const FGuid NodeGuid = Dialogue->ResolveNodeGuid(NodeID);
		if (!NodeGuid.IsValid())
		{
			SetDialoguePathFailure(OutFailureReason, TEXT("对话节点缺少稳定 GUID。"));
			return false;
		}

		InOutPath.EnteredNodeGuids.Add(NodeGuid);
		InOutPath.Actions.Append(Node->OnEnterActions);
		InOutPath.bMarkDialoguePlayed |= Node->bMarkAssetAsPlayed;

		if (!Node->bAutoSkip)
		{
			InOutPath.PresentedNodeID = NodeID;
			InOutPath.PresentedNodeGuid = NodeGuid;
			InOutPath.bEndsDialogue = false;
			return true;
		}

		NodeID = ResolveDialogueTargetNodeID(Dialogue, Node->NextNodeID, Node->NextNodeGuid);
	}

	InOutPath.PresentedNodeID = NAME_None;
	InOutPath.PresentedNodeGuid.Invalidate();
	InOutPath.bEndsDialogue = true;
	return true;
}

bool USDQ_DialogueComponent::ResolveDialogueStartPath(
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& StartNodeGuid,
	FSDQ_ResolvedDialoguePath& OutPath,
	FText& OutFailureReason) const
{
	OutPath = FSDQ_ResolvedDialoguePath();
	OutFailureReason = FText::GetEmpty();
	if (!IsValid(Dialogue) || !StartNodeGuid.IsValid())
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("对话启动路径缺少有效 GUID。"));
		return false;
	}

	const FName StartNodeID = Dialogue->ResolveNodeID(StartNodeGuid);
	if (StartNodeID.IsNone())
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("对话启动 GUID 无法解析。"));
		return false;
	}

	OutPath.SourceNodeGuid = StartNodeGuid;
	return ResolvePathFromNodeID(Dialogue, StartNodeID, OutPath, OutFailureReason);
}

bool USDQ_DialogueComponent::ResolveDialogueOptionPath(
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& CurrentNodeGuid,
	const FGuid& OptionGuid,
	AActor* Interactor,
	FSDQ_ResolvedDialoguePath& OutPath,
	FText& OutFailureReason,
	bool bEvaluateConditions) const
{
	OutPath = FSDQ_ResolvedDialoguePath();
	OutFailureReason = FText::GetEmpty();
	if (!IsValid(Dialogue) || !CurrentNodeGuid.IsValid() || !OptionGuid.IsValid())
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("对话选项路径缺少有效 GUID。"));
		return false;
	}

	const FName CurrentNodeIDToResolve = Dialogue->ResolveNodeID(CurrentNodeGuid);
	const FSDQ_DialogueNode* Node = Dialogue->GraphNodes.Find(CurrentNodeIDToResolve);
	const int32 OptionIndex = Dialogue->ResolveOptionIndex(CurrentNodeIDToResolve, OptionGuid);
	if (!Node || !Node->Options.IsValidIndex(OptionIndex))
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("选项 GUID 不属于当前节点。"));
		return false;
	}

	const FSDQ_DialogueOption& Option = Node->Options[OptionIndex];
	if (bEvaluateConditions)
	{
		// 强制验证 OptionGuid 位于当前可见选项集合内（同时约束 ShowConditions 与 NonBlockingMaxOptions 截断上限）
		TArray<FGuid> VisibleGuids;
		GetVisibleOptionGuidsForNode(Dialogue, CurrentNodeGuid, Interactor, VisibleGuids);
		if (!VisibleGuids.Contains(OptionGuid))
		{
			SetDialoguePathFailure(OutFailureReason, TEXT("对话选项不可见或超出当前可见选项上限。"));
			return false;
		}

		// 强制权威校验 EnableConditions，杜绝热键与伪造包绕过锁定选项
		if (Option.EnableConditions.Num() > 0 &&
			!AreDialogueConditionsSatisfied(Option.EnableConditions, Dialogue, CurrentNodeGuid, Interactor))
		{
			OutFailureReason = !Option.LockedReasonText.IsEmpty()
				? Option.LockedReasonText
				: NSLOCTEXT("SDQ_Dialogue", "OptionLocked", "对话选项当前处于锁定状态。");
			return false;
		}
	}

	OutPath.SourceNodeGuid = CurrentNodeGuid;
	OutPath.OptionGuid = OptionGuid;
	OutPath.Actions.Append(Option.OnSelectActions);
	const bool bTrackRead = USDQ_DeveloperSettings::GetActiveConfig().bEnableOptionReadMemory &&
		(Dialogue ? Dialogue->bEnableOptionReadState : true) && Option.bTrackReadState;
	OutPath.bTrackOptionReadState = bTrackRead;

	const FName NextNodeID = ResolveDialogueTargetNodeID(
		Dialogue,
		Option.NextNodeID,
		Option.NextNodeGuid);
	if (NextNodeID.IsNone())
	{
		OutPath.bEndsDialogue = true;
		return true;
	}

	return ResolvePathFromNodeID(Dialogue, NextNodeID, OutPath, OutFailureReason);
}

bool USDQ_DialogueComponent::ResolveDialogueContinuePath(
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& CurrentNodeGuid,
	AActor* Interactor,
	FSDQ_ResolvedDialoguePath& OutPath,
	FText& OutFailureReason,
	bool bRequireNoVisibleOptions) const
{
	OutPath = FSDQ_ResolvedDialoguePath();
	OutFailureReason = FText::GetEmpty();
	if (!IsValid(Dialogue) || !CurrentNodeGuid.IsValid())
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("对话继续路径缺少有效节点 GUID。"));
		return false;
	}

	const FName CurrentNodeIDToResolve = Dialogue->ResolveNodeID(CurrentNodeGuid);
	const FSDQ_DialogueNode* Node = Dialogue->GraphNodes.Find(CurrentNodeIDToResolve);
	if (!Node || Node->bAutoSkip)
	{
		SetDialoguePathFailure(OutFailureReason, TEXT("当前节点不存在或不能直接继续。"));
		return false;
	}

	if (bRequireNoVisibleOptions)
	{
		TArray<FGuid> VisibleGuids;
		GetVisibleOptionGuidsForNode(Dialogue, CurrentNodeGuid, Interactor, VisibleGuids);
		if (VisibleGuids.Num() > 0)
		{
			SetDialoguePathFailure(OutFailureReason, TEXT("当前节点仍有可见选项，不能使用继续请求。"));
			return false;
		}
	}

	OutPath.SourceNodeGuid = CurrentNodeGuid;
	const FName NextNodeID = ResolveDialogueTargetNodeID(
		Dialogue,
		Node->NextNodeID,
		Node->NextNodeGuid);
	if (NextNodeID.IsNone())
	{
		OutPath.bEndsDialogue = true;
		return true;
	}

	return ResolvePathFromNodeID(Dialogue, NextNodeID, OutPath, OutFailureReason);
}

FSDQ_ActionBatchResult USDQ_DialogueComponent::ExecuteResolvedDialoguePath(
	const USDQ_DialogueAsset* Dialogue,
	AActor* Interactor,
	const FSDQ_ResolvedDialoguePath& Path,
	ESDQ_ActionExecutionDomain Domain,
	const FGuid& SessionGuid) const
{
	const FSDQ_NarrativeExecutionContext Context = BuildNarrativeExecutionContext(
		Dialogue,
		Path.SourceNodeGuid,
		Path.OptionGuid,
		SessionGuid,
		Interactor);
	return SDQ_ExecuteActionBatch(Path.Actions, Context, Domain);
}

FSDQ_ActionBatchResult USDQ_DialogueComponent::ExecuteResolvedDialoguePath(
	const FSDQ_ResolvedDialoguePath& Path,
	ESDQ_ActionExecutionDomain Domain,
	const FGuid& SessionGuid) const
{
	return ExecuteResolvedDialoguePath(CurrentDialogue, CurrentInteractor, Path, Domain, SessionGuid);
}

void USDQ_DialogueComponent::GetVisibleOptionGuidsForNode(
	const USDQ_DialogueAsset* Dialogue,
	const FGuid& NodeGuid,
	AActor* Interactor,
	TArray<FGuid>& OutOptionGuids) const
{
	OutOptionGuids.Reset();
	if (!IsValid(Dialogue) || !NodeGuid.IsValid() || !IsValid(Interactor)) return;

	const FName NodeID = Dialogue->ResolveNodeID(NodeGuid);
	const FSDQ_DialogueNode* Node = Dialogue->GraphNodes.Find(NodeID);
	if (!Node || Node->bAutoSkip || Node->Options.IsEmpty()) return;

	const int32 MaxVisibleOptions =
		(USDQ_DeveloperSettings::GetActiveConfig().bEnableNonBlockingDialogue &&
		 Dialogue->PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking)
			? FMath::Max(1, Dialogue->NonBlockingMaxOptions)
			: MAX_int32;

	const FSDQ_NarrativeExecutionContext NodeContext = BuildNarrativeExecutionContext(
		Dialogue,
		NodeGuid,
		FGuid(),
		CurrentDialogueSessionGuid,
		Interactor);

	for (int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
	{
		const FSDQ_DialogueOption& Option = Node->Options[OptionIndex];
		if (!AreDialogueConditionsSatisfiedWithContext(Option.ShowConditions, NodeContext)) continue;

		const FGuid OptionGuid = Dialogue->ResolveOptionGuid(NodeID, OptionIndex);
		if (OptionGuid.IsValid())
		{
			OutOptionGuids.Add(OptionGuid);
		}

		if (OutOptionGuids.Num() >= MaxVisibleOptions) break;
	}
}

void USDQ_DialogueComponent::RebuildVisibleOptionMapping()
{
	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}

	GetVisibleOptionGuidsForNode(
		CurrentDialogue,
		GetCurrentNodeGuid(),
		CurrentInteractor,
		VisibleOptionGuids);
}

FGuid USDQ_DialogueComponent::GetVisibleOptionGuid(int32 VisibleOptionIndex) const
{
	return VisibleOptionGuids.IsValidIndex(VisibleOptionIndex)
		? VisibleOptionGuids[VisibleOptionIndex]
		: FGuid();
}

int32 USDQ_DialogueComponent::ResolveVisibleOptionSourceIndex(int32 VisibleOptionIndex) const
{
	if (!CurrentDialogue || !VisibleOptionGuids.IsValidIndex(VisibleOptionIndex)) return INDEX_NONE;

	return CurrentDialogue->ResolveOptionIndex(
		CurrentNodeID,
		VisibleOptionGuids[VisibleOptionIndex]);
}

UUserWidget* USDQ_DialogueComponent::GetActiveDialogueWidget() const
{
	return ActiveDialogueWidget;
}

void USDQ_DialogueComponent::ApplyResolvedDialoguePathLocally(
	const FSDQ_ResolvedDialoguePath& Path,
	bool bExecuteOwningClientActions)
{
	if (!CurrentDialogue) return;

	// 单机无 PQC 会话回退路径补齐 bMarkDialoguePlayed 写回
	if (Path.bMarkDialoguePlayed && !HasAuthoritativeDialogueSession() && (!GetOwner() || GetOwner()->HasAuthority()))
	{
		const FGuid DialogueGuid = CurrentDialogue->GetStableDialogueGuid();
		if (DialogueGuid.IsValid())
		{
			bool bRecordedInPrimaryStore = false;
			if (CurrentDialogue->MemoryScope == ESDQ_DialogueMemoryScope::PerPlayer)
			{
				if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(CurrentInteractor);
					IsValid(PQC) && PQC->GetOwner() && PQC->GetOwner()->HasAuthority())
				{
					PQC->MarkDialoguePlayed(DialogueGuid);
					bRecordedInPrimaryStore = true;
				}
			}
			else if (const UWorld* World = GetWorld())
			{
				if (const AGameStateBase* GameState = World->GetGameState())
				{
					if (USDQ_WorldQuestComponent* WQC = GameState->FindComponentByClass<USDQ_WorldQuestComponent>();
						IsValid(WQC) && WQC->GetOwner() && WQC->GetOwner()->HasAuthority())
					{
						WQC->MarkDialoguePlayed(DialogueGuid);
						bRecordedInPrimaryStore = true;
					}
				}
			}

			if (!bRecordedInPrimaryStore)
			{
				PlayedDialogueGuids.Add(DialogueGuid);
				SetPlayedDialogueGuids(PlayedDialogueGuids);
			}
		}
	}

	if (bExecuteOwningClientActions)
	{
		const FSDQ_ActionBatchResult ActionResult = ExecuteResolvedDialoguePath(
			Path,
			ESDQ_ActionExecutionDomain::OwningClient,
			CurrentDialogueSessionGuid);
		if (!ActionResult.bSucceeded)
		{
			UE_LOG(LogSDQ, Warning,
				TEXT("Owning-client dialogue action batch failed: %s"),
				*ActionResult.FailureReason.ToString());
		}
	}

	if (Path.bEndsDialogue)
	{
		EndDialogue();
		return;
	}

	CurrentNodeID = Path.PresentedNodeID;
	VisibleOptionGuids.Reset();
	DisplayCurrentNodeWithoutActions();
}

void USDQ_DialogueComponent::PlayNode(FName NodeID)
{
	if (!CurrentDialogue || NodeID.IsNone())
	{
		EndDialogue();
		return;
	}

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!ResolveDialogueStartPath(
		CurrentDialogue,
		CurrentDialogue->ResolveNodeGuid(NodeID),
		Path,
		FailureReason))
	{
		UE_LOG(LogSDQ, Warning, TEXT("PlayNode rejected invalid path: %s"),
			*FailureReason.ToString());
		EndDialogue();
		return;
	}

	// Compatibility for standalone callers that have not yet created a PQC session.
	if (GetOwner() && GetOwner()->HasAuthority() && !HasAuthoritativeDialogueSession())
	{
		const FSDQ_ActionBatchResult AuthorityResult = ExecuteResolvedDialoguePath(
			Path,
			ESDQ_ActionExecutionDomain::Authority,
			FGuid());
		if (!AuthorityResult.bSucceeded)
		{
			UE_LOG(LogSDQ, Warning, TEXT("Authority dialogue action batch failed: %s"),
				*AuthorityResult.FailureReason.ToString());
			EndDialogueInternal(false, nullptr, false);
			return;
		}
	}

	ApplyResolvedDialoguePathLocally(Path, true);
}

void USDQ_DialogueComponent::DisplayCurrentNodeWithoutActions()
{
	if (!CurrentDialogue || !ActiveDialogueWidget) return;

	const FSDQ_DialogueNode* Node = CurrentDialogue->GraphNodes.Find(CurrentNodeID);
	if (!Node || Node->bAutoSkip)
	{
		EndDialogue();
		return;
	}

	ActiveDialogueWidget->PlayNode(*Node);
}

void USDQ_DialogueComponent::ContinueDialogue()
{
	if (!CurrentDialogue || bDialoguePaused) return;

	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}
	if (!IsValid(CurrentInteractor)) return;

	if (ShouldWaitForAuthoritativeAdvance())
	{
		if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentFromInteractorOrWidget(CurrentInteractor, ActiveDialogueWidget))
		{
			PQC->Server_NotifyContinueDialogueByGuid(
				this,
				CurrentDialogueSessionGuid,
				GetCurrentNodeGuid());
		}
		return;
	}

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!ResolveDialogueContinuePath(
		CurrentDialogue,
		GetCurrentNodeGuid(),
		CurrentInteractor,
		Path,
		FailureReason))
	{
		return;
	}

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		const FSDQ_ActionBatchResult AuthorityResult = ExecuteResolvedDialoguePath(
			Path,
			ESDQ_ActionExecutionDomain::Authority,
			FGuid());
		if (!AuthorityResult.bSucceeded) return;
	}

	ApplyResolvedDialoguePathLocally(Path, true);
}

void USDQ_DialogueComponent::SelectOption(int32 OptionIndex)
{
	if (!CurrentDialogue || bDialoguePaused) return;

	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}
	if (!IsValid(CurrentInteractor)) return;

	if (VisibleOptionGuids.IsEmpty())
	{
		RebuildVisibleOptionMapping();
	}

	// 严格仅从当前可见选项槽位取 GUID，严禁越界回退读取原始 Node->Options
	const FGuid TargetGuid = GetVisibleOptionGuid(OptionIndex);
	if (!TargetGuid.IsValid()) return;

	SelectOptionByGuid(TargetGuid);
}

void USDQ_DialogueComponent::SelectOptionByGuid(FGuid OptionGuid)
{
	if (!CurrentDialogue || bDialoguePaused || !OptionGuid.IsValid()) return;

	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}
	if (!IsValid(CurrentInteractor)) return;

	if (VisibleOptionGuids.IsEmpty())
	{
		RebuildVisibleOptionMapping();
	}
	if (!VisibleOptionGuids.Contains(OptionGuid)) return;

	const FSDQ_DialogueNode* Node = CurrentDialogue->GraphNodes.Find(CurrentNodeID);
	const int32 SourceOptionIndex = CurrentDialogue->ResolveOptionIndex(CurrentNodeID, OptionGuid);
	if (!Node || !Node->Options.IsValidIndex(SourceOptionIndex)) return;

	// 客户端前置拦截未解锁选项（配合服务端 ResolveDialogueOptionPath 双重校验）
	const FSDQ_DialogueOption& SelectedOption = Node->Options[SourceOptionIndex];
	if (SelectedOption.EnableConditions.Num() > 0 &&
		!AreDialogueConditionsSatisfied(SelectedOption.EnableConditions, CurrentDialogue, GetCurrentNodeGuid(), CurrentInteractor))
	{
		return;
	}

	if (ShouldWaitForAuthoritativeAdvance())
	{
		if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentFromInteractorOrWidget(CurrentInteractor, ActiveDialogueWidget))
		{
			PQC->Server_NotifySelectOptionByGuid(
				this,
				CurrentDialogueSessionGuid,
				GetCurrentNodeGuid(),
				OptionGuid);
		}
		return;
	}

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!ResolveDialogueOptionPath(
		CurrentDialogue,
		GetCurrentNodeGuid(),
		OptionGuid,
		CurrentInteractor,
		Path,
		FailureReason))
	{
		return;
	}

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		const FSDQ_ActionBatchResult AuthorityResult = ExecuteResolvedDialoguePath(
			Path,
			ESDQ_ActionExecutionDomain::Authority,
			FGuid());
		if (!AuthorityResult.bSucceeded) return;
	}

	ApplyResolvedDialoguePathLocally(Path, true);
}

void USDQ_DialogueComponent::ApplyAuthoritativeDialogueOption(
	const FGuid& SessionGuid,
	const FGuid& OptionGuid,
	const FGuid& PresentedNodeGuid)
{
	if (!CurrentDialogue || bDialoguePaused ||
		!SessionGuid.IsValid() || SessionGuid != CurrentDialogueSessionGuid) return;

	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!ResolveDialogueOptionPath(
		CurrentDialogue,
		GetCurrentNodeGuid(),
		OptionGuid,
		CurrentInteractor,
		Path,
		FailureReason,
		false))
	{
		return;
	}

	const bool bTargetMatches = Path.bEndsDialogue
		? !PresentedNodeGuid.IsValid()
		: Path.PresentedNodeGuid == PresentedNodeGuid;
	if (!bTargetMatches)
	{
		UE_LOG(LogSDQ, Warning, TEXT("Client rejected mismatched authoritative option path."));
		return;
	}

	if (Path.bTrackOptionReadState)
	{
		if (USDQ_PlayerQuestComponent* PQC = ResolvePlayerQuestComponentFromInteractorOrWidget(CurrentInteractor, ActiveDialogueWidget))
		{
			if (PQC->GetOwner() && PQC->GetOwner()->HasAuthority())
			{
				PQC->MarkOptionRead(OptionGuid);
			}
			else
			{
				PQC->AddClientPredictedReadOptionGuid(OptionGuid);
			}
		}
	}

	ApplyResolvedDialoguePathLocally(Path, true);
}

void USDQ_DialogueComponent::ApplyAuthoritativeDialogueContinue(
	const FGuid& SessionGuid,
	const FGuid& PresentedNodeGuid)
{
	if (!CurrentDialogue || bDialoguePaused ||
		!SessionGuid.IsValid() || SessionGuid != CurrentDialogueSessionGuid) return;

	if (!IsValid(CurrentInteractor))
	{
		if (AActor* WidgetInteractor = ResolveInteractorFromWidget(ActiveDialogueWidget))
		{
			CurrentInteractor = WidgetInteractor;
		}
	}

	FSDQ_ResolvedDialoguePath Path;
	FText FailureReason;
	if (!ResolveDialogueContinuePath(
		CurrentDialogue,
		GetCurrentNodeGuid(),
		CurrentInteractor,
		Path,
		FailureReason,
		false))
	{
		return;
	}

	const bool bTargetMatches = Path.bEndsDialogue
		? !PresentedNodeGuid.IsValid()
		: Path.PresentedNodeGuid == PresentedNodeGuid;
	if (!bTargetMatches)
	{
		UE_LOG(LogSDQ, Warning, TEXT("Client rejected mismatched authoritative continue path."));
		return;
	}

	ApplyResolvedDialoguePathLocally(Path, true);
}
