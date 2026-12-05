// Copyright @Xilan

#include "UI/SDQ_DialogueWidget.h"
#include "Settings/SDQ_DeveloperSettings.h"
#include "UI/SDQ_DialogueOptionWidget.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Solvers/SDQ_DialogueResolverHelpers.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Components/SDQ_PlayerQuestComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelSlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/Button.h"
#include "Engine/DataTable.h"
#include "GameFramework/Pawn.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Text/TextLayout.h"
#include "InputCoreTypes.h"
#include "SimpleDialogue_Quest.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "TimerManager.h"

namespace
{
	const TCHAR* DefaultDialogueRichTextStyleSetPath =
		TEXT("/SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles.DT_DialogueTextStyles");

	void ApplyDialogueRichTextLayout(URichTextBlock* RichTextBlock, float MinDesiredWidth)
	{
		if (!RichTextBlock) return;

		RichTextBlock->SetAutoWrapText(true);
		RichTextBlock->SetWrapTextAt(0.f);
		RichTextBlock->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
		RichTextBlock->SetJustification(ETextJustify::Left);
		RichTextBlock->SetMinDesiredWidth(FMath::Max(0.f, MinDesiredWidth));
	}
}

UScrollBox* USDQ_DialogueWidget::GetOptionsScrollBox() const
{
	if (UScrollBox* Direct = Cast<UScrollBox>(GetWidgetFromName(TEXT("OptionsScrollBox")))) return Direct;
	if (OptionsContainer) return Cast<UScrollBox>(OptionsContainer->GetParent());
	return nullptr;
}

void USDQ_DialogueWidget::NativeConstruct()
{
	EnsureNativeLayout();
	Super::NativeConstruct();
	SetIsFocusable(true);
	ApplyRichTextStyleTo(DialogueText);
	ApplyDialogueLayoutPolicy();
}

void USDQ_DialogueWidget::ClearDialogueTimers()
{
	const UWorld* World = GetWorld();
	if (!World) return;

	FTimerManager& TimerManager = World->GetTimerManager();
	TimerManager.ClearTimer(TypewriterTimerHandle);
	TimerManager.ClearTimer(OptionsDelayTimerHandle);
	TimerManager.ClearTimer(AutoContinueTimerHandle);
}

void USDQ_DialogueWidget::NativeDestruct()
{
	ClearDialogueTimers();

	if (IsValid(OwningComponent) && OwningComponent->GetActiveDialogueWidget() == this)
	{
		OwningComponent->HandleDialogueWidgetDestroyed(this);
	}

	Super::NativeDestruct();
}

FReply USDQ_DialogueWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (bExternalSessionActive)
		{
			if (CurrentState == ESDQ_DialogueUIState::Typing)
			{
				ShowAllText();
				return FReply::Handled();
			}
			return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
		}
		switch (CurrentState)
		{
		case ESDQ_DialogueUIState::Typing:
			ShowAllText();
			return FReply::Handled();
		case ESDQ_DialogueUIState::WaitingForInput:
			if (IsValid(OwningComponent)) OwningComponent->ContinueDialogue();
			return FReply::Handled();
		case ESDQ_DialogueUIState::Delaying:
		case ESDQ_DialogueUIState::ShowingOptions:
			break;
		}
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply USDQ_DialogueWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (bExternalSessionActive && InKeyEvent.GetKey() == EKeys::Escape)
	{
		OnExternalCloseRequested.Broadcast();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void USDQ_DialogueWidget::OnDisplayedDialogueTextChanged(const FText& DisplayedText)
{
	(void)DisplayedText;
}

void USDQ_DialogueWidget::SetDisplayedDialogueText(const FText& DisplayedText)
{
	if (DialogueText) DialogueText->SetText(DisplayedText);
	OnDisplayedDialogueTextChanged(DisplayedText);
}

FText USDQ_DialogueWidget::FormatDialogueText(const FText& RawText, const FSDQ_DialogueNode& NodeContext) const
{
	if (RawText.IsEmpty()) return RawText;

	const UObject* FormatContext = nullptr;
	if (IsValid(OwningComponent) && IsValid(OwningComponent->GetCurrentInteractor()))
	{
		FormatContext = OwningComponent->GetCurrentInteractor();
	}
	else if (APlayerController* OwningPC = GetOwningPlayer())
	{
		FormatContext = OwningPC;
	}
	else if (IsValid(OwningComponent))
	{
		FormatContext = OwningComponent;
	}

	const AActor* SpeakerActor = IsValid(OwningComponent) ? OwningComponent->GetOwner() : nullptr;
	const FText SpeakerDisplayName = NodeContext.NPCActorDef ? NodeContext.NPCActorDef->DisplayName : FText::GetEmpty();

	return SDQ::FormatNarrativeTokens(RawText, FormatContext, SpeakerActor, SpeakerDisplayName);
}

void USDQ_DialogueWidget::BuildVisibleCharBreaks()
{
	TypewriterSteps.Reset();
	const int32 Len = FullTextString.Len();
	int32 OpenTagDepth = 0;

	for (int32 i = 0; i < Len; ++i)
	{
		const TCHAR Ch = FullTextString[i];
		if (Ch == TEXT('<'))
		{
			int32 ClosePos = INDEX_NONE;
			for (int32 Scan = i + 1; Scan < Len; ++Scan)
			{
				if (FullTextString[Scan] == TEXT('<')) break;
				if (FullTextString[Scan] == TEXT('>'))
				{
					ClosePos = Scan;
					break;
				}
			}

			if (ClosePos != INDEX_NONE && ClosePos > i + 1)
			{
				const TCHAR FirstInner = FullTextString[i + 1];
				if (FirstInner == TEXT('/'))
				{
					if (OpenTagDepth > 0)
					{
						--OpenTagDepth;
						i = ClosePos;
						continue;
					}
				}
				else if (FChar::IsAlnum(FirstInner) || FirstInner == TEXT('_'))
				{
					if (FullTextString[ClosePos - 1] == TEXT('/'))
					{
						TypewriterSteps.Add({ ClosePos + 1, OpenTagDepth });
						i = ClosePos;
						continue;
					}

					++OpenTagDepth;
					i = ClosePos;
					continue;
				}
			}
		}

		TypewriterSteps.Add({ i + 1, OpenTagDepth });
	}
}

FText USDQ_DialogueWidget::BuildTypewriterSliceText(int32 StepIndex) const
{
	if (!TypewriterSteps.IsValidIndex(StepIndex)) return FText::FromString(FullTextString);

	const FSDQ_TypewriterStep& Step = TypewriterSteps[StepIndex];
	FString Slice = FullTextString.Left(Step.EndCharIndex);
	for (int32 CloseIdx = 0; CloseIdx < Step.OpenTagCount; ++CloseIdx)
	{
		Slice += TEXT("</>");
	}
	return FText::FromString(Slice);
}

void USDQ_DialogueWidget::AdvanceTypewriter()
{
	if (CurrentState != ESDQ_DialogueUIState::Typing) return;

	++CurrentVisibleIndex;

	if (CurrentVisibleIndex >= TypewriterSteps.Num())
	{
		ShowAllText();
		return;
	}

	SetDisplayedDialogueText(BuildTypewriterSliceText(CurrentVisibleIndex));
}

void USDQ_DialogueWidget::InitializeDialogue(USDQ_DialogueComponent* InOwningComponent)
{
	OwningComponent = InOwningComponent;
	ApplyRichTextStyleTo(DialogueText);
	ApplyDialogueLayoutPolicy();
}

void USDQ_DialogueWidget::PlayNode(const FSDQ_DialogueNode& Node)
{
	CurrentNode = Node;
	ClearDialogueTimers();

	// Play audio (Blueprint can override)
	PlayDialogueAudio(CurrentNode);

	// Reset UI
	if (OptionsContainer)
	{
		OptionsContainer->ClearChildren();
		OptionsContainer->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (UScrollBox* ScrollBox = GetOptionsScrollBox()) ScrollBox->ScrollToStart();
	if (DownArrowIndicator) DownArrowIndicator->SetVisibility(ESlateVisibility::Collapsed);

	const FText FormattedDialogueText = FormatDialogueText(CurrentNode.DialogueText, CurrentNode);
	FullTextString = FormattedDialogueText.ToString();
	CurrentVisibleIndex = -1;

	SetDisplayedDialogueText(FText::GetEmpty());

	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	if (FullTextString.IsEmpty() || !Config.bEnableTypewriterEffect)
	{
		ShowAllText();
		return;
	}

	BuildVisibleCharBreaks();
	if (TypewriterSteps.IsEmpty())
	{
		ShowAllText();
		return;
	}

	CurrentState = ESDQ_DialogueUIState::Typing;
	const float EffectiveSpeed = FMath::Max(0.001f, TypewriterSpeed / FMath::Max(0.1f, Config.GlobalTypewriterSpeedScale));
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			TypewriterTimerHandle, this,
			&USDQ_DialogueWidget::AdvanceTypewriter,
			EffectiveSpeed, true);
	}
	else
	{
		ShowAllText();
	}
}

