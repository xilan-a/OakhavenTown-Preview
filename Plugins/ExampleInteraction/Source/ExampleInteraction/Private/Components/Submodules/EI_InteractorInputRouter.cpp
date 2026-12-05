// Copyright Vinipi Studios 2024. All rights reserved.

#include "Components/Submodules/EI_InteractorInputRouter.h"

#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Data/EI_InteractionKey.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "ExampleInteraction.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Settings/EI_InteractionSettings.h"

void FEI_InteractorInputRouter::UnbindInteractionInput(UEI_InteractorComponent& Interactor)
{
	if (UEnhancedInputComponent* OldEnhancedInput = Interactor.BoundInputComponent.Get())
	{
		OldEnhancedInput->ClearBindingsForObject(&Interactor);
	}
	Interactor.BoundInputActions.Reset();
	Interactor.BoundInputComponent.Reset();
	Interactor.bInteractionInputBound = false;
}

void FEI_InteractorInputRouter::TryBindInteractionInput(UEI_InteractorComponent& Interactor)
{
	if (!Interactor.bAutoBindEnhancedInput)
	{
		UnbindInteractionInput(Interactor);
		return;
	}

	const APawn* OwnerPawn = Cast<APawn>(Interactor.GetOwner());
	if (!IsValid(OwnerPawn) || !OwnerPawn->IsLocallyControlled()) return;

	UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(OwnerPawn->InputComponent);
	if (!IsValid(EnhancedInput)) return;

	if (EnhancedInput != Interactor.BoundInputComponent.Get())
	{
		UnbindInteractionInput(Interactor);
		Interactor.BoundInputComponent = EnhancedInput;
	}

	auto BindKeyAction = [&Interactor, EnhancedInput](const UEI_InteractionKey* Key)
	{
		if (!IsValid(Key)) return;
		const UInputAction* BoundAction = Key->GetInputAction();
		if (!IsValid(BoundAction) || Interactor.BoundInputActions.Contains(BoundAction)) return;

		// 使用 TWeakObjectPtr<const UInputAction> 替代裸 UEI_InteractionKey*，彻底杜绝瞬态 Key 被 GC 后的 UAF 崩溃
		TWeakObjectPtr<const UInputAction> WeakAction(BoundAction);
		EnhancedInput->BindAction(BoundAction, ETriggerEvent::Started, &Interactor, &UEI_InteractorComponent::HandleInputActionPressed, WeakAction);
		EnhancedInput->BindAction(BoundAction, ETriggerEvent::Completed, &Interactor, &UEI_InteractorComponent::HandleInputActionReleased, WeakAction);
		EnhancedInput->BindAction(BoundAction, ETriggerEvent::Canceled, &Interactor, &UEI_InteractorComponent::HandleInputActionReleased, WeakAction);
		Interactor.BoundInputActions.Add(BoundAction);
		Interactor.bInteractionInputBound = true;
		UE_LOG(LogEI, Log, TEXT("交互输入已自绑定：%s（Key：%s）"), *BoundAction->GetPathName(), *Key->GetName());
	};

	if (IsValid(Interactor.DefaultInteractionKey))
	{
		BindKeyAction(Interactor.DefaultInteractionKey);
	}

	const bool bAllowMultiOptions = UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions;

	auto BindInteractableKeys = [&BindKeyAction, bAllowMultiOptions](UEI_InteractableComponent* Comp, bool bRequestPreloadIfMissing)
	{
		if (!IsValid(Comp)) return;
		BindKeyAction(Comp->GetResolvedInteractionKey());
		if (!bAllowMultiOptions) return;

		bool bNeedsPreload = false;
		for (const FEI_InteractionOption& Option : Comp->GetInteractableData().InteractionOptions)
		{
			if (UEI_InteractionKey* OptionKey = Option.InteractionKey.Get())
			{
				BindKeyAction(OptionKey);
			}
			else if (bRequestPreloadIfMissing && !Option.InteractionKey.IsNull())
			{
				bNeedsPreload = true;
			}
		}
		if (bNeedsPreload) Comp->PreloadAssetsAsync();
	};

	if (IsValid(Interactor.HoveringInteractable))
	{
		BindInteractableKeys(Interactor.HoveringInteractable, true);
	}

	for (UEI_InteractableComponent* Comp : Interactor.OverlappingInteractables)
	{
		BindInteractableKeys(Comp, false);
	}

	for (const UEI_InteractionKey* Key : Interactor.ActiveKeys)
	{
		BindKeyAction(Key);
	}
}

