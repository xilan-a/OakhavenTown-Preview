// Copyright @Xilan

#include "UI/NI_SpatialInventoryWidget.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/GameViewportSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/SlateWrapperTypes.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Widget.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Types/NI_GameplayTags.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Data/NI_InventoryItem.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_FontUtils.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Solvers/NI_InventoryStatics.h"
#include "UI/NI_EquipmentSlotWidget.h"
#include "UI/NI_HoverItem.h"
#include "UI/NI_ItemDescription.h"
#include "UI/NI_HotbarWidget.h"
#include "UI/NI_InventoryGrid.h"
#include "Solvers/NI_WidgetUtils.h"

DEFINE_LOG_CATEGORY_STATIC(LogInventory, Log, All);

void UNI_SpatialInventoryWidget::NativeOnInitialized() {
  Super::NativeOnInitialized();

  EnsureEquipmentSlotsPanel();

  if (!GetDisplayedInventoryComponent()) {
    SetDisplayedInventoryComponent(
        UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer()));
  } else {
    ApplyInventoryBindings();
  }

  if (!GetInteractionControllerInventory()) {
    SetInteractionControllerInventory(
        UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer()));
  } else {
    ApplyInventoryBindings();
  }

  if (Button_All) {
    Button_All->OnClicked.AddDynamic(this,
                                     &UNI_SpatialInventoryWidget::ShowAll);
  }

  if (Button_Consumables) {
    Button_Consumables->OnClicked.AddDynamic(
        this, &UNI_SpatialInventoryWidget::ShowConsumables);
  }

  if (Button_Craftables) {
    Button_Craftables->OnClicked.AddDynamic(
        this, &UNI_SpatialInventoryWidget::ShowCraftables);
  }

  BindCloseButton();
  if (Button_Sort) {
    Button_Sort->OnClicked.RemoveDynamic(this, &UNI_SpatialInventoryWidget::HandleSortButtonClicked);
    Button_Sort->OnClicked.AddDynamic(this, &UNI_SpatialInventoryWidget::HandleSortButtonClicked);
  }
  if (ComboBox_SortRule) {
    ComboBox_SortRule->OnGenerateWidgetEvent.BindDynamic(
        this, &UNI_SpatialInventoryWidget::HandleGenerateSortRuleWidget);
    ComboBox_SortRule->OnSelectionChanged.RemoveDynamic(this, &UNI_SpatialInventoryWidget::HandleSortRuleSelectionChanged);
    ComboBox_SortRule->OnSelectionChanged.AddDynamic(this, &UNI_SpatialInventoryWidget::HandleSortRuleSelectionChanged);
  }
  PopulateSortRuleOptions();
  ShowAll();
  OnInventoryMenuToggled(false);
}

void UNI_SpatialInventoryWidget::NativeConstruct() {
  Super::NativeConstruct();
  BindSpatialDelegates();
}

void UNI_SpatialInventoryWidget::NativeDestruct() {
  UnbindSpatialDelegates();
  PendingDescriptionItem.Reset();
  if (IsValid(GetOwningPlayer())) {
    GetOwningPlayer()->GetWorldTimerManager().ClearTimer(DescriptionTimer);
  } else if (UWorld *World = GetWorld()) {
    World->GetTimerManager().ClearTimer(DescriptionTimer);
  }
  Super::NativeDestruct();
}

void UNI_SpatialInventoryWidget::ReleaseSlateResources(bool bReleaseChildren) {
  Super::ReleaseSlateResources(bReleaseChildren);
  GeneratedSortRuleOptionWidgets.Reset();
}

void UNI_SpatialInventoryWidget::BindSpatialDelegates() {
  if (UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent()) {
    DisplayedInv->OnInventoryMenuToggled.AddUniqueDynamic(
        this, &UNI_SpatialInventoryWidget::OnInventoryMenuToggled);
  }
  for (UNI_EquipmentSlotWidget *EquipSlot : EquipmentSlotWidgets) {
    if (!IsValid(EquipSlot)) continue;
    EquipSlot->OnEquipmentSlotHoveredNative.RemoveAll(this);
    EquipSlot->OnEquipmentSlotUnhoveredNative.RemoveAll(this);
    EquipSlot->OnEquipmentSlotHoveredNative.AddUObject(this, &ThisClass::HandleEquipmentSlotHovered);
    EquipSlot->OnEquipmentSlotUnhoveredNative.AddUObject(this, &ThisClass::HandleEquipmentSlotUnhovered);
  }
  bSpatialDelegatesBound = true;
}

void UNI_SpatialInventoryWidget::UnbindSpatialDelegates() {
  if (UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent()) {
    DisplayedInv->OnInventoryMenuToggled.RemoveDynamic(
        this, &UNI_SpatialInventoryWidget::OnInventoryMenuToggled);
  }
  for (UNI_EquipmentSlotWidget *EquipSlot : EquipmentSlotWidgets) {
    if (!IsValid(EquipSlot)) continue;
    EquipSlot->OnEquipmentSlotHoveredNative.RemoveAll(this);
    EquipSlot->OnEquipmentSlotUnhoveredNative.RemoveAll(this);
  }
  bSpatialDelegatesBound = false;
}

UWidget *UNI_SpatialInventoryWidget::GetInventoryPanelWidget() const {
  if (UWidget *NamedOverlay = GetWidgetFromName(TEXT("Overlay_Inventory"))) return NamedOverlay;
  if (IsValid(Switcher)) {
    UWidget *Candidate = Switcher.Get();
    while (IsValid(Candidate) && IsValid(Candidate->GetParent()) && Candidate->GetParent() != HorizontalBox_0) {
      Candidate = Candidate->GetParent();
    }
    if (IsValid(Candidate)) return Candidate;
  }
  if (IsValid(HorizontalBox_0)) return HorizontalBox_0.Get();
  return Super::GetInventoryPanelWidget();
}

UWidget *UNI_SpatialInventoryWidget::GetEquipmentPanelWidget() const {
  if (IsValid(EquipmentPanelWidget)) return EquipmentPanelWidget.Get();
  return GetWidgetFromName(TEXT("Border_EquipmentPanel"));
}