void USDQ_DialogueWidget::PlayDialogueAudio_Implementation(const FSDQ_DialogueNode& Node)
{
	(void)Node;
}

void USDQ_DialogueWidget::EnsureNativeLayout()
{
	if (DialogueText && OptionsContainer && DownArrowIndicator) return;
	if (WidgetTree && WidgetTree->RootWidget) return;
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (!WidgetTree) return;

	UOverlay* RootOverlay = WidgetTree->ConstructWidget<UOverlay>(
		UOverlay::StaticClass(),
		TEXT("DialogueRoot"));
	if (!RootOverlay) return;
	WidgetTree->RootWidget = RootOverlay;

	USizeBox* DialoguePanelSize = WidgetTree->ConstructWidget<USizeBox>(
		USizeBox::StaticClass(),
		TEXT("DialoguePanelSize"));
	UBorder* DialoguePanel = WidgetTree->ConstructWidget<UBorder>(
		UBorder::StaticClass(),
		TEXT("DialoguePanel"));
	UVerticalBox* PanelStack = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(),
		TEXT("DialoguePanelStack"));
	URichTextBlock* NativeDialogueText = WidgetTree->ConstructWidget<URichTextBlock>(
		URichTextBlock::StaticClass(),
		TEXT("DialogueText"));
	UScrollBox* NativeOptionsScrollBox = WidgetTree->ConstructWidget<UScrollBox>(
		UScrollBox::StaticClass(),
		TEXT("OptionsScrollBox"));
	UVerticalBox* NativeOptionsContainer = WidgetTree->ConstructWidget<UVerticalBox>(
		UVerticalBox::StaticClass(),
		TEXT("OptionsContainer"));
	UTextBlock* NativeContinueIndicator = WidgetTree->ConstructWidget<UTextBlock>(
		UTextBlock::StaticClass(),
		TEXT("DownArrowIndicator"));

	if (!DialoguePanelSize || !DialoguePanel || !PanelStack || !NativeDialogueText || !NativeOptionsScrollBox || !NativeOptionsContainer || !NativeContinueIndicator) return;

	DialoguePanelSize->SetHeightOverride(DialoguePanelHeight);
	DialoguePanelSize->SetContent(DialoguePanel);

	DialoguePanel->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.036f, 0.041f, 0.050f, 0.94f),
		10.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.88f),
		1.5f));
	DialoguePanel->SetPadding(NativeDialogueContentPadding);
	DialoguePanel->SetBrushColor(FLinearColor::White);
	DialoguePanel->SetContent(PanelStack);

	if (UOverlaySlot* PanelSlot = RootOverlay->AddChildToOverlay(DialoguePanelSize))
	{
		PanelSlot->SetHorizontalAlignment(HAlign_Fill);
		PanelSlot->SetVerticalAlignment(VAlign_Bottom);
		PanelSlot->SetPadding(NativeDialoguePanelPadding);
	}

	if (UVerticalBoxSlot* TextSlot = PanelStack->AddChildToVerticalBox(NativeDialogueText))
	{
		TextSlot->SetHorizontalAlignment(HAlign_Fill);
		TextSlot->SetVerticalAlignment(VAlign_Top);
	}

	NativeOptionsScrollBox->SetOrientation(EOrientation::Orient_Vertical);
	NativeOptionsScrollBox->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
	NativeOptionsScrollBox->SetAnimateWheelScrolling(true);
	NativeOptionsScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
	NativeOptionsScrollBox->SetConsumePointerInput(false);

	if (UVerticalBoxSlot* ScrollSlot = PanelStack->AddChildToVerticalBox(NativeOptionsScrollBox))
	{
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ScrollSlot->SetHorizontalAlignment(HAlign_Fill);
		ScrollSlot->SetVerticalAlignment(VAlign_Fill);
		ScrollSlot->SetPadding(FMargin(0.f, 18.f, 0.f, 0.f));
	}

	NativeOptionsScrollBox->AddChild(NativeOptionsContainer);

	NativeContinueIndicator->SetText(FText::FromString(TEXT("v")));
	NativeContinueIndicator->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* IndicatorSlot = PanelStack->AddChildToVerticalBox(NativeContinueIndicator))
	{
		IndicatorSlot->SetHorizontalAlignment(HAlign_Right);
		IndicatorSlot->SetVerticalAlignment(VAlign_Center);
		IndicatorSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}

	DialogueText = NativeDialogueText;
	OptionsContainer = NativeOptionsContainer;
	DownArrowIndicator = NativeContinueIndicator;
}

