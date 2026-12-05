// Copyright @Xilan

#include "UI/HBT_TemplatePanelWidgetBase.h"

#include "Components/Button.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "MVVMSubsystem.h"
#include "GameFramework/Pawn.h"
#include "Actors/HBT_TemplateParcelActor.h"
#include "UI/HBT_TemplateCatalogViewModel.h"
#include "UI/HBT_TemplateEntryViewModel.h"
#include "UI/HBT_TemplateEntryWidgetBase.h"
#include "View/MVVMView.h"
#include "HomelandBuilderLog.h"

namespace
{
	// 必须与 WBP 的 MVVM ViewModel 名一致（见 WBP_HBT_TemplatePanel 的 ViewBindings 配置）。
	const FName TemplateCatalogViewModelName(TEXT("HBT_TemplateCatalogViewModel"));
	const FName TemplatePanelPromptSourceName(TEXT("TemplatePanel"));
}

void UHBT_TemplatePanelWidgetBase::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	// Focusable 必须在 widget 真正构造前确定，放到 NativeConstruct 太晚（Slate 已生成）。
	SetIsFocusable(true);

	if (CancelOrderButton)
	{
		CancelOrderButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleCancelOrderClicked);
	}
	if (RepairOrderButton)
	{
		RepairOrderButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleRepairOrderClicked);
	}
	if (CloseButton)
	{
		CloseButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleCloseClicked);
	}

	BindListViewHandlers();
}

void UHBT_TemplatePanelWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	// 防御性二次绑定：万一 NativeOnInitialized 时按钮还没就绪，或面板关闭后重开，这里对称重绑。
	if (CloseButton)
	{
		CloseButton->OnClicked.RemoveAll(this);
		CloseButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleCloseClicked);
	}
	if (CancelOrderButton)
	{
		CancelOrderButton->OnClicked.RemoveAll(this);
		CancelOrderButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleCancelOrderClicked);
	}
	if (RepairOrderButton)
	{
		RepairOrderButton->OnClicked.RemoveAll(this);
		RepairOrderButton->OnClicked.AddUniqueDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleRepairOrderClicked);
	}

	BindListViewHandlers();
	RefreshPanelWidgets();

	// 关键时序：widget 已完成 Slate 构造，TakeWidget() 现在返回稳定的 SWidget。
	// SetupInputContexts 在 InitializePanel 内调用时 widget 还没 AddToViewport，
	// SetWidgetToFocus 拿到的是未挂载的 SWidget → SetInputMode 不稳。
	// 此处再做一次确保 GameAndUI / 鼠标 / Focus 都生效。
	if (APlayerController* PC = CachedPC.Get())
	{
		FInputModeGameAndUI InputMode;
		InputMode.SetWidgetToFocus(TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
		PC->SetShowMouseCursor(true);
	}
}

void UHBT_TemplatePanelWidgetBase::NativeDestruct()
{
	// Widget 被销毁时（例如外部 RemoveFromParent / 关卡切换），无论用户是否点过 CloseButton，
	// 都必须把 IMC / 鼠标 / 输入模式恢复，否则会留下"看不见 UI 但角色无法操作"的死状态。
	DeinitializePanel();
	UnbindListViewHandlers();

	if (CancelOrderButton) CancelOrderButton->OnClicked.RemoveAll(this);
	if (RepairOrderButton) RepairOrderButton->OnClicked.RemoveAll(this);
	if (CloseButton) CloseButton->OnClicked.RemoveAll(this);

	Super::NativeDestruct();
}

FReply UHBT_TemplatePanelWidgetBase::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		HandleCloseClicked();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

void UHBT_TemplatePanelWidgetBase::InitializePanel(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel)
{
	DeinitializePanel();

	if (!IsValid(InPlayerController) || !IsValid(InParcel)) return;

	CachedPC = InPlayerController;
	SetupInputContexts(InPlayerController);
	SetInteractionPromptSuppressedForPanel(true);

	CatalogViewModel = NewObject<UHBT_TemplateCatalogViewModel>(this);
	CatalogViewModel->Initialize(InPlayerController, InParcel);
	CatalogRebuiltHandle = CatalogViewModel->OnCatalogRebuilt.AddUObject(this, &UHBT_TemplatePanelWidgetBase::HandleCatalogRebuilt);
	PanelStateChangedHandle = CatalogViewModel->OnPanelStateChanged.AddUObject(this, &UHBT_TemplatePanelWidgetBase::RefreshPanelWidgets);

	// 把手动创建的 ViewModel 推到 MVVM View 的 viewmodel slot，让 BP 端 ViewBindings 真正连上数据。
	// 必须在 ViewModel->Initialize 之后调用，确保 PlayerMoney / Entries 等字段已经填好；
	// 没启用 MVVM 的 BP 子类（仍走 K2_OnCatalogViewModelInitialized 手动连线）安全 no-op。
	if (UMVVMSubsystem* MVVMSub = GEngine ? GEngine->GetEngineSubsystem<UMVVMSubsystem>() : nullptr)
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
		{
			View->SetViewModel(TemplateCatalogViewModelName, CatalogViewModel);
		}
	}

	BindListViewHandlers();
	RefreshListView();
	RefreshPanelWidgets();

	K2_OnCatalogViewModelInitialized();
}

