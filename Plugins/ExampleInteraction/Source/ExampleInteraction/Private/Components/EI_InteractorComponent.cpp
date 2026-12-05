// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/EI_InteractorComponent.h"

#include "Components/EI_InteractableComponent.h"
#include "Components/Submodules/EI_InteractorDetectionPipeline.h"
#include "Components/Submodules/EI_InteractorInputRouter.h"
#include "Components/Submodules/EI_InteractorLocalRunner.h"
#include "Components/Submodules/EI_InteractorPromptPresenter.h"
#include "Components/Submodules/EI_InteractorServerValidator.h"
#include "Components/WidgetComponent.h"
#include "Data/EI_InteractionKey.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "ExampleInteraction.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Settings/EI_InteractionSettings.h"
#include "Subsystems/EI_InteractionWorldSubsystem.h"
#include "TimerManager.h"

UEI_InteractorComponent::UEI_InteractorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	SetIsReplicatedByDefault(true);
}

void UEI_InteractorComponent::BeginPlay()
{
	Super::BeginPlay();

	bDesiredDetectionActive = bStartWithInteractionActive;

	if (!IsValid(DefaultInteractionKey))
	{
		if (const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get())
		{
			DefaultInteractionKey = Settings->LoadDefaultInteractionKey();
		}
	}

	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleOwnerControllerChanged);
		OwnerPawn->ReceiveRestartedDelegate.AddUniqueDynamic(this, &ThisClass::HandleOwnerPawnRestarted);

		if (OwnerPawn->IsLocallyControlled())
		{
			TryBindInteractionInput();
		}
	}

	if (UWorld* World = GetWorld())
	{
		FTimerDelegate ToggleDetectionDelegate = FTimerDelegate::CreateUObject(this, &ThisClass::SetDetectionActive, bDesiredDetectionActive);
		World->GetTimerManager().SetTimerForNextTick(ToggleDetectionDelegate);
	}
}

void UEI_InteractorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleOwnerControllerChanged);
		OwnerPawn->ReceiveRestartedDelegate.RemoveDynamic(this, &ThisClass::HandleOwnerPawnRestarted);
	}

	ResetInteractionInputState();
	CancelPendingInteractionPrompt();
	UnbindInteractionInput();
	RemoveFallbackInputMapping();

	if (IsValid(HoveringInteractable))
	{
		HoveringInteractable->OnUpdateWidgetInfo.RemoveDynamic(
			this, &ThisClass::HandleInteractionPromptSourceUpdated);
	}

	FEI_InteractorDetectionPipeline::ReclaimInactiveAutoBridges(*this, true);

	// 仅服务端权威执行 O(1) 反向注册表释锁，彻底消除全内存 TObjectIterator 扫描
	const bool bHasAuthority = (GetOwner() && GetOwner()->HasAuthority());
	if (bHasAuthority)
	{
		if (UObject* HeldObj = ServerHoldTarget.Get())
		{
			if (UEI_InteractableComponent* HeldComp = Cast<UEI_InteractableComponent>(HeldObj))
			{
				HeldComp->ClearPersistedOccupancy();
				HeldComp->ReleaseReservation(this);
				HeldComp->SetCurrentPhase(EEI_InteractionPhase::Idle);
			}
			else if (AActor* HeldActor = Cast<AActor>(HeldObj))
			{
				if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(GetWorld()))
				{
					Subsystem->ReleaseActorOccupancy(HeldActor, this);
				}
			}
		}

		const TArray<TWeakObjectPtr<UEI_InteractableComponent>> ReservedSnapshot = ReservedInteractables.Array();
		ReservedInteractables.Reset();
		for (const TWeakObjectPtr<UEI_InteractableComponent>& WeakComp : ReservedSnapshot)
		{
			if (UEI_InteractableComponent* Comp = WeakComp.Get())
			{
				if (Comp->GetOccupyingInteractor() == this)
				{
					Comp->ClearPersistedOccupancy();
					Comp->ReleaseReservation(this);
					Comp->SetCurrentPhase(EEI_InteractionPhase::Idle);
				}
			}
		}

		if (UEI_InteractionWorldSubsystem* Subsystem = UEI_InteractionWorldSubsystem::Get(GetWorld()))
		{
			Subsystem->ReleaseAllOccupanciesForInteractor(this);
		}
	}
	else
	{
		ReservedInteractables.Reset();
	}

	ServerHoldTarget.Reset();
	ServerHoldStartTime = 0.0;
	ServerCumulativeHoldSeconds = 0.0;
	ServerLastReleaseTime = 0.0;
	ActiveHoldActionOptionTag = FGameplayTag();

	DestroyInteractionPromptPresenter();
	Super::EndPlay(EndPlayReason);
}

