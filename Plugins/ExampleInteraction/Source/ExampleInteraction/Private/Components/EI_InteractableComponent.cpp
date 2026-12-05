// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/EI_InteractableComponent.h"

#include "ExampleInteraction.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "Ports/EI_InteractionIndicatorInterface.h"
#include "Settings/EI_InteractionSettings.h"
#include "Components/EI_InteractorComponent.h"
#include "Blueprint/UserWidget.h"
#include "Data/EI_InteractionKey.h"
#include "InputAction.h"
#include "GameplayTagAssetInterface.h"
#include "UI/EI_PromptUserWidget.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"

#define LOCTEXT_NAMESPACE "ExampleInteraction"

namespace
{
	bool IsLocationWithinHalfAngleCone(const FVector& Origin, const FVector& Forward, const FVector& TargetLocation, float HalfAngleDegrees)
	{
		if (HalfAngleDegrees >= 180.f - KINDA_SMALL_NUMBER) return true;

		FVector ToTarget = TargetLocation - Origin;
		ToTarget.Z = 0.f;
		if (ToTarget.IsNearlyZero()) return true;

		const float MinAllowedCos = FMath::Cos(FMath::DegreesToRadians(HalfAngleDegrees));
		const FVector Forward2D = Forward.GetSafeNormal2D();
		if (Forward2D.IsNearlyZero())
		{
			const FVector ToTarget3D = (TargetLocation - Origin).GetSafeNormal();
			if (ToTarget3D.IsNearlyZero()) return true;
			return FVector::DotProduct(Forward.GetSafeNormal(), ToTarget3D) >= MinAllowedCos;
		}
		return FVector::DotProduct(Forward2D, ToTarget.GetSafeNormal()) >= MinAllowedCos;
	}

	bool IsInteractorLocallyControlled(const UEI_InteractorComponent* Interactor)
	{
		if (!IsValid(Interactor)) return false;
		const AActor* InteractorOwner = Interactor->GetOwner();
		if (!IsValid(InteractorOwner)) return false;
		if (const APawn* Pawn = Cast<APawn>(InteractorOwner)) return Pawn->IsLocallyControlled();
		if (const APlayerController* PC = Cast<APlayerController>(InteractorOwner)) return PC->IsLocalController();
		return false;
	}

	bool IsQTESuccessTrigger(EEI_InteractionTriggerType TriggerType)
	{
		return TriggerType == EEI_InteractionTriggerType::EITT_TimedSuccess ||
			TriggerType == EEI_InteractionTriggerType::EITT_TimedSweetSpot ||
			TriggerType == EEI_InteractionTriggerType::EITT_MashSuccess;
	}

	void PruneStaleInteractors(TSet<TWeakObjectPtr<UEI_InteractorComponent>>& InteractorSet)
	{
		for (auto It = InteractorSet.CreateIterator(); It; ++It)
		{
			if (!It->IsValid() || !IsValid(It->Get()->GetOwner())) It.RemoveCurrent();
		}
	}
}

const FEI_InteractableData& UEI_InteractableComponent::GetInteractableData() const
{
	return InteractableData;
}

UEI_InteractableComponent::UEI_InteractableComponent()
{
	// Set component to be replicated by default, avoiding confusion in the BP part
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 3A 工业级轻量化设置：默认 Screen 空间保证准星与提示文字清晰锐利无残影
	WidgetSpace = EWidgetSpace::Screen;
	bDrawAtDesiredSize = true;
	Pivot = FVector2D(0.5f, 1.f);
	bTwoSided = true;
}

void UEI_InteractableComponent::OnRegister()
{
	Super::OnRegister();

	const UWorld* World = GetWorld();
	if (!IsValid(World) || !World->IsGameWorld()) return;

	CacheInteractionPromptWidgetClass(false);
}

void UEI_InteractableComponent::OnUnregister()
{
	ReleasePreloadStreamableHandle();
	Super::OnUnregister();
}

void UEI_InteractableComponent::BeginPlay()
{
	Super::BeginPlay();
	PreloadAssetsAsync();
	CacheInteractionPromptWidgetClass(false);
	CacheInteractionKey(false);

	// 保持本地视觉开关与权威激活态正交，禁用门控统一由 bInteractionActive 负责
	bLocalVisualActive = true;
	bLocalPromptSuppressed = false;
	if (AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->HasAuthority())
		{
			bInteractionActive = bStartWithInteractionActive;
			NotifyReplicatedStateChanged();
		}
	}

	AttachToInteractionWidgetSocket();
}

void UEI_InteractableComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopAnimationScrubbing(0.25f, nullptr);
	StopLoopInteractionMontage(0.25f);
	bActiveLoopMontageTriggered = false;
	UnregisterNotifyQTE();
	ActiveNotifyQTEParams = FEI_RuntimeQTEParams();
	CancelAllPhaseTimers();
	ReleasePreloadStreamableHandle();

	if (OccupyingInteractor.IsValid()) OccupyingInteractor->UnregisterReservedInteractable(this);
	OccupyingInteractor.Reset();
	bIsExclusivelyOccupied = false;
	bHasPersistedCommitOccupancy = false;
	ActiveOverlappingInteractors.Reset();
	ActiveHoveringInteractors.Reset();
	CurrentOverlappingInteractor.Reset();
	CurrentHoveringInteractor.Reset();

	Super::EndPlay(EndPlayReason);
}

void UEI_InteractableComponent::BeginDestroy()
{
	ReleasePreloadStreamableHandle();
	Super::BeginDestroy();
}

void UEI_InteractableComponent::ReleasePreloadStreamableHandle()
{
	if (PreloadStreamableHandle.IsValid())
	{
		PreloadStreamableHandle->CancelHandle();
		PreloadStreamableHandle.Reset();
	}
	LastPreloadedSoftAssetPaths.Reset();
}

void UEI_InteractableComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bHasPendingScrubTarget)
	{
		SmoothedScrubPercentage = FMath::FInterpTo(SmoothedScrubPercentage, TargetScrubPercentage, DeltaTime, 15.0f);
		if (FMath::IsNearlyEqual(SmoothedScrubPercentage, TargetScrubPercentage, 0.001f))
		{
			SmoothedScrubPercentage = TargetScrubPercentage;
			bHasPendingScrubTarget = false;
			SetComponentTickEnabled(false);
		}
		ApplyAnimationScrubbing(SmoothedScrubPercentage, OccupyingInteractor.Get());
	}
	else
	{
		SetComponentTickEnabled(false);
	}
}

void UEI_InteractableComponent::GetEffectiveInteractionDetails(EEI_InteractionType& OutType, float& OutDuration, float& OutDecayRate) const
{
	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (bIsNotifyDrivenQTE)
	{
		OutType = ActiveNotifyQTEParams.InteractionType;
		OutDuration = FMath::Max(0.f, ActiveNotifyQTEParams.TotalDuration);
		OutDecayRate = InteractableData.DecayRate * FMath::Max(0.f, Config.GlobalDecayRateScale);
		return;
	}

	OutType = InteractableData.InteractionType;
	OutDuration = FMath::Max(0.f, InteractableData.InteractionDuration);
	OutDecayRate = InteractableData.DecayRate;
	if (Config.bEnableMultiActionOptions && ActiveInteractionOptionTag.IsValid())
	{
		if (const FEI_InteractionOption* Opt = InteractableData.FindOptionByTag(ActiveInteractionOptionTag))
		{
			OutType = Opt->InteractionType;
			if (Opt->InteractionDuration > 0.f) OutDuration = Opt->InteractionDuration;
		}
	}
	OutDuration *= FMath::Max(0.05f, Config.GlobalDurationScale);
	OutDecayRate *= FMath::Max(0.f, Config.GlobalDecayRateScale);
}

EEI_InteractionType UEI_InteractableComponent::GetInteractionType() const
{
	EEI_InteractionType EffectiveType = InteractableData.InteractionType;
	float EffectiveDuration = 0.f;
	float EffectiveDecayRate = 0.f;
	GetEffectiveInteractionDetails(EffectiveType, EffectiveDuration, EffectiveDecayRate);
	return EffectiveType;
}

float UEI_InteractableComponent::GetInteractionDuration() const
{
	EEI_InteractionType EffectiveType = InteractableData.InteractionType;
	float EffectiveDuration = 0.f;
	float EffectiveDecayRate = 0.f;
	GetEffectiveInteractionDetails(EffectiveType, EffectiveDuration, EffectiveDecayRate);
	return EffectiveDuration;
}

void UEI_InteractableComponent::GetTimedWindowBounds(float& OutWindowStart, float& OutWindowEnd, float& OutSweetSpotStart, float& OutSweetSpotEnd) const
{
	if (bIsNotifyDrivenQTE)
	{
		OutWindowStart = ActiveNotifyQTEParams.TimedWindowStart;
		OutWindowEnd = ActiveNotifyQTEParams.TimedWindowEnd;
		OutSweetSpotStart = ActiveNotifyQTEParams.TimedSweetSpotStart;
		OutSweetSpotEnd = ActiveNotifyQTEParams.TimedSweetSpotEnd;
		return;
	}

	OutWindowStart = InteractableData.TimedWindowStart;
	OutWindowEnd = InteractableData.TimedWindowEnd;
	OutSweetSpotStart = InteractableData.TimedSweetSpotStart;
	OutSweetSpotEnd = InteractableData.TimedSweetSpotEnd;
}

FText UEI_InteractableComponent::GetEffectiveDisplayText() const
{
	if (bIsNotifyDrivenQTE && !ActiveNotifyQTEParams.OverridePromptText.IsEmpty()) return ActiveNotifyQTEParams.OverridePromptText;

	if (UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions && ActiveInteractionOptionTag.IsValid())
	{
		if (const FEI_InteractionOption* Opt = InteractableData.FindOptionByTag(ActiveInteractionOptionTag))
		{
			if (!Opt->DisplayText.IsEmpty()) return Opt->DisplayText;
		}
	}
	return InteractableData.DisplayText;
}

FEI_InteractableData UEI_InteractableComponent::GetEffectiveInteractableData() const
{
	FEI_InteractableData EffectiveData = InteractableData;
	if (bIsNotifyDrivenQTE)
	{
		EffectiveData.InteractionType = ActiveNotifyQTEParams.InteractionType;
		EffectiveData.InteractionDuration = FMath::Max(0.f, ActiveNotifyQTEParams.TotalDuration);
		EffectiveData.TimedWindowStart = ActiveNotifyQTEParams.TimedWindowStart;
		EffectiveData.TimedWindowEnd = ActiveNotifyQTEParams.TimedWindowEnd;
		EffectiveData.TimedSweetSpotStart = ActiveNotifyQTEParams.TimedSweetSpotStart;
		EffectiveData.TimedSweetSpotEnd = ActiveNotifyQTEParams.TimedSweetSpotEnd;
		if (IsValid(ActiveNotifyQTEParams.OverrideKey)) EffectiveData.InteractionKey = ActiveNotifyQTEParams.OverrideKey;
		if (!ActiveNotifyQTEParams.OverridePromptText.IsEmpty()) EffectiveData.DisplayText = ActiveNotifyQTEParams.OverridePromptText;
		EffectiveData.AligningPhaseDuration = 0.f;
		EffectiveData.StartingPhaseDuration = 0.f;
	}
	return EffectiveData;
}

float UEI_InteractableComponent::GetEffectivePressInteractionThreshold(float EffectiveDuration) const
{
	if (EffectiveDuration <= KINDA_SMALL_NUMBER) return 0.f;
	const float Scale = bIsNotifyDrivenQTE ? 1.f : FMath::Max(0.05f, UEI_InteractionSettings::GetActiveConfig().GlobalDurationScale);
	const float ScaledThreshold = FMath::Max(0.f, InteractableData.PressInteractionThreshold) * Scale;
	return FMath::Clamp(ScaledThreshold, 0.f, FMath::Max(0.f, EffectiveDuration - KINDA_SMALL_NUMBER));
}

void UEI_InteractableComponent::NotifyReplicatedStateChanged()
{
	if (AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->HasAuthority()) OwnerActor->FlushNetDormancy();
	}
}

void UEI_InteractableComponent::CancelAllPhaseTimers()
{
	if (UWorld* World = GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		TimerManager.ClearTimer(CooldownTimerHandle);
		TimerManager.ClearTimer(CompletionTimerHandle);
		TimerManager.ClearTimer(AbortTimerHandle);
		TimerManager.ClearTimer(AligningTimerHandle);
		TimerManager.ClearTimer(StartingTimerHandle);
		TimerManager.ClearTimer(ServerProgressTimerHandle);
		TimerManager.ClearTimer(LocalPredictedAbortTimerHandle);
	}
	LastServerProgressUpdateTimeSeconds = -1.0;
}

void UEI_InteractableComponent::ResetInteractionProgressInternal(UEI_InteractorComponent* ScrubInteractor)
{
	CurrentInteractionTime = 0.f;
	StopAnimationScrubbing(0.25f, ScrubInteractor);
	UpdateReplicatedInteractionPercentage(0.f, true);
	OnInteractionPercentageUpdated.Broadcast(0.f, this);
}