void UHBT_TemplatePanelWidgetBase::DeinitializePanel()
{
	RestoreInputContexts();

	if (CatalogViewModel)
	{
		if (CatalogRebuiltHandle.IsValid())
		{
			CatalogViewModel->OnCatalogRebuilt.Remove(CatalogRebuiltHandle);
		}
		if (PanelStateChangedHandle.IsValid())
		{
			CatalogViewModel->OnPanelStateChanged.Remove(PanelStateChangedHandle);
		}
	}
	CatalogRebuiltHandle.Reset();
	PanelStateChangedHandle.Reset();

	if (CatalogViewModel)
	{
		CatalogViewModel->Deinitialize();
		CatalogViewModel = nullptr;
	}

	if (TemplateListView) TemplateListView->ClearListItems();
	CachedPC.Reset();
}

void UHBT_TemplatePanelWidgetBase::RefreshPanelWidgets()
{
	if (!CatalogViewModel) return;

	if (ParcelTitleText)
	{
		const FText Title = CatalogViewModel->GetParcelDisplayName();
		ParcelTitleText->SetText(Title.IsEmpty() ? NSLOCTEXT("HomelandBuilder", "TemplatePanelDefaultTitle", "模板建造地皮") : Title);
	}

	if (MoneyText)
	{
		MoneyText->SetText(FText::Format(
			NSLOCTEXT("HomelandBuilder", "TemplatePanelMoneyFmt", "金币: {0}"),
			FText::AsNumber(CatalogViewModel->GetPlayerMoney())));
	}

	if (DaysText)
	{
		if (CatalogViewModel->HasActiveOrder())
		{
			DaysText->SetText(FText::Format(
				NSLOCTEXT("HomelandBuilder", "TemplatePanelDaysFmt", "{0} ({1})"),
				CatalogViewModel->GetOrderStateDisplayName(),
				CatalogViewModel->GetCurrentOrderProgressText()));
		}
		else
		{
			DaysText->SetText(CatalogViewModel->GetOrderStateDisplayName());
		}
	}

	if (StatusText)
	{
		const FText LastMsg = CatalogViewModel->GetLastResultMessage();
		if (!LastMsg.IsEmpty())
		{
			StatusText->SetText(LastMsg);
		}
		else if (CatalogViewModel->GetCurrentOrderState() == EHBT_OrderState::RepairNeeded)
		{
			StatusText->SetText(NSLOCTEXT("HomelandBuilder", "TemplatePanelRepairHint", "交付资产加载异常：可点击 [Repair Order] 应急修复，或取消订单退回定金。"));
		}
		else if (CatalogViewModel->HasActiveOrder())
		{
			StatusText->SetText(FText::Format(
				NSLOCTEXT("HomelandBuilder", "TemplatePanelActiveHintFmt", "当前订单: {0} | {1}"),
				CatalogViewModel->GetCurrentOrderDisplayName(),
				CatalogViewModel->GetCurrentOrderRefundText()));
		}
		else
		{
			StatusText->SetText(NSLOCTEXT("HomelandBuilder", "TemplatePanelIdleHint", "点击下方建筑卡片即可下单施工。"));
		}
	}

	if (CancelOrderButton)
	{
		CancelOrderButton->SetVisibility(CatalogViewModel->GetCancelButtonVisibility());
	}
	if (RepairOrderButton)
	{
		RepairOrderButton->SetVisibility(CatalogViewModel->GetRepairButtonVisibility());
	}
}

