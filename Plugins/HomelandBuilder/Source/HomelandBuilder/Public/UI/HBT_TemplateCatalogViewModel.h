// Copyright @Xilan

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HBT_TemplateTypes.h"
#include "Components/SlateWrapperTypes.h"
#include "MVVMViewModelBase.h"
#include "UObject/WeakObjectPtr.h"
#include "HBT_TemplateCatalogViewModel.generated.h"

class APlayerController;
class AHBT_TemplateParcelActor;
class UHBT_OrderReplicationComponent;
class UHBT_TemplateAssetDefinition;
class UHBT_TemplateEntryViewModel;
class UHBT_TemplateRequestComponent;
class UHBT_TemplateRegistry;
class IHB_InventoryAdapter;

DECLARE_MULTICAST_DELEGATE(FHBT_OnCatalogRebuilt);
DECLARE_MULTICAST_DELEGATE(FHBT_OnPanelStateChanged);

/**
 * 模板列表的主 ViewModel。
 *
 * 生命周期：
 *  - 由 UI（Widget）在 NativeConstruct 时 NewObject + Initialize(PC, Parcel) 创建；
 *  - Initialize 内部解析 PC 上的 RequestComponent + 主背包 + 当前 Parcel 的 OrderReplicationComponent；
 *  - 每帧（FTickable）刷新 IsAffordable / IsParcelOccupied 派生字段；
 *  - 关闭面板时 Deinitialize 解绑。
 *
 * UI 流程：
 *  - GetEntries() 返回 ListView 用的 TArray<UHBT_TemplateEntryViewModel*>；
 *  - 用户点击卡片 -> RequestPlaceOrder(Entry)；
 *  - 取消按钮 -> RequestCancelOrder()。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateCatalogViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UHBT_TemplateCatalogViewModel();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void Initialize(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void Deinitialize();

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|UI")
	bool IsInitialized() const;

	/** 强制重建 catalog（按 Parcel 过滤）。一般在 Initialize 自动调用。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RebuildEntries();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RefreshAvailability();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RequestPlaceOrder(UHBT_TemplateEntryViewModel* Entry);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RequestCancelOrder();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void RequestRepairOrder();

	// ---- FieldNotify Accessors ----------------------------------------------------------

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	const TArray<UHBT_TemplateEntryViewModel*>& GetEntries() const { return Entries; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	UHBT_TemplateEntryViewModel* GetSelectedEntry() const { return SelectedEntry; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	bool HasActiveOrder() const { return bHasActiveOrder; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	EHBT_OrderState GetCurrentOrderState() const { return CurrentOrderState; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetOrderStateDisplayName() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetCurrentDaysRemaining() const { return CurrentDaysRemaining; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetCurrentDaysTotal() const { return CurrentDaysTotal; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetPlayerMoney() const { return PlayerMoney; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetParcelDisplayName() const { return ParcelDisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetLastResultMessage() const { return LastResultMessage; }

	// ---- Visibility helpers (供 BP MVVM binding 直接驱动控件 Visibility) ------------

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	ESlateVisibility GetCatalogVisibility() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	ESlateVisibility GetActiveOrderVisibility() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	ESlateVisibility GetCancelButtonVisibility() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	ESlateVisibility GetRepairButtonVisibility() const;

	// ---- 当前订单展示数据（Building / Completed 状态下使用）-----------------------

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetCurrentOrderDisplayName() const { return CurrentOrderDisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetCurrentOrderProgressText() const { return CurrentOrderProgressText; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetCurrentOrderRefundMoney() const { return CurrentOrderRefundMoney; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetCurrentOrderRefundText() const { return CurrentOrderRefundText; }

	/** Catalog 重建后触发（UI 用以刷新 ListView）。 */
	FHBT_OnCatalogRebuilt OnCatalogRebuilt;

	/** 订单状态、天数、金钱或提示消息变更时触发（供面板基类同步文本与按钮可见性）。 */
	FHBT_OnPanelStateChanged OnPanelStateChanged;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetSelectedEntry(UHBT_TemplateEntryViewModel* InSelected);

protected:
	virtual void BeginDestroy() override;

	bool CanAffordTemplate(const UHBT_TemplateAssetDefinition* Definition) const;
	bool ParcelIsOccupied() const;

	void HandleOrderResult(const FParcelId& ParcelId, const FHBT_TemplateResult& Result);
	void HandleOrderChanged(UHBT_OrderReplicationComponent* Component, const FHBT_TemplateOrder& NewOrder);

	void SyncOrderFields(const FHBT_TemplateOrder& Order);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHBT_TemplateEntryViewModel>> Entries;

	UPROPERTY(Transient)
	TObjectPtr<UHBT_TemplateEntryViewModel> SelectedEntry;

	UPROPERTY(Transient)
	bool bHasActiveOrder = false;

	UPROPERTY(Transient)
	EHBT_OrderState CurrentOrderState = EHBT_OrderState::None;

	UPROPERTY(Transient)
	int32 CurrentDaysRemaining = 0;

	UPROPERTY(Transient)
	int32 CurrentDaysTotal = 0;

	UPROPERTY(Transient)
	int32 PlayerMoney = 0;

	UPROPERTY(Transient)
	FText ParcelDisplayName;

	UPROPERTY(Transient)
	FText LastResultMessage;

	UPROPERTY(Transient)
	FText CurrentOrderDisplayName;

	UPROPERTY(Transient)
	FText CurrentOrderProgressText;

	UPROPERTY(Transient)
	int32 CurrentOrderRefundMoney = 0;

	UPROPERTY(Transient)
	FText CurrentOrderRefundText;

private:
	UFUNCTION()
	void HandleOrderResult_BP(const FParcelId& ParcelId, const FHBT_TemplateResult& Result);

	void HandleMoneyChanged();
	const UObject* ResolveWorldContext() const;

	TWeakObjectPtr<APlayerController> PlayerController;
	TWeakObjectPtr<AHBT_TemplateParcelActor> Parcel;
	TWeakObjectPtr<UHBT_TemplateRequestComponent> RequestComponent;
	TWeakObjectPtr<UHBT_OrderReplicationComponent> OrderComponent;
	TWeakPtr<IHB_InventoryAdapter> BoundInventoryAdapter;
	FParcelId BoundParcelId;
	ESlateVisibility CachedCancelButtonVisibility = ESlateVisibility::Collapsed;
	ESlateVisibility CachedRepairButtonVisibility = ESlateVisibility::Collapsed;

	FDelegateHandle OrderChangedHandle;
	FDelegateHandle MoneyChangedHandle;
	FDelegateHandle InventoryChangedHandle;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FHBT_TemplateCatalogViewModelRepairStateTest;
#endif
};
