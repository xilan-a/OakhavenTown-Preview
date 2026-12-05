// Copyright @Cooker Dev / NormalInventory

#include "UI/NI_DemoControlCenterWidget.h"
#include "Framework/NI_DemoPlayerController.h"
#include "Framework/NI_DemoCharacter.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/WidgetSwitcher.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/EditableTextBox.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/ScrollBox.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_InventoryData.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_InventoryItem.h"
#include "SaveGame/NI_SaveGame.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Solvers/NI_FontUtils.h"
#include "Styling/SlateTypes.h"

namespace
{
	const TArray<FGameplayTag>& GetAllDemoSpawnTags()
	{
		static const TArray<FGameplayTag> Tags = {
			GameItems::Consumables::Potions::Red::Small.GetTag(),
			GameItems::Consumables::Potions::Red::Large.GetTag(),
			GameItems::Consumables::Potions::Blue::Small.GetTag(),
			GameItems::Consumables::Potions::Blue::Large.GetTag(),
			GameItems::Consumables::Potions::Shrink.GetTag(),
			GameItems::Materials::Seed.GetTag(),
			GameItems::Craftables::FireFernFruit.GetTag(),
			GameItems::Craftables::LuminDaisy.GetTag(),
			GameItems::Craftables::ScorchPetalBlossom.GetTag(),
			GameItems::Tools::WateringCan.GetTag(),
			GameItems::Tools::Torch.GetTag(),
			GameItems::Quest::Relic.GetTag(),
			GameItems::Consumables::BuyOnly.GetTag(),
			GameItems::Materials::SellOnlyGold.GetTag(),
			GameItems::Container.GetTag(),
			GameItems::BuildAsset::TestFurniture.GetTag(),
			GameItems::BuildAsset::TestPlant.GetTag(),
			GameItems::Weapons::ExternalSword.GetTag()
		};
		return Tags;
	}

	FGameplayTag ResolveSelectedDemoSpawnTag(const UComboBoxString* Combo)
	{
		const TArray<FGameplayTag>& AllTags = GetAllDemoSpawnTags();
		if (!Combo) return AllTags.Num() > 0 ? AllTags[0] : FGameplayTag();
		const FString Selected = Combo->GetSelectedOption();
		for (const FGameplayTag& Tag : AllTags)
		{
			if (Tag.ToString() == Selected) return Tag;
		}
		const int32 Idx = Combo->GetSelectedIndex();
		if (AllTags.IsValidIndex(Idx)) return AllTags[Idx];
		return AllTags.Num() > 0 ? AllTags[0] : FGameplayTag();
	}

	constexpr int32 MaxAuditLogEntries = 200;

	FString FormatShortInstanceId(const FNI_ItemInstanceId& InstanceId)
	{
		const FString Raw = InstanceId.ToString();
		return Raw.Len() > 8 ? Raw.Left(8) : Raw;
	}
}

namespace NI_DemoColors
{
	static const FLinearColor Cyan(0.0f, 0.9f, 0.93f);
	static const FLinearColor Orange(1.0f, 0.65f, 0.0f);
	static const FLinearColor DarkOrange(1.0f, 0.55f, 0.0f);
	static const FLinearColor Emerald(0.31f, 0.78f, 0.47f);
	static const FLinearColor SkyBlue(0.53f, 0.81f, 0.92f);
	static const FLinearColor Gold(1.0f, 0.84f, 0.0f);
	static const FLinearColor Amber(1.0f, 0.75f, 0.0f);
	static const FLinearColor PaleYellow(1.0f, 1.0f, 0.88f);
	static const FLinearColor Aqua(0.0f, 1.0f, 1.0f);
	static const FLinearColor Magenta(1.0f, 0.0f, 1.0f);
}

