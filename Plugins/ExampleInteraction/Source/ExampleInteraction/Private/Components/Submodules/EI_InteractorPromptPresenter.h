// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"

class UEI_InteractableComponent;
class UEI_InteractorComponent;
class ULocalPlayer;
class UUserWidget;

struct FEI_InteractorPromptPresenter
{
	static void TickPresenter(UEI_InteractorComponent& Interactor, float DeltaTime);
	static bool ShouldPresentInteractionPrompt(const UEI_InteractorComponent& Interactor, const UEI_InteractableComponent* Interactable);
	static bool EnsureInteractionPromptPresenter(UEI_InteractorComponent& Interactor, ULocalPlayer* LocalPlayer);
	static void DestroyInteractionPromptPresenter(UEI_InteractorComponent& Interactor);
	static void RequestInteractionPrompt(UEI_InteractorComponent& Interactor, UEI_InteractableComponent* Interactable);
	static void HideInteractionPrompt(UEI_InteractorComponent& Interactor);
	static void CancelPendingInteractionPrompt(UEI_InteractorComponent& Interactor);
	static void HandleInteractionPromptShowDelayElapsed(UEI_InteractorComponent& Interactor);
	static void PresentInteractionPrompt(UEI_InteractorComponent& Interactor, UEI_InteractableComponent* Interactable);
	static void ConfigureInteractionPromptPresenter(UEI_InteractorComponent& Interactor, UEI_InteractableComponent* Interactable);
	static void UnbindInteractionPromptWidget(UEI_InteractableComponent* Interactable, UUserWidget* UserWidget);
	static void StartInteractionPromptFade(UEI_InteractorComponent& Interactor, float TargetOpacity, float Duration);
	static void UpdateInteractionPromptFade(UEI_InteractorComponent& Interactor, float DeltaTime);
	static void ApplyInteractionPromptOpacity(UEI_InteractorComponent& Interactor, float Opacity);
	static void FinalizeHiddenInteractionPrompt(UEI_InteractorComponent& Interactor);
	static float EvaluateInteractionPromptFade(float StartOpacity, float TargetOpacity, float Elapsed, float Duration);
};
