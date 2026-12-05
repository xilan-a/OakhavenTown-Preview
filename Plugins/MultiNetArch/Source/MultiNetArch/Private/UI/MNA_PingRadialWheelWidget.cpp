// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_PingRadialWheelWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "GameFramework/PlayerController.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MNA_PingRadialWheelWidget"

namespace MNA_RadialWheel_Private
{
	static const FName RadialWheelInputLayerName(TEXT("MNA_PingRadialWheel"));
}

UMNA_PingRadialWheelWidget::UMNA_PingRadialWheelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::Collapsed);
}

EMNA_PingType UMNA_PingRadialWheelWidget::SectorIndexToPingType(int32 SectorIndex)
{
	switch (SectorIndex)
	{
	case 0: return EMNA_PingType::Location;
	case 1: return EMNA_PingType::Danger;
	case 2: return EMNA_PingType::Item;
	case 3: return EMNA_PingType::Help;
	case 4: return EMNA_PingType::Acknowledge;
	default: return EMNA_PingType::Location;
	}
}

bool UMNA_PingRadialWheelWidget::EvaluateRadialWheelSelection(
	const FVector2D& CursorDeltaFromCenter,
	float DeadzoneRadiusPx,
	EMNA_PingType& OutSelectedType,
	int32& OutSectorIndex)
{
	const float SafeDeadzone = FMath::Max(DeadzoneRadiusPx, 1.0f);
	if (CursorDeltaFromCenter.SizeSquared() < FMath::Square(SafeDeadzone))
	{
		OutSectorIndex = -1;
		OutSelectedType = EMNA_PingType::Location;
		return false;
	}

	const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(CursorDeltaFromCenter.Y, CursorDeltaFromCenter.X));
	// Shift so Top (-90 deg) maps to center of Sector 0 [0..72 deg) via +90 + 36 offset.
	float ClockwiseFromTop = FMath::Fmod(AngleDeg + 126.0f + 360.0f, 360.0f);
	if (ClockwiseFromTop < 0.0f) ClockwiseFromTop += 360.0f;

	OutSectorIndex = FMath::Clamp(FMath::FloorToInt(ClockwiseFromTop / 72.0f), 0, NumSectors - 1);
	OutSelectedType = SectorIndexToPingType(OutSectorIndex);
	return true;
}