void USDQ_DialogueWidget::ApplyDialogueLayoutPolicy()
{
	EnsureNativeLayout();

	ApplyDialogueRichTextLayout(DialogueText, DialogueTextMinDesiredWidth);

	UWidget* DialogueOverlay = GetWidgetFromName(TEXT("DialogueOverlay"));
	if (!DialogueOverlay) DialogueOverlay = GetWidgetFromName(TEXT("DialogueRoot"));

	if (DialogueOverlay)
	{
		DialogueOverlay->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(DialogueOverlay->Slot))
		{
			CanvasSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
			CanvasSlot->SetOffsets(FMargin(0.f));
			CanvasSlot->SetAlignment(FVector2D(0.f, 0.f));
			CanvasSlot->SetAutoSize(false);
		}
		else if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(DialogueOverlay->Slot))
		{
			OverlaySlot->SetHorizontalAlignment(HAlign_Fill);
			OverlaySlot->SetVerticalAlignment(VAlign_Fill);
			OverlaySlot->SetPadding(FMargin(0.f));
		}
	}

	USizeBox* DialoguePanelSize = Cast<USizeBox>(GetWidgetFromName(TEXT("DialoguePanelSize")));
	if (DialoguePanelSize)
	{
		DialoguePanelSize->SetHeightOverride(DialoguePanelHeight);
		DialoguePanelSize->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		if (UOverlaySlot* PanelOverlaySlot = Cast<UOverlaySlot>(DialoguePanelSize->Slot))
		{
			PanelOverlaySlot->SetHorizontalAlignment(HAlign_Fill);
			PanelOverlaySlot->SetVerticalAlignment(VAlign_Bottom);
			PanelOverlaySlot->SetPadding(NativeDialoguePanelPadding);
		}
		else if (UCanvasPanelSlot* PanelCanvasSlot = Cast<UCanvasPanelSlot>(DialoguePanelSize->Slot))
		{
			PanelCanvasSlot->SetAnchors(FAnchors(0.f, 1.f, 1.f, 1.f));
			PanelCanvasSlot->SetAlignment(FVector2D(0.f, 1.f));
			PanelCanvasSlot->SetOffsets(FMargin(
				NativeDialoguePanelPadding.Left,
				-NativeDialoguePanelPadding.Bottom,
				NativeDialoguePanelPadding.Right,
				DialoguePanelHeight));
			PanelCanvasSlot->SetAutoSize(false);
		}

		if (UPanelSlot* ContentSlot = DialoguePanelSize->GetContentSlot())
		{
			if (USizeBoxSlot* SizeBoxSlot = Cast<USizeBoxSlot>(ContentSlot))
			{
				SizeBoxSlot->SetHorizontalAlignment(HAlign_Fill);
				SizeBoxSlot->SetVerticalAlignment(VAlign_Fill);
			}
		}
	}

	if (UBorder* DialoguePanel = Cast<UBorder>(GetWidgetFromName(TEXT("DialoguePanel"))))
	{
		DialoguePanel->SetHorizontalAlignment(HAlign_Fill);
		DialoguePanel->SetVerticalAlignment(VAlign_Fill);
		DialoguePanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		DialoguePanel->SetBrush(FSlateRoundedBoxBrush(
			FLinearColor(0.036f, 0.041f, 0.050f, 0.94f),
			10.0f,
			FLinearColor(0.76f, 0.59f, 0.28f, 0.88f),
			1.5f));
		DialoguePanel->SetBrushColor(FLinearColor::White);
	}

	UScrollBox* ScrollBox = GetOptionsScrollBox();
	if (!ScrollBox && OptionsContainer && WidgetTree)
	{
		if (UPanelWidget* ParentPanel = OptionsContainer->GetParent())
		{
			if (!ParentPanel->IsA<UScrollBox>())
			{
				ScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("OptionsScrollBox"));
				if (ScrollBox)
				{
					const int32 OriginalIndex = ParentPanel->GetChildIndex(OptionsContainer);
					if (UVerticalBox* VParent = Cast<UVerticalBox>(ParentPanel))
					{
						FMargin OriginalPadding(0.f, 8.f, 0.f, 0.f);
						if (UVerticalBoxSlot* OldSlot = Cast<UVerticalBoxSlot>(OptionsContainer->Slot))
						{
							OriginalPadding = OldSlot->GetPadding();
						}

						struct FSavedVBoxChild
						{
							UWidget* Widget = nullptr;
							FMargin Padding;
							EHorizontalAlignment HAlign = HAlign_Fill;
							EVerticalAlignment VAlign = VAlign_Fill;
							FSlateChildSize Size;
						};

						TArray<FSavedVBoxChild> TrailingChildren;
						if (OriginalIndex != INDEX_NONE)
						{
							const int32 ChildCount = VParent->GetChildrenCount();
							for (int32 ChildIdx = OriginalIndex + 1; ChildIdx < ChildCount; ++ChildIdx)
							{
								UWidget* TrailingWidget = VParent->GetChildAt(ChildIdx);
								if (!TrailingWidget) continue;

								FSavedVBoxChild Saved;
								Saved.Widget = TrailingWidget;
								if (UVerticalBoxSlot* TrailingSlot = Cast<UVerticalBoxSlot>(TrailingWidget->Slot))
								{
									Saved.Padding = TrailingSlot->GetPadding();
									Saved.HAlign = TrailingSlot->GetHorizontalAlignment();
									Saved.VAlign = TrailingSlot->GetVerticalAlignment();
									Saved.Size = TrailingSlot->GetSize();
								}
								TrailingChildren.Add(Saved);
							}
							for (const FSavedVBoxChild& Saved : TrailingChildren)
							{
								VParent->RemoveChild(Saved.Widget);
							}
						}

						VParent->RemoveChild(OptionsContainer);
						if (UVerticalBoxSlot* ScrollSlot = VParent->AddChildToVerticalBox(ScrollBox))
						{
							ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
							ScrollSlot->SetHorizontalAlignment(HAlign_Fill);
							ScrollSlot->SetVerticalAlignment(VAlign_Fill);
							ScrollSlot->SetPadding(OriginalPadding);
						}
						ScrollBox->AddChild(OptionsContainer);

						for (const FSavedVBoxChild& Saved : TrailingChildren)
						{
							if (UVerticalBoxSlot* RestoredSlot = VParent->AddChildToVerticalBox(Saved.Widget))
							{
								RestoredSlot->SetPadding(Saved.Padding);
								RestoredSlot->SetHorizontalAlignment(Saved.HAlign);
								RestoredSlot->SetVerticalAlignment(Saved.VAlign);
								RestoredSlot->SetSize(Saved.Size);
							}
						}
					}
					else
					{
						TArray<UWidget*> TrailingWidgets;
						if (OriginalIndex != INDEX_NONE)
						{
							const int32 ChildCount = ParentPanel->GetChildrenCount();
							for (int32 ChildIdx = OriginalIndex + 1; ChildIdx < ChildCount; ++ChildIdx)
							{
								if (UWidget* TrailingWidget = ParentPanel->GetChildAt(ChildIdx))
								{
									TrailingWidgets.Add(TrailingWidget);
								}
							}
							for (UWidget* TrailingWidget : TrailingWidgets)
							{
								ParentPanel->RemoveChild(TrailingWidget);
							}
						}

						ParentPanel->RemoveChild(OptionsContainer);
						ParentPanel->AddChild(ScrollBox);
						ScrollBox->AddChild(OptionsContainer);

						for (UWidget* TrailingWidget : TrailingWidgets)
						{
							ParentPanel->AddChild(TrailingWidget);
						}
					}
				}
			}
		}
	}

	if (ScrollBox)
	{
		ScrollBox->SetOrientation(EOrientation::Orient_Vertical);
		ScrollBox->SetConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible);
		ScrollBox->SetAnimateWheelScrolling(true);
		ScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
		ScrollBox->SetConsumePointerInput(false);

		if (UVerticalBoxSlot* BoxSlot = Cast<UVerticalBoxSlot>(ScrollBox->Slot))
		{
			BoxSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			BoxSlot->SetHorizontalAlignment(HAlign_Fill);
			BoxSlot->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

void USDQ_DialogueWidget::ApplyRichTextStyleTo(URichTextBlock* RichTextBlock) const
{
	if (!RichTextBlock) return;

	UDataTable* StyleSet = RichTextStyleSet;
	if (!StyleSet)
	{
		const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
		if (!Config.DefaultRichTextStyleSet.IsNull())
		{
			StyleSet = Config.DefaultRichTextStyleSet.LoadSynchronous();
		}
	}
	if (!StyleSet)
	{
		StyleSet = LoadObject<UDataTable>(nullptr, DefaultDialogueRichTextStyleSetPath);
	}

	if (StyleSet) RichTextBlock->SetTextStyleSet(StyleSet);
	if (RichTextDecoratorClasses.Num() > 0) RichTextBlock->SetDecorators(RichTextDecoratorClasses);

	ApplyDialogueRichTextLayout(RichTextBlock, DialogueTextMinDesiredWidth);
}

void USDQ_DialogueWidget::NotifyDialoguePaused_Implementation()
{
}

void USDQ_DialogueWidget::NotifyDialogueResumed_Implementation(const FText& ResumeText)
{
	(void)ResumeText;
}

void USDQ_DialogueWidget::ShowAllText()
{
	CurrentState = ESDQ_DialogueUIState::Delaying;

	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TypewriterTimerHandle);
	}

	SetDisplayedDialogueText(FText::FromString(FullTextString));

	const float EffectiveDelay = FMath::Max(0.0f, OptionsDelay * FMath::Max(0.0f, USDQ_DeveloperSettings::GetActiveConfig().GlobalOptionsDelayScale));
	if (EffectiveDelay <= 0.0f)
	{
		if (const UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(OptionsDelayTimerHandle);
		OnTypewriterFinished();
	}
	else if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(OptionsDelayTimerHandle, this, &USDQ_DialogueWidget::OnTypewriterFinished, EffectiveDelay, false);
	}
	else
	{
		OnTypewriterFinished();
	}
}

