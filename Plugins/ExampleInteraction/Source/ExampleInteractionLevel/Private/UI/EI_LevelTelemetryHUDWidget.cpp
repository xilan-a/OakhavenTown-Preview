// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/EI_LevelTelemetryHUDWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Types/EI_InteractableData.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Actors/EI_LevelInteractableActor.h"
#include "GameFramework/Pawn.h"
#include "Utils/EI_LevelFontUtils.h"

UEI_LevelTelemetryHUDWidget::UEI_LevelTelemetryHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UEI_LevelTelemetryHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
}

void UEI_LevelTelemetryHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	APlayerController* PC = GetOwningPlayer();
	APawn* CurrentPawn = PC ? PC->GetPawn() : nullptr;
	if (!IsValid(CurrentPawn)) return;

	if (CachedOwningPawn.Get() != CurrentPawn || !CachedInteractor.IsValid())
	{
		CachedOwningPawn = CurrentPawn;
		CachedInteractor = CurrentPawn->FindComponentByClass<UEI_InteractorComponent>();
	}

	UEI_InteractorComponent* Interactor = CachedInteractor.Get();
	if (!IsValid(Interactor)) return;

	UEI_InteractableComponent* Hover = Interactor->GetHoveringInteractable();
	if (!IsValid(Hover))
	{
		if (bWasHoveringLastTick)
		{
			UpdateTelemetry(TEXT("无"), 0, 0.f, TEXT("无"));
			ClearActiveStationGuide();
			bWasHoveringLastTick = false;
			LastHoveredComponent.Reset();
			LastRenderedPhase = -1;
			LastRenderedProgressPermille = -1;
			LastRenderedOptionIndex = -1;
			LastRenderedTitle.Reset();
			LastRenderedOccupant.Reset();
			LastRenderedLatestResult.Reset();
		}
		return;
	}

	bWasHoveringLastTick = true;

	const FEI_InteractableData& Data = Hover->GetInteractableData();
	const UEI_InteractorComponent* Occupier = Hover->GetOccupyingInteractor();
	const FString OccupantName = (IsValid(Occupier) && IsValid(Occupier->GetOwner()))
		? Occupier->GetOwner()->GetName()
		: TEXT("无");
	const float Progress = Hover->GetNormalizedProgress();
	const int32 ProgressPermille = FMath::RoundToInt(Progress * 1000.0f);
	const EEI_InteractionPhase VisualPhase = Hover->GetVisualPhase();
	const int32 PhaseInt = static_cast<int32>(VisualPhase);
	const int32 SelectedOptIdx = Interactor->GetSelectedOptionIndex();
	const bool bIsNotifyQTE = Hover->IsNotifyDrivenQTE();

	EEI_InteractionType EffectiveType = Data.InteractionType;
	float EffectiveDuration = 0.f;
	float EffectiveDecayRate = 0.f;
	Hover->GetEffectiveInteractionDetails(EffectiveType, EffectiveDuration, EffectiveDecayRate);

	const FString EffectiveDisplay = Hover->GetEffectiveDisplayText().ToString();
	FString OptionSuffix;
	if (Data.InteractionOptions.Num() > 0)
	{
		if (SelectedOptIdx == 0)
		{
			OptionSuffix = FString::Printf(TEXT(" [当前滚轮选中: 动作0-%s]"), *Data.DisplayText.ToString());
		}
		else if (Data.InteractionOptions.IsValidIndex(SelectedOptIdx - 1))
		{
			OptionSuffix = FString::Printf(TEXT(" [当前滚轮选中: %s]"), *Data.InteractionOptions[SelectedOptIdx - 1].DisplayText.ToString());
		}
	}
	const FString FullTitle = EffectiveDisplay + OptionSuffix;

	AEI_LevelInteractableActor* Station = Cast<AEI_LevelInteractableActor>(Hover->GetOwner());
	const bool bVerifiedPass = Station ? Station->IsVerifiedPass() : false;

	FString LatestResultLine;
	if (Station)
	{
		float WinStart = 0.4f;
		float WinEnd = 0.85f;
		float SweetStart = 0.6f;
		float SweetEnd = 0.7f;
		Hover->GetTimedWindowBounds(WinStart, WinEnd, SweetStart, SweetEnd);

		const bool bIsNotifyRole = (Station->SpecialRole == EEI_DemoStationSpecialRole::BulletTimeNotifyQTE || Station->SpecialRole == EEI_DemoStationSpecialRole::SharedNotifyConcurrency);
		const FString VisualBar = FEI_LevelFontUtils::BuildVisualProgressBar(
			EffectiveType,
			Progress,
			WinStart,
			WinEnd,
			SweetStart,
			SweetEnd,
			bIsNotifyRole || bIsNotifyQTE);
		LatestResultLine = FString::Printf(TEXT("%s | 状态: %s"), *VisualBar, *FEI_LevelFontUtils::PhaseToDisplayString(VisualPhase));
	}
	else
	{
		LatestResultLine = FString::Printf(TEXT("是否瞬态桥接(AutoBridge): %s | 优先级: %d"), Hover->IsAutoBridgeComponent() ? TEXT("是(0组件纯接口)") : TEXT("否(真实组件)"), Hover->GetInteractionPriority());
	}

	const bool bDirty = (LastHoveredComponent.Get() != Hover)
		|| (LastRenderedPhase != PhaseInt)
		|| (LastRenderedProgressPermille != ProgressPermille)
		|| (LastRenderedOptionIndex != SelectedOptIdx)
		|| (bLastRenderedVerifiedPass != bVerifiedPass)
		|| (bLastRenderedNotifyQTE != bIsNotifyQTE)
		|| (LastRenderedTitle != FullTitle)
		|| (LastRenderedOccupant != OccupantName)
		|| (LastRenderedLatestResult != LatestResultLine);

	if (!bDirty) return;

	LastHoveredComponent = Hover;
	LastRenderedPhase = PhaseInt;
	LastRenderedProgressPermille = ProgressPermille;
	LastRenderedOptionIndex = SelectedOptIdx;
	bLastRenderedVerifiedPass = bVerifiedPass;
	bLastRenderedNotifyQTE = bIsNotifyQTE;
	LastRenderedTitle = FullTitle;
	LastRenderedOccupant = OccupantName;
	LastRenderedLatestResult = LatestResultLine;

	UpdateTelemetry(FullTitle, PhaseInt, Progress, OccupantName);

	if (Station)
	{
		Station->EnsureHumanReadableGuide();
		UpdateActiveStationGuide(
			FullTitle,
			Station->QAInstructionText,
			Station->QAExpectedResultText,
			LatestResultLine,
			bVerifiedPass);
	}
	else
	{
		UpdateActiveStationGuide(
			EffectiveDisplay,
			Hover->IsAutoBridgeComponent()
				? TEXT("我身上没有挂载任何交互组件！直接点按 1 下 [E] 键交互，并在 1 秒内连按第 2 下 [E] 测试冷却")
				: TEXT("我同时挂了真实组件和假接口！看头顶提示框是否严格显示 Real Component Text，并点按 [E] 交互"),
			Hover->IsAutoBridgeComponent()
				? TEXT("0组件Actor自动生成瞬态AutoBridge弹出UI，第1下成功，1秒内第2下被WorldSubsystem冷却锁拦截")
				: TEXT("真实组件优先！绝不生成多余AutoBridge，提示词严格显示 Real Component Text 而非假接口文本"),
			LatestResultLine,
			false);
	}
}

