// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
struct FEI_InteractableData;

struct FEI_InteractorDetectionPipeline
{
	static void UpdateDetection(UEI_InteractorComponent& Interactor, float DeltaTime);
	static UEI_InteractableComponent* SelectHoveringInteractable(UEI_InteractorComponent& Interactor);
	static bool PerformLineOfSightTrace(const UEI_InteractorComponent& Interactor, const AActor* TargetActor, const UEI_InteractableComponent* Interactable);
	static bool IsTargetWithinServerReach(
		const UEI_InteractorComponent& Interactor,
		const AActor* OwnerActor,
		const AActor* EffectiveActor,
		const UEI_InteractableComponent* Interactable,
		float MaxReachableDistance);
	static bool IsInteractableReachableByServer(const UEI_InteractorComponent& Interactor, const UEI_InteractableComponent* Interactable);
	static void ReclaimInactiveAutoBridges(UEI_InteractorComponent& Interactor, bool bForceReclaimAll);
	static bool AreInteractableDataEqual(const FEI_InteractableData& A, const FEI_InteractableData& B);
};
