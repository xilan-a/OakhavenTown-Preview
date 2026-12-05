// Copyright @Xilan

#include "Framework/SDQ_ShowcasePlayerController.h"
#include "UI/SDQ_ShowcaseHUD.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/SDQ_DialogueComponent.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Font.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "SimpleDialogue_Quest.h"
#include "Subsystems/SDQ_NarrativeSubsystem.h"

// ═══════════════════════════════════════════════════════════════════
// USDQ_ShowcaseQuestTrackerWidget 纯 C++ 原生构建实现
// ═══════════════════════════════════════════════════════════════════

bool USDQ_ShowcaseQuestTrackerWidget::Initialize()
{
	const bool bResult = Super::Initialize();
	EnsureNativeLayout();
	return bResult;
}

void USDQ_ShowcaseQuestTrackerWidget::NativeConstruct()
{
	EnsureNativeLayout();
	Super::NativeConstruct();
	ApplyShowcaseTrackerAnchors();
}

void USDQ_ShowcaseQuestTrackerWidget::EnsureNativeLayout()
{
	if ((Text_QuestName && Text_Directive) || !WidgetTree) return;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("TrackerRootCanvas"));
	if (!RootCanvas) return;
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	UBorder* TrackerPanel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TrackerPanel"));
	USizeBox* TrackerSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("TrackerSizeBox"));
	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TrackerVBox"));
	UTextBlock* QuestNameBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_QuestName"));
	UTextBlock* DirectiveBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Text_Directive"));

	if (TrackerPanel && TrackerSizeBox && VBox && QuestNameBlock && DirectiveBlock)
	{
		TrackerPanel->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		TrackerPanel->SetBrushColor(FLinearColor(0.02f, 0.02f, 0.05f, 0.78f));
		TrackerPanel->SetPadding(FMargin(14.f, 10.f, 14.f, 10.f));

		TrackerSizeBox->SetWidthOverride(320.f);
		TrackerSizeBox->SetContent(VBox);
		TrackerPanel->SetContent(TrackerSizeBox);

		UFont* ChineseFont = FSDQ_ShowcaseFontUtils::GetChineseFont();
		QuestNameBlock->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.2f)));
		FSlateFontInfo NameFont = QuestNameBlock->GetFont();
		if (ChineseFont) NameFont.FontObject = ChineseFont;
		NameFont.Size = 16;
		QuestNameBlock->SetFont(NameFont);

		DirectiveBlock->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		FSlateFontInfo DirFont = DirectiveBlock->GetFont();
		if (ChineseFont) DirFont.FontObject = ChineseFont;
		DirFont.Size = 13;
		DirectiveBlock->SetFont(DirFont);
		DirectiveBlock->SetAutoWrapText(true);

		VBox->AddChildToVerticalBox(QuestNameBlock);
		VBox->AddChildToVerticalBox(DirectiveBlock);

		if (UCanvasPanelSlot* PanelSlot = RootCanvas->AddChildToCanvas(TrackerPanel))
		{
			PanelSlot->SetAnchors(FAnchors(0.f, 0.f));
			PanelSlot->SetAlignment(FVector2D(0.f, 0.f));
			PanelSlot->SetPosition(FVector2D(12.f, 208.f));
			PanelSlot->SetAutoSize(true);
		}

		Text_QuestName = QuestNameBlock;
		Text_Directive = DirectiveBlock;
	}
}