void UEI_InteractableComponent::UpdateReplicatedInteractionPercentage(float Percent, bool bForceFlush)
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()) return;

	const uint8 Quantized = static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Percent, 0.f, 1.f) * 255.f));
	if (Quantized == ReplicatedInteractionPercentage) return;

	const bool bIsBoundary = (Quantized == 0 || Quantized == 255 || ReplicatedInteractionPercentage == 0);
	const int32 ByteDelta = FMath::Abs(static_cast<int32>(Quantized) - static_cast<int32>(ReplicatedInteractionPercentage));
	if (!bForceFlush && !bIsBoundary && ByteDelta < 4) return;

	ReplicatedInteractionPercentage = Quantized;
	OwnerActor->FlushNetDormancy();
}

double UEI_InteractableComponent::GetCurrentServerWorldTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World)) return 0.0;
	if (const AGameStateBase* GameState = World->GetGameState()) return GameState->GetServerWorldTimeSeconds();
	return World->GetTimeSeconds();
}

bool UEI_InteractableComponent::IsLocallyActivelyHoldingThis() const
{
	if (IsInteractorLocallyControlled(OccupyingInteractor.Get())) return true;
	if (CurrentHoveringInteractor.IsValid() && IsInteractorLocallyControlled(CurrentHoveringInteractor.Get()) && CurrentHoveringInteractor->IsActiveHoldTarget(this)) return true;

	for (const TWeakObjectPtr<UEI_InteractorComponent>& WeakInteractor : ActiveHoveringInteractors)
	{
		if (WeakInteractor.IsValid() && IsInteractorLocallyControlled(WeakInteractor.Get()) && WeakInteractor->IsActiveHoldTarget(this)) return true;
	}

	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* PC = It->Get();
			if (!IsValid(PC) || !PC->IsLocalController()) continue;
			if (const UEI_InteractorComponent* PCInteractor = PC->FindComponentByClass<UEI_InteractorComponent>())
			{
				if (PCInteractor->IsActiveHoldTarget(this)) return true;
			}
			if (const APawn* Pawn = PC->GetPawn())
			{
				if (const UEI_InteractorComponent* PawnInteractor = Pawn->FindComponentByClass<UEI_InteractorComponent>())
				{
					if (PawnInteractor->IsActiveHoldTarget(this)) return true;
				}
			}
		}
	}
	return false;
}

// Set values to replicate
void UEI_InteractableComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UEI_InteractableComponent, InteractableData);
	DOREPLIFETIME(UEI_InteractableComponent, bInteractionActive);
	DOREPLIFETIME(UEI_InteractableComponent, OccupyingInteractor);
	DOREPLIFETIME(UEI_InteractableComponent, bIsExclusivelyOccupied);
	DOREPLIFETIME(UEI_InteractableComponent, bHasPersistedCommitOccupancy);
	DOREPLIFETIME(UEI_InteractableComponent, CurrentPhase);
	DOREPLIFETIME(UEI_InteractableComponent, ServerCooldownEndTime);
	DOREPLIFETIME(UEI_InteractableComponent, ReplicatedInteractionPercentage);

	DOREPLIFETIME(UEI_InteractableComponent, InteractionPriority);
	DOREPLIFETIME(UEI_InteractableComponent, MaxInteractionAngle);
	DOREPLIFETIME(UEI_InteractableComponent, MaxPromptVisibleAngle);
	DOREPLIFETIME(UEI_InteractableComponent, bShowPromptWhenLocked);
	DOREPLIFETIME(UEI_InteractableComponent, bAllowConcurrentInteractors);
	DOREPLIFETIME(UEI_InteractableComponent, bPersistOccupancyAfterCommit);
	DOREPLIFETIME(UEI_InteractableComponent, WidgetSpace);
}

/*	
 * Behaviour
 */

void UEI_InteractableComponent::RefreshInteractableData()
{
	if (!IsValid(this)) return;
	if (GetNetMode() == NM_DedicatedServer) return;
	
	// The local Interactor's shared widget listens to this component's data event.
	OnUpdateWidgetInfo.Broadcast(this);
}

void UEI_InteractableComponent::CacheInteractionPromptWidgetClass(bool bAllowSynchronousFallback) const
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		InteractionPromptWidgetClass = nullptr;
		return;
	}

	InteractionPromptWidgetClass = nullptr;

	if (InteractableData.OverrideWidgetClass.IsValid()) InteractionPromptWidgetClass = InteractableData.OverrideWidgetClass.Get();
	else if (bAllowSynchronousFallback && !InteractableData.OverrideWidgetClass.IsNull()) InteractionPromptWidgetClass = InteractableData.OverrideWidgetClass.LoadSynchronous();

	if (!InteractionPromptWidgetClass && WidgetClass) InteractionPromptWidgetClass = WidgetClass;

	if (!InteractionPromptWidgetClass)
	{
		if (bAllowSynchronousFallback)
		{
			if (const UEI_InteractionSettings* Settings = GetDefault<UEI_InteractionSettings>()) InteractionPromptWidgetClass = Settings->LoadDefaultPromptWidgetClass();
		}
		else
		{
			const FEI_FeatureConfig& ActiveConfig = UEI_InteractionSettings::GetActiveConfig();
			if (ActiveConfig.DefaultPromptWidgetClass.IsValid()) InteractionPromptWidgetClass = ActiveConfig.DefaultPromptWidgetClass.Get();
			else if (const UEI_InteractionSettings* Settings = GetDefault<UEI_InteractionSettings>())
			{
				if (Settings->DefaultPromptWidgetClass.IsValid()) InteractionPromptWidgetClass = Settings->DefaultPromptWidgetClass.Get();
			}
		}
	}
}

void UEI_InteractableComponent::SetWidgetClass(TSubclassOf<UUserWidget> InWidgetClass)
{
	if (WidgetClass == InWidgetClass) return;
	WidgetClass = InWidgetClass;
	CacheInteractionPromptWidgetClass(false);
	RefreshInteractableData();
}

void UEI_InteractableComponent::CacheInteractionKey(bool bAllowSynchronousFallback) const
{
	if (InteractableData.HasKeyOverride())
	{
		if (!CachedInteractionKey || CachedInteractionKey->GetOuter() != this)
		{
			CachedInteractionKey = NewObject<UEI_InteractionKey>(const_cast<UEI_InteractableComponent*>(this));
		}

		if (!InteractableData.InteractionKey.IsNull())
		{
			if (InteractableData.InteractionKey.IsValid()) CachedInteractionKey->InputAction = InteractableData.InteractionKey.Get()->GetInputAction();
			else if (bAllowSynchronousFallback)
			{
				if (UEI_InteractionKey* LoadedKey = InteractableData.InteractionKey.LoadSynchronous()) CachedInteractionKey->InputAction = LoadedKey->GetInputAction();
			}
			else
			{
				// 软引用按键尚在异步流加载期间，保持覆盖键不误落回全局默认键
				CachedInteractionKey->InputAction = nullptr;
			}
		}
		else if (bAllowSynchronousFallback)
		{
			if (const UEI_InteractionSettings* Settings = GetDefault<UEI_InteractionSettings>())
			{
				if (UEI_InteractionKey* DefaultKey = Settings->LoadDefaultInteractionKey()) CachedInteractionKey->InputAction = DefaultKey->GetInputAction();
			}
		}
		else
		{
			const FEI_FeatureConfig& ActiveConfig = UEI_InteractionSettings::GetActiveConfig();
			UEI_InteractionKey* DefaultKey = ActiveConfig.DefaultInteractionKey.Get();
			if (!DefaultKey)
			{
				if (const UEI_InteractionSettings* Settings = GetDefault<UEI_InteractionSettings>()) DefaultKey = Settings->DefaultInteractionKey.Get();
			}
			CachedInteractionKey->InputAction = IsValid(DefaultKey) ? DefaultKey->GetInputAction() : nullptr;
		}

		CachedInteractionKey->bAutoInteractNewTargetsWhileHeld = InteractableData.GetKeyAutoChain();
		CachedInteractionKey->bRepeatWhileHeld = InteractableData.GetKeyRepeat();
		CachedInteractionKey->bConsumeInputAfterInteraction = InteractableData.GetKeyConsume();
		return;
	}

	if (InteractableData.InteractionKey.IsNull()) CachedInteractionKey = nullptr;
	else if (InteractableData.InteractionKey.IsValid()) CachedInteractionKey = InteractableData.InteractionKey.Get();
	else if (bAllowSynchronousFallback) CachedInteractionKey = InteractableData.InteractionKey.LoadSynchronous();
	else CachedInteractionKey = nullptr;

	if (bAllowSynchronousFallback && UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions)
	{
		for (const FEI_InteractionOption& Opt : InteractableData.InteractionOptions)
		{
			if (!Opt.InteractionKey.IsNull() && !Opt.InteractionKey.IsValid()) Opt.InteractionKey.LoadSynchronous();
		}
	}
}

UEI_InteractionKey* UEI_InteractableComponent::GetResolvedInteractionKey() const
{
	if (bIsNotifyDrivenQTE && IsValid(ActiveNotifyQTEParams.OverrideKey)) return ActiveNotifyQTEParams.OverrideKey;

	if (UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions && ActiveInteractionOptionTag.IsValid())
	{
		if (const FEI_InteractionOption* Opt = InteractableData.FindOptionByTag(ActiveInteractionOptionTag))
		{
			if (Opt->InteractionKey.IsValid()) return Opt->InteractionKey.Get();
		}
	}
	if (IsValid(CachedInteractionKey)) return CachedInteractionKey;
	if (InteractableData.InteractionKey.IsValid()) return InteractableData.InteractionKey.Get();
	return nullptr;
}

void UEI_InteractableComponent::InitializeInteractionPromptWidget(UUserWidget* UserWidget, UEI_InteractorComponent* Interactor)
{
	if (!IsValid(UserWidget)) return;

	if (IsValid(Interactor)) CurrentHoveringInteractor = Interactor;

	// 通过 IEI_InteractionIndicatorInterface 定向初始化与单次刷新，严禁重播公共 OnOverlapUpdated/OnHoverUpdated 委托
	if (UserWidget->Implements<UEI_InteractionIndicatorInterface>())
	{
		IEI_InteractionIndicatorInterface::Execute_InitializeReferences(UserWidget, this);
	}

	RefreshIndicatorInterfaceState(UserWidget);
}

void UEI_InteractableComponent::RefreshIndicatorInterfaceState(UUserWidget* UserWidget) const
{
	if (!IsValid(UserWidget) || !UserWidget->Implements<UEI_InteractionIndicatorInterface>()) return;

	const FEI_InteractionQueryResult QRes = QueryCanInteract(CurrentHoveringInteractor.IsValid() ? CurrentHoveringInteractor.Get() : nullptr);
	IEI_InteractionIndicatorInterface::Execute_UpdateLockState(UserWidget, !QRes.bCanInteract, QRes.DenyReasonText);

	if (GetInteractionType() == EEI_InteractionType::EIT_TimedWindow)
	{
		float WindowStart = 0.f;
		float WindowEnd = 0.f;
		float SweetSpotStart = 0.f;
		float SweetSpotEnd = 0.f;
		GetTimedWindowBounds(WindowStart, WindowEnd, SweetSpotStart, SweetSpotEnd);
		IEI_InteractionIndicatorInterface::Execute_UpdateTimedWindowParameters(
			UserWidget,
			WindowStart,
			WindowEnd,
			SweetSpotStart,
			SweetSpotEnd
		);
	}

	if (UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions && InteractableData.InteractionOptions.Num() > 0)
	{
		IEI_InteractionIndicatorInterface::Execute_UpdateInteractionOptions(UserWidget, InteractableData.InteractionOptions);
	}
}

void UEI_InteractableComponent::RefreshInteractionPromptWidget(UUserWidget* UserWidget) const
{
	if (!IsValid(UserWidget)) return;

	ApplyInteractionModeToWidget(UserWidget);
	RefreshKeyPanelWidget(UserWidget);
	RefreshIndicatorInterfaceState(UserWidget);

	if (UEI_PromptUserWidget* PromptWidget = Cast<UEI_PromptUserWidget>(UserWidget))
	{
		PromptWidget->RefreshTextDisplay(const_cast<UEI_InteractableComponent*>(this));
	}
}

void UEI_InteractableComponent::ApplyInteractionModeToWidget(UUserWidget* UserWidget) const
{
	if (!IsValid(UserWidget)) return;

	if (UEI_PromptUserWidget* PromptWidget = Cast<UEI_PromptUserWidget>(UserWidget))
	{
		PromptWidget->SetInteractionMode(GetInteractionType());
	}
}

void UEI_InteractableComponent::RefreshKeyPanelWidget(UUserWidget* UserWidget) const
{
	if (!IsValid(UserWidget)) return;

	if (UEI_PromptUserWidget* PromptWidget = Cast<UEI_PromptUserWidget>(UserWidget))
	{
		PromptWidget->RefreshKeyDisplay(const_cast<UEI_InteractableComponent*>(this));
	}
}

void UEI_InteractableComponent::AttachToInteractionWidgetSocket()
{
	if (!bAutoAttachToInteractionWidgetSocket || InteractionWidgetSocketName.IsNone()) return;

	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return;

	TInlineComponentArray<USceneComponent*> SceneComponents(OwnerActor);
	for (USceneComponent* SceneComponent : SceneComponents)
	{
		if (!IsValid(SceneComponent) || SceneComponent == this) continue;
		if (!SceneComponent->DoesSocketExist(InteractionWidgetSocketName)) continue;

		AttachToComponent(SceneComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale, InteractionWidgetSocketName);
		return;
	}
}