UNI_DemoControlCenterWidget::UNI_DemoControlCenterWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UNI_DemoControlCenterWidget::NativeOnInitialized()
{
	if (bIsControlCenterInitialized) return;
	bIsControlCenterInitialized = true;

	Super::NativeOnInitialized();
	SetIsFocusable(true);

	// Top Bar Buttons
	if (Btn_Close)
	{
		Btn_Close->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickClose);
		if (UTextBlock* CloseLabel = Cast<UTextBlock>(Btn_Close->GetContent()))
		{
			CloseLabel->SetText(INVTEXT("关闭面板 [Tab]"));
		}
	}
	if (Btn_Teleport_Spawn) Btn_Teleport_Spawn->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportSpawn);
	if (Btn_Teleport_ZoneA) Btn_Teleport_ZoneA->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneA);
	if (Btn_Teleport_ZoneB) Btn_Teleport_ZoneB->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneB);
	if (Btn_Teleport_ZoneC) Btn_Teleport_ZoneC->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneC);
	if (Btn_Teleport_ZoneD) Btn_Teleport_ZoneD->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneD);
	if (Btn_Teleport_ZoneE) Btn_Teleport_ZoneE->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneE);
	if (Btn_Teleport_ZoneF) Btn_Teleport_ZoneF->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneF);
	if (Btn_Teleport_ZoneG) Btn_Teleport_ZoneG->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneG);
	if (Btn_Teleport_ZoneH) Btn_Teleport_ZoneH->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTeleportZoneH);

	// Tabs
	if (Btn_Tab_Spawner) Btn_Tab_Spawner->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabSpawner);
	if (Btn_Tab_Capacity) Btn_Tab_Capacity->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabCapacity);
	if (Btn_Tab_Durability) Btn_Tab_Durability->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabDurability);
	if (Btn_Tab_MultiInv) Btn_Tab_MultiInv->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabMultiInv);
	if (Btn_Tab_ShopSecurity) Btn_Tab_ShopSecurity->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabShopSecurity);
	if (Btn_Tab_SaveNet) Btn_Tab_SaveNet->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTabSaveNet);

	// Left Panel Buttons
	if (Btn_AddMoney100) Btn_AddMoney100->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickAddMoney100);
	if (Btn_SubMoney100) Btn_SubMoney100->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSubMoney100);
	if (Btn_ClearInventory) Btn_ClearInventory->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickClearInventory);
	if (Btn_FillInventory) Btn_FillInventory->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFillInventory);

	// Tab 0
	if (Slider_SpawnQuantity) Slider_SpawnQuantity->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnSpawnQuantitySliderChanged);
	if (Btn_TryAddItemByTag) Btn_TryAddItemByTag->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTryAddItemByTag);
	if (Btn_TryAddItemAtomic) Btn_TryAddItemAtomic->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTryAddItemAtomic);
	if (Btn_SpawnPickupInWorld) Btn_SpawnPickupInWorld->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSpawnPickupInWorld);
	if (Btn_ApplyInscription) Btn_ApplyInscription->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyInscription);
	if (Slider_OverridePrice) Slider_OverridePrice->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnOverridePriceSliderChanged);
	if (Btn_ApplyPriceOverride) Btn_ApplyPriceOverride->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyPriceOverride);
	if (Btn_SpawnIdenticalFireFernFruit) Btn_SpawnIdenticalFireFernFruit->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSpawnIdenticalFireFernFruit);
	if (Btn_SpawnDifferentFireFernFruit) Btn_SpawnDifferentFireFernFruit->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSpawnDifferentFireFernFruit);

	// Tab 1
	if (Slider_InventorySlotCount) Slider_InventorySlotCount->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnInventorySlotSliderChanged);
	if (Btn_ApplyInventorySlotCount) Btn_ApplyInventorySlotCount->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyInventorySlotCount);
	if (Slider_HotbarSlotCount) Slider_HotbarSlotCount->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnHotbarSlotSliderChanged);
	if (Btn_ApplyHotbarSlotCount) Btn_ApplyHotbarSlotCount->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyHotbarSlotCount);
	if (Btn_SortMainInventory) Btn_SortMainInventory->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSortMainInventory);
	if (Btn_SortExternalInventory) Btn_SortExternalInventory->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSortExternalInventory);
	if (Btn_SortLightweightInventory) Btn_SortLightweightInventory->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSortLightweightInventory);
	if (Btn_Filter_Slots0to2Tools) Btn_Filter_Slots0to2Tools->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterSlots0to2Tools);
	if (Btn_Filter_BlacklistRedPotion) Btn_Filter_BlacklistRedPotion->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterBlacklistRedPotion);
	if (Btn_Filter_AllowCraftablesOnly) Btn_Filter_AllowCraftablesOnly->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterAllowCraftablesOnly);
	if (Btn_Filter_ClearAll) Btn_Filter_ClearAll->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterClearAll);
	UButton* ExistingBtnBindNesting = Cast<UButton>(GetWidgetFromName(TEXT("Btn_BindSelfNestingContainerId")));
	if (ExistingBtnBindNesting)
	{
		ExistingBtnBindNesting->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickBindSelfNestingContainerId);
	}

	// Tab 2
	if (Btn_CommitItemUse) Btn_CommitItemUse->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickCommitItemUse);
	if (Btn_CommitItemUseAutoReload) Btn_CommitItemUseAutoReload->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickCommitItemUseAutoReload);
	if (Btn_ReloadMagazine) Btn_ReloadMagazine->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickReloadMagazine);
	if (Btn_ApplyDurabilityLoss25) Btn_ApplyDurabilityLoss25->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyDurabilityLoss25);
	if (Btn_CommitEquippedItemUse) Btn_CommitEquippedItemUse->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickCommitEquippedItemUse);
	if (Btn_ReloadEquippedMagazine) Btn_ReloadEquippedMagazine->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickReloadEquippedMagazine);
	if (Btn_ApplyEquippedDurabilityLoss25) Btn_ApplyEquippedDurabilityLoss25->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickApplyEquippedDurabilityLoss25);
	if (Check_SimulateOverTimeDrain) Check_SimulateOverTimeDrain->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckSimulateOverTimeDrainChanged);
	if (Check_AutoSyncHeldItem) Check_AutoSyncHeldItem->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckAutoSyncHeldItemChanged);
	if (Check_SuppressExternalSwordMesh) Check_SuppressExternalSwordMesh->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckSuppressExternalSwordMeshChanged);
	if (Check_EnableCustomItemUseHandler) Check_EnableCustomItemUseHandler->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckEnableCustomItemUseHandlerChanged);

	// Tab 3
	if (Btn_Lightweight_AddSeed50) Btn_Lightweight_AddSeed50->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickLightweightAddSeed50);
	if (Btn_Lightweight_RemoveSeed20) Btn_Lightweight_RemoveSeed20->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickLightweightRemoveSeed20);
	if (Btn_Lightweight_AddWeaponFail) Btn_Lightweight_AddWeaponFail->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickLightweightAddWeaponFail);
	if (Btn_TransferPotionsToChest) Btn_TransferPotionsToChest->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTransferPotionsToChest);
	if (Btn_TransferSeedByPersistentId) Btn_TransferSeedByPersistentId->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickTransferSeedByPersistentId);

	// Tab 4
	if (Check_IsShopInventory) Check_IsShopInventory->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_ShopCanSellToPlayers) Check_ShopCanSellToPlayers->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_ShopCanBuyFromPlayers) Check_ShopCanBuyFromPlayers->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_ShopHasInfiniteStock) Check_ShopHasInfiniteStock->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_ShopStoresPurchasedItems) Check_ShopStoresPurchasedItems->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_ShopRequiresMoney) Check_ShopRequiresMoney->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_AllowFreePurchase) Check_AllowFreePurchase->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_AllowZeroPriceSale) Check_AllowZeroPriceSale->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Check_RequireLineOfSight) Check_RequireLineOfSight->OnCheckStateChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnCheckShopChanged);
	if (Slider_MaxInteractionDistance)
	{
		Slider_MaxInteractionDistance->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnMaxDistSliderChanged);
		Slider_MaxInteractionDistance->OnMouseCaptureEnd.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnMaxDistSliderCaptureEnd);
	}
	if (Slider_LockTimeoutSeconds)
	{
		Slider_LockTimeoutSeconds->OnValueChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnLockTimeoutSliderChanged);
		Slider_LockTimeoutSeconds->OnMouseCaptureEnd.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnLockTimeoutSliderCaptureEnd);
	}
	if (Btn_SpawnDummyAcquireLock) Btn_SpawnDummyAcquireLock->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSpawnDummyAcquireLock);
	if (Btn_DestroyDummyHoldingLock) Btn_DestroyDummyHoldingLock->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickDestroyDummyHoldingLock);
	if (Btn_RefreshLockHeartbeat) Btn_RefreshLockHeartbeat->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickRefreshLockHeartbeat);
	if (Btn_SendMaliciousShopCommand) Btn_SendMaliciousShopCommand->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSendMaliciousShopCommand);

	// Tab 5
	if (Btn_SaveWorldInventories) Btn_SaveWorldInventories->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSaveWorldInventories);
	if (Btn_LoadWorldInventories) Btn_LoadWorldInventories->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickLoadWorldInventories);
	if (Btn_InjectCorruptedSaveData) Btn_InjectCorruptedSaveData->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickInjectCorruptedSaveData);
	if (Btn_ClaimLostAndFound) Btn_ClaimLostAndFound->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickClaimLostAndFound);
	if (Btn_ForceIncrementServerRevision15) Btn_ForceIncrementServerRevision15->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickForceIncrementServerRevision15);
	if (Btn_SendDuplicateCommandId) Btn_SendDuplicateCommandId->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSendDuplicateCommandId);

	// Right Panel
	if (Btn_ClearLog) Btn_ClearLog->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickClearLog);
	if (Btn_CopyLog) Btn_CopyLog->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickCopyLog);

	// Dynamically append supplemental QA action buttons into existing Tab ScrollBoxes (preserves exact 109 BindWidget count)
	if (WidgetTree && Switcher_Tabs)
	{
		auto CreateTabHelperButton = [this](int32 TabIndex, const FName& ButtonName, const FText& LabelText) -> UButton*
		{
			UPanelWidget* TabPanel = Cast<UPanelWidget>(Switcher_Tabs->GetWidgetAtIndex(TabIndex));
			if (!TabPanel) return nullptr;
			if (UButton* Existing = WidgetTree->FindWidget<UButton>(ButtonName)) return Existing;

			UButton* NewBtn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), ButtonName);
			UTextBlock* BtnText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *FString::Printf(TEXT("%s_Label"), *ButtonName.ToString()));
			if (!NewBtn || !BtnText) return nullptr;

			BtnText->SetText(LabelText);
			FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(14, TEXT("Bold"));
			if (FontInfo.HasValidFont()) BtnText->SetFont(FontInfo);
			BtnText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.97f, 1.0f, 1.0f)));
			NewBtn->AddChild(BtnText);
			NewBtn->SetBackgroundColor(FLinearColor(0.14f, 0.24f, 0.38f, 1.0f));

			if (UScrollBoxSlot* ScrollSlot = Cast<UScrollBoxSlot>(TabPanel->AddChild(NewBtn)))
			{
				ScrollSlot->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 2.0f));
			}
			return NewBtn;
		};

		DynamicBtn_FilterSlots0to19BlockSeed = CreateTabHelperButton(1, TEXT("DynBtn_FilterSlots0to19BlockSeed"), INVTEXT("【槽位 0~19 禁止放入种子】"));
		if (DynamicBtn_FilterSlots0to19BlockSeed) DynamicBtn_FilterSlots0to19BlockSeed->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterSlots0to19BlockSeed);

		DynamicBtn_FilterSlots0to4BlockWeapons = CreateTabHelperButton(1, TEXT("DynBtn_FilterSlots0to4BlockWeapons"), INVTEXT("【槽位 0~4 禁止放入武器】"));
		if (DynamicBtn_FilterSlots0to4BlockWeapons) DynamicBtn_FilterSlots0to4BlockWeapons->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickFilterSlots0to4BlockWeapons);

		if (!ExistingBtnBindNesting)
		{
			DynamicBtn_BindSelfNestingContainerId = CreateTabHelperButton(4, TEXT("DynBtn_BindSelfNestingContainerId"), INVTEXT("【绑定折叠袋自嵌套 ContainerItemInstanceId】"));
			if (DynamicBtn_BindSelfNestingContainerId) DynamicBtn_BindSelfNestingContainerId->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickBindSelfNestingContainerId);
		}

		DynamicBtn_SimulatePhysicsDrift = CreateTabHelperButton(5, TEXT("DynBtn_SimulatePhysicsDrift"), INVTEXT("【模拟爆炸冲击推动 Pickup_Persist_PhysicsDrift 位移 300cm】"));
		if (DynamicBtn_SimulatePhysicsDrift) DynamicBtn_SimulatePhysicsDrift->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSimulatePhysicsDrift);

		DynamicBtn_ResetWorldState = CreateTabHelperButton(5, TEXT("DynBtn_ResetWorldState"), INVTEXT("【重置/清空当前世界状态】"));
		if (DynamicBtn_ResetWorldState) DynamicBtn_ResetWorldState->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickResetWorldState);

		DynamicBtn_SimulatePredictionReject = CreateTabHelperButton(5, TEXT("DynBtn_SimulatePredictionReject"), INVTEXT("【模拟服务端拒绝预测（触发回滚）】"));
		if (DynamicBtn_SimulatePredictionReject) DynamicBtn_SimulatePredictionReject->OnClicked.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::OnClickSimulatePredictionReject);

		UpdateAdminControlAvailability();
	}

	// Populate Combo_SpawnItemTag from native GameplayTags
	if (Combo_SpawnItemTag)
	{
		Combo_SpawnItemTag->ClearOptions();
		for (const FGameplayTag& DemoTag : GetAllDemoSpawnTags())
		{
			Combo_SpawnItemTag->AddOption(DemoTag.ToString());
		}
		Combo_SpawnItemTag->SetSelectedIndex(0);
	}

	// Populate Combo_SortRule
	if (Combo_SortRule)
	{
		Combo_SortRule->ClearOptions();
		Combo_SortRule->AddOption(TEXT("CategoryThenTag"));
		Combo_SortRule->AddOption(TEXT("TagAlphabetical"));
		Combo_SortRule->AddOption(TEXT("QualityDesc"));
		Combo_SortRule->AddOption(TEXT("StackDesc"));
		Combo_SortRule->AddOption(TEXT("PriceDesc"));
		Combo_SortRule->SetSelectedIndex(0);

		if (WidgetTree && !GetWidgetFromName(TEXT("Text_SortRulePrefixLabel")))
		{
			if (UPanelWidget* SortParent = Combo_SortRule->GetParent())
			{
				const int32 OrigIdx = SortParent->GetChildIndex(Combo_SortRule);
				if (OrigIdx != INDEX_NONE)
				{
					if (Cast<UHorizontalBox>(SortParent))
					{
						if (UTextBlock* PrefixLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_SortRulePrefixLabel")))
						{
							PrefixLabel->SetText(INVTEXT("排序方式:"));
							const FSlateFontInfo LabelFont = FNI_FontUtils::MakeFontInfo(13, TEXT("Bold"));
							if (LabelFont.HasValidFont()) PrefixLabel->SetFont(LabelFont);
							PrefixLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.90f, 0.96f, 1.0f)));
							SortParent->AddChild(PrefixLabel);
							SortParent->ShiftChild(OrigIdx, PrefixLabel);
							if (UHorizontalBoxSlot* LabelHSlot = Cast<UHorizontalBoxSlot>(PrefixLabel->Slot))
							{
								LabelHSlot->SetHorizontalAlignment(HAlign_Left);
								LabelHSlot->SetVerticalAlignment(VAlign_Center);
								LabelHSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
							}
						}
					}
					else if (UHorizontalBox* SortRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HBox_SortRuleRow")))
					{
						if (UTextBlock* PrefixLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_SortRulePrefixLabel")))
						{
							PrefixLabel->SetText(INVTEXT("排序方式:"));
							const FSlateFontInfo LabelFont = FNI_FontUtils::MakeFontInfo(13, TEXT("Bold"));
							if (LabelFont.HasValidFont()) PrefixLabel->SetFont(LabelFont);
							PrefixLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.90f, 0.96f, 1.0f)));
							if (UHorizontalBoxSlot* LabelSlot = SortRow->AddChildToHorizontalBox(PrefixLabel))
							{
								LabelSlot->SetHorizontalAlignment(HAlign_Left);
								LabelSlot->SetVerticalAlignment(VAlign_Center);
								LabelSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
							}
						}
						SortParent->AddChild(SortRow);
						SortParent->ShiftChild(OrigIdx, SortRow);
						if (UHorizontalBoxSlot* ComboSlot = SortRow->AddChildToHorizontalBox(Combo_SortRule))
						{
							FSlateChildSize FillSize;
							FillSize.SizeRule = ESlateSizeRule::Fill;
							FillSize.Value = 1.0f;
							ComboSlot->SetSize(FillSize);
							ComboSlot->SetHorizontalAlignment(HAlign_Fill);
							ComboSlot->SetVerticalAlignment(VAlign_Center);
						}
						if (UScrollBoxSlot* RowScrollSlot = Cast<UScrollBoxSlot>(SortRow->Slot))
						{
							RowScrollSlot->SetHorizontalAlignment(HAlign_Fill);
							RowScrollSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 4.0f));
						}
						else if (UVerticalBoxSlot* RowVSlot = Cast<UVerticalBoxSlot>(SortRow->Slot))
						{
							RowVSlot->SetHorizontalAlignment(HAlign_Fill);
							RowVSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 4.0f));
						}
					}
				}
			}
		}
	}

	// Initial Slider Ranges & Readouts
	{
		TGuardValue<bool> SyncGuard(bIsSyncingUI, true);
		if (Slider_SpawnQuantity)
		{
			Slider_SpawnQuantity->SetMinValue(1.0f);
			Slider_SpawnQuantity->SetMaxValue(99.0f);
			Slider_SpawnQuantity->SetStepSize(1.0f);
			Slider_SpawnQuantity->SetValue(1.0f);
		}
		if (Text_SpawnQuantity) Text_SpawnQuantity->SetText(FText::AsNumber(1));
		if (Slider_OverridePrice)
		{
			Slider_OverridePrice->SetMinValue(0.0f);
			Slider_OverridePrice->SetMaxValue(500.0f);
			Slider_OverridePrice->SetStepSize(5.0f);
			Slider_OverridePrice->SetValue(50.0f);
		}
		if (Text_OverridePrice) Text_OverridePrice->SetText(FText::AsNumber(50));
		if (Slider_InventorySlotCount)
		{
			Slider_InventorySlotCount->SetMinValue(5.0f);
			Slider_InventorySlotCount->SetMaxValue(40.0f);
			Slider_InventorySlotCount->SetStepSize(1.0f);
			Slider_InventorySlotCount->SetValue(20.0f);
		}
		if (Text_InventorySlotCount) Text_InventorySlotCount->SetText(FText::AsNumber(20));
		if (Slider_HotbarSlotCount)
		{
			Slider_HotbarSlotCount->SetMinValue(1.0f);
			Slider_HotbarSlotCount->SetMaxValue(9.0f);
			Slider_HotbarSlotCount->SetStepSize(1.0f);
			Slider_HotbarSlotCount->SetValue(5.0f);
		}
		if (Text_HotbarSlotCount) Text_HotbarSlotCount->SetText(FText::AsNumber(5));
		if (Slider_MaxInteractionDistance)
		{
			Slider_MaxInteractionDistance->SetMinValue(100.0f);
			Slider_MaxInteractionDistance->SetMaxValue(2000.0f);
			Slider_MaxInteractionDistance->SetStepSize(25.0f);
			Slider_MaxInteractionDistance->SetValue(450.0f);
		}
		if (Text_MaxInteractionDistance) Text_MaxInteractionDistance->SetText(FText::AsNumber(450));
		if (Slider_LockTimeoutSeconds)
		{
			Slider_LockTimeoutSeconds->SetMinValue(3.0f);
			Slider_LockTimeoutSeconds->SetMaxValue(60.0f);
			Slider_LockTimeoutSeconds->SetStepSize(1.0f);
			Slider_LockTimeoutSeconds->SetValue(10.0f);
		}
		if (Text_LockTimeoutSeconds) Text_LockTimeoutSeconds->SetText(FText::AsNumber(10));
		if (Check_AutoSyncHeldItem) Check_AutoSyncHeldItem->SetIsChecked(true);
	}

	ApplyResponsiveLayoutAndChineseFonts();
}

