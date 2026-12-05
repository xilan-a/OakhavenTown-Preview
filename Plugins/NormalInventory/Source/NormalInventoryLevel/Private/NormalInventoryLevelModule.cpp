// Copyright @Xilan

#include "NormalInventoryLevelModule.h"
#include "Actors/NI_PickupInteractionComponent.h"
#include "Actors/NI_InventoryInteractionComponent.h"
#include "Actors/NI_ItemBaseActor.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Modules/ModuleManager.h"

void FNormalInventoryLevelModule::StartupModule()
{
	// 1. Register demo fallback interaction component classes ONLY if the host project (e.g. CookerBridge) has not already registered one
	if (!ANI_ItemBaseActor::GetDefaultPickupInteractionComponentClass())
	{
		ANI_ItemBaseActor::SetDefaultPickupInteractionComponentClass(UNI_PickupInteractionComponent::StaticClass());
	}
	if (!ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass())
	{
		ANI_InventoryInteractableActor::SetDefaultInventoryInteractionComponentClass(UNI_InventoryInteractionComponent::StaticClass());
	}

	// 2. Hook prompt suppression request to ExampleInteraction interactor
	PromptSuppressionHandle = UNI_InventoryBaseComponent::OnInventoryPromptSuppressionRequested().AddLambda(
		[](APlayerController* ViewerController, FName Source, bool bSuppressed)
		{
			if (Source.IsNone()) return;
			const APawn* Pawn = IsValid(ViewerController) ? ViewerController->GetPawn() : nullptr;
			if (!IsValid(Pawn) || !Pawn->IsLocallyControlled()) return;

			if (UEI_InteractorComponent* Interactor = Pawn->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->SetInteractionPromptSuppressionSource(Source, bSuppressed);
				Interactor->ResetInteractionInputState();
			}
		});
}

void FNormalInventoryLevelModule::ShutdownModule()
{
	if (PromptSuppressionHandle.IsValid())
	{
		UNI_InventoryBaseComponent::OnInventoryPromptSuppressionRequested().Remove(PromptSuppressionHandle);
		PromptSuppressionHandle.Reset();
	}

	if (ANI_ItemBaseActor::GetDefaultPickupInteractionComponentClass() == UNI_PickupInteractionComponent::StaticClass())
	{
		ANI_ItemBaseActor::SetDefaultPickupInteractionComponentClass(nullptr);
	}

	if (ANI_InventoryInteractableActor::GetDefaultInventoryInteractionComponentClass() == UNI_InventoryInteractionComponent::StaticClass())
	{
		ANI_InventoryInteractableActor::SetDefaultInventoryInteractionComponentClass(nullptr);
	}
}

IMPLEMENT_MODULE(FNormalInventoryLevelModule, NormalInventoryLevel)
