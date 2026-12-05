// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_WorldPingOverlayWidget.h"
#include "Actors/MNA_WorldPingActor.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MNA_WorldPingOverlayWidget"

UMNA_WorldPingOverlayWidget::UMNA_WorldPingOverlayWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

FMNA_PingScreenProjectionResult UMNA_WorldPingOverlayWidget::ComputePingEdgeProjection(
	const FVector& CameraLocation,
	const FRotator& CameraRotation,
	float HorizontalFOVDegrees,
	const FVector2D& ViewportSize,
	float EdgeMarginPx,
	const FVector& PingWorldLocation)
{
	FMNA_PingScreenProjectionResult Result;

	const float ViewW = FMath::Max(ViewportSize.X, 128.0f);
	const float ViewH = FMath::Max(ViewportSize.Y, 128.0f);
	const FVector2D Center(ViewW * 0.5f, ViewH * 0.5f);
	const float MaxAllowedMargin = FMath::Min(ViewW, ViewH) * 0.45f;
	const float Margin = FMath::Clamp(EdgeMarginPx, 8.0f, MaxAllowedMargin);

	const FRotationMatrix CamMatrix(CameraRotation);
	const FVector CamForward = CamMatrix.GetUnitAxis(EAxis::X);
	const FVector CamRight = CamMatrix.GetUnitAxis(EAxis::Y);
	const FVector CamUp = CamMatrix.GetUnitAxis(EAxis::Z);

	const FVector ToTarget = PingWorldLocation - CameraLocation;
	const float LocalX = FVector::DotProduct(ToTarget, CamForward);
	const float LocalY = FVector::DotProduct(ToTarget, CamRight);
	const float LocalZ = FVector::DotProduct(ToTarget, CamUp);

	const float HalfFOVRad = FMath::DegreesToRadians(FMath::Clamp(HorizontalFOVDegrees, 30.0f, 150.0f) * 0.5f);
	const float TanHalfFOV = FMath::Max(FMath::Tan(HalfFOVRad), 0.1f);
	const float FocalPx = (ViewW * 0.5f) / TanHalfFOV;

	if (LocalX > 1.0f)
	{
		const float ProjX = Center.X + (LocalY / LocalX) * FocalPx;
		const float ProjY = Center.Y - (LocalZ / LocalX) * FocalPx;

		// Separate true viewport bounds [0, ViewW] x [0, ViewH] from safe edge margin clamping to avoid border-band 2D/3D overlap
		if (ProjX >= 0.0f && ProjX <= ViewW && ProjY >= 0.0f && ProjY <= ViewH)
		{
			Result.bIsOffScreen = false;
			Result.bIsBehindCamera = false;
			Result.ClampedScreenPosition = FVector2D(ProjX, ProjY);
			const FVector2D Offset = Result.ClampedScreenPosition - Center;
			Result.ArrowAngleDegrees = Offset.IsNearlyZero() ? -90.0f : FMath::RadiansToDegrees(FMath::Atan2(Offset.Y, Offset.X));
			return Result;
		}
	}

	Result.bIsOffScreen = true;
	Result.bIsBehindCamera = (LocalX <= 1.0f);

	// LocalY (+Right) and -LocalZ (+Down) preserve accurate left/right/up/down hemisphere even when LocalX <= 0.
	FVector2D Dir2D(LocalY, -LocalZ);
	if (Dir2D.SizeSquared() < 1e-4f) Dir2D = FVector2D(0.0f, 1.0f);
	else Dir2D.Normalize();

	const float HalfW = FMath::Max(Center.X - Margin, 1.0f);
	const float HalfH = FMath::Max(Center.Y - Margin, 1.0f);
	const float ScaleX = FMath::Abs(Dir2D.X) > 1e-5f ? (HalfW / FMath::Abs(Dir2D.X)) : BIG_NUMBER;
	const float ScaleY = FMath::Abs(Dir2D.Y) > 1e-5f ? (HalfH / FMath::Abs(Dir2D.Y)) : BIG_NUMBER;
	const float RayT = FMath::Min(ScaleX, ScaleY);

	Result.ClampedScreenPosition = Center + Dir2D * RayT;
	Result.ArrowAngleDegrees = FMath::RadiansToDegrees(FMath::Atan2(Dir2D.Y, Dir2D.X));
	return Result;
}

FString UMNA_WorldPingOverlayWidget::ResolveDirectionalArrowGlyph(float AngleDegrees)
{
	float Normalized = FMath::Fmod(AngleDegrees + 360.0f + 22.5f, 360.0f);
	if (Normalized < 0.0f) Normalized += 360.0f;
	const int32 Octant = FMath::Clamp(FMath::FloorToInt(Normalized / 45.0f), 0, 7);
	switch (Octant)
	{
	case 0: return TEXT("▶");
	case 1: return TEXT("↘");
	case 2: return TEXT("▼");
	case 3: return TEXT("↙");
	case 4: return TEXT("◀");
	case 5: return TEXT("↖");
	case 6: return TEXT("▲");
	case 7: return TEXT("↗");
	default: return TEXT("▲");
	}
}