void USDQ_DialogueWidget::OnTypewriterFinished()
{
	ShowOptions();
}

void USDQ_DialogueWidget::ShowOptions()
{
	if (CurrentNode.Options.Num() > 0 && IsValid(OwningComponent))
	{
		bool bAddedAnyOption = false;
		OwningComponent->RebuildVisibleOptionMapping();
		const TArray<FGuid>& VisibleOptionGuids = OwningComponent->GetVisibleOptionGuids();

		if (OptionsContainer && OptionWidgetClass)
		{
			for (int32 VisibleIndex = 0; VisibleIndex < VisibleOptionGuids.Num(); ++VisibleIndex)
			{
				const int32 SourceOptionIndex =
					OwningComponent->ResolveVisibleOptionSourceIndex(VisibleIndex);
				if (!CurrentNode.Options.IsValidIndex(SourceOptionIndex)) continue;

				const FSDQ_DialogueOption& Option = CurrentNode.Options[SourceOptionIndex];
				USDQ_DialogueOptionWidget* OptionWidget =
					CreateWidget<USDQ_DialogueOptionWidget>(this, OptionWidgetClass);
				if (!OptionWidget) continue;

				AActor* Evaluator = OwningComponent->GetCurrentInteractor();
				if (!Evaluator)
				{
					if (APlayerController* PC = GetOwningPlayer())
					{
						Evaluator = PC->GetPawn() ? Cast<AActor>(PC->GetPawn()) : Cast<AActor>(PC);
					}
				}
				if (!Evaluator) Evaluator = OwningComponent->GetOwner();

				const USDQ_DialogueAsset* Dialogue = OwningComponent->GetCurrentDialogue();
				const FGuid OptionGuid = VisibleOptionGuids[VisibleIndex];
				const bool bTrackRead = USDQ_DeveloperSettings::GetActiveConfig().bEnableOptionReadMemory &&
					(Dialogue ? Dialogue->bEnableOptionReadState : true) && Option.bTrackReadState;
				bool bOptionRead = false;
				if (bTrackRead)
				{
					if (USDQ_PlayerQuestComponent* PQC = SDQ_DialogueResolvers::ResolvePlayerQuestComponent(Evaluator))
					{
						bOptionRead = PQC->HasReadOption(OptionGuid);
					}
				}

				const FSDQ_NarrativeExecutionContext EvalContext = OwningComponent->BuildNarrativeExecutionContext(
					Dialogue,
					OwningComponent->GetCurrentNodeGuid(),
					OptionGuid,
					OwningComponent->GetCurrentDialogueSessionGuid(),
					Evaluator);

				bool bOptionEnabled = true;
				FText LockedReason;
				for (const FInstancedStruct& ConditionStruct : Option.EnableConditions)
				{
					const FSDQ_DialogueConditionBase* Condition = ConditionStruct.GetPtr<FSDQ_DialogueConditionBase>();
					if (!Condition) continue;

					if (!Condition->IsSatisfied(EvalContext))
					{
						bOptionEnabled = false;
						LockedReason = Option.LockedReasonText.IsEmpty()
							? NSLOCTEXT("SDQ_UI", "OptionLockedDefault", "未满足条件")
							: Option.LockedReasonText;
						break;
					}
				}

				const FText FormattedOptionText = FormatDialogueText(Option.OptionText, CurrentNode);
				const FText FormattedLockedReason = FormatDialogueText(LockedReason, CurrentNode);

				// AddChild BEFORE SetupOptionState so Blueprint Construct never overwrites enabled/read visuals.
				OptionsContainer->AddChildToVerticalBox(OptionWidget);
				OptionWidget->OnOptionSelected.RemoveDynamic(this, &USDQ_DialogueWidget::HandleOptionSelected);
				OptionWidget->OnOptionSelected.AddDynamic(this, &USDQ_DialogueWidget::HandleOptionSelected);
				OptionWidget->SetupOptionState(FormattedOptionText, VisibleIndex, bOptionEnabled, bOptionRead, FormattedLockedReason);
				bAddedAnyOption = true;
			}
		}

		if (bAddedAnyOption)
		{
			if (OptionsContainer) OptionsContainer->SetVisibility(ESlateVisibility::Visible);

			ApplyDialogueLayoutPolicy();
			if (UScrollBox* ScrollBox = GetOptionsScrollBox()) ScrollBox->ScrollToStart();
			CurrentState = ESDQ_DialogueUIState::ShowingOptions;
			OwningComponent->RefreshDialogueInputMode();
			return;
		}

		UE_LOG(LogSDQ, Warning,
			TEXT("DialogueWidget ShowOptions: node has %d option(s), but no visible option widget was added. Widget=%s OptionWidgetClass=%s Owner=%s"),
			CurrentNode.Options.Num(),
			*GetNameSafe(this),
			*GetNameSafe(OptionWidgetClass),
			*GetNameSafe(OwningComponent->GetOwner()));
	}

	// Fallback to waiting for input if no options were available or if there were no options to begin with
	CurrentState = ESDQ_DialogueUIState::WaitingForInput;
	if (OptionsContainer) OptionsContainer->SetVisibility(ESlateVisibility::Collapsed);
	if (DownArrowIndicator) DownArrowIndicator->SetVisibility(ESlateVisibility::Visible);

	if (IsValid(OwningComponent) && OwningComponent->ShouldAutoContinueCurrentNode())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				AutoContinueTimerHandle,
				this,
				&USDQ_DialogueWidget::AutoContinueDialogue,
				OwningComponent->GetNonBlockingAutoAdvanceDelay(),
				false);
		}
	}
}

