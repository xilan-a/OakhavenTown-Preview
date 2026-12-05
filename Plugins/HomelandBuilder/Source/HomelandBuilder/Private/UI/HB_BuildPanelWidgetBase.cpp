// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/HB_BuildPanelWidgetBase.h"

#include "Components/Button.h"
#include "Components/ListView.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Styling/SlateColor.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Types/HB_InfoMessageTags.h"
#include "UI/HB_AssetCatalogEntryViewModel.h"
#include "UI/HB_AssetCatalogEntryWidgetBase.h"
#include "UI/HB_BuildModeViewModel.h"

UHB_BuildModeViewModel* UHB_BuildPanelWidgetBase::GetOrCreateViewModel()
{
	if (!ViewModel)
	{
		ViewModel = NewObject<UHB_BuildModeViewModel>(this);
		BindViewModelDelegates();
		K2_OnViewModelSet();
	}
	return ViewModel;
}

void UHB_BuildPanelWidgetBase::SetViewModel(UHB_BuildModeViewModel* InViewModel)
{
	if (ViewModel == InViewModel) return;

	UnbindViewModelDelegates();
	ViewModel = InViewModel;
	BindViewModelDelegates();
	ResetCachedPanelTrackers();
	SyncListViewFromViewModel();
	K2_OnViewModelSet();
}

void UHB_BuildPanelWidgetBase::BindViewModelDelegates()
{
	if (!ViewModel) return;

	if (!CatalogRebuiltHandle.IsValid())
	{
		CatalogRebuiltHandle = ViewModel->OnAssetCatalogRebuilt.AddUObject(
			this, &UHB_BuildPanelWidgetBase::HandleAssetCatalogRebuilt);
	}
	if (!SessionModeChangedHandle.IsValid())
	{
		SessionModeChangedHandle = ViewModel->OnSessionModeChanged.AddUObject(
			this, &UHB_BuildPanelWidgetBase::HandleSessionModeChanged);
	}
}

void UHB_BuildPanelWidgetBase::UnbindViewModelDelegates()
{
	if (ViewModel)
	{
		if (CatalogRebuiltHandle.IsValid())
		{
			ViewModel->OnAssetCatalogRebuilt.Remove(CatalogRebuiltHandle);
		}
		if (SessionModeChangedHandle.IsValid())
		{
			ViewModel->OnSessionModeChanged.Remove(SessionModeChangedHandle);
		}
		ViewModel->OnSessionModeChanged.RemoveAll(this);
	}
	CatalogRebuiltHandle.Reset();
	SessionModeChangedHandle.Reset();
}

void UHB_BuildPanelWidgetBase::ResetCachedPanelTrackers()
{
	CachedBudgetRemaining = INDEX_NONE;
	CachedBudgetTotal = INDEX_NONE;
	CachedPlacedCount = INDEX_NONE;
	CachedBudgetPercent = -1.0f;
	bCachedCanUndo = false;
	bCachedCanRedo = false;
	bCachedButtonStatesInitialized = false;
	CachedActiveAssetName = FText::GetEmpty();
	CachedSessionModeText = FText::GetEmpty();
}

bool UHB_BuildPanelWidgetBase::BindToLocalPlayerSubsystem()
{
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!LocalPlayer) return false;

	UHB_BuildModeSubsystem* Subsystem = LocalPlayer->GetSubsystem<UHB_BuildModeSubsystem>();
	if (!Subsystem) return false;

	ResetCachedPanelTrackers();

	UHB_BuildModeViewModel* TargetViewModel = GetOrCreateViewModel();
	TargetViewModel->Initialize(Subsystem);

	Subsystem->OnInfoMessageRequested.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleInfoMessageRequested);

	// 监听 ViewModel 的 catalog 重建与模式变化事件，把条目刷到 ListView 上。
	BindViewModelDelegates();

	// 自动从 PC 解析建造背包 + 推送 owned-only catalog（替代 BP 端硬编码 PushAssetCatalog）。
	if (APlayerController* PC = LocalPlayer->GetPlayerController(GetWorld()))
	{
		TargetViewModel->BindBuildingInventory(PC);
	}
	else
	{
		TargetViewModel->PopulateCatalogFromAssetRegistry();
	}
	SyncListViewFromViewModel();

	// 一旦绑定了 Subsystem，就刷新一次操作按钮下方的键位提示文本（必须在 IMC 已经压入之后才有意义）。
	RefreshKeyHints();

	TargetViewModel->RefreshState();
	SyncPanelControlsFromViewModel(0.0f);

	return true;
}

