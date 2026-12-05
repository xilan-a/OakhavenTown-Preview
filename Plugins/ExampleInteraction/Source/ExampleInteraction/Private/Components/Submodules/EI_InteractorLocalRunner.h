// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/EI_InteractableData.h"

class UEI_InteractableComponent;
class UEI_InteractionKey;
class UEI_InteractorComponent;

struct FEI_InteractorLocalRunner
{
	static bool IsInteractionTriggerAllowed(EEI_InteractionType InteractionType, EEI_InteractionTriggerType TriggerType);
	static bool RequiresHeldProgress(EEI_InteractionType InteractionType);
	static void ClearHoverTargetRuntime(UEI_InteractorComponent& Interactor, UEI_InteractableComponent* Target, bool bAllowCancelRpc);
	static void InteractionInput(UEI_InteractorComponent& Interactor, UEI_InteractionKey* Key, bool bPressed);
	static void ResetInteractionInputState(UEI_InteractorComponent& Interactor);
	static void UpdateInteraction(UEI_InteractorComponent& Interactor, float DeltaTime);
	static bool TryTriggerInteraction(
		UEI_InteractorComponent& Interactor,
		UEI_InteractableComponent* Interactable,
		UEI_InteractionKey* Key,
		EEI_InteractionTriggerType TriggerType,
		FGameplayTag ActionOptionTag);
	static void Local_Interact(
		UEI_InteractorComponent& Interactor,
		UEI_InteractableComponent* Interactable,
		EEI_InteractionTriggerType TriggerType,
		FGameplayTag ActionOptionTag);
	static void HandleHoveringInteractableChanged(UEI_InteractorComponent& Interactor, UEI_InteractableComponent* PreviousHoveringInteractable);
	static void SetSelectedOptionIndex(UEI_InteractorComponent& Interactor, int32 InIndex);
	static void CycleInteractionOption(UEI_InteractorComponent& Interactor, bool bForward);
};
