// Copyright @Xilan

#include "UI/SDQ_NonBlockingDialogueWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "MVVMSubsystem.h"
#include "TimerManager.h"
#include "UI/SDQ_NonBlockingDialogueOptionWidget.h"
#include "UI/SDQ_NonBlockingDialogueViewModel.h"
#include "View/MVVMView.h"

USDQ_NonBlockingDialogueWidget::USDQ_NonBlockingDialogueWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	OptionWidgetClass = USDQ_NonBlockingDialogueOptionWidget::StaticClass();
	TypewriterSpeed = 0.018f;
	OptionsDelay = 0.05f;
}

void USDQ_NonBlockingDialogueWidget::NativeConstruct()
{
	EnsureNativeLayout();
	Super::NativeConstruct();
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	EnsureViewModelBinding();
	ApplyDialogueLayoutPolicy();
}

void USDQ_NonBlockingDialogueWidget::NativeDestruct()
{
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ResumeTextTimerHandle);
	}
	bHasPendingResumeText = false;
	PendingResumeText = FText::GetEmpty();

	Super::NativeDestruct();
}

FReply USDQ_NonBlockingDialogueWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	(void)InGeometry;
	(void)InMouseEvent;
	// Non-blocking subtitle panel must never swallow gameplay mouse clicks or advance dialogue on click.
	return FReply::Unhandled();
}

FReply USDQ_NonBlockingDialogueWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	(void)InGeometry;
	// EGA Charter #7: bare mouse wheel belongs strictly to the hotbar; Shift+Wheel scrolls dialogue history.
	if (!InMouseEvent.IsShiftDown()) return FReply::Unhandled();
	return ScrollExternalDialogueByWheelDelta(InMouseEvent.GetWheelDelta())
		? FReply::Handled()
		: FReply::Unhandled();
}

void USDQ_NonBlockingDialogueWidget::OnDisplayedDialogueTextChanged(const FText& DisplayedText)
{
	EnsureViewModelBinding();
	if (DialogueViewModel) DialogueViewModel->SetDialogueLine(DisplayedText);
}

void USDQ_NonBlockingDialogueWidget::PlayNode(const FSDQ_DialogueNode& Node)
{
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ResumeTextTimerHandle);
	}

	EnsureViewModelBinding();

	if (bHasPendingResumeText && !PendingResumeText.IsEmpty())
	{
		bHasPendingResumeText = false;
		const FText ResumeBanner = MoveTemp(PendingResumeText);
		PendingResumeText = FText::GetEmpty();

		if (UWorld* World = GetWorld())
		{
			if (ResumeTextDisplayDuration > 0.0f)
			{
				ClearDialogueTimers();
				PendingResumedNode = Node;
				if (OptionsContainer)
				{
					OptionsContainer->ClearChildren();
					OptionsContainer->SetVisibility(ESlateVisibility::Collapsed);
				}
				if (DownArrowIndicator) DownArrowIndicator->SetVisibility(ESlateVisibility::Collapsed);

				SetDisplayedDialogueText(ResumeBanner);
				World->GetTimerManager().SetTimer(
					ResumeTextTimerHandle,
					this,
					&USDQ_NonBlockingDialogueWidget::HandleResumeTextFinished,
					ResumeTextDisplayDuration,
					false);
				return;
			}
		}
	}

	Super::PlayNode(Node);
}

void USDQ_NonBlockingDialogueWidget::HandleResumeTextFinished()
{
	Super::PlayNode(PendingResumedNode);
}

float USDQ_NonBlockingDialogueWidget::ComputeSubtitleWrapWidth() const
{
	return FMath::Max(120.f, TextPanelSize.X - TextPadding.Left - TextPadding.Right);
}

void USDQ_NonBlockingDialogueWidget::EnsureNativeLayout()
{
	if (DialogueText && OptionsContainer) return;
	if (WidgetTree && WidgetTree->RootWidget) return;
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (!WidgetTree) return;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("NonBlockingDialogueRoot"));
	if (!RootCanvas) return;
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	UBorder* TextBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DialogueTextPanel"));
	URichTextBlock* NativeDialogueText = WidgetTree->ConstructWidget<URichTextBlock>(URichTextBlock::StaticClass(), TEXT("DialogueText"));
	if (TextBorder && NativeDialogueText)
	{
		TextBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		TextBorder->SetPadding(TextPadding);
		TextBorder->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, 0.45f));

		USizeBox* ScrollSizeCap = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NonBlockingDialogueSizeCap"));
		UScrollBox* NativeScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("NonBlockingDialogueScrollBox"));
		if (ScrollSizeCap && NativeScrollBox)
		{
			ScrollSizeCap->SetMaxDesiredHeight(170.0f);
			NativeScrollBox->SetOrientation(EOrientation::Orient_Vertical);
			NativeScrollBox->SetConsumeMouseWheel(EConsumeMouseWheel::Never);
			NativeScrollBox->SetAnimateWheelScrolling(true);
			NativeScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
			NativeScrollBox->AddChild(NativeDialogueText);
			ScrollSizeCap->SetContent(NativeScrollBox);
			TextBorder->SetContent(ScrollSizeCap);
		}
		else
		{
			TextBorder->SetContent(NativeDialogueText);
		}
		if (UCanvasPanelSlot* TextSlot = RootCanvas->AddChildToCanvas(TextBorder))
		{
			TextSlot->SetAnchors(FAnchors(0.5f, 1.f));
			TextSlot->SetAlignment(FVector2D(0.5f, 1.f));
			TextSlot->SetPosition(TextPanelPosition);
			TextSlot->SetAutoSize(true);
			TextSlot->SetZOrder(10);
		}
		NativeDialogueText->SetVisibility(ESlateVisibility::HitTestInvisible);
		NativeDialogueText->SetAutoWrapText(true);
		NativeDialogueText->SetWrapTextAt(ComputeSubtitleWrapWidth());
		NativeDialogueText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		NativeTextBorder = TextBorder;
		DialogueText = NativeDialogueText;
	}

	UVerticalBox* NativeOptionsContainer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("OptionsContainer"));
	if (NativeOptionsContainer)
	{
		NativeOptionsContainer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* OptionsSlot = RootCanvas->AddChildToCanvas(NativeOptionsContainer))
		{
			OptionsSlot->SetAnchors(FAnchors(0.f, 0.5f));
			OptionsSlot->SetAlignment(FVector2D(0.f, 0.5f));
			OptionsSlot->SetPosition(OptionsPanelPosition);
			OptionsSlot->SetSize(OptionsPanelSize);
			OptionsSlot->SetAutoSize(false);
			OptionsSlot->SetZOrder(20);
		}
		OptionsContainer = NativeOptionsContainer;
	}
}