void UHB_BuildPanelWidgetBase::SyncListViewFromViewModel()
{
	if (!AssetListView || !ViewModel) return;

	AssetListView->ClearListItems();

	TArray<UObject*> ListObjects;
	ListObjects.Reserve(ViewModel->GetAssetCatalogEntries().Num());
	for (UHB_AssetCatalogEntryViewModel* Entry : ViewModel->GetAssetCatalogEntries())
	{
		ListObjects.Add(Entry);
	}
	AssetListView->SetListItems(ListObjects);
}

void UHB_BuildPanelWidgetBase::HandleAssetCatalogRebuilt()
{
	SyncListViewFromViewModel();
}

void UHB_BuildPanelWidgetBase::PushAssetCatalog(const TArray<UBuildingAssetDefinition*>& Assets)
{
	UHB_BuildModeViewModel* TargetViewModel = GetOrCreateViewModel();
	BindViewModelDelegates();
	TargetViewModel->SetAssetCatalog(Assets);
}

void UHB_BuildPanelWidgetBase::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	GetOrCreateViewModel();

	BindButtonHandlers();
	BindListViewHandlers();
}

void UHB_BuildPanelWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	BindButtonHandlers();
	BindListViewHandlers();
	BindViewModelDelegates();
	BindToLocalPlayerSubsystem();
}

void UHB_BuildPanelWidgetBase::NativeDestruct()
{
	UnbindListViewHandlers();
	UnbindButtonHandlers();
	UnbindViewModelDelegates();

	if (ViewModel)
	{
		ViewModel->Deinitialize();
	}

	if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* Subsystem = LocalPlayer->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			Subsystem->OnInfoMessageRequested.RemoveAll(this);
		}
	}

	Super::NativeDestruct();
}

void UHB_BuildPanelWidgetBase::BindButtonHandlers()
{
	if (bButtonsBound) return;

	if (DemolishButton)
	{
		DemolishButton->OnClicked.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleDemolishClicked);
	}
	if (CloseSessionButton)
	{
		CloseSessionButton->OnClicked.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleCloseSessionClicked);
	}
	if (UndoButton)
	{
		UndoButton->OnClicked.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleUndoClicked);
	}
	if (RedoButton)
	{
		RedoButton->OnClicked.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleRedoClicked);
	}
	if (RotateCWButton)
	{
		RotateCWButton->OnClicked.AddUniqueDynamic(this, &UHB_BuildPanelWidgetBase::HandleRotateCWClicked);
	}

	bButtonsBound = true;
}

void UHB_BuildPanelWidgetBase::UnbindButtonHandlers()
{
	if (!bButtonsBound) return;

	if (DemolishButton)
	{
		DemolishButton->OnClicked.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleDemolishClicked);
	}
	if (CloseSessionButton)
	{
		CloseSessionButton->OnClicked.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleCloseSessionClicked);
	}
	if (UndoButton)
	{
		UndoButton->OnClicked.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleUndoClicked);
	}
	if (RedoButton)
	{
		RedoButton->OnClicked.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleRedoClicked);
	}
	if (RotateCWButton)
	{
		RotateCWButton->OnClicked.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleRotateCWClicked);
	}

	bButtonsBound = false;
}

void UHB_BuildPanelWidgetBase::BindListViewHandlers()
{
	if (bListViewBound || !AssetListView) return;

	AssetListView->OnEntryWidgetGenerated().AddUObject(this, &UHB_BuildPanelWidgetBase::HandleEntryGenerated);
	AssetListView->OnEntryWidgetReleased().AddUObject(this, &UHB_BuildPanelWidgetBase::HandleEntryReleased);

	bListViewBound = true;
}

void UHB_BuildPanelWidgetBase::UnbindListViewHandlers()
{
	if (!bListViewBound || !AssetListView)
	{
		bListViewBound = false;
		return;
	}

	AssetListView->OnEntryWidgetGenerated().RemoveAll(this);
	AssetListView->OnEntryWidgetReleased().RemoveAll(this);

	bListViewBound = false;
}

