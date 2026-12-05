// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"

class UEI_InteractableComponent;
class UEI_InteractionKey;
class UEI_InteractorComponent;
class UInputAction;

struct FEI_InteractorInputRouter
{
	static void TryBindInteractionInput(UEI_InteractorComponent& Interactor);
	static void UnbindInteractionInput(UEI_InteractorComponent& Interactor);
	static void EnsureFallbackInputMappingForAction(UEI_InteractorComponent& Interactor, const UInputAction* Action);
	static void RemoveFallbackInputMapping(UEI_InteractorComponent& Interactor);
	static UEI_InteractionKey* ResolveKeyForAction(const UEI_InteractorComponent& Interactor, const UInputAction* Action, bool bPressed);
	static const UEI_InteractionKey* ResolveActiveSettingsDefaultKey(const UEI_InteractorComponent& Interactor);
	static bool IsKeyMatching(const UEI_InteractorComponent& Interactor, const UEI_InteractionKey* InputKey, const UEI_InteractionKey* InteractableKey);
	static bool CanAutoInteractHeldKeyOnHover(const UEI_InteractorComponent& Interactor, const UEI_InteractionKey* Key, const UEI_InteractableComponent* Interactable);
	static bool HasUnboundOptionKeys(const UEI_InteractorComponent& Interactor, const UEI_InteractableComponent* Interactable);
};