void UEI_InteractableComponent::UpdateOverlap(const bool bIsOverlapping, UEI_InteractorComponent* OverlappingInteractorComponent)
{
	if (!IsValid(OverlappingInteractorComponent) || !IsValid(OverlappingInteractorComponent->GetOwner())) return;

	PruneStaleInteractors(ActiveOverlappingInteractors);
	if (bIsOverlapping)
	{
		ActiveOverlappingInteractors.Add(OverlappingInteractorComponent);
		CurrentOverlappingInteractor = OverlappingInteractorComponent;
	}
	else
	{
		ActiveOverlappingInteractors.Remove(OverlappingInteractorComponent);
		if (CurrentOverlappingInteractor == OverlappingInteractorComponent)
		{
			CurrentOverlappingInteractor.Reset();
			for (const TWeakObjectPtr<UEI_InteractorComponent>& Remaining : ActiveOverlappingInteractors)
			{
				if (Remaining.IsValid())
				{
					CurrentOverlappingInteractor = Remaining;
					break;
				}
			}
		}
	}

	bIsBeingOverlapped = ActiveOverlappingInteractors.Num() > 0;
	if (bIsOverlapping) OnUpdateWidgetInfo.Broadcast(this);
	OnOverlapUpdated.Broadcast(bIsOverlapping, OverlappingInteractorComponent, this);
}

void UEI_InteractableComponent::UpdateHover(const bool bIsHovering, UEI_InteractorComponent* HoveringInteractorComponent)
{
	if (!IsValid(HoveringInteractorComponent) || !IsValid(HoveringInteractorComponent->GetOwner())) return;

	PruneStaleInteractors(ActiveHoveringInteractors);
	if (bIsHovering)
	{
		ActiveHoveringInteractors.Add(HoveringInteractorComponent);
		CurrentHoveringInteractor = HoveringInteractorComponent;
	}
	else
	{
		ActiveHoveringInteractors.Remove(HoveringInteractorComponent);
		if (CurrentHoveringInteractor == HoveringInteractorComponent)
		{
			CurrentHoveringInteractor.Reset();
			for (const TWeakObjectPtr<UEI_InteractorComponent>& Remaining : ActiveHoveringInteractors)
			{
				if (Remaining.IsValid())
				{
					CurrentHoveringInteractor = Remaining;
					break;
				}
			}
		}
	}

	bIsBeingHovered = ActiveHoveringInteractors.Num() > 0;
	if (bIsHovering) OnUpdateWidgetInfo.Broadcast(this);

	if (!bIsHovering && !IsOccupiedByOther(HoveringInteractorComponent))
	{
		StopAnimationScrubbing(0.25f, HoveringInteractorComponent);
	}

	OnHoverUpdated.Broadcast(bIsHovering, HoveringInteractorComponent, this);
}

// Used for replication
void UEI_InteractableComponent::OnReplicated_InteractableData()
{
	PreloadAssetsAsync();
	CacheInteractionPromptWidgetClass(false);
	CacheInteractionKey(false);
	RefreshInteractableData();
}

void UEI_InteractableComponent::OnRep_ReplicatedInteractionPercentage()
{
	const AActor* OwnerActor = GetOwner();
	if (IsValid(OwnerActor) && OwnerActor->HasAuthority()) return;
	if (IsLocallyActivelyHoldingThis()) return;

	const float Percent = static_cast<float>(ReplicatedInteractionPercentage) / 255.f;
	EEI_InteractionType Type = EEI_InteractionType::EIT_Hold;
	float Duration = 0.f;
	float DecayRate = 0.f;
	GetEffectiveInteractionDetails(Type, Duration, DecayRate);

	if (Type == EEI_InteractionType::EIT_PressAndHold)
	{
		if (Percent <= 0.f)
		{
			CurrentInteractionTime = 0.f;
		}
		else
		{
			const float EffectiveThreshold = GetEffectivePressInteractionThreshold(Duration);
			const float EffectiveTotalTime = FMath::Max(KINDA_SMALL_NUMBER, Duration - EffectiveThreshold);
			CurrentInteractionTime = EffectiveThreshold + Percent * EffectiveTotalTime;
		}
	}
	else
	{
		CurrentInteractionTime = Percent * Duration;
	}

	OnInteractionPercentageUpdated.Broadcast(Percent, this);

	if (Percent <= 0.f)
	{
		StopAnimationScrubbing(0.25f, OccupyingInteractor.Get());
	}
	else
	{
		UpdateAnimationScrubbing(Percent, OccupyingInteractor.Get());
	}
}

/*
 * Interaction
 */

void UEI_InteractableComponent::Interact(
	UEI_InteractorComponent* Interactor,
	bool bIsLocal,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	const bool bIsFailure = (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail ||
		TriggerType == EEI_InteractionTriggerType::EITT_MashFail);

	if (bIsFailure)
	{
		const bool bUseAbortDelay = UEI_InteractionSettings::GetActiveConfig().bEnablePhaseLifecycleDelays && InteractableData.AbortPhaseDuration > 0.f;
		if (IsValid(Interactor)) ReleaseReservation(Interactor);
		else if (OccupyingInteractor.IsValid()) ReleaseReservation(OccupyingInteractor.Get());
		ResetInteractionProgressInternal(Interactor);
		SetCurrentPhase(bUseAbortDelay ? EEI_InteractionPhase::Aborting : EEI_InteractionPhase::Idle);
		OnInteractWithTrigger.Broadcast(Interactor, this, bIsLocal, TriggerType, ActionOptionTag);
		OnInteractWithTriggerNative.Broadcast(Interactor, this, bIsLocal, TriggerType, ActionOptionTag);
		OnInteractionFailed.Broadcast(Interactor, this, TriggerType);

		if (bUseAbortDelay)
		{
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(
					AbortTimerHandle,
					FTimerDelegate::CreateWeakLambda(this, [this]()
					{
						if (bInteractionActive && CurrentPhase == EEI_InteractionPhase::Aborting) SetCurrentPhase(EEI_InteractionPhase::Idle);
					}),
					InteractableData.AbortPhaseDuration,
					false);
			}
		}
		return;
	}

	if (bIsNotifyDrivenQTE && IsQTESuccessTrigger(TriggerType))
	{
		bNotifyQTECompleted = true;
		TryJumpNotifyQTESuccessSection();
	}

	if (const AActor* AuthOwner = GetOwner(); IsValid(AuthOwner) && AuthOwner->HasAuthority() &&
		!InteractableData.bEnableAnimationScrubbing &&
		InteractableData.MontagePlayMode == EEI_MontagePlayMode::OnPressOrComplete &&
		InteractableData.InteractorMontage.ToSoftObjectPath().IsValid())
	{
		AActor* InteractorOwner = IsValid(Interactor) ? Interactor->GetOwner() : nullptr;
		if (IsValid(InteractorOwner))
		{
			TriggerOneShotInteractionMontage(
				InteractorOwner,
				InteractableData.InteractorMontage,
				InteractableData.InteractorMontageSection,
				InteractableData.InteractorMontagePlayRate);
		}
	}

	OnInteract.Broadcast(Interactor, this, bIsLocal);
	OnInteractWithTrigger.Broadcast(Interactor, this, bIsLocal, TriggerType, ActionOptionTag);
	OnInteractWithTriggerNative.Broadcast(Interactor, this, bIsLocal, TriggerType, ActionOptionTag);

	// 3A 工业级架构：打通与 Owner Actor 的 IEI_InteractableInterface 联动
	if (AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
		{
			IEI_InteractableInterface::EI_TryExecuteInteraction(OwnerActor, Interactor, bIsLocal, TriggerType);
		}
	}
}

void UEI_InteractableComponent::PredictInteract(
	UEI_InteractorComponent* Interactor,
	EEI_InteractionTriggerType TriggerType,
	FGameplayTag ActionOptionTag)
{
	const bool bIsFailure = (TriggerType == EEI_InteractionTriggerType::EITT_TimedFail ||
		TriggerType == EEI_InteractionTriggerType::EITT_MashFail);

	if (bIsFailure)
	{
		const bool bUseAbortDelay = UEI_InteractionSettings::GetActiveConfig().bEnablePhaseLifecycleDelays && InteractableData.AbortPhaseDuration > 0.f;
		ResetInteractionProgressInternal(Interactor);
		SetLocalPredictedPhase(bUseAbortDelay ? EEI_InteractionPhase::Aborting : EEI_InteractionPhase::Idle);
		OnPredictedInteractWithTrigger.Broadcast(Interactor, this, true, TriggerType, ActionOptionTag);

		// 权威端将由紧随其后的 Interact() 权威广播 OnInteractionFailed，避免 Standalone/ListenServer 双播
		const AActor* OwnerActor = GetOwner();
		if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority())
		{
			OnInteractionFailed.Broadcast(Interactor, this, TriggerType);
		}

		if (bUseAbortDelay)
		{
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().SetTimer(
					LocalPredictedAbortTimerHandle,
					FTimerDelegate::CreateWeakLambda(this, [this]()
					{
						if (bHasLocalPredictedPhase && LocalPredictedPhase == EEI_InteractionPhase::Aborting) ClearLocalPredictedPhase();
					}),
					InteractableData.AbortPhaseDuration,
					false);
			}
		}
		return;
	}

	SetLocalPredictedPhase(EEI_InteractionPhase::Completing);

	if (bIsNotifyDrivenQTE && IsQTESuccessTrigger(TriggerType))
	{
		bNotifyQTECompleted = true;
		TryJumpNotifyQTESuccessSection();
	}

	OnPredictedInteract.Broadcast(Interactor, this, true);
	OnPredictedInteractWithTrigger.Broadcast(Interactor, this, true, TriggerType, ActionOptionTag);

	// 3A 工业级架构：打通与 Owner Actor 的 IEI_InteractableInterface 本地预测联动
	if (AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
		{
			const bool bIsLocalAuthority = OwnerActor->HasAuthority() && IsInteractorLocallyControlled(Interactor);
			const bool bIsNativeInterface = Cast<IEI_InteractableInterface>(OwnerActor) != nullptr;
			if (bIsNativeInterface)
			{
				// C++ 原生实现可能直接重写 EI_ExecutePredictedInteraction_Implementation（无蓝图 UFunction 覆盖），严禁用 UFunction::GetOuter() 误跳过
				IEI_InteractableInterface::EI_TryExecutePredictedInteraction(OwnerActor, Interactor, TriggerType);
			}
			else
			{
				static const FName PredictedFuncName(TEXT("EI_ExecutePredictedInteraction"));
				const UFunction* PredFunc = OwnerActor->FindFunction(PredictedFuncName);
				const bool bHasCustomBPPredicted = PredFunc && PredFunc->GetOuter() != UEI_InteractableInterface::StaticClass();
				if (!bIsLocalAuthority || bHasCustomBPPredicted)
				{
					IEI_InteractableInterface::EI_TryExecutePredictedInteraction(OwnerActor, Interactor, TriggerType);
				}
			}
		}
	}
}

float UEI_InteractableComponent::GetNormalizedProgress() const
{
	const bool bIsOtherOccupant = IsOccupiedByOther(CurrentHoveringInteractor.Get());
	if (GetOwner() && !GetOwner()->HasAuthority() && bIsOtherOccupant && ReplicatedInteractionPercentage > 0) return FMath::Clamp(static_cast<float>(ReplicatedInteractionPercentage) / 255.f, 0.f, 1.f);

	EEI_InteractionType EffectiveType = InteractableData.InteractionType;
	float EffectiveDuration = InteractableData.InteractionDuration;
	float EffectiveDecayRate = InteractableData.DecayRate;
	GetEffectiveInteractionDetails(EffectiveType, EffectiveDuration, EffectiveDecayRate);

	if (EffectiveType == EEI_InteractionType::EIT_Press) return 0.f;

	const float Duration = FMath::Max(0.01f, EffectiveDuration);
	if (EffectiveType == EEI_InteractionType::EIT_PressAndHold)
	{
		const float EffectiveThreshold = GetEffectivePressInteractionThreshold(Duration);
		if (CurrentInteractionTime <= EffectiveThreshold) return 0.f;
		const float RemainingDuration = FMath::Max(0.01f, Duration - EffectiveThreshold);
		return FMath::Clamp((CurrentInteractionTime - EffectiveThreshold) / RemainingDuration, 0.f, 1.f);
	}

	return FMath::Clamp(CurrentInteractionTime / Duration, 0.f, 1.f);
}

