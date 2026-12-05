// Copyright @Xilan

#include "UI/HBT_TemplateCatalogViewModel.h"

#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Settings/HB_DeveloperSettings.h"
#include "GameFramework/PlayerController.h"
#include "HomelandBuilderLog.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Components/HBT_TemplateRequestComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "UI/HBT_TemplateEntryViewModel.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Ports/IHB_InventoryAdapter.h"

UHBT_TemplateCatalogViewModel::UHBT_TemplateCatalogViewModel()
{
}

bool UHBT_TemplateCatalogViewModel::IsInitialized() const
{
	return PlayerController.IsValid() && Parcel.IsValid();
}

const UObject* UHBT_TemplateCatalogViewModel::ResolveWorldContext() const
{
	if (const APlayerController* PC = PlayerController.Get()) return PC;
	if (const AHBT_TemplateParcelActor* ParcelActor = Parcel.Get()) return ParcelActor;
	return this;
}

void UHBT_TemplateCatalogViewModel::Initialize(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel)
{
	Deinitialize();

	PlayerController = InPlayerController;
	Parcel = InParcel;

	if (!IsValid(InPlayerController) || !IsValid(InParcel))
	{
		UE_LOG(LogHomelandBuilder, Warning,
			TEXT("HBT_TemplateCatalogViewModel::Initialize called with PC=%s Parcel=%s; aborting."),
			*GetNameSafe(InPlayerController), *GetNameSafe(InParcel));
		return;
	}

	BoundParcelId = InParcel->GetParcelDefinition().ParcelId;

	// 解析或创建 RequestComponent。
	RequestComponent = UHBT_TemplateRequestComponent::GetOrCreate(InPlayerController, /*bAddIfMissing*/ true);
	if (UHBT_TemplateRequestComponent* ReqComp = RequestComponent.Get())
	{
		ReqComp->OnOrderResult.AddUniqueDynamic(this, &UHBT_TemplateCatalogViewModel::HandleOrderResult_BP);
	}

	// 解析 Parcel 的 OrderReplicationComponent 并绑定 Native 多播。
	if (UHBT_OrderReplicationComponent* OrderComp = InParcel->FindComponentByClass<UHBT_OrderReplicationComponent>())
	{
		OrderComponent = OrderComp;
		OrderChangedHandle = OrderComp->OnOrderChangedNative.AddUObject(this, &UHBT_TemplateCatalogViewModel::HandleOrderChanged);
		SyncOrderFields(OrderComp->GetOrder());
	}

	// 解析玩家金钱与监听金钱/背包变动（按 WorldContext 隔离 Multi-PIE）。
	const UObject* WorldContext = ResolveWorldContext();
	if (TSharedPtr<IHB_InventoryAdapter> Adapter = FHB_BridgeRegistry::GetInventoryAdapter(WorldContext))
	{
		BoundInventoryAdapter = Adapter;
		PlayerMoney = Adapter->GetPlayerMoney(InPlayerController);
		MoneyChangedHandle = Adapter->BindOnMoneyChanged(
			InPlayerController, FSimpleDelegate::CreateUObject(this, &UHBT_TemplateCatalogViewModel::HandleMoneyChanged));
		InventoryChangedHandle = Adapter->BindOnInventoryChanged(
			InPlayerController, FSimpleDelegate::CreateUObject(this, &UHBT_TemplateCatalogViewModel::RefreshAvailability));
	}

	// 同步 Parcel 显示名。
	const FText DisplayName = InParcel->GetParcelDefinition().DisplayName;
	if (!DisplayName.EqualTo(ParcelDisplayName))
	{
		ParcelDisplayName = DisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetParcelDisplayName);
	}

	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPlayerMoney);

	RebuildEntries();
	RefreshAvailability();
	OnPanelStateChanged.Broadcast();
}