void USDQ_ShowcaseQuestTrackerWidget::ApplyShowcaseTrackerAnchors()
{
	// 覆盖基类右上角锚点，统一布局在左上角操作指南下方，与右侧 Telemetry 零重叠
	SetAnchorsInViewport(FAnchors(0.f, 0.f));
	SetAlignmentInViewport(FVector2D(0.f, 0.f));

	if (!WidgetTree || !WidgetTree->RootWidget) return;
	UCanvasPanel* RootCanvas = Cast<UCanvasPanel>(WidgetTree->RootWidget);
	if (!RootCanvas) return;

	for (UWidget* Child : RootCanvas->GetAllChildren())
	{
		if (UCanvasPanelSlot* PanelSlot = Cast<UCanvasPanelSlot>(Child->Slot))
		{
			PanelSlot->SetAnchors(FAnchors(0.f, 0.f));
			PanelSlot->SetAlignment(FVector2D(0.f, 0.f));
			PanelSlot->SetPosition(FVector2D(12.f, 208.f));
			PanelSlot->SetAutoSize(true);
		}
	}
}

// ═══════════════════════════════════════════════════════════════════
// ASDQ_ShowcasePlayerController
// ═══════════════════════════════════════════════════════════════════

ASDQ_ShowcasePlayerController::ASDQ_ShowcasePlayerController()
{
	bShowMouseCursor = false;
	QuestJournalWidgetClass = TSoftClassPtr<UUserWidget>(FSoftClassPath(TEXT("/SimpleDialogue_Quest/UI/Quest/WBP_QuestJournalWidget.WBP_QuestJournalWidget_C")));
}

void ASDQ_ShowcasePlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController()) return;

	FInputModeGameOnly GameOnly;
	SetInputMode(GameOnly);
	SetShowMouseCursor(false);
	ResetIgnoreInputFlags();

	TSubclassOf<USDQ_QuestTrackerWidget> TrackerClass = USDQ_ShowcaseQuestTrackerWidget::StaticClass();
	if (TrackerClass)
	{
		QuestTrackerWidget = CreateWidget<USDQ_QuestTrackerWidget>(this, TrackerClass);
		if (QuestTrackerWidget) QuestTrackerWidget->AddToViewport(5);
	}

	if (TSubclassOf<UUserWidget> JournalClass = ResolveQuestJournalWidgetClass())
	{
		QuestJournalWidget = CreateWidget<UUserWidget>(this, JournalClass);
	}
}

void ASDQ_ShowcasePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindKey(EKeys::J, IE_Pressed, this, &ASDQ_ShowcasePlayerController::ToggleQuestJournal);
	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &ASDQ_ShowcasePlayerController::SelectOption1);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ASDQ_ShowcasePlayerController::SelectOption2);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ASDQ_ShowcasePlayerController::SelectOption3);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ASDQ_ShowcasePlayerController::SelectOption4);
	InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &ASDQ_ShowcasePlayerController::QuickSave);
	InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &ASDQ_ShowcasePlayerController::QuickLoad);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ASDQ_ShowcasePlayerController::ToggleTelemetryHUD);
}

void ASDQ_ShowcasePlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (!IsLocalController() || SoftFocusRemainingTime <= 0.0f) return;

	AActor* Speaker = SoftFocusTargetActor.Get();
	if (!IsValid(Speaker))
	{
		SoftFocusRemainingTime = 0.0f;
		SoftFocusTargetActor.Reset();
		return;
	}

	const FVector ViewLoc = GetPawn() ? GetPawn()->GetPawnViewLocation() : GetFocalLocation();
	const FVector TargetLoc = Speaker->GetActorLocation() + FVector(0.f, 0.f, 50.f);
	FRotator TargetRot = (TargetLoc - ViewLoc).Rotation();
	TargetRot.Pitch = FMath::Clamp(FRotator::NormalizeAxis(TargetRot.Pitch), -35.f, 35.f);
	TargetRot.Roll = 0.f;

	const FRotator NewRot = FMath::RInterpTo(GetControlRotation(), TargetRot, DeltaTime, SoftFocusInterpSpeed);
	SetControlRotation(NewRot);

	SoftFocusRemainingTime -= DeltaTime;
	if (NewRot.Equals(TargetRot, 1.0f) || SoftFocusRemainingTime <= 0.0f)
	{
		SoftFocusRemainingTime = 0.0f;
		SoftFocusTargetActor.Reset();
	}
}

