// Copyright @Xilan

#include "UI/NI_InventoryBaseWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/Image.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"

void UNI_InventoryBaseWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	BindBaseDelegates();
	ApplyInventoryHitTestPolicy();
	ConfigureMoneyDisplayStyle();
	RefreshMoneyDisplay();
}

void UNI_InventoryBaseWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BindBaseDelegates();
	RefreshMoneyDisplay();
}

void UNI_InventoryBaseWidget::NativeDestruct()
{
	UnbindBaseDelegates();
	Super::NativeDestruct();
}

UWidget* UNI_InventoryBaseWidget::GetInventoryPanelWidget() const
{
	if (UWidget* NamedOverlay = GetWidgetFromName(TEXT("Overlay_Inventory"))) return NamedOverlay;
	return WidgetTree ? WidgetTree->RootWidget.Get() : nullptr;
}

void UNI_InventoryBaseWidget::OnInventoryTransactionFailed_Implementation(const FNI_InventoryTransactionResult& Result)
{
	(void)Result;
}

FReply UNI_InventoryBaseWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::B || Key == EKeys::I || Key == EKeys::Escape)
	{
		UNI_InventoryBaseComponent* TargetComp = InteractionControllerInventory.IsValid()
			? InteractionControllerInventory.Get()
			: DisplayedInventoryComponent.Get();
		if (Key == EKeys::Escape && IsValid(TargetComp) && TargetComp->HasLocalDragItem())
		{
			TargetComp->ClearLocalDrag(true);
			return FReply::Handled();
		}

		const bool bClosingExternal = DisplayedInventoryComponent.IsValid() &&
			IsValid(TargetComp) &&
			DisplayedInventoryComponent.Get() != TargetComp;
		if (IsValid(TargetComp))
		{
			if (TargetComp->HasActiveInventoryInteraction() || bClosingExternal)
			{
				UNI_InventoryBaseComponent* PairedTarget = TargetComp->GetActiveInteractionTargetInventory();
				TargetComp->EndInventoryInteraction();
				if (IsValid(PairedTarget)) PairedTarget->CloseInventoryMenuForViewer();
				if (DisplayedInventoryComponent.IsValid()) DisplayedInventoryComponent->CloseInventoryMenuForViewer();
				TargetComp->CloseInventoryMenuForViewer();
			}
			else if (TargetComp->IsMenuOpen())
			{
				TargetComp->ToggleInventoryMenu();
			}
			else if (DisplayedInventoryComponent.IsValid())
			{
				DisplayedInventoryComponent->CloseInventoryMenuForViewer();
			}
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

ESlateVisibility UNI_InventoryBaseWidget::GetOpenVisibility() const
{
	return HasActiveLocalDrag() ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible;
}

void UNI_InventoryBaseWidget::ApplyInventoryHitTestPolicy()
{
	const ESlateVisibility OpenVisibility = GetOpenVisibility();
	SetVisibility(OpenVisibility);

	if (WidgetTree && IsValid(WidgetTree->RootWidget))
	{
		WidgetTree->RootWidget->SetVisibility(OpenVisibility);
	}
}

bool UNI_InventoryBaseWidget::HasActiveLocalDrag() const
{
	const UNI_InventoryBaseComponent* ControllerInv = InteractionControllerInventory.IsValid()
		? InteractionControllerInventory.Get()
		: DisplayedInventoryComponent.Get();
	return IsValid(ControllerInv) && ControllerInv->HasLocalDragItem();
}

bool UNI_InventoryBaseWidget::IsInventoryMenuOpenForHitTest() const
{
	if (DisplayedInventoryComponent.IsValid()) return DisplayedInventoryComponent->IsMenuOpen();
	return GetVisibility() != ESlateVisibility::Collapsed && GetVisibility() != ESlateVisibility::Hidden;
}

void UNI_InventoryBaseWidget::BindBaseDelegates()
{
	if (DisplayedInventoryComponent.IsValid())
	{
		DisplayedInventoryComponent->OnMoneyChanged.AddUniqueDynamic(
			this,
			&UNI_InventoryBaseWidget::HandleDisplayedInventoryMoneyChanged);
		DisplayedInventoryComponent->OnInventoryMenuToggled.AddUniqueDynamic(
			this,
			&UNI_InventoryBaseWidget::HandleMoneyDisplayMenuToggled);
	}

	if (InteractionControllerInventory.IsValid() &&
		InteractionControllerInventory.Get() != DisplayedInventoryComponent.Get())
	{
		InteractionControllerInventory->OnInventoryMenuToggled.AddUniqueDynamic(
			this,
			&UNI_InventoryBaseWidget::HandleMoneyDisplayMenuToggled);
	}

	RefreshLocalDragBinding();
	bBaseDelegatesBound = true;
}

void UNI_InventoryBaseWidget::UnbindBaseDelegates()
{
	UnbindLocalDragDelegate();
	UnbindDisplayedMoneyDelegates(DisplayedInventoryComponent.Get());
	UnbindInteractionMoneyDelegates(InteractionControllerInventory.Get());
	bBaseDelegatesBound = false;
}

void UNI_InventoryBaseWidget::SetDisplayedInventoryComponent(
	UNI_InventoryBaseComponent* InInventory)
{
	if (DisplayedInventoryComponent.Get() == InInventory && bBaseDelegatesBound)
	{
		RefreshMoneyDisplay();
		return;
	}

	UnbindDisplayedMoneyDelegates(DisplayedInventoryComponent.Get());
	DisplayedInventoryComponent = InInventory;
	LastDisplayedMoney = INDEX_NONE;

	BindBaseDelegates();
	RefreshMoneyDisplay();
	if (IsInventoryMenuOpenForHitTest()) ApplyInventoryHitTestPolicy();
}

void UNI_InventoryBaseWidget::SetInteractionControllerInventory(
	UNI_InventoryBaseComponent* InInventory)
{
	if (InteractionControllerInventory.Get() == InInventory && bBaseDelegatesBound)
	{
		RefreshMoneyDisplay();
		return;
	}

	UnbindInteractionMoneyDelegates(InteractionControllerInventory.Get());
	InteractionControllerInventory = InInventory;

	BindBaseDelegates();
	RefreshMoneyDisplay();
	if (IsInventoryMenuOpenForHitTest()) ApplyInventoryHitTestPolicy();
}

void UNI_InventoryBaseWidget::RefreshMoneyDisplay()
{
	if (IsValid(MoneyText))
	{
		const int32 Money = DisplayedInventoryComponent.IsValid()
			? FMath::Max(0, DisplayedInventoryComponent->GetMoney())
			: 0;
		if (Money != LastDisplayedMoney)
		{
			LastDisplayedMoney = Money;
			MoneyText->SetText(FText::AsNumber(Money));
		}
	}

	if (IsValid(MoneyDisplayWidget))
	{
		const ESlateVisibility DesiredVis = ShouldShowMoneyDisplay()
			? ESlateVisibility::HitTestInvisible
			: ESlateVisibility::Collapsed;
		if (MoneyDisplayWidget->GetVisibility() != DesiredVis)
		{
			MoneyDisplayWidget->SetVisibility(DesiredVis);
		}
	}
}

void UNI_InventoryBaseWidget::HandleDisplayedInventoryMoneyChanged(
	int32 OldMoney,
	int32 NewMoney)
{
	(void)OldMoney;
	(void)NewMoney;
	if (!DisplayedInventoryComponent.IsValid()) return;
	RefreshMoneyDisplay();
}

void UNI_InventoryBaseWidget::HandleMoneyDisplayMenuToggled(bool bIsOpen)
{
	(void)bIsOpen;
	if (!IsVisible() || !DisplayedInventoryComponent.IsValid()) return;
	RefreshMoneyDisplay();
}

void UNI_InventoryBaseWidget::HandleInventoryTransactionCompleted(const FNI_InventoryTransactionResult& Result)
{
	if (Result.bSuccess || !IsVisible() || !DisplayedInventoryComponent.IsValid()) return;
	OnInventoryTransactionFailed(Result);
}

bool UNI_InventoryBaseWidget::ShouldShowMoneyDisplay() const
{
	if (!IsValid(MoneyDisplayWidget) || !DisplayedInventoryComponent.IsValid()) return false;

	if (DisplayedInventoryComponent->IsShopInventory()) return true;
	if (InteractionControllerInventory.IsValid() && DisplayedInventoryComponent == InteractionControllerInventory) return true;

	const UNI_InventoryBaseComponent* InteractionTargetInventory =
		InteractionControllerInventory.IsValid()
			? InteractionControllerInventory->GetActiveInteractionTargetInventory()
			: nullptr;

	return InteractionControllerInventory.IsValid() &&
		InteractionControllerInventory->HasActiveInventoryInteraction() &&
		IsValid(InteractionTargetInventory) &&
		InteractionTargetInventory->IsShopInventory();
}

void UNI_InventoryBaseWidget::ConfigureMoneyDisplayStyle() const
{
	if (IsValid(MoneyDisplayWidget))
	{
		if (UPanelWidget* MoneyPanel = Cast<UPanelWidget>(MoneyDisplayWidget))
		{
			if (IsValid(MoneyText) && MoneyText->GetParent() != MoneyPanel)
			{
				MoneyPanel->AddChild(MoneyText);
			}
		}

		if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(MoneyDisplayWidget->Slot))
		{
			OverlaySlot->SetHorizontalAlignment(HAlign_Left);
			OverlaySlot->SetVerticalAlignment(VAlign_Top);
			OverlaySlot->SetPadding(FMargin(28.0f, 32.0f, 24.0f, 0.0f));
		}
	}

	if (IsValid(MoneyIcon))
	{
		FSlateBrush MoneyBrush;
		MoneyBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		MoneyBrush.TintColor = FSlateColor(FLinearColor(0.98f, 0.74f, 0.16f, 1.0f));
		MoneyBrush.ImageSize = FVector2D(20.0f, 20.0f);
		MoneyBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		MoneyBrush.OutlineSettings.Color = FSlateColor(FLinearColor(1.0f, 0.92f, 0.55f, 0.95f));
		MoneyBrush.OutlineSettings.Width = 2.0f;
		MoneyBrush.OutlineSettings.bUseBrushTransparency = true;
		MoneyIcon->SetBrush(MoneyBrush);
		MoneyIcon->SetDesiredSizeOverride(FVector2D(20.0f, 20.0f));
		MoneyIcon->SetColorAndOpacity(FLinearColor::White);

		if (UHorizontalBoxSlot* IconSlot = Cast<UHorizontalBoxSlot>(MoneyIcon->Slot))
		{
			IconSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
			IconSlot->SetHorizontalAlignment(HAlign_Center);
			IconSlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	if (IsValid(MoneyText))
	{
		MoneyText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 16));
		MoneyText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.90f, 0.45f, 1.0f)));
		MoneyText->SetShadowOffset(FVector2D(1.0f, 1.0f));
		MoneyText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.75f));

		if (UHorizontalBoxSlot* TextSlot = Cast<UHorizontalBoxSlot>(MoneyText->Slot))
		{
			TextSlot->SetPadding(FMargin(0.0f));
			TextSlot->SetHorizontalAlignment(HAlign_Center);
			TextSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
}

