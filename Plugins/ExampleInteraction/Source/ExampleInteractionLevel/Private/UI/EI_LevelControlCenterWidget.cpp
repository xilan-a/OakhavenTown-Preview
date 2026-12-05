// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/EI_LevelControlCenterWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Framework/EI_LevelCharacter.h"
#include "Framework/EI_LevelPlayerController.h"
#include "Utils/EI_LevelTags.h"
#include "Utils/EI_LevelFontUtils.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"

UEI_LevelControlCenterWidget::UEI_LevelControlCenterWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

void UEI_LevelControlCenterWidget::NativeConstruct()
{
	Super::NativeConstruct();
}

void UEI_LevelControlCenterWidget::NativeDestruct()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->SetInteractionPromptSuppressionSource(TEXT("ControlCenterUI"), false);
				for (const FName& Source : ActiveSuppressionSources)
				{
					Interactor->SetInteractionPromptSuppressionSource(Source, false);
				}
			}
		}
	}
	ActiveSuppressionSources.Empty();
	Super::NativeDestruct();
}

FReply UEI_LevelControlCenterWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey PressedKey = InKeyEvent.GetKey();
	if (PressedKey == EKeys::Tab || PressedKey == EKeys::Escape)
	{
		ClosePanel();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UEI_LevelControlCenterWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey PressedKey = InKeyEvent.GetKey();
	if (PressedKey == EKeys::Tab || PressedKey == EKeys::Escape)
	{
		ClosePanel();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

APlayerController* UEI_LevelControlCenterWidget::GetOwningPlayer() const
{
	if (APlayerController* PC = Super::GetOwningPlayer()) return PC;
	if (APlayerController* OuterPC = Cast<APlayerController>(GetOuter())) return OuterPC;
	return GetTypedOuter<APlayerController>();
}

UWorld* UEI_LevelControlCenterWidget::GetWorld() const
{
	if (APlayerController* PC = GetOwningPlayer()) if (UWorld* World = PC->GetWorld()) return World;
	if (AActor* OuterActor = GetTypedOuter<AActor>()) if (UWorld* W = OuterActor->GetWorld()) return W;
	if (UWorld* OuterWorld = GetTypedOuter<UWorld>()) return OuterWorld;
	return Super::GetWorld();
}

void UEI_LevelControlCenterWidget::ToggleVisibilityCustom()
{
	if (GetVisibility() == ESlateVisibility::Visible)
	{
		ClosePanel();
		return;
	}

	SetVisibility(ESlateVisibility::Visible);
	if (APlayerController* PC = GetOwningPlayer())
	{
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(InputMode);
		PC->bShowMouseCursor = true;

		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->SetInteractionPromptSuppressionSource(TEXT("ControlCenterUI"), true);
			}
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ClosePanel()
{
	SetVisibility(ESlateVisibility::Collapsed);
	if (APlayerController* PC = GetOwningPlayer())
	{
		FInputModeGameOnly InputMode;
		PC->SetInputMode(InputMode);
		PC->bShowMouseCursor = false;

		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->SetInteractionPromptSuppressionSource(TEXT("ControlCenterUI"), false);
			}
		}
	}
}

void UEI_LevelControlCenterWidget::TeleportTo(FVector TargetLocation)
{
	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_TeleportPlayer(TargetLocation, LevelPC->GetControlRotation());
	}
}