TSubclassOf<UUserWidget> ASDQ_ShowcasePlayerController::ResolveQuestJournalWidgetClass() const
{
	if (!QuestJournalWidgetClass.IsNull()) return QuestJournalWidgetClass.LoadSynchronous();
	return nullptr;
}

void ASDQ_ShowcasePlayerController::UpdateCombinedUIInputMode()
{
	if (!IsLocalController()) return;

	const bool bJournalOpen = IsValid(QuestJournalWidget) && QuestJournalWidget->IsInViewport();
	const bool bBlockingOpen = bBlockingDialogueInputActive
		&& ActiveBlockingDialogueWidget.IsValid()
		&& ActiveBlockingDialogueWidget->IsInViewport();

	if (bJournalOpen || bBlockingOpen)
	{
		UUserWidget* FocusWidget = bJournalOpen ? QuestJournalWidget.Get() : ActiveBlockingDialogueWidget.Get();
		FInputModeGameAndUI GameAndUI;
		if (IsValid(FocusWidget)) GameAndUI.SetWidgetToFocus(FocusWidget->TakeWidget());
		GameAndUI.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(GameAndUI);
		SetShowMouseCursor(true);
		if (!IsMoveInputIgnored()) SetIgnoreMoveInput(true);
		if (!IsLookInputIgnored()) SetIgnoreLookInput(true);
		return;
	}

	FInputModeGameOnly GameOnly;
	SetInputMode(GameOnly);
	SetShowMouseCursor(false);
	ResetIgnoreInputFlags();
}

void ASDQ_ShowcasePlayerController::ToggleQuestJournal()
{
	if (!IsLocalController()) return;

	if (!QuestJournalWidget)
	{
		if (TSubclassOf<UUserWidget> JournalClass = ResolveQuestJournalWidgetClass())
		{
			QuestJournalWidget = CreateWidget<UUserWidget>(this, JournalClass);
		}
	}

	const bool bJournalOpen = IsValid(QuestJournalWidget) && QuestJournalWidget->IsInViewport();
	if (bJournalOpen)
	{
		QuestJournalWidget->RemoveFromParent();
	}
	else if (IsValid(QuestJournalWidget))
	{
		QuestJournalWidget->AddToViewport(20);
	}

	UpdateCombinedUIInputMode();
}

bool ASDQ_ShowcasePlayerController::CanExecuteAuthoritativeSaveLoad(FString& OutDenyReason) const
{
	if (!HasAuthority() || GetNetMode() == NM_Client)
	{
		OutDenyReason = TEXT("【权限拦截】非服务端权威环境禁止执行存读档！");
		return false;
	}
	if (GetNetMode() == NM_ListenServer && !IsLocalController() && !bAllowRemoteClientQuickSaveLoad)
	{
		OutDenyReason = TEXT("【权限拦截】ListenServer 下仅房主可执行全局 F5/F9 存读档！");
		return false;
	}
	if (GetNetMode() == NM_DedicatedServer && !IsValid(PlayerState))
	{
		OutDenyReason = TEXT("【权限拦截】PlayerState 未就绪，无法执行存读档！");
		return false;
	}
	return true;
}

void ASDQ_ShowcasePlayerController::QuickSave()
{
	if (!IsLocalController()) return;
	Server_QuickSave();
}

void ASDQ_ShowcasePlayerController::QuickLoad()
{
	if (!IsLocalController()) return;
	Server_QuickLoad();
}

bool ASDQ_ShowcasePlayerController::Server_QuickSave_Validate()
{
	return true;
}

