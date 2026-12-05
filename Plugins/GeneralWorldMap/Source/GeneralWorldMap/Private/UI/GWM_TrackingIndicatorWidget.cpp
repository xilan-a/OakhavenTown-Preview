// Copyright @Xilan

#include "UI/GWM_TrackingIndicatorWidget.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Settings/GWM_MapSettings.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/SlateBlueprintLibrary.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/PanelWidget.h"
#include "Components/CanvasPanelSlot.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Data/GWM_MapDataAsset.h"

void UGWM_TrackingIndicatorWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bHasAppliedClampedState = false;
	bIsIndicatorClamped = false;
	LastAppliedTargetName = FText::GetEmpty();
	LastAppliedDistanceText = FText::GetEmpty();

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
	{
		CanvasSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
		CanvasSlot->SetAlignment(FVector2D(0.5f, 0.5f));
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			CachedMapSubsystem = MapSub;
			MapSub->OnMapDataAssetChanged.AddUniqueDynamic(this, &UGWM_TrackingIndicatorWidget::HandleMapDataAssetChanged);
			ApplyPaddingFromDataAsset(MapSub->GetMapDataAsset());
		}

		if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
		{
			CachedTrackingSubsystem = TrackingSub;
			TrackingSub->OnPrimaryTargetChanged.AddUniqueDynamic(this, &UGWM_TrackingIndicatorWidget::HandlePrimaryTargetChanged);
			TrackingSub->OnTrackingStateChanged.AddUniqueDynamic(this, &UGWM_TrackingIndicatorWidget::HandleTrackingStateChanged);
			TrackingSub->OnTrackingSnapshotUpdated.AddUniqueDynamic(this, &UGWM_TrackingIndicatorWidget::HandleSnapshotUpdated);
		}
	}

	if (!ActiveConfigChangedHandle.IsValid())
	{
		ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_TrackingIndicatorWidget::HandleActiveConfigChanged);
	}

	RefreshIndicator();
}

void UGWM_TrackingIndicatorWidget::NativeDestruct()
{
	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (UGWM_MapManagerSubsystem* MapSub = CachedMapSubsystem.Get())
	{
		MapSub->OnMapDataAssetChanged.RemoveDynamic(this, &UGWM_TrackingIndicatorWidget::HandleMapDataAssetChanged);
	}
	CachedMapSubsystem.Reset();

	if (UGWM_TrackingSubsystem* TrackingSub = CachedTrackingSubsystem.Get())
	{
		TrackingSub->OnPrimaryTargetChanged.RemoveDynamic(this, &UGWM_TrackingIndicatorWidget::HandlePrimaryTargetChanged);
		TrackingSub->OnTrackingStateChanged.RemoveDynamic(this, &UGWM_TrackingIndicatorWidget::HandleTrackingStateChanged);
		TrackingSub->OnTrackingSnapshotUpdated.RemoveDynamic(this, &UGWM_TrackingIndicatorWidget::HandleSnapshotUpdated);
	}
	CachedTrackingSubsystem.Reset();

	Super::NativeDestruct();
}

void UGWM_TrackingIndicatorWidget::ApplyPaddingFromDataAsset(const UGWM_MapDataAsset* Asset)
{
	if (!Asset) return;
	if (Asset->IndicatorScreenEdgePadding.Left > 0.0f || Asset->IndicatorScreenEdgePadding.Top > 0.0f ||
		Asset->IndicatorScreenEdgePadding.Right > 0.0f || Asset->IndicatorScreenEdgePadding.Bottom > 0.0f)
	{
		ScreenPadding = Asset->IndicatorScreenEdgePadding;
	}
}

void UGWM_TrackingIndicatorWidget::HandleMapDataAssetChanged(UGWM_MapDataAsset* NewAsset)
{
	ApplyPaddingFromDataAsset(NewAsset);
}

void UGWM_TrackingIndicatorWidget::HandleActiveConfigChanged()
{
	RefreshIndicator();
}

void UGWM_TrackingIndicatorWidget::UpdateTargetTextsFromSubsystem()
{
	UGWM_TrackingSubsystem* TrackingSub = CachedTrackingSubsystem.Get();
	if (!TrackingSub) return;

	const FGWM_TrackingTarget& Target = TrackingSub->GetPrimaryTarget();
	if (TargetNameText && !Target.DisplayName.EqualTo(LastAppliedTargetName))
	{
		LastAppliedTargetName = Target.DisplayName;
		TargetNameText->SetText(LastAppliedTargetName);
	}

	const FGWM_TrackingSnapshot& Snapshot = TrackingSub->GetTrackingSnapshot();
	const FText FormattedDistance = UGWM_TrackingMath::FormatDistanceText(Snapshot.Distance);
	if (DistanceText && !FormattedDistance.EqualTo(LastAppliedDistanceText))
	{
		LastAppliedDistanceText = FormattedDistance;
		DistanceText->SetText(LastAppliedDistanceText);
	}
}

