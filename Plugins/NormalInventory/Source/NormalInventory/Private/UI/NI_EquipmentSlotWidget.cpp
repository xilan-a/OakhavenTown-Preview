// Copyright @Xilan

#include "UI/NI_EquipmentSlotWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_ItemDefinition.h"
#include "Data/NI_InventoryItem.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Solvers/NI_InventoryIconLoader.h"
#include "Solvers/NI_FontUtils.h"
#include "UI/NI_HoverItem.h"
#include "UI/NI_SlottedItems.h"

TSharedRef<SWidget> UNI_EquipmentSlotWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		USizeBox* RootSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_SlotRoot"));
		RootSizeBox->SetWidthOverride(72.0f);
		RootSizeBox->SetHeightOverride(72.0f);
		WidgetTree->RootWidget = RootSizeBox;

		UBorder* SlotBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_SlotFrame"));
		SlotBorder->SetBrushColor(FLinearColor(0.24f, 0.28f, 0.36f, 0.95f));
		SlotBorder->SetPadding(FMargin(3.0f));
		RootSizeBox->AddChild(SlotBorder);

		UOverlay* SlotOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_Slot"));
		SlotBorder->AddChild(SlotOverlay);

		Image_Slot = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Slot"));
		Image_Slot->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UOverlaySlot* BgSlot = SlotOverlay->AddChildToOverlay(Image_Slot))
		{
			BgSlot->SetHorizontalAlignment(HAlign_Fill);
			BgSlot->SetVerticalAlignment(VAlign_Fill);
		}

		Image_ItemIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_ItemIcon"));
		Image_ItemIcon->SetVisibility(ESlateVisibility::Collapsed);
		if (UOverlaySlot* IconSlot = SlotOverlay->AddChildToOverlay(Image_ItemIcon))
		{
			IconSlot->SetHorizontalAlignment(HAlign_Fill);
			IconSlot->SetVerticalAlignment(VAlign_Fill);
			IconSlot->SetPadding(FMargin(4.0f));
		}

		Text_AmmoCount = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_AmmoCount"));
		Text_AmmoCount->SetVisibility(ESlateVisibility::Collapsed);
		FSlateFontInfo AmmoFont = FNI_FontUtils::MakeFontInfo(10, TEXT("Bold"));
		AmmoFont.OutlineSettings.OutlineSize = 1;
		if (AmmoFont.HasValidFont()) Text_AmmoCount->SetFont(AmmoFont);
		Text_AmmoCount->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.94f, 0.72f, 1.0f)));
		if (UOverlaySlot* AmmoSlot = SlotOverlay->AddChildToOverlay(Text_AmmoCount))
		{
			AmmoSlot->SetHorizontalAlignment(HAlign_Right);
			AmmoSlot->SetVerticalAlignment(VAlign_Bottom);
			AmmoSlot->SetPadding(FMargin(2.0f, 0.0f, 4.0f, 8.0f));
		}

		USizeBox* DurabilityBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Durability"));
		DurabilityBox->SetHeightOverride(5.0f);
		DurabilityBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		ProgressBar_Durability = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("ProgressBar_Durability"));
		ProgressBar_Durability->SetVisibility(ESlateVisibility::Collapsed);
		DurabilityBox->AddChild(ProgressBar_Durability);
		if (UOverlaySlot* DurSlot = SlotOverlay->AddChildToOverlay(DurabilityBox))
		{
			DurSlot->SetHorizontalAlignment(HAlign_Fill);
			DurSlot->SetVerticalAlignment(VAlign_Bottom);
			DurSlot->SetPadding(FMargin(3.0f, 0.0f, 3.0f, 2.0f));
		}
	}
	return Super::RebuildWidget();
}

void UNI_EquipmentSlotWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ResolveOptionalWidgets();
	if (!InventoryComponent.IsValid())
	{
		SetInventoryComponent(UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer()));
	}
	else
	{
		BindDelegates();
	}
	RefreshSlotDisplay();
}

void UNI_EquipmentSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ResolveOptionalWidgets();
	BindDelegates();
	RefreshSlotDisplay();
}

void UNI_EquipmentSlotWidget::NativeDestruct()
{
	UnbindDelegates();
	Super::NativeDestruct();
}

