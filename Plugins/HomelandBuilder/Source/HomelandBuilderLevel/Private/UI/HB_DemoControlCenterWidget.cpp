// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/HB_DemoControlCenterWidget.h"
#include "Framework/HB_DemoPlayerController.h"
#include "Framework/HB_DemoStatefulAdapter.h"
#include "Utils/HB_DemoTags.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HBF_AdvanceDayConsole.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Data/HB_AssetDefinitions.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Types/HB_ReplicationTypes.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "SaveGame/HB_SaveGame.h"
#include "SaveGame/HB_SaveRecovery.h"
#include "SaveGame/HBF_SaveGame.h"
#include "SaveGame/HBT_SaveGame.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Styling/CoreStyle.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "InputCoreTypes.h"
#include "UObject/UnrealType.h"

void UHB_DemoControlCenterWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	EnsureLogInitialized();
	EnsurePlacementResultDelegateBound();
}

void UHB_DemoControlCenterWidget::NativeDestruct()
{
	// Keep OnPlacementResult bound across Tab toggle so async server diagnostic results are still captured in LogHistory.
	Super::NativeDestruct();
}

void UHB_DemoControlCenterWidget::BeginDestroy()
{
	UnbindPlacementResultDelegate();
	Super::BeginDestroy();
}

FReply UHB_DemoControlCenterWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Tab || Key == EKeys::F1 || Key == EKeys::Escape)
	{
		return HandleCloseClicked();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

namespace
{
	TSharedRef<SWidget> MakeActionBtn(
		const FString& Label,
		FOnClicked OnClicked,
		TAttribute<FSlateColor> BgColor = FSlateColor(FLinearColor(0.16f, 0.24f, 0.36f, 1.0f)))
	{
		return SNew(SButton)
			.ContentPadding(FMargin(16.0f, 10.0f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.ButtonColorAndOpacity(MoveTemp(BgColor))
			.OnClicked(MoveTemp(OnClicked))
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
				.ColorAndOpacity(FLinearColor::White)
			];
	}

	const TCHAR* GetSeasonDisplayName(EHBF_Season Season)
	{
		switch (Season)
		{
		case EHBF_Season::Spring: return TEXT("春(Spring)");
		case EHBF_Season::Summer: return TEXT("夏(Summer)");
		case EHBF_Season::Autumn: return TEXT("秋(Autumn)");
		case EHBF_Season::Winter: return TEXT("冬(Winter)");
		default: return TEXT("未知");
		}
	}
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::RebuildWidget()
{
	EnsurePlacementResultDelegateBound();
	EnsureLogInitialized();

	RootSlateWidget = SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
			.BorderBackgroundColor(FLinearColor(0.015f, 0.018f, 0.028f, 0.96f))
			.Padding(FMargin(28.0f, 20.0f))
			[
				SNew(SVerticalBox)

				// Header
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 16.0f)
				[
					BuildHeader()
				]

				// Main Body (2 Columns inside ScrollBox)
				+ SVerticalBox::Slot()
				.FillHeight(1.0f)
				[
					SNew(SScrollBox)
					.Orientation(Orient_Vertical)
					+ SScrollBox::Slot()
					[
						SNew(SHorizontalBox)

						// Left Column: Modules 1, 2, 3
						+ SHorizontalBox::Slot()
						.FillWidth(0.5f)
						.Padding(0.0f, 0.0f, 12.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
							[
								BuildModule1_HeldItem()
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
							[
								BuildModule2_Economy()
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								BuildModule3_TimeWeather()
							]
						]

						// Right Column: Modules 4, 5, 6
						+ SHorizontalBox::Slot()
						.FillWidth(0.5f)
						.Padding(12.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
							[
								BuildModule4_ParcelAuthority()
							]
							+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 14.0f)
							[
								BuildModule5_SaveDisaster()
							]
							+ SVerticalBox::Slot().AutoHeight()
							[
								BuildModule6_TeleportTelemetry()
							]
						]
					]
				]

				// Bottom: Diagnostic Output Log Viewer
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 14.0f, 0.0f, 0.0f)
				[
					BuildLogViewer()
				]
			]
		];

	return RootSlateWidget.ToSharedRef();
}

void UHB_DemoControlCenterWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	RootSlateWidget.Reset();
	LogTextBox.Reset();
}

void UHB_DemoControlCenterWidget::EnsureLogInitialized()
{
	if (bLogInitialized) return;
	bLogInitialized = true;
	LogEntries.Reset();
	LogEntries.Add(TEXT("=== HomelandBuilder QA & Demo Control Center Initialized ==="));
	LogEntries.Add(TEXT("按下 [Tab] 或 [Esc] 随时打开/关闭本总控台；按住 [Shift] 可加速奔跑。"));
	RebuildLogHistoryString();
}

void UHB_DemoControlCenterWidget::RebuildLogHistoryString()
{
	LogHistory = FString::Join(LogEntries, TEXT("\n")) + TEXT("\n");
}

void UHB_DemoControlCenterWidget::EnsurePlacementResultDelegateBound()
{
	if (bPlacementResultDelegateBound && BoundRequestComponent.IsValid()) return;
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!IsValid(PC)) return;
	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!IsValid(ReqComp)) return;

	ReqComp->OnPlacementResult.AddUniqueDynamic(this, &UHB_DemoControlCenterWidget::HandlePlacementResultForLog);
	BoundRequestComponent = ReqComp;
	bPlacementResultDelegateBound = true;
}