void UGWM_TrackingIndicatorWidget::ClearTargetTexts()
{
	LastAppliedTargetName = FText::GetEmpty();
	LastAppliedDistanceText = FText::GetEmpty();
	bHasAppliedClampedState = false;
	bIsIndicatorClamped = false;

	if (DistanceText) DistanceText->SetText(FText::GetEmpty());
	if (TargetNameText) TargetNameText->SetText(FText::GetEmpty());
}

void UGWM_TrackingIndicatorWidget::UpdateArrowAppearanceForClampedState(bool bClamped, float AngleDegrees)
{
	if (!bHasAppliedClampedState || bIsIndicatorClamped != bClamped)
	{
		bIsIndicatorClamped = bClamped;
		bHasAppliedClampedState = true;

		if (ArrowImage)
		{
			if (bIsIndicatorClamped && OffScreenArrowBrush.GetResourceObject() != nullptr)
			{
				ArrowImage->SetBrush(OffScreenArrowBrush);
			}
			else if (!bIsIndicatorClamped && OnScreenArrowBrush.GetResourceObject() != nullptr)
			{
				ArrowImage->SetBrush(OnScreenArrowBrush);
			}
		}

		OnClampedStateChanged(bIsIndicatorClamped);
	}

	if (ArrowImage)
	{
		ArrowImage->SetRenderTransformAngle(bClamped ? AngleDegrees : OnScreenArrowAngle);
	}
}

void UGWM_TrackingIndicatorWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!UGWM_MapSettings::GetActiveConfig().bEnablePrimaryTargetTracking) return;
	if (!CachedTrackingSubsystem.IsValid()) return;

	const EGWM_TrackingTargetState State = CachedTrackingSubsystem->GetTrackingState();
	if (State != EGWM_TrackingTargetState::Active && State != EGWM_TrackingTargetState::Reached) return;

	APlayerController* PC = GetOwningPlayer();
	if (!PC) return;

	const FGWM_TrackingTarget& Target = CachedTrackingSubsystem->GetPrimaryTarget();
	FGWM_ArrowLayout Layout;
	bool bIsClamped = false;

	const float ViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
	const float SafeScale = (ViewportScale > 0.001f) ? ViewportScale : 1.0f;

	// ScreenPadding 是以 Slate 逻辑单位配置的，将其转换为物理像素给 ProjectWorldToClampedScreen
	const FMargin ScaledPadding(
		ScreenPadding.Left * SafeScale,
		ScreenPadding.Top * SafeScale,
		ScreenPadding.Right * SafeScale,
		ScreenPadding.Bottom * SafeScale);

	if (UGWM_TrackingMath::ProjectWorldToClampedScreen(PC, Target.WorldLocation, ScaledPadding, Layout, bIsClamped))
	{
		// 1. 通过父容器 Geometry 转换局部坐标（兼顾分屏、SafeZone 与非全屏子画布），并支持直接 AddToViewport
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
		{
			FVector2D LocalPos = Layout.ScreenPosition / SafeScale;
			if (UPanelWidget* ParentPanel = GetParent())
			{
				const FGeometry& ParentGeom = ParentPanel->GetCachedGeometry();
				const FVector2D ParentSize = ParentGeom.GetLocalSize();
				if (ParentSize.X > 1.0f && ParentSize.Y > 1.0f)
				{
					// ProjectWorldToClampedScreen 返回本地玩家子视口坐标；转换为整视口像素坐标再交由 ScreenToWidgetLocal 映射（兼容分屏与 SafeZone）
					FVector2D FullViewportScreenPos = Layout.ScreenPosition;
					if (const ULocalPlayer* LP = PC->GetLocalPlayer())
					{
						int32 FullSizeX = 0, FullSizeY = 0;
						PC->GetViewportSize(FullSizeX, FullSizeY);
						if (FullSizeX > 0 && FullSizeY > 0 && FMath::IsFinite(LP->Origin.X) && FMath::IsFinite(LP->Origin.Y))
						{
							FullViewportScreenPos.X += LP->Origin.X * static_cast<double>(FullSizeX);
							FullViewportScreenPos.Y += LP->Origin.Y * static_cast<double>(FullSizeY);
						}
					}

					FVector2D ConvertedLocal = FVector2D::ZeroVector;
					USlateBlueprintLibrary::ScreenToWidgetLocal(this, ParentGeom, FullViewportScreenPos, ConvertedLocal);

					const float MinX = FMath::Max(0.0f, ScreenPadding.Left);
					const float MaxX = ParentSize.X - FMath::Max(0.0f, ScreenPadding.Right);
					const float MinY = FMath::Max(0.0f, ScreenPadding.Top);
					const float MaxY = ParentSize.Y - FMath::Max(0.0f, ScreenPadding.Bottom);

					const float ClampedX = (MinX <= MaxX) ? FMath::Clamp(ConvertedLocal.X, MinX, MaxX) : (ParentSize.X * 0.5f);
					const float ClampedY = (MinY <= MaxY) ? FMath::Clamp(ConvertedLocal.Y, MinY, MaxY) : (ParentSize.Y * 0.5f);

					if (!FMath::IsNearlyEqual(ClampedX, ConvertedLocal.X, 0.5f) || !FMath::IsNearlyEqual(ClampedY, ConvertedLocal.Y, 0.5f))
					{
						bIsClamped = true;
						const FVector2D CenterDir = FVector2D(ClampedX, ClampedY) - (ParentSize * 0.5f);
						if (!CenterDir.IsNearlyZero())
						{
							Layout.AngleDegrees = FMath::RadiansToDegrees(FMath::Atan2(CenterDir.Y, CenterDir.X));
						}
					}
					LocalPos = FVector2D(ClampedX, ClampedY);
				}
			}
			CanvasSlot->SetPosition(LocalPos);
		}
		else if (IsInViewport())
		{
			SetAlignmentInViewport(FVector2D(0.5f, 0.5f));
			SetPositionInViewport(Layout.ScreenPosition, true);
		}

		// 2. 消费 bIsClamped 切换屏内/屏外箭头形态与朝向（文本更新由快照/目标回调驱动，避免每帧重复格式化）
		UpdateArrowAppearanceForClampedState(bIsClamped, Layout.AngleDegrees);
	}
}