void UNI_EquipmentSlotWidget::ResolveOptionalWidgets()
{
	if (!IsValid(ProgressBar_Durability))
	{
		ProgressBar_Durability = Cast<UProgressBar>(GetWidgetFromName(TEXT("ProgressBar_Durability")));
	}
	if (!IsValid(Text_AmmoCount))
	{
		Text_AmmoCount = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_AmmoCount")));
	}
}

void UNI_EquipmentSlotWidget::BindDelegates()
{
	if (!InventoryComponent.IsValid()) return;
	InventoryComponent->OnInventoryViewChanged.AddUniqueDynamic(
		this, &ThisClass::HandleInventoryViewChanged);
	if (!LocalDragStateChangedHandle.IsValid())
	{
		LocalDragStateChangedHandle = InventoryComponent->OnLocalDragStateChanged.AddUObject(
			this, &ThisClass::HandleLocalDragStateChanged);
	}
	bDelegatesBound = true;
}

void UNI_EquipmentSlotWidget::UnbindDelegates()
{
	if (InventoryComponent.IsValid())
	{
		InventoryComponent->OnInventoryViewChanged.RemoveDynamic(
			this, &ThisClass::HandleInventoryViewChanged);
		if (LocalDragStateChangedHandle.IsValid())
		{
			InventoryComponent->OnLocalDragStateChanged.Remove(LocalDragStateChangedHandle);
		}
	}
	LocalDragStateChangedHandle.Reset();
	bDelegatesBound = false;
}

void UNI_EquipmentSlotWidget::HandleLocalDragStateChanged(bool bHasDragItem)
{
	(void)bHasDragItem;
	RefreshSlotDisplay();
}

TSubclassOf<UNI_HoverItem> UNI_EquipmentSlotWidget::ResolveHoverItemClass() const
{
	const TSoftClassPtr<UUserWidget>& DefaultSoftClass =
		UNI_DeveloperSettings::GetActiveConfig().DefaultHoverItemClass;
	if (UClass* LoadedClass = DefaultSoftClass.LoadSynchronous();
		LoadedClass && LoadedClass->IsChildOf(UNI_HoverItem::StaticClass()))
	{
		return LoadedClass;
	}
	return nullptr;
}

bool UNI_EquipmentSlotWidget::SubmitUnequipToInventory()
{
	if (!InventoryComponent.IsValid() || !EquipmentSlotTag.IsValid()) return false;

	FNI_ItemManifest EquippedManifest;
	if (!ResolveEquippedManifest(EquippedManifest)) return false;

	UNI_InventoryBaseComponent* DragComp = InventoryComponent.Get();
	FNI_InventoryCommand UnequipCmd;
	UnequipCmd.CommandType = ENI_InventoryCommandType::Unequip;
	UnequipCmd.SourceSide = ENI_InventoryInteractionSide::Player;
	UnequipCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	UnequipCmd.EquipmentSlotTag = EquipmentSlotTag;
	UnequipCmd.TargetInstanceId = EquippedManifest.GetInstanceId();
	UnequipCmd.SourceInventoryId = DragComp->GetResolvedInventoryPersistentId();
	UnequipCmd.TargetInventoryId = DragComp->GetResolvedInventoryPersistentId();
	UnequipCmd.TargetInventory = DragComp;
	UnequipCmd.Quantity = 1;
	const bool bSubmitted = DragComp->SubmitInventoryCommand(UnequipCmd);
	RefreshSlotDisplay();
	return bSubmitted;
}

void UNI_EquipmentSlotWidget::SetInventoryComponent(UNI_InventoryBaseComponent* InInventoryComponent)
{
	if (InventoryComponent.Get() == InInventoryComponent && bDelegatesBound) return;

	UnbindDelegates();
	InventoryComponent = InInventoryComponent;
	BindDelegates();
	RefreshSlotDisplay();
}

void UNI_EquipmentSlotWidget::SetEquipmentSlotTag(const FGameplayTag& InSlotTag)
{
	if (EquipmentSlotTag.MatchesTagExact(InSlotTag)) return;
	EquipmentSlotTag = InSlotTag;
	RefreshSlotDisplay();
}