float UEI_InteractableComponent::SetCurrentInteractionTime(const float NewInteractionTime, UEI_InteractorComponent* Interactor, float OverrideDuration)
{
	if (IsOccupiedByOther(Interactor)) return GetNormalizedProgress();

	UEI_InteractorComponent* EffectiveInteractor = Interactor ? Interactor : OccupyingInteractor.Get();

	// Cancelling/resetting or decaying progress must always work, including during cooldown or
	// after an interactable is disabled. Positive non-decreasing progress is gated by CanInteract.
	// For notify-driven QTEs in ActiveLoop, the animation montage is authoritative for progress progression.
	const bool bGatedByCanInteract = !bIsNotifyDrivenQTE || CurrentPhase != EEI_InteractionPhase::ActiveLoop;
	const bool bIsAdvancingOrHoldingPositive = (NewInteractionTime > 0.f && NewInteractionTime >= CurrentInteractionTime);
	if (bIsAdvancingOrHoldingPositive && bGatedByCanInteract && !CanInteract(EffectiveInteractor))
	{
		if (CurrentInteractionTime > 0.f && (!IsReserved() || OccupyingInteractor == EffectiveInteractor))
		{
			CurrentInteractionTime = 0.f;
			OnInteractionPercentageUpdated.Broadcast(0.f, this);
		}
		StopAnimationScrubbing(0.25f, EffectiveInteractor);
		UpdateReplicatedInteractionPercentage(0.f, true);
		return 0.f;
	}

	CurrentInteractionTime = FMath::Max(0.f, NewInteractionTime);
	if (CurrentInteractionTime <= 0.f)
	{
		OnInteractionPercentageUpdated.Broadcast(0.f, this);
		StopAnimationScrubbing(0.25f, EffectiveInteractor);
		UpdateReplicatedInteractionPercentage(0.f, true);
		return 0.f;
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	EEI_InteractionType EffectiveType = InteractableData.InteractionType;
	float EffectiveDuration = OverrideDuration > 0.f ? OverrideDuration : FMath::Max(0.f, InteractableData.InteractionDuration);

	if (bIsNotifyDrivenQTE)
	{
		EffectiveType = ActiveNotifyQTEParams.InteractionType;
		EffectiveDuration = OverrideDuration > 0.f ? OverrideDuration : FMath::Max(0.f, ActiveNotifyQTEParams.TotalDuration);
	}
	else
	{
		if (Config.bEnableMultiActionOptions)
		{
			FGameplayTag OptionTagToUse;
			if (EffectiveInteractor && EffectiveInteractor->GetActiveHoldActionOptionTag().IsValid()) OptionTagToUse = EffectiveInteractor->GetActiveHoldActionOptionTag();
			else if (ActiveInteractionOptionTag.IsValid()) OptionTagToUse = ActiveInteractionOptionTag;

			if (const FEI_InteractionOption* Opt = InteractableData.FindOptionByTag(OptionTagToUse))
			{
				EffectiveType = Opt->InteractionType;
				if (OverrideDuration <= 0.f && Opt->InteractionDuration > 0.f) EffectiveDuration = Opt->InteractionDuration;
			}
		}
		if (OverrideDuration <= 0.f && EffectiveDuration > 0.f)
		{
			EffectiveDuration *= FMath::Max(0.05f, Config.GlobalDurationScale);
		}
	}

	if (EffectiveType == EEI_InteractionType::EIT_Press)
	{
		CurrentInteractionTime = 0.f;
		OnInteractionPercentageUpdated.Broadcast(0.f, this);
		StopAnimationScrubbing(0.25f, EffectiveInteractor);
		UpdateReplicatedInteractionPercentage(0.f, true);
		return 0.f;
	}

	// 针对 Duration <= 0 的配置避免除零死锁，直接完成交互并清理同步字节
	if (EffectiveDuration <= KINDA_SMALL_NUMBER)
	{
		CurrentInteractionTime = 0.f;
		OnInteractionPercentageUpdated.Broadcast(0.f, this);
		StopAnimationScrubbing(0.25f, EffectiveInteractor);
		UpdateReplicatedInteractionPercentage(0.f, true);
		return 1.f;
	}

	// PressAndHold 短按死区防闪烁：按住时间未超过等比缩放后的短按阈值时保持 UI 进度为 0
	if (EffectiveType == EEI_InteractionType::EIT_PressAndHold)
	{
		const float EffectiveThreshold = GetEffectivePressInteractionThreshold(EffectiveDuration);
		if (NewInteractionTime < EffectiveThreshold)
		{
			OnInteractionPercentageUpdated.Broadcast(0.f, this);
			return 0.f;
		}

		const float EffectiveHeldTime = NewInteractionTime - EffectiveThreshold;
		const float EffectiveTotalTime = FMath::Max(KINDA_SMALL_NUMBER, EffectiveDuration - EffectiveThreshold);
		const float Percent = FMath::Clamp(EffectiveHeldTime / EffectiveTotalTime, 0.f, 1.f);
		if (Percent >= 1.f)
		{
			UpdateAnimationScrubbing(1.f, EffectiveInteractor);
			StopAnimationScrubbing(0.25f, EffectiveInteractor);
			CurrentInteractionTime = 0.f;
			UpdateReplicatedInteractionPercentage(0.f, true);
			OnInteractionPercentageUpdated.Broadcast(0.f, this);
			return 1.f;
		}

		UpdateReplicatedInteractionPercentage(Percent);
		OnInteractionPercentageUpdated.Broadcast(Percent, this);
		UpdateAnimationScrubbing(Percent, EffectiveInteractor);
		return Percent;
	}

	// QTE 连打模式 (Mash)
	if (EffectiveType == EEI_InteractionType::EIT_Mash)
	{
		const float Duration = FMath::Max(KINDA_SMALL_NUMBER, EffectiveDuration);
		const float Percent = FMath::Clamp(CurrentInteractionTime / Duration, 0.f, 1.f);
		UpdateReplicatedInteractionPercentage(Percent);
		OnInteractionPercentageUpdated.Broadcast(Percent, this);
		UpdateAnimationScrubbing(Percent, EffectiveInteractor);
		return Percent;
	}

	// QTE 时机校准模式 (TimedWindow)
	if (EffectiveType == EEI_InteractionType::EIT_TimedWindow)
	{
		const float Duration = FMath::Max(KINDA_SMALL_NUMBER, EffectiveDuration);
		const float Percent = FMath::Clamp(CurrentInteractionTime / Duration, 0.f, 1.f);
		UpdateReplicatedInteractionPercentage(Percent);
		OnInteractionPercentageUpdated.Broadcast(Percent, this);
		UpdateAnimationScrubbing(Percent, EffectiveInteractor);
		return Percent;
	}

	// Hold / HoldWithDecay
	const FVector2d Range{0.0f, 1.0f};
	const FVector2d Time{0.0f, EffectiveDuration};
	const float Percent = FMath::GetMappedRangeValueClamped(Time, Range, NewInteractionTime);

	if (Percent >= 1.f)
	{
		UpdateAnimationScrubbing(1.f, EffectiveInteractor);
		StopAnimationScrubbing(0.25f, EffectiveInteractor);
		CurrentInteractionTime = 0.f;
		UpdateReplicatedInteractionPercentage(0.f, true);
		OnInteractionPercentageUpdated.Broadcast(0.f, this);
		return Percent;
	}

	UpdateReplicatedInteractionPercentage(Percent);
	OnInteractionPercentageUpdated.Broadcast(Percent, this);
	UpdateAnimationScrubbing(Percent, EffectiveInteractor);

	return Percent;
}

void UEI_InteractableComponent::SetInteractionActive(bool bNewActive, bool bIsLocal)
{
	if (bIsLocal) SetInteractionActiveLocalVisual(bNewActive);
	else SetInteractionActiveAuthority(bNewActive);
}

void UEI_InteractableComponent::SetInteractionActiveAuthority(bool bNewActive)
{
	// 世界 Actor 无客户端网络连接拥有权，严格只允许 HasAuthority 端修改并依靠属性复制同步给客户端
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor) || !OwnerActor->HasAuthority())
	{
		UE_LOG(LogEI, Warning, TEXT("SetInteractionActiveAuthority called on client without authority on %s. Ignored."), *GetNameSafe(OwnerActor));
		return;
	}

	if (bInteractionActive == bNewActive) return;

	bInteractionActive = bNewActive;
	if (!bInteractionActive)
	{
		StopAnimationScrubbing(0.25f, nullptr);
		CancelAllPhaseTimers();
		bHasPersistedCommitOccupancy = false;
		if (OccupyingInteractor.IsValid())
		{
			ReleaseReservation(OccupyingInteractor.Get());
		}
		else if (bIsExclusivelyOccupied)
		{
			bIsExclusivelyOccupied = false;
			OnOccupancyChanged.Broadcast(this, nullptr);
		}
		ResetInteractionProgressInternal(nullptr);
		ClearLocalPredictedPhase();
		SetCurrentPhase(EEI_InteractionPhase::Idle);
	}
	NotifyReplicatedStateChanged();
	OnReplicated_bInteractionActive();
}

void UEI_InteractableComponent::SetInteractionActiveLocalVisual(bool bNewActive)
{
	const bool bNewSuppressed = !bNewActive;
	if (bLocalPromptSuppressed != bNewSuppressed)
	{
		bLocalPromptSuppressed = bNewSuppressed;
		bLocalVisualActive = bNewActive;
		OnUpdateWidgetInfo.Broadcast(this);
	}
}

void UEI_InteractableComponent::SetInteractionPriority(int32 InPriority)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (InteractionPriority == InPriority) return;

	InteractionPriority = InPriority;
	NotifyReplicatedStateChanged();
}

void UEI_InteractableComponent::SetWidgetSpace(EWidgetSpace InSpace)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (WidgetSpace == InSpace) return;

	WidgetSpace = InSpace;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetMaxInteractionAngle(float InAngle)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	const float ClampedAngle = FMath::Clamp(InAngle, 0.f, 180.f);
	if (FMath::IsNearlyEqual(MaxInteractionAngle, ClampedAngle)) return;

	MaxInteractionAngle = ClampedAngle;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetMaxPromptVisibleAngle(float InAngle)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	const float ClampedAngle = FMath::Clamp(InAngle, 0.f, 180.f);
	if (FMath::IsNearlyEqual(MaxPromptVisibleAngle, ClampedAngle)) return;

	MaxPromptVisibleAngle = ClampedAngle;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetShowPromptWhenLocked(bool bInShow)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (bShowPromptWhenLocked == bInShow) return;

	bShowPromptWhenLocked = bInShow;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetAllowConcurrentInteractors(bool bInAllow)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (bAllowConcurrentInteractors == bInAllow) return;

	bAllowConcurrentInteractors = bInAllow;
	if (bAllowConcurrentInteractors)
	{
		bHasPersistedCommitOccupancy = false;
		if (OccupyingInteractor.IsValid())
		{
			UEI_InteractorComponent* OldOccupant = OccupyingInteractor.Get();
			StopAnimationScrubbing(0.25f, OldOccupant);
			OldOccupant->UnregisterReservedInteractable(this);
			OccupyingInteractor.Reset();
			bIsExclusivelyOccupied = false;
			OnOccupancyChanged.Broadcast(this, nullptr);
		}
		else if (bIsExclusivelyOccupied)
		{
			bIsExclusivelyOccupied = false;
			OnOccupancyChanged.Broadcast(this, nullptr);
		}
	}
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetPersistOccupancyAfterCommit(bool bInPersist)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (bPersistOccupancyAfterCommit == bInPersist) return;

	bPersistOccupancyAfterCommit = bInPersist;
	if (!bPersistOccupancyAfterCommit) bHasPersistedCommitOccupancy = false;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetInteractionDuration(float NewDuration)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	const float ClampedDuration = FMath::Max(0.f, NewDuration);
	if (FMath::IsNearlyEqual(InteractableData.InteractionDuration, ClampedDuration)) return;

	InteractableData.InteractionDuration = ClampedDuration;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetPressInteractionThreshold(float NewThreshold)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	const float ClampedThreshold = FMath::Max(0.f, NewThreshold);
	if (FMath::IsNearlyEqual(InteractableData.PressInteractionThreshold, ClampedThreshold)) return;

	InteractableData.PressInteractionThreshold = ClampedThreshold;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::OnReplicated_bInteractionActive()
{
	if (!bInteractionActive)
	{
		ActiveOverlappingInteractors.Reset();
		ActiveHoveringInteractors.Reset();
		CurrentOverlappingInteractor.Reset();
		CurrentHoveringInteractor.Reset();
		bIsBeingOverlapped = false;
		bIsBeingHovered = false;
		StopAnimationScrubbing(0.25f, nullptr);
	}

	OnUpdateWidgetInfo.Broadcast(this);
}

/*
 * Extra
 */

void UEI_InteractableComponent::SetInteractableDataBasedOnDataTable(UDataTable* DataTable, FName RowName)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	if (!IsValid(DataTable))
	{
		UE_LOG(LogEI, Warning, TEXT("Failed to Change Interactable Data. Data Table is invalid. %s"), *EI_LOGS_LINE);
		return;
	}

	FEI_InteractableData* TempData = DataTable->FindRow<FEI_InteractableData>(RowName, TEXT("SetInteractableDataBasedOnDataTable"), false);
	if (!TempData)
	{
		UE_LOG(LogEI, Warning, TEXT("Failed to Change Interactable Data. Data Table Row '%s' is invalid. %s"), *RowName.ToString(), *EI_LOGS_LINE);
		return;
	}

	SetInteractableData(*TempData);
}

