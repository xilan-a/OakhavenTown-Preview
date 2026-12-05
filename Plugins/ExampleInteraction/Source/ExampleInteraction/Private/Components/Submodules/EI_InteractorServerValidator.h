// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/EI_InteractableData.h"

class AActor;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UObject;

struct FEI_InteractorServerValidator
{
	static bool IsValidTriggerType(EEI_InteractionTriggerType TriggerType);
	static bool ValidateSyncProgressParams(float NewInteractionTime);
	static bool CheckServerRpcRateLimit(UEI_InteractorComponent& Interactor);

	static bool DoesTargetMatchServerHold(
		const UEI_InteractorComponent& Interactor,
		const UObject* CurrentTargetObj,
		const UEI_InteractableComponent* Interactable,
		const AActor* EffectiveActor);

	static void ReleaseTargetIfHeld(
		UEI_InteractorComponent& Interactor,
		const UObject* CurrentTargetObj,
		UEI_InteractableComponent* Interactable,
		AActor* EffectiveActor,
		bool bResetPhaseToIdle);

	static void ReleaseAndClearServerHoldTarget(
		UEI_InteractorComponent& Interactor,
		bool bResetPhaseToIdle,
		bool bClearOptionTag);

	static void Server_InteractTarget_Implementation(
		UEI_InteractorComponent& Interactor,
		AActor* TargetActor,
		UEI_InteractableComponent* Interactable,
		EEI_InteractionTriggerType TriggerType,
		FGameplayTag ActionOptionTag);

	static void Server_BeginInteractTarget_Implementation(
		UEI_InteractorComponent& Interactor,
		AActor* TargetActor,
		UEI_InteractableComponent* Interactable,
		FGameplayTag ActionOptionTag);

	static void Server_CancelInteractTarget_Implementation(
		UEI_InteractorComponent& Interactor,
		AActor* TargetActor,
		UEI_InteractableComponent* Interactable,
		FGameplayTag ActionOptionTag);

	static void Server_SyncInteractionProgress_Implementation(
		UEI_InteractorComponent& Interactor,
		UEI_InteractableComponent* Interactable,
		float NewInteractionTime);

	static void RollbackClientPredictedInteraction(
		UEI_InteractorComponent& Interactor,
		AActor* Target,
		UEI_InteractableComponent* Interactable,
		const FString& FailureReason);
};