void UEI_InteractorComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	FEI_InteractorPromptPresenter::TickPresenter(*this, DeltaTime);

	if (!bDetectionActive) return;

	UpdateDetection(DeltaTime);
	UpdateInteraction(DeltaTime);

#if ENABLE_DRAW_DEBUG
	DrawDetectionDebug();
#endif
}

void UEI_InteractorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
}

/*
 * Possess / UnPossess Lifecycle
 */

void UEI_InteractorComponent::HandleOwnerControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (Pawn != GetOwner()) return;

	APlayerController* NewPC = Cast<APlayerController>(NewController);
	if (IsValid(NewPC) && Pawn->IsLocallyControlled())
	{
		if (bDesiredDetectionActive) SetDetectionActive(true);
		else TryBindInteractionInput();
		return;
	}

	DeactivateLocalControlRuntime();
}

void UEI_InteractorComponent::HandleOwnerPawnRestarted(APawn* Pawn)
{
	if (Pawn != GetOwner()) return;

	APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
	if (IsValid(PC) && Pawn->IsLocallyControlled())
	{
		if (bDesiredDetectionActive) SetDetectionActive(true);
		else TryBindInteractionInput();
	}
}

void UEI_InteractorComponent::DeactivateLocalControlRuntime()
{
	UEI_InteractableComponent* PreviousHovering = HoveringInteractable;
	bDetectionActive = false;

	ResetInteractionInputState();
	UnbindInteractionInput();
	RemoveFallbackInputMapping();

	if (IsValid(PreviousHovering))
	{
		PreviousHovering->UpdateHover(false, this);
		PreviousHovering->SetActiveInteractionOptionTag(FGameplayTag());
	}

	for (UEI_InteractableComponent* Temp : OverlappingInteractables)
	{
		if (IsValid(Temp)) Temp->UpdateOverlap(false, this);
	}

	HoveringInteractable = nullptr;
	SelectedOptionIndex = 0;
	OverlappingInteractables.Reset();
	PendingOverlappingInteractables.Reset();
	FEI_InteractorDetectionPipeline::ReclaimInactiveAutoBridges(*this, true);
	DestroyInteractionPromptPresenter();
	SetComponentTickEnabled(false);
}

void UEI_InteractorComponent::ApplyAutoBridgeSnapshot(
	UEI_InteractableComponent* AutoBridge,
	const FEI_InteractableData& Data,
	int32 Priority,
	bool bActive,
	bool bDataChanged)
{
	if (!IsValid(AutoBridge)) return;
	if (bDataChanged) AutoBridge->SetInteractableData(Data);
	AutoBridge->InteractionPriority = Priority;
	AutoBridge->bInteractionActive = bActive;
	AutoBridge->bLocalVisualActive = bActive;
	AutoBridge->bLocalPromptSuppressed = false;
}

/*
 * Cross-Slice Contracts
 */

void UEI_InteractorComponent::RegisterReservedInteractable(UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactable)) return;
	ReservedInteractables.Add(Interactable);
}

void UEI_InteractorComponent::UnregisterReservedInteractable(UEI_InteractableComponent* Interactable)
{
	if (!Interactable) return;
	ReservedInteractables.Remove(Interactable);
}

bool UEI_InteractorComponent::IsActiveHoldTarget(const UEI_InteractableComponent* Interactable) const
{
	return Interactable != nullptr && ActiveHoldTarget.Get() == Interactable;
}