void UEI_InteractableComponent::SetInteractableData(const FEI_InteractableData& NewData)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	// 先停旧蒙太奇擦除、清理所有阶段定时器并释放占用锁，再覆写数据与归零进度
	StopAnimationScrubbing(0.25f, nullptr);
	CancelAllPhaseTimers();
	bHasPersistedCommitOccupancy = false;
	if (OccupyingInteractor.IsValid())
	{
		ReleaseReservation(OccupyingInteractor.Get());
	}
	else if (bIsExclusivelyOccupied)
	{
		bIsExclusivelyOccupied = false;
		OnOccupancyChanged.Broadcast(this, nullptr);
	}
	if (bIsNotifyDrivenQTE)
	{
		UnregisterNotifyQTE();
		ActiveNotifyQTEParams = FEI_RuntimeQTEParams();
	}
	ResetInteractionProgressInternal(nullptr);
	ActiveInteractionOptionTag = FGameplayTag();
	LastInteractionTimeSeconds = -1.0;
	ServerCooldownEndTime = 0.0;

	InteractableData = NewData;
	InteractableData.InteractionDuration = FMath::Max(0.f, InteractableData.InteractionDuration);
	InteractableData.PressInteractionThreshold = FMath::Max(0.f, InteractableData.PressInteractionThreshold);

	SetCurrentPhase(EEI_InteractionPhase::Idle);
	NotifyReplicatedStateChanged();
	PreloadAssetsAsync();
	CacheInteractionPromptWidgetClass(false);
	CacheInteractionKey(false);
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetDisplayText(const FText& NewText)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (InteractableData.DisplayText.EqualTo(NewText)) return;

	InteractableData.DisplayText = NewText;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetDisplayText(const FString& NewString)
{
	SetDisplayText(FText::FromString(NewString));
}

void UEI_InteractableComponent::SetDisplayText(const TCHAR* NewString)
{
	SetDisplayText(FText::FromString(NewString));
}

void UEI_InteractableComponent::SetTooltipText(const FText& NewText)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (InteractableData.TooltipText.EqualTo(NewText)) return;

	InteractableData.TooltipText = NewText;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

void UEI_InteractableComponent::SetTooltipText(const FString& NewString)
{
	SetTooltipText(FText::FromString(NewString));
}

void UEI_InteractableComponent::SetTooltipText(const TCHAR* NewString)
{
	SetTooltipText(FText::FromString(NewString));
}

void UEI_InteractableComponent::SetInteractionType(EEI_InteractionType NewInteractionType)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;
	if (InteractableData.InteractionType == NewInteractionType) return;

	InteractableData.InteractionType = NewInteractionType;
	NotifyReplicatedStateChanged();
	RefreshInteractableData();
}

FEI_InteractionQueryResult UEI_InteractableComponent::QueryCanInteract_Implementation(UEI_InteractorComponent* Interactor) const
{
	FEI_InteractionQueryResult Result;
	Result.bCanInteract = false;
	Result.bShowPromptWhenLocked = bShowPromptWhenLocked;

	if (!bInteractionActive)
	{
		Result.DenyReasonText = LOCTEXT("InteractionDisabled", "Interaction Disabled");
		return Result;
	}

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();

	if (CurrentPhase == EEI_InteractionPhase::Completing)
	{
		Result.DenyReasonText = LOCTEXT("TargetOccupied", "Target Occupied");
		return Result;
	}

	if (CurrentPhase == EEI_InteractionPhase::Cooldown)
	{
		Result.DenyReasonText = LOCTEXT("CooldownActive", "Cooldown Active");
		return Result;
	}

	if ((CurrentPhase == EEI_InteractionPhase::Aligning || CurrentPhase == EEI_InteractionPhase::Starting) && IsOccupiedByOther(Interactor))
	{
		Result.DenyReasonText = LOCTEXT("TargetOccupied", "Target Occupied");
		return Result;
	}

	if (Config.bEnablePhaseLifecycleDelays && CurrentPhase == EEI_InteractionPhase::Aborting && InteractableData.AbortPhaseDuration > 0.f)
	{
		Result.DenyReasonText = LOCTEXT("InteractionAborting", "Interaction Aborting");
		return Result;
	}

	const AActor* InteractorOwner = IsValid(Interactor) ? Interactor->GetOwner() : nullptr;
	if (IsValid(InteractorOwner))
	{
		// 1) 交互方位角扇区检测 (Directional Interaction Cone)
		if (Config.bEnableDirectionalConeCheck && !IsLocationWithinInteractionCone(InteractorOwner->GetActorLocation()))
		{
			Result.DenyReasonText = LOCTEXT("OutsideInteractionCone", "Outside Interaction Cone");
			return Result;
		}

		// 2) 3A 工业级 GameplayTags 过滤校验
		if (Config.bEnableGameplayTagFiltering && (InteractableData.RequiredInteractorTags.Num() > 0 || InteractableData.BlockedInteractorTags.Num() > 0))
		{
			FGameplayTagContainer OwnerTags;
			if (const IGameplayTagAssetInterface* TagInterface = Cast<IGameplayTagAssetInterface>(InteractorOwner))
			{
				TagInterface->GetOwnedGameplayTags(OwnerTags);
			}

			if (InteractableData.BlockedInteractorTags.Num() > 0 && OwnerTags.HasAny(InteractableData.BlockedInteractorTags))
			{
				Result.DenyReasonText = LOCTEXT("BlockedByGameplayTag", "Blocked by GameplayTag");
				return Result;
			}

			if (InteractableData.RequiredInteractorTags.Num() > 0 && !OwnerTags.HasAll(InteractableData.RequiredInteractorTags))
			{
				Result.DenyReasonText = LOCTEXT("MissingRequiredGameplayTag", "Missing Required GameplayTag");
				return Result;
			}
		}
	}
	else if (Config.bEnableGameplayTagFiltering && InteractableData.RequiredInteractorTags.Num() > 0)
	{
		Result.DenyReasonText = LOCTEXT("MissingRequiredGameplayTag", "Missing Required GameplayTag");
		return Result;
	}

	// 3) 服务端并发占用互斥锁 (Server Occupancy Lock)
	if (Config.bEnableServerOccupancyLock && IsOccupiedByOther(Interactor))
	{
		Result.DenyReasonText = LOCTEXT("TargetOccupied", "Target Occupied");
		return Result;
	}

	// 4) 冷却时间检测 (DelayBetweenInteraction + 多端/JIP 复制冷却结束时间戳)
	const UWorld* World = GetWorld();
	const double CurrentTimeSeconds = IsValid(World) ? World->GetTimeSeconds() : 0.0;
	const float EffectiveCooldown = InteractableData.DelayBetweenInteraction * FMath::Max(0.f, Config.GlobalCooldownScale);
	if (LastInteractionTimeSeconds >= 0.0 && EffectiveCooldown > 0.f && (CurrentTimeSeconds - LastInteractionTimeSeconds) < static_cast<double>(EffectiveCooldown))
	{
		Result.DenyReasonText = LOCTEXT("CooldownActive", "Cooldown Active");
		return Result;
	}
	if (ServerCooldownEndTime > 0.0 && GetCurrentServerWorldTimeSeconds() < ServerCooldownEndTime)
	{
		Result.DenyReasonText = LOCTEXT("CooldownActive", "Cooldown Active");
		return Result;
	}

	// 5) 打通与 Owner Actor 的 IEI_InteractableInterface 结构化查询联动（透传拒绝原因与锁定显示策略）
	if (const AActor* OwnerActor = GetOwner())
	{
		if (OwnerActor->GetClass()->ImplementsInterface(UEI_InteractableInterface::StaticClass()))
		{
			const FEI_InteractionQueryResult OwnerResult = IEI_InteractableInterface::EI_QueryInteractTarget(OwnerActor, Interactor);
			if (!OwnerResult.bCanInteract)
			{
				Result.bCanInteract = false;
				Result.bShowPromptWhenLocked = OwnerResult.bShowPromptWhenLocked;
				Result.DenyReasonText = OwnerResult.DenyReasonText.IsEmpty()
					? LOCTEXT("OwnerActorDeniedInteraction", "Owner Actor Denied Interaction")
					: OwnerResult.DenyReasonText;
				return Result;
			}
		}
	}

	Result.bCanInteract = true;
	Result.DenyReasonText = FText::GetEmpty();
	return Result;
}

bool UEI_InteractableComponent::CanInteract_Implementation(UEI_InteractorComponent* Interactor) const
{
	const FEI_InteractionQueryResult QRes = QueryCanInteract(Interactor);
	if (!QRes.bCanInteract)
	{
		UE_LOG(LogEI, Verbose, TEXT("[CanInteract] Denied on Comp=%s: %s"),
			*GetNameSafe(this), *QRes.DenyReasonText.ToString());
	}
	return QRes.bCanInteract;
}

bool UEI_InteractableComponent::CommitInteraction(UEI_InteractorComponent* Interactor)
{
	if (bIsNotifyDrivenQTE && !bNotifyQTECompleted && CurrentPhase == EEI_InteractionPhase::ActiveLoop) return true;

	const FEI_InteractionQueryResult QueryResult = QueryCanInteract(Interactor);
	if (!QueryResult.bCanInteract)
	{
		OnInteractionDenied.Broadcast(Interactor, this, QueryResult.DenyReasonText);
		return false;
	}

	// 若配置了收尾阶段表现时长，清零进度并保持 Completing 阶段，到期后提交进入 Cooldown 或 Idle
	if (UEI_InteractionSettings::GetActiveConfig().bEnablePhaseLifecycleDelays && InteractableData.CompletionPhaseDuration > 0.f)
	{
		ResetInteractionProgressInternal(Interactor);
		SetCurrentPhase(EEI_InteractionPhase::Completing);
		ReserveInteractable(Interactor);
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CompletionTimerHandle);
			TWeakObjectPtr<UEI_InteractableComponent> WeakThis = this;
			TWeakObjectPtr<UEI_InteractorComponent> WeakInteractor = Interactor;
			World->GetTimerManager().SetTimer(
				CompletionTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [WeakThis, WeakInteractor]()
				{
					if (!WeakThis.IsValid() || !WeakThis->bInteractionActive || WeakThis->CurrentPhase != EEI_InteractionPhase::Completing) return;
					WeakThis->FinalizeCommitInteraction(WeakInteractor.Get());
				}),
				InteractableData.CompletionPhaseDuration,
				false);
		}
		return true;
	}

	return FinalizeCommitInteraction(Interactor);
}

bool UEI_InteractableComponent::FinalizeCommitInteraction(UEI_InteractorComponent* Interactor)
{
	ActiveInteractionOptionTag = FGameplayTag();
	ResetInteractionProgressInternal(Interactor);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CompletionTimerHandle);
		World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
	}
	LastServerProgressUpdateTimeSeconds = -1.0;

	const UWorld* World = GetWorld();
	LastInteractionTimeSeconds = IsValid(World) ? World->GetTimeSeconds() : 0.0;
	const float EffectiveCooldown = InteractableData.DelayBetweenInteraction * FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().GlobalCooldownScale);
	const bool bHasAuth = GetOwner() && GetOwner()->HasAuthority();
	if (EffectiveCooldown > 0.f)
	{
		if (bHasAuth) ServerCooldownEndTime = GetCurrentServerWorldTimeSeconds() + static_cast<double>(EffectiveCooldown);
		SetCurrentPhase(EEI_InteractionPhase::Cooldown);
		if (IsValid(World))
		{
			World->GetTimerManager().SetTimer(
				CooldownTimerHandle,
				this,
				&UEI_InteractableComponent::ResetInteractionCooldown,
				EffectiveCooldown,
				false);
		}
	}
	else
	{
		if (bHasAuth) ServerCooldownEndTime = 0.0;
		SetCurrentPhase(EEI_InteractionPhase::Idle);
	}

	if (bPersistOccupancyAfterCommit && !bAllowConcurrentInteractors && IsValid(Interactor))
	{
		ReserveInteractable(Interactor);
		bHasPersistedCommitOccupancy = true;
	}
	else
	{
		bHasPersistedCommitOccupancy = false;
		ReleaseReservation(Interactor);
	}
	NotifyReplicatedStateChanged();
	return true;
}

void UEI_InteractableComponent::ClearPersistedOccupancy()
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	bHasPersistedCommitOccupancy = false;
	if (OccupyingInteractor.IsValid())
	{
		ReleaseReservation(OccupyingInteractor.Get());
	}
	else if (bIsExclusivelyOccupied)
	{
		bIsExclusivelyOccupied = false;
		OnOccupancyChanged.Broadcast(this, nullptr);
		OnUpdateWidgetInfo.Broadcast(this);
	}
	ResetInteractionProgressInternal(nullptr);
	if (CurrentPhase != EEI_InteractionPhase::Idle && CurrentPhase != EEI_InteractionPhase::Cooldown)
	{
		SetCurrentPhase(EEI_InteractionPhase::Idle);
	}
	NotifyReplicatedStateChanged();
}

void UEI_InteractableComponent::ResetInteractionCooldown()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(CooldownTimerHandle);
	LastInteractionTimeSeconds = -1.0;
	if (GetOwner() && GetOwner()->HasAuthority() && ServerCooldownEndTime != 0.0)
	{
		ServerCooldownEndTime = 0.0;
		NotifyReplicatedStateChanged();
	}

	// 严禁在 AnimNotify QTE 进行中提前破坏瞬态 QTE 窗口
	if (bIsNotifyDrivenQTE) return;

	CancelAllPhaseTimers();
	StopAnimationScrubbing(0.25f, nullptr);
	bNotifyQTECompleted = false;
	ClearLocalPredictedPhase();
	if (CurrentPhase != EEI_InteractionPhase::Idle) SetCurrentPhase(EEI_InteractionPhase::Idle);
	RefreshInteractableData();
}