void UNI_SpatialInventoryWidget::EnsureEquipmentSlotsPanel() {
  if (!IsValid(WidgetTree)) return;

  EquipmentSlotWidgets.Reset();
  WidgetTree->ForEachWidget([this](UWidget *Widget) {
    if (UNI_EquipmentSlotWidget *EquipSlot = Cast<UNI_EquipmentSlotWidget>(Widget); IsValid(EquipSlot)) {
      EquipmentSlotWidgets.AddUnique(EquipSlot);
    }
  });

  if (EquipmentSlotWidgets.Num() == 0 && IsValid(HorizontalBox_0)) {
    UBorder *EquipPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_EquipmentPanel"));
    EquipPanel->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.94f));
    EquipPanel->SetPadding(FMargin(14.0f, 16.0f, 14.0f, 16.0f));
    EquipmentPanelWidget = EquipPanel;

    UVerticalBox *EquipVB = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("VB_EquipmentSlots"));
    EquipPanel->AddChild(EquipVB);

    auto AddStyledLabel = [this, EquipVB](const FName &Name, const FText &Text, int32 FontSize, const FLinearColor &Color, const FMargin &Pad, bool bBold) {
      UTextBlock *Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
      Label->SetText(Text);
      FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(FontSize, bBold ? TEXT("Bold") : TEXT("Regular"));
      if (FontInfo.HasValidFont()) Label->SetFont(FontInfo);
      Label->SetColorAndOpacity(FSlateColor(Color));
      Label->SetJustification(ETextJustify::Center);
      Label->SetVisibility(ESlateVisibility::HitTestInvisible);
      if (UVerticalBoxSlot *VBSlot = EquipVB->AddChildToVerticalBox(Label)) {
        VBSlot->SetPadding(Pad);
        VBSlot->SetHorizontalAlignment(HAlign_Center);
      }
    };

    AddStyledLabel(TEXT("Text_EquipHeader"), NSLOCTEXT("NormalInventory", "EquipPanelHeader", "装备栏"), 13, FLinearColor(0.96f, 0.82f, 0.42f, 1.0f), FMargin(0.0f, 0.0f, 0.0f, 12.0f), true);
    AddStyledLabel(TEXT("Text_MainHandLabel"), NSLOCTEXT("NormalInventory", "EquipSlotMainHand", "主手 MainHand"), 10, FLinearColor(0.82f, 0.88f, 0.96f, 1.0f), FMargin(0.0f, 0.0f, 0.0f, 4.0f), false);

    UNI_EquipmentSlotWidget *MainHandSlot = WidgetTree->ConstructWidget<UNI_EquipmentSlotWidget>(UNI_EquipmentSlotWidget::StaticClass(), TEXT("EquipmentSlot_MainHand"));
    MainHandSlot->SetEquipmentSlotTag(Equipment::Slot::MainHand.GetTag());
    if (UVerticalBoxSlot *MainSlotVB = EquipVB->AddChildToVerticalBox(MainHandSlot)) {
      MainSlotVB->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 14.0f));
      MainSlotVB->SetHorizontalAlignment(HAlign_Center);
    }
    EquipmentSlotWidgets.Add(MainHandSlot);

    AddStyledLabel(TEXT("Text_OffHandLabel"), NSLOCTEXT("NormalInventory", "EquipSlotOffHand", "副手 OffHand"), 10, FLinearColor(0.82f, 0.88f, 0.96f, 1.0f), FMargin(0.0f, 0.0f, 0.0f, 4.0f), false);

    UNI_EquipmentSlotWidget *OffHandSlot = WidgetTree->ConstructWidget<UNI_EquipmentSlotWidget>(UNI_EquipmentSlotWidget::StaticClass(), TEXT("EquipmentSlot_OffHand"));
    OffHandSlot->SetEquipmentSlotTag(Equipment::Slot::OffHand.GetTag());
    if (UVerticalBoxSlot *OffSlotVB = EquipVB->AddChildToVerticalBox(OffHandSlot)) {
      OffSlotVB->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
      OffSlotVB->SetHorizontalAlignment(HAlign_Center);
    }
    EquipmentSlotWidgets.Add(OffHandSlot);

    AddStyledLabel(TEXT("Text_EquipHint"), NSLOCTEXT("NormalInventory", "EquipPanelHint", "左键拖入/拖出\n右键快捷卸下"), 9, FLinearColor(0.62f, 0.68f, 0.78f, 0.95f), FMargin(0.0f, 2.0f, 0.0f, 0.0f), false);

    UWidget *InventoryPanel = GetInventoryPanelWidget();
    const bool bHadInventoryPanel = IsValid(InventoryPanel) && HorizontalBox_0->HasChild(InventoryPanel);
    if (bHadInventoryPanel) {
      HorizontalBox_0->RemoveChild(InventoryPanel);
    }

    if (UHorizontalBoxSlot *EquipHBSlot = HorizontalBox_0->AddChildToHorizontalBox(EquipPanel)) {
      FSlateChildSize AutoSize;
      AutoSize.SizeRule = ESlateSizeRule::Automatic;
      EquipHBSlot->SetSize(AutoSize);
      EquipHBSlot->SetHorizontalAlignment(HAlign_Center);
      EquipHBSlot->SetVerticalAlignment(VAlign_Top);
      EquipHBSlot->SetPadding(FMargin(8.0f, 28.0f, 8.0f, 16.0f));
    }

    if (bHadInventoryPanel) {
      HorizontalBox_0->AddChildToHorizontalBox(InventoryPanel);
    }
  } else if (!IsValid(EquipmentPanelWidget)) {
    EquipmentPanelWidget = GetWidgetFromName(TEXT("Border_EquipmentPanel"));
  }

  for (UNI_EquipmentSlotWidget *EquipSlot : EquipmentSlotWidgets) {
    if (!IsValid(EquipSlot)) continue;
    EquipSlot->OnEquipmentSlotHoveredNative.RemoveAll(this);
    EquipSlot->OnEquipmentSlotUnhoveredNative.RemoveAll(this);
    EquipSlot->OnEquipmentSlotHoveredNative.AddUObject(this, &ThisClass::HandleEquipmentSlotHovered);
    EquipSlot->OnEquipmentSlotUnhoveredNative.AddUObject(this, &ThisClass::HandleEquipmentSlotUnhovered);
  }
}