void ASDQ_ShowcasePlayerController::Server_QuickSave_Implementation()
{
	FString DenyReason;
	if (!CanExecuteAuthoritativeSaveLoad(DenyReason))
	{
		Client_ShowShowcaseMessage(DenyReason, FColor::Red, 3.5f);
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now - LastServerSaveLoadTime < 0.5) return;
	LastServerSaveLoadTime = Now;

	UGameInstance* GI = GetGameInstance();
	USDQ_NarrativeSubsystem* Sub = GI ? GI->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
	if (!Sub)
	{
		Client_ShowShowcaseMessage(TEXT("【F5 失败】NarrativeSubsystem 不可用！"), FColor::Red, 3.5f);
		return;
	}

	USDQ_SaveGame* SaveObj = Cast<USDQ_SaveGame>(UGameplayStatics::CreateSaveGameObject(USDQ_SaveGame::StaticClass()));
	if (!SaveObj) SaveObj = NewObject<USDQ_SaveGame>();
	Sub->SaveNarrativeState(SaveObj, this);
	const bool bSaved = UGameplayStatics::SaveGameToSlot(SaveObj, TEXT("SDQ_Showcase_SaveSlot"), 0);
	Client_ShowShowcaseMessage(
		bSaved ? TEXT("【F5】全量叙事与任务状态权威存档成功！") : TEXT("【F5 失败】写入存档槽位失败！"),
		bSaved ? FColor::Green : FColor::Red,
		3.5f);
}

bool ASDQ_ShowcasePlayerController::Server_QuickLoad_Validate()
{
	return true;
}

void ASDQ_ShowcasePlayerController::Server_QuickLoad_Implementation()
{
	FString DenyReason;
	if (!CanExecuteAuthoritativeSaveLoad(DenyReason))
	{
		Client_ShowShowcaseMessage(DenyReason, FColor::Red, 3.5f);
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (Now - LastServerSaveLoadTime < 0.5) return;
	LastServerSaveLoadTime = Now;

	UGameInstance* GI = GetGameInstance();
	USDQ_NarrativeSubsystem* Sub = GI ? GI->GetSubsystem<USDQ_NarrativeSubsystem>() : nullptr;
	if (!Sub)
	{
		Client_ShowShowcaseMessage(TEXT("【F9 失败】NarrativeSubsystem 不可用！"), FColor::Red, 3.5f);
		return;
	}

	USDQ_SaveGame* LoadObj = Cast<USDQ_SaveGame>(UGameplayStatics::LoadGameFromSlot(TEXT("SDQ_Showcase_SaveSlot"), 0));
	const bool bLoaded = LoadObj && Sub->LoadNarrativeState(LoadObj, this);
	Client_ShowShowcaseMessage(
		bLoaded ? TEXT("【F9】全量叙事与任务状态权威读取恢复成功！") : TEXT("【F9 失败】未找到有效存档或版本不兼容！"),
		bLoaded ? FColor::Green : FColor::Red,
		3.5f);
}

void ASDQ_ShowcasePlayerController::Client_ShowShowcaseMessage_Implementation(const FString& Message, FColor Color, float Duration)
{
	if (Message.IsEmpty()) return;
	UE_LOG(LogSDQ, Log, TEXT("[ShowcaseMsg] %s"), *Message);
	if (ASDQ_ShowcaseHUD* ShowcaseHUD = Cast<ASDQ_ShowcaseHUD>(GetHUD()))
	{
		ShowcaseHUD->AddShowcaseMessage(Message, FLinearColor(Color), Duration);
	}
}

void ASDQ_ShowcasePlayerController::SendShowcaseMessage(AActor* TargetActor, const FString& Message, FColor Color, float Duration)
{
	if (Message.IsEmpty() || !IsValid(TargetActor)) return;

	ASDQ_ShowcasePlayerController* ShowcasePC = Cast<ASDQ_ShowcasePlayerController>(TargetActor);
	if (!ShowcasePC)
	{
		if (APawn* Pawn = Cast<APawn>(TargetActor)) ShowcasePC = Cast<ASDQ_ShowcasePlayerController>(Pawn->GetController());
		if (!ShowcasePC) ShowcasePC = Cast<ASDQ_ShowcasePlayerController>(TargetActor->GetInstigatorController());
	}

	if (IsValid(ShowcasePC))
	{
		ShowcasePC->Client_ShowShowcaseMessage(Message, Color, Duration);
	}
	else
	{
		UE_LOG(LogSDQ, Log, TEXT("[ShowcaseMsg] %s"), *Message);
	}
}

void ASDQ_ShowcasePlayerController::BroadcastShowcaseMessage(UWorld* World, const FString& Message, FColor Color, float Duration)
{
	if (!World || Message.IsEmpty()) return;

	bool bDelivered = false;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (ASDQ_ShowcasePlayerController* ShowcasePC = Cast<ASDQ_ShowcasePlayerController>(It->Get()))
		{
			ShowcasePC->Client_ShowShowcaseMessage(Message, Color, Duration);
			bDelivered = true;
		}
	}
	if (!bDelivered) UE_LOG(LogSDQ, Log, TEXT("[ShowcaseMsg] %s"), *Message);
}