float UEI_InteractableComponent::GetRemainingCooldown() const
{
	float Remaining = 0.f;
	if (ServerCooldownEndTime > 0.0)
	{
		Remaining = FMath::Max(Remaining, static_cast<float>(ServerCooldownEndTime - GetCurrentServerWorldTimeSeconds()));
	}
	const float EffectiveCooldown = InteractableData.DelayBetweenInteraction * FMath::Max(0.f, UEI_InteractionSettings::GetActiveConfig().GlobalCooldownScale);
	if (LastInteractionTimeSeconds >= 0.0 && EffectiveCooldown > 0.f)
	{
		if (const UWorld* World = GetWorld())
		{
			const double Elapsed = World->GetTimeSeconds() - LastInteractionTimeSeconds;
			Remaining = FMath::Max(Remaining, static_cast<float>(static_cast<double>(EffectiveCooldown) - Elapsed));
		}
	}
	return Remaining;
}

void UEI_InteractableComponent::OnRep_OccupyingInteractor()
{
	OnOccupancyChanged.Broadcast(this, OccupyingInteractor.Get());
	OnUpdateWidgetInfo.Broadcast(this);
}

void UEI_InteractableComponent::OnRep_OccupancyState()
{
	OnRep_OccupyingInteractor();
}

void UEI_InteractableComponent::OnRep_ServerCooldownEndTime()
{
	OnUpdateWidgetInfo.Broadcast(this);
}

void UEI_InteractableComponent::OnRep_CurrentPhase(EEI_InteractionPhase OldPhase)
{
	ClearLocalPredictedPhase();
	if (OldPhase == EEI_InteractionPhase::ActiveLoop && CurrentPhase != EEI_InteractionPhase::ActiveLoop)
	{
		StopLoopInteractionMontage(0.25f);
	}
	if (CurrentPhase == EEI_InteractionPhase::Idle || CurrentPhase == EEI_InteractionPhase::Cooldown || CurrentPhase == EEI_InteractionPhase::Aborting)
	{
		StopAnimationScrubbing(0.25f, OccupyingInteractor.Get());
	}
	OnInteractionPhaseChanged.Broadcast(this, CurrentPhase, OldPhase);
}

void UEI_InteractableComponent::SetLocalPredictedPhase(EEI_InteractionPhase NewPhase)
{
	if (bHasLocalPredictedPhase && LocalPredictedPhase == NewPhase) return;
	LocalPredictedPhase = NewPhase;
	bHasLocalPredictedPhase = true;
}

void UEI_InteractableComponent::ClearLocalPredictedPhase()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(LocalPredictedAbortTimerHandle);
	bHasLocalPredictedPhase = false;
	LocalPredictedPhase = EEI_InteractionPhase::Idle;
}

void UEI_InteractableComponent::SetCurrentPhase(EEI_InteractionPhase NewPhase)
{
	ClearLocalPredictedPhase();
	if (CurrentPhase == NewPhase) return;
	const EEI_InteractionPhase OldPhase = CurrentPhase;
	CurrentPhase = NewPhase;
	if (OldPhase == EEI_InteractionPhase::ActiveLoop && NewPhase != EEI_InteractionPhase::ActiveLoop)
	{
		bActiveLoopMontageTriggered = false;
		StopLoopInteractionMontage(0.25f);
		if (GetOwner() && GetOwner()->HasAuthority() &&
			InteractableData.GetEffectiveMontagePlayMode() == EEI_MontagePlayMode::DuringActiveLoop &&
			InteractableData.InteractorMontage.ToSoftObjectPath().IsValid())
		{
			AActor* InteractorOwner = OccupyingInteractor.IsValid() ? OccupyingInteractor->GetOwner() : nullptr;
			Multicast_StopInteractionMontage(InteractorOwner, InteractableData.InteractorMontage, 0.25f);
		}
	}
	else if (NewPhase == EEI_InteractionPhase::ActiveLoop && !bActiveLoopMontageTriggered && OccupyingInteractor.IsValid())
	{
		StartActiveLoopMontageIfNeeded(OccupyingInteractor->GetOwner());
	}
	if (NewPhase == EEI_InteractionPhase::Idle || NewPhase == EEI_InteractionPhase::Cooldown || NewPhase == EEI_InteractionPhase::Aborting)
	{
		StopAnimationScrubbing(0.25f, OccupyingInteractor.Get());
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(AligningTimerHandle);
			World->GetTimerManager().ClearTimer(StartingTimerHandle);
		}
		EEI_InteractionType Type = InteractableData.InteractionType;
		float Duration = 0.f;
		float DecayRate = 0.f;
		GetEffectiveInteractionDetails(Type, Duration, DecayRate);
		if (Type != EEI_InteractionType::EIT_HoldWithDecay || CurrentInteractionTime <= 0.f)
		{
			if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
			LastServerProgressUpdateTimeSeconds = -1.0;
			ActiveInteractionOptionTag = FGameplayTag();
		}
		else if (bInteractionActive && GetOwner() && GetOwner()->HasAuthority())
		{
			// 服务端镜像推进到达 99% 上限或本地占用停表后进入衰减期时，确保服务端衰减定时器重启推进至归零
			if (UWorld* World = GetWorld())
			{
				if (!World->GetTimerManager().IsTimerActive(ServerProgressTimerHandle))
				{
					LastServerProgressUpdateTimeSeconds = -1.0;
					World->GetTimerManager().SetTimer(
						ServerProgressTimerHandle,
						this,
						&UEI_InteractableComponent::UpdateServerInteractionProgress,
						0.05f,
						true);
				}
			}
		}
	}
	NotifyReplicatedStateChanged();
	OnInteractionPhaseChanged.Broadcast(this, NewPhase, OldPhase);
}

bool UEI_InteractableComponent::IsLocationWithinInteractionCone(const FVector& InteractorLocation) const
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableDirectionalConeCheck) return true;
	return IsLocationWithinHalfAngleCone(GetComponentLocation(), GetForwardVector(), InteractorLocation, MaxInteractionAngle);
}

bool UEI_InteractableComponent::ReserveInteractable(UEI_InteractorComponent* Interactor)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableServerOccupancyLock) return true;
	if (bAllowConcurrentInteractors) return true;
	if (!IsValid(Interactor)) return false;

	if (OccupyingInteractor.Get() == Interactor)
	{
		if (GetOwner() && GetOwner()->HasAuthority() && !bIsExclusivelyOccupied)
		{
			bIsExclusivelyOccupied = true;
			NotifyReplicatedStateChanged();
		}
		Interactor->RegisterReservedInteractable(this);
		return true;
	}
	if (IsOccupiedByOther(Interactor)) return false;

	OccupyingInteractor = Interactor;
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		bIsExclusivelyOccupied = true;
		NotifyReplicatedStateChanged();
	}
	Interactor->RegisterReservedInteractable(this);
	OnOccupancyChanged.Broadcast(this, Interactor);
	OnUpdateWidgetInfo.Broadcast(this);
	return true;
}

void UEI_InteractableComponent::ReleaseReservation(UEI_InteractorComponent* Interactor)
{
	if (!OccupyingInteractor.IsValid() || OccupyingInteractor.Get() != Interactor) return;

	if (bHasPersistedCommitOccupancy && bPersistOccupancyAfterCommit && !bAllowConcurrentInteractors)
	{
		if (IsValid(Interactor) && IsValid(Interactor->GetOwner()) && !Interactor->GetOwner()->IsActorBeingDestroyed()) return;
		bHasPersistedCommitOccupancy = false;
	}

	StopAnimationScrubbing(0.25f, Interactor);
	StopLoopInteractionMontage(0.25f);
	if (IsValid(Interactor)) Interactor->UnregisterReservedInteractable(this);
	OccupyingInteractor.Reset();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		bIsExclusivelyOccupied = false;
		NotifyReplicatedStateChanged();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AligningTimerHandle);
		World->GetTimerManager().ClearTimer(StartingTimerHandle);
	}
	OnOccupancyChanged.Broadcast(this, nullptr);
	OnUpdateWidgetInfo.Broadcast(this);
}

bool UEI_InteractableComponent::IsReserved() const
{
	if (OccupyingInteractor.IsValid()) return true;
	const AActor* OwnerActor = GetOwner();
	return bIsExclusivelyOccupied && (!IsValid(OwnerActor) || !OwnerActor->HasAuthority());
}

bool UEI_InteractableComponent::IsOccupiedByOther(const UEI_InteractorComponent* Interactor) const
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableServerOccupancyLock) return false;
	if (bAllowConcurrentInteractors) return false;
	if (!OccupyingInteractor.IsValid())
	{
		// 客户端应对占用者移出 NetRelevancy 卸载导致的弱指针失效，避免客户端 UI 误解锁
		const AActor* OwnerActor = GetOwner();
		if (bIsExclusivelyOccupied && (!IsValid(OwnerActor) || !OwnerActor->HasAuthority()))
		{
			if (IsValid(Interactor) && Interactor->IsActiveHoldTarget(this)) return false;
			return true;
		}
		return false;
	}
	const UEI_InteractorComponent* Occupant = OccupyingInteractor.Get();
	if (!IsValid(Occupant) || !IsValid(Occupant->GetOwner()) || Occupant->GetOwner()->IsActorBeingDestroyed()) return false;
	if (bHasPersistedCommitOccupancy && bPersistOccupancyAfterCommit && CurrentPhase != EEI_InteractionPhase::Completing) return true;
	return Occupant != Interactor;
}

FTransform UEI_InteractableComponent::GetInteractionSyncTransform() const
{
	if (!InteractionSyncSocketName.IsNone())
	{
		if (DoesSocketExist(InteractionSyncSocketName)) return GetSocketTransform(InteractionSyncSocketName);
		if (const AActor* OwnerActor = GetOwner())
		{
			TInlineComponentArray<USceneComponent*> SceneComponents(OwnerActor);
			for (const USceneComponent* SceneComponent : SceneComponents)
			{
				if (!IsValid(SceneComponent) || SceneComponent == this) continue;
				if (SceneComponent->DoesSocketExist(InteractionSyncSocketName)) return SceneComponent->GetSocketTransform(InteractionSyncSocketName);
			}
		}
	}

	if (!bIsNotifyDrivenQTE && UEI_InteractionSettings::GetActiveConfig().bEnablePhaseLifecycleDelays && InteractableData.AligningPhaseDuration > 0.f)
	{
		const FVector Forward = GetOwner() ? GetOwner()->GetActorForwardVector() : GetForwardVector();
		const FVector StandLoc = GetComponentLocation() + Forward * FMath::Max(0.f, InteractionSyncApproachDistance);
		const FRotator StandRot = (-Forward).Rotation();
		return FTransform(StandRot, StandLoc);
	}

	return GetComponentTransform();
}

void UEI_InteractableComponent::BeginInteractionPhase(UEI_InteractorComponent* Interactor)
{
	if (!ReserveInteractable(Interactor)) return;

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (Config.bEnableMultiActionOptions && IsValid(Interactor) && Interactor->GetActiveHoldActionOptionTag().IsValid())
	{
		ActiveInteractionOptionTag = Interactor->GetActiveHoldActionOptionTag();
	}
	else if (!Config.bEnableMultiActionOptions)
	{
		ActiveInteractionOptionTag = FGameplayTag();
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AligningTimerHandle);
		World->GetTimerManager().ClearTimer(StartingTimerHandle);
	}

	if (!bIsNotifyDrivenQTE && Config.bEnablePhaseLifecycleDelays && InteractableData.AligningPhaseDuration > 0.f)
	{
		SetCurrentPhase(EEI_InteractionPhase::Aligning);
		OnInteractionAligningStarted.Broadcast(this, Interactor, GetInteractionSyncTransform());
		if (UWorld* World = GetWorld())
		{
			TWeakObjectPtr<UEI_InteractableComponent> WeakThis = this;
			TWeakObjectPtr<UEI_InteractorComponent> WeakInteractor = Interactor;
			World->GetTimerManager().SetTimer(
				AligningTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [WeakThis, WeakInteractor]()
				{
					if (!WeakThis.IsValid() || !WeakThis->bInteractionActive || WeakThis->CurrentPhase != EEI_InteractionPhase::Aligning) return;
					WeakThis->AdvanceToStartingPhase(WeakInteractor.Get());
				}),
				InteractableData.AligningPhaseDuration,
				false);
		}
		return;
	}

	AdvanceToStartingPhase(Interactor);
}

void UEI_InteractableComponent::AdvanceToStartingPhase(UEI_InteractorComponent* Interactor)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AligningTimerHandle);
		World->GetTimerManager().ClearTimer(StartingTimerHandle);
	}

	if (!bIsNotifyDrivenQTE && UEI_InteractionSettings::GetActiveConfig().bEnablePhaseLifecycleDelays && InteractableData.StartingPhaseDuration > 0.f)
	{
		SetCurrentPhase(EEI_InteractionPhase::Starting);
		if (UWorld* World = GetWorld())
		{
			TWeakObjectPtr<UEI_InteractableComponent> WeakThis = this;
			TWeakObjectPtr<UEI_InteractorComponent> WeakInteractor = Interactor;
			World->GetTimerManager().SetTimer(
				StartingTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [WeakThis, WeakInteractor]()
				{
					if (!WeakThis.IsValid() || !WeakThis->bInteractionActive || WeakThis->CurrentPhase != EEI_InteractionPhase::Starting) return;
					WeakThis->AdvanceToActiveLoopPhase(WeakInteractor.Get());
				}),
				InteractableData.StartingPhaseDuration,
				false);
		}
		return;
	}

	AdvanceToActiveLoopPhase(Interactor);
}