void UNI_SpatialInventoryWidget::RefreshEquipmentSlotsBinding() {
  EnsureEquipmentSlotsPanel();

  UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  UNI_InventoryBaseComponent *ControllerInv = GetInteractionControllerInventory();
  const bool bShowEquipmentSlots = IsValid(DisplayedInv) &&
      (!IsValid(ControllerInv) || DisplayedInv == ControllerInv) &&
      !DisplayedInv->IsShopInventory();

  if (IsValid(EquipmentPanelWidget)) {
    const bool bMenuOpen = IsValid(Switcher) &&
        Switcher->GetVisibility() != ESlateVisibility::Collapsed &&
        Switcher->GetVisibility() != ESlateVisibility::Hidden;
    EquipmentPanelWidget->SetVisibility(
        (bShowEquipmentSlots && bMenuOpen) ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
  }

  for (UNI_EquipmentSlotWidget *EquipSlot : EquipmentSlotWidgets) {
    if (!IsValid(EquipSlot)) continue;
    EquipSlot->SetInventoryComponent(bShowEquipmentSlots ? DisplayedInv : nullptr);
    EquipSlot->RefreshSlotDisplay();
  }
}

void UNI_SpatialInventoryWidget::HandleEquipmentSlotHovered(const FGameplayTag &SlotTag) {
  if (HasHoverItem()) return;

  UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  if (!IsValid(DisplayedInv) || !SlotTag.IsValid()) return;

  APlayerController *PC = GetOwningPlayer();
  AActor *EquipTargetActor = nullptr;
  INI_EquipmentProviderInterface *Provider = UNI_InventoryStatics::ResolveEquipmentProvider(
      PC ? Cast<AActor>(PC) : DisplayedInv->GetOwner(), &EquipTargetActor);
  if (!Provider && PC && DisplayedInv->GetOwner() != PC) {
    Provider = UNI_InventoryStatics::ResolveEquipmentProvider(DisplayedInv->GetOwner(), &EquipTargetActor);
  }

  if (!Provider) return;

  FNI_ItemManifest EquippedManifest;
  if (!Provider->GetEquippedItemManifest(EquipTargetActor, SlotTag, EquippedManifest) || !EquippedManifest.GetItemTypeTag().IsValid()) return;

  if (!IsValid(EquippedPreviewItem)) {
    EquippedPreviewItem = NewObject<UNI_InventoryItem>(this);
  }
  if (!IsValid(EquippedPreviewItem)) return;

  EquippedPreviewItem->SetItemManifest(EquippedManifest);
  OnItemHovered(EquippedPreviewItem);
}

void UNI_SpatialInventoryWidget::HandleEquipmentSlotUnhovered(const FGameplayTag &SlotTag) {
  (void)SlotTag;
  OnItemUnHovered();
}

void UNI_SpatialInventoryWidget::ApplyInventoryHitTestPolicy() {
  Super::ApplyInventoryHitTestPolicy();
  ApplyInventoryViewportLayout();
  ApplyInventoryPanelLayout();

  const bool bCaptureOutsideClicks = HasActiveLocalDrag() && IsInventoryMenuOpenForHitTest();
  if (IsValid(CanvasPanel)) {
    CanvasPanel->SetVisibility(bCaptureOutsideClicks ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible);
  }

  if (IsValid(Switcher) &&
      Switcher->GetVisibility() != ESlateVisibility::Collapsed &&
      Switcher->GetVisibility() != ESlateVisibility::Hidden) {
    Switcher->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
  }

  auto MakeGridSelfHitTestInvisible = [](UNI_InventoryGrid *Grid) {
    if (IsValid(Grid) && Grid->GetVisibility() == ESlateVisibility::Visible) {
      Grid->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }
  };

  MakeGridSelfHitTestInvisible(Grid_All);
  MakeGridSelfHitTestInvisible(Grid_Consumables);
  MakeGridSelfHitTestInvisible(Grid_Craftables);

  if (!WidgetTree) return;

  WidgetTree->ForEachWidget([this, bCaptureOutsideClicks](UWidget *Widget) {
    if (!IsValid(Widget) || Widget == this || Widget == WidgetTree->RootWidget || Widget == CanvasPanel) return;

    const ESlateVisibility CurrentVisibility = Widget->GetVisibility();
    if (CurrentVisibility == ESlateVisibility::Collapsed || CurrentVisibility == ESlateVisibility::Hidden) return;

    const FString WidgetName = Widget->GetName();
    const bool bIsBackdropLike =
        WidgetName.Contains(TEXT("Background"), ESearchCase::IgnoreCase) ||
        WidgetName.Contains(TEXT("Backdrop"), ESearchCase::IgnoreCase) ||
        WidgetName.Contains(TEXT("Blur"), ESearchCase::IgnoreCase) ||
        WidgetName.Contains(TEXT("Divider"), ESearchCase::IgnoreCase);
    if (!bIsBackdropLike) return;

    if (bCaptureOutsideClicks) {
      const bool bIsCanvasBackdrop = IsValid(CanvasPanel) && Widget->GetParent() == CanvasPanel &&
          (WidgetName.Contains(TEXT("Background"), ESearchCase::IgnoreCase) ||
           WidgetName.Contains(TEXT("Backdrop"), ESearchCase::IgnoreCase));
      if (bIsCanvasBackdrop) Widget->SetVisibility(ESlateVisibility::Visible);
      return;
    }

    if (CurrentVisibility == ESlateVisibility::Visible) {
      Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
  });
}

void UNI_SpatialInventoryWidget::SetDisplayedInventoryComponent(
    UNI_InventoryBaseComponent *InInventory) {
  if (GetDisplayedInventoryComponent()) {
    GetDisplayedInventoryComponent()->OnInventoryMenuToggled.RemoveDynamic(
        this, &UNI_SpatialInventoryWidget::OnInventoryMenuToggled);
  }

  Super::SetDisplayedInventoryComponent(InInventory);
  BindSpatialDelegates();
  ApplyInventoryBindings();
}

void UNI_SpatialInventoryWidget::SetInteractionControllerInventory(
    UNI_InventoryBaseComponent *InInventory) {
  Super::SetInteractionControllerInventory(InInventory);
  ApplyInventoryBindings();
}

void UNI_SpatialInventoryWidget::ApplyInventoryBindings() {
  if (IsValid(CanvasPanel)) {
    if (IsValid(Grid_All)) {
      Grid_All->SetOwningCanvas(CanvasPanel);
      Grid_All->SetDisplayedInventoryComponent(GetDisplayedInventoryComponent());
      Grid_All->SetInteractionControllerInventory(
          GetInteractionControllerInventory());
      Grid_All->SetInventoryOwnerWidget(this);
    }

    if (IsValid(Grid_Consumables)) {
      Grid_Consumables->SetOwningCanvas(CanvasPanel);
      Grid_Consumables->SetDisplayedInventoryComponent(
          GetDisplayedInventoryComponent());
      Grid_Consumables->SetInteractionControllerInventory(
          GetInteractionControllerInventory());
      Grid_Consumables->SetInventoryOwnerWidget(this);
    }

    if (IsValid(Grid_Craftables)) {
      Grid_Craftables->SetOwningCanvas(CanvasPanel);
      Grid_Craftables->SetDisplayedInventoryComponent(
          GetDisplayedInventoryComponent());
      Grid_Craftables->SetInteractionControllerInventory(
          GetInteractionControllerInventory());
      Grid_Craftables->SetInventoryOwnerWidget(this);
    }
  }

  RefreshEquipmentSlotsBinding();
  ApplyInventoryPanelLayout();
}

void UNI_SpatialInventoryWidget::ApplyInventoryViewportLayout() {
  UNI_InventoryBaseComponent *ControllerInventory =
      GetInteractionControllerInventory();
  const bool bHasActiveInteraction =
      IsValid(ControllerInventory) &&
      ControllerInventory->HasActiveInventoryInteraction();
  const bool bIsInteractionTarget =
      IsValid(ControllerInventory) &&
      GetDisplayedInventoryComponent() != ControllerInventory;

  const FAnchors DesiredAnchors = bHasActiveInteraction
                                      ? (bIsInteractionTarget
                                             ? FAnchors(0.0f, 0.0f, 0.5f, 1.0f)
                                             : FAnchors(0.5f, 0.0f, 1.0f, 1.0f))
                                      : FAnchors(0.0f, 0.0f, 1.0f, 1.0f);

  if (UGameViewportSubsystem *ViewportSubsystem = UGameViewportSubsystem::Get()) {
    FGameViewportWidgetSlot ViewportSlot = ViewportSubsystem->GetWidgetSlot(this);
    ViewportSlot.Anchors = DesiredAnchors;
    ViewportSlot.Offsets = FMargin(0.0f);
    ViewportSlot.Alignment = FVector2D::ZeroVector;
    ViewportSubsystem->SetWidgetSlot(this, ViewportSlot);
  } else {
    SetAnchorsInViewport(DesiredAnchors);
    SetAlignmentInViewport(FVector2D::ZeroVector);
  }

  SetPadding(FMargin(0.0f));
}

void UNI_SpatialInventoryWidget::ApplyInventoryPanelLayout() {
  if (IsValid(HorizontalBox_0)) {
    const int32 HBChildCount = HorizontalBox_0->GetChildrenCount();
    for (int32 ChildIdx = 0; ChildIdx < HBChildCount; ++ChildIdx) {
      if (USpacer *LegacySpacer = Cast<USpacer>(HorizontalBox_0->GetChildAt(ChildIdx))) {
        LegacySpacer->SetVisibility(ESlateVisibility::Collapsed);
      }
    }

    if (UCanvasPanelSlot *CanvasSlot =
            Cast<UCanvasPanelSlot>(HorizontalBox_0->Slot)) {
      UNI_InventoryBaseComponent *ControllerInventory =
          GetInteractionControllerInventory();
      const bool bHasActiveInteraction =
          IsValid(ControllerInventory) &&
          ControllerInventory->HasActiveInventoryInteraction();
      const bool bIsInteractionTarget =
          IsValid(ControllerInventory) &&
          GetDisplayedInventoryComponent() != ControllerInventory;

      if (bHasActiveInteraction) {
        if (bIsInteractionTarget) {
          CanvasSlot->SetAnchors(FAnchors(0.97f, 0.5f, 0.97f, 0.5f));
          CanvasSlot->SetAlignment(FVector2D(1.0f, 0.5f));
        } else {
          CanvasSlot->SetAnchors(FAnchors(0.03f, 0.5f, 0.03f, 0.5f));
          CanvasSlot->SetAlignment(FVector2D(0.0f, 0.5f));
        }
      } else {
        CanvasSlot->SetAnchors(FAnchors(0.96f, 0.5f, 0.96f, 0.5f));
        CanvasSlot->SetAlignment(FVector2D(1.0f, 0.5f));
      }
      CanvasSlot->SetPosition(FVector2D::ZeroVector);
      CanvasSlot->SetAutoSize(true);
    }
  }

  if (UWidget *InventoryPanel = GetInventoryPanelWidget()) {
    if (UHorizontalBoxSlot *PanelSlot =
            Cast<UHorizontalBoxSlot>(InventoryPanel->Slot)) {
      FSlateChildSize AutoSize;
      AutoSize.SizeRule = ESlateSizeRule::Automatic;
      PanelSlot->SetSize(AutoSize);
      PanelSlot->SetHorizontalAlignment(HAlign_Center);
      PanelSlot->SetVerticalAlignment(VAlign_Top);
      PanelSlot->SetPadding(FMargin(8.0f, 16.0f, 8.0f, 16.0f));
    }
  }

  if (UWidget *InnerPanel = GetWidgetFromName(TEXT("VerticalBox_0"))) {
    if (UOverlaySlot *InnerSlot = Cast<UOverlaySlot>(InnerPanel->Slot)) {
      InnerSlot->SetHorizontalAlignment(HAlign_Fill);
      InnerSlot->SetVerticalAlignment(VAlign_Fill);
      InnerSlot->SetPadding(FMargin(18.0f, 16.0f, 18.0f, 18.0f));
    }
  }

  TArray<UButton *> CategoryButtons;
  if (IsValid(Button_All)) CategoryButtons.Add(Button_All);
  if (IsValid(Button_Consumables)) CategoryButtons.Add(Button_Consumables);
  if (IsValid(Button_Craftables)) CategoryButtons.Add(Button_Craftables);

  if (CategoryButtons.Num() > 0) {
    if (UPanelWidget *ButtonRow = CategoryButtons[0]->GetParent()) {
      if (USizeBoxSlot *RowSizeSlot = Cast<USizeBoxSlot>(ButtonRow->Slot)) {
        RowSizeSlot->SetHorizontalAlignment(HAlign_Fill);
        RowSizeSlot->SetVerticalAlignment(VAlign_Center);
      } else if (UVerticalBoxSlot *RowVSlot = Cast<UVerticalBoxSlot>(ButtonRow->Slot)) {
        RowVSlot->SetHorizontalAlignment(HAlign_Fill);
        RowVSlot->SetVerticalAlignment(VAlign_Center);
        RowVSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 14.0f));
      }

      if (USizeBox *RowSizeBox = Cast<USizeBox>(ButtonRow->GetParent())) {
        RowSizeBox->SetHeightOverride(52.0f);
        if (UVerticalBoxSlot *SizeBoxVSlot = Cast<UVerticalBoxSlot>(RowSizeBox->Slot)) {
          SizeBoxVSlot->SetHorizontalAlignment(HAlign_Fill);
          SizeBoxVSlot->SetVerticalAlignment(VAlign_Center);
          SizeBoxVSlot->SetPadding(FMargin(0.0f, 8.0f, 0.0f, 14.0f));
        }
      }
    }

    for (int32 Index = 0; Index < CategoryButtons.Num(); ++Index) {
      UButton *Btn = CategoryButtons[Index];
      if (!IsValid(Btn)) continue;

      if (UHorizontalBoxSlot *HSlot = Cast<UHorizontalBoxSlot>(Btn->Slot)) {
        FSlateChildSize FillSize;
        FillSize.SizeRule = ESlateSizeRule::Fill;
        FillSize.Value = 1.0f;
        HSlot->SetSize(FillSize);
        HSlot->SetHorizontalAlignment(HAlign_Fill);
        HSlot->SetVerticalAlignment(VAlign_Center);
        const float LeftPad = (Index == 0) ? 0.0f : 6.0f;
        const float RightPad = (Index + 1 == CategoryButtons.Num()) ? 0.0f : 6.0f;
        HSlot->SetPadding(FMargin(LeftPad, 0.0f, RightPad, 0.0f));
      }

      if (UTextBlock *BtnLabel = Cast<UTextBlock>(Btn->GetChildAt(0))) {
        const FSlateFontInfo BtnFont = FNI_FontUtils::MakeFontInfo(14, TEXT("Bold"));
        if (BtnFont.HasValidFont()) BtnLabel->SetFont(BtnFont);
        BtnLabel->SetJustification(ETextJustify::Center);
        if (UButtonSlot *BtnSlot = Cast<UButtonSlot>(BtnLabel->Slot)) {
          BtnSlot->SetHorizontalAlignment(HAlign_Center);
          BtnSlot->SetVerticalAlignment(VAlign_Center);
          BtnSlot->SetPadding(FMargin(0.0f));
        }
      }
    }
  }

  if (UWidget *GridArea = GetWidgetFromName(TEXT("Overlay_1"))) {
    if (UVerticalBoxSlot *GridAreaSlot =
            Cast<UVerticalBoxSlot>(GridArea->Slot)) {
      FSlateChildSize AutoSize;
      AutoSize.SizeRule = ESlateSizeRule::Automatic;
      GridAreaSlot->SetSize(AutoSize);
      GridAreaSlot->SetHorizontalAlignment(HAlign_Center);
      GridAreaSlot->SetVerticalAlignment(VAlign_Top);
    }
  }

  if (IsValid(Switcher)) {
    if (UOverlaySlot *SwitcherSlot = Cast<UOverlaySlot>(Switcher->Slot)) {
      SwitcherSlot->SetHorizontalAlignment(HAlign_Center);
      SwitcherSlot->SetVerticalAlignment(VAlign_Top);
    }
    auto AlignGridSlot = [](UNI_InventoryGrid *Grid) {
      if (!IsValid(Grid)) return;
      if (UWidgetSwitcherSlot *GridSlot = Cast<UWidgetSwitcherSlot>(Grid->Slot)) {
        GridSlot->SetHorizontalAlignment(HAlign_Center);
        GridSlot->SetVerticalAlignment(VAlign_Top);
      }
    };
    AlignGridSlot(Grid_All);
    AlignGridSlot(Grid_Consumables);
    AlignGridSlot(Grid_Craftables);
  }

  if (UWidget *SortBar = GetWidgetFromName(TEXT("HorizontalBox_SortBar"))) {
    if (UVerticalBoxSlot *SortBarSlot = Cast<UVerticalBoxSlot>(SortBar->Slot)) {
      SortBarSlot->SetHorizontalAlignment(HAlign_Fill);
      SortBarSlot->SetVerticalAlignment(VAlign_Center);
      SortBarSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
    }
  }
  if (IsValid(Button_Sort)) {
    if (UTextBlock *SortBtnLabel = Cast<UTextBlock>(Button_Sort->GetChildAt(0))) {
      const FSlateFontInfo SortBtnFont = FNI_FontUtils::MakeFontInfo(13, TEXT("Bold"));
      if (SortBtnFont.HasValidFont()) SortBtnLabel->SetFont(SortBtnFont);
      SortBtnLabel->SetJustification(ETextJustify::Center);
    }
  }
  RefreshSortControlsVisibility(IsValid(Switcher) && Switcher->IsVisible());
}

