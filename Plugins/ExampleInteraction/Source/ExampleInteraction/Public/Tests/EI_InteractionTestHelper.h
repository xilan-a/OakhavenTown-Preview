// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"

class UEI_InteractionKey;
class UEnhancedInputComponent;
class UInputAction;
class USkeletalMeshComponent;
class UUserWidget;
class UWidgetComponent;

/**
 * Single authoritative test friend accessor shared across ExampleInteraction and ExampleInteractionLevel tests.
 * Keeping one ODR-safe definition prevents Unity Build C2011 redefinition errors and cross-module UB.
 */
struct FEI_InteractionTestHelper
{
	// UEI_InteractableComponent accessors
	static bool& bInteractionActive(UEI_InteractableComponent* Comp) { return Comp->bInteractionActive; }
	static bool& bStartWithInteractionActive(UEI_InteractableComponent* Comp) { return Comp->bStartWithInteractionActive; }
	static float& CurrentInteractionTime(UEI_InteractableComponent* Comp) { return Comp->CurrentInteractionTime; }
	static double& LastInteractionTimeSeconds(UEI_InteractableComponent* Comp) { return Comp->LastInteractionTimeSeconds; }
	static FTimerHandle& CooldownTimerHandle(UEI_InteractableComponent* Comp) { return Comp->CooldownTimerHandle; }
	static FTimerHandle& CompletionTimerHandle(UEI_InteractableComponent* Comp) { return Comp->CompletionTimerHandle; }
	static FTimerHandle& AbortTimerHandle(UEI_InteractableComponent* Comp) { return Comp->AbortTimerHandle; }
	static FTimerHandle& AligningTimerHandle(UEI_InteractableComponent* Comp) { return Comp->AligningTimerHandle; }
	static FTimerHandle& StartingTimerHandle(UEI_InteractableComponent* Comp) { return Comp->StartingTimerHandle; }
	static FTimerHandle& ServerProgressTimerHandle(UEI_InteractableComponent* Comp) { return Comp->ServerProgressTimerHandle; }
	static bool& bIsBeingOverlapped(UEI_InteractableComponent* Comp) { return Comp->bIsBeingOverlapped; }
	static bool& bIsBeingHovered(UEI_InteractableComponent* Comp) { return Comp->bIsBeingHovered; }
	static bool& bIsNotifyDrivenQTE(UEI_InteractableComponent* Comp) { return Comp->bIsNotifyDrivenQTE; }
	static bool& bNotifyQTECompleted(UEI_InteractableComponent* Comp) { return Comp->bNotifyQTECompleted; }
	static double& NotifyQTEStartTimeSeconds(UEI_InteractableComponent* Comp) { return Comp->NotifyQTEStartTimeSeconds; }
	static TObjectPtr<UEI_InteractionKey>& CachedInteractionKey(UEI_InteractableComponent* Comp) { return Comp->CachedInteractionKey; }
	static TSubclassOf<UUserWidget>& InteractionPromptWidgetClass(UEI_InteractableComponent* Comp) { return Comp->InteractionPromptWidgetClass; }
	static float& SmoothedScrubPercentage(UEI_InteractableComponent* Comp) { return Comp->SmoothedScrubPercentage; }
	static float& TargetScrubPercentage(UEI_InteractableComponent* Comp) { return Comp->TargetScrubPercentage; }
	static bool& bHasPendingScrubTarget(UEI_InteractableComponent* Comp) { return Comp->bHasPendingScrubTarget; }
	static TWeakObjectPtr<UEI_InteractorComponent>& CurrentHoveringInteractor(UEI_InteractableComponent* Comp) { return Comp->CurrentHoveringInteractor; }
	static bool& bAllowConcurrentInteractors(UEI_InteractableComponent* Comp) { return Comp->bAllowConcurrentInteractors; }
	static bool& bShowPromptWhenLocked(UEI_InteractableComponent* Comp) { return Comp->bShowPromptWhenLocked; }
	static TWeakObjectPtr<USkeletalMeshComponent>& NotifyMeshComp(UEI_InteractableComponent* Comp) { return Comp->NotifyMeshComp; }
	static float& MaxPromptVisibleAngle(UEI_InteractableComponent* Comp) { return Comp->MaxPromptVisibleAngle; }
	static int32& InteractionPriority(UEI_InteractableComponent* Comp) { return Comp->InteractionPriority; }
	static void CallBeginPlay(UEI_InteractableComponent* Comp) { Comp->BeginPlay(); }
	static void CallEndPlay(UEI_InteractableComponent* Comp, const EEndPlayReason::Type Reason) { Comp->EndPlay(Reason); }

