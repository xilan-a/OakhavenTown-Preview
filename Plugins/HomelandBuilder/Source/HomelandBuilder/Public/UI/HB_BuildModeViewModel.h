// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "MVVMViewModelBase.h"
#include "Tickable.h"
#include "UObject/WeakObjectPtr.h"
#include "HB_BuildModeViewModel.generated.h"

class APlayerController;
class IHB_InventoryAdapter;
class UBuildingAssetDefinition;
class UHB_AssetCatalogEntryViewModel;
class UHB_BuildModeSubsystem;
class UInputAction;

DECLARE_MULTICAST_DELEGATE(FHB_OnAssetCatalogRebuilt);
DECLARE_MULTICAST_DELEGATE_OneParam(FHB_OnSessionModeChanged, const FText& /*NewModeText*/);

/**
 * Main ViewModel that drives the HomelandBuilder build panel UI.
 *
 * Responsibilities:
 *   - Mirror the live state of the player's UHB_BuildModeSubsystem (mode active, current asset, parcel,
 *     placement validation, undo/redo availability, pending command count) into FieldNotify-friendly fields.
 *   - Maintain the asset catalog as a list of UHB_AssetCatalogEntryViewModel (consumed by UListView).
 *   - Expose Request* methods callable from BindWidget buttons or Blueprint for confirm / cancel / undo /
 *     redo / rotate / select-asset, all of which forward to the subsystem.
 *
 * The ViewModel is FTickable while initialized so it can poll the subsystem each frame and broadcast
 * UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED only when a value actually changes. This keeps the BuildModeSubsystem
 * itself unchanged while still giving the UI push-style updates.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_BuildModeViewModel : public UMVVMViewModelBase, public FTickableGameObject
{
	GENERATED_BODY()

public:
	UHB_BuildModeViewModel();

	// ---- Lifecycle --------------------------------------------------------------------------------------------------

	/** Binds the ViewModel to a live build mode subsystem. Call from the owning widget once it knows its LocalPlayer. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void Initialize(UHB_BuildModeSubsystem* InSubsystem);

	/**
	 * 绑定到玩家的建造背包。通过 Adapter 监听其变动，
	 * 自动从中拉取所有"具有 InventoryItemTag 映射"的 BuildingAssetDefinition 进 catalog。
	 * 调用顺序：Initialize → BindBuildingInventory；可重复调用以重绑。
	 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void BindBuildingInventory(APlayerController* InPC);

	/** 解除背包绑定（仅停止监听，不清空 catalog）。 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void UnbindBuildingInventory();

	/** Releases all references held by this ViewModel. Called automatically on BeginDestroy as well. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void Deinitialize();

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|UI")
	bool IsInitialized() const;

	/** Forces an immediate synchronization pass from the bound UHB_BuildModeSubsystem. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RefreshState();

	// ---- Asset catalog ----------------------------------------------------------------------------------------------

	/** Replaces the asset catalog. Recreates entry view models and updates selection. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetAssetCatalog(const TArray<UBuildingAssetDefinition*>& InAssets);

	/** 从 UHB_BuildAssetRegistry / 演示资产集加载所有建造资产并填充目录（沙盒 / 演示 / 背包未绑定时使用）。 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void PopulateCatalogFromAssetRegistry();

	/** Clears the asset catalog. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void ClearAssetCatalog();

	// ---- Player request methods (called from BindWidget buttons) ----------------------------------------------------

	/** Selects an entry as the active build asset and starts build mode if not already active. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestSelectAsset(UHB_AssetCatalogEntryViewModel* Entry);

	/** Starts build mode with the given asset (bypasses the catalog). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestStartBuildMode(UBuildingAssetDefinition* InAssetDefinition);

	/** Stops build mode. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestStopBuildMode();

	/** 退出建造会话（俯视相机 + 角色冻结状态）。等价于按 ExitBuildSessionAction。供 UI 关闭按钮调用。 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestExitBuildSession();

	/** Submits the currently previewed placement command to the authority. Returns false if validation fails. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	bool RequestConfirmPlacement();

	/** Pops the last command from the history. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	bool RequestUndo();

	/** Re-applies the last undone command. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	bool RequestRedo();

	/** Rotates the preview by the configured yaw step (clockwise when positive). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestRotateClockwise();

	/**
	 * 切换拆除模式（开/关）。Demolish 按钮点击转发；与 IA(Demolish) 行为一致。
	 * 不复制：本地 Subsystem 切换状态，进入后左键拆除当前光标命中的已放置物体。
	 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestToggleDemolish();

	/** 切换剖切（透视天花板与外墙）显隐状态。可在 UI 或按键触发，方便玩家查看与拆除天花板。 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestToggleCutaway();

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|UI")
	bool IsCutawayEnabled() const;

	/** Rotates the preview by an explicit delta in degrees. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RequestRotateBy(float DeltaYawDegrees);

	// ---- FieldNotify accessors --------------------------------------------------------------------------------------

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool IsBuildModeActive() const { return bBuildModeActive; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool IsBuildSessionActive() const { return bBuildSessionActive; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetSessionModeDisplayName() const { return SessionModeDisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	UBuildingAssetDefinition* GetActiveAsset() const { return ActiveAsset; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetActiveAssetDisplayName() const { return ActiveAssetDisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetActiveAssetDescription() const { return ActiveAssetDescription; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool CanPlace() const { return bCanPlace; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetFailureMessage() const { return FailureMessage; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	EBuildValidationResult GetValidationResult() const { return ValidationResult; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FParcelId GetParcelId() const { return ParcelId; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetParcelDisplayName() const { return ParcelDisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	int32 GetBudgetRemaining() const { return BudgetRemaining; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	int32 GetBudgetTotal() const { return BudgetTotal; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	float GetBudgetPercent() const { return BudgetPercent; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	int32 GetPlacedObjectCount() const { return PlacedObjectCount; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetVariantStatusText() const { return VariantStatusText; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	int32 GetPendingCommandCount() const { return PendingCommandCount; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool CanUndo() const { return bCanUndo; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool CanRedo() const { return bCanRedo; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	const TArray<UHB_AssetCatalogEntryViewModel*>& GetAssetCatalogEntries() const { return AssetCatalogEntries; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	UHB_AssetCatalogEntryViewModel* GetSelectedEntry() const { return SelectedEntry; }

	/** Native 事件：catalog 因背包变化（或显式重建）刷新完成时触发。Panel Widget 监听以同步 UListView。 */
	FHB_OnAssetCatalogRebuilt OnAssetCatalogRebuilt;

	/** Native 事件：建造模式状态文本变化时触发。 */
	FHB_OnSessionModeChanged OnSessionModeChanged;

	// ---- FTickableGameObject ---------------------------------------------------------------------------------------

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableInEditor() const override { return false; }
	virtual ETickableTickType GetTickableTickType() const override;