void UGWM_TrackingIndicatorWidget::RefreshIndicator()
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnablePrimaryTargetTracking || !CachedTrackingSubsystem.IsValid())
	{
		ClearTargetTexts();
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const EGWM_TrackingTargetState State = CachedTrackingSubsystem->GetTrackingState();
	HandleTrackingStateChanged(State, State);
}

void UGWM_TrackingIndicatorWidget::HandlePrimaryTargetChanged(const FGWM_TrackableId& NewTargetId)
{
	RefreshIndicator();
}

void UGWM_TrackingIndicatorWidget::HandleTrackingStateChanged(EGWM_TrackingTargetState NewState, EGWM_TrackingTargetState OldState)
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnablePrimaryTargetTracking)
	{
		ClearTargetTexts();
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	switch (NewState)
	{
	case EGWM_TrackingTargetState::Active:
		UpdateTargetTextsFromSubsystem();
		SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		break;
	case EGWM_TrackingTargetState::Reached:
		UpdateTargetTextsFromSubsystem();
		SetVisibility(bHideWhenReached ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
		break;
	case EGWM_TrackingTargetState::Invalid:
	case EGWM_TrackingTargetState::Unresolved:
	case EGWM_TrackingTargetState::Hidden:
	case EGWM_TrackingTargetState::Completed:
	default:
		ClearTargetTexts();
		if (bHideWhenUnavailable) SetVisibility(ESlateVisibility::Collapsed);
		break;
	}
}

void UGWM_TrackingIndicatorWidget::HandleSnapshotUpdated(const FGWM_TrackingSnapshot& Snapshot)
{
	if (!UGWM_MapSettings::GetActiveConfig().bEnablePrimaryTargetTracking) return;

	if (Snapshot.State != EGWM_TrackingTargetState::Active && Snapshot.State != EGWM_TrackingTargetState::Reached)
	{
		ClearTargetTexts();
		return;
	}

	const FText FormattedDistance = UGWM_TrackingMath::FormatDistanceText(Snapshot.Distance);
	if (DistanceText && !FormattedDistance.EqualTo(LastAppliedDistanceText))
	{
		LastAppliedDistanceText = FormattedDistance;
		DistanceText->SetText(LastAppliedDistanceText);
	}

	if (UGWM_TrackingSubsystem* TrackingSub = CachedTrackingSubsystem.Get())
	{
		const FText& DisplayName = TrackingSub->GetPrimaryTarget().DisplayName;
		if (TargetNameText && !DisplayName.EqualTo(LastAppliedTargetName))
		{
			LastAppliedTargetName = DisplayName;
			TargetNameText->SetText(LastAppliedTargetName);
		}
	}
}
