// Copyright @Xilan

#include "UI/HBT_TemplateEntryWidgetBase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "FieldNotificationId.h"
#include "INotifyFieldValueChanged.h"
#include "MVVMSubsystem.h"
#include "UI/HBT_TemplateEntryViewModel.h"
#include "View/MVVMView.h"
#include "HomelandBuilderLog.h"

namespace
{
	// 必须与 WBP_HBT_TemplateEntry 的 MVVM ViewModel 槽名一致。
	const FName TemplateEntryViewModelName(TEXT("HBT_TemplateEntryViewModel"));
}

void UHBT_TemplateEntryWidgetBase::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	CacheDefaultVisualsIfNeeded();
	SanitizePlaceholderTextBlocks();
}

void UHBT_TemplateEntryWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	CacheDefaultVisualsIfNeeded();
	SanitizePlaceholderTextBlocks();

	if (SelectButton)
	{
		SelectButton->OnClicked.RemoveAll(this);
		SelectButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplateEntryWidgetBase::HandleSelectButtonClicked);
	}

	if (EntryViewModel && BoundEntryViewModel.Get() != EntryViewModel)
	{
		BindToEntryViewModel(EntryViewModel);
	}

	RefreshFromViewModel();
}

void UHBT_TemplateEntryWidgetBase::NativeDestruct()
{
	UnbindFromEntryViewModel();
	if (SelectButton) SelectButton->OnClicked.RemoveAll(this);
	Super::NativeDestruct();
}

void UHBT_TemplateEntryWidgetBase::SetEntryViewModel(UHBT_TemplateEntryViewModel* InEntryViewModel)
{
	if (EntryViewModel == InEntryViewModel)
	{
		if (EntryViewModel && BoundEntryViewModel.Get() != EntryViewModel)
		{
			BindToEntryViewModel(EntryViewModel);
		}
		RefreshFromViewModel();
		return;
	}

	UnbindFromEntryViewModel();
	EntryViewModel = InEntryViewModel;
	BindToEntryViewModel(EntryViewModel);

	// 推 ViewModel 到 MVVM View 的 viewmodel slot，让 BP 端 ViewBindings 真正连上数据。
	// ListView 复用 entry widget 时会反复调用本函数，每次喂新 ViewModel；不启用 MVVM 的 BP 子类
	// （走 K2_OnEntryViewModelSet 手动连线）安全 no-op。
	if (UMVVMSubsystem* MVVMSub = GEngine ? GEngine->GetEngineSubsystem<UMVVMSubsystem>() : nullptr)
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
		{
			View->SetViewModel(TemplateEntryViewModelName, InEntryViewModel);
		}
	}

	RefreshFromViewModel();
	K2_OnEntryViewModelSet();
}

void UHBT_TemplateEntryWidgetBase::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	UHBT_TemplateEntryViewModel* IncomingViewModel = Cast<UHBT_TemplateEntryViewModel>(ListItemObject);
	SetEntryViewModel(IncomingViewModel);
	IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);
}

void UHBT_TemplateEntryWidgetBase::NativeOnEntryReleased()
{
	UnbindFromEntryViewModel();
	EntryViewModel = nullptr;

	if (UMVVMSubsystem* MVVMSub = GEngine ? GEngine->GetEngineSubsystem<UMVVMSubsystem>() : nullptr)
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
		{
			View->SetViewModel(TemplateEntryViewModelName, nullptr);
		}
	}

	RefreshFromViewModel();
	IUserObjectListEntry::NativeOnEntryReleased();
}