void UNI_DemoControlCenterWidget::NativeConstruct()
{
	Super::NativeConstruct();

	ApplyResponsiveLayoutAndChineseFonts();

	SubscribedMainInventory = ResolvePlayerInventory();
	if (SubscribedMainInventory) SubscribeInventoryDelegates(SubscribedMainInventory);

	SubscribedLightweightInventory = ResolveLightweightInventory();
	if (SubscribedLightweightInventory) SubscribeInventoryDelegates(SubscribedLightweightInventory);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(TelemetryTimerHandle, this, &UNI_DemoControlCenterWidget::UpdateRealTimeTelemetry, 0.25f, true);
	}

	CachedLostAndFoundCount = -1;
	RefreshLostAndFoundList();

	AddAuditLogEntry(TEXT("Init"), TEXT("Control Center Initialized and Subscribed to Inventories"), FLinearColor::Green);
}

void UNI_DemoControlCenterWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TelemetryTimerHandle);
	}

	if (SubscribedMainInventory) UnsubscribeInventoryDelegates(SubscribedMainInventory);
	if (SubscribedLightweightInventory) UnsubscribeInventoryDelegates(SubscribedLightweightInventory);
	if (SubscribedTargetInventory) UnsubscribeInventoryDelegates(SubscribedTargetInventory);

	SubscribedMainInventory = nullptr;
	SubscribedLightweightInventory = nullptr;
	SubscribedTargetInventory = nullptr;

	Super::NativeDestruct();
}

FReply UNI_DemoControlCenterWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Tab || Key == EKeys::Escape)
	{
		OnClickClose();
		return FReply::Handled();
	}
	if (Key == EKeys::B || Key == EKeys::I)
	{
		if (UNI_InventoryBaseComponent* MainInv = ResolvePlayerInventory())
		{
			MainInv->ToggleInventoryMenu();
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void UNI_DemoControlCenterWidget::UpdateAdminControlAvailability()
{
	const APlayerController* OwningPC = GetOwningPlayer();
	const ANI_DemoPlayerController* DemoPC = Cast<ANI_DemoPlayerController>(OwningPC);
	const bool bCanAdmin = !IsValid(OwningPC) || OwningPC->HasAuthority() || (DemoPC && DemoPC->IsDemoAdmin());

	if (Btn_SaveWorldInventories) Btn_SaveWorldInventories->SetIsEnabled(bCanAdmin);
	if (Btn_LoadWorldInventories) Btn_LoadWorldInventories->SetIsEnabled(bCanAdmin);
	if (Btn_InjectCorruptedSaveData) Btn_InjectCorruptedSaveData->SetIsEnabled(bCanAdmin);
	if (DynamicBtn_SimulatePhysicsDrift) DynamicBtn_SimulatePhysicsDrift->SetIsEnabled(bCanAdmin);
	if (DynamicBtn_ResetWorldState) DynamicBtn_ResetWorldState->SetIsEnabled(bCanAdmin);

	UTextBlock* ExistingNotice = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_HostOnlySaveNotice")));
	if (!bCanAdmin)
	{
		if (ExistingNotice)
		{
			ExistingNotice->SetVisibility(ESlateVisibility::Visible);
		}
		else if (WidgetTree && Switcher_Tabs)
		{
			if (UPanelWidget* Tab5Panel = Cast<UPanelWidget>(Switcher_Tabs->GetWidgetAtIndex(5)))
			{
				if (UTextBlock* HostNoticeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_HostOnlySaveNotice")))
				{
					HostNoticeText->SetText(INVTEXT("【提示：世界存档 / 读档 / 重置仅限房主或服务器管理员操作】"));
					const FSlateFontInfo NoticeFont = FNI_FontUtils::MakeFontInfo(13, TEXT("Bold"));
					if (NoticeFont.HasValidFont()) HostNoticeText->SetFont(NoticeFont);
					HostNoticeText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.78f, 0.25f, 1.0f)));
					Tab5Panel->AddChild(HostNoticeText);
					Tab5Panel->ShiftChild(0, HostNoticeText);
					if (UScrollBoxSlot* NoticeSlot = Cast<UScrollBoxSlot>(HostNoticeText->Slot))
					{
						NoticeSlot->SetHorizontalAlignment(HAlign_Fill);
						NoticeSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 8.0f));
					}
				}
			}
		}
	}
	else if (ExistingNotice)
	{
		ExistingNotice->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UNI_DemoControlCenterWidget::SubscribeInventoryDelegates(UNI_InventoryBaseComponent* InComp)
{
	if (!InComp) return;
	InComp->OnMoneyChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnMoneyChanged);
	InComp->OnItemAdded.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemAdded);
	InComp->OnItemRemoved.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemRemoved);
	InComp->OnStackChange.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnStackChange);
	InComp->NoRoomInInventory.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleNoRoomInInventory);
	InComp->OnItemPickedUp.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemPickedUp);
	InComp->OnInventoryMenuToggled.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventoryMenuToggled);
	InComp->OnSelectedHotbarItemChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnSelectedHotbarItemChanged);
	InComp->OnHotbarSlotCountChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnHotbarSlotCountChanged);
	InComp->OnInventorySlotCountChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventorySlotCountChanged);
	InComp->OnInventoryTransactionCompleted.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventoryTransactionCompleted);
	InComp->OnServerRevisionChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnServerRevisionChanged);
	InComp->OnInteractionLockChanged.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionLockChanged);
	InComp->OnInteractionLockTimedOut.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionLockTimedOut);
	InComp->OnInteractionPermissionDenied.AddUniqueDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionPermissionDenied);
}

void UNI_DemoControlCenterWidget::UnsubscribeInventoryDelegates(UNI_InventoryBaseComponent* InComp)
{
	if (!InComp) return;
	InComp->OnMoneyChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnMoneyChanged);
	InComp->OnItemAdded.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemAdded);
	InComp->OnItemRemoved.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemRemoved);
	InComp->OnStackChange.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnStackChange);
	InComp->NoRoomInInventory.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleNoRoomInInventory);
	InComp->OnItemPickedUp.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnItemPickedUp);
	InComp->OnInventoryMenuToggled.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventoryMenuToggled);
	InComp->OnSelectedHotbarItemChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnSelectedHotbarItemChanged);
	InComp->OnHotbarSlotCountChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnHotbarSlotCountChanged);
	InComp->OnInventorySlotCountChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventorySlotCountChanged);
	InComp->OnInventoryTransactionCompleted.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInventoryTransactionCompleted);
	InComp->OnServerRevisionChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnServerRevisionChanged);
	InComp->OnInteractionLockChanged.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionLockChanged);
	InComp->OnInteractionLockTimedOut.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionLockTimedOut);
	InComp->OnInteractionPermissionDenied.RemoveDynamic(this, &UNI_DemoControlCenterWidget::HandleOnInteractionPermissionDenied);
}

UNI_InventoryBaseComponent* UNI_DemoControlCenterWidget::ResolvePlayerInventory() const
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer())) return PC->GetMainInventory();
	if (APlayerController* PC = GetOwningPlayer()) return PC->FindComponentByClass<UNI_InventoryBaseComponent>();
	return nullptr;
}

UNI_InventoryBaseComponent* UNI_DemoControlCenterWidget::ResolveLightweightInventory() const
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer())) return PC->GetBuildingLightweightInventory();
	return nullptr;
}