TSharedRef<SWidget> UEI_LevelTelemetryHUDWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		// 1. 右上角：实时状态遥测面板
		UBorder* TelemetryBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TelemetryBorder"));
		TelemetryBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.85f));
		TelemetryBorder->SetPadding(FMargin(12.f));

		UCanvasPanelSlot* TelemetrySlot = RootCanvas->AddChildToCanvas(TelemetryBorder);
		if (TelemetrySlot)
		{
			TelemetrySlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
			TelemetrySlot->SetAlignment(FVector2D(1.0f, 0.0f));
			TelemetrySlot->SetPosition(FVector2D(-20.0f, 20.0f));
			TelemetrySlot->SetSize(FVector2D(420.0f, 195.0f));
		}

		UVerticalBox* TelemetryBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TelemetryBox"));
		TelemetryBorder->SetContent(TelemetryBox);

		UTextBlock* TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
		TitleText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(12));
		TitleText->SetText(FText::FromString(TEXT("=== EI 交互遥测 HUD [按 Tab 打开全屏控制台] ===")));
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.2f, 0.85f, 1.0f)));
		TelemetryBox->AddChildToVerticalBox(TitleText);

		HoverTargetText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HoverTargetText"));
		HoverTargetText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		HoverTargetText->SetText(FText::FromString(TEXT("当前聚焦目标: 无")));
		TelemetryBox->AddChildToVerticalBox(HoverTargetText);

		PhaseText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PhaseText"));
		PhaseText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		PhaseText->SetText(FText::FromString(TEXT("当前阶段: 空闲待命 (Idle)")));
		TelemetryBox->AddChildToVerticalBox(PhaseText);

		ProgressText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProgressText"));
		ProgressText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		ProgressText->SetText(FText::FromString(TEXT("实时进度: 0.0%")));
		TelemetryBox->AddChildToVerticalBox(ProgressText);

		OccupantText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("OccupantText"));
		OccupantText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		OccupantText->SetText(FText::FromString(TEXT("当前占用者: 无")));
		TelemetryBox->AddChildToVerticalBox(OccupantText);

		OrderViolationText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("OrderViolationText"));
		OrderViolationText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		OrderViolationText->SetText(FText::FromString(TEXT("生命周期栈序: 正常 (进入先Overlap后Hover | 离开先Hover后Overlap)")));
		OrderViolationText->SetColorAndOpacity(FSlateColor(FLinearColor::Green));
		TelemetryBox->AddChildToVerticalBox(OrderViolationText);

		// 2. 屏幕底部中央：当前悬停目标【大白话操作指南与实时 QTE 刻度尺卡片】
		GuideCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GuideCardBorder"));
		GuideCardBorder->SetBrushColor(FLinearColor(0.01f, 0.06f, 0.12f, 0.92f));
		GuideCardBorder->SetPadding(FMargin(18.f, 12.f));

		UCanvasPanelSlot* GuideSlot = RootCanvas->AddChildToCanvas(GuideCardBorder);
		if (GuideSlot)
		{
			GuideSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
			GuideSlot->SetAlignment(FVector2D(0.5f, 1.0f));
			GuideSlot->SetPosition(FVector2D(0.0f, -20.0f));
			GuideSlot->SetSize(FVector2D(920.0f, 165.0f));
		}

		UVerticalBox* GuideBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("GuideBox"));
		GuideCardBorder->SetContent(GuideBox);

		GuideTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GuideTitleText"));
		GuideTitleText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(13));
		GuideTitleText->SetText(FText::FromString(TEXT("【实操指引卡】请走近任意彩色展台（按 [Tab] 可一键传送至 A~F 六大展区，按 [V] 切第一/第三人称）")));
		GuideTitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.1f, 0.95f, 0.85f)));
		GuideBox->AddChildToVerticalBox(GuideTitleText);

		GuideInstructionText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GuideInstructionText"));
		GuideInstructionText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		GuideInstructionText->SetText(FText::FromString(TEXT("▶ 怎么操作: 走近任意展台后，这里会用大白话分步骤告诉你该怎么按键（点按 / 按住 / 狂按 / 两段式校准）")));
		GuideInstructionText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.90f, 0.40f)));
		GuideBox->AddChildToVerticalBox(GuideInstructionText);

		GuideExpectedText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GuideExpectedText"));
		GuideExpectedText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		GuideExpectedText->SetText(FText::FromString(TEXT("▶ 预期结果: 走近任意展台后，这里会告诉你正确的画面表现与防作弊拦截结果")));
		GuideExpectedText->SetColorAndOpacity(FSlateColor(FLinearColor(0.65f, 0.95f, 1.0f)));
		GuideBox->AddChildToVerticalBox(GuideExpectedText);

		GuideLatestResultText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GuideLatestResultText"));
		GuideLatestResultText->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		GuideLatestResultText->SetText(FText::FromString(TEXT("▶ 实时刻度尺与状态: 等待走近展台...")));
		GuideLatestResultText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
		GuideBox->AddChildToVerticalBox(GuideLatestResultText);

		// 3. 右下角：实时交互事件审计日志流（预建 15 槽固定复用池，严禁运行期 ClearChildren + NewObject）
		UBorder* LogBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("LogBorder"));
		LogBorder->SetBrushColor(FLinearColor(0.02f, 0.02f, 0.05f, 0.78f));
		LogBorder->SetPadding(FMargin(10.f));

		UCanvasPanelSlot* LogSlot = RootCanvas->AddChildToCanvas(LogBorder);
		if (LogSlot)
		{
			LogSlot->SetAnchors(FAnchors(1.0f, 1.0f, 1.0f, 1.0f));
			LogSlot->SetAlignment(FVector2D(1.0f, 1.0f));
			LogSlot->SetPosition(FVector2D(-20.0f, -20.0f));
			LogSlot->SetSize(FVector2D(460.0f, 260.0f));
		}

		UVerticalBox* LogContainer = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LogContainer"));
		LogBorder->SetContent(LogContainer);

		UTextBlock* LogTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LogTitle"));
		LogTitle->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		LogTitle->SetText(FText::FromString(TEXT("--- 实时交互事件与服务端反作弊审计流 ---")));
		LogTitle->SetColorAndOpacity(FSlateColor(FLinearColor::Yellow));
		LogContainer->AddChildToVerticalBox(LogTitle);

		LogListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LogListBox"));
		LogContainer->AddChildToVerticalBox(LogListBox);

		LogEntryBlocks.Reset();
		LogEntryBlocks.Reserve(MaxLogEntries);
		const FSlateFontInfo EntryFont = FEI_LevelFontUtils::GetChineseSlateFont(9);
		for (int32 SlotIdx = 0; SlotIdx < MaxLogEntries; ++SlotIdx)
		{
			UTextBlock* EntryBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			if (EntryBlock)
			{
				EntryBlock->SetFont(EntryFont);
				EntryBlock->SetVisibility(ESlateVisibility::Collapsed);
				LogListBox->AddChildToVerticalBox(EntryBlock);
				LogEntryBlocks.Add(EntryBlock);
			}
		}

		RebuildLogDisplay();
	}

	return Super::RebuildWidget();
}