void UEI_InteractableComponent::AdvanceToActiveLoopPhase(UEI_InteractorComponent* Interactor)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(StartingTimerHandle);

	const FEI_FeatureConfig& Config = UEI_InteractionSettings::GetActiveConfig();
	if (Config.bEnableMultiActionOptions && IsValid(Interactor) && Interactor->GetActiveHoldActionOptionTag().IsValid())
	{
		ActiveInteractionOptionTag = Interactor->GetActiveHoldActionOptionTag();
	}
	else if (!Config.bEnableMultiActionOptions)
	{
		ActiveInteractionOptionTag = FGameplayTag();
	}

	SetCurrentPhase(EEI_InteractionPhase::ActiveLoop);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		AActor* InteractorOwner = IsValid(Interactor)
			? Interactor->GetOwner()
			: (OccupyingInteractor.IsValid() ? OccupyingInteractor->GetOwner() : nullptr);
		StartActiveLoopMontageIfNeeded(InteractorOwner);

		// 本地控制的占用者由其 InteractorComponent 每帧直接驱动进度，无需启动服务端 20Hz 镜像定时器
		if (IsInteractorLocallyControlled(OccupyingInteractor.Get())) return;

		EEI_InteractionType Type = InteractableData.InteractionType;
		float Duration = 0.f;
		float DecayRate = 0.f;
		GetEffectiveInteractionDetails(Type, Duration, DecayRate);
		if (Type == EEI_InteractionType::EIT_Hold ||
			Type == EEI_InteractionType::EIT_PressAndHold ||
			Type == EEI_InteractionType::EIT_TimedWindow ||
			Type == EEI_InteractionType::EIT_HoldWithDecay)
		{
			if (UWorld* World = GetWorld())
			{
				LastServerProgressUpdateTimeSeconds = World->GetTimeSeconds();
				World->GetTimerManager().SetTimer(
					ServerProgressTimerHandle,
					this,
					&UEI_InteractableComponent::UpdateServerInteractionProgress,
					0.05f,
					true);
			}
		}
	}
}

void UEI_InteractableComponent::UpdateAnimationScrubbing(float Percentage, UEI_InteractorComponent* Interactor)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableAnimationScrubbing) return;
	if (InteractableData.GetEffectiveMontagePlayMode() != EEI_MontagePlayMode::ScrubByProgress) return;
	if (InteractableData.InteractorMontage.IsNull() && InteractableData.InteractableMontage.IsNull()) return;

	TargetScrubPercentage = FMath::Clamp(Percentage, 0.f, 1.f);
	if (TargetScrubPercentage <= 0.f || TargetScrubPercentage >= 1.f)
	{
		SmoothedScrubPercentage = TargetScrubPercentage;
		bHasPendingScrubTarget = false;
		SetComponentTickEnabled(false);
	}
	else
	{
		const float DeltaTime = (GetWorld() && GetWorld()->GetDeltaSeconds() > 0.0001f) ? GetWorld()->GetDeltaSeconds() : 0.033f;
		SmoothedScrubPercentage = FMath::FInterpTo(SmoothedScrubPercentage, TargetScrubPercentage, DeltaTime, 15.0f);
		bHasPendingScrubTarget = !FMath::IsNearlyEqual(SmoothedScrubPercentage, TargetScrubPercentage, 0.001f);
		SetComponentTickEnabled(bHasPendingScrubTarget);
	}

	ApplyAnimationScrubbing(SmoothedScrubPercentage, Interactor);
}

USkeletalMeshComponent* UEI_InteractableComponent::ResolveInteractorVisualMesh(AActor* InteractorOwner) const
{
	if (!IsValid(InteractorOwner)) return nullptr;

	AActor* TargetActor = InteractorOwner;
	if (const AController* Controller = Cast<AController>(InteractorOwner))
	{
		TargetActor = Controller->GetPawn();
		if (!IsValid(TargetActor)) return nullptr;
	}

	TInlineComponentArray<USkeletalMeshComponent*> SkeletalMeshes(TargetActor);
	for (USkeletalMeshComponent* MeshComp : SkeletalMeshes)
	{
		if (IsValid(MeshComp) && MeshComp->ComponentHasTag(TEXT("CookerVisualMesh"))) return MeshComp;
	}

	if (const ACharacter* Character = Cast<ACharacter>(TargetActor))
	{
		if (USkeletalMeshComponent* CharacterMesh = Character->GetMesh()) return CharacterMesh;
	}

	return TargetActor->FindComponentByClass<USkeletalMeshComponent>();
}

void UEI_InteractableComponent::StartActiveLoopMontageIfNeeded(AActor* InteractorOwner)
{
	if (bActiveLoopMontageTriggered) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (InteractableData.GetEffectiveMontagePlayMode() != EEI_MontagePlayMode::DuringActiveLoop) return;
	if (!InteractableData.InteractorMontage.ToSoftObjectPath().IsValid()) return;
	if (!IsValid(InteractorOwner)) return;

	bActiveLoopMontageTriggered = true;
	TriggerOneShotInteractionMontage(
		InteractorOwner,
		InteractableData.InteractorMontage,
		InteractableData.InteractorMontageSection,
		InteractableData.InteractorMontagePlayRate);
}

void UEI_InteractableComponent::StopLoopInteractionMontage(float BlendOutTime)
{
	if (ActiveInteractorLoopAnimInstance.IsValid() && ActiveInteractorLoopMontage.IsValid())
	{
		if (ActiveInteractorLoopAnimInstance->Montage_IsPlaying(ActiveInteractorLoopMontage.Get()))
		{
			ActiveInteractorLoopAnimInstance->Montage_Stop(BlendOutTime, ActiveInteractorLoopMontage.Get());
		}
	}
	ActiveInteractorLoopAnimInstance.Reset();
	ActiveInteractorLoopMontage.Reset();
}

void UEI_InteractableComponent::TriggerOneShotInteractionMontage(
	AActor* InteractorActor,
	TSoftObjectPtr<UAnimMontage> OverrideMontage,
	FName SectionName,
	float PlayRate)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!IsValid(InteractorActor)) return;

	const TSoftObjectPtr<UAnimMontage> MontageToPlay = OverrideMontage.ToSoftObjectPath().IsValid()
		? OverrideMontage
		: InteractableData.InteractorMontage;
	if (!MontageToPlay.ToSoftObjectPath().IsValid()) return;

	Multicast_PlayInteractionMontage(InteractorActor, MontageToPlay, SectionName, FMath::Max(0.1f, PlayRate));
}

void UEI_InteractableComponent::Multicast_PlayInteractionMontage_Implementation(
	AActor* InteractorActor,
	const TSoftObjectPtr<UAnimMontage>& MontageToPlay,
	FName SectionName,
	float PlayRate)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	if (!IsValid(InteractorActor) || !MontageToPlay.ToSoftObjectPath().IsValid()) return;

	USkeletalMeshComponent* VisualMesh = ResolveInteractorVisualMesh(InteractorActor);
	if (!IsValid(VisualMesh)) return;

	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return;

	UAnimMontage* Montage = MontageToPlay.Get();
	if (!IsValid(Montage)) Montage = MontageToPlay.LoadSynchronous();
	if (!IsValid(Montage)) return;

	const float SafePlayRate = FMath::Max(0.1f, PlayRate);
	const float PlayedLength = AnimInst->Montage_Play(Montage, SafePlayRate);
	if (PlayedLength <= 0.f) return;

	if (!SectionName.IsNone()) AnimInst->Montage_JumpToSection(SectionName, Montage);

	if (InteractableData.GetEffectiveMontagePlayMode() == EEI_MontagePlayMode::DuringActiveLoop)
	{
		if (ActiveInteractorLoopAnimInstance.IsValid() && ActiveInteractorLoopMontage.IsValid() &&
			(ActiveInteractorLoopAnimInstance.Get() != AnimInst || ActiveInteractorLoopMontage.Get() != Montage))
		{
			if (ActiveInteractorLoopAnimInstance->Montage_IsPlaying(ActiveInteractorLoopMontage.Get()))
			{
				ActiveInteractorLoopAnimInstance->Montage_Stop(0.25f, ActiveInteractorLoopMontage.Get());
			}
		}
		ActiveInteractorLoopAnimInstance = AnimInst;
		ActiveInteractorLoopMontage = Montage;
	}
}

void UEI_InteractableComponent::Multicast_StopInteractionMontage_Implementation(
	AActor* InteractorActor,
	const TSoftObjectPtr<UAnimMontage>& MontageToStop,
	float BlendOutTime)
{
	if (GetNetMode() == NM_DedicatedServer) return;

	StopLoopInteractionMontage(BlendOutTime);

	if (!IsValid(InteractorActor) || !MontageToStop.ToSoftObjectPath().IsValid()) return;
	UAnimMontage* Montage = MontageToStop.Get();
	if (!IsValid(Montage)) return;

	USkeletalMeshComponent* VisualMesh = ResolveInteractorVisualMesh(InteractorActor);
	if (!IsValid(VisualMesh)) return;

	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return;

	if (AnimInst->Montage_IsPlaying(Montage)) AnimInst->Montage_Stop(BlendOutTime, Montage);
}

void UEI_InteractableComponent::ApplyAnimationScrubbing(float Percentage, UEI_InteractorComponent* Interactor)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableAnimationScrubbing) return;
	if (InteractableData.GetEffectiveMontagePlayMode() != EEI_MontagePlayMode::ScrubByProgress) return;
	if (InteractableData.InteractorMontage.IsNull() && InteractableData.InteractableMontage.IsNull()) return;

	const float ClampedPercent = FMath::Clamp(Percentage, 0.f, 1.f);

	UEI_InteractorComponent* TargetInteractor = Interactor ? Interactor : OccupyingInteractor.Get();
	if (IsValid(TargetInteractor))
	{
		if (USkeletalMeshComponent* Mesh = ResolveInteractorVisualMesh(TargetInteractor->GetOwner()))
		{
			if (UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* Montage = InteractableData.InteractorMontage.Get())
				{
					if (ActiveInteractorScrubAnimInstance.IsValid() && ActiveInteractorScrubMontage.IsValid() &&
						(ActiveInteractorScrubAnimInstance.Get() != AnimInst || ActiveInteractorScrubMontage.Get() != Montage))
					{
						if (ActiveInteractorScrubAnimInstance->Montage_IsPlaying(ActiveInteractorScrubMontage.Get()))
						{
							ActiveInteractorScrubAnimInstance->Montage_Stop(0.25f, ActiveInteractorScrubMontage.Get());
						}
					}

					const float EndTime = InteractableData.ScrubEndTime > 0.f ? InteractableData.ScrubEndTime : Montage->GetPlayLength();
					const float ScrubPos = FMath::Lerp(InteractableData.ScrubStartTime, EndTime, ClampedPercent);
					if (!AnimInst->Montage_IsPlaying(Montage))
					{
						if (ClampedPercent > 0.f)
						{
							AnimInst->Montage_Play(Montage, 0.0f, EMontagePlayReturnType::MontageLength, ScrubPos);
							ActiveInteractorScrubAnimInstance = AnimInst;
							ActiveInteractorScrubMontage = Montage;
						}
					}
					else
					{
						AnimInst->Montage_SetPosition(Montage, ScrubPos);
						ActiveInteractorScrubAnimInstance = AnimInst;
						ActiveInteractorScrubMontage = Montage;
					}
				}
			}
		}
	}

	if (const AActor* OwnerActor = GetOwner())
	{
		if (USkeletalMeshComponent* Mesh = OwnerActor->FindComponentByClass<USkeletalMeshComponent>())
		{
			if (UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* Montage = InteractableData.InteractableMontage.Get())
				{
					if (ActiveInteractableScrubAnimInstance.IsValid() && ActiveInteractableScrubMontage.IsValid() &&
						(ActiveInteractableScrubAnimInstance.Get() != AnimInst || ActiveInteractableScrubMontage.Get() != Montage))
					{
						if (ActiveInteractableScrubAnimInstance->Montage_IsPlaying(ActiveInteractableScrubMontage.Get()))
						{
							ActiveInteractableScrubAnimInstance->Montage_Stop(0.25f, ActiveInteractableScrubMontage.Get());
						}
					}

					const float EndTime = InteractableData.ScrubEndTime > 0.f ? InteractableData.ScrubEndTime : Montage->GetPlayLength();
					const float ScrubPos = FMath::Lerp(InteractableData.ScrubStartTime, EndTime, ClampedPercent);
					if (!AnimInst->Montage_IsPlaying(Montage))
					{
						if (ClampedPercent > 0.f)
						{
							AnimInst->Montage_Play(Montage, 0.0f, EMontagePlayReturnType::MontageLength, ScrubPos);
							ActiveInteractableScrubAnimInstance = AnimInst;
							ActiveInteractableScrubMontage = Montage;
						}
					}
					else
					{
						AnimInst->Montage_SetPosition(Montage, ScrubPos);
						ActiveInteractableScrubAnimInstance = AnimInst;
						ActiveInteractableScrubMontage = Montage;
					}
				}
			}
		}
	}
}