void UHB_BuildPanelWidgetBase::HandleEntryGenerated(UUserWidget& Widget)
{
	if (UHB_AssetCatalogEntryWidgetBase* Entry = Cast<UHB_AssetCatalogEntryWidgetBase>(&Widget))
	{
		if (!Entry->OnEntrySelected.IsAlreadyBound(this, &UHB_BuildPanelWidgetBase::HandleEntrySelected))
		{
			Entry->OnEntrySelected.AddDynamic(this, &UHB_BuildPanelWidgetBase::HandleEntrySelected);
		}
		Entry->RefreshFromViewModel();
	}
}

void UHB_BuildPanelWidgetBase::HandleEntryReleased(UUserWidget& Widget)
{
	if (UHB_AssetCatalogEntryWidgetBase* Entry = Cast<UHB_AssetCatalogEntryWidgetBase>(&Widget))
	{
		Entry->OnEntrySelected.RemoveDynamic(this, &UHB_BuildPanelWidgetBase::HandleEntrySelected);
	}
}

void UHB_BuildPanelWidgetBase::HandleDemolishClicked()
{
	if (!ViewModel) return;
	ViewModel->RequestToggleDemolish();
}

void UHB_BuildPanelWidgetBase::HandleCloseSessionClicked()
{
	if (!ViewModel) return;
	ViewModel->RequestExitBuildSession();
}

void UHB_BuildPanelWidgetBase::HandleUndoClicked()
{
	if (!ViewModel) return;
	ViewModel->RequestUndo();
}

void UHB_BuildPanelWidgetBase::HandleRedoClicked()
{
	if (!ViewModel) return;
	ViewModel->RequestRedo();
}

void UHB_BuildPanelWidgetBase::HandleRotateCWClicked()
{
	if (!ViewModel) return;
	ViewModel->RequestRotateClockwise();
}

void UHB_BuildPanelWidgetBase::ApplyKeyHintText(UTextBlock* Hint, APlayerController* PC, const UInputAction* Action)
{
	if (!Hint) return;
	const FText Display = UHB_BuildModeSubsystem::QueryActionFirstKeyDisplayName(PC, Action);
	Hint->SetText(Display);
}

void UHB_BuildPanelWidgetBase::ApplyKeyHintTextWithLabel(UTextBlock* Hint, APlayerController* PC, const UInputAction* Action, const FText& Label)
{
	if (!Hint) return;
	const FText KeyName = UHB_BuildModeSubsystem::QueryActionKeysDisplayName(PC, Action);
	if (KeyName.IsEmpty())
	{
		// 键未绑定时仅显示标签，避免出现 "移动相机: " 的尴尬尾巴。
		Hint->SetText(Label);
		return;
	}
	Hint->SetText(FText::Format(NSLOCTEXT("HB_BuildPanel", "KeyHintLabeledFormat", "{0}: {1}"), Label, KeyName));
}

void UHB_BuildPanelWidgetBase::HandleSessionModeChanged(const FText& NewModeText)
{
	if (!SessionModeText) return;
	SessionModeText->SetText(NewModeText);
}

void UHB_BuildPanelWidgetBase::RefreshKeyHints()
{
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	APlayerController* PC = LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
	if (!PC) return;

	UHB_BuildModeSubsystem* Subsystem = LocalPlayer->GetSubsystem<UHB_BuildModeSubsystem>();
	if (!Subsystem) return;

	// 操作按钮下的精简键名提示。
	ApplyKeyHintText(DemolishKeyHint,     PC, Subsystem->GetDemolishInputAction());
	ApplyKeyHintText(UndoKeyHint,         PC, Subsystem->GetUndoInputAction());
	ApplyKeyHintText(RedoKeyHint,         PC, Subsystem->GetRedoInputAction());
	ApplyKeyHintText(RotateCWKeyHint,     PC, Subsystem->GetRotatePreviewInputAction());
	ApplyKeyHintText(CloseSessionKeyHint, PC, Subsystem->GetExitBuildSessionInputAction());

	// 顶部右侧「相机/会话操作」纯键位提示（带中文标签 + 当前绑定键）。
	ApplyKeyHintTextWithLabel(MoveCameraKeyHint, PC, Subsystem->GetMoveCameraInputAction(),
		NSLOCTEXT("HB_BuildPanel", "MoveCameraLabel", "移动相机"));
	ApplyKeyHintTextWithLabel(RotateCameraCWKeyHint, PC, Subsystem->GetRotateCameraCWInputAction(),
		NSLOCTEXT("HB_BuildPanel", "RotateCameraCWLabel", "顺时针旋转"));
	ApplyKeyHintTextWithLabel(RotateCameraCCWKeyHint, PC, Subsystem->GetRotateCameraCCWInputAction(),
		NSLOCTEXT("HB_BuildPanel", "RotateCameraCCWLabel", "逆时针旋转"));
	ApplyKeyHintTextWithLabel(BeginDragRotateCameraKeyHint, PC, Subsystem->GetBeginDragRotateCameraInputAction(),
		NSLOCTEXT("HB_BuildPanel", "BeginDragRotateCameraLabel", "拖拽旋转"));
	ApplyKeyHintTextWithLabel(ZoomCameraKeyHint, PC, Subsystem->GetZoomCameraInputAction(),
		NSLOCTEXT("HB_BuildPanel", "ZoomCameraLabel", "缩放相机"));
	ApplyKeyHintTextWithLabel(ConfirmBuildKeyHint, PC, Subsystem->GetConfirmBuildInputAction(),
		NSLOCTEXT("HB_BuildPanel", "ConfirmBuildLabel", "建造"));
	ApplyKeyHintTextWithLabel(CancelBuildKeyHint, PC, Subsystem->GetCancelBuildInputAction(),
		NSLOCTEXT("HB_BuildPanel", "CancelBuildLabel", "取消"));
	ApplyKeyHintTextWithLabel(ExitBuildSessionKeyHint, PC, Subsystem->GetExitBuildSessionInputAction(),
		NSLOCTEXT("HB_BuildPanel", "ExitBuildSessionLabel", "退出建造"));
}