TSharedRef<SWidget> UMNA_WorldPingOverlayWidget::RebuildWidget()
{
	SAssignNew(RootCanvas, SConstraintCanvas);
	IndicatorSlots.Reset();
	IndicatorSlots.Reserve(MaxIndicatorSlots);

	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");

	for (int32 Index = 0; Index < MaxIndicatorSlots; ++Index)
	{
		FIndicatorSlotWidgets Entry;
		SConstraintCanvas::FSlot* CapturedSlot = nullptr;

		RootCanvas->AddSlot()
			.Anchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f))
			.Alignment(FVector2D(0.5f, 0.5f))
			.AutoSize(true)
			.Expose(CapturedSlot)
			[
				SAssignNew(Entry.PillBorder, SBorder)
				.Visibility(EVisibility::Collapsed)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.09f, 0.92f))
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SAssignNew(Entry.ArrowText, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
						.ColorAndOpacity(FLinearColor(0.12f, 0.84f, 1.0f, 1.0f))
						.Text(LOCTEXT("DefaultArrowGlyph", "▲"))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(Entry.LabelText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
							.ColorAndOpacity(FLinearColor(0.95f, 0.98f, 1.0f, 1.0f))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SAssignNew(Entry.DistanceText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
							.ColorAndOpacity(FLinearColor(0.78f, 0.86f, 0.95f, 1.0f))
						]
					]
				]
			];

		Entry.CanvasSlot = CapturedSlot;
		IndicatorSlots.Add(Entry);
	}

	bHasAnyVisibleIndicators = false;
	return RootCanvas.ToSharedRef();
}

void UMNA_WorldPingOverlayWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	RefreshIndicatorsNow();
}

void UMNA_WorldPingOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	RefreshIndicatorsNow();
}

void UMNA_WorldPingOverlayWidget::HideAllIndicatorSlots()
{
	if (!bHasAnyVisibleIndicators) return;
	for (FIndicatorSlotWidgets& Entry : IndicatorSlots)
	{
		if (Entry.PillBorder.IsValid()) Entry.PillBorder->SetVisibility(EVisibility::Collapsed);
	}
	bHasAnyVisibleIndicators = false;
}