TSharedRef<SWidget> UMNA_PingRadialWheelWidget::RebuildWidget()
{
	SAssignNew(WheelCanvas, SConstraintCanvas);
	SectorWidgets.Reset();
	SectorWidgets.SetNum(NumSectors);

	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	constexpr float OrbitRadiusPx = 168.0f;

	for (int32 SectorIdx = 0; SectorIdx < NumSectors; ++SectorIdx)
	{
		const float AngleRad = FMath::DegreesToRadians(-90.0f + static_cast<float>(SectorIdx) * 72.0f);
		const FVector2D OffsetPos(FMath::Cos(AngleRad) * OrbitRadiusPx, FMath::Sin(AngleRad) * OrbitRadiusPx);
		FSectorCardWidgets& Card = SectorWidgets[SectorIdx];

		WheelCanvas->AddSlot()
			.Anchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f))
			.Alignment(FVector2D(0.5f, 0.5f))
			.Offset(FMargin(OffsetPos.X, OffsetPos.Y, 0.0f, 0.0f))
			.AutoSize(true)
			[
				SNew(SBox)
				.WidthOverride(172.0f)
				[
					SAssignNew(Card.OuterAccentBorder, SBorder)
					.BorderImage(WhiteBrush)
					.BorderBackgroundColor(FLinearColor(0.20f, 0.30f, 0.42f, 0.85f))
					.Padding(FMargin(2.5f))
					[
						SAssignNew(Card.InnerFillBorder, SBorder)
						.BorderImage(WhiteBrush)
						.BorderBackgroundColor(FLinearColor(0.04f, 0.06f, 0.10f, 0.94f))
						.Padding(FMargin(10.0f, 8.0f))
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							.HAlign(HAlign_Center)
							[
								SAssignNew(Card.TitleText, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
								.Justification(ETextJustify::Center)
								.ColorAndOpacity(FLinearColor::White)
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.HAlign(HAlign_Center)
							.Padding(0.0f, 3.0f, 0.0f, 0.0f)
							[
								SAssignNew(Card.SubtitleText, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
								.Justification(ETextJustify::Center)
								.ColorAndOpacity(FLinearColor(0.78f, 0.86f, 0.94f, 1.0f))
							]
						]
					]
				]
			];
	}

	WheelCanvas->AddSlot()
		.Anchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f))
		.Alignment(FVector2D(0.5f, 0.5f))
		.Offset(FMargin(0.0f, 0.0f, 0.0f, 0.0f))
		.AutoSize(true)
		[
			SNew(SBox)
			.WidthOverride(196.0f)
			[
				SAssignNew(CenterHubBorder, SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.07f, 0.95f))
				.Padding(FMargin(12.0f, 10.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(CenterTitleText, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
						.Justification(ETextJustify::Center)
						.ColorAndOpacity(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(0.0f, 4.0f, 0.0f, 0.0f)
					[
						SAssignNew(CenterHintText, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						.Justification(ETextJustify::Center)
						.ColorAndOpacity(FLinearColor(0.74f, 0.83f, 0.92f, 1.0f))
					]
				]
			]
		];

	LastRenderedSectorIndex = -2;
	RefreshVisualState(true);
	return WheelCanvas.ToSharedRef();
}

void UMNA_PingRadialWheelWidget::NativeDestruct()
{
	if (bWheelOpen) CancelWheel();
	else RestoreTemporaryCursorState();
	Super::NativeDestruct();
}

void UMNA_PingRadialWheelWidget::OpenWheel(APlayerController* InOwningPC)
{
	if (bWheelOpen) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem || !Config.bEnableWorldPingRadialWheel) return;

	APlayerController* TargetPC = InOwningPC ? InOwningPC : GetOwningPlayer();
	CachedWheelPC = TargetPC;
	bPushedInputLayer = false;
	bTemporarilyShowedMouse = false;
	bTemporarilyIgnoredLook = false;
	AnchorMousePosition = FVector2D::ZeroVector;
	CurrentCursorDelta = FVector2D::ZeroVector;
	SelectedSectorIndex = -1;
	LastRenderedSectorIndex = -2;
	HoveredPingType = EMNA_PingType::Location;
	bWheelOpen = true;

	if (IsValid(TargetPC))
	{
		const bool bCursorAlreadyShown = TargetPC->bShowMouseCursor;
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(TargetPC))
		{
			ChatCtrl->PushUIInputLayer(
				MNA_RadialWheel_Private::RadialWheelInputLayerName,
				/*bUIOnly=*/false,
				/*bShowCursor=*/true,
				/*bIgnoreLook=*/true,
				/*bIgnoreMove=*/false);
			bPushedInputLayer = true;
		}
		else
		{
			if (!bCursorAlreadyShown)
			{
				TargetPC->SetShowMouseCursor(true);
				bTemporarilyShowedMouse = true;
			}
			TargetPC->SetIgnoreLookInput(true);
			bTemporarilyIgnoredLook = true;

			FInputModeGameAndUI InputMode;
			InputMode.SetHideCursorDuringCapture(false);
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			TargetPC->SetInputMode(InputMode);
		}

		int32 SizeX = 0;
		int32 SizeY = 0;
		TargetPC->GetViewportSize(SizeX, SizeY);
		if (SizeX > 0 && SizeY > 0)
		{
			if (!bCursorAlreadyShown)
			{
				TargetPC->SetMouseLocation(SizeX / 2, SizeY / 2);
			}

			float MouseX = 0.0f;
			float MouseY = 0.0f;
			if (TargetPC->GetMousePosition(MouseX, MouseY))
			{
				AnchorMousePosition = FVector2D(MouseX, MouseY);
			}
			else
			{
				AnchorMousePosition = FVector2D(SizeX * 0.5f, SizeY * 0.5f);
			}
		}
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
	RefreshVisualState(true);
}

void UMNA_PingRadialWheelWidget::UpdateCursorDelta(const FVector2D& InCursorDelta)
{
	CurrentCursorDelta = InCursorDelta;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	EvaluateRadialWheelSelection(CurrentCursorDelta, Config.WorldPingRadialDeadzonePx, HoveredPingType, SelectedSectorIndex);
	RefreshVisualState(false);
}

bool UMNA_PingRadialWheelWidget::CommitAndCloseWheel(EMNA_PingType& OutCommittedType)
{
	if (!bWheelOpen) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	int32 FinalSector = -1;
	EMNA_PingType FinalType = EMNA_PingType::Location;
	const bool bCommitted = EvaluateRadialWheelSelection(CurrentCursorDelta, Config.WorldPingRadialDeadzonePx, FinalType, FinalSector);

	bWheelOpen = false;
	SelectedSectorIndex = -1;
	LastRenderedSectorIndex = -2;
	RestoreTemporaryCursorState();
	SetVisibility(ESlateVisibility::Collapsed);

	if (bCommitted) OutCommittedType = FinalType;
	return bCommitted;
}

void UMNA_PingRadialWheelWidget::CancelWheel()
{
	if (!bWheelOpen) return;
	bWheelOpen = false;
	SelectedSectorIndex = -1;
	LastRenderedSectorIndex = -2;
	RestoreTemporaryCursorState();
	SetVisibility(ESlateVisibility::Collapsed);
}

void UMNA_PingRadialWheelWidget::RestoreTemporaryCursorState()
{
	if (APlayerController* PC = CachedWheelPC.Get())
	{
		if (bPushedInputLayer)
		{
			if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
			{
				ChatCtrl->PopUIInputLayer(MNA_RadialWheel_Private::RadialWheelInputLayerName);
			}
		}
		else
		{
			if (bTemporarilyIgnoredLook)
			{
				PC->SetIgnoreLookInput(false);
			}
			if (bTemporarilyShowedMouse)
			{
				PC->SetShowMouseCursor(false);
				PC->SetInputMode(FInputModeGameOnly());
			}
		}
	}
	bPushedInputLayer = false;
	bTemporarilyShowedMouse = false;
	bTemporarilyIgnoredLook = false;
	CachedWheelPC.Reset();
}

void UMNA_PingRadialWheelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!bWheelOpen) return;

	APlayerController* PC = CachedWheelPC.IsValid() ? CachedWheelPC.Get() : GetOwningPlayer();
	if (!IsValid(PC)) return;

	float CurX = 0.0f;
	float CurY = 0.0f;
	if (PC->GetMousePosition(CurX, CurY))
	{
		const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.01f);
		UpdateCursorDelta((FVector2D(CurX, CurY) - AnchorMousePosition) / ViewportScale);
	}
}

