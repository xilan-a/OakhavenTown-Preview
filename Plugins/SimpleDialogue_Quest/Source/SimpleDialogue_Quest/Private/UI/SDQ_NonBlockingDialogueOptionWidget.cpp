// Copyright @Xilan

#include "UI/SDQ_NonBlockingDialogueOptionWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/RichTextBlock.h"
#include "Components/SizeBox.h"
#include "Framework/Text/TextLayout.h"
#include "MVVMSubsystem.h"
#include "UI/SDQ_NonBlockingDialogueOptionViewModel.h"
#include "View/MVVMView.h"

USDQ_NonBlockingDialogueOptionWidget::USDQ_NonBlockingDialogueOptionWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void USDQ_NonBlockingDialogueOptionWidget::NativeConstruct()
{
	EnsureNativeLayout();
	Super::NativeConstruct();
	EnsureViewModelBinding();
}

void USDQ_NonBlockingDialogueOptionWidget::SetupOption(const FText& InText, int32 InIndex)
{
	EnsureNativeLayout();
	EnsureViewModelBinding();
	if (OptionViewModel) OptionViewModel->SetOptionText(InText);

	Super::SetupOption(InText, InIndex);
}

void USDQ_NonBlockingDialogueOptionWidget::EnsureNativeLayout()
{
	if (OptionButton && OptionText)
	{
		if (USizeBox* ParentSizeBox = Cast<USizeBox>(OptionButton->GetParent()))
		{
			ParentSizeBox->SetWidthOverride(380.f);
			ParentSizeBox->SetMinDesiredHeight(46.f);
		}
		else if (USizeBox* RootSizeBox = Cast<USizeBox>(GetRootWidget()))
		{
			RootSizeBox->SetWidthOverride(380.f);
			RootSizeBox->SetMinDesiredHeight(46.f);
		}
		return;
	}

	if (!WidgetTree) return;

	USizeBox* NativeSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("OptionSizeBox"));
	UButton* NativeButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("OptionButton"));
	UBorder* NativePadding = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("OptionPadding"));
	URichTextBlock* NativeText = WidgetTree->ConstructWidget<URichTextBlock>(URichTextBlock::StaticClass(), TEXT("OptionText"));
	if (!NativeSizeBox || !NativeButton || !NativePadding || !NativeText) return;

	NativeSizeBox->SetWidthOverride(380.f);
	NativeSizeBox->SetMinDesiredHeight(46.f);

	NativePadding->SetPadding(OptionPadding);
	NativePadding->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.f));
	NativePadding->SetContent(NativeText);
	NativeButton->SetContent(NativePadding);
	NativeSizeBox->SetContent(NativeButton);
	WidgetTree->RootWidget = NativeSizeBox;

	OptionButton = NativeButton;
	OptionText = NativeText;
	ApplyOptionRichTextStyle();
	ApplyOptionTextLayoutPolicy();
}

void USDQ_NonBlockingDialogueOptionWidget::ApplyOptionRichTextStyle()
{
	Super::ApplyOptionRichTextStyle();
	if (!OptionText) return;

	if (RichTextDecoratorClasses.Num() > 0)
	{
		OptionText->SetDecorators(RichTextDecoratorClasses);
	}
}

void USDQ_NonBlockingDialogueOptionWidget::ApplyOptionTextLayoutPolicy() const
{
	if (!OptionText) return;

	OptionText->SetAutoWrapText(true);
	OptionText->SetWrapTextAt(340.f);
	OptionText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
	OptionText->SetJustification(ETextJustify::Left);
}

void USDQ_NonBlockingDialogueOptionWidget::EnsureViewModelBinding()
{
	if (!OptionViewModel)
	{
		OptionViewModel = NewObject<USDQ_NonBlockingDialogueOptionViewModel>(this);
		bViewModelBound = false;
	}

	if (bViewModelBound || !OptionViewModel) return;

	if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
	{
		View->SetViewModel(TEXT("OptionVM"), OptionViewModel);
		bViewModelBound = true;
	}
}