void USDQ_NonBlockingDialogueWidget::EnsureViewModelBinding()
{
	if (!DialogueViewModel)
	{
		DialogueViewModel = NewObject<USDQ_NonBlockingDialogueViewModel>(this);
		bViewModelBound = false;
	}

	if (bViewModelBound || !DialogueViewModel) return;

	if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
	{
		View->SetViewModel(TEXT("DialogueVM"), DialogueViewModel);
		bViewModelBound = true;
	}
}

void USDQ_NonBlockingDialogueWidget::ApplyDialogueLayoutPolicy()
{
	EnsureNativeLayout();

	UWidget* SubtitlePanel = NativeTextBorder ? static_cast<UWidget*>(NativeTextBorder.Get()) : GetWidgetFromName(TEXT("DialogueTextPanel"));
	if (!SubtitlePanel && DialogueText) SubtitlePanel = DialogueText->GetParent();

	if (SubtitlePanel)
	{
		SubtitlePanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* TextCanvasSlot = Cast<UCanvasPanelSlot>(SubtitlePanel->Slot))
		{
			TextCanvasSlot->SetAnchors(FAnchors(0.5f, 1.f));
			TextCanvasSlot->SetAlignment(FVector2D(0.5f, 1.f));
			TextCanvasSlot->SetPosition(TextPanelPosition);
			TextCanvasSlot->SetAutoSize(true);
			TextCanvasSlot->SetZOrder(10);
		}
	}

	if (DialogueText)
	{
		DialogueText->SetVisibility(ESlateVisibility::HitTestInvisible);
		DialogueText->SetAutoWrapText(true);
		DialogueText->SetWrapTextAt(ComputeSubtitleWrapWidth());
		DialogueText->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);

		// Ensure even Blueprint WBP_NonBlockingDialogueWidget wraps DialogueText inside a height-capped SizeBox (170px) + ScrollBox.
		if (UBorder* DirectBorderParent = Cast<UBorder>(DialogueText->GetParent()); DirectBorderParent && WidgetTree)
		{
			USizeBox* ScrollSizeCap = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("NonBlockingDialogueSizeCap"));
			UScrollBox* NativeScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("NonBlockingDialogueScrollBox"));
			if (ScrollSizeCap && NativeScrollBox)
			{
				DialogueText->RemoveFromParent();
				ScrollSizeCap->SetMaxDesiredHeight(170.0f);
				NativeScrollBox->SetOrientation(EOrientation::Orient_Vertical);
				NativeScrollBox->SetConsumeMouseWheel(EConsumeMouseWheel::Never);
				NativeScrollBox->SetAnimateWheelScrolling(true);
				NativeScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
				NativeScrollBox->AddChild(DialogueText);
				ScrollSizeCap->SetContent(NativeScrollBox);
				DirectBorderParent->SetContent(ScrollSizeCap);
			}
		}
		else if (USizeBox* ExistingCap = Cast<USizeBox>(GetWidgetFromName(TEXT("NonBlockingDialogueSizeCap"))))
		{
			ExistingCap->SetMaxDesiredHeight(170.0f);
		}
	}

	if (OptionsContainer)
	{
		UWidget* Current = OptionsContainer;
		UCanvasPanelSlot* TargetSlot = Cast<UCanvasPanelSlot>(Current->Slot);
		while (!TargetSlot && Current->GetParent())
		{
			Current = Current->GetParent();
			TargetSlot = Cast<UCanvasPanelSlot>(Current->Slot);
		}

		if (TargetSlot)
		{
			TargetSlot->SetAnchors(FAnchors(0.f, 0.5f));
			TargetSlot->SetAlignment(FVector2D(0.f, 0.5f));
			TargetSlot->SetPosition(OptionsPanelPosition);
			TargetSlot->SetSize(OptionsPanelSize);
			TargetSlot->SetAutoSize(false);
			TargetSlot->SetZOrder(20);
		}
	}
}

void USDQ_NonBlockingDialogueWidget::NotifyDialogueResumed_Implementation(const FText& ResumeText)
{
	Super::NotifyDialogueResumed_Implementation(ResumeText);
	if (ResumeText.IsEmpty()) return;

	const FSDQ_DialogueNode EmptyNode;
	const FText FormattedResumeText = FormatDialogueText(ResumeText, EmptyNode);
	PendingResumeText = FormattedResumeText;
	bHasPendingResumeText = true;
	SetDisplayedDialogueText(FormattedResumeText);
}

void USDQ_NonBlockingDialogueWidget::RebuildAdaptiveSubtitleHierarchy()
{
	ApplyDialogueLayoutPolicy();
}