void ASDQ_ShowcasePlayerController::ToggleTelemetryHUD()
{
	if (ASDQ_ShowcaseHUD* ShowcaseHUD = Cast<ASDQ_ShowcaseHUD>(GetHUD()))
	{
		ShowcaseHUD->ToggleTelemetry();
	}
}

void ASDQ_ShowcasePlayerController::SelectNonBlockingOption(int32 OptionIndex)
{
	if (!IsLocalController() || !bNonBlockingOptionsVisible) return;

	USDQ_DialogueComponent* DialogueComp = ActiveNonBlockingDialogueComp.Get();
	if (!IsValid(DialogueComp) || !DialogueComp->HasActiveDialogue() || DialogueComp->IsDialoguePaused()) return;

	DialogueComp->SelectOption(OptionIndex);
}

void ASDQ_ShowcasePlayerController::SDQ_SetDialogueInputMode_Implementation(bool bUIOnly, UUserWidget* DialogueWidget)
{
	if (!IsLocalController()) return;

	if (bUIOnly)
	{
		bBlockingDialogueInputActive = true;
		ActiveBlockingDialogueWidget = DialogueWidget;
	}
	else
	{
		bBlockingDialogueInputActive = false;
		ActiveBlockingDialogueWidget = nullptr;
	}

	UpdateCombinedUIInputMode();
}

void ASDQ_ShowcasePlayerController::SDQ_SetNonBlockingDialogueInputActive_Implementation(
	USDQ_DialogueComponent* DialogueComponent,
	UUserWidget* DialogueWidget,
	bool bOptionsVisible)
{
	(void)DialogueWidget;
	if (!IsLocalController()) return;

	ActiveNonBlockingDialogueComp = DialogueComponent;
	bNonBlockingOptionsVisible = bOptionsVisible && IsValid(DialogueComponent);
}

void ASDQ_ShowcasePlayerController::SDQ_ClearNonBlockingDialogueInput_Implementation(USDQ_DialogueComponent* DialogueComponent)
{
	if (!IsLocalController()) return;

	if (!DialogueComponent || ActiveNonBlockingDialogueComp.Get() == DialogueComponent)
	{
		ActiveNonBlockingDialogueComp.Reset();
		bNonBlockingOptionsVisible = false;
	}
}

void ASDQ_ShowcasePlayerController::SDQ_RequestDialogueSoftFocus_Implementation(AActor* SpeakerActor)
{
	if (!IsLocalController()) return;

	if (!IsValid(SpeakerActor))
	{
		SoftFocusTargetActor.Reset();
		SoftFocusRemainingTime = 0.0f;
		return;
	}

	SoftFocusTargetActor = SpeakerActor;
	SoftFocusRemainingTime = 0.85f;
}

void ASDQ_ShowcasePlayerController::SDQ_SetInteractionPromptSuppressed_Implementation(bool bSuppressed)
{
	bInteractionPromptSuppressed = bSuppressed;
}