void UHBT_TemplateCatalogViewModel::Deinitialize()
{
	if (UHBT_TemplateRequestComponent* ReqComp = RequestComponent.Get())
	{
		ReqComp->OnOrderResult.RemoveDynamic(this, &UHBT_TemplateCatalogViewModel::HandleOrderResult_BP);
	}
	RequestComponent.Reset();

	if (UHBT_OrderReplicationComponent* OrderComp = OrderComponent.Get(); OrderComp && OrderChangedHandle.IsValid())
	{
		OrderComp->OnOrderChangedNative.Remove(OrderChangedHandle);
	}
	OrderChangedHandle.Reset();
	OrderComponent.Reset();

	TSharedPtr<IHB_InventoryAdapter> Adapter = BoundInventoryAdapter.Pin();
	if (!Adapter.IsValid()) Adapter = FHB_BridgeRegistry::GetInventoryAdapter(ResolveWorldContext());
	if (Adapter.IsValid())
	{
		if (MoneyChangedHandle.IsValid())
		{
			Adapter->UnbindOnMoneyChanged(PlayerController.Get(), MoneyChangedHandle);
		}
		if (InventoryChangedHandle.IsValid())
		{
			Adapter->UnbindOnInventoryChanged(PlayerController.Get(), InventoryChangedHandle);
		}
	}
	BoundInventoryAdapter.Reset();
	MoneyChangedHandle.Reset();
	InventoryChangedHandle.Reset();

	PlayerController.Reset();
	Parcel.Reset();
	BoundParcelId = FParcelId();

	Entries.Reset();
	SelectedEntry = nullptr;
}

void UHBT_TemplateCatalogViewModel::BeginDestroy()
{
	Deinitialize();
	OnCatalogRebuilt.Clear();
	OnPanelStateChanged.Clear();
	Super::BeginDestroy();
}

void UHBT_TemplateCatalogViewModel::RebuildEntries()
{
	Entries.Reset();
	SelectedEntry = nullptr;

	AHBT_TemplateParcelActor* ParcelActor = Parcel.Get();
	if (!ParcelActor)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetEntries);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetSelectedEntry);
		OnCatalogRebuilt.Broadcast();
		return;
	}

	const UObject* WorldContext = ResolveWorldContext();
	UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(WorldContext);
	if (!Registry)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_CatalogVM: registry unavailable on RebuildEntries."));
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetEntries);
		OnCatalogRebuilt.Broadcast();
		return;
	}

	const TArray<UHBT_TemplateAssetDefinition*> Candidates = Registry->GetCandidatesForParcel(ParcelActor->GetParcelDefinition());
	Entries.Reserve(Candidates.Num());
	for (UHBT_TemplateAssetDefinition* Def : Candidates)
	{
		if (!Def) continue;
		UHBT_TemplateEntryViewModel* Entry = NewObject<UHBT_TemplateEntryViewModel>(this);
		Entry->SetTemplateDefinition(Def);
		Entry->RefreshFromActiveConfig(WorldContext);
		Entries.Add(Entry);
	}

	RefreshAvailability();
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetEntries);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetSelectedEntry);
	OnCatalogRebuilt.Broadcast();
}

void UHBT_TemplateCatalogViewModel::RefreshAvailability()
{
	const UObject* WorldContext = ResolveWorldContext();
	const bool bOccupied = ParcelIsOccupied();
	for (UHBT_TemplateEntryViewModel* Entry : Entries)
	{
		if (!Entry) continue;
		Entry->RefreshFromActiveConfig(WorldContext);
		Entry->SetParcelOccupied(bOccupied);
		Entry->SetAffordable(CanAffordTemplate(Entry->GetTemplateDefinition()));
	}

	const ESlateVisibility NewCancelVis = GetCancelButtonVisibility();
	const ESlateVisibility NewRepairVis = GetRepairButtonVisibility();
	bool bVisibilityChanged = false;
	if (NewCancelVis != CachedCancelButtonVisibility)
	{
		CachedCancelButtonVisibility = NewCancelVis;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCancelButtonVisibility);
		bVisibilityChanged = true;
	}
	if (NewRepairVis != CachedRepairButtonVisibility)
	{
		CachedRepairButtonVisibility = NewRepairVis;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetRepairButtonVisibility);
		bVisibilityChanged = true;
	}
	if (bVisibilityChanged) OnPanelStateChanged.Broadcast();
}

bool UHBT_TemplateCatalogViewModel::ParcelIsOccupied() const
{
	if (UHBT_OrderReplicationComponent* OrderComp = OrderComponent.Get())
	{
		return OrderComp->HasActiveOrder();
	}
	return false;
}