void UEI_LevelTelemetryHUDWidget::UpdateTelemetry(const FString& HoverTarget, int32 Phase, float Progress, const FString& Occupant)
{
	if (HoverTargetText) HoverTargetText->SetText(FText::FromString(FString::Printf(TEXT("当前聚焦目标: %s"), *HoverTarget)));
	if (PhaseText) PhaseText->SetText(FText::FromString(FString::Printf(TEXT("当前阶段: %s"), *FEI_LevelFontUtils::PhaseToDisplayString(static_cast<EEI_InteractionPhase>(Phase)))));
	if (ProgressText) ProgressText->SetText(FText::FromString(FString::Printf(TEXT("实时进度: %.1f%%"), Progress * 100.0f)));
	if (OccupantText) OccupantText->SetText(FText::FromString(FString::Printf(TEXT("当前占用者: %s"), *Occupant)));
}

void UEI_LevelTelemetryHUDWidget::UpdateActiveStationGuide(
	const FString& StationTitle,
	const FString& Instruction,
	const FString& ExpectedResult,
	const FString& LatestResult,
	bool bVerifiedPass)
{
	if (GuideTitleText)
	{
		const FString Badge = bVerifiedPass ? TEXT("[✓ 已测通]") : TEXT("[当前展台]");
		GuideTitleText->SetText(FText::FromString(FString::Printf(TEXT("%s %s"), *Badge, *StationTitle)));
		GuideTitleText->SetColorAndOpacity(FSlateColor(bVerifiedPass ? FLinearColor(0.2f, 1.0f, 0.4f) : FLinearColor(0.1f, 0.95f, 0.85f)));
	}
	if (GuideInstructionText)
	{
		GuideInstructionText->SetText(FText::FromString(FString::Printf(TEXT("▶ 怎么操作: %s"), *Instruction)));
	}
	if (GuideExpectedText)
	{
		GuideExpectedText->SetText(FText::FromString(FString::Printf(TEXT("▶ 预期结果: %s"), *ExpectedResult)));
	}
	if (GuideLatestResultText)
	{
		GuideLatestResultText->SetText(FText::FromString(FString::Printf(TEXT("▶ %s"), *LatestResult)));
	}
}