void UNI_SpatialInventoryWidget::BindCloseButton() {
  if (!IsValid(WBP_CloseButton)) return;

  UButton *CloseButton =
      Cast<UButton>(WBP_CloseButton->GetWidgetFromName(TEXT("Button")));
  if (!IsValid(CloseButton) && IsValid(WBP_CloseButton->WidgetTree)) {
    WBP_CloseButton->WidgetTree->ForEachWidget([&CloseButton](UWidget *ChildWidget) {
      if (!IsValid(CloseButton)) CloseButton = Cast<UButton>(ChildWidget);
    });
  }
  if (!IsValid(CloseButton)) return;

  FButtonStyle BtnStyle = CloseButton->GetStyle();
  BtnStyle.SetNormalPadding(FMargin(0.0f));
  BtnStyle.SetPressedPadding(FMargin(0.0f));
  CloseButton->SetStyle(BtnStyle);

  UTextBlock *CloseLabel = Cast<UTextBlock>(CloseButton->GetChildAt(0));
  if (!IsValid(CloseLabel) && WBP_CloseButton->WidgetTree) {
    CloseLabel = WBP_CloseButton->WidgetTree->ConstructWidget<UTextBlock>(
        UTextBlock::StaticClass(), TEXT("Text_CloseMark"));
    if (IsValid(CloseLabel)) {
      CloseButton->AddChild(CloseLabel);
    }
  }
  if (IsValid(CloseLabel)) {
    CloseLabel->SetText(FText::FromString(TEXT("×")));
    const FSlateFontInfo CloseFont = FNI_FontUtils::MakeFontInfo(20, TEXT("Bold"));
    if (CloseFont.HasValidFont()) CloseLabel->SetFont(CloseFont);
    CloseLabel->SetColorAndOpacity(
        FSlateColor(FLinearColor(0.95f, 0.96f, 0.98f, 1.0f)));
    CloseLabel->SetJustification(ETextJustify::Center);
    CloseLabel->SetVisibility(ESlateVisibility::HitTestInvisible);
    if (UButtonSlot *BtnSlot = Cast<UButtonSlot>(CloseLabel->Slot)) {
      BtnSlot->SetHorizontalAlignment(HAlign_Center);
      BtnSlot->SetVerticalAlignment(VAlign_Center);
      BtnSlot->SetPadding(FMargin(0.0f));
    }
  }

  CloseButton->OnClicked.RemoveDynamic(
      this, &UNI_SpatialInventoryWidget::HandleCloseButtonClicked);
  CloseButton->OnClicked.AddDynamic(
      this, &UNI_SpatialInventoryWidget::HandleCloseButtonClicked);
}