void UEI_LevelControlCenterWidget::TeleportToHub()   { TeleportTo(FVector(0.0f, 0.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneA() { TeleportTo(FVector(2000.0f, -1800.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneB() { TeleportTo(FVector(0.0f, -1800.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneC() { TeleportTo(FVector(0.0f, 1800.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneD() { TeleportTo(FVector(2000.0f, 1800.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneE() { TeleportTo(FVector(-2000.0f, 1800.0f, 100.0f)); ClosePanel(); }
void UEI_LevelControlCenterWidget::TeleportToZoneF() { TeleportTo(FVector(-2000.0f, -1800.0f, 100.0f)); ClosePanel(); }

void UEI_LevelControlCenterWidget::RequestInjectExploit(int32 ExploitIndex)
{
	AEI_LevelPlayerController* PC = Cast<AEI_LevelPlayerController>(GetOwningPlayer());
	if (!PC) return;
	PC->Server_InjectExploit(ExploitIndex);
}

void UEI_LevelControlCenterWidget::InjectOwnerMismatchExploit()     { RequestInjectExploit(1); }
void UEI_LevelControlCenterWidget::InjectDistanceExploit()          { RequestInjectExploit(2); }
void UEI_LevelControlCenterWidget::InjectLoSExploit()               { RequestInjectExploit(3); }
void UEI_LevelControlCenterWidget::InjectConeExploit()              { RequestInjectExploit(4); }
void UEI_LevelControlCenterWidget::InjectHoldNotInitiatedExploit()  { RequestInjectExploit(5); }
void UEI_LevelControlCenterWidget::InjectHoldDurationExploit()      { RequestInjectExploit(6); }
void UEI_LevelControlCenterWidget::InjectMashTimedExploit()         { RequestInjectExploit(7); }
void UEI_LevelControlCenterWidget::InjectCrossPlayerFailExploit()   { RequestInjectExploit(8); }

void UEI_LevelControlCenterWidget::ToggleTagOnPlayer(const FGameplayTag& InTag)
{
	if (!InTag.IsValid()) return;
	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_TogglePlayerTag(InTag);
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleClearanceAndToolTags()
{
	ToggleTagOnPlayer(EI_LevelTags::Ability_Clearance_Level3);
	ToggleTagOnPlayer(EI_LevelTags::State_Equipped_Tool);
}

void UEI_LevelControlCenterWidget::ToggleStunnedBlockTag()
{
	ToggleTagOnPlayer(EI_LevelTags::Status_Debuff_Stunned);
}

void UEI_LevelControlCenterWidget::CommandBotOccupyF1()
{
	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_CommandBotOccupyF1();
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::CommandBotDisconnectDestroy()
{
	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_CommandBotDisconnectDestroy();
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleDetectionMode()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(PC->GetPawn()))
		{
			Char->ToggleViewAndDetectionMode();
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleLineOfSightCheck()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->bCheckLineOfSight = !Interactor->bCheckLineOfSight;
				if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(PC))
				{
					LevelPC->Server_SyncInteractorPerception(Interactor->bCheckLineOfSight, static_cast<uint8>(Interactor->LineOfSightChannel.GetValue()));
				}
			}
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleLoSChannel()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				Interactor->LineOfSightChannel = (Interactor->LineOfSightChannel == ECC_Visibility) ? ECC_Camera : ECC_Visibility;
				if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(PC))
				{
					LevelPC->Server_SyncInteractorPerception(Interactor->bCheckLineOfSight, static_cast<uint8>(Interactor->LineOfSightChannel.GetValue()));
				}
			}
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleDebugTraces()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				bDebugTracesEnabled = !bDebugTracesEnabled;
				Interactor->SetShowDebugTraces(bDebugTracesEnabled);
			}
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleSuppressionSource(FName SourceName)
{
	if (SourceName.IsNone()) return;
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APawn* P = PC->GetPawn())
		{
			if (UEI_InteractorComponent* Interactor = P->FindComponentByClass<UEI_InteractorComponent>())
			{
				const bool bNowSuppressed = !ActiveSuppressionSources.Contains(SourceName);
				if (bNowSuppressed) ActiveSuppressionSources.Add(SourceName);
				else ActiveSuppressionSources.Remove(SourceName);
				Interactor->SetInteractionPromptSuppressionSource(SourceName, bNowSuppressed);
			}
		}
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::ToggleCutsceneSuppression()
{
	ToggleSuppressionSource(TEXT("Cutscene"));
}

void UEI_LevelControlCenterWidget::ResetAllWorldStates()
{
	if (AEI_LevelPlayerController* LevelPC = Cast<AEI_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_ResetAllWorldStates();
	}
	RefreshPanelStatus();
}

void UEI_LevelControlCenterWidget::RefreshPanelStatus()
{
	if (!StatusHeader) return;
	FString HoverName = TEXT("无");
	FString PhaseStr = TEXT("空闲");
	FString TagsStr = TEXT("无");
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AEI_LevelCharacter* Char = Cast<AEI_LevelCharacter>(PC->GetPawn()))
		{
			FGameplayTagContainer Owned;
			Char->GetOwnedGameplayTags(Owned);
			TagsStr = Owned.IsEmpty() ? TEXT("无") : Owned.ToStringSimple();
			if (UEI_InteractorComponent* Interactor = Char->InteractorComponent)
			{
				if (UEI_InteractableComponent* Hover = Interactor->GetHoveringInteractable())
				{
					HoverName = Hover->GetEffectiveDisplayText().ToString();
					PhaseStr = FEI_LevelFontUtils::PhaseToDisplayString(Hover->GetVisualPhase());
				}
			}
		}
	}
	StatusHeader->SetText(FText::FromString(FString::Printf(
		TEXT("=== EI 全功能控制中心 (按 Tab 随时开关) === [当前对准: %s | 阶段: %s | 玩家持有Tags: %s]"),
		*HoverName, *PhaseStr, *TagsStr)));
}

UButton* UEI_LevelControlCenterWidget::CreateSimpleButton(const FString& TextLabel)
{
	if (!WidgetTree) return nullptr;
	UButton* Btn = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	if (!Btn) return nullptr;

	UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	if (Label)
	{
		Label->SetText(FText::FromString(TextLabel));
		Label->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(10));
		Btn->AddChild(Label);
	}
	return Btn;
}

TSharedRef<SWidget> UEI_LevelControlCenterWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		UBorder* MainBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MainBorder"));
		MainBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.94f));
		MainBorder->SetPadding(FMargin(18.f));

		UCanvasPanelSlot* MainSlot = RootCanvas->AddChildToCanvas(MainBorder);
		if (MainSlot)
		{
			MainSlot->SetAnchors(FAnchors(0.04f, 0.05f, 0.96f, 0.95f));
			MainSlot->SetOffsets(FMargin(0.f));
		}

		UVerticalBox* MainLayout = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MainLayout"));
		MainBorder->SetContent(MainLayout);

		// 顶部标题栏
		UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderRow"));
		MainLayout->AddChildToVerticalBox(HeaderRow);

		StatusHeader = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusHeader"));
		StatusHeader->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(12));
		StatusHeader->SetText(FText::FromString(TEXT("=== EI 全功能控制中心 (按 Tab 随时开关) ===")));
		StatusHeader->SetColorAndOpacity(FSlateColor(FLinearColor(0.1f, 0.9f, 0.8f)));
		HeaderRow->AddChildToHorizontalBox(StatusHeader);

		UButton* CloseBtn = CreateSimpleButton(TEXT(" [ 关闭控制台返回游戏 (Tab) ] "));
		if (CloseBtn)
		{
			CloseBtn->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ClosePanel);
			HeaderRow->AddChildToHorizontalBox(CloseBtn);
		}

		// 四列主控面板
		UHorizontalBox* ColumnsBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ColumnsBox"));
		MainLayout->AddChildToVerticalBox(ColumnsBox);

		// 第 1 列：快速传送与重置
		UVerticalBox* Col1 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (UHorizontalBoxSlot* S1 = ColumnsBox->AddChildToHorizontalBox(Col1))
		{
			S1->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S1->SetPadding(FMargin(6.f));
		}
		UTextBlock* Col1Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Col1Title->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		Col1Title->SetText(FText::FromString(TEXT("【1. 六大展区一键传送 & 重置】")));
		Col1Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.4f, 0.85f, 1.0f)));
		Col1->AddChildToVerticalBox(Col1Title);

		if (UButton* B = CreateSimpleButton(TEXT("传送: 中央出生枢纽 (0, 0)")))               { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToHub); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone A 基础模式与五连冠跑道")))          { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneA); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone B QTE狂按/两段校准/慢动作")))       { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneB); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone C 六阶段流程与自动对齐")))          { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneC); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone D 视线遮挡/矮墙/扇形角度")))        { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneD); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone E 滚轮多动作/Tag门禁/纯接口")))     { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneE); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("传送: Zone F 假人抢占锁与反作弊攻防室")))      { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::TeleportToZoneF); Col1->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("[重置] 一键重置全场展台冷却与状态")))          { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ResetAllWorldStates); Col1->AddChildToVerticalBox(B); }

		// 第 2 列：感知与调试开关
		UVerticalBox* Col2 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (UHorizontalBoxSlot* S2 = ColumnsBox->AddChildToHorizontalBox(Col2))
		{
			S2->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S2->SetPadding(FMargin(6.f));
		}
		UTextBlock* Col2Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Col2Title->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		Col2Title->SetText(FText::FromString(TEXT("【2. 视角检测与调试线开关】")));
		Col2Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.4f, 1.0f, 0.6f)));
		Col2->AddChildToVerticalBox(Col2Title);

		if (UButton* B = CreateSimpleButton(TEXT("切换: 第一人称准星 / 第三人称朝向 (快捷键V)"))) { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleDetectionMode); Col2->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("切换: 开启/关闭 穿墙视线检测 (bCheckLoS)")))   { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleLineOfSightCheck); Col2->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("切换: 视线碰撞通道 (Visibility / Camera)")))   { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleLoSChannel); Col2->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("切换: 显示/隐藏 红色3D检测盒调试线")))         { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleDebugTraces); Col2->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("切换: 模拟播片时强制隐藏头顶提示框")))         { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleCutsceneSuppression); Col2->AddChildToVerticalBox(B); }

		// 第 3 列：角色 GameplayTags 与竞争假人控制
		UVerticalBox* Col3 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (UHorizontalBoxSlot* S3 = ColumnsBox->AddChildToHorizontalBox(Col3))
		{
			S3->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S3->SetPadding(FMargin(6.f));
		}
		UTextBlock* Col3Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Col3Title->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		Col3Title->SetText(FText::FromString(TEXT("【3. 玩家Tag发卡 & 假人遥控器】")));
		Col3Title->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.3f)));
		Col3->AddChildToVerticalBox(Col3Title);

		if (UButton* B = CreateSimpleButton(TEXT("给自己发/收: [3级权限卡+工具] (用于开E2金库)"))) { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleClearanceAndToolTags); Col3->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("给自己挂/解: [眩晕状态Tag] (挂上后禁开E2)")))   { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::ToggleStunnedBlockTag); Col3->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("遥控假人: 命令橙色假人占住 F1 主终端")))         { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::CommandBotOccupyF1); Col3->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("遥控假人: 踢掉假人模拟拔网线掉线 (自动解锁F1)"))) { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::CommandBotDisconnectDestroy); Col3->AddChildToVerticalBox(B); }

		// 第 4 列：8 项服务端反作弊漏洞注入
		UVerticalBox* Col4 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		if (UHorizontalBoxSlot* S4 = ColumnsBox->AddChildToHorizontalBox(Col4))
		{
			S4->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			S4->SetPadding(FMargin(6.f));
		}
		UTextBlock* Col4Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Col4Title->SetFont(FEI_LevelFontUtils::GetChineseSlateFont(11));
		Col4Title->SetText(FText::FromString(TEXT("【4. 模拟8种外挂攻击 (点按钮看右下角红字拦截)】")));
		Col4Title->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.4f, 0.45f)));
		Col4->AddChildToVerticalBox(Col4Title);

		if (UButton* B = CreateSimpleButton(TEXT("外挂1: 张冠李戴伪造组件归属 -> 拦截 Owner Mismatch")))   { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectOwnerMismatchExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂2: 35米外隔空取物 -> 拦截 Distance Failed")))       { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectDistanceExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂3: 隔着红墙穿墙交互 -> 拦截 LoS Blocked")))         { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectLoSExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂4: 站在金库背面偷开 -> 拦截 Cone Failed")))          { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectConeExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂5: 没按开始直接发完成包 -> 拦截 Hold Not Init")))    { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectHoldNotInitiatedExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂6: 0秒加速齿轮秒开长按 -> 拦截 Duration Failed")))   { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectHoldDurationExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂7: QTE未进区间伪造完美命中 -> 拦截 Window Failed"))) { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectMashTimedExploit); Col4->AddChildToVerticalBox(B); }
		if (UButton* B = CreateSimpleButton(TEXT("外挂8: 假人发失败包恶意打断你 -> 拦截 Occupied")))       { B->OnClicked.AddDynamic(this, &UEI_LevelControlCenterWidget::InjectCrossPlayerFailExploit); Col4->AddChildToVerticalBox(B); }
	}

	return Super::RebuildWidget();
}
