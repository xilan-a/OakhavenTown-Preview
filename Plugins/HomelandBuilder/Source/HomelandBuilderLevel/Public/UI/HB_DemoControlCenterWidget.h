// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HBF_FarmingTypes.h"
#include "Widgets/SWidget.h"
#include "HB_DemoControlCenterWidget.generated.h"

class SMultiLineEditableTextBox;
class AParcelRuntimeActor;
class AHB_DemoPlayerController;
class UHB_BuildRequestComponent;

/**
 * Pure C++ Slate-based Full-screen Control Center for the HomelandBuilder showcase.
 * Implements 6 control modules (Held Item, Economy, Time/Weather, Parcel/Authority, Save/Disaster, Teleport/Telemetry).
 */
UCLASS()
class HOMELANDBUILDERLEVEL_API UHB_DemoControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual void BeginDestroy() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	void AppendLogMessage(const FString& Message);

protected:
	// Slate Section Builders
	TSharedRef<SWidget> BuildHeader();
	TSharedRef<SWidget> BuildModule1_HeldItem();
	TSharedRef<SWidget> BuildModule2_Economy();
	TSharedRef<SWidget> BuildModule3_TimeWeather();
	TSharedRef<SWidget> BuildModule4_ParcelAuthority();
	TSharedRef<SWidget> BuildModule5_SaveDisaster();
	TSharedRef<SWidget> BuildModule6_TeleportTelemetry();
	TSharedRef<SWidget> BuildLogViewer();

	// Event Handlers
	FReply HandleCloseClicked();
	FReply HandleSetHeldItem(FGameplayTag ItemTag);
	FReply HandleSetMoney(int32 Amount);
	FReply HandleFillInventory();
	FReply HandleClearInventory();
	void HandleSimulateFullBackpackChanged(ECheckBoxState NewState);
	void HandleSimulateLimit2Changed(ECheckBoxState NewState);

	FReply HandleSelectSeason(EHBF_Season InSeason);
	FReply HandleAdvanceDays(int32 Days);
	FReply HandleAdvanceDaysAbnormal(int32 Days);
	FReply HandleIdempotentAdvanceDay();
	FReply HandleTriggerRain();
	FReply HandleDirectConsoleAdvanceDay();

	FReply HandleToggleParcelEditable();
	FReply HandleCycleParcelOwner();
	FReply HandleToggleOwnershipMatch();
	FReply HandleSetParcelBudget(int32 NewBudget);
	FReply HandleTamperPredictedRevision();
	FReply HandleSendOversizedRuntimeState();
	FReply HandleSendISMRuntimeState();
	FReply HandleDirectPlantVariantTamper();
	FReply HandleBurstPlacementRPCs();
	FReply HandleTestCommandIdReplay();

	FReply HandleSaveAll();
	FReply HandleLoadAll();
	FReply HandleInjectCorruptedSaveAndRestore();

	FReply HandleTeleport(int32 ZoneIndex);
	FReply HandleDumpLayout();
	FReply HandleDumpSnap();
	FReply HandleDumpOrders();
	FReply HandleViewAuditTrail();

	// Helpers
	AHB_DemoPlayerController* GetDemoPC() const;
	AParcelRuntimeActor* ResolveCurrentOrNearbyParcel() const;
	void EnsureLogInitialized();
	void RebuildLogHistoryString();
	void EnsurePlacementResultDelegateBound();
	void UnbindPlacementResultDelegate();

	UFUNCTION()
	void HandlePlacementResultForLog(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision);

private:
	static constexpr int32 MaxLogEntries = 200;

	TSharedPtr<SWidget> RootSlateWidget;
	TSharedPtr<SMultiLineEditableTextBox> LogTextBox;
	TArray<FString> LogEntries;
	FString LogHistory;
	bool bLogInitialized = false;

	EHBF_Season SelectedSeason = EHBF_Season::Spring;
	FHBF_TimeVersion LastIdempotentTimeVersion;
	bool bPlacementResultDelegateBound = false;
	TWeakObjectPtr<UHB_BuildRequestComponent> BoundRequestComponent;
	TSet<FGuid> PendingBurstObjectIds;
	TSet<FGuid> PendingAdminVariantObjectIds;
	int32 BurstPassedBudgetCount = 0;
	int32 BurstRateLimitedCount = 0;
	FString LastBurstThrottledMessage;
};