void UEI_InteractableComponent::StopAnimationScrubbing(float BlendOutTime, UEI_InteractorComponent* Interactor)
{
	SmoothedScrubPercentage = 0.f;
	TargetScrubPercentage = 0.f;
	bHasPendingScrubTarget = false;
	SetComponentTickEnabled(false);

	// 优先停止实际起播记录的 AnimInstance + Montage，不依赖当前 OccupyingInteractor 或最新 InteractableData
	if (ActiveInteractorScrubAnimInstance.IsValid() && ActiveInteractorScrubMontage.IsValid())
	{
		if (ActiveInteractorScrubAnimInstance->Montage_IsPlaying(ActiveInteractorScrubMontage.Get()))
		{
			ActiveInteractorScrubAnimInstance->Montage_Stop(BlendOutTime, ActiveInteractorScrubMontage.Get());
		}
	}
	ActiveInteractorScrubAnimInstance.Reset();
	ActiveInteractorScrubMontage.Reset();

	if (ActiveInteractableScrubAnimInstance.IsValid() && ActiveInteractableScrubMontage.IsValid())
	{
		if (ActiveInteractableScrubAnimInstance->Montage_IsPlaying(ActiveInteractableScrubMontage.Get()))
		{
			ActiveInteractableScrubAnimInstance->Montage_Stop(BlendOutTime, ActiveInteractableScrubMontage.Get());
		}
	}
	ActiveInteractableScrubAnimInstance.Reset();
	ActiveInteractableScrubMontage.Reset();

	if (InteractableData.GetEffectiveMontagePlayMode() != EEI_MontagePlayMode::ScrubByProgress) return;

	UEI_InteractorComponent* TargetInteractor = Interactor ? Interactor : OccupyingInteractor.Get();
	if (IsValid(TargetInteractor))
	{
		if (USkeletalMeshComponent* Mesh = ResolveInteractorVisualMesh(TargetInteractor->GetOwner()))
		{
			if (UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* Montage = InteractableData.InteractorMontage.Get())
				{
					if (AnimInst->Montage_IsPlaying(Montage)) AnimInst->Montage_Stop(BlendOutTime, Montage);
				}
			}
		}
	}

	if (const AActor* OwnerActor = GetOwner())
	{
		if (USkeletalMeshComponent* Mesh = OwnerActor->FindComponentByClass<USkeletalMeshComponent>())
		{
			if (UAnimInstance* AnimInst = Mesh->GetAnimInstance())
			{
				if (UAnimMontage* Montage = InteractableData.InteractableMontage.Get())
				{
					if (AnimInst->Montage_IsPlaying(Montage)) AnimInst->Montage_Stop(BlendOutTime, Montage);
				}
			}
		}
	}
}

void UEI_InteractableComponent::UpdateServerInteractionProgress()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	float StepSeconds = 0.05f;
	if (UWorld* World = GetWorld())
	{
		const double NowSeconds = World->GetTimeSeconds();
		if (NowSeconds > 0.0 && LastServerProgressUpdateTimeSeconds >= 0.0)
		{
			if (FMath::IsNearlyEqual(NowSeconds, LastServerProgressUpdateTimeSeconds, 0.00001)) return;
			if (NowSeconds > LastServerProgressUpdateTimeSeconds)
			{
				StepSeconds = FMath::Clamp(static_cast<float>(NowSeconds - LastServerProgressUpdateTimeSeconds), 0.001f, 0.1f);
			}
		}
		if (NowSeconds > 0.0) LastServerProgressUpdateTimeSeconds = NowSeconds;
	}

	EEI_InteractionType Type = InteractableData.InteractionType;
	float Duration = InteractableData.InteractionDuration;
	float DecayRate = InteractableData.DecayRate;
	GetEffectiveInteractionDetails(Type, Duration, DecayRate);

	if (CurrentPhase == EEI_InteractionPhase::ActiveLoop && OccupyingInteractor.IsValid())
	{
		// 若占用者是当前机器上的本地控制 Pawn/PC（Standalone 或 ListenServer 房主），
		// 其 InteractorComponent::UpdateInteraction 每帧已经在驱动进度，立即停表避免空转
		if (IsInteractorLocallyControlled(OccupyingInteractor.Get()))
		{
			LastServerProgressUpdateTimeSeconds = -1.0;
			if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
			return;
		}

		if (Type == EEI_InteractionType::EIT_Hold ||
			Type == EEI_InteractionType::EIT_PressAndHold ||
			Type == EEI_InteractionType::EIT_TimedWindow ||
			Type == EEI_InteractionType::EIT_HoldWithDecay)
		{
			// 服务端镜像推进钳制在 Duration * 0.99f（不设 0.01f 硬下界，防极短时长提前归零），到达上限自动停表
			const float MaxMirrorTime = Duration * 0.99f;
			if (MaxMirrorTime <= 0.f || CurrentInteractionTime >= MaxMirrorTime - KINDA_SMALL_NUMBER)
			{
				LastServerProgressUpdateTimeSeconds = -1.0;
				if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
				return;
			}

			const float NextTime = FMath::Min(CurrentInteractionTime + StepSeconds, MaxMirrorTime);
			SetCurrentInteractionTime(NextTime, OccupyingInteractor.Get());
			if (NextTime >= MaxMirrorTime - KINDA_SMALL_NUMBER)
			{
				LastServerProgressUpdateTimeSeconds = -1.0;
				if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
			}
		}
	}
	else if (Type == EEI_InteractionType::EIT_HoldWithDecay && CurrentInteractionTime > 0.f)
	{
		// 若当前正被本地玩家 Hover，本地 UpdateInteraction 已在执行衰减，避免重复衰减
		if (bIsBeingHovered) return;

		const float DecayAmount = DecayRate * Duration * StepSeconds;
		const float NextTime = FMath::Max(0.f, CurrentInteractionTime - DecayAmount);
		if (NextTime <= 0.f)
		{
			ResetInteractionProgressInternal(nullptr);
			ActiveInteractionOptionTag = FGameplayTag();
			LastServerProgressUpdateTimeSeconds = -1.0;
			if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
		}
		else
		{
			CurrentInteractionTime = NextTime;
			const float Percent = Duration > KINDA_SMALL_NUMBER ? FMath::Clamp(CurrentInteractionTime / Duration, 0.f, 1.f) : 0.f;
			UpdateReplicatedInteractionPercentage(Percent);
			OnInteractionPercentageUpdated.Broadcast(Percent, this);
			UpdateAnimationScrubbing(Percent, nullptr);
		}
	}
	else
	{
		ActiveInteractionOptionTag = FGameplayTag();
		LastServerProgressUpdateTimeSeconds = -1.0;
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(ServerProgressTimerHandle);
	}
}

void UEI_InteractableComponent::RegisterNotifyQTE(USkeletalMeshComponent* InMeshComp, UAnimMontage* InMontage, FName InSuccessSection)
{
	if (NotifyMeshComp.IsValid()) UnregisterNotifyQTE();
	bIsNotifyDrivenQTE = true;
	bNotifyQTECompleted = false;
	bNotifyQTESectionJumped = false;
	NotifyMeshComp = InMeshComp;
	NotifyMontage = InMontage;
	NotifySuccessSectionName = InSuccessSection;
	const UWorld* World = GetWorld();
	NotifyQTEStartTimeSeconds = IsValid(World) ? World->GetTimeSeconds() : 0.0;
}

void UEI_InteractableComponent::UnregisterNotifyQTE()
{
	if (NotifyMeshComp.IsValid()) OnInteractWithTriggerNative.RemoveAll(NotifyMeshComp.Get());
	bIsNotifyDrivenQTE = false;
	bNotifyQTESectionJumped = false;
	NotifyMeshComp.Reset();
	NotifyMontage.Reset();
	NotifySuccessSectionName = NAME_None;
}

bool UEI_InteractableComponent::TryJumpNotifyQTESuccessSection()
{
	if (bNotifyQTESectionJumped || NotifySuccessSectionName.IsNone() || !NotifyMeshComp.IsValid()) return false;
	UAnimInstance* AnimInst = NotifyMeshComp->GetAnimInstance();
	if (!IsValid(AnimInst)) return false;

	bNotifyQTESectionJumped = true;
	AnimInst->Montage_JumpToSection(NotifySuccessSectionName, NotifyMontage.Get());
	return true;
}

void UEI_InteractableComponent::BeginNotifyQTEWindow(const FEI_RuntimeQTEParams& InParams)
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableAnimNotifyQTE) return;

	// 严禁覆写复制字段 InteractableData，仅记录瞬态 QTE 覆盖参数
	ActiveNotifyQTEParams = InParams;
	ActiveNotifyQTEParams.TotalDuration = FMath::Max(KINDA_SMALL_NUMBER, InParams.TotalDuration);
	RegisterNotifyQTE(InParams.MeshComp.Get(), InParams.Montage.Get(), InParams.SuccessSectionName);
	RefreshInteractableData();
}

void UEI_InteractableComponent::EndNotifyQTEWindow()
{
	UnregisterNotifyQTE();
	ActiveNotifyQTEParams = FEI_RuntimeQTEParams();
	RefreshInteractableData();
}

bool UEI_InteractableComponent::IsLocationWithinPromptCone(const FVector& InteractorLocation) const
{
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableDirectionalConeCheck) return true;
	return IsLocationWithinHalfAngleCone(GetComponentLocation(), GetForwardVector(), InteractorLocation, MaxPromptVisibleAngle);
}

void UEI_InteractableComponent::PreloadAssetsAsync()
{
	const bool bIsDedicatedServer = (GetNetMode() == NM_DedicatedServer);
	const bool bMultiActionEnabled = UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions;

	TArray<FSoftObjectPath> ConfiguredDiskPaths;
	TArray<FSoftObjectPath> AssetsToLoad;
	auto TryAddSoftAssetPath = [&ConfiguredDiskPaths, &AssetsToLoad](const FSoftObjectPath& Path, const UObject* LoadedObj)
	{
		if (Path.IsNull()) return;
		const FString PackageName = Path.GetLongPackageName();
		if (PackageName.StartsWith(TEXT("/Temp/")) || PackageName.StartsWith(TEXT("/Engine/Transient"))) return;
		if (IsValid(LoadedObj))
		{
			if (LoadedObj->HasAnyFlags(RF_Transient) || LoadedObj->GetOutermost() == GetTransientPackage() || LoadedObj->GetTypedOuter<UWorld>() != nullptr) return;
			// 已在内存中的磁盘资产无需提交给 StreamableManager 异步加载，避免产生多余句柄引用
			ConfiguredDiskPaths.AddUnique(Path);
			return;
		}
		ConfiguredDiskPaths.AddUnique(Path);
		AssetsToLoad.AddUnique(Path);
	};

	if (!bIsDedicatedServer && !InteractableData.OverrideWidgetClass.IsNull())
	{
		TryAddSoftAssetPath(InteractableData.OverrideWidgetClass.ToSoftObjectPath(), InteractableData.OverrideWidgetClass.Get());
	}
	if (!InteractableData.InteractionKey.IsNull())
	{
		TryAddSoftAssetPath(InteractableData.InteractionKey.ToSoftObjectPath(), InteractableData.InteractionKey.Get());
	}
	if (!InteractableData.InteractorMontage.IsNull())
	{
		TryAddSoftAssetPath(InteractableData.InteractorMontage.ToSoftObjectPath(), InteractableData.InteractorMontage.Get());
	}
	if (!InteractableData.InteractableMontage.IsNull())
	{
		TryAddSoftAssetPath(InteractableData.InteractableMontage.ToSoftObjectPath(), InteractableData.InteractableMontage.Get());
	}
	if (bMultiActionEnabled)
	{
		for (const FEI_InteractionOption& Option : InteractableData.InteractionOptions)
		{
			if (!Option.InteractionKey.IsNull()) TryAddSoftAssetPath(Option.InteractionKey.ToSoftObjectPath(), Option.InteractionKey.Get());
		}
	}

	// 软资源路径未发生真实变更且已有句柄持有（或当前已无待异步加载资产）时跳过重复预加载
	if (ConfiguredDiskPaths == LastPreloadedSoftAssetPaths && (AssetsToLoad.IsEmpty() || PreloadStreamableHandle.IsValid())) return;
	LastPreloadedSoftAssetPaths = ConfiguredDiskPaths;

	if (PreloadStreamableHandle.IsValid())
	{
		PreloadStreamableHandle->CancelHandle();
		PreloadStreamableHandle.Reset();
	}

	if (AssetsToLoad.IsEmpty() || !UAssetManager::IsInitialized()) return;

	PreloadStreamableHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		AssetsToLoad,
		FStreamableDelegate::CreateWeakLambda(this, [this]()
		{
			CacheInteractionPromptWidgetClass(false);
			CacheInteractionKey(false);
			RefreshInteractableData();
		}));
}

#undef LOCTEXT_NAMESPACE