	// UEI_InteractorComponent accessors
	static double& ServerHoldStartTime(UEI_InteractorComponent* Comp) { return Comp->ServerHoldStartTime; }
	static double& ServerCumulativeHoldSeconds(UEI_InteractorComponent* Comp) { return Comp->ServerCumulativeHoldSeconds; }
	static double& ServerLastReleaseTime(UEI_InteractorComponent* Comp) { return Comp->ServerLastReleaseTime; }
	static TWeakObjectPtr<UObject>& ServerHoldTarget(UEI_InteractorComponent* Comp) { return Comp->ServerHoldTarget; }
	static TWeakObjectPtr<UEI_InteractableComponent>& ActiveHoldTarget(UEI_InteractorComponent* Comp) { return Comp->ActiveHoldTarget; }
	static FGameplayTag& ActiveHoldActionOptionTag(UEI_InteractorComponent* Comp) { return Comp->ActiveHoldActionOptionTag; }
	static TMap<TObjectKey<AActor>, double>& ServerActorLastInteractionTimes(UEI_InteractorComponent* Comp) { return Comp->ServerActorLastInteractionTimes; }
	static double& LastMashInputTimeSeconds(UEI_InteractorComponent* Comp) { return Comp->LastMashInputTimeSeconds; }
	static TSet<TObjectKey<const UInputAction>>& BoundInputActions(UEI_InteractorComponent* Comp) { return Comp->BoundInputActions; }
	static TWeakObjectPtr<UEnhancedInputComponent>& BoundInputComponent(UEI_InteractorComponent* Comp) { return Comp->BoundInputComponent; }
	static TObjectPtr<UWidgetComponent>& InteractionPromptPresenter(UEI_InteractorComponent* Comp) { return Comp->InteractionPromptPresenter; }
	static TWeakObjectPtr<UEI_InteractableComponent>& PresentedInteractionPromptTarget(UEI_InteractorComponent* Comp) { return Comp->PresentedInteractionPromptTarget; }
	static FTimerHandle& InteractionPromptShowDelayTimerHandle(UEI_InteractorComponent* Comp) { return Comp->InteractionPromptShowTimerHandle; }
	static FTimerHandle& InteractionPromptShowTimerHandle(UEI_InteractorComponent* Comp) { return Comp->InteractionPromptShowTimerHandle; }
	static TArray<TObjectPtr<UEI_InteractionKey>>& ActiveKeys(UEI_InteractorComponent* Comp) { return Comp->ActiveKeys; }
	static TArray<TObjectPtr<UEI_InteractionKey>>& TriggeredKeys(UEI_InteractorComponent* Comp) { return Comp->TriggeredKeys; }
	static TArray<TObjectPtr<UEI_InteractableComponent>>& OverlappingInteractables(UEI_InteractorComponent* Comp) { return Comp->OverlappingInteractables; }
	static TArray<TObjectPtr<UEI_InteractableComponent>>& PendingOverlappingInteractables(UEI_InteractorComponent* Comp) { return Comp->PendingOverlappingInteractables; }
	static TObjectPtr<UEI_InteractableComponent>& HoveringInteractable(UEI_InteractorComponent* Comp) { return Comp->HoveringInteractable; }
	static TWeakObjectPtr<UEI_InteractableComponent>& PendingInteractionPromptTarget(UEI_InteractorComponent* Comp) { return Comp->PendingInteractionPromptTarget; }
	static bool& bDetectionActive(UEI_InteractorComponent* Comp) { return Comp->bDetectionActive; }
	static bool& bInteractionInputBound(UEI_InteractorComponent* Comp) { return Comp->bInteractionInputBound; }
	static bool& bPendingPresentPromptNextTick(UEI_InteractorComponent* Comp) { return Comp->bPendingPresentPromptNextTick; }
	static bool& bSkipNextInteractionPromptFadeTick(UEI_InteractorComponent* Comp) { return Comp->bSkipNextInteractionPromptFadeTick; }
	static bool& bIsPresentingInteractionPrompt(UEI_InteractorComponent* Comp) { return Comp->bIsPresentingInteractionPrompt; }
	static float& InteractionPromptOpacity(UEI_InteractorComponent* Comp) { return Comp->InteractionPromptOpacity; }
	static TObjectPtr<UEI_InteractionKey>& DefaultInteractionKey(UEI_InteractorComponent* Comp) { return Comp->DefaultInteractionKey; }
	static void CallStartInteractionPromptFade(UEI_InteractorComponent* Comp, float TargetOpacity, float Duration) { Comp->StartInteractionPromptFade(TargetOpacity, Duration); }
	static void CallUpdateInteractionPromptFade(UEI_InteractorComponent* Comp, float DeltaTime) { Comp->UpdateInteractionPromptFade(DeltaTime); }
	static void CallEndPlay(UEI_InteractorComponent* Comp, const EEndPlayReason::Type Reason) { Comp->EndPlay(Reason); }
};

#endif // WITH_DEV_AUTOMATION_TESTS
