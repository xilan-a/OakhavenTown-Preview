// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "EI_LevelControlCenterWidget.generated.h"

class UButton;
class UTextBlock;
class UVerticalBox;
class UHorizontalBox;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API UEI_LevelControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UEI_LevelControlCenterWidget(const FObjectInitializer& ObjectInitializer);

	virtual APlayerController* GetOwningPlayer() const override;
	virtual UWorld* GetWorld() const override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintCallable, Category = "ControlCenter")
	void ToggleVisibilityCustom();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter")
	void ClosePanel();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter")
	void RefreshPanelStatus();

	// Teleport Actions
	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportTo(FVector TargetLocation);

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToHub();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneA();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneB();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneC();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneD();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneE();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Teleport")
	void TeleportToZoneF();

	// Exploit Injection Actions
	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectOwnerMismatchExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectDistanceExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectLoSExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectConeExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectHoldNotInitiatedExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectHoldDurationExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectMashTimedExploit();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Exploit")
	void InjectCrossPlayerFailExploit();

	// Tag & Bot Actions
	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Tags")
	void ToggleTagOnPlayer(UPARAM(meta = (Categories = "Ability,State,Status,Interaction")) const FGameplayTag& InTag);

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Tags")
	void ToggleClearanceAndToolTags();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Tags")
	void ToggleStunnedBlockTag();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Bot")
	void CommandBotOccupyF1();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Bot")
	void CommandBotDisconnectDestroy();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleDetectionMode();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleLineOfSightCheck();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleLoSChannel();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleDebugTraces();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleSuppressionSource(FName SourceName);

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Perception")
	void ToggleCutsceneSuppression();

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Reset")
	void ResetAllWorldStates();

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	UButton* CreateSimpleButton(const FString& TextLabel);
	void RequestInjectExploit(int32 ExploitIndex);

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusHeader;

	TSet<FName> ActiveSuppressionSources;
	bool bDebugTracesEnabled = false;
};

using UEI_DemoControlCenterWidget = UEI_LevelControlCenterWidget;