bool FEI_InteractorInputRouter::HasUnboundOptionKeys(
	const UEI_InteractorComponent& Interactor,
	const UEI_InteractableComponent* Interactable)
{
	if (!Interactor.bAutoBindEnhancedInput || !IsValid(Interactable)) return false;

	if (const UEI_InteractionKey* PrimaryKey = Interactable->GetResolvedInteractionKey())
	{
		const UInputAction* PrimaryAction = PrimaryKey->GetInputAction();
		if (IsValid(PrimaryAction) && !Interactor.BoundInputActions.Contains(PrimaryAction)) return true;
	}

	if (!UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions) return false;

	for (const FEI_InteractionOption& Option : Interactable->GetInteractableData().InteractionOptions)
	{
		if (const UEI_InteractionKey* OptionKey = Option.InteractionKey.Get())
		{
			const UInputAction* OptionAction = OptionKey->GetInputAction();
			if (IsValid(OptionAction) && !Interactor.BoundInputActions.Contains(OptionAction)) return true;
		}
	}
	return false;
}

void FEI_InteractorInputRouter::EnsureFallbackInputMappingForAction(
	UEI_InteractorComponent& Interactor,
	const UInputAction* Action)
{
	if (!IsValid(Action)) return;
	if (!UEI_InteractionSettings::GetActiveConfig().bEnableDynamicDefaultKeyMapping) return;

	const APawn* OwnerPawn = Cast<APawn>(Interactor.GetOwner());
	if (!IsValid(OwnerPawn) || !OwnerPawn->IsLocallyControlled()) return;

	const APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController());
	if (!IsValid(PC) || !PC->IsLocalController()) return;

	const ULocalPlayer* LP = PC->GetLocalPlayer();
	if (!IsValid(LP)) return;

	UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	if (!IsValid(Subsystem)) return;

	if (!Subsystem->QueryKeysMappedToAction(Action).IsEmpty()) return;

	if (!IsValid(Interactor.ManagedFallbackIMC))
	{
		Interactor.ManagedFallbackIMC = NewObject<UInputMappingContext>(&Interactor, NAME_None, RF_Transient);
	}
	if (!IsValid(Interactor.ManagedFallbackIMC)) return;

	if (!Interactor.ManagedFallbackIMC->HasMappingForInputAction(Action))
	{
		Interactor.ManagedFallbackIMC->MapKey(Action, EKeys::E);
	}

	FModifyContextOptions ModifyOptions;
	ModifyOptions.bForceImmediately = true;

	if (!Subsystem->HasMappingContext(Interactor.ManagedFallbackIMC))
	{
		Subsystem->AddMappingContext(Interactor.ManagedFallbackIMC, 0, ModifyOptions);
	}
	else
	{
		Subsystem->RequestRebuildControlMappings(ModifyOptions);
	}
	Interactor.FallbackIMCSubsystem = Subsystem;
}

void FEI_InteractorInputRouter::RemoveFallbackInputMapping(UEI_InteractorComponent& Interactor)
{
	if (!IsValid(Interactor.ManagedFallbackIMC)) return;

	UEnhancedInputLocalPlayerSubsystem* Subsystem = Interactor.FallbackIMCSubsystem.Get();
	if (!IsValid(Subsystem))
	{
		if (const APawn* OwnerPawn = Cast<APawn>(Interactor.GetOwner()))
		{
			if (const APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController()))
			{
				if (const ULocalPlayer* LP = PC->GetLocalPlayer())
				{
					Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
				}
			}
		}
	}

	if (IsValid(Subsystem) && Subsystem->HasMappingContext(Interactor.ManagedFallbackIMC))
	{
		Subsystem->RemoveMappingContext(Interactor.ManagedFallbackIMC);
	}

	Interactor.ManagedFallbackIMC->UnmapAll();
	Interactor.ManagedFallbackIMC = nullptr;
	Interactor.FallbackIMCSubsystem.Reset();
}