void UNI_InventoryBaseWidget::UnbindDisplayedMoneyDelegates(
	UNI_InventoryBaseComponent* Inventory)
{
	if (!IsValid(Inventory)) return;

	Inventory->OnMoneyChanged.RemoveDynamic(
		this,
		&UNI_InventoryBaseWidget::HandleDisplayedInventoryMoneyChanged);
	Inventory->OnInventoryMenuToggled.RemoveDynamic(
		this,
		&UNI_InventoryBaseWidget::HandleMoneyDisplayMenuToggled);
}

void UNI_InventoryBaseWidget::UnbindInteractionMoneyDelegates(
	UNI_InventoryBaseComponent* Inventory)
{
	if (!IsValid(Inventory) || Inventory == DisplayedInventoryComponent.Get()) return;

	Inventory->OnInventoryMenuToggled.RemoveDynamic(
		this,
		&UNI_InventoryBaseWidget::HandleMoneyDisplayMenuToggled);
}

void UNI_InventoryBaseWidget::RefreshLocalDragBinding()
{
	UNI_InventoryBaseComponent* DesiredController = InteractionControllerInventory.IsValid()
		? InteractionControllerInventory.Get()
		: DisplayedInventoryComponent.Get();
	if (BoundDragControllerInventory.Get() == DesiredController && LocalDragStateChangedHandle.IsValid()) return;

	UnbindLocalDragDelegate();
	if (!IsValid(DesiredController)) return;

	BoundDragControllerInventory = DesiredController;
	LocalDragStateChangedHandle = DesiredController->OnLocalDragStateChanged.AddUObject(
		this, &UNI_InventoryBaseWidget::HandleLocalDragStateChanged);
	DesiredController->OnInventoryTransactionCompleted.AddUniqueDynamic(
		this, &UNI_InventoryBaseWidget::HandleInventoryTransactionCompleted);
}

void UNI_InventoryBaseWidget::UnbindLocalDragDelegate()
{
	if (BoundDragControllerInventory.IsValid())
	{
		if (LocalDragStateChangedHandle.IsValid())
		{
			BoundDragControllerInventory->OnLocalDragStateChanged.Remove(LocalDragStateChangedHandle);
		}
		BoundDragControllerInventory->OnInventoryTransactionCompleted.RemoveDynamic(
			this, &UNI_InventoryBaseWidget::HandleInventoryTransactionCompleted);
	}
	LocalDragStateChangedHandle.Reset();
	BoundDragControllerInventory.Reset();
}

void UNI_InventoryBaseWidget::HandleLocalDragStateChanged(bool bHasDragItem)
{
	(void)bHasDragItem;
	if (!DisplayedInventoryComponent.IsValid() || !IsInventoryMenuOpenForHitTest()) return;
	ApplyInventoryHitTestPolicy();
}