bool UHBT_TemplateCatalogViewModel::CanAffordTemplate(const UHBT_TemplateAssetDefinition* Definition) const
{
	if (!Definition) return false;
	APlayerController* PC = PlayerController.Get();
	if (!PC) return false;

	const UObject* WorldContext = ResolveWorldContext();
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(WorldContext);
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem) return false;

	const int32 EffectiveMoney = UHBT_TemplateAuthorityService::ComputeEffectiveMoneyCost(Definition, WorldContext);
	TArray<FHBT_ResourceRequirement> EffectiveResources;
	UHBT_TemplateAuthorityService::ComputeEffectiveResources(Definition, EffectiveResources, WorldContext);

	if (!ActiveConfig.TemplateConstruction.bEnableTemplateResourceCost || (EffectiveMoney <= 0 && EffectiveResources.IsEmpty()))
	{
		return true;
	}

	TSharedPtr<IHB_InventoryAdapter> Adapter = FHB_BridgeRegistry::GetInventoryAdapter(WorldContext);
	if (!Adapter) return false;

	TArray<FHB_InventoryResourceRequirement> Requirements;
	Requirements.Reserve(EffectiveResources.Num());
	for (const FHBT_ResourceRequirement& Req : EffectiveResources)
	{
		if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
		FHB_InventoryResourceRequirement InvReq;
		InvReq.ItemTag = Req.ItemTag;
		InvReq.Count = Req.Count;
		Requirements.Add(InvReq);
	}

	return Adapter->HasTemplateResources(PC, Requirements, EffectiveMoney);
}

void UHBT_TemplateCatalogViewModel::SetSelectedEntry(UHBT_TemplateEntryViewModel* InSelected)
{
	if (SelectedEntry == InSelected)
	{
		return;
	}
	if (SelectedEntry)
	{
		SelectedEntry->SetSelected(false);
	}
	SelectedEntry = InSelected;
	if (SelectedEntry)
	{
		SelectedEntry->SetSelected(true);
	}
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetSelectedEntry);
}

void UHBT_TemplateCatalogViewModel::RequestPlaceOrder(UHBT_TemplateEntryViewModel* Entry)
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_VM: RequestPlaceOrder entry=%s req=%s parcel=%s"), *GetNameSafe(Entry), *GetNameSafe(RequestComponent.Get()), *GetNameSafe(Parcel.Get()));
	if (!Entry) return;
	UHBT_TemplateRequestComponent* ReqComp = RequestComponent.Get();
	AHBT_TemplateParcelActor* ParcelActor = Parcel.Get();
	if (!ReqComp || !ParcelActor)
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("HBT_VM: RequestPlaceOrder aborted: ReqComp=%s ParcelActor=%s"), *GetNameSafe(ReqComp), *GetNameSafe(ParcelActor));
		return;
	}

	SetSelectedEntry(Entry);
	const FParcelId ParcelId = ParcelActor->GetParcelDefinition().ParcelId;
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_VM: -> SubmitPlaceOrder parcel=%s template=%s"), *ParcelId.Value.ToString(), *Entry->GetTemplateAssetId().ToString());
	ReqComp->SubmitPlaceOrder(ParcelId, Entry->GetTemplateAssetId());
}

void UHBT_TemplateCatalogViewModel::RequestCancelOrder()
{
	UHBT_TemplateRequestComponent* ReqComp = RequestComponent.Get();
	AHBT_TemplateParcelActor* ParcelActor = Parcel.Get();
	if (!ReqComp || !ParcelActor)
	{
		return;
	}
	const FParcelId ParcelId = ParcelActor->GetParcelDefinition().ParcelId;
	ReqComp->SubmitCancelOrder(ParcelId);
}

void UHBT_TemplateCatalogViewModel::RequestRepairOrder()
{
	UHBT_TemplateRequestComponent* ReqComp = RequestComponent.Get();
	AHBT_TemplateParcelActor* ParcelActor = Parcel.Get();
	if (!ReqComp || !ParcelActor) return;
	const FParcelId ParcelId = ParcelActor->GetParcelDefinition().ParcelId;
	ReqComp->SubmitRepairOrder(ParcelId);
}

FText UHBT_TemplateCatalogViewModel::GetOrderStateDisplayName() const
{
	switch (CurrentOrderState)
	{
	case EHBT_OrderState::None:
		return NSLOCTEXT("HomelandBuilder", "OrderState_None", "未开工");
	case EHBT_OrderState::Building:
		return NSLOCTEXT("HomelandBuilder", "OrderState_Building", "施工中");
	case EHBT_OrderState::Completed:
		return NSLOCTEXT("HomelandBuilder", "OrderState_Completed", "已完工");
	case EHBT_OrderState::RepairNeeded:
		return NSLOCTEXT("HomelandBuilder", "OrderState_RepairNeeded", "需修复");
	default:
		return FText::GetEmpty();
	}
}