void UEI_InteractorComponent::EnsureFallbackInputMappingForAction(const UInputAction* Action)
{
	FEI_InteractorInputRouter::EnsureFallbackInputMappingForAction(*this, Action);
}

void UEI_InteractorComponent::RemoveFallbackInputMapping()
{
	FEI_InteractorInputRouter::RemoveFallbackInputMapping(*this);
}

void UEI_InteractorComponent::SetShowDebugTraces(bool bEnable)
{
	bShowDebugTraces = bEnable;
}

/*
 * Detection & Prompt Presenter Facade
 */

void UEI_InteractorComponent::SetDetectionActive(const bool bNewActive)
{
	bDesiredDetectionActive = bNewActive;

	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!IsValid(Pawn) || !Pawn->IsLocallyControlled())
	{
		UE_LOG(LogEI, Verbose, TEXT("Skipping detection activation on non-locally-controlled pawn %s"), *GetNameSafe(Pawn));
		DeactivateLocalControlRuntime();
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(Pawn->GetController());
	if (!IsValid(PlayerController))
	{
		UE_LOG(LogEI, Verbose, TEXT("Deferring detection activation until pawn %s receives a valid PlayerController"), *GetNameSafe(Pawn));
		DeactivateLocalControlRuntime();
		return;
	}

	EnsureInteractionPromptPresenter(PlayerController->GetLocalPlayer());
	SetComponentTickEnabled(true);

	bDetectionActive = bNewActive;

	if (bDetectionActive)
	{
		TryBindInteractionInput();
		return;
	}

	UEI_InteractableComponent* PreviousHoveringInteractable = HoveringInteractable;
	ResetInteractionInputState();
	if (IsValid(HoveringInteractable))
	{
		HoveringInteractable->UpdateHover(false, this);
		HoveringInteractable->SetActiveInteractionOptionTag(FGameplayTag());
		if (HoveringInteractable->GetInteractionType() != EEI_InteractionType::EIT_HoldWithDecay &&
			!HoveringInteractable->IsNotifyDrivenQTE() &&
			!HoveringInteractable->IsOccupiedByOther(this))
		{
			HoveringInteractable->SetCurrentInteractionTime(0.f, this);
		}
	}
	for (UEI_InteractableComponent* Temp : OverlappingInteractables)
	{
		if (IsValid(Temp)) Temp->UpdateOverlap(false, this);
	}
	HoveringInteractable = nullptr;
	SelectedOptionIndex = 0;
	OverlappingInteractables.Reset();
	PendingOverlappingInteractables.Reset();
	FEI_InteractorDetectionPipeline::ReclaimInactiveAutoBridges(*this, true);
	HandleInteractionPromptTargetChanged(PreviousHoveringInteractable);
}

void UEI_InteractorComponent::SetInteractionPromptSuppressed(bool bSuppressed)
{
	SetInteractionPromptSuppressionSource(TEXT("Manual"), bSuppressed);
}

void UEI_InteractorComponent::SetInteractionPromptSuppressionSource(FName Source, bool bSuppressed)
{
	if (Source.IsNone()) Source = TEXT("Manual");

	const bool bWasSuppressed = IsInteractionPromptSuppressed();
	if (bSuppressed) InteractionPromptSuppressionSources.Add(Source);
	else InteractionPromptSuppressionSources.Remove(Source);

	const bool bIsNowSuppressed = IsInteractionPromptSuppressed();
	if (bWasSuppressed != bIsNowSuppressed)
	{
		ResetInteractionInputState();
		ApplyInteractionPromptSuppressionToCurrentHover();
	}
	else if (bSuppressed)
	{
		ResetInteractionInputState();
	}
}

void UEI_InteractorComponent::ApplyInteractionPromptSuppressionToCurrentHover()
{
	if (ShouldPresentInteractionPrompt(HoveringInteractable)) RequestInteractionPrompt(HoveringInteractable);
	else HideInteractionPrompt();
}