void UNI_DemoControlCenterWidget::SetActiveTargetInventory(UNI_InventoryBaseComponent* InTargetComp)
{
	if (SubscribedTargetInventory == InTargetComp) return;

	if (SubscribedTargetInventory) UnsubscribeInventoryDelegates(SubscribedTargetInventory);
	SubscribedTargetInventory = InTargetComp;
	if (SubscribedTargetInventory)
	{
		SubscribeInventoryDelegates(SubscribedTargetInventory);
		TGuardValue<bool> SyncGuard(bIsSyncingUI, true);
		if (Check_IsShopInventory) Check_IsShopInventory->SetIsChecked(SubscribedTargetInventory->IsShopInventory());
		if (Check_ShopCanSellToPlayers) Check_ShopCanSellToPlayers->SetIsChecked(SubscribedTargetInventory->CanShopSellToPlayers());
		if (Check_ShopCanBuyFromPlayers) Check_ShopCanBuyFromPlayers->SetIsChecked(SubscribedTargetInventory->CanShopBuyFromPlayers());
		if (Check_ShopHasInfiniteStock) Check_ShopHasInfiniteStock->SetIsChecked(SubscribedTargetInventory->DoesShopHaveInfiniteStock());
		if (Check_ShopStoresPurchasedItems) Check_ShopStoresPurchasedItems->SetIsChecked(SubscribedTargetInventory->DoesShopStorePurchasedItems());
		if (Check_ShopRequiresMoney) Check_ShopRequiresMoney->SetIsChecked(SubscribedTargetInventory->DoesShopRequireMoneyToBuyFromPlayers());
		if (Check_AllowFreePurchase) Check_AllowFreePurchase->SetIsChecked(SubscribedTargetInventory->IsAllowFreePurchase());
		if (Check_AllowZeroPriceSale) Check_AllowZeroPriceSale->SetIsChecked(SubscribedTargetInventory->IsAllowZeroPriceSale());
		if (Check_RequireLineOfSight) Check_RequireLineOfSight->SetIsChecked(SubscribedTargetInventory->DoesRequireInteractionLineOfSight());
		if (Slider_MaxInteractionDistance) Slider_MaxInteractionDistance->SetValue(SubscribedTargetInventory->GetMaxInteractionDistance());
		if (Text_MaxInteractionDistance) Text_MaxInteractionDistance->SetText(FText::AsNumber(FMath::RoundToInt(SubscribedTargetInventory->GetMaxInteractionDistance())));
		if (Slider_LockTimeoutSeconds) Slider_LockTimeoutSeconds->SetValue(SubscribedTargetInventory->GetInteractionLockTimeoutSeconds());
		if (Text_LockTimeoutSeconds) Text_LockTimeoutSeconds->SetText(FText::AsNumber(FMath::RoundToInt(SubscribedTargetInventory->GetInteractionLockTimeoutSeconds())));
	}

	const FString TargetName = SubscribedTargetInventory && SubscribedTargetInventory->GetOwner() ? SubscribedTargetInventory->GetOwner()->GetName() : TEXT("None");
	AddAuditLogEntry(TEXT("Target"), FString::Printf(TEXT("Active target switched to: %s"), *TargetName), NI_DemoColors::Cyan);
}

void UNI_DemoControlCenterWidget::AddAuditLogEntry(const FString& Category, const FString& Message, FLinearColor Color)
{
	const FDateTime Now = FDateTime::Now();
	const FString TimeString = FString::Printf(TEXT("%02d:%02d:%02d.%03d"), Now.GetHour(), Now.GetMinute(), Now.GetSecond(), Now.GetMillisecond());
	const FString FullLogLine = FString::Printf(TEXT("[%s] [%s] %s"), *TimeString, *Category, *Message);

	LogHistory.Add(FullLogLine);
	while (LogHistory.Num() > MaxAuditLogEntries)
	{
		LogHistory.RemoveAt(0);
	}

	if (!ScrollBox_AuditLog) return;

	UTextBlock* LogTextBlock = NewObject<UTextBlock>(ScrollBox_AuditLog);
	if (!LogTextBlock) return;

	LogTextBlock->SetText(FText::FromString(FullLogLine));
	LogTextBlock->SetColorAndOpacity(FSlateColor(Color));

	FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(13, TEXT("Regular"));
	if (!FontInfo.HasValidFont())
	{
		FontInfo = LogTextBlock->GetFont();
		FontInfo.Size = 13;
	}
	LogTextBlock->SetFont(FontInfo);
	LogTextBlock->SetAutoWrapText(true);

	ScrollBox_AuditLog->AddChild(LogTextBlock);
	while (ScrollBox_AuditLog->GetChildrenCount() > MaxAuditLogEntries)
	{
		ScrollBox_AuditLog->RemoveChildAt(0);
	}
	ScrollBox_AuditLog->ScrollToEnd();
}

void UNI_DemoControlCenterWidget::UpdateRealTimeTelemetry()
{
	if (!IsVisible()) return;

	UpdateAdminControlAvailability();

	if (UWorld* World = GetWorld())
	{
		const float DeltaTime = World->GetDeltaSeconds();
		const float FPS = DeltaTime > 0.0f ? 1.0f / DeltaTime : 60.0f;
		if (Text_FPS) Text_FPS->SetText(FText::FromString(FString::Printf(TEXT("FPS: %.0f"), FPS)));

		const ENetMode NetMode = World->GetNetMode();
		const FString ModeStr = (NetMode == NM_Standalone ? TEXT("Standalone") : (NetMode == NM_Client ? TEXT("Client") : (NetMode == NM_DedicatedServer ? TEXT("DedicatedServer") : TEXT("ListenServer"))));
		if (Text_NetMode) Text_NetMode->SetText(FText::FromString(ModeStr));
	}

	if (!SubscribedMainInventory)
	{
		SubscribedMainInventory = ResolvePlayerInventory();
		if (SubscribedMainInventory) SubscribeInventoryDelegates(SubscribedMainInventory);
	}
	if (!SubscribedLightweightInventory)
	{
		SubscribedLightweightInventory = ResolveLightweightInventory();
		if (SubscribedLightweightInventory) SubscribeInventoryDelegates(SubscribedLightweightInventory);
	}

	if (SubscribedMainInventory)
	{
		if (Text_PlayerMoney) Text_PlayerMoney->SetText(FText::AsNumber(SubscribedMainInventory->GetMoney()));
		if (Text_SlotCount) Text_SlotCount->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), SubscribedMainInventory->GetInventorySlotCount(), SubscribedMainInventory->GetMaxInventorySlotCount())));
		if (Text_HotbarCount) Text_HotbarCount->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), SubscribedMainInventory->GetHotbarSlotCount(), SubscribedMainInventory->GetMaxHotbarSlotCount())));
		const int32 CurrentLostCount = SubscribedMainInventory->GetLostAndFoundItems().Num();
		if (Text_LostAndFoundCount) Text_LostAndFoundCount->SetText(FText::AsNumber(CurrentLostCount));
		if (CachedLostAndFoundCount != CurrentLostCount)
		{
			CachedLostAndFoundCount = CurrentLostCount;
			RefreshLostAndFoundList();
		}
		if (Text_ServerRevision) Text_ServerRevision->SetText(FText::AsNumber(SubscribedMainInventory->GetServerRevision()));
		if (Text_MainInventorySummary) Text_MainInventorySummary->SetText(FText::FromString(FString::Printf(TEXT("Main Inventory Items: %d slots occupied"), SubscribedMainInventory->GetAllInventoryItems().Num())));

		UNI_InventoryBaseComponent* AutoTarget = SubscribedMainInventory->GetActiveInteractionTargetInventory();
		if (!AutoTarget)
		{
			if (APawn* P = GetOwningPlayerPawn())
			{
				if (UWorld* W = P->GetWorld())
				{
					float BestDistSq = FMath::Square(500.f);
					for (TActorIterator<ANI_InventoryInteractableActor> It(W); It; ++It)
					{
						ANI_InventoryInteractableActor* Cand = *It;
						if (!IsValid(Cand)) continue;
						UNI_InventoryBaseComponent* CandInv = Cand->GetInventoryComponent();
						if (CandInv && CandInv->SupportsExternalInteraction())
						{
							const float D2 = FVector::DistSquared(P->GetActorLocation(), Cand->GetActorLocation());
							if (D2 < BestDistSq)
							{
								BestDistSq = D2;
								AutoTarget = CandInv;
							}
						}
					}
				}
			}
		}
		if (AutoTarget && AutoTarget != SubscribedTargetInventory)
		{
			SetActiveTargetInventory(AutoTarget);
		}
		if (Text_PendingPredictions)
		{
			Text_PendingPredictions->SetText(FText::AsNumber(SubscribedMainInventory->GetPendingPredictionsCount()));
		}
		if (Text_SelectedHotbar)
		{
			Text_SelectedHotbar->SetText(FText::AsNumber(SubscribedMainInventory->GetSelectedHotbarIndex()));
		}
	}

	if (ANI_DemoCharacter* Char = Cast<ANI_DemoCharacter>(GetOwningPlayerPawn()))
	{
		if (UNI_HeldItemVisualComponent* Vis = Char->GetHeldItemVisualComponent())
		{
			if (Text_HeldItemTag) Text_HeldItemTag->SetText(FText::FromName(Vis->GetHeldItemTag().GetTagName()));
		}

		FNI_ItemManifest MainManifest;
		if (Char->GetEquippedItemManifest(Char, Equipment::Slot::MainHand.GetTag(), MainManifest))
		{
			if (Text_MainHandItem)
			{
				Text_MainHandItem->SetText(FText::FromString(FString::Printf(TEXT("%s [%s]"),
					*MainManifest.GetItemTypeTag().ToString(),
					*FormatShortInstanceId(MainManifest.GetInstanceId()))));
			}
		}
		else
		{
			if (Text_MainHandItem) Text_MainHandItem->SetText(FText::FromString(TEXT("None")));
		}

		FNI_ItemManifest OffManifest;
		if (Char->GetEquippedItemManifest(Char, Equipment::Slot::OffHand.GetTag(), OffManifest))
		{
			if (Text_OffHandItem)
			{
				Text_OffHandItem->SetText(FText::FromString(FString::Printf(TEXT("%s [%s]"),
					*OffManifest.GetItemTypeTag().ToString(),
					*FormatShortInstanceId(OffManifest.GetInstanceId()))));
			}
		}
		else
		{
			if (Text_OffHandItem) Text_OffHandItem->SetText(FText::FromString(TEXT("None")));
		}
	}

	if (SubscribedLightweightInventory)
	{
		if (Text_LightweightCount) Text_LightweightCount->SetText(FText::AsNumber(SubscribedLightweightInventory->GetLightweightItemCount()));
		if (Text_LightweightSummary) Text_LightweightSummary->SetText(FText::FromString(FString::Printf(TEXT("Lightweight Entries: %d tags stored"), SubscribedLightweightInventory->GetLightweightItemCount())));
	}

	if (SubscribedTargetInventory)
	{
		if (Text_ExternalRevision) Text_ExternalRevision->SetText(FText::AsNumber(SubscribedTargetInventory->GetServerRevision()));
		if (Text_ActiveTarget && SubscribedTargetInventory->GetOwner()) Text_ActiveTarget->SetText(FText::FromString(SubscribedTargetInventory->GetOwner()->GetName()));
	}
	else
	{
		if (Text_ExternalRevision) Text_ExternalRevision->SetText(FText::FromString(TEXT("-")));
		if (Text_ActiveTarget) Text_ActiveTarget->SetText(FText::FromString(TEXT("None")));
	}
}