void USDQ_DialogueWidget::HandleOptionSelected(int32 OptionIndex)
{
	if (bExternalSessionActive)
	{
		OnExternalOptionSelected.Broadcast(OptionIndex);
		return;
	}
	if (CurrentState == ESDQ_DialogueUIState::ShowingOptions && IsValid(OwningComponent))
	{
		OwningComponent->SelectOption(OptionIndex);
	}
}

void USDQ_DialogueWidget::AutoContinueDialogue()
{
	if (CurrentState == ESDQ_DialogueUIState::WaitingForInput && IsValid(OwningComponent))
	{
		OwningComponent->ContinueDialogue();
	}
}

void USDQ_DialogueWidget::EnsureExternalSessionControls()
{
	EnsureNativeLayout();
	ApplyDialogueLayoutPolicy();
	if (!WidgetTree || !DialogueText) return;
	if (ExternalHeaderBorder && ExternalInputRow && ExternalFooterFeedbackText && ExternalDialogueScrollBox) return;

	const bool bIsNonBlockingLayout = !bExternalFreeTextEnabled
		|| GetClass()->GetName().Contains(TEXT("NonBlocking"));
	const float MaxScrollHeight = bIsNonBlockingLayout ? 170.0f : 280.0f;

	UVerticalBox* PanelStack = nullptr;
	UBorder* DirectBorderContainer = nullptr;
	for (UWidget* Walk = DialogueText->GetParent(); Walk != nullptr; Walk = Walk->GetParent())
	{
		if (UVerticalBox* VBox = Cast<UVerticalBox>(Walk))
		{
			PanelStack = VBox;
			break;
		}
		if (!DirectBorderContainer)
		{
			DirectBorderContainer = Cast<UBorder>(Walk);
		}
	}

	if (!PanelStack && DirectBorderContainer)
	{
		UVerticalBox* InjectedStack = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ExternalNonBlockingPanelStack"));
		if (InjectedStack)
		{
			DialogueText->RemoveFromParent();
			DirectBorderContainer->SetContent(InjectedStack);
			InjectedStack->AddChildToVerticalBox(DialogueText);
			PanelStack = InjectedStack;
		}
	}
	if (!PanelStack) return;

	auto MakePillButtonStyle = [](const FLinearColor& Fill, const FLinearColor& Outline) -> FButtonStyle
	{
		FButtonStyle Style = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>(TEXT("Button"));
		const FLinearColor Hovered(FMath::Min(1.0f, Fill.R + 0.08f), FMath::Min(1.0f, Fill.G + 0.08f), FMath::Min(1.0f, Fill.B + 0.08f), Fill.A);
		const FLinearColor Pressed(Fill.R * 0.80f, Fill.G * 0.80f, Fill.B * 0.80f, Fill.A);
		Style.SetNormal(FSlateRoundedBoxBrush(Fill, 6.0f, Outline, 1.25f));
		Style.SetHovered(FSlateRoundedBoxBrush(Hovered, 6.0f, FLinearColor(0.94f, 0.80f, 0.46f, 0.96f), 1.5f));
		Style.SetPressed(FSlateRoundedBoxBrush(Pressed, 6.0f, Outline, 1.25f));
		Style.SetNormalPadding(FMargin(14.0f, 6.0f));
		Style.SetPressedPadding(FMargin(14.0f, 7.0f, 14.0f, 5.0f));
		return Style;
	};

	// 1. Header Bar (Speaker Name + Subtitle + Telemetry Status + Close Button)
	ExternalHeaderBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ExternalHeaderBorder"));
	ExternalHeaderBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.056f, 0.062f, 0.074f, 0.96f),
		6.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.65f),
		1.0f));
	ExternalHeaderBorder->SetPadding(FMargin(14.0f, 8.0f));

	UHorizontalBox* HeaderHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ExternalHeaderHBox"));
	ExternalHeaderBorder->SetContent(HeaderHBox);

	UVerticalBox* IdentityCol = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ExternalIdentityCol"));
	if (UHorizontalBoxSlot* IdSlot = HeaderHBox->AddChildToHorizontalBox(IdentityCol))
	{
		IdSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		IdSlot->SetVerticalAlignment(VAlign_Center);
	}

	UHorizontalBox* NameRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ExternalNameRow"));
	IdentityCol->AddChildToVerticalBox(NameRow);

	ExternalSpeakerNameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalSpeakerNameText"));
	ExternalSpeakerNameText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 16));
	ExternalSpeakerNameText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
	if (UHorizontalBoxSlot* NameSlot = NameRow->AddChildToHorizontalBox(ExternalSpeakerNameText))
	{
		NameSlot->SetVerticalAlignment(VAlign_Center);
	}

	ExternalSpeakerSubtitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalSpeakerSubtitleText"));
	ExternalSpeakerSubtitleText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12));
	ExternalSpeakerSubtitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.70f, 0.72f, 0.76f, 0.95f)));
	if (UHorizontalBoxSlot* SubSlot = NameRow->AddChildToHorizontalBox(ExternalSpeakerSubtitleText))
	{
		SubSlot->SetVerticalAlignment(VAlign_Center);
		SubSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
	}

	ExternalStatusLineText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalStatusLineText"));
	ExternalStatusLineText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 10));
	ExternalStatusLineText->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.80f, 0.86f, 0.92f)));
	if (UVerticalBoxSlot* StatusSlot = IdentityCol->AddChildToVerticalBox(ExternalStatusLineText))
	{
		StatusSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));
	}

	ExternalCloseButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ExternalCloseButton"));
	ExternalCloseButton->SetStyle(MakePillButtonStyle(
		FLinearColor(0.36f, 0.13f, 0.14f, 0.96f),
		FLinearColor(0.80f, 0.34f, 0.34f, 0.92f)));
	UTextBlock* CloseLbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalCloseBtnText"));
	CloseLbl->SetText(NSLOCTEXT("SDQ_UI", "ExternalCloseLabel", "结束对话 (Esc)"));
	CloseLbl->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12));
	CloseLbl->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.94f, 0.90f, 1.0f)));
	ExternalCloseButton->SetContent(CloseLbl);
	ExternalCloseButton->OnClicked.AddUniqueDynamic(this, &USDQ_DialogueWidget::HandleExternalCloseClicked);
	if (UHorizontalBoxSlot* CloseSlot = HeaderHBox->AddChildToHorizontalBox(ExternalCloseButton))
	{
		CloseSlot->SetVerticalAlignment(VAlign_Center);
		CloseSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
	}

	// 2. Wrap DialogueText inside a height-capped SizeBox + ScrollBox so multi-turn transcripts never cover the viewport
	USizeBox* ExternalScrollSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ExternalDialogueScrollSizeBox"));
	ExternalScrollSizeBox->SetMaxDesiredHeight(MaxScrollHeight);
	ExternalDialogueScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ExternalDialogueScrollBox"));
	ExternalDialogueScrollBox->SetOrientation(EOrientation::Orient_Vertical);
	ExternalDialogueScrollBox->SetConsumeMouseWheel(bIsNonBlockingLayout ? EConsumeMouseWheel::Never : EConsumeMouseWheel::WhenScrollingPossible);
	ExternalDialogueScrollBox->SetAnimateWheelScrolling(true);
	ExternalDialogueScrollBox->SetScrollBarVisibility(ESlateVisibility::Visible);
	ExternalScrollSizeBox->SetContent(ExternalDialogueScrollBox);

	struct FSavedChild
	{
		UWidget* Widget = nullptr;
		FMargin Padding;
		EHorizontalAlignment HAlign = HAlign_Fill;
		EVerticalAlignment VAlign = VAlign_Fill;
		FSlateChildSize Size;
	};
	TArray<FSavedChild> ExistingChildren;
	for (int32 Idx = 0; Idx < PanelStack->GetChildrenCount(); ++Idx)
	{
		UWidget* Child = PanelStack->GetChildAt(Idx);
		if (!Child) continue;
		FSavedChild Saved;
		Saved.Widget = Child;
		if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Child->Slot))
		{
			Saved.Padding = VSlot->GetPadding();
			Saved.HAlign = VSlot->GetHorizontalAlignment();
			Saved.VAlign = VSlot->GetVerticalAlignment();
			Saved.Size = VSlot->GetSize();
		}
		ExistingChildren.Add(Saved);
	}
	PanelStack->ClearChildren();

	if (UVerticalBoxSlot* HeaderVSlot = PanelStack->AddChildToVerticalBox(ExternalHeaderBorder))
	{
		HeaderVSlot->SetHorizontalAlignment(HAlign_Fill);
		HeaderVSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, bIsNonBlockingLayout ? 4.0f : 8.0f));
	}

	bool bAddedDialogueScroll = false;
	for (const FSavedChild& Saved : ExistingChildren)
	{
		const bool bContainsDialogueText = (Saved.Widget == DialogueText)
			|| (DialogueText && DialogueText->GetParent() == Saved.Widget);
		if (bContainsDialogueText)
		{
			DialogueText->RemoveFromParent();
			ExternalDialogueScrollBox->AddChild(DialogueText);
			if (UVerticalBoxSlot* TextScrollSlot = PanelStack->AddChildToVerticalBox(ExternalScrollSizeBox))
			{
				FSlateChildSize SlotSize(bIsNonBlockingLayout ? ESlateSizeRule::Automatic : ESlateSizeRule::Fill);
				SlotSize.Value = 1.0f;
				TextScrollSlot->SetSize(SlotSize);
				TextScrollSlot->SetHorizontalAlignment(HAlign_Fill);
				TextScrollSlot->SetVerticalAlignment(VAlign_Fill);
				TextScrollSlot->SetPadding(FMargin(4.0f, 0.0f, 4.0f, bIsNonBlockingLayout ? 4.0f : 8.0f));
			}
			bAddedDialogueScroll = true;
			continue;
		}
		if (UVerticalBoxSlot* Restored = PanelStack->AddChildToVerticalBox(Saved.Widget))
		{
			Restored->SetPadding(Saved.Padding);
			Restored->SetHorizontalAlignment(Saved.HAlign);
			Restored->SetVerticalAlignment(Saved.VAlign);
			if (Saved.Widget == GetOptionsScrollBox())
			{
				FSlateChildSize OptSize(ESlateSizeRule::Automatic);
				Restored->SetSize(OptSize);
				Restored->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 8.0f));
			}
			else
			{
				Restored->SetSize(Saved.Size);
			}
		}
	}

	if (!bAddedDialogueScroll)
	{
		DialogueText->RemoveFromParent();
		ExternalDialogueScrollBox->AddChild(DialogueText);
		if (UVerticalBoxSlot* TextScrollSlot = PanelStack->AddChildToVerticalBox(ExternalScrollSizeBox))
		{
			FSlateChildSize SlotSize(bIsNonBlockingLayout ? ESlateSizeRule::Automatic : ESlateSizeRule::Fill);
			SlotSize.Value = 1.0f;
			TextScrollSlot->SetSize(SlotSize);
			TextScrollSlot->SetHorizontalAlignment(HAlign_Fill);
			TextScrollSlot->SetVerticalAlignment(VAlign_Fill);
			TextScrollSlot->SetPadding(FMargin(4.0f, 0.0f, 4.0f, 4.0f));
		}
	}

	// 3. Free-Text Input Bar
	ExternalInputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ExternalInputRow"));
	if (UVerticalBoxSlot* InputRowSlot = PanelStack->AddChildToVerticalBox(ExternalInputRow))
	{
		InputRowSlot->SetHorizontalAlignment(HAlign_Fill);
		InputRowSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 4.0f));
	}

	ExternalInputBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("ExternalInputBox"));
	{
		FEditableTextBoxStyle InputStyle = ExternalInputBox->GetWidgetStyle();
		const FSlateRoundedBoxBrush NormalBg(FLinearColor(0.050f, 0.056f, 0.068f, 0.98f), 6.0f, FLinearColor(0.60f, 0.48f, 0.24f, 0.85f), 1.25f);
		const FSlateRoundedBoxBrush FocusedBg(FLinearColor(0.062f, 0.070f, 0.085f, 1.0f), 6.0f, FLinearColor(0.94f, 0.80f, 0.46f, 1.0f), 1.5f);
		InputStyle.SetBackgroundImageNormal(NormalBg);
		InputStyle.SetBackgroundImageHovered(FocusedBg);
		InputStyle.SetBackgroundImageFocused(FocusedBg);
		InputStyle.SetBackgroundImageReadOnly(NormalBg);
		InputStyle.SetForegroundColor(FSlateColor(FLinearColor(0.95f, 0.93f, 0.89f, 1.0f)));
		InputStyle.SetFocusedForegroundColor(FSlateColor(FLinearColor::White));
		InputStyle.SetPadding(FMargin(12.0f, 7.0f));
		FTextBlockStyle TxtStyle = InputStyle.TextStyle;
		TxtStyle.SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14));
		TxtStyle.SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.93f, 0.89f, 1.0f)));
		InputStyle.SetTextStyle(TxtStyle);
		ExternalInputBox->SetWidgetStyle(InputStyle);
	}
	ExternalInputBox->SetHintText(NSLOCTEXT("SDQ_UI", "ExternalInputDefaultHint", "输入你想说的话……（回车发送，Esc 结束对话）"));
	ExternalInputBox->OnTextCommitted.AddUniqueDynamic(this, &USDQ_DialogueWidget::HandleExternalInputCommitted);
	if (UHorizontalBoxSlot* BoxSlot = ExternalInputRow->AddChildToHorizontalBox(ExternalInputBox))
	{
		BoxSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BoxSlot->SetVerticalAlignment(VAlign_Center);
		BoxSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
	}

	ExternalSendButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ExternalSendButton"));
	ExternalSendButton->SetStyle(MakePillButtonStyle(
		FLinearColor(0.15f, 0.42f, 0.30f, 0.98f),
		FLinearColor(0.32f, 0.72f, 0.52f, 0.95f)));
	UTextBlock* SendLbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalSendBtnText"));
	SendLbl->SetText(NSLOCTEXT("SDQ_UI", "ExternalSendLabel", "发送"));
	SendLbl->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13));
	SendLbl->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	ExternalSendButton->SetContent(SendLbl);
	ExternalSendButton->OnClicked.AddUniqueDynamic(this, &USDQ_DialogueWidget::HandleExternalSendClicked);
	if (UHorizontalBoxSlot* SendSlot = ExternalInputRow->AddChildToHorizontalBox(ExternalSendButton))
	{
		SendSlot->SetVerticalAlignment(VAlign_Center);
	}

	// 4. Footer Feedback Line
	ExternalFooterFeedbackText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ExternalFooterFeedbackText"));
	ExternalFooterFeedbackText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11));
	ExternalFooterFeedbackText->SetColorAndOpacity(FSlateColor(FLinearColor(0.68f, 0.72f, 0.78f, 0.92f)));
	if (UVerticalBoxSlot* FooterSlot = PanelStack->AddChildToVerticalBox(ExternalFooterFeedbackText))
	{
		FooterSlot->SetPadding(FMargin(2.0f, 2.0f, 0.0f, 0.0f));
	}
}