void UHBT_TemplateCatalogViewModel::HandleOrderResult(const FParcelId& ParcelId, const FHBT_TemplateResult& Result)
{
	const FParcelId EffectiveBoundParcelId = Parcel.IsValid() ? Parcel->GetParcelDefinition().ParcelId : BoundParcelId;
	if (EffectiveBoundParcelId.IsValid() && ParcelId.IsValid() && ParcelId != EffectiveBoundParcelId) return;

	if (!Result.Message.EqualTo(LastResultMessage))
	{
		LastResultMessage = Result.Message;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetLastResultMessage);
	}
	RefreshAvailability();
	OnPanelStateChanged.Broadcast();
}

void UHBT_TemplateCatalogViewModel::HandleOrderResult_BP(const FParcelId& ParcelId, const FHBT_TemplateResult& Result)
{
	HandleOrderResult(ParcelId, Result);
}

void UHBT_TemplateCatalogViewModel::HandleOrderChanged(UHBT_OrderReplicationComponent* /*Component*/, const FHBT_TemplateOrder& NewOrder)
{
	SyncOrderFields(NewOrder);
	RefreshAvailability();
}

void UHBT_TemplateCatalogViewModel::SyncOrderFields(const FHBT_TemplateOrder& Order)
{
	const EHBT_OrderState OldState = CurrentOrderState;
	const bool bOldActive = bHasActiveOrder;

	const bool bActive = Order.IsActive();
	if (bActive != bHasActiveOrder)
	{
		bHasActiveOrder = bActive;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(HasActiveOrder);
	}
	if (CurrentOrderState != Order.State)
	{
		CurrentOrderState = Order.State;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentOrderState);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetOrderStateDisplayName);
	}
	if (CurrentDaysRemaining != Order.DaysRemaining)
	{
		CurrentDaysRemaining = Order.DaysRemaining;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentDaysRemaining);
	}
	if (CurrentDaysTotal != Order.DaysTotal)
	{
		CurrentDaysTotal = Order.DaysTotal;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentDaysTotal);
	}

	// 更新「当前订单展示数据」（在 Building / Completed 状态下供 ActiveOrderPanel 使用）。
	FText NewDisplayName;
	FText NewProgressText;
	int32 NewRefundMoney = 0;
	FText NewRefundText;

	if (Order.IsActive())
	{
		const UObject* WorldContext = ResolveWorldContext();
		float EffectiveRefundRatio = 0.0f;
		int32 BaseMoneyForRefund = 0;
		TArray<FHBT_ResourceRequirement> BaseResourcesForRefund;
		const UHBT_TemplateAssetDefinition* ActiveDef = nullptr;

		if (UHBT_TemplateRegistry* Registry = UHBT_TemplateRegistry::Get(WorldContext))
		{
			if (UHBT_TemplateAssetDefinition* Def = Registry->FindByAssetId(Order.TemplateAssetId))
			{
				ActiveDef = Def;
				NewDisplayName = Def->DisplayName;
			}
		}
		EffectiveRefundRatio = UHBT_TemplateAuthorityService::ComputeEffectiveRefundRatio(ActiveDef, WorldContext);

		if (Order.bHasPaidSnapshot)
		{
			BaseMoneyForRefund = FMath::Max(0, Order.PaidMoney);
			BaseResourcesForRefund = Order.PaidResources;
		}
		else if (ActiveDef)
		{
			BaseMoneyForRefund = UHBT_TemplateAuthorityService::ComputeEffectiveMoneyCost(ActiveDef, WorldContext);
			UHBT_TemplateAuthorityService::ComputeEffectiveResources(ActiveDef, BaseResourcesForRefund, WorldContext);
		}

		NewRefundMoney = FMath::FloorToInt(static_cast<float>(BaseMoneyForRefund) * EffectiveRefundRatio);
		NewProgressText = FText::Format(
			NSLOCTEXT("HomelandBuilder", "OrderProgressFormat", "{0} / {1}"),
			FText::AsNumber(Order.DaysTotal - Order.DaysRemaining),
			FText::AsNumber(Order.DaysTotal));
		const FText RefundSummary = (ActiveDef || Order.bHasPaidSnapshot)
			? UHBT_TemplateEntryViewModel::FormatCostSummary(NewRefundMoney, BaseResourcesForRefund, EffectiveRefundRatio, false)
			: FText::Format(NSLOCTEXT("HomelandBuilder", "OrderRefundMoneyOnlyFormat", "{0} 金币"), FText::AsNumber(NewRefundMoney));
		NewRefundText = FText::Format(
			NSLOCTEXT("HomelandBuilder", "OrderRefundFormat", "取消可退还 {0}"),
			RefundSummary);
	}

	if (!NewDisplayName.EqualTo(CurrentOrderDisplayName))
	{
		CurrentOrderDisplayName = NewDisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentOrderDisplayName);
	}
	if (!NewProgressText.EqualTo(CurrentOrderProgressText))
	{
		CurrentOrderProgressText = NewProgressText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentOrderProgressText);
	}
	if (CurrentOrderRefundMoney != NewRefundMoney)
	{
		CurrentOrderRefundMoney = NewRefundMoney;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentOrderRefundMoney);
	}
	if (!NewRefundText.EqualTo(CurrentOrderRefundText))
	{
		CurrentOrderRefundText = NewRefundText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCurrentOrderRefundText);
	}

	const ESlateVisibility NewCancelVis = GetCancelButtonVisibility();
	const ESlateVisibility NewRepairVis = GetRepairButtonVisibility();
	const bool bCancelVisChanged = (NewCancelVis != CachedCancelButtonVisibility);
	const bool bRepairVisChanged = (NewRepairVis != CachedRepairButtonVisibility);
	CachedCancelButtonVisibility = NewCancelVis;
	CachedRepairButtonVisibility = NewRepairVis;

	// State / HasActiveOrder / 按钮开关变化时一并通知 Visibility getter。
	if (OldState != CurrentOrderState || bOldActive != bHasActiveOrder)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCatalogVisibility);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetActiveOrderVisibility);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCancelButtonVisibility);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetRepairButtonVisibility);
	}
	else
	{
		if (bCancelVisChanged) UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetCancelButtonVisibility);
		if (bRepairVisChanged) UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetRepairButtonVisibility);
	}

	OnPanelStateChanged.Broadcast();
}