void UNI_DemoControlCenterWidget::RefreshLostAndFoundList()
{
	if (!ScrollBox_LostAndFound) return;
	ScrollBox_LostAndFound->ClearChildren();
	if (!SubscribedMainInventory) return;

	const TArray<FNI_LostAndFoundEntry>& LostItems = SubscribedMainInventory->GetLostAndFoundItems();
	if (LostItems.IsEmpty())
	{
		UTextBlock* EmptyText = NewObject<UTextBlock>(ScrollBox_LostAndFound);
		if (EmptyText)
		{
			EmptyText->SetText(FText::FromString(TEXT("No items in Lost & Found")));
			EmptyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.5f, 0.5f, 0.5f)));
			FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(13, TEXT("Regular"));
			if (!FontInfo.HasValidFont())
			{
				FontInfo = EmptyText->GetFont();
				FontInfo.Size = 13;
			}
			EmptyText->SetFont(FontInfo);
			ScrollBox_LostAndFound->AddChild(EmptyText);
		}
		return;
	}

	for (int32 Index = 0; Index < LostItems.Num(); ++Index)
	{
		const FNI_LostAndFoundEntry& Entry = LostItems[Index];
		const FString EntryLine = FString::Printf(TEXT("[%d] Tag: %s | Qty: %d | Reason: %s"),
			Index,
			*Entry.OriginalTag.ToString(),
			Entry.StackCount,
			*Entry.FailureReasonTag.ToString());

		UTextBlock* EntryText = NewObject<UTextBlock>(ScrollBox_LostAndFound);
		if (EntryText)
		{
			EntryText->SetText(FText::FromString(EntryLine));
			EntryText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.2f)));
			FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(13, TEXT("Regular"));
			if (!FontInfo.HasValidFont())
			{
				FontInfo = EntryText->GetFont();
				FontInfo.Size = 13;
			}
			EntryText->SetFont(FontInfo);
			ScrollBox_LostAndFound->AddChild(EntryText);
		}
	}
}

void UNI_DemoControlCenterWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	GeneratedComboOptionWidgets.Reset();
}

UWidget* UNI_DemoControlCenterWidget::HandleGenerateComboItemWidget(FString Item)
{
	GeneratedComboOptionWidgets.RemoveAll([](const TObjectPtr<UWidget>& Entry)
	{
		return !IsValid(Entry) || !Entry->GetCachedWidget().IsValid();
	});

	UTextBlock* TextWidget = NewObject<UTextBlock>(this);
	if (!TextWidget) return nullptr;
	TextWidget->SetText(FText::FromString(Item));
	TextWidget->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.96f, 0.98f, 1.0f)));
	const FSlateFontInfo RegularFont14 = FNI_FontUtils::MakeFontInfo(14, TEXT("Regular"));
	if (RegularFont14.HasValidFont()) TextWidget->SetFont(RegularFont14);
	GeneratedComboOptionWidgets.Add(TextWidget);
	return TextWidget;
}