void UEI_InteractorComponent::HandleInteractionPromptTargetChanged(UEI_InteractableComponent* PreviousHoveringInteractable)
{
	if (IsValid(PreviousHoveringInteractable))
	{
		PreviousHoveringInteractable->OnUpdateWidgetInfo.RemoveDynamic(
			this, &ThisClass::HandleInteractionPromptSourceUpdated);
	}

	if (IsValid(HoveringInteractable))
	{
		HoveringInteractable->OnUpdateWidgetInfo.AddUniqueDynamic(
			this, &ThisClass::HandleInteractionPromptSourceUpdated);
	}

	ApplyInteractionPromptSuppressionToCurrentHover();
}

void UEI_InteractorComponent::HandleInteractionPromptSourceUpdated(UEI_InteractableComponent* Interactable)
{
	if (bIsPresentingInteractionPrompt) return;
	if (!IsValid(Interactable) || Interactable != HoveringInteractable) return;

	if (bAutoBindEnhancedInput && FEI_InteractorInputRouter::HasUnboundOptionKeys(*this, Interactable))
	{
		TryBindInteractionInput();
	}

	// 以本地 Interactor::SelectedOptionIndex 为准同步 ActiveInteractionOptionTag，防止冷却结束或数据刷新造成 UI 与实际动作失步
	const int32 NumOptions = Interactable->GetInteractableData().InteractionOptions.Num();
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions || NumOptions <= 0)
	{
		SelectedOptionIndex = 0;
		if (Interactable->GetActiveInteractionOptionTag().IsValid())
		{
			Interactable->SetActiveInteractionOptionTag(FGameplayTag());
		}
	}
	else
	{
		SelectedOptionIndex = FMath::Clamp(SelectedOptionIndex, 0, NumOptions);
		const FGameplayTag ExpectedOptionTag = (SelectedOptionIndex > 0)
			? Interactable->GetInteractableData().InteractionOptions[SelectedOptionIndex - 1].OptionTag
			: FGameplayTag();
		if (Interactable->GetActiveInteractionOptionTag() != ExpectedOptionTag)
		{
			Interactable->SetActiveInteractionOptionTag(ExpectedOptionTag);
		}
	}

	if (PresentedInteractionPromptTarget.Get() == Interactable && IsValid(InteractionPromptPresenter))
	{
		Interactable->RefreshInteractionPromptWidget(InteractionPromptPresenter->GetWidget());
		InteractionPromptPresenter->RequestRenderUpdate();
	}

	ApplyInteractionPromptSuppressionToCurrentHover();
}

void UEI_InteractorComponent::UpdateDetection(float DeltaTime)
{
	FEI_InteractorDetectionPipeline::UpdateDetection(*this, DeltaTime);
}

UEI_InteractableComponent* UEI_InteractorComponent::SelectHoveringInteractable()
{
	return FEI_InteractorDetectionPipeline::SelectHoveringInteractable(*this);
}

bool UEI_InteractorComponent::PerformLineOfSightTrace(const AActor* TargetActor, const UEI_InteractableComponent* Interactable) const
{
	return FEI_InteractorDetectionPipeline::PerformLineOfSightTrace(*this, TargetActor, Interactable);
}

bool UEI_InteractorComponent::IsInteractableReachableByServer(const UEI_InteractableComponent* Interactable) const
{
	return FEI_InteractorDetectionPipeline::IsInteractableReachableByServer(*this, Interactable);
}

bool UEI_InteractorComponent::ShouldPresentInteractionPrompt(const UEI_InteractableComponent* Interactable) const
{
	return FEI_InteractorPromptPresenter::ShouldPresentInteractionPrompt(*this, Interactable);
}

bool UEI_InteractorComponent::EnsureInteractionPromptPresenter(ULocalPlayer* LocalPlayer)
{
	return FEI_InteractorPromptPresenter::EnsureInteractionPromptPresenter(*this, LocalPlayer);
}

void UEI_InteractorComponent::DestroyInteractionPromptPresenter()
{
	FEI_InteractorPromptPresenter::DestroyInteractionPromptPresenter(*this);
}

void UEI_InteractorComponent::RequestInteractionPrompt(UEI_InteractableComponent* Interactable)
{
	FEI_InteractorPromptPresenter::RequestInteractionPrompt(*this, Interactable);
}

void UEI_InteractorComponent::HideInteractionPrompt()
{
	FEI_InteractorPromptPresenter::HideInteractionPrompt(*this);
}