void UMNA_WorldPingOverlayWidget::RefreshIndicatorsNow()
{
	LastVisibleIndicatorCount = 0;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableWorldPingSystem || !Config.bEnableWorldPingOffScreenIndicator)
	{
		HideAllIndicatorSlots();
		return;
	}

	APlayerController* OwningPC = GetOwningPlayer();
	UWorld* World = GetWorld();
	if (!IsValid(OwningPC) || !IsValid(World))
	{
		HideAllIndicatorSlots();
		return;
	}

	UMNA_LobbyStateComponent* LobbyState = CachedLobbyState.Get();
	if (!IsValid(LobbyState) || LobbyState->GetWorld() != World)
	{
		LobbyState = UMNA_LobbyStateComponent::Get(World);
		CachedLobbyState = LobbyState;
	}
	if (!IsValid(LobbyState))
	{
		HideAllIndicatorSlots();
		return;
	}

	const TArray<FMNA_WorldPingItem>& ActivePings = LobbyState->GetActiveWorldPings();
	if (ActivePings.IsEmpty())
	{
		HideAllIndicatorSlots();
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	OwningPC->GetPlayerViewPoint(CamLoc, CamRot);
	const float FOVDeg = IsValid(OwningPC->PlayerCameraManager) ? OwningPC->PlayerCameraManager->GetFOVAngle() : 90.0f;

	int32 ViewportX = 1920;
	int32 ViewportY = 1080;
	OwningPC->GetViewportSize(ViewportX, ViewportY);
	const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(OwningPC), 0.01f);
	const FVector2D SlateViewportSize(
		static_cast<float>(FMath::Max(ViewportX, 128)) / ViewportScale,
		static_cast<float>(FMath::Max(ViewportY, 128)) / ViewportScale);

	const UMNA_LobbyPlayerComponent* LocalLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(OwningPC);
	const bool bIsSpectating = (LocalLobbyComp && LocalLobbyComp->IsSpectating()) ||
		(IsValid(OwningPC->PlayerState) && OwningPC->PlayerState->IsOnlyASpectator());

	const APawn* DistanceRefPawn = nullptr;
	if (bIsSpectating)
	{
		const APawn* ViewTargetPawn = Cast<APawn>(OwningPC->GetViewTarget());
		if (IsValid(ViewTargetPawn) && ViewTargetPawn != OwningPC->GetPawn())
		{
			DistanceRefPawn = ViewTargetPawn;
		}
	}
	else
	{
		const APawn* OwnPawn = OwningPC->GetPawn();
		if (IsValid(OwnPawn)) DistanceRefPawn = OwnPawn;
	}

	int32 SlotWriteIdx = 0;
	for (const FMNA_WorldPingItem& Ping : ActivePings)
	{
		if (SlotWriteIdx >= IndicatorSlots.Num()) break;

		const FMNA_WorldPingTypeStyle Style = Config.ResolveWorldPingStyle(Ping.PingType);
		const FVector TargetWorldPos = FVector(Ping.WorldLocation) + FVector(0.0f, 0.0f, Style.LabelHeightOffset * 0.5f);
		const FMNA_PingScreenProjectionResult Proj = ComputePingEdgeProjection(
			CamLoc,
			CamRot,
			FOVDeg,
			SlateViewportSize,
			Config.WorldPingEdgeMarginPx,
			TargetWorldPos);

		if (!Proj.bIsOffScreen) continue;

		FIndicatorSlotWidgets& SlotEntry = IndicatorSlots[SlotWriteIdx++];
		LastVisibleIndicatorCount = SlotWriteIdx;
		if (!SlotEntry.PillBorder.IsValid() || !SlotEntry.CanvasSlot) continue;

		const float DistanceMeters = IsValid(DistanceRefPawn)
			? AMNA_WorldPingActor::ComputePingDistanceMetersForPawn(DistanceRefPawn, FVector(Ping.WorldLocation))
			: FVector::Dist(CamLoc, FVector(Ping.WorldLocation)) / 100.0f;

		const FVector2D PillDesired = SlotEntry.PillBorder->GetDesiredSize();
		const float HalfPillW = PillDesired.X > 1.0f ? (PillDesired.X * 0.5f) : 72.0f;
		const float HalfPillH = PillDesired.Y > 1.0f ? (PillDesired.Y * 0.5f) : 22.0f;
		const float MinX = HalfPillW + 8.0f;
		const float MaxX = FMath::Max(MinX, static_cast<float>(SlateViewportSize.X) - MinX);
		const float MinY = HalfPillH + 8.0f;
		const float MaxY = FMath::Max(MinY, static_cast<float>(SlateViewportSize.Y) - MinY);
		const float SafePosX = FMath::Clamp(static_cast<float>(Proj.ClampedScreenPosition.X), MinX, MaxX);
		const float SafePosY = FMath::Clamp(static_cast<float>(Proj.ClampedScreenPosition.Y), MinY, MaxY);

		SlotEntry.CanvasSlot->SetOffset(FMargin(SafePosX, SafePosY, 0.0f, 0.0f));

		const FString ArrowStr = ResolveDirectionalArrowGlyph(Proj.ArrowAngleDegrees);
		if (SlotEntry.LastArrowStr != ArrowStr)
		{
			SlotEntry.LastArrowStr = ArrowStr;
			SlotEntry.ArrowText->SetText(FText::FromString(ArrowStr));
		}
		SlotEntry.ArrowText->SetColorAndOpacity(Style.ThemeColor);

		if (SlotEntry.LastLabelStr != Style.DisplayLabel)
		{
			SlotEntry.LastLabelStr = Style.DisplayLabel;
			SlotEntry.LabelText->SetText(FText::FromString(Style.DisplayLabel));
		}
		SlotEntry.LabelText->SetColorAndOpacity(Style.ThemeColor);

		const FText DistanceLineText = FText::Format(
			LOCTEXT("PingDistanceAndSenderFormat", "{0}m · {1}"),
			FText::FromString(FString::Printf(TEXT("%.1f"), DistanceMeters)),
			FText::FromString(Ping.SenderNickname));
		const FString DistanceLineStr = DistanceLineText.ToString();
		if (SlotEntry.LastDistanceStr != DistanceLineStr)
		{
			SlotEntry.LastDistanceStr = DistanceLineStr;
			SlotEntry.DistanceText->SetText(DistanceLineText);
		}
		SlotEntry.PillBorder->SetVisibility(EVisibility::HitTestInvisible);
	}

	for (int32 UnusedIdx = SlotWriteIdx; UnusedIdx < IndicatorSlots.Num(); ++UnusedIdx)
	{
		if (IndicatorSlots[UnusedIdx].PillBorder.IsValid()) IndicatorSlots[UnusedIdx].PillBorder->SetVisibility(EVisibility::Collapsed);
	}
	bHasAnyVisibleIndicators = (SlotWriteIdx > 0);
}

void UMNA_WorldPingOverlayWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	IndicatorSlots.Reset();
	RootCanvas.Reset();
	bHasAnyVisibleIndicators = false;
}

#undef LOCTEXT_NAMESPACE