void USDQ_DialogueWidget::BeginExternalDialogueSession(const FText& SpeakerName, const FText& SpeakerSubtitle, bool bEnableFreeTextInput)
{
	ClearDialogueTimers();
	bExternalSessionActive = true;
	bExternalFreeTextEnabled = bEnableFreeTextInput;
	CachedExternalScrollOffset = 0.0f;
	OwningComponent = nullptr;

	const bool bIsNonBlockingLayout = !bEnableFreeTextInput
		|| GetClass()->GetName().Contains(TEXT("NonBlocking"));

	if (SavedPanelHeightBeforeExternal <= 0.0f) SavedPanelHeightBeforeExternal = DialoguePanelHeight;
	if (!bIsNonBlockingLayout)
	{
		DialoguePanelHeight = FMath::Max(DialoguePanelHeight, 430.0f);
	}

	EnsureExternalSessionControls();
	ApplyRichTextStyleTo(DialogueText);

	if (USizeBox* ScrollSizeBox = Cast<USizeBox>(GetWidgetFromName(TEXT("ExternalDialogueScrollSizeBox"))))
	{
		ScrollSizeBox->SetMaxDesiredHeight(bIsNonBlockingLayout ? 170.0f : 280.0f);
	}
	if (ExternalDialogueScrollBox)
	{
		ExternalDialogueScrollBox->SetConsumeMouseWheel(bIsNonBlockingLayout ? EConsumeMouseWheel::Never : EConsumeMouseWheel::WhenScrollingPossible);
	}
	if (USizeBox* DialoguePanelSize = Cast<USizeBox>(GetWidgetFromName(TEXT("DialoguePanelSize"))))
	{
		DialoguePanelSize->SetHeightOverride(DialoguePanelHeight);
	}
	if (ExternalHeaderBorder) ExternalHeaderBorder->SetVisibility(ESlateVisibility::Visible);
	if (ExternalCloseButton) ExternalCloseButton->SetVisibility(bIsNonBlockingLayout ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (ExternalInputRow) ExternalInputRow->SetVisibility(bEnableFreeTextInput ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ExternalFooterFeedbackText) ExternalFooterFeedbackText->SetVisibility(ESlateVisibility::Visible);
	if (DownArrowIndicator) DownArrowIndicator->SetVisibility(ESlateVisibility::Collapsed);

	SetExternalHeaderInfo(SpeakerName, SpeakerSubtitle);
	CurrentState = ESDQ_DialogueUIState::ShowingOptions;
}

void USDQ_DialogueWidget::EndExternalDialogueSession()
{
	ClearDialogueTimers();
	bExternalSessionActive = false;
	bExternalFreeTextEnabled = false;
	CachedExternalScrollOffset = 0.0f;

	if (SavedPanelHeightBeforeExternal > 0.0f)
	{
		DialoguePanelHeight = SavedPanelHeightBeforeExternal;
		SavedPanelHeightBeforeExternal = 0.0f;
	}
	if (ExternalHeaderBorder) ExternalHeaderBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (ExternalInputRow) ExternalInputRow->SetVisibility(ESlateVisibility::Collapsed);
	if (ExternalFooterFeedbackText) ExternalFooterFeedbackText->SetVisibility(ESlateVisibility::Collapsed);
	if (ExternalInputBox) ExternalInputBox->SetText(FText::GetEmpty());
}

void USDQ_DialogueWidget::SetExternalHeaderInfo(const FText& SpeakerName, const FText& SpeakerSubtitle, FLinearColor AccentColor)
{
	EnsureExternalSessionControls();
	if (ExternalSpeakerNameText)
	{
		ExternalSpeakerNameText->SetText(SpeakerName);
		ExternalSpeakerNameText->SetColorAndOpacity(FSlateColor(AccentColor));
	}
	if (ExternalSpeakerSubtitleText)
	{
		ExternalSpeakerSubtitleText->SetText(SpeakerSubtitle);
		ExternalSpeakerSubtitleText->SetVisibility(SpeakerSubtitle.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	}
}

void USDQ_DialogueWidget::SetExternalStatusLine(const FText& StatusMessage, FLinearColor StatusColor)
{
	EnsureExternalSessionControls();
	if (!ExternalStatusLineText) return;
	ExternalStatusLineText->SetText(StatusMessage);
	ExternalStatusLineText->SetColorAndOpacity(FSlateColor(StatusColor));
	ExternalStatusLineText->SetVisibility(StatusMessage.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
}

void USDQ_DialogueWidget::SetExternalFooterFeedback(const FText& FeedbackMessage, FLinearColor FeedbackColor)
{
	EnsureExternalSessionControls();
	if (!ExternalFooterFeedbackText) return;
	ExternalFooterFeedbackText->SetText(FeedbackMessage);
	ExternalFooterFeedbackText->SetColorAndOpacity(FSlateColor(FeedbackColor));
}

void USDQ_DialogueWidget::PresentExternalDialogueText(const FText& RichBodyText, bool bUseTypewriter)
{
	EnsureExternalSessionControls();
	ApplyRichTextStyleTo(DialogueText);
	ClearDialogueTimers();

	FullTextString = RichBodyText.ToString();
	if (!bUseTypewriter || FullTextString.IsEmpty())
	{
		SetDisplayedDialogueText(RichBodyText);
		CurrentState = ESDQ_DialogueUIState::ShowingOptions;
		if (ExternalDialogueScrollBox) ExternalDialogueScrollBox->ScrollToEnd();
		return;
	}

	CurrentVisibleIndex = -1;
	SetDisplayedDialogueText(FText::GetEmpty());
	BuildVisibleCharBreaks();
	if (TypewriterSteps.IsEmpty())
	{
		SetDisplayedDialogueText(RichBodyText);
		CurrentState = ESDQ_DialogueUIState::ShowingOptions;
		if (ExternalDialogueScrollBox) ExternalDialogueScrollBox->ScrollToEnd();
		return;
	}

	CurrentState = ESDQ_DialogueUIState::Typing;
	const FSDQ_FeatureConfig& Config = USDQ_DeveloperSettings::GetActiveConfig();
	const float EffectiveSpeed = FMath::Max(0.001f, TypewriterSpeed / FMath::Max(0.1f, Config.GlobalTypewriterSpeedScale));
	if (const UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			TypewriterTimerHandle, this,
			&USDQ_DialogueWidget::AdvanceTypewriter,
			EffectiveSpeed, true);
	}
	else
	{
		SetDisplayedDialogueText(RichBodyText);
		CurrentState = ESDQ_DialogueUIState::ShowingOptions;
	}
}

void USDQ_DialogueWidget::SetExternalOptions(const TArray<FText>& OptionLabels)
{
	EnsureExternalSessionControls();
	if (!OptionsContainer) return;

	OptionsContainer->ClearChildren();
	if (OptionLabels.IsEmpty())
	{
		OptionsContainer->SetVisibility(ESlateVisibility::Collapsed);
		if (UScrollBox* OptScroll = GetOptionsScrollBox()) OptScroll->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	TSubclassOf<USDQ_DialogueOptionWidget> EffectiveOptionClass = OptionWidgetClass;
	if (!EffectiveOptionClass)
	{
		static const FSoftClassPath DefaultOptionWBP(TEXT("/SimpleDialogue_Quest/UI/Dialogue/WBP_OptionWidget.WBP_OptionWidget_C"));
		EffectiveOptionClass = DefaultOptionWBP.TryLoadClass<USDQ_DialogueOptionWidget>();
	}
	if (!EffectiveOptionClass) EffectiveOptionClass = USDQ_DialogueOptionWidget::StaticClass();

	for (int32 Index = 0; Index < OptionLabels.Num(); ++Index)
	{
		USDQ_DialogueOptionWidget* OptionWidget = CreateWidget<USDQ_DialogueOptionWidget>(this, EffectiveOptionClass);
		if (!OptionWidget) continue;

		if (UVerticalBoxSlot* OptSlot = OptionsContainer->AddChildToVerticalBox(OptionWidget))
		{
			OptSlot->SetPadding(FMargin(0.0f, 2.0f));
			OptSlot->SetHorizontalAlignment(HAlign_Fill);
		}
		OptionWidget->OnOptionSelected.RemoveDynamic(this, &USDQ_DialogueWidget::HandleOptionSelected);
		OptionWidget->OnOptionSelected.AddDynamic(this, &USDQ_DialogueWidget::HandleOptionSelected);
		OptionWidget->SetupOptionState(OptionLabels[Index], Index, true, false, FText::GetEmpty());
	}

	OptionsContainer->SetVisibility(ESlateVisibility::Visible);
	if (UScrollBox* OptScroll = GetOptionsScrollBox())
	{
		OptScroll->SetVisibility(ESlateVisibility::Visible);
		OptScroll->ScrollToStart();
	}
}

void USDQ_DialogueWidget::SetExternalFreeTextHint(const FText& HintText)
{
	EnsureExternalSessionControls();
	if (ExternalInputBox) ExternalInputBox->SetHintText(HintText);
}

void USDQ_DialogueWidget::FocusExternalFreeTextInput()
{
	if (ExternalInputBox && bExternalFreeTextEnabled)
	{
		ExternalInputBox->SetKeyboardFocus();
	}
	else
	{
		SetKeyboardFocus();
	}
}

bool USDQ_DialogueWidget::ScrollExternalDialogueByWheelDelta(float WheelDelta)
{
	if (FMath::IsNearlyZero(WheelDelta)) return false;
	if (!bExternalSessionActive && !IsInViewport()) return false;

	UScrollBox* TargetScrollBox = ExternalDialogueScrollBox.Get();
	if (!IsValid(TargetScrollBox))
	{
		TargetScrollBox = Cast<UScrollBox>(GetWidgetFromName(TEXT("NonBlockingDialogueScrollBox")));
	}
	if (!IsValid(TargetScrollBox)) return false;

	const float EndOffset = TargetScrollBox->GetScrollOffsetOfEnd();
	const float LocalHeight = TargetScrollBox->GetCachedGeometry().GetLocalSize().Y;
	if (EndOffset <= KINDA_SMALL_NUMBER && LocalHeight > KINDA_SMALL_NUMBER) return false;

	const float CurrentOffset = (EndOffset > KINDA_SMALL_NUMBER)
		? TargetScrollBox->GetScrollOffset()
		: CachedExternalScrollOffset;
	const float MaxOffset = (EndOffset > KINDA_SMALL_NUMBER)
		? EndOffset
		: FMath::Max(CurrentOffset + 10000.0f, 10000.0f);
	const float NextOffset = FMath::Clamp(CurrentOffset - (WheelDelta * 64.0f), 0.0f, MaxOffset);
	CachedExternalScrollOffset = NextOffset;
	TargetScrollBox->SetScrollOffset(NextOffset);
	return true;
}

float USDQ_DialogueWidget::GetExternalDialogueScrollOffset() const
{
	const UScrollBox* TargetScrollBox = ExternalDialogueScrollBox.Get();
	if (!IsValid(TargetScrollBox))
	{
		TargetScrollBox = Cast<UScrollBox>(GetWidgetFromName(TEXT("NonBlockingDialogueScrollBox")));
	}
	if (IsValid(TargetScrollBox) && TargetScrollBox->GetScrollOffsetOfEnd() > KINDA_SMALL_NUMBER)
	{
		return TargetScrollBox->GetScrollOffset();
	}
	return CachedExternalScrollOffset;
}

void USDQ_DialogueWidget::SubmitExternalInputBoxText()
{
	if (!ExternalInputBox) return;
	const FString Raw = ExternalInputBox->GetText().ToString().TrimStartAndEnd();
	if (Raw.IsEmpty()) return;

	ExternalInputBox->SetText(FText::GetEmpty());
	OnExternalFreeTextSubmitted.Broadcast(Raw);
}

void USDQ_DialogueWidget::HandleExternalInputCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	(void)Text;
	if (CommitMethod != ETextCommit::OnEnter) return;
	SubmitExternalInputBoxText();
}

void USDQ_DialogueWidget::HandleExternalSendClicked()
{
	SubmitExternalInputBoxText();
}

void USDQ_DialogueWidget::HandleExternalCloseClicked()
{
	OnExternalCloseRequested.Broadcast();
}