void UMNA_PingRadialWheelWidget::RefreshVisualState(bool bForceRefresh)
{
	if (!bForceRefresh && SelectedSectorIndex == LastRenderedSectorIndex) return;
	LastRenderedSectorIndex = SelectedSectorIndex;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();

	if (SelectedSectorIndex >= 0 && SelectedSectorIndex < NumSectors)
	{
		const FMNA_WorldPingTypeStyle ActiveStyle = Config.ResolveWorldPingStyle(HoveredPingType);
		CachedCenterTitle = ActiveStyle.DisplayLabel;
		CachedCenterHint = FText::Format(
			LOCTEXT("SelectedSectorHintFormat", "{0} · 松开立即标点"),
			FText::FromString(ActiveStyle.SubtitleText)).ToString();
		if (CenterTitleText.IsValid())
		{
			CenterTitleText->SetText(FText::FromString(CachedCenterTitle));
			CenterTitleText->SetColorAndOpacity(ActiveStyle.ThemeColor);
		}
	}
	else
	{
		CachedCenterTitle = LOCTEXT("DefaultCenterTitle", "战术标点轮盘").ToString();
		CachedCenterHint = LOCTEXT("DefaultCenterHint", "向四周滑动选择 · 中心松开取消").ToString();
		if (CenterTitleText.IsValid())
		{
			CenterTitleText->SetText(FText::FromString(CachedCenterTitle));
			CenterTitleText->SetColorAndOpacity(FLinearColor(0.90f, 0.95f, 1.0f, 1.0f));
		}
	}

	if (CenterHintText.IsValid()) CenterHintText->SetText(FText::FromString(CachedCenterHint));

	for (int32 SectorIdx = 0; SectorIdx < SectorWidgets.Num(); ++SectorIdx)
	{
		const EMNA_PingType SectorType = SectorIndexToPingType(SectorIdx);
		const FMNA_WorldPingTypeStyle Style = Config.ResolveWorldPingStyle(SectorType);
		const bool bIsSelected = (SectorIdx == SelectedSectorIndex);
		FSectorCardWidgets& Card = SectorWidgets[SectorIdx];

		if (Card.TitleText.IsValid())
		{
			Card.TitleText->SetText(FText::FromString(Style.DisplayLabel));
			Card.TitleText->SetColorAndOpacity(bIsSelected ? FLinearColor::White : Style.ThemeColor);
		}
		if (Card.SubtitleText.IsValid())
		{
			Card.SubtitleText->SetText(FText::FromString(Style.SubtitleText));
		}
		if (Card.OuterAccentBorder.IsValid())
		{
			FLinearColor BorderCol = Style.ThemeColor;
			BorderCol.A = bIsSelected ? 1.0f : 0.42f;
			Card.OuterAccentBorder->SetBorderBackgroundColor(BorderCol);
		}
		if (Card.InnerFillBorder.IsValid())
		{
			const FLinearColor FillCol = bIsSelected
				? FLinearColor(Style.ThemeColor.R * 0.28f, Style.ThemeColor.G * 0.28f, Style.ThemeColor.B * 0.28f, 0.97f)
				: FLinearColor(0.03f, 0.05f, 0.09f, 0.90f);
			Card.InnerFillBorder->SetBorderBackgroundColor(FillCol);
		}
	}
}

void UMNA_PingRadialWheelWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	RestoreTemporaryCursorState();
	SectorWidgets.Reset();
	CenterHubBorder.Reset();
	CenterTitleText.Reset();
	CenterHintText.Reset();
	WheelCanvas.Reset();
}

#undef LOCTEXT_NAMESPACE