ESlateVisibility UHBT_TemplateCatalogViewModel::GetCatalogVisibility() const
{
	return (CurrentOrderState == EHBT_OrderState::None) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

ESlateVisibility UHBT_TemplateCatalogViewModel::GetActiveOrderVisibility() const
{
	return (CurrentOrderState != EHBT_OrderState::None) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

ESlateVisibility UHBT_TemplateCatalogViewModel::GetCancelButtonVisibility() const
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(ResolveWorldContext());
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem
		|| !ActiveConfig.TemplateConstruction.bEnableTemplateOrderCancellation)
	{
		return ESlateVisibility::Collapsed;
	}

	return (CurrentOrderState == EHBT_OrderState::Building
		|| CurrentOrderState == EHBT_OrderState::Completed
		|| CurrentOrderState == EHBT_OrderState::RepairNeeded) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

ESlateVisibility UHBT_TemplateCatalogViewModel::GetRepairButtonVisibility() const
{
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(ResolveWorldContext());
	if (!ActiveConfig.TemplateConstruction.bEnableTemplateSystem
		|| !ActiveConfig.TemplateConstruction.bEnableTemplateOrderRepair)
	{
		return ESlateVisibility::Collapsed;
	}

	return (CurrentOrderState == EHBT_OrderState::RepairNeeded) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}

void UHBT_TemplateCatalogViewModel::HandleMoneyChanged()
{
	APlayerController* PC = PlayerController.Get();
	if (!PC) return;

	if (TSharedPtr<IHB_InventoryAdapter> Adapter = FHB_BridgeRegistry::GetInventoryAdapter(ResolveWorldContext()))
	{
		const int32 NewMoney = Adapter->GetPlayerMoney(PC);
		if (PlayerMoney != NewMoney)
		{
			PlayerMoney = NewMoney;
			UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPlayerMoney);
			RefreshAvailability();
			OnPanelStateChanged.Broadcast();
		}
	}
}