void UHBT_TemplateEntryWidgetBase::RefreshFromViewModel()
{
	CacheDefaultVisualsIfNeeded();
	SanitizePlaceholderTextBlocks();

	if (!EntryViewModel)
	{
		if (DisplayNameText)
		{
			DisplayNameText->SetText(FText::GetEmpty());
			DisplayNameText->SetColorAndOpacity(DefaultDisplayNameColor);
		}
		if (PriceText) PriceText->SetText(FText::GetEmpty());
		if (DaysText) DaysText->SetText(FText::GetEmpty());
		if (IconImage)
		{
			IconImage->SetBrushFromTexture(nullptr, false);
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (SelectButton)
		{
			SelectButton->SetBackgroundColor(DefaultSelectButtonColor);
			SelectButton->SetIsEnabled(false);
		}
		SetRenderOpacity(1.0f);
		return;
	}

	if (DisplayNameText) DisplayNameText->SetText(EntryViewModel->GetDisplayName());
	if (PriceText) PriceText->SetText(EntryViewModel->GetPriceText());
	if (DaysText) DaysText->SetText(EntryViewModel->GetDaysText());
	if (IconImage)
	{
		const TSoftObjectPtr<UTexture2D> SoftIcon = EntryViewModel->GetIcon();
		if (!SoftIcon.IsNull())
		{
			IconImage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			IconImage->SetBrushFromSoftTexture(SoftIcon, false);
		}
		else
		{
			IconImage->SetBrushFromTexture(nullptr, false);
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	const bool bSelected = EntryViewModel->IsSelected();
	const bool bAvailable = EntryViewModel->CanPlaceOrder();
	SetRenderOpacity(bAvailable ? 1.0f : 0.45f);

	if (DisplayNameText)
	{
		const FLinearColor SelectedTextColor(1.0f, 0.90f, 0.45f, 1.0f);
		DisplayNameText->SetColorAndOpacity(bSelected ? FSlateColor(SelectedTextColor) : DefaultDisplayNameColor);
	}
	if (SelectButton)
	{
		const FLinearColor SelectedBtnColor(0.28f, 0.56f, 0.88f, 1.0f);
		SelectButton->SetBackgroundColor(bSelected ? SelectedBtnColor : DefaultSelectButtonColor);
		SelectButton->SetIsEnabled(true);
	}
}

void UHBT_TemplateEntryWidgetBase::BindToEntryViewModel(UHBT_TemplateEntryViewModel* InEntryViewModel)
{
	if (!InEntryViewModel) return;

	BoundEntryViewModel = InEntryViewModel;
	const INotifyFieldValueChanged::FFieldValueChangedDelegate Callback =
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(
			this,
			[this](UObject*, UE::FieldNotification::FFieldId)
			{
				RefreshFromViewModel();
			});

	InEntryViewModel->GetFieldNotificationDescriptor().ForEachField(
		InEntryViewModel->GetClass(),
		[InEntryViewModel, &Callback](UE::FieldNotification::FFieldId FieldId) -> bool
		{
			if (FieldId.IsValid())
			{
				InEntryViewModel->AddFieldValueChangedDelegate(FieldId, Callback);
			}
			return true;
		});
}

void UHBT_TemplateEntryWidgetBase::UnbindFromEntryViewModel()
{
	if (BoundEntryViewModel.IsValid())
	{
		BoundEntryViewModel->RemoveAllFieldValueChangedDelegates(this);
	}
	BoundEntryViewModel.Reset();
}

void UHBT_TemplateEntryWidgetBase::CacheDefaultVisualsIfNeeded()
{
	if (bHasCachedDefaultVisuals) return;

	if (SelectButton)
	{
		DefaultSelectButtonColor = SelectButton->GetBackgroundColor();
	}
	if (DisplayNameText)
	{
		DefaultDisplayNameColor = DisplayNameText->GetColorAndOpacity();
	}
	bHasCachedDefaultVisuals = true;
}

void UHBT_TemplateEntryWidgetBase::SanitizePlaceholderTextBlocks()
{
	if (bHasSanitizedPlaceholders || !WidgetTree) return;
	bHasSanitizedPlaceholders = true;

	WidgetTree->ForEachWidget(
		[this](UWidget* Widget)
		{
			UTextBlock* TextWidget = Cast<UTextBlock>(Widget);
			if (!TextWidget || TextWidget == DisplayNameText || TextWidget == PriceText || TextWidget == DaysText) return;

			const FString Current = TextWidget->GetText().ToString().TrimStartAndEnd();
			if (Current.Equals(TEXT("Text Block"), ESearchCase::IgnoreCase)
				|| Current.Equals(TEXT("TextBlock"), ESearchCase::IgnoreCase)
				|| Current.Equals(TEXT("Placeholder"), ESearchCase::IgnoreCase))
			{
				TextWidget->SetText(FText::GetEmpty());
				TextWidget->SetVisibility(ESlateVisibility::Collapsed);
			}
		});
}

void UHBT_TemplateEntryWidgetBase::HandleSelectButtonClicked()
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_Entry: SelectButton clicked, EntryViewModel=%s"), EntryViewModel ? *GetNameSafe(EntryViewModel) : TEXT("null"));
	if (!EntryViewModel) return;
	OnEntrySelected.Broadcast(EntryViewModel);
}