void UEI_InteractorComponent::CancelPendingInteractionPrompt()
{
	FEI_InteractorPromptPresenter::CancelPendingInteractionPrompt(*this);
}

void UEI_InteractorComponent::HandleInteractionPromptShowDelayElapsed()
{
	FEI_InteractorPromptPresenter::HandleInteractionPromptShowDelayElapsed(*this);
}

void UEI_InteractorComponent::PresentInteractionPrompt(UEI_InteractableComponent* Interactable)
{
	FEI_InteractorPromptPresenter::PresentInteractionPrompt(*this, Interactable);
}

void UEI_InteractorComponent::ConfigureInteractionPromptPresenter(UEI_InteractableComponent* Interactable)
{
	FEI_InteractorPromptPresenter::ConfigureInteractionPromptPresenter(*this, Interactable);
}

void UEI_InteractorComponent::UnbindInteractionPromptWidget(UEI_InteractableComponent* Interactable, UUserWidget* UserWidget)
{
	FEI_InteractorPromptPresenter::UnbindInteractionPromptWidget(Interactable, UserWidget);
}

void UEI_InteractorComponent::StartInteractionPromptFade(float TargetOpacity, float Duration)
{
	FEI_InteractorPromptPresenter::StartInteractionPromptFade(*this, TargetOpacity, Duration);
}

void UEI_InteractorComponent::UpdateInteractionPromptFade(float DeltaTime)
{
	FEI_InteractorPromptPresenter::UpdateInteractionPromptFade(*this, DeltaTime);
}

void UEI_InteractorComponent::ApplyInteractionPromptOpacity(float Opacity)
{
	FEI_InteractorPromptPresenter::ApplyInteractionPromptOpacity(*this, Opacity);
}

void UEI_InteractorComponent::FinalizeHiddenInteractionPrompt()
{
	FEI_InteractorPromptPresenter::FinalizeHiddenInteractionPrompt(*this);
}

float UEI_InteractorComponent::EvaluateInteractionPromptFade(float StartOpacity, float TargetOpacity, float Elapsed, float Duration)
{
	return FEI_InteractorPromptPresenter::EvaluateInteractionPromptFade(StartOpacity, TargetOpacity, Elapsed, Duration);
}

/*
 * Input & Local Runner Facade
 */

void UEI_InteractorComponent::TryInteract()
{
	UEI_InteractionKey* Key = IsValid(DefaultInteractionKey) ? DefaultInteractionKey.Get() : nullptr;
	InteractionInput(Key, true);
	InteractionInput(Key, false);
}

void UEI_InteractorComponent::TryBindInteractionInput()
{
	FEI_InteractorInputRouter::TryBindInteractionInput(*this);
}

void UEI_InteractorComponent::UnbindInteractionInput()
{
	FEI_InteractorInputRouter::UnbindInteractionInput(*this);
}

void UEI_InteractorComponent::HandleInputActionPressed(TWeakObjectPtr<const UInputAction> WeakAction)
{
	const UInputAction* Action = WeakAction.Get();
	if (!IsValid(Action)) return;
	UEI_InteractionKey* ResolvedKey = FEI_InteractorInputRouter::ResolveKeyForAction(*this, Action, true);
	InteractionInput(ResolvedKey, true);
}

void UEI_InteractorComponent::HandleInputActionReleased(TWeakObjectPtr<const UInputAction> WeakAction)
{
	const UInputAction* Action = WeakAction.Get();
	if (!IsValid(Action)) return;
	UEI_InteractionKey* ResolvedKey = FEI_InteractorInputRouter::ResolveKeyForAction(*this, Action, false);
	InteractionInput(ResolvedKey, false);
}

void UEI_InteractorComponent::HandleKeyInputPressed(UEI_InteractionKey* Key)
{
	InteractionInput(Key, true);
}

void UEI_InteractorComponent::HandleKeyInputReleased(UEI_InteractionKey* Key)
{
	InteractionInput(Key, false);
}