UEI_InteractionKey* FEI_InteractorInputRouter::ResolveKeyForAction(
	const UEI_InteractorComponent& Interactor,
	const UInputAction* Action,
	bool bPressed)
{
	if (!IsValid(Action)) return nullptr;

	// 松手时优先从 ActiveKeys 中匹配，确保即便悬停切换也能准确释放已按下的按键
	if (!bPressed)
	{
		for (UEI_InteractionKey* ActiveKey : Interactor.ActiveKeys)
		{
			if (IsValid(ActiveKey) && ActiveKey->GetInputAction() == Action) return ActiveKey;
		}
	}

	const bool bAllowMultiOptions = UEI_InteractionSettings::GetActiveConfig().bEnableMultiActionOptions;

	if (IsValid(Interactor.HoveringInteractable))
	{
		const FEI_InteractableData& HoverData = Interactor.HoveringInteractable->GetInteractableData();
		if (bAllowMultiOptions && Interactor.SelectedOptionIndex > 0 &&
			Interactor.SelectedOptionIndex <= HoverData.InteractionOptions.Num())
		{
			UEI_InteractionKey* SelectedOptKey = HoverData.InteractionOptions[Interactor.SelectedOptionIndex - 1].InteractionKey.Get();
			if (IsValid(SelectedOptKey) && SelectedOptKey->GetInputAction() == Action) return SelectedOptKey;
		}

		if (bAllowMultiOptions)
		{
			for (const FEI_InteractionOption& Option : HoverData.InteractionOptions)
			{
				UEI_InteractionKey* OptionKey = Option.InteractionKey.Get();
				if (IsValid(OptionKey) && OptionKey->GetInputAction() == Action) return OptionKey;
			}
		}

		UEI_InteractionKey* PrimaryKey = Interactor.HoveringInteractable->GetResolvedInteractionKey();
		if (IsValid(PrimaryKey) && PrimaryKey->GetInputAction() == Action) return PrimaryKey;
	}

	if (IsValid(Interactor.DefaultInteractionKey) && Interactor.DefaultInteractionKey->GetInputAction() == Action)
	{
		return Interactor.DefaultInteractionKey;
	}

	for (const UEI_InteractableComponent* Comp : Interactor.OverlappingInteractables)
	{
		if (!IsValid(Comp)) continue;
		UEI_InteractionKey* PrimaryKey = Comp->GetResolvedInteractionKey();
		if (IsValid(PrimaryKey) && PrimaryKey->GetInputAction() == Action) return PrimaryKey;
		if (bAllowMultiOptions)
		{
			for (const FEI_InteractionOption& Option : Comp->GetInteractableData().InteractionOptions)
			{
				UEI_InteractionKey* OptionKey = Option.InteractionKey.Get();
				if (IsValid(OptionKey) && OptionKey->GetInputAction() == Action) return OptionKey;
			}
		}
	}

	return IsValid(Interactor.DefaultInteractionKey) ? Interactor.DefaultInteractionKey.Get() : nullptr;
}