void UNI_DemoControlCenterWidget::ApplyResponsiveLayoutAndChineseFonts()
{
	if (!WidgetTree) return;

	auto ReanchorCanvasWidget = [this](const FName& WidgetName, const FAnchors& Anchors, const FMargin& Offsets)
	{
		UWidget* Target = WidgetTree->FindWidget(WidgetName);
		if (!Target) return;
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Target->Slot))
		{
			CanvasSlot->SetAutoSize(false);
			CanvasSlot->SetAlignment(FVector2D::ZeroVector);
			CanvasSlot->SetAnchors(Anchors);
			CanvasSlot->SetOffsets(Offsets);
		}
	};

	ReanchorCanvasWidget(TEXT("Border_FullScreenBg"), FAnchors(0.0f, 0.0f, 1.0f, 1.0f), FMargin(0.0f));
	ReanchorCanvasWidget(TEXT("Border_TopBarBg"), FAnchors(0.0f, 0.0f, 1.0f, 0.0f), FMargin(0.0f, 0.0f, 0.0f, 76.0f));
	ReanchorCanvasWidget(TEXT("Panel_TopBar"), FAnchors(0.0f, 0.0f, 1.0f, 0.0f), FMargin(16.0f, 10.0f, 16.0f, 56.0f));
	ReanchorCanvasWidget(TEXT("Border_LeftPanelBg"), FAnchors(0.0f, 0.0f, 0.25f, 1.0f), FMargin(12.0f, 84.0f, 6.0f, 12.0f));
	ReanchorCanvasWidget(TEXT("Panel_Left"), FAnchors(0.0f, 0.0f, 0.25f, 1.0f), FMargin(22.0f, 96.0f, 16.0f, 22.0f));
	ReanchorCanvasWidget(TEXT("Border_CenterPanelBg"), FAnchors(0.25f, 0.0f, 0.72f, 1.0f), FMargin(6.0f, 84.0f, 6.0f, 12.0f));
	ReanchorCanvasWidget(TEXT("Panel_Center"), FAnchors(0.25f, 0.0f, 0.72f, 1.0f), FMargin(18.0f, 96.0f, 18.0f, 22.0f));
	ReanchorCanvasWidget(TEXT("Border_RightPanelBg"), FAnchors(0.72f, 0.0f, 1.0f, 1.0f), FMargin(6.0f, 84.0f, 12.0f, 12.0f));
	ReanchorCanvasWidget(TEXT("Panel_Right"), FAnchors(0.72f, 0.0f, 1.0f, 1.0f), FMargin(16.0f, 96.0f, 22.0f, 22.0f));

	if (Switcher_Tabs)
	{
		if (UVerticalBoxSlot* SwitcherSlot = Cast<UVerticalBoxSlot>(Switcher_Tabs->Slot))
		{
			FSlateChildSize FillSize;
			FillSize.SizeRule = ESlateSizeRule::Fill;
			FillSize.Value = 1.0f;
			SwitcherSlot->SetSize(FillSize);
			SwitcherSlot->SetHorizontalAlignment(HAlign_Fill);
			SwitcherSlot->SetVerticalAlignment(VAlign_Fill);
			SwitcherSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
		}
	}

	if (ScrollBox_AuditLog)
	{
		if (UVerticalBoxSlot* AuditSlot = Cast<UVerticalBoxSlot>(ScrollBox_AuditLog->Slot))
		{
			FSlateChildSize FillSize;
			FillSize.SizeRule = ESlateSizeRule::Fill;
			FillSize.Value = 1.0f;
			AuditSlot->SetSize(FillSize);
			AuditSlot->SetHorizontalAlignment(HAlign_Fill);
			AuditSlot->SetVerticalAlignment(VAlign_Fill);
			AuditSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
		}
	}

	const FSlateFontInfo RegularFont14 = FNI_FontUtils::MakeFontInfo(14, TEXT("Regular"));
	const FSlateFontInfo RegularFont13 = FNI_FontUtils::MakeFontInfo(13, TEXT("Regular"));
	const FSlateFontInfo BoldFont14 = FNI_FontUtils::MakeFontInfo(14, TEXT("Bold"));
	const FSlateFontInfo BoldFont15 = FNI_FontUtils::MakeFontInfo(15, TEXT("Bold"));

	WidgetTree->ForEachWidget([&](UWidget* Widget)
	{
		if (!IsValid(Widget)) return;

		if (UTextBlock* TB = Cast<UTextBlock>(Widget))
		{
			const UWidget* ParentWidget = TB->GetParent();
			const bool bIsButtonLabel = ParentWidget && ParentWidget->IsA<UButton>();
			const bool bIsTabOrHeader = (TB == Text_FPS || TB == Text_NetMode ||
				(ParentWidget && ParentWidget->GetName().StartsWith(TEXT("Btn_Tab_"))));
			const bool bIsLogEntry = (ParentWidget == ScrollBox_AuditLog || ParentWidget == ScrollBox_LostAndFound);

			const FSlateFontInfo& ChosenFont = bIsTabOrHeader ? BoldFont15
				: (bIsButtonLabel ? BoldFont14
				: (bIsLogEntry ? RegularFont13 : RegularFont14));
			if (ChosenFont.HasValidFont()) TB->SetFont(ChosenFont);
			return;
		}

		if (UButton* Btn = Cast<UButton>(Widget))
		{
			FButtonStyle BtnStyle = Btn->GetStyle();
			BtnStyle.SetNormalPadding(FMargin(14.0f, 8.0f));
			BtnStyle.SetPressedPadding(FMargin(14.0f, 9.0f, 14.0f, 7.0f));
			Btn->SetStyle(BtnStyle);

			if (UScrollBoxSlot* SBSlot = Cast<UScrollBoxSlot>(Btn->Slot))
			{
				const UScrollBox* ParentScroll = Cast<UScrollBox>(Btn->GetParent());
				const bool bHorizontal = ParentScroll && ParentScroll->GetOrientation() == EOrientation::Orient_Horizontal;
				SBSlot->SetPadding(bHorizontal ? FMargin(5.0f, 2.0f) : FMargin(4.0f, 5.0f));
				if (bHorizontal) SBSlot->SetVerticalAlignment(VAlign_Center);
				else SBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			else if (UVerticalBoxSlot* VBSlot = Cast<UVerticalBoxSlot>(Btn->Slot))
			{
				VBSlot->SetPadding(FMargin(4.0f, 5.0f));
				VBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			return;
		}

		if (UHorizontalBox* HBox = Cast<UHorizontalBox>(Widget))
		{
			if (UScrollBoxSlot* SBSlot = Cast<UScrollBoxSlot>(HBox->Slot))
			{
				SBSlot->SetPadding(FMargin(4.0f, 6.0f));
				SBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			else if (UVerticalBoxSlot* VBSlot = Cast<UVerticalBoxSlot>(HBox->Slot))
			{
				VBSlot->SetPadding(FMargin(4.0f, 6.0f));
				VBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			return;
		}

		if (UEditableTextBox* Edit = Cast<UEditableTextBox>(Widget))
		{
			if (RegularFont14.HasValidFont())
			{
				FEditableTextBoxStyle Style = Edit->GetWidgetStyle();
				Style.SetFont(RegularFont14);
				Style.SetPadding(FMargin(10.0f, 6.0f));
				Edit->SetWidgetStyle(Style);
			}
			if (UScrollBoxSlot* SBSlot = Cast<UScrollBoxSlot>(Edit->Slot))
			{
				SBSlot->SetPadding(FMargin(4.0f, 6.0f));
				SBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			else if (UHorizontalBoxSlot* HBSlot = Cast<UHorizontalBoxSlot>(Edit->Slot))
			{
				FSlateChildSize FillSize;
				FillSize.SizeRule = ESlateSizeRule::Fill;
				FillSize.Value = 1.0f;
				HBSlot->SetSize(FillSize);
				HBSlot->SetVerticalAlignment(VAlign_Center);
			}
			return;
		}

		if (UComboBoxString* Combo = Cast<UComboBoxString>(Widget))
		{
			if (!Combo->OnGenerateWidgetEvent.IsBound())
			{
				Combo->OnGenerateWidgetEvent.BindDynamic(this, &UNI_DemoControlCenterWidget::HandleGenerateComboItemWidget);
			}
			Combo->SetContentPadding(FMargin(10.0f, 6.0f));
			Combo->RefreshOptions();
			if (UScrollBoxSlot* SBSlot = Cast<UScrollBoxSlot>(Combo->Slot))
			{
				SBSlot->SetPadding(FMargin(4.0f, 6.0f));
				SBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
			else if (UVerticalBoxSlot* VBSlot = Cast<UVerticalBoxSlot>(Combo->Slot))
			{
				VBSlot->SetPadding(FMargin(4.0f, 6.0f));
				VBSlot->SetHorizontalAlignment(HAlign_Fill);
			}
		}
	});
}

void UNI_DemoControlCenterWidget::TeleportToLocation(const FVector& TargetLocation, const FRotator& TargetRotation)
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		PC->Server_TeleportPlayer(TargetLocation, TargetRotation);
		PC->SetControlRotation(TargetRotation);
	}
	else if (APawn* P = GetOwningPlayerPawn())
	{
		P->TeleportTo(TargetLocation, TargetRotation);
	}
	AddAuditLogEntry(TEXT("Teleport"), FString::Printf(TEXT("Teleported to: %s"), *TargetLocation.ToString()), FLinearColor::Green);
}

// Top Bar
void UNI_DemoControlCenterWidget::OnClickClose()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		PC->ToggleControlCenterWidget();
		return;
	}
	SetVisibility(ESlateVisibility::Collapsed);
}

void UNI_DemoControlCenterWidget::OnClickTeleportSpawn() { TeleportToLocation(FVector(0.f, 0.f, 100.f), FRotator(0.f, 90.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneA() { TeleportToLocation(FVector(-1000.f, 1000.f, 100.f), FRotator(0.f, 180.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneB() { TeleportToLocation(FVector(1000.f, 1000.f, 100.f), FRotator(0.f, 0.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneC() { TeleportToLocation(FVector(-1000.f, 3000.f, 100.f), FRotator(0.f, 180.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneD() { TeleportToLocation(FVector(1000.f, 3000.f, 100.f), FRotator(0.f, 0.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneE() { TeleportToLocation(FVector(-1000.f, 5000.f, 100.f), FRotator(0.f, 180.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneF() { TeleportToLocation(FVector(1000.f, 5000.f, 100.f), FRotator(0.f, 0.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneG() { TeleportToLocation(FVector(-1000.f, 7000.f, 100.f), FRotator(0.f, 180.f, 0.f)); }
void UNI_DemoControlCenterWidget::OnClickTeleportZoneH() { TeleportToLocation(FVector(1000.f, 7000.f, 100.f), FRotator(0.f, 0.f, 0.f)); }

// Tab Switching
void UNI_DemoControlCenterWidget::OnClickTabSpawner() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(0); }
void UNI_DemoControlCenterWidget::OnClickTabCapacity() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(1); }
void UNI_DemoControlCenterWidget::OnClickTabDurability() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(2); }
void UNI_DemoControlCenterWidget::OnClickTabMultiInv() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(3); }
void UNI_DemoControlCenterWidget::OnClickTabShopSecurity() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(4); }
void UNI_DemoControlCenterWidget::OnClickTabSaveNet() { if (Switcher_Tabs) Switcher_Tabs->SetActiveWidgetIndex(5); }

// Left Panel Actions
void UNI_DemoControlCenterWidget::OnClickAddMoney100()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::AddMoney, FGameplayTag(), 100);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->AddMoney(100);
}

void UNI_DemoControlCenterWidget::OnClickSubMoney100()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SubMoney, FGameplayTag(), 100);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->ConsumeMoney(100);
}

void UNI_DemoControlCenterWidget::OnClickClearInventory()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ClearInventory);
	else if (SubscribedMainInventory)
	{
		for (UNI_InventoryItem* Item : SubscribedMainInventory->GetAllInventoryItems())
			if (Item) SubscribedMainInventory->TryRemoveItemByTag(Item->GetItemTypeTag(), Item->GetTotalStackCount());
	}
	AddAuditLogEntry(TEXT("Inventory"), TEXT("Cleared player inventory"), FLinearColor::White);
}

void UNI_DemoControlCenterWidget::OnClickFillInventory()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FillInventory);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->TryAddItemByTag(GameItems::Materials::Seed.GetTag(), 99);
}

// Tab 0 Handlers
void UNI_DemoControlCenterWidget::OnSpawnQuantitySliderChanged(float Value)
{
	if (Text_SpawnQuantity) Text_SpawnQuantity->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnClickTryAddItemByTag()
{
	if (!Combo_SpawnItemTag || !Slider_SpawnQuantity) return;
	const FGameplayTag Tag = ResolveSelectedDemoSpawnTag(Combo_SpawnItemTag);
	const int32 Qty = FMath::RoundToInt(Slider_SpawnQuantity->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::TryAddItemByTag, Tag, Qty);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->TryAddItemByTag(Tag, Qty);
}

void UNI_DemoControlCenterWidget::OnClickTryAddItemAtomic()
{
	if (!Combo_SpawnItemTag || !Slider_SpawnQuantity) return;
	const FGameplayTag Tag = ResolveSelectedDemoSpawnTag(Combo_SpawnItemTag);
	const int32 Qty = FMath::RoundToInt(Slider_SpawnQuantity->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::TryAddItemAtomic, Tag, Qty);
	else if (SubscribedMainInventory)
	{
		if (UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Tag))
			SubscribedMainInventory->TryAddItemManifestAtomic(Def->BuildManifest(Qty));
	}
}

void UNI_DemoControlCenterWidget::OnClickSpawnPickupInWorld()
{
	if (!Combo_SpawnItemTag || !Slider_SpawnQuantity) return;
	const FGameplayTag Tag = ResolveSelectedDemoSpawnTag(Combo_SpawnItemTag);
	const int32 Qty = FMath::RoundToInt(Slider_SpawnQuantity->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SpawnPickupInWorld, Tag, Qty);
	AddAuditLogEntry(TEXT("Spawn"), FString::Printf(TEXT("Requested world pickup spawn: %s x%d"), *Tag.ToString(), Qty), NI_DemoColors::Emerald);
}

void UNI_DemoControlCenterWidget::OnClickApplyInscription()
{
	if (!Edit_RuntimeInscription) return;
	const FString Inscription = Edit_RuntimeInscription->GetText().ToString();
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ApplyInscription, FGameplayTag(), 0, 0.f, Inscription);
}

void UNI_DemoControlCenterWidget::OnOverridePriceSliderChanged(float Value)
{
	if (Text_OverridePrice) Text_OverridePrice->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnClickApplyPriceOverride()
{
	if (!Slider_OverridePrice) return;
	const int32 Price = FMath::RoundToInt(Slider_OverridePrice->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ApplyPriceOverride, FGameplayTag(), Price);
}

void UNI_DemoControlCenterWidget::OnClickSpawnIdenticalFireFernFruit()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SpawnIdenticalFireFernFruit);
}

void UNI_DemoControlCenterWidget::OnClickSpawnDifferentFireFernFruit()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SpawnDifferentFireFernFruit);
}

// Tab 1 Handlers
void UNI_DemoControlCenterWidget::OnInventorySlotSliderChanged(float Value)
{
	if (Text_InventorySlotCount) Text_InventorySlotCount->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnClickApplyInventorySlotCount()
{
	if (!Slider_InventorySlotCount) return;
	const int32 NewSlots = FMath::RoundToInt(Slider_InventorySlotCount->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetInventorySlotCount, FGameplayTag(), NewSlots);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->SetInventorySlotCount(NewSlots);
}

void UNI_DemoControlCenterWidget::OnHotbarSlotSliderChanged(float Value)
{
	if (Text_HotbarSlotCount) Text_HotbarSlotCount->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnClickApplyHotbarSlotCount()
{
	if (!Slider_HotbarSlotCount) return;
	const int32 NewHotbar = FMath::RoundToInt(Slider_HotbarSlotCount->GetValue());
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetHotbarSlotCount, FGameplayTag(), NewHotbar);
	else if (SubscribedMainInventory)
		SubscribedMainInventory->SetHotbarSlotCount(NewHotbar);
}

static ENI_InventorySortRule ResolveSelectedSortRule(const UComboBoxString* Combo)
{
	if (!Combo) return ENI_InventorySortRule::CategoryThenTag;
	const FString Opt = Combo->GetSelectedOption();
	if (Opt == TEXT("TagAlphabetical")) return ENI_InventorySortRule::TagAlphabetical;
	if (Opt == TEXT("QualityDesc")) return ENI_InventorySortRule::QualityDescending;
	if (Opt == TEXT("StackDesc")) return ENI_InventorySortRule::StackCountDesc;
	return ENI_InventorySortRule::CategoryThenTag;
}

void UNI_DemoControlCenterWidget::OnClickSortMainInventory()
{
	if (!SubscribedMainInventory) return;
	const bool bIncludeHotbar = Check_IncludeHotbarInSort ? Check_IncludeHotbarInSort->IsChecked() : false;
	if (Combo_SortRule && Combo_SortRule->GetSelectedOption() == TEXT("PriceDesc"))
	{
		if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		{
			PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SortByPriceDescending, FGameplayTag(), bIncludeHotbar ? 1 : 0, 0.f, TEXT(""), SubscribedMainInventory);
			return;
		}
	}
	SubscribedMainInventory->RequestSortInventory(SubscribedMainInventory, ResolveSelectedSortRule(Combo_SortRule), bIncludeHotbar);
}

void UNI_DemoControlCenterWidget::OnClickSortExternalInventory()
{
	if (!SubscribedMainInventory || !SubscribedTargetInventory) return;
	if (Combo_SortRule && Combo_SortRule->GetSelectedOption() == TEXT("PriceDesc"))
	{
		if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		{
			PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SortByPriceDescending, FGameplayTag(), 1, 0.f, TEXT(""), SubscribedTargetInventory);
			return;
		}
	}
	SubscribedMainInventory->RequestSortInventory(SubscribedTargetInventory, ResolveSelectedSortRule(Combo_SortRule), true);
}

void UNI_DemoControlCenterWidget::OnClickSortLightweightInventory()
{
	const ENI_InventorySortRule Rule = ResolveSelectedSortRule(Combo_SortRule);
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SortLightweightInventory, FGameplayTag(), static_cast<int32>(Rule));
	else if (SubscribedLightweightInventory)
		SubscribedLightweightInventory->ExecuteSortInventory(Rule, false);
}

void UNI_DemoControlCenterWidget::OnClickFilterSlots0to2Tools()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterSlots0to2Tools);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Slots 0-2 restricted to Tools"), FLinearColor::Green);
}

void UNI_DemoControlCenterWidget::OnClickFilterSlots0to19BlockSeed()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterSlots0to19BlockSeed);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Slots 0-19 blocked Seed (Slots 20+ accept Seed)"), FLinearColor::Yellow);
}