void UEI_InteractorComponent::HandleDefaultKeyInputPressed()
{
	HandleKeyInputPressed(IsValid(DefaultInteractionKey) ? DefaultInteractionKey.Get() : nullptr);
}

void UEI_InteractorComponent::HandleDefaultKeyInputReleased()
{
	HandleKeyInputReleased(IsValid(DefaultInteractionKey) ? DefaultInteractionKey.Get() : nullptr);
}

void UEI_InteractorComponent::InteractionInput(UEI_InteractionKey* Key, bool bPressed)
{
	FEI_InteractorLocalRunner::InteractionInput(*this, Key, bPressed);
}

void UEI_InteractorComponent::ResetInteractionInputState()
{
	FEI_InteractorLocalRunner::ResetInteractionInputState(*this);
}

void UEI_InteractorComponent::UpdateInteraction(float DeltaTime)
{
	FEI_InteractorLocalRunner::UpdateInteraction(*this, DeltaTime);
}

void UEI_InteractorComponent::HandleHoveringInteractableChanged(UEI_InteractableComponent* PreviousHoveringInteractable)
{
	FEI_InteractorLocalRunner::HandleHoveringInteractableChanged(*this, PreviousHoveringInteractable);
}

bool UEI_InteractorComponent::TryTriggerInteraction(
	UEI_InteractableComponent* Interactable,
	UEI_InteractionKey* Key,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	return FEI_InteractorLocalRunner::TryTriggerInteraction(*this, Interactable, Key, TriggerType, ActionOptionTag);
}

void UEI_InteractorComponent::Local_Interact(
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	FEI_InteractorLocalRunner::Local_Interact(*this, Interactable, TriggerType, ActionOptionTag);
}

void UEI_InteractorComponent::SetSelectedOptionIndex(int32 InIndex)
{
	FEI_InteractorLocalRunner::SetSelectedOptionIndex(*this, InIndex);
}

void UEI_InteractorComponent::CycleInteractionOption(bool bForward)
{
	FEI_InteractorLocalRunner::CycleInteractionOption(*this, bForward);
}

bool UEI_InteractorComponent::IsKeyMatching(const UEI_InteractionKey* InputKey, const UEI_InteractionKey* InteractableKey) const
{
	return FEI_InteractorInputRouter::IsKeyMatching(*this, InputKey, InteractableKey);
}

bool UEI_InteractorComponent::CanAutoInteractHeldKeyOnHover(const UEI_InteractionKey* Key, const UEI_InteractableComponent* Interactable) const
{
	return FEI_InteractorInputRouter::CanAutoInteractHeldKeyOnHover(*this, Key, Interactable);
}

/*
 * Network Request Wrappers & Server RPCs
 */

void UEI_InteractorComponent::RequestBeginInteractTarget(UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactable)) return;
	AActor* TargetActor = Interactable->GetOwner();
	UEI_InteractableComponent* CompToSend = Interactable->HasAnyFlags(RF_Transient) ? nullptr : Interactable;
	Server_BeginInteractTarget(TargetActor, CompToSend, ActiveHoldActionOptionTag);
}

void UEI_InteractorComponent::RequestCancelInteractTarget(UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Interactable)) return;
	AActor* TargetActor = Interactable->GetOwner();
	UEI_InteractableComponent* CompToSend = Interactable->HasAnyFlags(RF_Transient) ? nullptr : Interactable;
	Server_CancelInteractTarget(TargetActor, CompToSend, ActiveHoldActionOptionTag);
}

void UEI_InteractorComponent::RequestInteractTarget(
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	if (!IsValid(Interactable)) return;
	AActor* TargetActor = Interactable->GetOwner();
	UEI_InteractableComponent* CompToSend = Interactable->HasAnyFlags(RF_Transient) ? nullptr : Interactable;
	Server_InteractTarget(TargetActor, CompToSend, TriggerType, ActionOptionTag);
}

bool UEI_InteractorComponent::Interact_Validate(
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	return FEI_InteractorServerValidator::IsValidTriggerType(TriggerType);
}

void UEI_InteractorComponent::Interact_Implementation(
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	Server_InteractTarget_Implementation(Interactable ? Interactable->GetOwner() : nullptr, Interactable, TriggerType, ActionOptionTag);
}