void UEI_LevelTelemetryHUDWidget::ClearActiveStationGuide()
{
	if (GuideTitleText)
	{
		GuideTitleText->SetText(FText::FromString(TEXT("【实操指引卡】请走近任意彩色展台（按 [Tab] 可一键传送至 A~F 六大展区，按 [V] 切第一/第三人称）")));
		GuideTitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.1f, 0.95f, 0.85f)));
	}
	if (GuideInstructionText)
	{
		GuideInstructionText->SetText(FText::FromString(TEXT("▶ 怎么操作: 走近任意展台后，这里会用大白话分步骤告诉你该怎么按键（点按 / 按住 / 狂按 / 两段式校准）")));
	}
	if (GuideExpectedText)
	{
		GuideExpectedText->SetText(FText::FromString(TEXT("▶ 预期结果: 走近任意展台后，这里会告诉你正确的画面表现与防作弊拦截结果")));
	}
	if (GuideLatestResultText)
	{
		GuideLatestResultText->SetText(FText::FromString(TEXT("▶ 实时刻度尺与状态: 等待走近展台...")));
	}
}

void UEI_LevelTelemetryHUDWidget::AddLogEntry(const FString& Category, const FString& Message)
{
	const FString Entry = FString::Printf(TEXT("[%s] %s"), *Category, *Message);
	RecentLogs.Add(Entry);
	if (RecentLogs.Num() > MaxLogEntries) RecentLogs.RemoveAt(0);

	RebuildLogDisplay();
}

