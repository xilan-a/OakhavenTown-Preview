// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HBF_FarmingTypes.h"
#include "HB_DemoPlayerController.generated.h"

class AParcelRuntimeActor;
class FHB_DemoStatefulAdapter;
class UHB_BuildRequestComponent;
class UHBT_TemplateRequestComponent;
class UHB_DemoControlCenterWidget;
class UUserWidget;
class IHB_InventoryAdapter;
class IHB_InteractionAdapter;

/**
 * Pure C++ PlayerController for the HomelandBuilder QA showcase level.
 * Features zero Blueprint logic, pre-mounted RPC components, Tab-toggled Slate Control Center,
 * and reflection-decoupled build panel widget management.
 */
UCLASS()
class HOMELANDBUILDERLEVEL_API AHB_DemoPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AHB_DemoPlayerController();

	virtual void SetupInputComponent() override;
	virtual void ReceivedPlayer() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Toggles the full-screen Slate Control Center UI (Tab / F1). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|Demo")
	void ToggleControlCenter();

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|Demo")
	UHB_DemoControlCenterWidget* GetControlCenterWidget() const { return ControlCenterWidgetInstance; }

	// ==================== Server Administrative RPCs for QA Testing ====================

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetParcelBudget(AParcelRuntimeActor* Parcel, int32 NewLimit);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ToggleParcelEditable(AParcelRuntimeActor* Parcel);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_CycleParcelOwner(AParcelRuntimeActor* Parcel);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminAdvanceDay(int32 Days, EHBF_Season Season);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminAdvanceDayWithVersion(const FHBF_TimeVersion& TimeVersion);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminAutoWaterAllSoil();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetParcelEditable(const FParcelId& ParcelId, bool bNewEditable);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetParcelOwner(const FParcelId& ParcelId, FName NewOwnerId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetParcelBudget(const FParcelId& ParcelId, int32 NewBudgetLimit);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSaveAll(const FString& SlotName);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminLoadAll(const FString& SlotName);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminInjectCorruptSaveAndRestore();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetPlayerMoney(int32 NewMoney);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminFillInventory();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminClearInventory();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetSimulateBackpackFull(bool bFull);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetSimulateCapacityLimit2(bool bLimit2);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminSetHeldItemTag(const FGameplayTag& NewTag);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminTeleportToZone(int32 ZoneIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminCycleParcelOwner(const FParcelId& ParcelId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminToggleOwnershipMatch();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminTestCommandIdReplay(const FParcelId& ParcelId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminProbeRuntimeStateUpdate(
		const FParcelId& ParcelId,
		const FPlacedObjectId& ObjectId,
		const TArray<uint8>& Payload,
		const FString& TestLabel);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AdminViewAuditTrail();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestClientStateSync();

	UFUNCTION(Client, Reliable)
	void Client_SyncAdapterState(
		int32 InMoney,
		FGameplayTag InHeldTag,
		bool bInSimFull,
		bool bInSimRestricted,
		int32 InMaxSlots,
		const TArray<FGameplayTag>& InItemTags,
		const TArray<int32>& InItemCounts);

	UFUNCTION(Client, Reliable)
	void Client_SyncFarmingOverview(int32 InDayIndex, EHBF_Season InSeason, int32 InWeatherVersion, int64 InWorldSeed);

	UFUNCTION(Client, Reliable)
	void Client_ReceiveAdminLog(const FString& Message);

	UFUNCTION(Client, Reliable)
	void Client_EndBuildSession();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Components")
	TObjectPtr<UHB_BuildRequestComponent> BuildRequestComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "HomelandBuilder|Components")
	TObjectPtr<UHBT_TemplateRequestComponent> TemplateRequestComponent;

	UPROPERTY(Transient)
	TObjectPtr<UHB_DemoControlCenterWidget> ControlCenterWidgetInstance;

	/** MVVM Build Panel instance instantiated and managed via reflection (zero MVVM header link). */
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> BuildPanelWidgetInstance;

private:
	bool IsDemoAdminAuthorized() const;
	static bool IsValidDemoSlotName(const FString& SlotName);
	void HandleBuildSessionStateChanged(bool bSessionActive);
	void HandleServerAdapterStateMutated(APlayerController* MutatedPC);
	void HandleServerFarmingDayAdvanced(int32 DaysAdvanced);
	void PushAdapterSnapshotToClient();
	void PushFarmingOverviewToClient();
	void EnsureControlCenterWidgetCreated();
	void EnsureBuildPanelWidgetCreated();

	FDelegateHandle BuildSessionStateChangedHandle;
	FDelegateHandle AdapterStateMutatedHandle;
	FDelegateHandle FarmingDayAdvancedHandle;
	bool bControlCenterInputLocked = false;
	bool bRegisteredClientAdapter = false;
	bool bModifiedClientAssetPrefix = false;
	double LastClientStateSyncTime = -10.0;
	TSharedPtr<FHB_DemoStatefulAdapter> ClientOwnedAdapter;
	TSharedPtr<IHB_InventoryAdapter> ClientPrevInventoryAdapter;
	TSharedPtr<IHB_InteractionAdapter> ClientPrevInteractionAdapter;
	FString ClientPrevPreferredAssetPrefix;
};