void UNI_SpatialInventoryWidget::HandleCloseButtonClicked() {
  UNI_InventoryBaseComponent *ControllerInventory =
      GetInteractionControllerInventory();
  if (!IsValid(ControllerInventory)) {
    ControllerInventory =
        UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer());
  }
  UNI_InventoryBaseComponent *DisplayedInventory =
      GetDisplayedInventoryComponent();
  const bool bClosingExternal = IsValid(DisplayedInventory) &&
                                IsValid(ControllerInventory) &&
                                DisplayedInventory != ControllerInventory;

  if (IsValid(ControllerInventory) &&
      (ControllerInventory->HasActiveInventoryInteraction() || bClosingExternal)) {
    UNI_InventoryBaseComponent *TargetInventory =
        ControllerInventory->GetActiveInteractionTargetInventory();
    if (!IsValid(TargetInventory) && DisplayedInventory != ControllerInventory) {
      TargetInventory = DisplayedInventory;
    }

    ControllerInventory->EndInventoryInteraction();

    if (IsValid(TargetInventory)) {
      TargetInventory->CloseInventoryMenuForViewer();
    }
    if (IsValid(DisplayedInventory) && DisplayedInventory != TargetInventory) {
      DisplayedInventory->CloseInventoryMenuForViewer();
    }
    ControllerInventory->CloseInventoryMenuForViewer();
    return;
  }

  if (IsValid(DisplayedInventory)) {
    DisplayedInventory->CloseInventoryMenuForViewer();
  }
}