void UNI_DemoControlCenterWidget::OnClickFilterSlots0to4BlockWeapons()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterSlots0to4BlockWeapons);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Hotbar Slots 0-4 blocked Weapons"), FLinearColor::Yellow);
}

void UNI_DemoControlCenterWidget::OnClickFilterBlacklistRedPotion()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterBlacklistRedPotion);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Blacklisted RedPotion Small"), FLinearColor::Yellow);
}

void UNI_DemoControlCenterWidget::OnClickFilterAllowCraftablesOnly()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterAllowCraftablesOnly);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Allowed Craftables Only"), FLinearColor::Green);
}

void UNI_DemoControlCenterWidget::OnClickFilterClearAll()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::FilterClearAll);
	AddAuditLogEntry(TEXT("Filter"), TEXT("Cleared all filter rules"), FLinearColor::White);
}

void UNI_DemoControlCenterWidget::OnClickBindSelfNestingContainerId()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::BindSelfNestingContainerId, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
	AddAuditLogEntry(TEXT("Security"), TEXT("Bound ContainerBag InstanceId to Chest_1 ContainerItemInstanceId & enabled AllowNestedContainers"), FLinearColor::Yellow);
}

// Tab 2 Handlers
void UNI_DemoControlCenterWidget::OnClickCommitItemUse()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::CommitItemUse);
}

void UNI_DemoControlCenterWidget::OnClickCommitItemUseAutoReload()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::CommitItemUseAutoReload);
}

void UNI_DemoControlCenterWidget::OnClickReloadMagazine()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ReloadMagazine);
}

void UNI_DemoControlCenterWidget::OnClickApplyDurabilityLoss25()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ApplyDurabilityLoss25);
}

void UNI_DemoControlCenterWidget::OnClickCommitEquippedItemUse()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::CommitEquippedItemUse);
}

void UNI_DemoControlCenterWidget::OnClickReloadEquippedMagazine()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ReloadEquippedMagazine);
}

void UNI_DemoControlCenterWidget::OnClickApplyEquippedDurabilityLoss25()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ApplyEquippedDurabilityLoss25);
}

void UNI_DemoControlCenterWidget::OnCheckSimulateOverTimeDrainChanged(bool bIsChecked)
{
	if (bIsSyncingUI) return;
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetSimulateOverTimeDrain, FGameplayTag(), bIsChecked ? 1 : 0);
	AddAuditLogEntry(TEXT("Durability"), FString::Printf(TEXT("OverTime durability drain: %s"), bIsChecked ? TEXT("ENABLED") : TEXT("DISABLED")), NI_DemoColors::Orange);
}

void UNI_DemoControlCenterWidget::OnCheckAutoSyncHeldItemChanged(bool bIsChecked)
{
	if (bIsSyncingUI) return;
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetAutoSyncHeldItem, FGameplayTag(), bIsChecked ? 1 : 0);
	AddAuditLogEntry(TEXT("Visual"), FString::Printf(TEXT("AutoSyncHeldItemWithHotbar: %s"), bIsChecked ? TEXT("ENABLED") : TEXT("DISABLED")), NI_DemoColors::Cyan);
}

void UNI_DemoControlCenterWidget::OnCheckSuppressExternalSwordMeshChanged(bool bIsChecked)
{
	if (bIsSyncingUI) return;
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetSuppressExternalSwordMesh, FGameplayTag(), bIsChecked ? 1 : 0);
	AddAuditLogEntry(TEXT("Visual"), FString::Printf(TEXT("ExternalSword mesh suppression: %s"), bIsChecked ? TEXT("SUPPRESSED") : TEXT("RESTORED")), NI_DemoColors::Cyan);
}

void UNI_DemoControlCenterWidget::OnCheckEnableCustomItemUseHandlerChanged(bool bIsChecked)
{
	if (bIsSyncingUI) return;
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetEnableCustomItemUseHandler, FGameplayTag(), bIsChecked ? 1 : 0);
	AddAuditLogEntry(TEXT("ItemUse"), FString::Printf(TEXT("Custom ItemUseHandler override: %s"), bIsChecked ? TEXT("ENABLED") : TEXT("DISABLED")), FLinearColor::Yellow);
}

// Tab 3 Handlers
void UNI_DemoControlCenterWidget::OnClickLightweightAddSeed50()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::LightweightAddSeed50);
}

void UNI_DemoControlCenterWidget::OnClickLightweightRemoveSeed20()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::LightweightRemoveSeed20);
}

void UNI_DemoControlCenterWidget::OnClickLightweightAddWeaponFail()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::LightweightAddWeaponFail);
}

void UNI_DemoControlCenterWidget::OnClickTransferPotionsToChest()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::TransferPotionsToChest, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnClickTransferSeedByPersistentId()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::TransferSeedByPersistentId);
}

// Tab 4 Handlers
void UNI_DemoControlCenterWidget::OnCheckShopChanged(bool bIsChecked)
{
	(void)bIsChecked;
	if (bIsSyncingUI) return;
	const bool bIsShop = Check_IsShopInventory ? Check_IsShopInventory->IsChecked() : false;
	const bool bCanSell = Check_ShopCanSellToPlayers ? Check_ShopCanSellToPlayers->IsChecked() : true;
	const bool bCanBuy = Check_ShopCanBuyFromPlayers ? Check_ShopCanBuyFromPlayers->IsChecked() : false;
	const bool bInfinite = Check_ShopHasInfiniteStock ? Check_ShopHasInfiniteStock->IsChecked() : false;
	const bool bStoresPurchased = Check_ShopStoresPurchasedItems ? Check_ShopStoresPurchasedItems->IsChecked() : false;
	const bool bRequiresMoney = Check_ShopRequiresMoney ? Check_ShopRequiresMoney->IsChecked() : false;
	const bool bFreeBuy = Check_AllowFreePurchase ? Check_AllowFreePurchase->IsChecked() : false;
	const bool bZeroSell = Check_AllowZeroPriceSale ? Check_AllowZeroPriceSale->IsChecked() : false;
	const bool bReqLOS = Check_RequireLineOfSight ? Check_RequireLineOfSight->IsChecked() : true;

	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		PC->Server_UpdateShopAndSecurityConfig(
			SubscribedTargetInventory, bIsShop, bCanSell, bCanBuy, bInfinite,
			bStoresPurchased, bRequiresMoney, bFreeBuy, bZeroSell, bReqLOS);
	}
	AddAuditLogEntry(TEXT("Shop"), FString::Printf(TEXT("Updated Shop & Security rules on %s (FreeBuy=%d, ZeroSell=%d)"), *GetNameSafe(SubscribedTargetInventory ? SubscribedTargetInventory->GetOwner() : nullptr), bFreeBuy, bZeroSell), FLinearColor::Yellow);
}

void UNI_DemoControlCenterWidget::OnMaxDistSliderChanged(float Value)
{
	if (Text_MaxInteractionDistance) Text_MaxInteractionDistance->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnMaxDistSliderCaptureEnd()
{
	if (bIsSyncingUI || !Slider_MaxInteractionDistance) return;
	const float Value = Slider_MaxInteractionDistance->GetValue();
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetMaxInteractionDistance, FGameplayTag(), 0, Value, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnLockTimeoutSliderChanged(float Value)
{
	if (Text_LockTimeoutSeconds) Text_LockTimeoutSeconds->SetText(FText::AsNumber(FMath::RoundToInt(Value)));
}

void UNI_DemoControlCenterWidget::OnLockTimeoutSliderCaptureEnd()
{
	if (bIsSyncingUI || !Slider_LockTimeoutSeconds) return;
	const float Value = Slider_LockTimeoutSeconds->GetValue();
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SetLockTimeoutSeconds, FGameplayTag(), 0, Value, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnClickSpawnDummyAcquireLock()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SpawnDummyAcquireLock, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnClickDestroyDummyHoldingLock()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::DestroyDummyHoldingLock, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnClickRefreshLockHeartbeat()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::RefreshLockHeartbeat, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
}

void UNI_DemoControlCenterWidget::OnClickSendMaliciousShopCommand()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SendMaliciousShopCommand, FGameplayTag(), 0, 0.f, TEXT(""), SubscribedTargetInventory);
}

// Tab 5 Handlers
void UNI_DemoControlCenterWidget::OnClickSaveWorldInventories()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		if (!PC->HasAuthority() && !PC->IsDemoAdmin())
		{
			AddAuditLogEntry(TEXT("Authority"), TEXT("Only host or designated server admin can save world inventories."), FLinearColor::Yellow);
			return;
		}
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SaveWorldInventories);
	}
}

void UNI_DemoControlCenterWidget::OnClickLoadWorldInventories()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		if (!PC->HasAuthority() && !PC->IsDemoAdmin())
		{
			AddAuditLogEntry(TEXT("Authority"), TEXT("Only host or designated server admin can load world inventories."), FLinearColor::Yellow);
			return;
		}
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::LoadWorldInventories);
	}
}

void UNI_DemoControlCenterWidget::OnClickSimulatePhysicsDrift()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		if (!PC->HasAuthority() && !PC->IsDemoAdmin())
		{
			AddAuditLogEntry(TEXT("Authority"), TEXT("Only host or designated server admin can trigger world physics drift."), FLinearColor::Yellow);
			return;
		}
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SimulatePhysicsDrift);
	}
}

void UNI_DemoControlCenterWidget::OnClickResetWorldState()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		if (!PC->HasAuthority() && !PC->IsDemoAdmin())
		{
			AddAuditLogEntry(TEXT("Authority"), TEXT("Only host or designated server admin can reset world state."), FLinearColor::Yellow);
			return;
		}
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ResetWorldState);
	}
}

