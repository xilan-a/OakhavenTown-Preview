// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UDSC_BedActor.generated.h"

class UActorComponent;
class USceneComponent;
class UStaticMeshComponent;
class APawn;
class APlayerController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUDSC_OnBedInteractedSignature, class AUDSC_BedActor*, BedActor, APlayerController*, PlayerController);

/**
 * Interactive Bed Actor for UDSController sleep & day-advancement workflows.
 * Maintains zero hard dependency on ExampleInteraction or HomelandBuilder while
 * preserving identical component names (SceneRoot, RootMeshComponent, BedInteractableComponent)
 * and PlacedObjectId for seamless CoreRedirects and layout rendering.
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup=("UDSController"))
class UDSCONTROLLER_API AUDSC_BedActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_BedActor();

	virtual void PostInitializeComponents() override;
	virtual void OnConstruction(const FTransform& Transform) override;

#if WITH_EDITOR
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif

	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	const FGuid& GetPlacedObjectId() const { return PlacedObjectId; }

	/** Resolves this bed's placed-object GUID locally (including attach-parent lookup when nested). */
	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	FGuid ResolvePlacedObjectId() const;

	UFUNCTION(BlueprintCallable, Category="UDSC|Bed")
	void SetPlacedObjectId(const FGuid& InId) { PlacedObjectId = InId; }

	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	USceneComponent* GetSceneRoot() const { return SceneRoot; }

	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	UStaticMeshComponent* GetRootMeshComponent() const { return RootMeshComponent; }

	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	USceneComponent* GetBedInteractableComponent() const { return BedInteractableComponent; }

	/** Calculates the world-space wake-up transform next to this bed. */
	UFUNCTION(BlueprintPure, Category="UDSC|Bed")
	FTransform GetWakeUpWorldTransform() const;

	/** Resolves a verified collision-free, escapable world wake-up transform for TargetPawn (falling back to FallbackStandingTransform). */
	FTransform ResolveSafeWakeUpWorldTransform(const APawn* TargetPawn, const FTransform* FallbackStandingTransform = nullptr) const;

	UPROPERTY(BlueprintAssignable, Category="UDSC|Bed|Events")
	FUDSC_OnBedInteractedSignature OnBedInteracted;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void HandleInteract(
		UActorComponent* Interactor,
		USceneComponent* Interactable,
		bool bIsLocal);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Bed")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Bed")
	TObjectPtr<UStaticMeshComponent> RootMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Bed")
	TObjectPtr<USceneComponent> BedInteractableComponent;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="UDSC|Bed")
	FGuid PlacedObjectId;

public:
	/** Wake-up local location offset relative to the bed actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Bed")
	FVector WakeLocOffset = FVector(0.0f, 110.0f, 50.0f);

	/** Wake-up local rotation offset relative to the bed actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Bed")
	FRotator WakeRotOffset = FRotator::ZeroRotator;

	/** Interaction priority for ExampleInteraction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Bed")
	int32 InteractPriority = 10;

	/** Localized prompt shown when aiming at the bed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Bed")
	FText InteractionDisplayText;

	/** Localized tooltip shown when aiming at the bed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Bed")
	FText InteractionTooltipText;
};
