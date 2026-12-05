// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/WidgetComponent.h"
#include "Animation/EI_AnimNotifyState_QTEWindow.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Ports/EI_InteractableInterface.h"
#include "UI/EI_PromptUserWidget.h"
#include "GameplayTagAssetInterface.h"
#include "Tests/EI_InteractionTestHelper.h"
#include "EI_TestInteractionObjects.generated.h"

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestPromptWidget : public UEI_PromptUserWidget
{
	GENERATED_BODY()

public:
	int32 PercentageCallbackCount = 0;
	int32 WidgetInfoCallbackCount = 0;
	int32 LockStateUpdateCount = 0;

	bool IsTestLocked() const { return bIsCurrentlyLocked; }
	const FText& GetTestDenyReason() const { return CachedDenyReason; }
	UEI_InteractableComponent* GetTestBoundInteractable() const { return BoundInteractableComponent.Get(); }
	const TArray<FEI_InteractionOption>& GetTestCachedOptions() const { return CachedInteractionOptions; }

	void GetTestCachedTimedWindow(float& OutStart, float& OutEnd, float& OutSweetStart, float& OutSweetEnd) const
	{
		OutStart = CachedTimedWindowStart;
		OutEnd = CachedTimedWindowEnd;
		OutSweetStart = CachedTimedSweetSpotStart;
		OutSweetEnd = CachedTimedSweetSpotEnd;
	}

	void InvokeTestNativeDestruct() { NativeDestruct(); }

	virtual void UpdateLockState_Implementation(bool bIsLocked, const FText& DenyReason) override
	{
		LockStateUpdateCount++;
		Super::UpdateLockState_Implementation(bIsLocked, DenyReason);
	}

protected:
	virtual void HandlePercentageUpdated(float Percentage, UEI_InteractableComponent* Interactable) override
	{
		PercentageCallbackCount++;
		Super::HandlePercentageUpdated(Percentage, Interactable);
	}

	virtual void HandleWidgetInfoUpdated(UEI_InteractableComponent* Interactable) override
	{
		WidgetInfoCallbackCount++;
		Super::HandleWidgetInfoUpdated(Interactable);
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestInteractionListener : public UObject
{
	GENERATED_BODY()

public:
	int32 LocalCount = 0;
	int32 ServerCount = 0;
	int32 LocalPressCount = 0;
	int32 ServerPressCount = 0;
	int32 LocalHoldCount = 0;
	int32 ServerHoldCount = 0;

	bool bValidatedCalled = false;
	bool bValidatedSuccess = false;

	UFUNCTION()
	void OnInteractCallback(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
	{
		if (bIsLocal) LocalCount++;
		else ServerCount++;
	}

	int32 PlayerInteractCount = 0;

	UFUNCTION()
	void OnPlayerInteractCallback(UEI_InteractableComponent* Interactable)
	{
		PlayerInteractCount++;
	}

	UFUNCTION()
	void OnInteractWithTriggerCallback(
		UEI_InteractorComponent* Interactor,
		UEI_InteractableComponent* Interactable,
		bool bIsLocal,
		EEI_InteractionTriggerType TriggerType,
		FGameplayTag ActionOptionTag)
	{
		if (TriggerType == EEI_InteractionTriggerType::EITT_Press)
		{
			if (bIsLocal) LocalPressCount++;
			else ServerPressCount++;
		}
		else if (TriggerType == EEI_InteractionTriggerType::EITT_Hold)
		{
			if (bIsLocal) LocalHoldCount++;
			else ServerHoldCount++;
		}

		LastTriggerType = TriggerType;
		LastActionOptionTag = ActionOptionTag;
	}

	EEI_InteractionTriggerType LastTriggerType = EEI_InteractionTriggerType::EITT_Press;
	FGameplayTag LastActionOptionTag;

	UFUNCTION()
	void OnValidatedCallback(UEI_InteractableComponent* Interactable, bool bSuccess)
	{
		bValidatedCalled = true;
		bValidatedSuccess = bSuccess;
	}

	TArray<FString>* EventSequence = nullptr;
	bool* bHoverStateDuringUnoverlap = nullptr;

	UFUNCTION()
	void HandleOverlapUpdated(bool bOverlapping, UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Comp)
	{
		if (!EventSequence) return;
		if (bOverlapping)
		{
			EventSequence->Add(TEXT("Overlap_True"));
		}
		else
		{
			if (bHoverStateDuringUnoverlap) *bHoverStateDuringUnoverlap = Comp ? Comp->GetIsBeingHovered() : false;
			EventSequence->Add(TEXT("Overlap_False"));
		}
	}

	UFUNCTION()
	void HandleHoverUpdated(bool bHovering, UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Comp)
	{
		if (!EventSequence) return;
		EventSequence->Add(bHovering ? TEXT("Hover_True") : TEXT("Hover_False"));
	}

	int32 OccupancyChangedCount = 0;
	TWeakObjectPtr<UEI_InteractorComponent> LastOccupier;

	UFUNCTION()
	void OnOccupancyChangedCallback(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Occupier)
	{
		OccupancyChangedCount++;
		LastOccupier = Occupier;
	}

	int32 AligningStartedCount = 0;
	FTransform LastAlignTransform = FTransform::Identity;

	UFUNCTION()
	void OnAligningStartedCallback(UEI_InteractableComponent* Interactable, UEI_InteractorComponent* Interactor, const FTransform& TargetSyncTransform)
	{
		AligningStartedCount++;
		LastAlignTransform = TargetSyncTransform;
	}

	int32 DeniedCount = 0;
	FText LastDenyReason;

	UFUNCTION()
	void OnDeniedCallback(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, const FText& DenyReason)
	{
		DeniedCount++;
		LastDenyReason = DenyReason;
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestResetInputOnInteractListener : public UObject
{
	GENERATED_BODY()

public:
	int32 LocalCount = 0;
	int32 ServerCount = 0;

	UFUNCTION()
	void OnInteractCallback(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal)
	{
		if (bIsLocal) LocalCount++;
		else ServerCount++;

		if (IsValid(Interactor)) Interactor->ResetInteractionInputState();
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestPredictionObject : public UObject
{
	GENERATED_BODY()

public:
	bool bHasPendingPrediction = false;

	void AddPrediction()
	{
		bHasPendingPrediction = true;
	}

	UFUNCTION()
	void OnValidatedCallback(UEI_InteractableComponent* Interactable, bool bSuccess)
	{
		if (!bSuccess) bHasPendingPrediction = false;
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestValidationReasonListener : public UObject
{
	GENERATED_BODY()

public:
	bool bCalled = false;
	bool bAccepted = false;
	FString Reason;

	UFUNCTION()
	void OnValidatedWithReasonCallback(AActor* Target, bool bInAccepted, const FString& InReason)
	{
		bCalled = true;
		bAccepted = bInAccepted;
		Reason = InReason;
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestPhaseListener : public UObject
{
	GENERATED_BODY()

public:
	int32 CallCount = 0;
	EEI_InteractionPhase LastNewPhase = EEI_InteractionPhase::Idle;
	EEI_InteractionPhase LastOldPhase = EEI_InteractionPhase::Idle;

	UFUNCTION()
	void OnPhaseChanged(UEI_InteractableComponent* Comp, EEI_InteractionPhase NewPhase, EEI_InteractionPhase OldPhase)
	{
		CallCount++;
		LastNewPhase = NewPhase;
		LastOldPhase = OldPhase;
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class UEI_TestFailListener : public UObject
{
	GENERATED_BODY()

public:
	int32 ComponentFailCount = 0;
	int32 PlayerFailCount = 0;
	EEI_InteractionTriggerType LastCompTrigger = EEI_InteractionTriggerType::EITT_Press;
	EEI_InteractionTriggerType LastPlayerTrigger = EEI_InteractionTriggerType::EITT_Press;

	UFUNCTION()
	void OnComponentFailed(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, EEI_InteractionTriggerType FailType)
	{
		ComponentFailCount++;
		LastCompTrigger = FailType;
	}

	UFUNCTION()
	void OnPlayerFailed(UEI_InteractorComponent* Interactor, AActor* TargetActor, EEI_InteractionTriggerType FailType)
	{
		PlayerFailCount++;
		LastPlayerTrigger = FailType;
	}
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class AEI_TestInterfaceActor : public AActor, public IEI_InteractableInterface
{
	GENERATED_BODY()

public:
	FEI_InteractableData CustomData;
	bool bCustomCanInteract = true;
	bool bUseCustomQueryResult = false;
	FEI_InteractionQueryResult CustomQueryResult;
	int32 CustomPriority = 10;
	bool bInteracted = false;
	bool bLastIsLocal = false;
	bool bActive = true;
	int32 ExecuteCount = 0;

	virtual FEI_InteractableData EI_GetInteractionData_Implementation() const override { return CustomData; }
	virtual bool EI_CanInteractWith_Implementation(UEI_InteractorComponent* Interactor) const override { return bCustomCanInteract; }
	virtual FEI_InteractionQueryResult EI_QueryInteractable_Implementation(UEI_InteractorComponent* Interactor) const override
	{
		if (bUseCustomQueryResult) return CustomQueryResult;
		return IEI_InteractableInterface::EI_QueryInteractable_Implementation(Interactor);
	}
	virtual void EI_ExecuteInteraction_Implementation(UEI_InteractorComponent* Interactor, bool bIsLocal, EEI_InteractionTriggerType TriggerType) override
	{
		bInteracted = true;
		bLastIsLocal = bIsLocal;
		ExecuteCount++;
	}
	virtual int32 EI_GetInteractablePriority_Implementation() const override { return CustomPriority; }
	virtual bool EI_IsInteractableActive_Implementation() const override { return bActive; }
};

UCLASS(NotBlueprintable, Hidden, HideDropdown, Transient)
class AEI_TestTagPawn : public APawn, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	FGameplayTagContainer OwnedTags;

	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override
	{
		TagContainer.AppendTags(OwnedTags);
	}
	virtual bool HasMatchingGameplayTag(FGameplayTag TagToCheck) const override
	{
		return OwnedTags.HasTag(TagToCheck);
	}
	virtual bool HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override
	{
		return OwnedTags.HasAll(TagContainer);
	}
	virtual bool HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const override
	{
		return OwnedTags.HasAny(TagContainer);
	}
};