void UNI_DemoControlCenterWidget::OnClickSimulatePredictionReject()
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (OwningPC && !OwningPC->HasAuthority() && SubscribedMainInventory)
	{
		int32 SourceSlot = INDEX_NONE;
		int32 EmptySlot = INDEX_NONE;
		const int32 TotalSlots = SubscribedMainInventory->GetInventorySlotCount();
		for (int32 i = 0; i < TotalSlots; ++i)
		{
			UNI_InventoryItem* EffItem = nullptr;
			int32 EffCount = 0;
			const bool bOccupied = SubscribedMainInventory->GetEffectiveSlotState(i, EffItem, EffCount);
			if (bOccupied && SourceSlot == INDEX_NONE) SourceSlot = i;
			else if (!bOccupied && EmptySlot == INDEX_NONE) EmptySlot = i;
		}
		if (SourceSlot != INDEX_NONE && EmptySlot != INDEX_NONE)
		{
			FNI_InventoryCommand BadCmd;
			BadCmd.CommandType = ENI_InventoryCommandType::Move;
			BadCmd.SourceSlotIndex = SourceSlot;
			BadCmd.TargetSlotIndex = EmptySlot;
			BadCmd.Quantity = 1;
			BadCmd.TargetInstanceId = FNI_ItemInstanceId::GenerateNew();
			BadCmd.ClientViewRevision = FMath::Max<int64>(0, SubscribedMainInventory->GetServerRevision() - 25);
			BadCmd.SourceInventoryId = SubscribedMainInventory->GetPersistentInventoryId();
			BadCmd.TargetInventoryId = SubscribedMainInventory->GetPersistentInventoryId();
			BadCmd.TargetInventory = SubscribedMainInventory;
			SubscribedMainInventory->SubmitInventoryCommand(BadCmd);
			AddAuditLogEntry(TEXT("Prediction"),
				FString::Printf(TEXT("Submitted client optimistic Move (%d -> %d) with stale/mismatched revision -> awaiting Server rollback"), SourceSlot, EmptySlot),
				NI_DemoColors::Orange);
			return;
		}
	}

	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(OwningPC))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SimulatePredictionRejectRollback);
}

void UNI_DemoControlCenterWidget::OnClickInjectCorruptedSaveData()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		if (!PC->HasAuthority() && !PC->IsDemoAdmin())
		{
			AddAuditLogEntry(TEXT("Authority"), TEXT("Only host or designated server admin can inject corrupted save test data."), FLinearColor::Yellow);
			return;
		}
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::InjectCorruptedSaveData);
		return;
	}
	if (SubscribedMainInventory)
	{
		FNI_LostAndFoundEntry Entry;
		Entry.OriginalTag = GameItems::Consumables::Potions::Red::Small.GetTag();
		Entry.StackCount = 5;
		Entry.FailureReasonTag = NI::LostAndFound::Reason::MissingDefinition.GetTag();
		Entry.LostTimestamp = FDateTime::Now();
		SubscribedMainInventory->AddLostAndFoundEntry(Entry);
		RefreshLostAndFoundList();
	}
}

void UNI_DemoControlCenterWidget::OnClickClaimLostAndFound()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
	{
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ClaimLostAndFound);
		return;
	}
	if (SubscribedMainInventory)
	{
		SubscribedMainInventory->TryClaimLostAndFoundEntry(0);
		RefreshLostAndFoundList();
	}
}

void UNI_DemoControlCenterWidget::OnClickForceIncrementServerRevision15()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::ForceIncrementServerRevision15);
}

void UNI_DemoControlCenterWidget::OnClickSendDuplicateCommandId()
{
	if (ANI_DemoPlayerController* PC = Cast<ANI_DemoPlayerController>(GetOwningPlayer()))
		PC->Server_ExecuteDemoAction(ENI_DemoControlServerAction::SendDuplicateCommandId);
}

// Right Panel Handlers
void UNI_DemoControlCenterWidget::OnClickClearLog()
{
	if (ScrollBox_AuditLog) ScrollBox_AuditLog->ClearChildren();
	LogHistory.Empty();
}

void UNI_DemoControlCenterWidget::OnClickCopyLog()
{
	const FString Combined = FString::Join(LogHistory, TEXT("\n"));
	FPlatformApplicationMisc::ClipboardCopy(*Combined);
	UE_LOG(LogTemp, Log, TEXT("--- DEMO AUDIT LOG ---\n%s"), *Combined);
	AddAuditLogEntry(TEXT("Log"), TEXT("Copied audit log to clipboard and dumped to output log"), FLinearColor::White);
}

// 15 Multicast Delegate Callbacks
void UNI_DemoControlCenterWidget::HandleOnMoneyChanged(int32 OldMoney, int32 NewMoney)
{
	AddAuditLogEntry(TEXT("Money"), FString::Printf(TEXT("Money changed: %d -> %d (Delta: %+d)"), OldMoney, NewMoney, NewMoney - OldMoney), NI_DemoColors::Gold);
}

void UNI_DemoControlCenterWidget::HandleOnItemAdded(UNI_InventoryItem* Item)
{
	const FString ItemName = Item ? Item->GetItemTypeTag().ToString() : TEXT("None");
	const FString IdSuffix = Item ? FString::Printf(TEXT(" [id:%s]"), *FormatShortInstanceId(Item->GetItemInstanceId())) : FString();
	AddAuditLogEntry(TEXT("ItemAdded"), FString::Printf(TEXT("Item added: %s%s"), *ItemName, *IdSuffix), FLinearColor::White);
}

void UNI_DemoControlCenterWidget::HandleOnItemRemoved(UNI_InventoryItem* Item)
{
	const FString ItemName = Item ? Item->GetItemTypeTag().ToString() : TEXT("None");
	AddAuditLogEntry(TEXT("ItemRemoved"), FString::Printf(TEXT("Item removed: %s"), *ItemName), FLinearColor(0.83f, 0.83f, 0.83f));
}

void UNI_DemoControlCenterWidget::HandleOnStackChange(UNI_InventoryItem* Item)
{
	const FString ItemName = Item ? Item->GetItemTypeTag().ToString() : TEXT("None");
	const int32 Count = Item ? Item->GetTotalStackCount() : 0;
	AddAuditLogEntry(TEXT("StackChange"), FString::Printf(TEXT("Stack count changed for %s: %d"), *ItemName, Count), NI_DemoColors::SkyBlue);
}

void UNI_DemoControlCenterWidget::HandleNoRoomInInventory()
{
	AddAuditLogEntry(TEXT("NoRoom"), TEXT("No room left in inventory!"), FLinearColor(1.0f, 0.14f, 0.0f));
}

void UNI_DemoControlCenterWidget::HandleOnItemPickedUp(UNI_InventoryItem* Item, int32 PickedQuantity)
{
	const FString ItemName = Item ? Item->GetItemTypeTag().ToString() : TEXT("Unknown");
	AddAuditLogEntry(TEXT("PickedUp"), FString::Printf(TEXT("Picked up %s x%d"), *ItemName, PickedQuantity), NI_DemoColors::Emerald);
}

void UNI_DemoControlCenterWidget::HandleOnInventoryMenuToggled(bool bOpen)
{
	AddAuditLogEntry(TEXT("MenuToggled"), FString::Printf(TEXT("Inventory menu toggled: %s"), bOpen ? TEXT("OPEN") : TEXT("CLOSED")), NI_DemoColors::PaleYellow);
}

void UNI_DemoControlCenterWidget::HandleOnSelectedHotbarItemChanged(int32 SelectedIndex, UNI_InventoryItem* Item)
{
	const FString ItemName = Item ? Item->GetItemTypeTag().ToString() : TEXT("None");
	AddAuditLogEntry(TEXT("HotbarSelected"), FString::Printf(TEXT("Selected slot %d: %s"), SelectedIndex, *ItemName), NI_DemoColors::Aqua);
}

void UNI_DemoControlCenterWidget::HandleOnHotbarSlotCountChanged(int32 NewSlotCount)
{
	AddAuditLogEntry(TEXT("HotbarCount"), FString::Printf(TEXT("Hotbar capacity changed: %d"), NewSlotCount), NI_DemoColors::Amber);
}

void UNI_DemoControlCenterWidget::HandleOnInventorySlotCountChanged(int32 NewSlotCount)
{
	AddAuditLogEntry(TEXT("SlotCount"), FString::Printf(TEXT("Inventory slot capacity changed: %d"), NewSlotCount), NI_DemoColors::Amber);
}

void UNI_DemoControlCenterWidget::HandleOnInventoryTransactionCompleted(const FNI_InventoryTransactionResult& Result)
{
	const FString StatusStr = Result.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED");
	const FLinearColor Color = Result.bSuccess ? FLinearColor::Green : NI_DemoColors::Magenta;
	AddAuditLogEntry(TEXT("Transaction"), FString::Printf(TEXT("Tx %s: Item=%s, Changed=%d, Reason=%d"), *StatusStr, *Result.ItemTag.ToString(), Result.ChangedStackCount, (int32)Result.FailureReason), Color);
}

void UNI_DemoControlCenterWidget::HandleOnServerRevisionChanged(int64 OldRevision, int64 NewRevision)
{
	AddAuditLogEntry(TEXT("Revision"), FString::Printf(TEXT("ServerRevision incremented: %lld -> %lld"), OldRevision, NewRevision), NI_DemoColors::Cyan);
}

void UNI_DemoControlCenterWidget::HandleOnInteractionLockChanged(AActor* Interactor, bool bLocked)
{
	const FString InteractorName = Interactor ? Interactor->GetName() : TEXT("None");
	AddAuditLogEntry(TEXT("Lock"), FString::Printf(TEXT("Interaction lock changed: %s by %s"), bLocked ? TEXT("LOCKED") : TEXT("UNLOCKED"), *InteractorName), NI_DemoColors::Orange);
}

void UNI_DemoControlCenterWidget::HandleOnInteractionLockTimedOut(AActor* Interactor)
{
	const FString InteractorName = Interactor ? Interactor->GetName() : TEXT("None");
	AddAuditLogEntry(TEXT("LockTimeout"), FString::Printf(TEXT("Interaction lock timed out for %s"), *InteractorName), NI_DemoColors::DarkOrange);
}

void UNI_DemoControlCenterWidget::HandleOnInteractionPermissionDenied(AActor* Interactor)
{
	const FString InteractorName = Interactor ? Interactor->GetName() : TEXT("None");
	AddAuditLogEntry(TEXT("PermissionDenied"), FString::Printf(TEXT("Interaction permission denied for %s"), *InteractorName), FLinearColor::Red);
}