void UHBT_TemplatePanelWidgetBase::RefreshListView()
{
	if (!TemplateListView || !CatalogViewModel)
	{
		return;
	}

	TArray<UObject*> ListItems;
	for (UHBT_TemplateEntryViewModel* Entry : CatalogViewModel->GetEntries())
	{
		if (Entry)
		{
			ListItems.Add(Entry);
		}
	}
	TemplateListView->SetListItems(ListItems);
}

void UHBT_TemplatePanelWidgetBase::HandleCatalogRebuilt()
{
	RefreshListView();
}

void UHBT_TemplatePanelWidgetBase::BindListViewHandlers()
{
	if (bListViewBound || !TemplateListView)
	{
		return;
	}

	TemplateListView->OnEntryWidgetGenerated().AddUObject(this, &UHBT_TemplatePanelWidgetBase::HandleEntryGenerated);
	TemplateListView->OnEntryWidgetReleased().AddUObject(this, &UHBT_TemplatePanelWidgetBase::HandleEntryReleased);
	bListViewBound = true;
}

void UHBT_TemplatePanelWidgetBase::UnbindListViewHandlers()
{
	if (!bListViewBound || !TemplateListView)
	{
		bListViewBound = false;
		return;
	}

	TemplateListView->OnEntryWidgetGenerated().RemoveAll(this);
	TemplateListView->OnEntryWidgetReleased().RemoveAll(this);
	bListViewBound = false;
}

void UHBT_TemplatePanelWidgetBase::HandleEntryGenerated(UUserWidget& Widget)
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_Panel: HandleEntryGenerated widget=%s"), *Widget.GetName());
	if (UHBT_TemplateEntryWidgetBase* Entry = Cast<UHBT_TemplateEntryWidgetBase>(&Widget))
	{
		if (!Entry->OnEntrySelected.IsAlreadyBound(this, &UHBT_TemplatePanelWidgetBase::HandleEntrySelected))
		{
			Entry->OnEntrySelected.AddDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleEntrySelected);
		}
	}
}

void UHBT_TemplatePanelWidgetBase::HandleEntryReleased(UUserWidget& Widget)
{
	if (UHBT_TemplateEntryWidgetBase* Entry = Cast<UHBT_TemplateEntryWidgetBase>(&Widget))
	{
		Entry->OnEntrySelected.RemoveDynamic(this, &UHBT_TemplatePanelWidgetBase::HandleEntrySelected);
	}
}

void UHBT_TemplatePanelWidgetBase::HandleEntrySelected(UHBT_TemplateEntryViewModel* Entry)
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_Panel: HandleEntrySelected entry=%s vm=%s"), *GetNameSafe(Entry), *GetNameSafe(CatalogViewModel));
	if (!CatalogViewModel) return;
	CatalogViewModel->RequestPlaceOrder(Entry);
}

void UHBT_TemplatePanelWidgetBase::HandleCancelOrderClicked()
{
	if (!CatalogViewModel) return;
	CatalogViewModel->RequestCancelOrder();
}

void UHBT_TemplatePanelWidgetBase::HandleRepairOrderClicked()
{
	if (!CatalogViewModel) return;
	CatalogViewModel->RequestRepairOrder();
}

void UHBT_TemplatePanelWidgetBase::HandleCloseClicked()
{
	UE_LOG(LogHomelandBuilder, Verbose, TEXT("HBT_TemplatePanel: HandleCloseClicked invoked."));
	// 先恢复 IMC / 鼠标 / InputMode，再销毁 widget；否则 RemoveFromParent 后 CachedPC 丢掉就没机会回收了。
	DeinitializePanel();
	RemoveFromParent();
}

