// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_NetHealthWidget.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MNA_NetHealthWidget"

UMNA_NetHealthWidget::UMNA_NetHealthWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

TSharedRef<SWidget> UMNA_NetHealthWidget::RebuildWidget()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	constexpr float BarHeights[4] = { 8.0f, 14.0f, 20.0f, 26.0f };

	TSharedRef<SHorizontalBox> SignalBarsBox = SNew(SHorizontalBox);
	for (int32 BarIndex = 0; BarIndex < 4; ++BarIndex)
	{
		SignalBarsBox->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Bottom)
			.Padding(BarIndex > 0 ? 3.0f : 0.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(5.0f)
				.HeightOverride(BarHeights[BarIndex])
				[
					SAssignNew(SignalBarBorders[BarIndex], SBorder)
					.BorderImage(WhiteBrush)
					.BorderBackgroundColor(CachedAccentColor)
				]
			];
	}

	SAssignNew(RootCanvas, SConstraintCanvas)
		.Visibility(EVisibility::SelfHitTestInvisible);

	CardCanvasSlot = nullptr;
	RootCanvas->AddSlot()
		.Anchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f))
		.Alignment(FVector2D(1.0f, 0.0f))
		.Offset(FMargin(-20.0f, 16.0f, 0.0f, 0.0f))
		.AutoSize(true)
		.Expose(CardCanvasSlot)
		[
			SAssignNew(OuterAccentBorder, SBorder)
			.Visibility(EVisibility::Collapsed)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(CachedAccentColor)
			.Padding(FMargin(2.0f))
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.08f, 0.94f))
				.Padding(FMargin(12.0f, 8.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SNew(SBox)
						.WidthOverride(36.0f)
						.HeightOverride(30.0f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							.HAlign(HAlign_Right)
							.VAlign(VAlign_Bottom)
							[
								SignalBarsBox
							]
							+ SOverlay::Slot()
							.HAlign(HAlign_Left)
							.VAlign(VAlign_Top)
							[
								SAssignNew(AlertBadgeBorder, SBorder)
								.BorderImage(WhiteBrush)
								.BorderBackgroundColor(CachedAccentColor)
								.Padding(FMargin(0.0f))
								[
									SNew(SBox)
									.WidthOverride(14.0f)
									.HeightOverride(14.0f)
									.HAlign(HAlign_Center)
									.VAlign(VAlign_Center)
									[
										SAssignNew(AlertBadgeTextBlock, STextBlock)
										.Text(LOCTEXT("AlertBadgeExclamation", "!"))
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
										.Justification(ETextJustify::Center)
									]
								]
							]
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(BadgeTextBlock, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(CachedAccentColor)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 3.0f, 0.0f, 0.0f)
						[
							SAssignNew(MetricsTextBlock, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
							.ColorAndOpacity(FLinearColor(0.88f, 0.93f, 0.98f, 1.0f))
						]
					]
				]
			]
		];

	SyncSlateVisuals();
	return RootCanvas.ToSharedRef();
}

void UMNA_NetHealthWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	RefreshNetHealthNow();

	if (UWorld* World = GetWorld())
	{
		if (!World->GetTimerManager().IsTimerActive(SampleTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				SampleTimerHandle,
				this,
				&ThisClass::RefreshNetHealthNow,
				0.5f,
				true);
		}
	}
}

void UMNA_NetHealthWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SampleTimerHandle);
	}
	Super::NativeDestruct();
}

void UMNA_NetHealthWidget::RefreshNetHealthNow()
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!IsValid(OwningPC)) OwningPC = GetTypedOuter<APlayerController>();
	if (!IsValid(OwningPC)) return;

	const EMNA_NetSimPreset CurrentSimPreset = UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(OwningPC);
	if (CurrentSimPreset != LastSampledSimPreset)
	{
		LastSampledSimPreset = CurrentSimPreset;
		LastSampledPingMs = -1.0f;
		SmoothedJitterMs = 0.0f;
	}

	const FMNA_NetHealthSnapshot Sampled = UMNA_NetDiagnosticsLibrary::SampleControllerNetHealth(
		OwningPC,
		LastSampledPingMs,
		SmoothedJitterMs);
	LastSampledSimPreset = Sampled.ActiveSimPreset;
	LastSampledPingMs = static_cast<float>(Sampled.PingMs);
	ApplyNetHealthSnapshot(Sampled);
}