void UEI_LevelTelemetryHUDWidget::ShowOrderViolationAlert(const FString& AlertMsg)
{
	if (!OrderViolationText) return;
	OrderViolationText->SetText(FText::FromString(FString::Printf(TEXT("时序违规: %s"), *AlertMsg)));
	OrderViolationText->SetColorAndOpacity(FSlateColor(FLinearColor::Red));
}

void UEI_LevelTelemetryHUDWidget::RebuildLogDisplay()
{
	if (LogEntryBlocks.IsEmpty()) return;

	const int32 NumLogs = RecentLogs.Num();
	for (int32 SlotIdx = 0; SlotIdx < LogEntryBlocks.Num(); ++SlotIdx)
	{
		UTextBlock* EntryBlock = LogEntryBlocks[SlotIdx];
		if (!IsValid(EntryBlock)) continue;

		const int32 LogIndex = NumLogs - 1 - SlotIdx;
		if (LogIndex >= 0)
		{
			const FString& LogLine = RecentLogs[LogIndex];
			EntryBlock->SetText(FText::FromString(LogLine));
			const bool bIsRejectOrFail = LogLine.Contains(TEXT("REJECTED")) || LogLine.Contains(TEXT("Fail")) || LogLine.Contains(TEXT("拒绝")) || LogLine.Contains(TEXT("失败"));
			EntryBlock->SetColorAndOpacity(FSlateColor(bIsRejectOrFail ? FLinearColor(1.0f, 0.45f, 0.45f) : FLinearColor(0.85f, 0.95f, 1.0f)));
			EntryBlock->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			EntryBlock->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