protected:
	virtual void BeginDestroy() override;

	UPROPERTY(Transient)
	bool bBuildModeActive = false;

	UPROPERTY(Transient)
	bool bBuildSessionActive = false;

	UPROPERTY(Transient)
	FText SessionModeDisplayName;

	UPROPERTY(Transient)
	TObjectPtr<UBuildingAssetDefinition> ActiveAsset;

	UPROPERTY(Transient)
	FText ActiveAssetDisplayName;

	UPROPERTY(Transient)
	FText ActiveAssetDescription;

	UPROPERTY(Transient)
	bool bCanPlace = false;

	UPROPERTY(Transient)
	FText FailureMessage;

	UPROPERTY(Transient)
	EBuildValidationResult ValidationResult = EBuildValidationResult::Invalid;

	UPROPERTY(Transient)
	FParcelId ParcelId;

	UPROPERTY(Transient)
	FText ParcelDisplayName;

	UPROPERTY(Transient)
	int32 BudgetRemaining = 0;

	UPROPERTY(Transient)
	int32 BudgetTotal = 0;

	UPROPERTY(Transient)
	float BudgetPercent = 0.f;

	UPROPERTY(Transient)
	int32 PlacedObjectCount = 0;

	UPROPERTY(Transient)
	FText VariantStatusText;

	UPROPERTY(Transient)
	int32 PendingCommandCount = 0;

	UPROPERTY(Transient)
	bool bCanUndo = false;

	UPROPERTY(Transient)
	bool bCanRedo = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHB_AssetCatalogEntryViewModel>> AssetCatalogEntries;

	UPROPERTY(Transient)
	TObjectPtr<UHB_AssetCatalogEntryViewModel> SelectedEntry;

private:
	TWeakObjectPtr<UHB_BuildModeSubsystem> WeakSubsystem;
	TWeakObjectPtr<APlayerController> WeakPlayerController;
	TWeakPtr<IHB_InventoryAdapter> BoundInventoryAdapter;
	FDelegateHandle InventoryChangedHandle;
	mutable TWeakObjectPtr<const UInputAction> CachedCycleVariantAction;
	mutable FText CachedCycleKeyName;
	mutable bool bHasCachedCycleKeyName = false;

	void RefreshAll();
	void RebuildCatalogEntriesInternal(const TArray<UBuildingAssetDefinition*>& InAssets, const TArray<int32>* InQuantities);

	/** 从绑定的建造背包重建 catalog（拉取所有已拥有的 BuildingAssetDefinition + 数量），并 Push 到 ListView。 */
	void RebuildCatalogFromBuildingInventory();

	void HandleInventoryChanged();

	FText BuildVariantStatusForSubsystem(const UHB_BuildModeSubsystem* Subsystem) const;
	FText FormatVariantStatusForAsset(const UHB_BuildModeSubsystem* Subsystem, const UBuildingAssetDefinition* Asset, int32 VariantBits, bool bIncludeAssetPrefix) const;

	void SyncBuildModeActive(bool bInActive);
	void SyncBuildSessionActive(bool bInActive);
	void SyncSessionModeDisplayName(const FText& InDisplayName);
	void SyncActiveAsset(UBuildingAssetDefinition* InAsset);
	void SyncValidation(bool bInCanPlace, EBuildValidationResult InResult, const FText& InFailureMessage);
	void SyncParcel(const FParcelId& InParcelId, const FText& InDisplayName, int32 InBudgetRemaining, int32 InBudgetTotal, int32 InPlacedCount);
	void SyncVariantStatusText(const FText& InVariantStatusText);
	void SyncCommandQueueState(int32 InPending, bool bInCanUndo, bool bInCanRedo);
	void SyncSelectedEntry(UHB_AssetCatalogEntryViewModel* InEntry);
};
