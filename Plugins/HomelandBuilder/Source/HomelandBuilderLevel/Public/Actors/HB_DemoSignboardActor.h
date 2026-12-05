// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "HB_DemoSignboardActor.generated.h"

class USceneComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class USphereComponent;
class UGameViewportClient;
class SWidget;

UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoSignboardActor : public AActor, public IHB_InteractableTarget
{
	GENERATED_BODY()

public:
	AHB_DemoSignboardActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	//~ Begin IHB_InteractableTarget
	virtual bool CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const override;
	virtual void ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag) override;
	virtual void NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag) override;
	//~ End IHB_InteractableTarget

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Demo")
	void RefreshVisualDisplay();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Demo")
	void ToggleHUDDetailCard(bool bShow);

protected:
	UFUNCTION()
	void OnProximityBeginOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnProximityEndOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<UStaticMeshComponent> BaseMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<UTextRenderComponent> TitleTextComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<UTextRenderComponent> StepsTextComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<UTextRenderComponent> ResultsTextComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Signboard")
	TObjectPtr<USphereComponent> ProximityTrigger;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Signboard", meta=(MultiLine=true))
	FText ZoneTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Signboard")
	TArray<FText> ExecutionSteps;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Signboard")
	TArray<FText> ExpectedResults;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Signboard")
	float ProximityRadius = 350.0f;

private:
	TSharedPtr<SWidget> HUDDetailWidget;
	TWeakObjectPtr<UGameViewportClient> BoundViewportClient;
	bool bDetailWidgetVisible = false;
};