void UNI_EquipmentSlotWidget::HandleInventoryViewChanged()
{
	RefreshSlotDisplay();
}

bool UNI_EquipmentSlotWidget::ResolveEquippedManifest(FNI_ItemManifest& OutManifest) const
{
	if (!InventoryComponent.IsValid() || !EquipmentSlotTag.IsValid()) return false;

	AActor* OwnerActor = InventoryComponent->GetOwner();
	if (!IsValid(OwnerActor)) return false;

	APlayerController* PC = GetOwningPlayer();
	AActor* EquipTargetActor = nullptr;
	INI_EquipmentProviderInterface* Provider = UNI_InventoryStatics::ResolveEquipmentProvider(
		PC ? Cast<AActor>(PC) : OwnerActor, &EquipTargetActor);
	if (!Provider && PC && OwnerActor != PC)
	{
		Provider = UNI_InventoryStatics::ResolveEquipmentProvider(OwnerActor, &EquipTargetActor);
	}
	if (!Provider) return false;

	return Provider->GetEquippedItemManifest(EquipTargetActor, EquipmentSlotTag, OutManifest) &&
		OutManifest.GetItemTypeTag().IsValid();
}

void UNI_EquipmentSlotWidget::RefreshSlotDisplay()
{
	if (!IsValid(Image_Slot) || !IsValid(Image_ItemIcon)) return;
	ResolveOptionalWidgets();

	const bool bIsUnstyledDefaultBrush = (EmptySlotBrush.DrawAs == ESlateBrushDrawType::NoDrawType)
		|| (!EmptySlotBrush.HasUObject() && EmptySlotBrush.TintColor.GetSpecifiedColor().Equals(FLinearColor::White, 0.01f));
	if (bIsUnstyledDefaultBrush)
	{
		EmptySlotBrush.DrawAs = ESlateBrushDrawType::Box;
		EmptySlotBrush.TintColor = FSlateColor(FLinearColor(0.08f, 0.10f, 0.14f, 0.96f));
		EmptySlotBrush.ImageSize = FVector2D(64.f, 64.f);
	}
	Image_Slot->SetBrush(EmptySlotBrush);

	auto HideOverlayIndicators = [this]()
	{
		if (IsValid(ProgressBar_Durability)) ProgressBar_Durability->SetVisibility(ESlateVisibility::Collapsed);
		if (IsValid(Text_AmmoCount)) Text_AmmoCount->SetVisibility(ESlateVisibility::Collapsed);
	};

	FNI_ItemManifest EquippedManifest;
	if (ResolveEquippedManifest(EquippedManifest))
	{
		const bool bDraggingFromThisSlot = InventoryComponent.IsValid() &&
			InventoryComponent->IsLocalDragFromEquipment() &&
			InventoryComponent->GetLocalDragSourceEquipmentSlotTag().MatchesTagExact(EquipmentSlotTag);
		Image_ItemIcon->SetRenderOpacity(bDraggingFromThisSlot ? 0.35f : 1.0f);
		Image_ItemIcon->SetVisibility(ESlateVisibility::HitTestInvisible);
		const FNI_ImageFragment* ImgFrag = EquippedManifest.GetFragment<FNI_ImageFragment>();
		const FVector2D IconSize = Image_ItemIcon->GetBrush().ImageSize.IsNearlyZero() ? FVector2D(64.f, 64.f) : Image_ItemIcon->GetBrush().ImageSize;
		NI_InventoryIconLoader::ApplyIconBrushAsync(this, ImgFrag, IconSize);

		if (IsValid(ProgressBar_Durability))
		{
			const FNI_DurabilityFragment* DurFrag = EquippedManifest.GetFragment<FNI_DurabilityFragment>();
			const FNI_DurabilityDisplayState DurState = UNI_SlottedItems::ResolveDurabilityDisplayState(
				DurFrag, false, FLinearColor(0.90f, 0.06f, 0.03f, 1.0f), FLinearColor(0.10f, 0.85f, 0.12f, 1.0f));
			ProgressBar_Durability->SetIsMarquee(false);
			ProgressBar_Durability->SetPercent(DurState.Percent);
			ProgressBar_Durability->SetFillColorAndOpacity(DurState.FillColor);
			ProgressBar_Durability->SetVisibility(DurState.bShouldDisplay ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		}

		if (IsValid(Text_AmmoCount))
		{
			const FNI_MagazineFragment* MagFrag = EquippedManifest.GetFragment<FNI_MagazineFragment>();
			if (MagFrag && MagFrag->GetMagazineCapacity() > 0)
			{
				Text_AmmoCount->SetText(FText::FromString(FString::Printf(TEXT("%d/%d"), MagFrag->GetRoundsInMagazine(), MagFrag->GetMagazineCapacity())));
				Text_AmmoCount->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			else
			{
				Text_AmmoCount->SetVisibility(ESlateVisibility::Collapsed);
			}
		}
	}
	else
	{
		Image_ItemIcon->SetVisibility(ESlateVisibility::Collapsed);
		HideOverlayIndicators();
	}
}

void UNI_EquipmentSlotWidget::SetImageBrush(const FSlateBrush& Brush)
{
	if (!IsValid(Image_ItemIcon)) return;
	Image_ItemIcon->SetBrush(Brush);
}

FReply UNI_EquipmentSlotWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	OnEquipmentSlotClicked.Broadcast(EquipmentSlotTag);

	if (!InventoryComponent.IsValid() || !EquipmentSlotTag.IsValid()) return FReply::Unhandled();

	UNI_InventoryBaseComponent* DragComp = InventoryComponent.Get();
	const FKey EffectingButton = InMouseEvent.GetEffectingButton();

	if (DragComp->HasLocalDragItem())
	{
		if (EffectingButton == EKeys::RightMouseButton)
		{
			DragComp->ClearLocalDrag(true);
			return FReply::Handled();
		}
		if (EffectingButton != EKeys::LeftMouseButton) return FReply::Handled();

		DragComp->CommitLocalDragToEquipment(EquipmentSlotTag);
		RefreshSlotDisplay();
		return FReply::Handled();
	}

	if (EffectingButton == EKeys::RightMouseButton)
	{
		SubmitUnequipToInventory();
		return FReply::Handled();
	}

	if (EffectingButton == EKeys::LeftMouseButton)
	{
		FNI_ItemManifest EquippedManifest;
		if (!ResolveEquippedManifest(EquippedManifest)) return FReply::Handled();

		if (InMouseEvent.IsShiftDown())
		{
			SubmitUnequipToInventory();
			return FReply::Handled();
		}

		const FVector2D SlotLocalSize = GetCachedGeometry().GetLocalSize();
		const float HoverSize = (SlotLocalSize.X > 16.0f && SlotLocalSize.Y > 16.0f)
			? FMath::Min(SlotLocalSize.X, SlotLocalSize.Y)
			: 64.0f;
		if (DragComp->BeginLocalDragFromEquipment(
			EquipmentSlotTag, EquippedManifest, ResolveHoverItemClass(), HoverSize))
		{
			DragComp->SetLocalDragStartScreenPosition(InMouseEvent.GetScreenSpacePosition());
		}
		RefreshSlotDisplay();
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UNI_EquipmentSlotWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (!InventoryComponent.IsValid() || !EquipmentSlotTag.IsValid()) return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
	if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);

	UNI_InventoryBaseComponent* DragComp = InventoryComponent.Get();
	if (DragComp->HasLocalDragItem() &&
		DragComp->ShouldCommitLocalDragOnMouseUp(
			InMouseEvent.GetScreenSpacePosition(), nullptr, INDEX_NONE, EquipmentSlotTag))
	{
		DragComp->CommitLocalDragToEquipment(EquipmentSlotTag);
		RefreshSlotDisplay();
		return FReply::Handled();
	}

	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UNI_EquipmentSlotWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
	OnEquipmentSlotHovered.Broadcast(EquipmentSlotTag);
	OnEquipmentSlotHoveredNative.Broadcast(EquipmentSlotTag);
}

void UNI_EquipmentSlotWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	OnEquipmentSlotUnhovered.Broadcast(EquipmentSlotTag);
	OnEquipmentSlotUnhoveredNative.Broadcast(EquipmentSlotTag);
}