void UHB_DemoControlCenterWidget::UnbindPlacementResultDelegate()
{
	if (!bPlacementResultDelegateBound)
	{
		BoundRequestComponent.Reset();
		return;
	}
	if (!IsEngineExitRequested() && UObjectInitialized())
	{
		UHB_BuildRequestComponent* ReqComp = BoundRequestComponent.Get();
		if (!IsValid(ReqComp))
		{
			if (AHB_DemoPlayerController* PC = GetDemoPC())
			{
				ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
			}
		}
		if (IsValid(ReqComp))
		{
			ReqComp->OnPlacementResult.RemoveDynamic(this, &UHB_DemoControlCenterWidget::HandlePlacementResultForLog);
		}
	}
	BoundRequestComponent.Reset();
	bPlacementResultDelegateBound = false;
}

void UHB_DemoControlCenterWidget::HandlePlacementResultForLog(const FPlacedObjectId& ObjectId, const FBuildResult& Result, int32 ServerRevision)
{
	const FString MsgStr = Result.Message.ToString();

	if (PendingBurstObjectIds.Remove(ObjectId.Value) > 0)
	{
		if (MsgStr.Contains(TEXT("Too many"), ESearchCase::IgnoreCase)
			|| MsgStr.Contains(TEXT("slow down"), ESearchCase::IgnoreCase)
			|| MsgStr.Contains(TEXT("限流")))
		{
			++BurstRateLimitedCount;
			LastBurstThrottledMessage = MsgStr;
		}
		else
		{
			++BurstPassedBudgetCount;
		}

		if (PendingBurstObjectIds.Num() == 0)
		{
			AppendLogMessage(FString::Printf(
				TEXT("📥 限流压测回执汇总 (30条): 放行到达权威=%d 条 | 被限流拦截=%d 条 | 限流反馈=\"%s\""),
				BurstPassedBudgetCount,
				BurstRateLimitedCount,
				LastBurstThrottledMessage.IsEmpty() ? TEXT("(本次未触发限流)") : *LastBurstThrottledMessage));
		}
		return;
	}

	if (PendingAdminVariantObjectIds.Remove(ObjectId.Value) > 0)
	{
		AppendLogMessage(FString::Printf(
			TEXT("%s 服务端权威回执 [植物 VariantBits 防篡改]: Success=%s | Rev=%d | Message=%s"),
			Result.bSuccess ? TEXT("⚠️") : TEXT("🛡️"),
			Result.bSuccess ? TEXT("TRUE") : TEXT("FALSE (已按规则拦截)"),
			ServerRevision,
			*MsgStr));
	}
}

void UHB_DemoControlCenterWidget::AppendLogMessage(const FString& Message)
{
	EnsureLogInitialized();
	const FString Timestamp = FDateTime::Now().ToString(TEXT("%H:%M:%S"));
	LogEntries.Add(FString::Printf(TEXT("[%s] %s"), *Timestamp, *Message));
	if (LogEntries.Num() > MaxLogEntries)
	{
		LogEntries.RemoveAt(0, LogEntries.Num() - MaxLogEntries);
	}
	RebuildLogHistoryString();

	if (LogTextBox.IsValid())
	{
		LogTextBox->SetText(FText::FromString(LogHistory));
	}
}

AHB_DemoPlayerController* UHB_DemoControlCenterWidget::GetDemoPC() const
{
	return Cast<AHB_DemoPlayerController>(GetOwningPlayer());
}

AParcelRuntimeActor* UHB_DemoControlCenterWidget::ResolveCurrentOrNearbyParcel() const
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return nullptr;

	UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(PC);

	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BMS = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (BMS->IsBuildSessionActive())
			{
				if (AParcelRuntimeActor* SessionParcel = BMS->GetParcelActorContext(); IsValid(SessionParcel))
				{
					return SessionParcel;
				}

				const FParcelId SessionParcelId = BMS->GetParcelDefinition().ParcelId;
				if (SessionParcelId.IsValid() && Registry)
				{
					AParcelRuntimeActor* RegParcel = Registry->FindParcel(SessionParcelId);
					if (IsValid(RegParcel)) return RegParcel;
				}
			}
		}
	}

	if (!Registry) return nullptr;
	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return nullptr;

	const FVector PawnLoc = Pawn->GetActorLocation();
	AParcelRuntimeActor* BestParcel = nullptr;
	float BestDistSq = MAX_FLT;

	for (AParcelRuntimeActor* Parcel : Registry->GetAllParcels())
	{
		if (!IsValid(Parcel)) continue;
		if (Parcel->GetParcelWorldBounds().IsInside(PawnLoc)) return Parcel;

		const float DistSq = FVector::DistSquared(Parcel->GetActorLocation(), PawnLoc);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestParcel = Parcel;
		}
	}

	return BestParcel;
}