void UHBT_TemplatePanelWidgetBase::SetupInputContexts(APlayerController* PC)
{
	if (!IsValid(PC) || bInputContextsApplied) return;

	bSavedShowMouseCursor = PC->bShowMouseCursor;
	bRemovedGameplayIMC = false;
	bAddedPanelIMC = false;

	if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		if (UInputMappingContext* GameplayIMC = GameplayMappingContext.LoadSynchronous())
		{
			if (InputSubsystem->HasMappingContext(GameplayIMC))
			{
				InputSubsystem->RemoveMappingContext(GameplayIMC);
				bRemovedGameplayIMC = true;
			}
		}

		if (UInputMappingContext* PanelIMC = PanelMappingContext.LoadSynchronous())
		{
			// 高优先级覆盖其它上下文（IMC_UI 已经包含 IA_BuildMode → N，所以面板可以不配 PanelMappingContext）
			InputSubsystem->AddMappingContext(PanelIMC, 100);
			bAddedPanelIMC = true;
		}
	}

	// 把 ClosePanelAction（默认 IA_BuildMode）的 Started 事件绑到 PC->InputComponent 上。
	// IA_BuildMode 在 IMC_UI 中映射到 N 键，UI 期间 IMC_UI 仍激活，因此这条绑定能正常触发。
	if (UInputAction* CloseAction = ClosePanelAction.LoadSynchronous())
	{
		if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PC->InputComponent))
		{
			CloseActionBindingHandle = EnhancedInputComponent->BindAction(CloseAction, ETriggerEvent::Started, this, &UHBT_TemplatePanelWidgetBase::HandleCloseClicked).GetHandle();
			BoundEnhancedInputComponent = EnhancedInputComponent;
		}
	}

	// 屏蔽角色移动 / 视角输入（覆盖任何 Gameplay IMC——IMC_Default、IMC_MouseLook 等也会被屏蔽，
	// 仅 RemoveMappingContext(IMC_Gameplay) 不够，因为 PC 上还有其它 Gameplay 类 IMC）。
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);

	// 第一次 SetInputMode：widget 还没 AddToViewport，TakeWidget() 可能不稳定。
	// NativeConstruct 时会再做一次（widget 真正构造后）。这里先把鼠标显示出来。
	FInputModeGameAndUI InputMode;
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(InputMode);
	PC->SetShowMouseCursor(true);

	bInputContextsApplied = true;
}

void UHBT_TemplatePanelWidgetBase::RestoreInputContexts()
{
	if (bInteractionPromptSuppressed)
	{
		SetInteractionPromptSuppressedForPanel(false);
	}

	APlayerController* PC = CachedPC.Get();
	if (!bInputContextsApplied)
	{
		CloseActionBindingHandle = 0;
		BoundEnhancedInputComponent.Reset();
		return;
	}

	if (IsValid(PC))
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);

		bool bKeepUIInputMode = bSavedShowMouseCursor;
		if (!bKeepUIInputMode)
		{
			if (const ULocalPlayer* LP = PC->GetLocalPlayer())
			{
				if (const UHB_BuildModeSubsystem* BuildSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
				{
					bKeepUIInputMode = BuildSub->IsBuildSessionActive();
				}
			}
		}

		if (bKeepUIInputMode)
		{
			FInputModeGameAndUI InputMode;
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			InputMode.SetHideCursorDuringCapture(false);
			PC->SetInputMode(InputMode);
			PC->SetShowMouseCursor(true);
		}
		else
		{
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
			PC->SetShowMouseCursor(false);
		}

		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			if (bAddedPanelIMC)
			{
				if (UInputMappingContext* PanelIMC = PanelMappingContext.LoadSynchronous())
				{
					InputSubsystem->RemoveMappingContext(PanelIMC);
				}
			}

			if (bRemovedGameplayIMC)
			{
				if (UInputMappingContext* GameplayIMC = GameplayMappingContext.LoadSynchronous())
				{
					InputSubsystem->AddMappingContext(GameplayIMC, 0);
				}
			}
		}
	}

	if (CloseActionBindingHandle != 0)
	{
		UEnhancedInputComponent* EnhancedInputComponent = BoundEnhancedInputComponent.Get();
		if (!EnhancedInputComponent && IsValid(PC))
		{
			EnhancedInputComponent = Cast<UEnhancedInputComponent>(PC->InputComponent);
		}
		if (IsValid(EnhancedInputComponent))
		{
			EnhancedInputComponent->RemoveBindingByHandle(CloseActionBindingHandle);
		}
		CloseActionBindingHandle = 0;
	}
	BoundEnhancedInputComponent.Reset();

	bAddedPanelIMC = false;
	bRemovedGameplayIMC = false;
	bSavedShowMouseCursor = false;
	bInputContextsApplied = false;
}

void UHBT_TemplatePanelWidgetBase::SetInteractionPromptSuppressedForPanel(bool bSuppressed)
{
	APlayerController* PC = CachedPC.Get();
	if (!IsValid(PC) || !PC->IsLocalController())
	{
		if (!bSuppressed) bInteractionPromptSuppressed = false;
		return;
	}

	if (TSharedPtr<IHB_InteractionAdapter> Adapter = FHB_BridgeRegistry::GetInteractionAdapter(PC))
	{
		Adapter->SetPromptSuppression(PC, TemplatePanelPromptSourceName, bSuppressed);
	}
	bInteractionPromptSuppressed = bSuppressed;
}