bool UEI_InteractorComponent::Server_BeginInteract_Validate(UEI_InteractableComponent* Interactable)
{
	return true;
}

void UEI_InteractorComponent::Server_BeginInteract_Implementation(UEI_InteractableComponent* Interactable)
{
	Server_BeginInteractTarget_Implementation(Interactable ? Interactable->GetOwner() : nullptr, Interactable, ActiveHoldActionOptionTag);
}

bool UEI_InteractorComponent::Server_CancelInteract_Validate(UEI_InteractableComponent* Interactable)
{
	return true;
}

void UEI_InteractorComponent::Server_CancelInteract_Implementation(UEI_InteractableComponent* Interactable)
{
	Server_CancelInteractTarget_Implementation(Interactable ? Interactable->GetOwner() : nullptr, Interactable, ActiveHoldActionOptionTag);
}

bool UEI_InteractorComponent::Server_InteractTarget_Validate(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	return FEI_InteractorServerValidator::IsValidTriggerType(TriggerType);
}

void UEI_InteractorComponent::Server_InteractTarget_Implementation(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	FEI_InteractorServerValidator::Server_InteractTarget_Implementation(*this, TargetActor, Interactable, TriggerType, ActionOptionTag);
}

bool UEI_InteractorComponent::Server_BeginInteractTarget_Validate(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	return true;
}

void UEI_InteractorComponent::Server_BeginInteractTarget_Implementation(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	FEI_InteractorServerValidator::Server_BeginInteractTarget_Implementation(*this, TargetActor, Interactable, ActionOptionTag);
}

bool UEI_InteractorComponent::Server_CancelInteractTarget_Validate(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	return true;
}

void UEI_InteractorComponent::Server_CancelInteractTarget_Implementation(
	AActor* TargetActor,
	UEI_InteractableComponent* Interactable,
	FGameplayTag ActionOptionTag)
{
	FEI_InteractorServerValidator::Server_CancelInteractTarget_Implementation(*this, TargetActor, Interactable, ActionOptionTag);
}

bool UEI_InteractorComponent::Server_SyncInteractionProgress_Validate(
	UEI_InteractableComponent* Interactable,
	float NewInteractionTime)
{
	return FEI_InteractorServerValidator::ValidateSyncProgressParams(NewInteractionTime);
}

void UEI_InteractorComponent::Server_SyncInteractionProgress_Implementation(
	UEI_InteractableComponent* Interactable,
	float NewInteractionTime)
{
	FEI_InteractorServerValidator::Server_SyncInteractionProgress_Implementation(*this, Interactable, NewInteractionTime);
}

/*
 * Client Validation RPCs & Rollback
 */

void UEI_InteractorComponent::DispatchValidationResult(
	AActor* Target,
	UEI_InteractableComponent* Interactable,
	bool bAccepted,
	const FString& FailureReason)
{
	const APawn* PawnOwner = Cast<APawn>(GetOwner());
	const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
	const bool bHasNetConnection = (PawnOwner && PawnOwner->GetNetConnection() != nullptr) || (PC && PC->GetNetConnection() != nullptr);
	const bool bIsLocalPlayer = PC && (PC->GetLocalPlayer() != nullptr);

	if (!bHasNetConnection && !bIsLocalPlayer)
	{
		Client_OnInteractionValidationResult_Implementation(Target, Interactable, bAccepted, FailureReason);
	}
	else
	{
		Client_OnInteractionValidationResult(Target, Interactable, bAccepted, FailureReason);
	}
}

void UEI_InteractorComponent::DispatchOnInteractionValidated(UEI_InteractableComponent* Interactable, bool bSuccess)
{
	const APawn* PawnOwner = Cast<APawn>(GetOwner());
	const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
	const bool bHasNetConnection = (PawnOwner && PawnOwner->GetNetConnection() != nullptr) || (PC && PC->GetNetConnection() != nullptr);
	const bool bIsLocalPlayer = PC && (PC->GetLocalPlayer() != nullptr);

	if (!bHasNetConnection && !bIsLocalPlayer) Client_OnInteractionValidated_Implementation(Interactable, bSuccess);
	else Client_OnInteractionValidated(Interactable, bSuccess);
}