void UNI_SpatialInventoryWidget::OnInventoryMenuToggled(bool bIsOpen) {
  ApplyInventoryViewportLayout();
  ApplyInventoryPanelLayout();

  if (!bIsOpen) {
    OnItemUnHovered();
    ShowAll();

    if (IsValid(CanvasPanel)) {
      CanvasPanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }

    if (IsValid(Switcher)) {
      Switcher->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (Button_All) {
      Button_All->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (Button_Consumables) {
      Button_Consumables->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (Button_Craftables) {
      Button_Craftables->SetVisibility(ESlateVisibility::Collapsed);
    }

    if (IsValid(EquipmentPanelWidget)) {
      EquipmentPanelWidget->SetVisibility(ESlateVisibility::Collapsed);
    }

    RefreshSortControlsVisibility(false);
    return;
  }

  if (IsValid(Switcher)) {
    Switcher->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
  }

  if (Button_All) {
    Button_All->SetVisibility(ESlateVisibility::Visible);
  }

  if (Button_Consumables) {
    Button_Consumables->SetVisibility(ESlateVisibility::Visible);
  }

  if (Button_Craftables) {
    Button_Craftables->SetVisibility(ESlateVisibility::Visible);
  }

  RefreshSortControlsVisibility(true);
  RefreshEquipmentSlotsBinding();

  if (ActiveGrid.IsValid()) {
    ActiveGrid->RefreshInventoryView();
  }

  ApplyInventoryHitTestPolicy();
}

void UNI_SpatialInventoryWidget::NativeTick(const FGeometry &MyGeometry,
                                            float InDeltaTime) {
  Super::NativeTick(MyGeometry, InDeltaTime);

  if (!IsValid(ItemDescription) || !ItemDescription->IsVisible() || !IsValid(CanvasPanel)) return;

  SetItemDescriptionSizeAndPosition(ItemDescription, CanvasPanel);
}

void UNI_SpatialInventoryWidget::SetItemDescriptionSizeAndPosition(
    UNI_ItemDescription *Description, UCanvasPanel *Canvas) const {
  if (!IsValid(GetOwningPlayer())) return;
  UCanvasPanelSlot *DescSlot =
      UWidgetLayoutLibrary::SlotAsCanvasSlot(Description);
  if (!IsValid(DescSlot) || !IsValid(Canvas) || !IsValid(Description)) return;

  const FVector2D ItemDescSize = Description->GetBoxSize();
  DescSlot->SetSize(ItemDescSize);

  const FVector2D MouseViewportPos = UWidgetLayoutLibrary::GetMousePositionOnViewport(GetOwningPlayer());
  const FVector2D CanvasViewportPos = UNI_WidgetUtils::GetWidgetPosition(Canvas);
  const FVector2D LocalMousePos = MouseViewportPos - CanvasViewportPos;

  const FVector2D ClampedPosition = UNI_WidgetUtils::GetClampedWidgetPosition(
      UNI_WidgetUtils::GetWidgetSize(Canvas), ItemDescSize, LocalMousePos);
  DescSlot->SetPosition(ClampedPosition);
}

void UNI_SpatialInventoryWidget::OnItemHovered(UNI_InventoryItem *Item) {
  if (!IsValid(Item) || !IsValid(GetOwningPlayer())) return;

  PendingDescriptionItem = Item;
  UNI_ItemDescription *Desc = GetItemDescription();
  if (!IsValid(Desc)) return;

  GetOwningPlayer()->GetWorldTimerManager().ClearTimer(DescriptionTimer);

  TWeakObjectPtr<UNI_SpatialInventoryWidget> WeakThis(this);
  GetOwningPlayer()->GetWorldTimerManager().SetTimer(
      DescriptionTimer,
      FTimerDelegate::CreateLambda([WeakThis]() {
        if (!WeakThis.IsValid()) return;
        UNI_SpatialInventoryWidget *Widget = WeakThis.Get();
        if (!Widget->PendingDescriptionItem.IsValid() || !IsValid(Widget->GetOwningPlayer())) return;

        UNI_ItemDescription *ItemDesc = Widget->GetItemDescription();
        if (!IsValid(ItemDesc)) return;

        ItemDesc->ResetDescription();
        Widget->PendingDescriptionItem->GetItemManifest().AssimilateInventoryFragments(ItemDesc);

        UNI_InventoryBaseComponent *DisplayedInv = Widget->GetDisplayedInventoryComponent();
        const bool bIsShopView = IsValid(DisplayedInv) && DisplayedInv->IsShopInventory();
        const int32 EffectiveShopBuyPrice = bIsShopView
            ? DisplayedInv->GetEffectiveShopUnitPrice(
                  Widget->PendingDescriptionItem.Get(), true, Widget->GetOwningPlayer())
            : 0;
        const FGameplayTag TagToSuppress =
            bIsShopView ? FragmentTags::SellPriceFragment
                        : FragmentTags::BuyPriceFragment;
        ItemDesc->ApplyFunction([TagToSuppress, bIsShopView, EffectiveShopBuyPrice](UNI_CompositeBase *Component) {
          if (!IsValid(Component)) return;
          if (Component->GetFragmentTag().MatchesTagExact(TagToSuppress)) {
            Component->Collapse();
            return;
          }
          if (bIsShopView && Component->GetFragmentTag().MatchesTagExact(FragmentTags::BuyPriceFragment)) {
            if (UNI_Leaf_LabeledValue *LabeledLeaf = Cast<UNI_Leaf_LabeledValue>(Component)) {
              LabeledLeaf->SetText_Value(FText::AsNumber(EffectiveShopBuyPrice), false);
              if (EffectiveShopBuyPrice > 0) LabeledLeaf->Expand();
            }
          }
        });

        ItemDesc->SetVisibility(ESlateVisibility::HitTestInvisible);
        ItemDesc->ForceLayoutPrepass();
        if (IsValid(Widget->CanvasPanel)) {
          Widget->SetItemDescriptionSizeAndPosition(ItemDesc, Widget->CanvasPanel);
        }
      }),
      DescriptionTimerDelay, false);
}

void UNI_SpatialInventoryWidget::OnItemUnHovered() {
  PendingDescriptionItem.Reset();

  if (IsValid(ItemDescription)) {
    ItemDescription->SetVisibility(ESlateVisibility::Collapsed);
  }

  if (IsValid(GetOwningPlayer())) {
    GetOwningPlayer()->GetWorldTimerManager().ClearTimer(DescriptionTimer);
  }
}

bool UNI_SpatialInventoryWidget::HasHoverItem() const {
  return HasAnyGridHoverItem();
}

FNI_SlotAvailabilityResult
UNI_SpatialInventoryWidget::HasRoomForItem(UNI_ItemComponent *ItemComponent) {
  if (IsValid(Grid_All)) return Grid_All->HasRoomForItem(ItemComponent);

  switch (
      UNI_InventoryStatics::GetItemCategoryFromItemComponent(ItemComponent)) {
  case ENI_ItemCategory::Consumable:
    return Grid_Consumables ? Grid_Consumables->HasRoomForItem(ItemComponent) : FNI_SlotAvailabilityResult();
  case ENI_ItemCategory::Craftable:
    return Grid_Craftables ? Grid_Craftables->HasRoomForItem(ItemComponent) : FNI_SlotAvailabilityResult();
  default:
    return FNI_SlotAvailabilityResult();
  }
}

FReply UNI_SpatialInventoryWidget::NativeOnMouseButtonDown(
    const FGeometry &InGeometry, const FPointerEvent &InMouseEvent) {
  OnItemUnHovered();
  if (ActiveGrid.IsValid()) ActiveGrid->CloseItemPopUp();

  UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  UNI_InventoryBaseComponent *ControllerInv = GetInteractionControllerInventory();
  if (!IsValid(ControllerInv)) ControllerInv = DisplayedInv;

  if (IsValid(ControllerInv) && ControllerInv->HasLocalDragItem()) {
    if (InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton) {
      ControllerInv->ClearLocalDrag(true);
      return FReply::Handled();
    }

    if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton) {
      const FVector2D ScreenPos = InMouseEvent.GetScreenSpacePosition();
      UWidget *InventoryPanel = GetInventoryPanelWidget();
      UWidget *EquipPanel = GetEquipmentPanelWidget();
      const bool bInsideOwnPanel =
          (IsValid(InventoryPanel) && InventoryPanel->GetCachedGeometry().IsUnderLocation(ScreenPos)) ||
          (IsValid(EquipPanel) && EquipPanel->IsVisible() &&
           EquipPanel->GetCachedGeometry().IsUnderLocation(ScreenPos));

      if (bInsideOwnPanel) {
        if (IsValid(DisplayedInv) && DisplayedInv->IsShopInventory() &&
            !ControllerInv->IsLocalDragFromEquipment() &&
            ControllerInv->GetLocalDragSourceInventory() != DisplayedInv) {
          ControllerInv->CommitLocalDragToInventory(DisplayedInv, INDEX_NONE);
          return FReply::Handled();
        }
        ControllerInv->ClearLocalDrag(true);
        return FReply::Handled();
      }

      auto IsInsideInventoryWidgetPanels = [&ScreenPos](UNI_InventoryBaseWidget *OtherMenu) -> bool {
        if (!IsValid(OtherMenu) || !OtherMenu->IsVisible()) return false;
        if (UWidget *OtherPanel = OtherMenu->GetInventoryPanelWidget()) {
          if (OtherPanel->GetCachedGeometry().IsUnderLocation(ScreenPos)) return true;
        }
        if (UWidget *OtherEquip = OtherMenu->GetEquipmentPanelWidget()) {
          if (OtherEquip->IsVisible() && OtherEquip->GetCachedGeometry().IsUnderLocation(ScreenPos)) return true;
        }
        return false;
      };

      UNI_InventoryBaseComponent *PairedTargetInv = ControllerInv->GetActiveInteractionTargetInventory();
      if (!IsInsideInventoryWidgetPanels(ControllerInv->GetInventoryMenu()) &&
          (!IsValid(PairedTargetInv) || !IsInsideInventoryWidgetPanels(PairedTargetInv->GetInventoryMenu()))) {
        ControllerInv->DropLocalDragToWorld();
        return FReply::Handled();
      }
    }
  }

  if (ActiveGrid.IsValid() && ActiveGrid->HasHoverItem()) {
    ActiveGrid->PutHoverItemBack();
  }

  return FReply::Handled();
}

FReply UNI_SpatialInventoryWidget::NativeOnMouseButtonUp(
    const FGeometry &InGeometry, const FPointerEvent &InMouseEvent) {
  if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) {
    return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
  }

  UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  UNI_InventoryBaseComponent *ControllerInv = GetInteractionControllerInventory();
  if (!IsValid(ControllerInv)) ControllerInv = DisplayedInv;

  if (!IsValid(ControllerInv) || !ControllerInv->HasLocalDragItem()) {
    return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
  }

  const FVector2D ScreenPos = InMouseEvent.GetScreenSpacePosition();
  if (!ControllerInv->ShouldCommitLocalDragOnMouseUp(ScreenPos, nullptr, INDEX_NONE)) {
    return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
  }

  UWidget *InventoryPanel = GetInventoryPanelWidget();
  UWidget *EquipPanel = GetEquipmentPanelWidget();
  const bool bInsideOwnPanel =
      (IsValid(InventoryPanel) && InventoryPanel->GetCachedGeometry().IsUnderLocation(ScreenPos)) ||
      (IsValid(EquipPanel) && EquipPanel->IsVisible() &&
       EquipPanel->GetCachedGeometry().IsUnderLocation(ScreenPos));

  if (bInsideOwnPanel) {
    if (IsValid(DisplayedInv) && DisplayedInv->IsShopInventory() &&
        !ControllerInv->IsLocalDragFromEquipment() &&
        ControllerInv->GetLocalDragSourceInventory() != DisplayedInv) {
      ControllerInv->CommitLocalDragToInventory(DisplayedInv, INDEX_NONE);
      return FReply::Handled();
    }
    ControllerInv->ClearLocalDrag(true);
    return FReply::Handled();
  }

  auto IsInsideInventoryWidgetPanels = [&ScreenPos](UNI_InventoryBaseWidget *OtherMenu) -> bool {
    if (!IsValid(OtherMenu) || !OtherMenu->IsVisible()) return false;
    if (UWidget *OtherPanel = OtherMenu->GetInventoryPanelWidget()) {
      if (OtherPanel->GetCachedGeometry().IsUnderLocation(ScreenPos)) return true;
    }
    if (UWidget *OtherEquip = OtherMenu->GetEquipmentPanelWidget()) {
      if (OtherEquip->IsVisible() && OtherEquip->GetCachedGeometry().IsUnderLocation(ScreenPos)) return true;
    }
    return false;
  };

  UNI_InventoryBaseComponent *PairedTargetInv = ControllerInv->GetActiveInteractionTargetInventory();
  if (!IsInsideInventoryWidgetPanels(ControllerInv->GetInventoryMenu()) &&
      (!IsValid(PairedTargetInv) || !IsInsideInventoryWidgetPanels(PairedTargetInv->GetInventoryMenu()))) {
    ControllerInv->DropLocalDragToWorld();
    return FReply::Handled();
  }

  return FReply::Handled();
}

TSubclassOf<UNI_ItemDescription> UNI_SpatialInventoryWidget::ResolveItemDescriptionClass() {
  if (ItemDescriptionClass && ItemDescriptionClass != UNI_ItemDescription::StaticClass()) return ItemDescriptionClass;

  const TSoftClassPtr<UUserWidget> &DefaultSoftClass =
      UNI_DeveloperSettings::GetActiveConfig().DefaultItemDescriptionClass;
  if (UClass *LoadedClass = DefaultSoftClass.LoadSynchronous();
      LoadedClass && LoadedClass->IsChildOf(UNI_ItemDescription::StaticClass())) {
    ItemDescriptionClass = LoadedClass;
  }
  return ItemDescriptionClass;
}

UNI_ItemDescription *UNI_SpatialInventoryWidget::GetItemDescription() {
  ResolveItemDescriptionClass();
  if (!IsValid(ItemDescription) && IsValid(CanvasPanel) && ItemDescriptionClass) {
    if (APlayerController *OwningPC = GetOwningPlayer()) {
      ItemDescription = CreateWidget<UNI_ItemDescription>(OwningPC, ItemDescriptionClass);
    } else if (UWorld *World = GetWorld()) {
      ItemDescription = CreateWidget<UNI_ItemDescription>(World, ItemDescriptionClass);
    }
    if (IsValid(ItemDescription)) {
      UPanelSlot *PanelSlot = CanvasPanel->AddChild(ItemDescription);
      if (UCanvasPanelSlot *CanvasSlot = Cast<UCanvasPanelSlot>(PanelSlot)) {
        CanvasSlot->SetAutoSize(true);
        CanvasSlot->SetZOrder(3);
      }
      ItemDescription->SetVisibility(ESlateVisibility::Collapsed);
    }
  }

  return ItemDescription;
}

void UNI_SpatialInventoryWidget::ShowAll() {
  SetActiveGrid(Grid_All, Button_All);
}

void UNI_SpatialInventoryWidget::ShowConsumables() {
  SetActiveGrid(Grid_Consumables, Button_Consumables);
}

void UNI_SpatialInventoryWidget::ShowCraftables() {
  SetActiveGrid(Grid_Craftables, Button_Craftables);
}

void UNI_SpatialInventoryWidget::SetActiveGrid(UNI_InventoryGrid *Grid,
                                               UButton *Button) {
  if (!IsValid(Grid) || !IsValid(Button)) return;
  if (HasAnyGridHoverItem() && ActiveGrid.Get() != Grid) return;

  if (ActiveGrid.IsValid()) {
    ActiveGrid->OnHide();
  }

  ActiveGrid = Grid;

  if (UWidgetSwitcherSlot *SwitcherSlot =
          Cast<UWidgetSwitcherSlot>(Grid->Slot)) {
    SwitcherSlot->SetHorizontalAlignment(HAlign_Center);
    SwitcherSlot->SetVerticalAlignment(VAlign_Top);
  }

  DisableButton(Button);
  if (IsValid(Switcher)) {
    Switcher->SetActiveWidget(Grid);
  }

  if (IsValid(Grid_All)) Grid_All->SetVisibility(Grid == Grid_All ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
  if (IsValid(Grid_Consumables)) Grid_Consumables->SetVisibility(Grid == Grid_Consumables ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
  if (IsValid(Grid_Craftables)) Grid_Craftables->SetVisibility(Grid == Grid_Craftables ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);

  ActiveGrid->SetGridPanelVisibility(ESlateVisibility::Visible);
  ActiveGrid->InvalidateCachedLayout();
  ActiveGrid->ApplyGridLayoutSizing();
  ActiveGrid->RefreshInventoryView();
}

void UNI_SpatialInventoryWidget::DisableButton(UButton *Button) {
  if (Button_All) {
    Button_All->SetIsEnabled(true);
  }

  if (Button_Consumables) {
    Button_Consumables->SetIsEnabled(true);
  }

  if (Button_Craftables) {
    Button_Craftables->SetIsEnabled(true);
  }

  Button->SetIsEnabled(false);
}

bool UNI_SpatialInventoryWidget::HasAnyGridHoverItem() const {
  if (IsValid(Grid_All) && Grid_All->HasHoverItem()) return true;
  if (IsValid(Grid_Consumables) && Grid_Consumables->HasHoverItem()) return true;
  if (IsValid(Grid_Craftables) && Grid_Craftables->HasHoverItem()) return true;
  return false;
}

void UNI_SpatialInventoryWidget::PopulateSortRuleOptions() {
  if (!IsValid(ComboBox_SortRule)) return;
  ComboBox_SortRule->ClearOptions();
  ComboBox_SortRule->AddOption(NSLOCTEXT("NormalInventory", "SortRule_CategoryThenTag", "按分类整理").ToString());
  ComboBox_SortRule->AddOption(NSLOCTEXT("NormalInventory", "SortRule_TagAlphabetical", "按名称排序").ToString());
  ComboBox_SortRule->AddOption(NSLOCTEXT("NormalInventory", "SortRule_QualityDescending", "按品质降序").ToString());
  ComboBox_SortRule->AddOption(NSLOCTEXT("NormalInventory", "SortRule_StackCountDesc", "按堆叠数量").ToString());
  ComboBox_SortRule->SetSelectedIndex(0);
}

UWidget *UNI_SpatialInventoryWidget::HandleGenerateSortRuleWidget(FString Item) {
  GeneratedSortRuleOptionWidgets.RemoveAll([](const TObjectPtr<UWidget> &Entry) {
    return !IsValid(Entry) || !Entry->GetCachedWidget().IsValid();
  });

  UTextBlock *OptionText = WidgetTree
      ? WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass())
      : NewObject<UTextBlock>(this);
  if (!IsValid(OptionText)) return nullptr;

  OptionText->SetText(FText::FromString(Item));
  FSlateFontInfo FontInfo = FNI_FontUtils::MakeFontInfo(13, TEXT("Regular"));
  if (!FontInfo.HasValidFont() && IsValid(ComboBox_SortRule)) {
    FontInfo = ComboBox_SortRule->GetFont();
  }
  if (FontInfo.HasValidFont()) OptionText->SetFont(FontInfo);
  if (IsValid(ComboBox_SortRule)) {
    OptionText->SetColorAndOpacity(ComboBox_SortRule->GetForegroundColor());
  }
  GeneratedSortRuleOptionWidgets.Add(OptionText);
  return OptionText;
}

void UNI_SpatialInventoryWidget::RefreshSortControlsVisibility(bool bMenuOpen) {
  const UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  const bool bShouldShow = bMenuOpen && (!IsValid(DisplayedInv) || !DisplayedInv->IsShopInventory());
  UWidget *SortBar = GetWidgetFromName(TEXT("HorizontalBox_SortBar"));
  if (!IsValid(SortBar) && IsValid(ComboBox_SortRule) &&
      IsValid(ComboBox_SortRule->GetParent()) &&
      ComboBox_SortRule->GetParent()->GetFName() == TEXT("HorizontalBox_SortBar")) {
    SortBar = ComboBox_SortRule->GetParent();
  }
  if (IsValid(SortBar)) {
    SortBar->SetVisibility(bShouldShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
  }
  if (IsValid(ComboBox_SortRule)) {
    ComboBox_SortRule->SetVisibility(bShouldShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
  }
  if (IsValid(Button_Sort)) {
    Button_Sort->SetVisibility(bShouldShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
  }
}

ENI_InventorySortRule UNI_SpatialInventoryWidget::GetSelectedSortRule() const {
  if (!IsValid(ComboBox_SortRule)) return ENI_InventorySortRule::CategoryThenTag;
  switch (ComboBox_SortRule->GetSelectedIndex()) {
  case 1:
    return ENI_InventorySortRule::TagAlphabetical;
  case 2:
    return ENI_InventorySortRule::QualityDescending;
  case 3:
    return ENI_InventorySortRule::StackCountDesc;
  case 0:
  default:
    return ENI_InventorySortRule::CategoryThenTag;
  }
}

void UNI_SpatialInventoryWidget::HandleSortButtonClicked() {
  UNI_InventoryBaseComponent *DisplayedInv = GetDisplayedInventoryComponent();
  if (!IsValid(DisplayedInv) || DisplayedInv->IsShopInventory()) return;
  UNI_InventoryBaseComponent *ControllerInv = GetInteractionControllerInventory();
  UNI_InventoryBaseComponent *CommandSender = IsValid(ControllerInv) ? ControllerInv : DisplayedInv;
  if (!IsValid(CommandSender)) return;
  CommandSender->RequestSortInventory(DisplayedInv, GetSelectedSortRule(), true);
}

void UNI_SpatialInventoryWidget::HandleSortRuleSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType) {
  if (SelectionType == ESelectInfo::Direct) return;
  HandleSortButtonClicked();
}
