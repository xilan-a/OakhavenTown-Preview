// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EI_LevelTelemetryHUDWidget.generated.h"

class UTextBlock;
class UVerticalBox;
class UBorder;
class APawn;
class UEI_InteractorComponent;
class UEI_InteractableComponent;

UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTIONLEVEL_API UEI_LevelTelemetryHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UEI_LevelTelemetryHUDWidget(const FObjectInitializer& ObjectInitializer);

	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void UpdateTelemetry(const FString& HoverTarget, int32 Phase, float Progress, const FString& Occupant);

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void UpdateActiveStationGuide(
		const FString& StationTitle,
		const FString& Instruction,
		const FString& ExpectedResult,
		const FString& LatestResult,
		bool bVerifiedPass);

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void ClearActiveStationGuide();

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void AddLogEntry(const FString& Category, const FString& Message);

	UFUNCTION(BlueprintCallable, Category = "Telemetry")
	void ShowOrderViolationAlert(const FString& AlertMsg);

	UFUNCTION(BlueprintPure, Category = "Telemetry")
	const TArray<FString>& GetRecentLogs() const { return RecentLogs; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> HoverTargetText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> PhaseText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ProgressText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OccupantText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> OrderViolationText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> GuideCardBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GuideTitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GuideInstructionText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GuideExpectedText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GuideLatestResultText;

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> LogListBox;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextBlock>> LogEntryBlocks;

	TWeakObjectPtr<APawn> CachedOwningPawn;
	TWeakObjectPtr<UEI_InteractorComponent> CachedInteractor;
	TWeakObjectPtr<UEI_InteractableComponent> LastHoveredComponent;
	FString LastRenderedTitle;
	FString LastRenderedOccupant;
	FString LastRenderedLatestResult;
	int32 LastRenderedPhase = -1;
	int32 LastRenderedProgressPermille = -1;
	int32 LastRenderedOptionIndex = -1;
	bool bLastRenderedVerifiedPass = false;
	bool bLastRenderedNotifyQTE = false;

	TArray<FString> RecentLogs;
	static const int32 MaxLogEntries = 15;
	bool bWasHoveringLastTick = false;

	void RebuildLogDisplay();
};

using UEI_DemoTelemetryHUDWidget = UEI_LevelTelemetryHUDWidget;