const UEI_InteractionKey* FEI_InteractorInputRouter::ResolveActiveSettingsDefaultKey(
	const UEI_InteractorComponent& Interactor)
{
	const FEI_FeatureConfig& ActiveConfig = UEI_InteractionSettings::GetActiveConfig();
	const UEI_InteractionSettings* Settings = UEI_InteractionSettings::Get();
	const TSoftObjectPtr<UEI_InteractionKey>& EffectiveSoftKey =
		!ActiveConfig.DefaultInteractionKey.IsNull()
			? ActiveConfig.DefaultInteractionKey
			: (Settings ? Settings->DefaultInteractionKey : ActiveConfig.DefaultInteractionKey);
	const FSoftObjectPath ActiveKeyPath = EffectiveSoftKey.ToSoftObjectPath();

	if (EffectiveSoftKey.IsValid())
	{
		UEI_InteractionKey* Loaded = EffectiveSoftKey.Get();
		Interactor.CachedActiveDefaultKey = Loaded;
		Interactor.CachedActiveDefaultKeyPath = ActiveKeyPath;
		return Loaded;
	}

	if (!ActiveKeyPath.IsNull() && Interactor.CachedActiveDefaultKeyPath == ActiveKeyPath && IsValid(Interactor.CachedActiveDefaultKey))
	{
		return Interactor.CachedActiveDefaultKey.Get();
	}

	if (Settings)
	{
		UEI_InteractionKey* Loaded = Settings->LoadDefaultInteractionKey();
		Interactor.CachedActiveDefaultKey = Loaded;
		Interactor.CachedActiveDefaultKeyPath = ActiveKeyPath;
		return Loaded;
	}

	return nullptr;
}

bool FEI_InteractorInputRouter::IsKeyMatching(
	const UEI_InteractorComponent& Interactor,
	const UEI_InteractionKey* InputKey,
	const UEI_InteractionKey* InteractableKey)
{
	if (InputKey == InteractableKey) return true;

	if (IsValid(InputKey) && IsValid(InteractableKey))
	{
		const UInputAction* InputIA = InputKey->GetInputAction();
		const UInputAction* TargetIA = InteractableKey->GetInputAction();
		if (InputIA && TargetIA && InputIA == TargetIA) return true;
	}

	const UEI_InteractionKey* SettingsDefaultKey = ResolveActiveSettingsDefaultKey(Interactor);
	const UEI_InteractionKey* EffectiveDefault = IsValid(Interactor.DefaultInteractionKey)
		? Interactor.DefaultInteractionKey.Get()
		: SettingsDefaultKey;

	const bool bInputIsDefault = (!IsValid(InputKey) ||
		InputKey == EffectiveDefault ||
		InputKey == Interactor.FallbackDummyKey.Get() ||
		(SettingsDefaultKey != nullptr && InputKey == SettingsDefaultKey));

	const bool bInteractableIsDefault = (!IsValid(InteractableKey) ||
		InteractableKey == EffectiveDefault ||
		InteractableKey == Interactor.FallbackDummyKey.Get() ||
		(SettingsDefaultKey != nullptr && InteractableKey == SettingsDefaultKey));

	if (bInputIsDefault && bInteractableIsDefault) return true;

	const UEI_InteractionKey* EffectiveInputKey = IsValid(InputKey)
		? InputKey
		: (EffectiveDefault ? EffectiveDefault : Interactor.FallbackDummyKey.Get());
	const UEI_InteractionKey* EffectiveInteractableKey = IsValid(InteractableKey)
		? InteractableKey
		: (EffectiveDefault ? EffectiveDefault : Interactor.FallbackDummyKey.Get());
	if (EffectiveInputKey == EffectiveInteractableKey) return true;

	if (IsValid(EffectiveInputKey) && IsValid(EffectiveInteractableKey))
	{
		const UInputAction* InputIA = EffectiveInputKey->GetInputAction();
		const UInputAction* TargetIA = EffectiveInteractableKey->GetInputAction();
		if (InputIA && TargetIA && InputIA == TargetIA) return true;
	}

	return false;
}

bool FEI_InteractorInputRouter::CanAutoInteractHeldKeyOnHover(
	const UEI_InteractorComponent& Interactor,
	const UEI_InteractionKey* Key,
	const UEI_InteractableComponent* Interactable)
{
	if (!IsValid(Key) || !IsValid(Interactable)) return false;

	const UEI_InteractionKey* InteractableKey = Interactable->GetResolvedInteractionKey();
	if (!IsKeyMatching(Interactor, Key, InteractableKey)) return false;

	const FEI_InteractableData& Data = Interactable->GetInteractableData();
	if (Data.HasKeyOverride()) return Data.GetKeyAutoChain();
	if (!Data.InteractionKey.IsNull() && IsValid(InteractableKey)) return InteractableKey->bAutoInteractNewTargetsWhileHeld;

	return Key->bAutoInteractNewTargetsWhileHeld;
}