void UEI_InteractorComponent::DispatchInteractionValidated(AActor* Target, bool bAccepted, const FString& FailureReason)
{
	const APawn* PawnOwner = Cast<APawn>(GetOwner());
	const APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
	const bool bHasNetConnection = (PawnOwner && PawnOwner->GetNetConnection() != nullptr) || (PC && PC->GetNetConnection() != nullptr);
	const bool bIsLocalPlayer = PC && (PC->GetLocalPlayer() != nullptr);

	if (!bHasNetConnection && !bIsLocalPlayer) Client_InteractionValidated_Implementation(Target, bAccepted, FailureReason);
	else Client_InteractionValidated(Target, bAccepted, FailureReason);
}

void UEI_InteractorComponent::Client_OnInteractionValidationResult_Implementation(
	AActor* Target,
	UEI_InteractableComponent* Interactable,
	bool bAccepted,
	const FString& FailureReason)
{
	if (IsValid(Interactable)) OnInteractionValidated.Broadcast(Interactable, bAccepted);
	OnInteractionValidatedWithReason.Broadcast(Target, bAccepted, FailureReason);

	if (!bAccepted)
	{
		FEI_InteractorServerValidator::RollbackClientPredictedInteraction(*this, Target, Interactable, FailureReason);
	}
}

void UEI_InteractorComponent::Client_OnInteractionValidated_Implementation(UEI_InteractableComponent* Interactable, bool bSuccess)
{
	if (!IsValid(Interactable)) return;

	OnInteractionValidated.Broadcast(Interactable, bSuccess);
	if (!bSuccess)
	{
		FEI_InteractorServerValidator::RollbackClientPredictedInteraction(*this, Interactable->GetOwner(), Interactable, TEXT(""));
	}
}

void UEI_InteractorComponent::Client_InteractionValidated_Implementation(AActor* Target, bool bAccepted, const FString& FailureReason)
{
	OnInteractionValidatedWithReason.Broadcast(Target, bAccepted, FailureReason);
	if (!bAccepted)
	{
		FEI_InteractorServerValidator::RollbackClientPredictedInteraction(*this, Target, nullptr, FailureReason);
	}
}

/*
 * Setters / Getters / Debug
 */

void UEI_InteractorComponent::SetDetectionMode(EEI_DetectionMode NewDetectionMode)
{
	if (DetectionMode == NewDetectionMode) return;
	DetectionMode = NewDetectionMode;
	OnDetectionModeChanged.Broadcast(DetectionMode);
}

FTransform UEI_InteractorComponent::GetCurrentInteractionSyncTransform() const
{
	if (IsValid(HoveringInteractable)) return HoveringInteractable->GetInteractionSyncTransform();
	const AActor* OwnerActor = GetOwner();
	return IsValid(OwnerActor) ? OwnerActor->GetActorTransform() : FTransform::Identity;
}

#if ENABLE_DRAW_DEBUG
void UEI_InteractorComponent::DrawDetectionDebug() const
{
	if (IsInteractionPromptSuppressed()) return;
	if (!bShowDebugTraces && !UEI_InteractionSettings::GetActiveConfig().bForceShowDebugTraces) return;

	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!IsValid(Owner) || !IsValid(World)) return;

	if (IsValid(HoveringInteractable))
	{
		const FVector HoverLocation = HoveringInteractable->GetComponentLocation();
		DrawDebugSphere(World, HoverLocation, 20.f, 16, FColor::Green, false, -1.f, 0, 2.0f);
	}
}
#endif // ENABLE_DRAW_DEBUG

EDrawDebugTrace::Type UEI_InteractorComponent::GetDrawDebugType() const
{
	return (bShowDebugTraces || UEI_InteractionSettings::GetActiveConfig().bForceShowDebugTraces)
		? EDrawDebugTrace::ForDuration
		: EDrawDebugTrace::None;
}

float UEI_InteractorComponent::GetInteractionPromptShowDelay() const
{
	return InteractionPromptShowDelay * FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().PromptFadeDurationScale);
}