void UMNA_NetHealthWidget::ApplyNetHealthSnapshot(const FMNA_NetHealthSnapshot& InSnapshot)
{
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	LastSnapshot = InSnapshot;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const EMNA_NetHealthLevel VisualLevel =
		(InSnapshot.HealthLevel == EMNA_NetHealthLevel::Good && InSnapshot.ActiveSimPreset != EMNA_NetSimPreset::Off)
		? EMNA_NetHealthLevel::Warning
		: InSnapshot.HealthLevel;

	FText BadgeText;
	switch (VisualLevel)
	{
	case EMNA_NetHealthLevel::Critical:
		CachedAccentColor = FLinearColor(0.96f, 0.24f, 0.28f, 1.0f);
		BadgeText = LOCTEXT("NetHealthCriticalBadge", "[×] 严重高延迟 / 丢包警报");
		CachedLitBarCount = 1;
		bCachedAlertBadgeVisible = true;
		break;
	case EMNA_NetHealthLevel::Warning:
		CachedAccentColor = FLinearColor(0.98f, 0.74f, 0.16f, 1.0f);
		BadgeText = LOCTEXT("NetHealthWarningBadge", "▲ 弱网波动预警");
		CachedLitBarCount = 2;
		bCachedAlertBadgeVisible = true;
		break;
	case EMNA_NetHealthLevel::Good:
	default:
		CachedAccentColor = FLinearColor(0.16f, 0.85f, 0.50f, 1.0f);
		BadgeText = LOCTEXT("NetHealthGoodBadge", "● 网络极佳");
		CachedLitBarCount = 4;
		bCachedAlertBadgeVisible = false;
		break;
	}

	if (InSnapshot.ActiveSimPreset != EMNA_NetSimPreset::Off)
	{
		BadgeText = FText::Format(LOCTEXT("NetHealthSimBadgeFormat", "{0} [弱网模拟]"), BadgeText);
	}
	CachedBadgeText = BadgeText.ToString();

	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	CachedMetricsText = FText::Format(
		LOCTEXT("NetHealthMetricsFormat", "延迟 {0} ms  |  抖动 {1} ms  |  丢包 {2}%"),
		FText::AsNumber(InSnapshot.PingMs, &NoGroupFmt),
		FText::FromString(FString::Printf(TEXT("%.0f"), InSnapshot.JitterMs)),
		FText::FromString(FString::Printf(TEXT("%.1f"), InSnapshot.PacketLossPercent))).ToString();

	const bool bShouldAutoHide =
		!Config.bEnableNetHealthIndicator ||
		((InSnapshot.HealthLevel == EMNA_NetHealthLevel::Good) &&
		!Config.bAlwaysShowNetHealthIndicator &&
		(InSnapshot.ActiveSimPreset == EMNA_NetSimPreset::Off));

	bIndicatorVisible = !bShouldAutoHide;
	SyncSlateVisuals();
}

bool UMNA_NetHealthWidget::ShouldAvoidLobbyHUDCard() const
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableLobbyHUD) return false;

	const APlayerController* OwningPC = GetOwningPlayer();
	if (IsValid(OwningPC))
	{
		if (const UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
		{
			if (ChatCtrl->IsLobbyHUDOpen()) return true;
		}
	}

	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		const EMNA_LobbyPhase Phase = LobbyState->GetLobbyPhase();
		if (Phase == EMNA_LobbyPhase::Lobby || Phase == EMNA_LobbyPhase::Countdown) return true;
	}
	return false;
}

void UMNA_NetHealthWidget::SyncSlateVisuals()
{
	if (CardCanvasSlot)
	{
		const float TopOffsetY = ShouldAvoidLobbyHUDCard() ? 468.0f : 16.0f;
		CardCanvasSlot->SetOffset(FMargin(-20.0f, TopOffsetY, 0.0f, 0.0f));
	}

	if (OuterAccentBorder.IsValid())
	{
		OuterAccentBorder->SetVisibility(bIndicatorVisible ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
		OuterAccentBorder->SetBorderBackgroundColor(CachedAccentColor);
	}

	if (!bIndicatorVisible) return;

	const FLinearColor DimBarColor(0.22f, 0.26f, 0.32f, 0.45f);
	for (int32 BarIndex = 0; BarIndex < 4; ++BarIndex)
	{
		if (SignalBarBorders[BarIndex].IsValid())
		{
			SignalBarBorders[BarIndex]->SetBorderBackgroundColor(
				BarIndex < CachedLitBarCount ? CachedAccentColor : DimBarColor);
		}
	}

	if (AlertBadgeBorder.IsValid())
	{
		AlertBadgeBorder->SetVisibility(bCachedAlertBadgeVisible ? EVisibility::HitTestInvisible : EVisibility::Collapsed);
		AlertBadgeBorder->SetBorderBackgroundColor(CachedAccentColor);
	}
	if (AlertBadgeTextBlock.IsValid())
	{
		const bool bIsCritical = (CachedLitBarCount <= 1);
		AlertBadgeTextBlock->SetColorAndOpacity(
			bIsCritical ? FLinearColor::White : FLinearColor(0.05f, 0.06f, 0.08f, 1.0f));
	}

	if (BadgeTextBlock.IsValid())
	{
		BadgeTextBlock->SetText(FText::FromString(CachedBadgeText));
		BadgeTextBlock->SetColorAndOpacity(CachedAccentColor);
	}
	if (MetricsTextBlock.IsValid())
	{
		MetricsTextBlock->SetText(FText::FromString(CachedMetricsText));
	}
}

void UMNA_NetHealthWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	CardCanvasSlot = nullptr;
	RootCanvas.Reset();
	OuterAccentBorder.Reset();
	for (int32 BarIndex = 0; BarIndex < 4; ++BarIndex)
	{
		SignalBarBorders[BarIndex].Reset();
	}
	AlertBadgeBorder.Reset();
	AlertBadgeTextBlock.Reset();
	BadgeTextBlock.Reset();
	MetricsTextBlock.Reset();
}

#undef LOCTEXT_NAMESPACE