// ==================== Slate Section Builders ====================

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildHeader()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(NSLOCTEXT("HB_Demo", "HeaderTitle", "HOMELAND BUILDER — DEMO & QA CONTROL CENTER"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 24))
			.ColorAndOpacity(FLinearColor(1.0f, 0.86f, 0.22f, 1.0f))
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.ContentPadding(FMargin(20.0f, 10.0f))
			.OnClicked_UObject(this, &UHB_DemoControlCenterWidget::HandleCloseClicked)
			.ButtonColorAndOpacity(FLinearColor(0.82f, 0.18f, 0.18f, 1.0f))
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "CloseBtn", "[X] 关闭总控台 (Tab / Esc)"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
				.ColorAndOpacity(FLinearColor::White)
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule1_HeldItem()
{
	auto MakeHeldBtn = [this](const FString& Label, const FGameplayTag& TargetTag) -> TSharedRef<SWidget>
	{
		TWeakObjectPtr<UHB_DemoControlCenterWidget> WeakThis(this);
		return MakeActionBtn(
			Label,
			FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetHeldItem, TargetTag),
			TAttribute<FSlateColor>::CreateLambda([WeakThis, TargetTag]() -> FSlateColor
			{
				const FSlateColor DefaultColor(FLinearColor(0.12f, 0.24f, 0.42f, 1.0f));
				if (!WeakThis.IsValid()) return DefaultColor;
				APlayerController* PC = WeakThis->GetDemoPC();
				TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(WeakThis.Get()));
				if (!Adapter) return DefaultColor;
				if (Adapter->GetHeldItemTag(PC) == TargetTag) return FSlateColor(FLinearColor(0.12f, 0.65f, 0.34f, 1.0f));
				return DefaultColor;
			}));
	};

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.05f, 0.15f, 0.35f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod1Title", "【模块一：手持物品与工具切换器 (Held Item)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(0.45f, 0.85f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis = TWeakObjectPtr<UHB_DemoControlCenterWidget>(this)]()
				{
					APlayerController* PC = WeakThis.IsValid() ? WeakThis->GetDemoPC() : nullptr;
					TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(WeakThis.Get()));
					if (!Adapter) return NSLOCTEXT("HB_Demo", "CurHeldNone", "当前手持 Tag: 空手 (None)");
					const FGameplayTag Held = Adapter->GetHeldItemTag(PC);
					const FString TagStr = Held.IsValid() ? Held.ToString() : TEXT("空手 (None)");
					return FText::Format(NSLOCTEXT("HB_Demo", "CurHeldTag", "当前手持 Tag: {0}"), FText::FromString(TagStr));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
				.ColorAndOpacity(FLinearColor(0.95f, 0.97f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("空手 (Empty)"), FGameplayTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("普通水壶"), HB_DemoTags::Tools::WateringCan.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("特制金水壶"), HB_DemoTags::Tools::GoldenWateringCan.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("胡萝卜种子"), HB_DemoTags::Seed::Carrot.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("蓝莓种子"), HB_DemoTags::Seed::Blueberry.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("苹果树苗"), HB_DemoTags::Seed::AppleSapling.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("南瓜藤种子"), HB_DemoTags::Seed::Pumpkin.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("速效肥"), HB_DemoTags::Fertilizer::Item::Speed.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("增产肥"), HB_DemoTags::Fertilizer::Item::Yield.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("幸运肥"), HB_DemoTags::Fertilizer::Item::Luck.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("品质肥"), HB_DemoTags::Fertilizer::Item::Quality.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("保水肥"), HB_DemoTags::Fertilizer::Item::WaterRetention.GetTag())
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeHeldBtn(TEXT("普通石头 (无关物品)"), HB_DemoTags::Mat::Stone.GetTag())
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule2_Economy()
{
	const FSlateColor EconBtnBg = FSlateColor(FLinearColor(0.10f, 0.36f, 0.22f, 1.0f));
	auto MakeCapacityCheckBox = [this](const TCHAR* Label, TFunction<bool(const FHB_DemoStatefulAdapter&, APlayerController*)> QueryFn, void (UHB_DemoControlCenterWidget::*ChangedHandler)(ECheckBoxState)) -> TSharedRef<SWidget>
	{
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
			.BorderBackgroundColor(FLinearColor(0.03f, 0.14f, 0.08f, 0.95f))
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([WeakThis = TWeakObjectPtr<UHB_DemoControlCenterWidget>(this), QueryFn = MoveTemp(QueryFn)]()
				{
					APlayerController* PC = WeakThis.IsValid() ? WeakThis->GetDemoPC() : nullptr;
					TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(WeakThis.Get()));
					if (!Adapter) return ECheckBoxState::Unchecked;
					return QueryFn(*Adapter, PC) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_UObject(this, ChangedHandler)
				[
					SNew(STextBlock)
					.Text(FText::FromString(Label))
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
					.ColorAndOpacity(FLinearColor::White)
				]
			];
	};

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.05f, 0.24f, 0.14f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod2Title", "【模块二：背包、资金与容量极限模拟 (Economy & Capacity)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(0.45f, 1.0f, 0.55f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis = TWeakObjectPtr<UHB_DemoControlCenterWidget>(this)]()
				{
					APlayerController* PC = WeakThis.IsValid() ? WeakThis->GetDemoPC() : nullptr;
					TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(PC ? static_cast<const UObject*>(PC) : static_cast<const UObject*>(WeakThis.Get()));
					if (!Adapter) return NSLOCTEXT("HB_Demo", "CurMoneyNone", "当前金钱: 0");
					return FText::Format(NSLOCTEXT("HB_Demo", "CurMoney", "当前金钱: {0} | 背包物品类目数: {1}"),
						FText::AsNumber(Adapter->GetPlayerMoney(PC)),
						FText::AsNumber(Adapter->GetAllItemCounts(PC).Num()));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
				.ColorAndOpacity(FLinearColor(0.95f, 0.98f, 0.95f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("金钱设为 0"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetMoney, 0), EconBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("金钱设为 500"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetMoney, 500), EconBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("金钱设为 99999"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetMoney, 99999), EconBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("补满建材与种子 x50"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleFillInventory), FSlateColor(FLinearColor(0.14f, 0.50f, 0.26f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("清空全部物品"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleClearInventory), FSlateColor(FLinearColor(0.48f, 0.18f, 0.18f, 1.0f)))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 10.0f, 0.0f, 0.0f)
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeCapacityCheckBox(
						TEXT("  模拟背包已满 (CanAddItems = false)"),
						[](const FHB_DemoStatefulAdapter& Adapter, APlayerController* PC) { return Adapter.IsSimulatingInventoryFull(PC); },
						&UHB_DemoControlCenterWidget::HandleSimulateFullBackpackChanged)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeCapacityCheckBox(
						TEXT("  模拟容量仅剩 2 格 (GrantItemCount = 2)"),
						[](const FHB_DemoStatefulAdapter& Adapter, APlayerController* PC) { return Adapter.IsSimulatingRestrictedCapacity(PC); },
						&UHB_DemoControlCenterWidget::HandleSimulateLimit2Changed)
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule3_TimeWeather()
{
	const FSlateColor TimeBtnBg = FSlateColor(FLinearColor(0.32f, 0.14f, 0.46f, 1.0f));

	auto MakeSeasonBtn = [this](const FString& Label, EHBF_Season TargetSeason) -> TSharedRef<SWidget>
	{
		TWeakObjectPtr<UHB_DemoControlCenterWidget> WeakThis(this);
		return MakeActionBtn(
			Label,
			FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSelectSeason, TargetSeason),
			TAttribute<FSlateColor>::CreateLambda([WeakThis, TargetSeason]() -> FSlateColor
			{
				if (WeakThis.IsValid() && WeakThis->SelectedSeason == TargetSeason) return FSlateColor(FLinearColor(0.58f, 0.22f, 0.82f, 1.0f));
				return FSlateColor(FLinearColor(0.24f, 0.10f, 0.36f, 1.0f));
			}));
	};

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.24f, 0.06f, 0.34f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod3Title", "【模块三：时间、季节与天气控制台 (Time, Season & Weather)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(0.88f, 0.56f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis = TWeakObjectPtr<UHB_DemoControlCenterWidget>(this)]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					UWorld* World = WeakThis->GetWorld();
					UHBF_FarmingSubsystem* Sub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
					if (!Sub) return NSLOCTEXT("HB_Demo", "TimeStatusNone", "农耕子系统未就绪");
					const FHBF_TimeVersion Ver = Sub->GetLastProcessedTimeVersion();
					return FText::Format(NSLOCTEXT("HB_Demo", "TimeStatus", "DayIndex: {0} | 生效季节: {1} | 待推进季节: {2} | Seed: {3}"),
						FText::AsNumber(Ver.DayIndex),
						FText::FromString(GetSeasonDisplayName(Sub->GetCurrentSeason())),
						FText::FromString(GetSeasonDisplayName(WeakThis->SelectedSeason)),
						FText::AsNumber(Sub->GetFarmWorldSeed()));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
				.ColorAndOpacity(FLinearColor(0.96f, 0.94f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeSeasonBtn(TEXT("🌸 春 (Spring)"), EHBF_Season::Spring)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeSeasonBtn(TEXT("☀️ 夏 (Summer)"), EHBF_Season::Summer)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeSeasonBtn(TEXT("🍂 秋 (Autumn)"), EHBF_Season::Autumn)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeSeasonBtn(TEXT("❄️ 冬 (Winter)"), EHBF_Season::Winter)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("推进 +1 天"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleAdvanceDays, 1), FSlateColor(FLinearColor(0.16f, 0.46f, 0.56f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("推进 +5 天"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleAdvanceDays, 5), FSlateColor(FLinearColor(0.16f, 0.46f, 0.56f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("异常天数 (-5 天)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleAdvanceDaysAbnormal, -5), TimeBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("异常天数 (+100 天)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleAdvanceDaysAbnormal, 100), TimeBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("幂等测试 (同 TimeVersion)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleIdempotentAdvanceDay), TimeBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("🌧️ 触发全图降雨"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTriggerRain), FSlateColor(FLinearColor(0.14f, 0.36f, 0.62f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📡 远距直调控制台 (>5m防作弊)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleDirectConsoleAdvanceDay), TimeBtnBg)
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule4_ParcelAuthority()
{
	const FSlateColor ParcelBtnBg = FSlateColor(FLinearColor(0.46f, 0.22f, 0.08f, 1.0f));
	const FSlateColor SecBtnBg = FSlateColor(FLinearColor(0.52f, 0.16f, 0.14f, 1.0f));

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.32f, 0.14f, 0.05f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod4Title", "【模块四：地皮权限、预算与网络异常注入 (Parcel & Authority)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(1.0f, 0.70f, 0.32f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([WeakThis = TWeakObjectPtr<UHB_DemoControlCenterWidget>(this)]()
				{
					if (!WeakThis.IsValid()) return FText::GetEmpty();
					AParcelRuntimeActor* Parcel = WeakThis->ResolveCurrentOrNearbyParcel();
					if (!Parcel) return NSLOCTEXT("HB_Demo", "ParcelStatusNone", "未检测到附近地皮");
					const FParcelDefinition Def = Parcel->GetParcelDefinition();
					const FParcelRuntimeState State = Parcel->GetRuntimeState();
					const FString BudgetDesc = (Def.BudgetLimit > 0)
						? FString::Printf(TEXT("%d (剩余: %d)"), Def.BudgetLimit, State.BudgetRemaining)
						: TEXT("0 (无上限)");
					return FText::Format(NSLOCTEXT("HB_Demo", "ParcelStatusFmt", "当前地皮: {0} | 可编辑: {1} | 所有人: {2} | 预算上限: {3}"),
						Def.DisplayName,
						State.bEditable ? FText::FromString(TEXT("是")) : FText::FromString(TEXT("否")),
						FText::FromName(Def.OwnerId),
						FText::FromString(BudgetDesc));
				})
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
				.ColorAndOpacity(FLinearColor(1.0f, 0.96f, 0.92f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("切换可编辑状态 (bEditable)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleToggleParcelEditable), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("切换地皮所有权 (OwnerId)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleCycleParcelOwner), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("切换全局 bRequireOwnershipMatch"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleToggleOwnershipMatch), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("预算: 无上限(0)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetParcelBudget, 0), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("预算: 仅剩2点(拦截测试)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetParcelBudget, 2), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("预算: 100点"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetParcelBudget, 100), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("预算: 200点(默认)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSetParcelBudget, 200), ParcelBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("篡改本地 Revision +99"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTamperPredictedRevision), SecBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("发送 5000B RuntimeState"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSendOversizedRuntimeState), SecBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("向 ISM 发送 RuntimeState"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSendISMRuntimeState), SecBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("篡改植物 VariantBits"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleDirectPlantVariantTamper), SecBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("连发 30 条放置 RPC (限流测试)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleBurstPlacementRPCs), SecBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("🔁 测试相同 CommandId 重放"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTestCommandIdReplay), SecBtnBg)
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule5_SaveDisaster()
{
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.34f, 0.06f, 0.06f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod5Title", "【模块五：存档、读档与坏数据灾备中心 (Save/Load & Disaster Recovery)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(1.0f, 0.48f, 0.48f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("💾 保存全部 (HB+HBF+HBT) 到 Slot_Demo"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleSaveAll), FSlateColor(FLinearColor(0.14f, 0.44f, 0.28f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📂 从 Slot_Demo 读取并恢复全部"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleLoadAll), FSlateColor(FLinearColor(0.16f, 0.36f, 0.56f, 1.0f)))
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("💥 注入 5 类坏数据并清洗恢复"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleInjectCorruptedSaveAndRestore), FSlateColor(FLinearColor(0.58f, 0.14f, 0.14f, 1.0f)))
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildModule6_TeleportTelemetry()
{
	const FSlateColor TeleportBtnBg = FSlateColor(FLinearColor(0.08f, 0.38f, 0.38f, 1.0f));
	const FSlateColor DiagBtnBg = FSlateColor(FLinearColor(0.16f, 0.28f, 0.38f, 1.0f));

	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.05f, 0.24f, 0.24f, 0.92f))
		.Padding(FMargin(18.0f, 16.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 10.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "Mod6Title", "【模块六：展区传送与底层诊断 (Teleport & Telemetry)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
				.ColorAndOpacity(FLinearColor(0.35f, 1.0f, 0.92f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SWrapBox).UseAllottedSize(true)
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 0 (总控与拾取)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 0), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 1 (校验与坡度)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 1), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 2 (吸附与级联)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 2), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 3 (农耕与花盆)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 3), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 4 (温室与果树)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 4), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 5 (模板与工期)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 5), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("📍 Zone 6 (灾备与压测)"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleTeleport, 6), TeleportBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("执行 hb.dump_layout"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleDumpLayout), DiagBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("执行 hb.dump_snap"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleDumpSnap), DiagBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("执行 hb.dump_orders"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleDumpOrders), DiagBtnBg)
				]
				+ SWrapBox::Slot().Padding(5.0f)
				[
					MakeActionBtn(TEXT("查看 Authority 审计流水"), FOnClicked::CreateUObject(this, &UHB_DemoControlCenterWidget::HandleViewAuditTrail), DiagBtnBg)
				]
			]
		];
}

TSharedRef<SWidget> UHB_DemoControlCenterWidget::BuildLogViewer()
{
	return SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
		.BorderBackgroundColor(FLinearColor(0.01f, 0.01f, 0.015f, 0.98f))
		.Padding(FMargin(14.0f, 12.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("HB_Demo", "LogTitle", "【诊断输出与审计日志 (Diagnostic Console)】"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
				.ColorAndOpacity(FLinearColor(0.82f, 0.88f, 0.95f, 1.0f))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox)
				.HeightOverride(200.0f)
				[
					SAssignNew(LogTextBox, SMultiLineEditableTextBox)
					.Text(FText::FromString(LogHistory))
					.IsReadOnly(true)
					.Padding(FMargin(10.0f, 8.0f))
					.Font(FCoreStyle::GetDefaultFontStyle("Mono", 14))
					.ForegroundColor(FLinearColor(0.30f, 1.0f, 0.42f, 1.0f))
				]
			]
		];
}

// ==================== Event Handlers ====================

FReply UHB_DemoControlCenterWidget::HandleCloseClicked()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->ToggleControlCenter();
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSetHeldItem(FGameplayTag ItemTag)
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminSetHeldItemTag(ItemTag);
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSetMoney(int32 Amount)
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminSetPlayerMoney(Amount);
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleFillInventory()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminFillInventory();
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleClearInventory()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminClearInventory();
	}
	return FReply::Handled();
}

void UHB_DemoControlCenterWidget::HandleSimulateFullBackpackChanged(ECheckBoxState NewState)
{
	const bool bFull = (NewState == ECheckBoxState::Checked);
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminSetSimulateBackpackFull(bFull);
	}
}

void UHB_DemoControlCenterWidget::HandleSimulateLimit2Changed(ECheckBoxState NewState)
{
	const bool bLimit2 = (NewState == ECheckBoxState::Checked);
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminSetSimulateCapacityLimit2(bLimit2);
	}
}

FReply UHB_DemoControlCenterWidget::HandleSelectSeason(EHBF_Season InSeason)
{
	SelectedSeason = InSeason;
	static const TCHAR* SeasonNames[] = { TEXT("春 (Spring)"), TEXT("夏 (Summer)"), TEXT("秋 (Autumn)"), TEXT("冬 (Winter)") };
	const int32 SeasonIdx = FMath::Clamp(static_cast<int32>(InSeason), 0, 3);
	AppendLogMessage(FString::Printf(TEXT("选择季节: %s"), SeasonNames[SeasonIdx]));
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleAdvanceDays(int32 Days)
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminAdvanceDay(Days, SelectedSeason);
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleAdvanceDaysAbnormal(int32 Days)
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminAdvanceDay(Days, SelectedSeason);
		if (!PC->HasAuthority()) AppendLogMessage(FString::Printf(TEXT("⏳ 提交异常天数测试推进: %d 天 (等待服务端 Clamp [1, 30] 回执)"), Days));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleIdempotentAdvanceDay()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		UWorld* World = PC->GetWorld();
		if (UHBF_FarmingSubsystem* Sub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr)
		{
			LastIdempotentTimeVersion = Sub->GetLastProcessedTimeVersion();
			PC->Server_AdminAdvanceDayWithVersion(LastIdempotentTimeVersion);
		}
		else
		{
			AppendLogMessage(TEXT("❌ 农耕子系统未就绪，无法发送 TimeVersion"));
		}
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleTriggerRain()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminAutoWaterAllSoil();
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleDirectConsoleAdvanceDay()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!ReqComp) return FReply::Handled();

	float NearestDistCm = MAX_FLT;
	if (UWorld* World = PC->GetWorld())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			const FVector PawnLoc = Pawn->GetActorLocation();
			for (TActorIterator<AHBF_AdvanceDayConsole> It(World); It; ++It)
			{
				if (AHBF_AdvanceDayConsole* Console = *It)
				{
					NearestDistCm = FMath::Min(NearestDistCm, FVector::Dist(PawnLoc, Console->GetActorLocation()));
				}
			}
		}
	}

	ReqComp->SubmitAdvanceDay(1);
	if (NearestDistCm < MAX_FLT)
	{
		AppendLogMessage(FString::Printf(
			TEXT("📡 直调 SubmitAdvanceDay(1): 距最近控制台 %.1f 米 — %s"),
			NearestDistCm / 100.0f,
			NearestDistCm <= 500.0f ? TEXT("预期在 5m 内正常推进 +1 天") : TEXT("预期超出 5m 半径，服务端防作弊拦截拒绝！")));
	}
	else
	{
		AppendLogMessage(TEXT("📡 直调 SubmitAdvanceDay(1): 场景无控制台，预期服务端拦截拒绝！"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleToggleParcelEditable()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 未检测到当前建造会话地皮或附近地皮"));
		return FReply::Handled();
	}

	if (!PC->HasAuthority())
	{
		AppendLogMessage(FString::Printf(TEXT("已请求服务端切换地皮 [%s] 可编辑状态..."),
			*Parcel->GetParcelDefinition().DisplayName.ToString()));
	}
	PC->Server_ToggleParcelEditable(Parcel);
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleCycleParcelOwner()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 未检测到当前建造会话地皮或附近地皮"));
		return FReply::Handled();
	}

	if (!PC->HasAuthority())
	{
		AppendLogMessage(FString::Printf(TEXT("已请求服务端切换地皮 [%s] 所有权..."),
			*Parcel->GetParcelDefinition().DisplayName.ToString()));
	}
	PC->Server_CycleParcelOwner(Parcel);
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleToggleOwnershipMatch()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminToggleOwnershipMatch();
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSetParcelBudget(int32 NewBudget)
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 未检测到当前建造会话地皮或附近地皮"));
		return FReply::Handled();
	}

	if (!PC->HasAuthority())
	{
		AppendLogMessage(FString::Printf(TEXT("已请求服务端设置地皮 [%s] 预算上限 -> %d..."),
			*Parcel->GetParcelDefinition().DisplayName.ToString(),
			NewBudget));
	}
	PC->Server_SetParcelBudget(Parcel, NewBudget);
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleTamperPredictedRevision()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	if (ULocalPlayer* LP = PC->GetLocalPlayer())
	{
		if (UHB_BuildModeSubsystem* BSub = LP->GetSubsystem<UHB_BuildModeSubsystem>())
		{
			if (FStructProperty* Prop = CastField<FStructProperty>(UHB_BuildModeSubsystem::StaticClass()->FindPropertyByName(TEXT("PredictedLayoutState"))))
			{
				if (FBuildLayoutState* StatePtr = Prop->ContainerPtrToValuePtr<FBuildLayoutState>(BSub))
				{
					StatePtr->Revision += 99;
					AppendLogMessage(FString::Printf(TEXT("⚠️ 篡改本地 PredictedLayoutState.Revision +99 (当前: %d)，下次放置将触发 InvalidRevision 乐观锁自动回滚！"),
						StatePtr->Revision));
					return FReply::Handled();
				}
			}
			AppendLogMessage(TEXT("❌ 篡改 PredictedLayoutState 失败: 未找到属性"));
		}
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSendOversizedRuntimeState()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 发送失败: 未找到有效或附近的地皮 (Parcel)"));
		return FReply::Handled();
	}

	TArray<uint8> OversizedData;
	OversizedData.SetNumZeroed(5000); // Exceeds 4096 bytes threshold

	PC->Server_AdminProbeRuntimeStateUpdate(
		Parcel->GetParcelDefinition().ParcelId,
		FPlacedObjectId(FGuid::NewGuid()),
		OversizedData,
		TEXT("5000字节超大RuntimeState探测"));
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSendISMRuntimeState()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!ReqComp) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 发送失败: 未找到有效或附近的地皮 (Parcel)"));
		return FReply::Handled();
	}

	UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this);
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();

	FPlacedObjectId TargetIsmId;
	FPrimaryAssetId TargetAssetId;

	// 1. 优先在当前地皮查找已放置的 ISM 构件
	if (RepComp && AssetReg)
	{
		for (const FPlacedObjectItem& Item : RepComp->GetItems())
		{
			const UBuildingAssetDefinition* AssetDef = AssetReg->FindAssetDefinition(Item.AssetId);
			if (AssetDef && AssetDef->RenderMode == EHB_RenderMode::ISM)
			{
				TargetIsmId = FPlacedObjectId(Item.InstanceId);
				TargetAssetId = Item.AssetId;
				break;
			}
		}
	}

	// 2. 当前地皮未找到时，遍历场景中所有地皮查找已放置的 ISM 构件
	if (!TargetIsmId.IsValid())
	{
		if (UHB_ParcelRegistry* ParcelReg = UHB_ParcelRegistry::Get(this))
		{
			for (AParcelRuntimeActor* OtherParcel : ParcelReg->GetAllParcels())
			{
				if (!OtherParcel) continue;
				if (UHB_BuildReplicationComponent* OtherRep = OtherParcel->GetBuildReplicationComponent())
				{
					for (const FPlacedObjectItem& Item : OtherRep->GetItems())
					{
						const UBuildingAssetDefinition* AssetDef = AssetReg ? AssetReg->FindAssetDefinition(Item.AssetId) : nullptr;
						if (AssetDef && AssetDef->RenderMode == EHB_RenderMode::ISM)
						{
							Parcel = OtherParcel;
							TargetIsmId = FPlacedObjectId(Item.InstanceId);
							TargetAssetId = Item.AssetId;
							break;
						}
					}
					if (TargetIsmId.IsValid()) break;
				}
			}
		}
	}

	// 3. 构造 4 字节有效测试载荷 (需 > 0 且 <= 4096 字节以触达 ISM 校验分支)
	const TArray<uint8> TestPayload = { 0xDE, 0xAD, 0xBE, 0xEF };

	if (TargetIsmId.IsValid())
	{
		AppendLogMessage(FString::Printf(TEXT("📤 向地皮 [%s] 的 ISM 构件 [%s] (资产: %s) 提交 4 字节 RuntimeState 权威探测..."),
			*Parcel->GetParcelDefinition().ParcelId.Value.ToString(EGuidFormats::Short),
			*TargetIsmId.Value.ToString(EGuidFormats::Short),
			*TargetAssetId.ToString()));
		PC->Server_AdminProbeRuntimeStateUpdate(
			Parcel->GetParcelDefinition().ParcelId,
			TargetIsmId,
			TestPayload,
			TEXT("ISM构件禁写RuntimeState探测"));
	}
	else
	{
		// 场景中尚未放置 ISM 构件时，使用占位 ID 提交以确保触发网络链路，并提示 QA 人员
		const FPlacedObjectId FallbackId = FPlacedObjectId(FGuid::NewGuid());
		AppendLogMessage(TEXT("⚠️ 提示: 场景地皮尚未放置 ISM 构件 (如 DA_Demo_SlopePillar)；建议先在展区 1 放置立柱再实测 ISMHasNoRuntimeState。已向占位 ID 发起服务端探测。"));
		PC->Server_AdminProbeRuntimeStateUpdate(
			Parcel->GetParcelDefinition().ParcelId,
			FallbackId,
			TestPayload,
			TEXT("ISM构件探测(未放置ISM占位ID)"));
	}

	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleDirectPlantVariantTamper()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!ReqComp) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 发送失败: 未找到有效或附近的地皮 (Parcel)"));
		return FReply::Handled();
	}

	UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this);
	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();

	FPlacedObjectId TargetPlantId;
	FPrimaryAssetId PlantAssetId;
	FBuildTransform PlantTransform;
	int32 CurrentVariantBits = 0;

	// 1. 优先从当前地皮查找已种植的植物构件
	if (RepComp && AssetReg)
	{
		for (const FPlacedObjectItem& Item : RepComp->GetItems())
		{
			const UBuildingAssetDefinition* AssetDef = AssetReg->FindAssetDefinition(Item.AssetId);
			if (AssetDef && AssetDef->IsA<UHBF_PlantAssetDefinition>())
			{
				TargetPlantId = FPlacedObjectId(Item.InstanceId);
				PlantAssetId = Item.AssetId;
				PlantTransform.Location = FVector(Item.Location);
				PlantTransform.Rotation = Item.Rotation;
				PlantTransform.Scale3D = FVector(Item.Scale3D);
				CurrentVariantBits = static_cast<int32>(Item.VariantBits);
				break;
			}
		}
	}

	// 2. 若当前地皮无植物，尝试从农耕注册表获取合法植物资产定义
	if (!PlantAssetId.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				if (const UHBF_FarmingRegistry* FarmingReg = FarmSub->GetActiveRegistry())
				{
					for (const TObjectPtr<UHBF_PlantAssetDefinition>& PlantDef : FarmingReg->Plants)
					{
						if (PlantDef)
						{
							PlantAssetId = PlantDef->GetPrimaryAssetId();
							break;
						}
					}
				}
			}
		}
	}

	// 3. 兜底回退：若未扫描到注册表，使用标准胡萝卜定义 PrimaryAssetId
	if (!PlantAssetId.IsValid())
	{
		PlantAssetId = FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Plant_Carrot"));
	}

	// 4. 组装作弊变体修改请求 (设置客户端 Revision 与递增变体位，模拟客户端越权跳过生长阶段)
	EnsurePlacementResultDelegateBound();
	FBuildAuthorityVariantRequest Request;
	Request.CommandId = FHB_BuildCommandId(FGuid::NewGuid());
	Request.ParcelId = Parcel->GetParcelDefinition().ParcelId;
	Request.ObjectId = TargetPlantId.IsValid() ? TargetPlantId : FPlacedObjectId(FGuid::NewGuid());
	Request.AssetId = PlantAssetId;
	Request.ObjectTransform = PlantTransform;
	Request.PreviousVariantBits = CurrentVariantBits;
	Request.NewVariantBits = CurrentVariantBits + 1;
	Request.ClientRevision = RepComp ? RepComp->GetLayoutRevision() : 0;

	PendingAdminVariantObjectIds.Add(Request.ObjectId.Value);
	ReqComp->SubmitVariantChange(Request);

	AppendLogMessage(FString::Printf(TEXT("📤 发起作弊变体修改 RPC: 构件 [%s], 资产 [%s], 目标变体 [%d -> %d]"),
		*Request.ObjectId.Value.ToString(EGuidFormats::Short),
		*Request.AssetId.ToString(),
		Request.PreviousVariantBits,
		Request.NewVariantBits));

	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleBurstPlacementRPCs()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	UHB_BuildRequestComponent* ReqComp = PC->FindComponentByClass<UHB_BuildRequestComponent>();
	if (!ReqComp) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 发送失败: 未找到有效或附近的地皮 (Parcel)"));
		return FReply::Handled();
	}

	EnsurePlacementResultDelegateBound();

	PendingBurstObjectIds.Empty();
	BurstPassedBudgetCount = 0;
	BurstRateLimitedCount = 0;
	LastBurstThrottledMessage.Reset();

	TArray<FPlacedObjectId> BurstIds;
	BurstIds.Reserve(30);
	for (int32 i = 0; i < 30; ++i)
	{
		const FPlacedObjectId BurstObjId(FGuid::NewGuid());
		BurstIds.Add(BurstObjId);
		PendingBurstObjectIds.Add(BurstObjId.Value);
	}

	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	const int32 ClientRevision = RepComp ? RepComp->GetLayoutRevision() : 0;
	const FParcelId TargetParcelId = Parcel->GetParcelDefinition().ParcelId;
	const FPrimaryAssetId WallAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Wall"));

	AppendLogMessage(TEXT("⚠️ 瞬间连发 30 条 VariantChange 建造 RPC，等待服务端限流闸门回执..."));
	for (int32 i = 0; i < BurstIds.Num(); ++i)
	{
		FBuildAuthorityVariantRequest Req;
		Req.CommandId = FHB_BuildCommandId(FGuid::NewGuid());
		Req.ParcelId = TargetParcelId;
		Req.ObjectId = BurstIds[i];
		Req.AssetId = WallAssetId;
		Req.PreviousVariantBits = 0;
		Req.NewVariantBits = 1;
		Req.ClientRevision = ClientRevision;
		ReqComp->SubmitVariantChange(Req);
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleTestCommandIdReplay()
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	AParcelRuntimeActor* Parcel = ResolveCurrentOrNearbyParcel();
	if (!Parcel)
	{
		AppendLogMessage(TEXT("❌ 未检测到附近地皮，无法执行 CommandId 重放测试"));
		return FReply::Handled();
	}

	PC->Server_AdminTestCommandIdReplay(Parcel->GetParcelDefinition().ParcelId);
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleSaveAll()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminSaveAll(TEXT("Slot_Demo"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleLoadAll()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminLoadAll(TEXT("Slot_Demo"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleInjectCorruptedSaveAndRestore()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminInjectCorruptSaveAndRestore();
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleTeleport(int32 ZoneIndex)
{
	AHB_DemoPlayerController* PC = GetDemoPC();
	if (!PC) return FReply::Handled();

	if (ZoneIndex >= 0 && ZoneIndex <= 6)
	{
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UHB_BuildModeSubsystem* BMS = LP->GetSubsystem<UHB_BuildModeSubsystem>())
			{
				if (BMS->IsBuildSessionActive()) BMS->EndBuildSession();
			}
		}
		PC->Server_AdminTeleportToZone(ZoneIndex);
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleDumpLayout()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->ConsoleCommand(TEXT("hb.dump_layout"));
		AppendLogMessage(TEXT("执行控制台命令: hb.dump_layout (详见 Output Log)"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleDumpSnap()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->ConsoleCommand(TEXT("hb.dump_snap"));
		AppendLogMessage(TEXT("执行控制台命令: hb.dump_snap (详见 Output Log)"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleDumpOrders()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->ConsoleCommand(TEXT("hb.dump_orders"));
		AppendLogMessage(TEXT("执行控制台命令: hb.dump_orders (详见 Output Log)"));
	}
	return FReply::Handled();
}

FReply UHB_DemoControlCenterWidget::HandleViewAuditTrail()
{
	if (AHB_DemoPlayerController* PC = GetDemoPC())
	{
		PC->Server_AdminViewAuditTrail();
	}
	return FReply::Handled();
}