void UHB_BuildPanelWidgetBase::HandleEntrySelected(UHB_AssetCatalogEntryViewModel* Entry)
{
	if (ViewModel)
	{
		ViewModel->RequestSelectAsset(Entry);
	}

	K2_OnCatalogEntrySelected(Entry);
}

void UHB_BuildPanelWidgetBase::HandleInfoMessageRequested(FGameplayTag MessageTag)
{
	if (MessageTag == HB_InfoMessageTags::Build_Success_Placed)
	{
		SuccessFeedbackTimer = 2.0f;
	}
}

void UHB_BuildPanelWidgetBase::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!ViewModel) return;

	// ViewModel 自身通过 FTickableGameObject 每帧同步一次状态，此处不再重复调用 RefreshState()，避免 2x/帧刷新与冗余开销。
	SyncPanelControlsFromViewModel(InDeltaTime);
}

void UHB_BuildPanelWidgetBase::SyncPanelControlsFromViewModel(float InDeltaTime)
{
	if (!ViewModel) return;

	const FText VariantStatus = ViewModel->GetVariantStatusText();

	// 1. 同步当前选中建筑名称（若当前选中或悬停建筑支持多变体，附带实时变体名与 [V] 键提示）
	if (ActiveAssetText)
	{
		const FText BaseActiveName = ViewModel->GetActiveAssetDisplayName();
		FText HeaderText = BaseActiveName;
		if (!BaseActiveName.IsEmpty() && !VariantStatus.IsEmpty())
		{
			HeaderText = FText::Format(
				NSLOCTEXT("HB_BuildPanel", "ActiveAssetWithVariantFmt", "{0}  ·  {1}"),
				BaseActiveName,
				VariantStatus);
		}
		else if (BaseActiveName.IsEmpty() && !VariantStatus.IsEmpty())
		{
			HeaderText = VariantStatus;
		}

		if (!HeaderText.EqualTo(CachedActiveAssetName))
		{
			CachedActiveAssetName = HeaderText;
			ActiveAssetText->SetText(HeaderText);
		}
	}

	// 2. 同步建造成功 / 失败原因 / 变体切换提示文本
	if (FailureMessageText)
	{
		const FText FailMsg = !ViewModel->CanPlace() ? ViewModel->GetFailureMessage() : FText::GetEmpty();
		if (SuccessFeedbackTimer > 0.0f)
		{
			SuccessFeedbackTimer = FMath::Max(0.0f, SuccessFeedbackTimer - InDeltaTime);
			FailureMessageText->SetText(NSLOCTEXT("HB_BuildPanel", "BuildSuccessText", "✓ 建造成功！"));
			FailureMessageText->SetColorAndOpacity(FSlateColor(FLinearColor(0.2f, 1.0f, 0.3f, 1.0f)));
			FailureMessageText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else if (!FailMsg.IsEmpty())
		{
			FailureMessageText->SetText(FailMsg);
			FailureMessageText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.25f, 0.25f, 1.0f)));
			FailureMessageText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else if (!VariantStatus.IsEmpty())
		{
			FailureMessageText->SetText(VariantStatus);
			FailureMessageText->SetColorAndOpacity(FSlateColor(FLinearColor(0.45f, 0.88f, 1.0f, 1.0f)));
			FailureMessageText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			FailureMessageText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// 3. 同步地皮动态容量文本与进度条（跟踪 Remaining / Total / PlacedCount 实时刷新）
	const int32 Remaining = ViewModel->GetBudgetRemaining();
	const int32 Total = ViewModel->GetBudgetTotal();
	const int32 PlacedCount = ViewModel->GetPlacedObjectCount();
	const bool bCapacityChanged = (Remaining != CachedBudgetRemaining)
		|| (Total != CachedBudgetTotal)
		|| (PlacedCount != CachedPlacedCount);

	if (bCapacityChanged)
	{
		CachedBudgetRemaining = Remaining;
		CachedBudgetTotal = Total;
		CachedPlacedCount = PlacedCount;

		if (Total > 0)
		{
			const int32 Used = FMath::Clamp(Total - Remaining, 0, Total);
			if (BudgetText)
			{
				BudgetText->SetText(FText::Format(
					NSLOCTEXT("HB_BuildPanel", "CapacityLimitedFmt", "容量: {0} / {1} (剩余 {2} | 已放置 {3} 件)"),
					FText::AsNumber(Used, &FNumberFormattingOptions::DefaultNoGrouping()),
					FText::AsNumber(Total, &FNumberFormattingOptions::DefaultNoGrouping()),
					FText::AsNumber(FMath::Max(0, Remaining), &FNumberFormattingOptions::DefaultNoGrouping()),
					FText::AsNumber(PlacedCount, &FNumberFormattingOptions::DefaultNoGrouping())));
			}
			if (BudgetBar)
			{
				const float UsedPercent = FMath::Clamp(static_cast<float>(Used) / static_cast<float>(Total), 0.0f, 1.0f);
				CachedBudgetPercent = UsedPercent;
				BudgetBar->SetPercent(UsedPercent);
			}
		}
		else
		{
			if (BudgetText)
			{
				BudgetText->SetText(FText::Format(
					NSLOCTEXT("HB_BuildPanel", "CapacityUnlimitedFmt", "容量: 无上限 (已放置 {0} 件)"),
					FText::AsNumber(PlacedCount, &FNumberFormattingOptions::DefaultNoGrouping())));
			}
			if (BudgetBar)
			{
				CachedBudgetPercent = 0.0f;
				BudgetBar->SetPercent(0.0f);
			}
		}
	}
	else if (BudgetBar)
	{
		const float Percent = Total > 0 ? ViewModel->GetBudgetPercent() : 0.0f;
		if (!FMath::IsNearlyEqual(Percent, CachedBudgetPercent, 0.001f))
		{
			CachedBudgetPercent = Percent;
			BudgetBar->SetPercent(Percent);
		}
	}

	// 4. 同步撤销/重做与拆除按钮可用性
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(this);
	const bool bCanUndo = ViewModel->CanUndo() && ActiveConfig.BuildEditing.bEnableUndoRedo;
	const bool bCanRedo = ViewModel->CanRedo() && ActiveConfig.BuildEditing.bEnableUndoRedo;
	if (UndoButton && (!bCachedButtonStatesInitialized || bCanUndo != bCachedCanUndo))
	{
		bCachedCanUndo = bCanUndo;
		UndoButton->SetIsEnabled(bCanUndo);
	}
	if (RedoButton && (!bCachedButtonStatesInitialized || bCanRedo != bCachedCanRedo))
	{
		bCachedCanRedo = bCanRedo;
		RedoButton->SetIsEnabled(bCanRedo);
	}
	if (DemolishButton)
	{
		const bool bAllowDemolish = ActiveConfig.BuildEditing.bEnableDemolish;
		if (DemolishButton->GetIsEnabled() != bAllowDemolish) DemolishButton->SetIsEnabled(bAllowDemolish);
	}
	bCachedButtonStatesInitialized = true;

	// 5. 同步会话状态文本
	if (SessionModeText)
	{
		const FText ModeText = ViewModel->GetSessionModeDisplayName();
		if (!ModeText.EqualTo(CachedSessionModeText))
		{
			CachedSessionModeText = ModeText;
			SessionModeText->SetText(ModeText);
		}
	}
}
