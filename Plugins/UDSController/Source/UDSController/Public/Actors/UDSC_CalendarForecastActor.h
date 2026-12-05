// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UDSC_CalendarForecastActor.generated.h"

class UStaticMeshComponent;
class USceneComponent;
class UActorComponent;
class UWidgetComponent;
class UUDSC_CalendarForecastWidget;
class APlayerController;

UENUM(BlueprintType)
enum class EUDSC_CalendarInteractionType : uint8
{
	Press = 0 UMETA(DisplayName = "Press"),
	Hold = 1 UMETA(DisplayName = "Hold")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FUDSC_OnCalendarForecastOpened,
	AUDSC_CalendarForecastActor*, Actor,
	APlayerController*, PlayerController);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FUDSC_OnCalendarForecastClosed,
	AUDSC_CalendarForecastActor*, Actor,
	APlayerController*, PlayerController);

/**
 * World actor representing an interactive calendar or town notice board.
 * Bridges to ExampleInteraction via reflection with zero compile-time dependency.
 * When interacted with locally, opens the calendar forecast UI for the player without server bandwidth overhead.
 */
UCLASS(BlueprintType, Blueprintable)
class UDSCONTROLLER_API AUDSC_CalendarForecastActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_CalendarForecastActor();

	/** Opens the calendar forecast widget for the local player controller. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Calendar")
	void OpenForecastUI(APlayerController* PlayerController);

	/** Closes the active calendar forecast widget if open. */
	UFUNCTION(BlueprintCallable, Category="UDSC|Calendar")
	void CloseForecastUI();

	/** Returns true if the forecast UI is currently displayed on screen. */
	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	bool IsForecastUIOpen() const;

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	USceneComponent* GetInteractableComponent() const { return CalendarInteractableComponent; }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	USceneComponent* GetCalendarInteractableComponent() const { return CalendarInteractableComponent; }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	const FGuid& GetPlacedObjectId() const { return PlacedObjectId; }

	UFUNCTION(BlueprintCallable, Category="UDSC|Calendar")
	void SetPlacedObjectId(const FGuid& InId) { PlacedObjectId = InId; }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	UStaticMeshComponent* GetMeshComponent() const { return BoardMeshComponent; }

	UFUNCTION(BlueprintPure, Category="UDSC|Calendar")
	UWidgetComponent* GetPromptWidgetComponent() const { return PromptWidgetComponent; }

	UPROPERTY(BlueprintAssignable, Category="UDSC|Calendar|Events")
	FUDSC_OnCalendarForecastOpened OnCalendarForecastOpened;

	UPROPERTY(BlueprintAssignable, Category="UDSC|Calendar|Events")
	FUDSC_OnCalendarForecastClosed OnCalendarForecastClosed;

protected:
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Components")
	TObjectPtr<USceneComponent> SceneRootComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Components")
	TObjectPtr<UStaticMeshComponent> BoardMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Components")
	TObjectPtr<USceneComponent> CalendarInteractableComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UDSC|Components")
	TObjectPtr<UWidgetComponent> PromptWidgetComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|UI")
	TSubclassOf<UUDSC_CalendarForecastWidget> ForecastWidgetClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="UDSC|Interaction")
	FText InteractionDisplayText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="UDSC|Interaction")
	FText InteractionTooltipText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="UDSC|Interaction")
	EUDSC_CalendarInteractionType InteractionType = EUDSC_CalendarInteractionType::Press;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="UDSC|Calendar")
	FGuid PlacedObjectId;

private:
	UFUNCTION()
	void HandleInteract(
		UActorComponent* Interactor,
		USceneComponent* Interactable,
		bool bIsLocal);

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_CalendarForecastWidget> ActiveForecastWidget;

	bool bRoutedForecastOpenToController = false;
	TWeakObjectPtr<APlayerController> RoutedController;
	double LastInteractWorldSeconds = -10.0;
};
