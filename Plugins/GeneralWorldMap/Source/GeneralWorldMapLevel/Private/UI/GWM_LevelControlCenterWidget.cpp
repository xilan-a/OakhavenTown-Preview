// Copyright @Xilan. Showcase Level & QA Testbed Full-Screen Control Center Widget.

#include "UI/GWM_LevelControlCenterWidget.h"
#include "UI/GWM_LevelRuntimeWidgets.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "Framework/GWM_LevelCharacter.h"
#include "Actors/GWM_LevelTestActors.h"
#include "Utils/GWM_LevelTags.h"
#include "EngineUtils.h"
#include "UI/GWM_CompassBarWidget.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Types/GWM_Tags.h"
#include "Data/GWM_MapDataAsset.h"
#include "Solvers/GWM_TrackingMath.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/CheckBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/ScrollBox.h"
#include "Components/Spacer.h"
#include "Styling/CoreStyle.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

UGWM_LevelControlCenterWidget::UGWM_LevelControlCenterWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

UGWM_LevelControlCenterWidget* UGWM_LevelControlCenterWidget::FindForLocalPlayer(const UObject* WorldContextObject)
{
	if (!WorldContextObject || !GEngine) return nullptr;

	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
	if (!World) return nullptr;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(It->Get()))
		{
			if (LevelPC->IsLocalController()) return LevelPC->GetControlCenterWidget();
		}
	}
	return nullptr;
}

APlayerController* UGWM_LevelControlCenterWidget::ResolveLocalPlayerController() const
{
	if (APlayerController* OwningPC = GetOwningPlayer()) return OwningPC;

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PC = It->Get())
		{
			if (PC->IsLocalController()) return PC;
		}
	}
	return nullptr;
}

FText UGWM_LevelControlCenterWidget::FormatQuestPaletteText(int32 SlotIndex)
{
	const int32 PaletteCount = FMath::Max(1, UGWM_QuestTrackingSubsystem::GetQuestPaletteCount());
	const int32 ClampedSlot = FMath::Clamp(SlotIndex, 0, PaletteCount - 1);
	const FText ColorName = UGWM_QuestTrackingSubsystem::GetQuestPaletteColorName(ClampedSlot);
	return FText::Format(LOCTEXT("QuestPaletteValueFmt", "{0}: {1}"), FText::AsNumber(ClampedSlot), ColorName);
}

FText UGWM_LevelControlCenterWidget::FormatQuestStageText(int32 StageOverride)
{
	if (StageOverride <= 0) return LOCTEXT("QuestStageAutoVal", "Auto (0)");
	return FText::Format(LOCTEXT("QuestStageNumberFmt", "Stage {0}"), FText::AsNumber(StageOverride));
}

void UGWM_LevelControlCenterWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 同步小地图实际默认视角模式，保证控制中心勾选框与小地图一致
	if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelMiniMapWidget* MiniMap = LevelPC->GetMiniMapWidget())
		{
			bInstanceCameraUpMode = MiniMap->IsCameraUpMode();
			if (CameraUpCheckBox) CameraUpCheckBox->SetIsChecked(bInstanceCameraUpMode);
		}
	}

	TelemetryUpdateAccumulator = TelemetryUpdateInterval;
}

void UGWM_LevelControlCenterWidget::NativeDestruct()
{
	Super::NativeDestruct();
}

void UGWM_LevelControlCenterWidget::ToggleControlCenter()
{
	const bool bIsVisible = (GetVisibility() == ESlateVisibility::Visible || GetVisibility() == ESlateVisibility::SelfHitTestInvisible);
	if (bIsVisible)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		if (APlayerController* PC = GetOwningPlayer())
		{
			FInputModeGameOnly InputMode;
			PC->SetInputMode(InputMode);
			PC->bShowMouseCursor = false;
		}
	}
	else
	{
		SetVisibility(ESlateVisibility::Visible);
		TelemetryUpdateAccumulator = TelemetryUpdateInterval;
		LastTelemetryString.Reset();
		if (APlayerController* PC = GetOwningPlayer())
		{
			FInputModeGameAndUI InputMode;
			InputMode.SetWidgetToFocus(TakeWidget());
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(InputMode);
			PC->bShowMouseCursor = true;
		}
	}

	if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->UpdateHUDHotkeyTipVisibility();
	}
}

void UGWM_LevelControlCenterWidget::TeleportPlayerTo(const FVector& TargetLocation, float TargetYaw)
{
	if (AGWM_LevelPlayerController* LevelPC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		LevelPC->Server_TeleportPlayerTo(TargetLocation, FRotator(0.0f, TargetYaw, 0.0f));
		SetStatusText(FText::Format(
			LOCTEXT("StatusRequestedTeleport", "Requested Teleport to Location ({0}, {1}, {2})"),
			FText::AsNumber(FMath::RoundToInt(TargetLocation.X)),
			FText::AsNumber(FMath::RoundToInt(TargetLocation.Y)),
			FText::AsNumber(FMath::RoundToInt(TargetLocation.Z))));
		return;
	}

	APlayerController* PC = ResolveLocalPlayerController();
	if (!PC) return;

	APawn* Pawn = PC->GetPawn();
	if (!Pawn) return;
	if (!Pawn->HasAuthority())
	{
		SetStatusText(LOCTEXT("StatusTeleportRequiresAuthority", "Teleport fallback ignored: requires server authority."));
		return;
	}

	Pawn->TeleportTo(TargetLocation, FRotator(0.0f, TargetYaw, 0.0f));
	SetStatusText(FText::Format(
		LOCTEXT("StatusTeleportedTo", "Teleported to Location ({0}, {1}, {2})"),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.X)),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.Y)),
		FText::AsNumber(FMath::RoundToInt(TargetLocation.Z))));
}

void UGWM_LevelControlCenterWidget::SetStatusText(const FText& InText)
{
	if (!StatusText) return;
	StatusText->SetText(InText);
}

void UGWM_LevelControlCenterWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!TelemetryText) return;

	const ESlateVisibility CurrentVisibility = GetVisibility();
	if (CurrentVisibility == ESlateVisibility::Collapsed || CurrentVisibility == ESlateVisibility::Hidden) return;

	TelemetryUpdateAccumulator += InDeltaTime;
	if (TelemetryUpdateAccumulator < TelemetryUpdateInterval) return;
	TelemetryUpdateAccumulator = 0.0f;

	UWorld* World = GetWorld();
	if (!World) return;

	APlayerController* PC = ResolveLocalPlayerController();

	FVector PlayerLoc = FVector::ZeroVector;
	float PlayerYaw = 0.0f;
	if (PC && PC->GetPawn())
	{
		PlayerLoc = PC->GetPawn()->GetActorLocation();
		PlayerYaw = PC->GetPawn()->GetActorRotation().Yaw;
	}

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>();

	FVector2D PlayerUV = FVector2D::ZeroVector;
	int32 RegisteredPOIsCount = 0;
	int32 CustomMarkersCount = 0;
	FString UnlockedRegionsStr;

	if (MapSub)
	{
		PlayerUV = MapSub->ConvertWorldToNormalized2D(PlayerLoc);
		// 使用零拷贝缓存引用计数，避免每帧分配复制完整注册表
		RegisteredPOIsCount = MapSub->GetRegisteredPOICache().Num();
		CustomMarkersCount = MapSub->GetVisibleCustomMarkerCache().Num();

		const TArray<FGameplayTag> Regions = MapSub->GetUnlockedRegionsSnapshot();
		for (int32 Index = 0; Index < Regions.Num(); ++Index)
		{
			if (Index > 0) UnlockedRegionsStr += TEXT(", ");
			UnlockedRegionsStr += Regions[Index].ToString();
		}
	}
	if (UnlockedRegionsStr.IsEmpty()) UnlockedRegionsStr = TEXT("None");

	FString TargetInfo = TEXT("No Target");
	if (TrackingSub)
	{
		const FGWM_TrackingSnapshot& Snapshot = TrackingSub->GetTrackingSnapshot();
		const UEnum* StateEnum = StaticEnum<EGWM_TrackingTargetState>();
		const FString StateStr = StateEnum ? StateEnum->GetNameStringByValue(static_cast<int64>(Snapshot.State)) : TEXT("Unknown");
		FGWM_TrackingTarget Target;
		FString TargetNameStr = TEXT("None");
		if (TrackingSub->ResolveTarget(Snapshot.TargetId, Target))
		{
			TargetNameStr = Target.DisplayName.ToString();
		}
		else if (Snapshot.TargetId.SemanticTag.IsValid())
		{
			TargetNameStr = Snapshot.TargetId.SemanticTag.ToString();
		}
		else if (!Snapshot.TargetId.ExternalId.IsNone())
		{
			TargetNameStr = Snapshot.TargetId.ExternalId.ToString();
		}
		TargetInfo = FString::Printf(TEXT("[%s] %s (%.1f m)"), *StateStr, *TargetNameStr, Snapshot.Distance * 0.01f);
	}

	const FString TelemetryString = FString::Printf(
		TEXT("Player: (%.0f, %.0f, %.0f) | UV: (%.3f, %.3f) | Yaw: %.1f deg | Zoom Speed: %.1f | Pan Speed: %.1f\nTracking: %s | POIs: %d | Markers: %d | Unlocked Regions: %s"),
		PlayerLoc.X, PlayerLoc.Y, PlayerLoc.Z,
		PlayerUV.X, PlayerUV.Y,
		PlayerYaw,
		InstanceZoomSpeed, InstancePanSpeed,
		*TargetInfo,
		RegisteredPOIsCount,
		CustomMarkersCount,
		*UnlockedRegionsStr
	);

	if (TelemetryString != LastTelemetryString)
	{
		LastTelemetryString = TelemetryString;
		TelemetryText->SetText(FText::FromString(TelemetryString));
	}
}

// --- 瞬移回调 ---
void UGWM_LevelControlCenterWidget::HandleTeleportHub()   { TeleportPlayerTo(FVector(0.0f, 0.0f, 120.0f), 0.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone1() { TeleportPlayerTo(FVector(3120.0f, -310.0f, 120.0f), 0.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone2() { TeleportPlayerTo(FVector(5150.0f, 5150.0f, 120.0f), 45.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone3() { TeleportPlayerTo(FVector(0.0f, 3880.0f, 120.0f), 90.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone4() { TeleportPlayerTo(FVector(-5300.0f, 5300.0f, 120.0f), 135.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone5() { TeleportPlayerTo(FVector(-3680.0f, 0.0f, 120.0f), 180.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone6() { TeleportPlayerTo(FVector(4400.0f, -4400.0f, 120.0f), 315.0f); }
void UGWM_LevelControlCenterWidget::HandleTeleportZone7() { TeleportPlayerTo(FVector(0.0f, -2880.0f, 120.0f), 270.0f); }
// 对齐展区 1 真实高空瞭望塔顶面 (4000, 1200, Z=600 实心 5m×5m 平台，角色安全落点 Z=720)
void UGWM_LevelControlCenterWidget::HandleTeleportZone8() { TeleportPlayerTo(FVector(4000.0f, 1200.0f, 720.0f), 225.0f); }

void UGWM_LevelControlCenterWidget::HandleSwitchTab(int32 TabIndex)
{
	if (!TabSwitcher) return;
	TabSwitcher->SetActiveWidgetIndex(TabIndex);
}

// --- Tab 0 回调 ---
void UGWM_LevelControlCenterWidget::HandleZoomSpeedChanged(float NewValue)
{
	InstanceZoomSpeed = NewValue;
	if (TextZoomSpeedVal) TextZoomSpeedVal->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget()) WorldMap->SetZoomSpeed(NewValue);
	}
}

void UGWM_LevelControlCenterWidget::HandlePanSpeedChanged(float NewValue)
{
	InstancePanSpeed = NewValue;
	if (TextPanSpeedVal) TextPanSpeedVal->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget()) WorldMap->SetPanSpeed(NewValue);
	}
}

void UGWM_LevelControlCenterWidget::HandleBoundsClampingChanged(bool bIsChecked)
{
	bInstanceBoundsClamping = bIsChecked;
	SetStatusText(bIsChecked
		? LOCTEXT("StatusBoundsClampOn", "Viewport Bounds Clamping: Enabled")
		: LOCTEXT("StatusBoundsClampOff", "Viewport Bounds Clamping: Disabled"));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget()) WorldMap->SetBoundsClamping(bIsChecked);
		if (UGWM_LevelMiniMapWidget* MiniMap = PC->GetMiniMapWidget()) MiniMap->SetEnableEdgeClamping(bIsChecked);
	}
}

void UGWM_LevelControlCenterWidget::HandleCameraUpModeChanged(bool bIsChecked)
{
	bInstanceCameraUpMode = bIsChecked;
	SetStatusText(bIsChecked
		? LOCTEXT("StatusMiniMapCameraUp", "MiniMap Rotation Mode: Camera-Up (视角朝上)")
		: LOCTEXT("StatusMiniMapNorthUp", "MiniMap Rotation Mode: North-Up (正北朝上)"));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelMiniMapWidget* MiniMap = PC->GetMiniMapWidget()) MiniMap->SetCameraUp(bIsChecked);
	}
}

void UGWM_LevelControlCenterWidget::HandleOpenWorldMapClicked()
{
	ToggleControlCenter();
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (!PC->IsWorldMapOpen()) PC->ToggleWorldMap();
	}
	SetStatusText(LOCTEXT("StatusSwitchedToWorldMap", "Switched from Control Center to World Map."));
}

// --- Tab 1 回调 ---
void UGWM_LevelControlCenterWidget::HandleClusterThresholdChanged(float NewValue)
{
	InstanceClusterThreshold = NewValue;
	if (TextClusterThresholdVal) TextClusterThresholdVal->SetText(FText::FromString(FString::Printf(TEXT("%.0f px"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget()) WorldMap->SetClusterDistanceThreshold(NewValue);
	}
}

void UGWM_LevelControlCenterWidget::HandleSemanticZoomChanged(bool bIsChecked)
{
	bInstanceSemanticZoom = bIsChecked;
	SetStatusText(bIsChecked
		? LOCTEXT("StatusSemanticZoomOn", "Semantic Zoom Filtering: Enabled")
		: LOCTEXT("StatusSemanticZoomOff", "Semantic Zoom Filtering: Disabled"));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget()) WorldMap->SetEnableSemanticZoom(bIsChecked);
	}
}

void UGWM_LevelControlCenterWidget::HandleElevationThresholdChanged(float NewValue)
{
	InstanceElevationThreshold = NewValue;
	if (TextElevationThresholdVal) TextElevationThresholdVal->SetText(FText::FromString(FString::Printf(TEXT("%.0f cm"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_CompassBarWidget* Compass = PC->GetCompassBarWidget()) Compass->SetElevationThreshold(NewValue);
		if (UGWM_LevelMiniMapWidget* MiniMap = PC->GetMiniMapWidget()) MiniMap->SetElevationThreshold(NewValue);
	}
}

// --- Tab 2 回调 ---
void UGWM_LevelControlCenterWidget::HandleFogFadeSpeedChanged(float NewValue)
{
	InstanceFogFadeSpeed = NewValue;
	if (TextFogFadeSpeedVal) TextFogFadeSpeedVal->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget())
		{
			for (UGWM_MapTileWidget* TileWidget : WorldMap->GeneratedTileWidgets)
			{
				if (UGWM_LevelMapTileWidget* LevelTile = Cast<UGWM_LevelMapTileWidget>(TileWidget)) LevelTile->SetFadeSpeed(NewValue);
			}
		}
		if (UGWM_LevelMiniMapWidget* MiniMap = PC->GetMiniMapWidget())
		{
			for (UGWM_MapTileWidget* TileWidget : MiniMap->GeneratedTileWidgets)
			{
				if (UGWM_LevelMapTileWidget* LevelTile = Cast<UGWM_LevelMapTileWidget>(TileWidget)) LevelTile->SetFadeSpeed(NewValue);
			}
		}
	}
}

void UGWM_LevelControlCenterWidget::HandleLockedFogAmountChanged(float NewValue)
{
	InstanceLockedFogAmount = NewValue;
	if (TextLockedFogAmountVal) TextLockedFogAmountVal->SetText(FText::FromString(FString::Printf(TEXT("%.2f"), NewValue)));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		if (UGWM_LevelWorldMapWidget* WorldMap = PC->GetWorldMapWidget())
		{
			for (UGWM_MapTileWidget* TileWidget : WorldMap->GeneratedTileWidgets)
			{
				if (UGWM_LevelMapTileWidget* LevelTile = Cast<UGWM_LevelMapTileWidget>(TileWidget))
				{
					LevelTile->SetLockedFog(NewValue);
					LevelTile->RefreshFogState(true);
				}
			}
		}
		if (UGWM_LevelMiniMapWidget* MiniMap = PC->GetMiniMapWidget())
		{
			for (UGWM_MapTileWidget* TileWidget : MiniMap->GeneratedTileWidgets)
			{
				if (UGWM_LevelMapTileWidget* LevelTile = Cast<UGWM_LevelMapTileWidget>(TileWidget))
				{
					LevelTile->SetLockedFog(NewValue);
					LevelTile->RefreshFogState(true);
				}
			}
		}
	}
}

void UGWM_LevelControlCenterWidget::HandleUnlockSnowMountain()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_UnlockRegion(GWM_Tags::Map::Region::SnowMountain.GetTag());
		SetStatusText(LOCTEXT("StatusReqUnlockSnow", "Requested Unlock Region: Map.Region.SnowMountain"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusUnlockRequiresAuth", "Unlock Region fallback ignored: requires server authority."));
		return;
	}
	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	MapSub->UnlockRegion(GWM_Tags::Map::Region::SnowMountain);
	SetStatusText(LOCTEXT("StatusUnlockedSnow", "Unlocked Region: Map.Region.SnowMountain"));
}

void UGWM_LevelControlCenterWidget::HandleUnlockRuins()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_UnlockRegion(GWM_Tags::Map::Region::Ruins.GetTag());
		SetStatusText(LOCTEXT("StatusReqUnlockRuins", "Requested Unlock Region: Map.Region.Ruins"));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusUnlockRequiresAuth", "Unlock Region fallback ignored: requires server authority."));
		return;
	}
	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	MapSub->UnlockRegion(GWM_Tags::Map::Region::Ruins);
	SetStatusText(LOCTEXT("StatusUnlockedRuins", "Unlocked Region: Map.Region.Ruins"));
}

void UGWM_LevelControlCenterWidget::HandleUnlockAllFog()
{
	const FGameplayTag AllRegions[3] = {
		GWM_Tags::Map::Region::MainIsland.GetTag(),
		GWM_Tags::Map::Region::SnowMountain.GetTag(),
		GWM_Tags::Map::Region::Ruins.GetTag()
	};

	UWorld* World = GetWorld();
	UGWM_MapManagerSubsystem* MapSub = World ? World->GetSubsystem<UGWM_MapManagerSubsystem>() : nullptr;

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		// 本端具备权威（Standalone / ListenServer Host）时合并为一次批量解锁与单次 Toast，避免连发 3 次 RPC 互覆提示
		if (PC->HasAuthority())
		{
			int32 NewlyUnlockedCount = 0;
			if (UGWM_MapPlayerProxyComponent* Proxy = PC->GetPlayerProxyComponent())
			{
				for (const FGameplayTag& RegionTag : AllRegions)
				{
					if (Proxy->UnlockRegionForOwner(RegionTag)) ++NewlyUnlockedCount;
				}
			}
			else if (MapSub)
			{
				for (const FGameplayTag& RegionTag : AllRegions)
				{
					if (!MapSub->IsRegionUnlocked(RegionTag))
					{
						MapSub->UnlockRegion(RegionTag);
						++NewlyUnlockedCount;
					}
				}
			}

			const FText SummaryText = (NewlyUnlockedCount > 0)
				? LOCTEXT("StatusUnlockedAllRegions", "Unlocked All Regions (MainIsland, SnowMountain, Ruins).")
				: LOCTEXT("StatusAllRegionsAlreadyUnlocked", "All Regions are already unlocked.");
			SetStatusText(SummaryText);
			if (UGWM_LevelHUDWidget* HUD = PC->GetHUDWidget()) HUD->ShowActionToast(SummaryText.ToString());
			return;
		}

		// 远端客户端：仅对尚未解锁的区域发起请求，避免无谓重发与多条 Toast 覆盖
		int32 SentCount = 0;
		for (const FGameplayTag& RegionTag : AllRegions)
		{
			if (MapSub && MapSub->IsRegionUnlocked(RegionTag)) continue;
			PC->Server_UnlockRegion(RegionTag);
			++SentCount;
		}

		SetStatusText(SentCount > 0
			? LOCTEXT("StatusReqUnlockAllRegions", "Requested Unlock All Remaining Regions (MainIsland, SnowMountain, Ruins).")
			: LOCTEXT("StatusAllRegionsAlreadyUnlocked", "All Regions are already unlocked."));
		return;
	}

	if (!World || !MapSub) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusUnlockRequiresAuth", "Unlock Region fallback ignored: requires server authority."));
		return;
	}

	for (const FGameplayTag& RegionTag : AllRegions)
	{
		MapSub->UnlockRegion(RegionTag);
	}
	SetStatusText(LOCTEXT("StatusUnlockedAllRegions", "Unlocked All Regions (MainIsland, SnowMountain, Ruins)."));
}

void UGWM_LevelControlCenterWidget::HandleResetAllFog()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_ResetAllRegions();
		SetStatusText(LOCTEXT("StatusReqResetAllFog", "Requested Reset All Fog."));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusResetFogRequiresAuth", "Reset Fog fallback ignored: requires server authority."));
		return;
	}
	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	MapSub->ReplaceUnlockedRegions(TArray<FGameplayTag>());
	SetStatusText(LOCTEXT("StatusResetAllFog", "Reset All Fog: Replaced UnlockedRegions with empty list."));
}

// --- Tab 3 回调 ---
void UGWM_LevelControlCenterWidget::HandleQuestPaletteIndexChanged(float NewValue)
{
	const int32 PaletteCount = FMath::Max(1, UGWM_QuestTrackingSubsystem::GetQuestPaletteCount());
	const int32 NewIndex = FMath::Clamp(FMath::RoundToInt(NewValue), 0, PaletteCount - 1);
	const bool bChanged = (NewIndex != InstanceQuestPaletteIndex);
	InstanceQuestPaletteIndex = NewIndex;

	const FText PaletteDisplayText = FormatQuestPaletteText(InstanceQuestPaletteIndex);
	const FLinearColor PaletteColor = UGWM_QuestTrackingSubsystem::GetQuestPaletteColor(InstanceQuestPaletteIndex);
	if (TextQuestPaletteVal)
	{
		TextQuestPaletteVal->SetText(PaletteDisplayText);
		TextQuestPaletteVal->SetColorAndOpacity(FSlateColor(PaletteColor));
	}

	if (!bChanged) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->SetQuestVisualOverride(InstanceQuestPaletteIndex, InstanceQuestStageOverride);
		}
	}
	SetStatusText(FText::Format(LOCTEXT("StatusUpdatedQuestPalette", "Updated KCD2 Quest Palette Offset to {0}."), PaletteDisplayText));
}

void UGWM_LevelControlCenterWidget::HandleQuestStageOverrideChanged(float NewValue)
{
	const int32 NewStage = FMath::Clamp(FMath::RoundToInt(NewValue), 0, 10);
	const bool bChanged = (NewStage != InstanceQuestStageOverride);
	InstanceQuestStageOverride = NewStage;

	const FText StageDisplayText = FormatQuestStageText(InstanceQuestStageOverride);
	if (TextQuestStageVal) TextQuestStageVal->SetText(StageDisplayText);

	if (!bChanged) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>())
		{
			QuestSub->SetQuestVisualOverride(InstanceQuestPaletteIndex, InstanceQuestStageOverride);
		}
	}
	SetStatusText(FText::Format(LOCTEXT("StatusUpdatedQuestStage", "Updated Active Quest Stage Override to {0}."), StageDisplayText));
}

void UGWM_LevelControlCenterWidget::HandleTriggerDynamicLookup()
{
	UWorld* World = GetWorld();
	if (!World) return;
	UGWM_QuestTrackingSubsystem* QuestSub = World->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (!QuestSub) return;

	QuestSub->ForceRefresh();
	SetStatusText(LOCTEXT("StatusTriggeredDynamicLookup", "Triggered QuestTrackingSubsystem ForceRefresh()."));
}

// --- Tab 4 回调 ---
void UGWM_LevelControlCenterWidget::HandleFastTravelCooldownPreview(float NewValue)
{
	InstanceFastTravelCooldown = FMath::Clamp(NewValue, 0.0f, 5.0f);
	if (TextFastTravelCooldownVal) TextFastTravelCooldownVal->SetText(FText::FromString(FString::Printf(TEXT("%.1f s"), InstanceFastTravelCooldown)));
}

void UGWM_LevelControlCenterWidget::HandleFastTravelCooldownCommit()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_SetFastTravelCooldown(InstanceFastTravelCooldown);
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		if (UGWM_MapPlayerProxyComponent* LocalProxy = MapSub->GetLocalPlayerProxy())
		{
			AActor* ProxyOwner = LocalProxy->GetOwner();
			if (!ProxyOwner || !ProxyOwner->HasAuthority()) return;
			LocalProxy->FastTravelCooldownSeconds = InstanceFastTravelCooldown;
		}
	}
}

void UGWM_LevelControlCenterWidget::HandleFastTravelCooldownChanged(float NewValue)
{
	HandleFastTravelCooldownPreview(NewValue);
	HandleFastTravelCooldownCommit();
}

void UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierPreview(float NewValue)
{
	InstanceWalkSpeedMultiplier = FMath::Clamp(NewValue, 0.2f, 5.0f);
	if (TextWalkSpeedMultiplierVal) TextWalkSpeedMultiplierVal->SetText(FText::FromString(FString::Printf(TEXT("%.1fx"), InstanceWalkSpeedMultiplier)));
}

void UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierCommit()
{
	APlayerController* PC = ResolveLocalPlayerController();
	if (!PC) return;

	if (AGWM_LevelCharacter* Char = Cast<AGWM_LevelCharacter>(PC->GetPawn()))
	{
		Char->SetMovementSpeedMultiplier(InstanceWalkSpeedMultiplier);
	}
}

void UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierChanged(float NewValue)
{
	HandleWalkSpeedMultiplierPreview(NewValue);
	HandleWalkSpeedMultiplierCommit();
}

void UGWM_LevelControlCenterWidget::HandleCollisionSweepChanged(bool bIsChecked)
{
	bInstanceCollisionSweep = bIsChecked;
	SetStatusText(bIsChecked
		? LOCTEXT("StatusCollisionSweepOn", "Fast Travel Ground Collision Sweep: Enabled")
		: LOCTEXT("StatusCollisionSweepOff", "Fast Travel Ground Collision Sweep: Disabled"));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_SetFastTravelSafetyOptions(bInstanceCollisionSweep, bInstanceWPHoverFreeze);
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (UGWM_MapPlayerProxyComponent* LocalProxy = MapSub->GetLocalPlayerProxy())
			{
				AActor* ProxyOwner = LocalProxy->GetOwner();
				if (!ProxyOwner || !ProxyOwner->HasAuthority()) return;
				LocalProxy->SetFastTravelSafetyOptions(bInstanceCollisionSweep, bInstanceWPHoverFreeze);
			}
		}
	}
}

void UGWM_LevelControlCenterWidget::HandleWPHoverFreezeChanged(bool bIsChecked)
{
	bInstanceWPHoverFreeze = bIsChecked;
	SetStatusText(bIsChecked
		? LOCTEXT("StatusWPHoverFreezeOn", "World Partition Delayed Ground Hover Freeze: Enabled")
		: LOCTEXT("StatusWPHoverFreezeOff", "World Partition Delayed Ground Hover Freeze: Disabled"));

	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_SetFastTravelSafetyOptions(bInstanceCollisionSweep, bInstanceWPHoverFreeze);
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (UGWM_MapPlayerProxyComponent* LocalProxy = MapSub->GetLocalPlayerProxy())
			{
				AActor* ProxyOwner = LocalProxy->GetOwner();
				if (!ProxyOwner || !ProxyOwner->HasAuthority()) return;
				LocalProxy->SetFastTravelSafetyOptions(bInstanceCollisionSweep, bInstanceWPHoverFreeze);
			}
		}
	}
}

void UGWM_LevelControlCenterWidget::HandleSpawn50ClusterDummies()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_Spawn50ClusterDummies();
		SetStatusText(LOCTEXT("StatusReqSpawn50", "Requested Server_Spawn50ClusterDummies()."));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusSpawnRequiresAuth", "Spawn fallback ignored: requires server authority."));
		return;
	}
	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	const FVector BaseLoc(6500.0f, 6500.0f, 0.0f);
	for (int32 i = 0; i < 50; ++i)
	{
		const float Angle = static_cast<float>(i) / 50.0f * 2.0f * PI;
		const float Radius = 100.0f + static_cast<float>(i % 10) * 60.0f;
		const FVector SpawnLoc = BaseLoc + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.0f);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* DummyActor = World->SpawnActor<AActor>(AActor::StaticClass(), SpawnLoc, FRotator::ZeroRotator, Params);
		if (DummyActor)
		{
			UGWM_MapPOIComponent* POIComp = NewObject<UGWM_MapPOIComponent>(DummyActor);
			POIComp->POIType = GWM_Tags::Map::POI::Chest;
			POIComp->DisplayPriority = 1;
			POIComp->LocationName = FText::Format(LOCTEXT("ClusterDummyNameFmt", "Cluster Dummy #{0}"), FText::AsNumber(i + 1));
			POIComp->bShowWhenUnrevealed = true;
			DummyActor->AddInstanceComponent(POIComp);
			POIComp->RegisterComponent();
			MapSub->RegisterPOI(POIComp);
		}
	}

	SetStatusText(LOCTEXT("StatusSpawned50Dummies", "Spawned 50 Cluster Dummies tightly packed in Zone 2 around (6500, 6500)."));
}

void UGWM_LevelControlCenterWidget::HandleTriggerConcaveTriangulation()
{
	TArray<FVector2D> LShapeVerts = {
		FVector2D(-4000.0f, 4000.0f),
		FVector2D(-4000.0f, 7000.0f),
		FVector2D(-5500.0f, 7000.0f),
		FVector2D(-5500.0f, 5500.0f), // Concave / reflex vertex
		FVector2D(-7000.0f, 5500.0f),
		FVector2D(-7000.0f, 4000.0f)
	};

	TArray<int32> Indices;
	const bool bSuccess = UGWM_TrackingMath::TriangulatePolygonEarClipping(LShapeVerts, Indices);
	if (bSuccess && Indices.Num() == 12)
	{
		SetStatusText(LOCTEXT("StatusConcavePass", "Triangulated 6-Vertex Concave L-Shape: Generated 4 triangles (12 indices) successfully via Ear-Clipping."));
	}
	else
	{
		SetStatusText(FText::Format(
			LOCTEXT("StatusConcaveFail", "Concave Triangulation Failed: bSuccess={0}, NumIndices={1}"),
			FText::AsNumber(bSuccess ? 1 : 0),
			FText::AsNumber(Indices.Num())));
	}
}

void UGWM_LevelControlCenterWidget::HandleTriggerDynamicNPCSpawn()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_TriggerDynamicNPCSpawn();
		SetStatusText(LOCTEXT("StatusReqDynamicNPCSpawn", "Requested Server_TriggerDynamicNPCSpawn()."));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusDynamicNPCSpawnRequiresAuth", "Dynamic NPC spawn fallback ignored: requires server authority."));
		return;
	}

	const FGameplayTag BossLateTag = GWM_LevelTags::Map::POI::BossLate.GetTag();
	TArray<AGWM_LevelTargetDummy*> ExistingBosses;
	for (TActorIterator<AGWM_LevelTargetDummy> It(World); It; ++It)
	{
		if (IsValid(*It) && It->TargetTag == BossLateTag)
		{
			ExistingBosses.Add(*It);
		}
	}
	for (AGWM_LevelTargetDummy* OldBoss : ExistingBosses)
	{
		OldBoss->Destroy();
	}

	const FVector SpawnLoc(-6500.0f, 9000.0f, 100.0f);
	const FTransform SpawnTransform(FRotator::ZeroRotator, SpawnLoc);
	AGWM_LevelTargetDummy* DynamicNPCActor = World->SpawnActorDeferred<AGWM_LevelTargetDummy>(
		AGWM_LevelTargetDummy::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (DynamicNPCActor)
	{
		DynamicNPCActor->CustomTitle = LOCTEXT("LateSpawnBossTitle", "延迟刷出动态首领 (Late Spawn Boss)").ToString();
		DynamicNPCActor->TargetTag = BossLateTag;
		DynamicNPCActor->NPCTag = BossLateTag;
		DynamicNPCActor->Tags.AddUnique(BossLateTag.GetTagName());
		DynamicNPCActor->Tags.AddUnique(FName(TEXT("GWM_ArenaSpawned")));
		DynamicNPCActor->bTargetActive = true;
		DynamicNPCActor->FinishSpawning(SpawnTransform);
		DynamicNPCActor->SetTargetActive(true);

		SetStatusText(LOCTEXT("StatusSpawnedDynamicBoss", "Spawned Dynamic NPC Dummy at (-6500, 9000). Registered with Quest Subsystem."));
	}
}

void UGWM_LevelControlCenterWidget::HandleSimulate60FPSTeammateBot()
{
	if (AGWM_LevelPlayerController* PC = Cast<AGWM_LevelPlayerController>(GetOwningPlayer()))
	{
		PC->Server_SpawnTeammateBot();
		SetStatusText(LOCTEXT("StatusReqSpawnTeammateBot", "Requested Server_SpawnTeammateBot()."));
		return;
	}

	UWorld* World = GetWorld();
	if (!World) return;
	if (World->GetNetMode() == NM_Client)
	{
		SetStatusText(LOCTEXT("StatusBotSpawnRequiresAuth", "Teammate Bot spawn fallback ignored: requires server authority."));
		return;
	}

	const FVector BotSpawnLoc(0.0f, -6000.0f, 120.0f);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APawn* BotPawn = World->SpawnActor<APawn>(APawn::StaticClass(), BotSpawnLoc, FRotator::ZeroRotator, Params);
	if (BotPawn)
	{
		UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(BotPawn);
		Proxy->bIsSimulatedBotProxy = true;
		Proxy->POIType = GWM_Tags::Map::POI::OtherPlayer;
		Proxy->LocationName = LOCTEXT("TeammateBotName", "Teammate Bot");
		Proxy->bShowWhenUnrevealed = true;
		BotPawn->AddInstanceComponent(Proxy);
		Proxy->RegisterComponent();

		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSub->RegisterPlayerProxy(Proxy);
		}

		SetStatusText(LOCTEXT("StatusSpawnedTeammateBot", "Simulate 60FPS Teammate Bot: Spawned at (0, -6000) with UGWM_MapPlayerProxyComponent."));
	}
}

void UGWM_LevelControlCenterWidget::HandleRunCustomMarkerAntiCheatCheck()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSub) return;

	// 使用完全独立的临时沙盒 MapDataAsset 与临时测试 Actor，绝不修改原始资产，并保证结束时完整还原初始状态（含 nullptr）
	UGWM_MapDataAsset* const OriginalDataAsset = MapSub->GetMapDataAsset();
	UGWM_MapDataAsset* SandboxDataAsset = NewObject<UGWM_MapDataAsset>(GetTransientPackage());
	if (!SandboxDataAsset) return;

	SandboxDataAsset->CustomMarkerOptions.Reset();
	SandboxDataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Shop);
	SandboxDataAsset->CustomMarkerOptions.Add(GWM_Tags::Map::POI::Chest);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* TempActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TempActor) return;

	MapSub->SetMapDataAsset(SandboxDataAsset);

	ON_SCOPE_EXIT
	{
		MapSub->SetMapDataAsset(OriginalDataAsset);
		if (IsValid(TempActor)) TempActor->Destroy();
	};

	UGWM_MapPlayerProxyComponent* Proxy = NewObject<UGWM_MapPlayerProxyComponent>(TempActor);
	if (!Proxy) return;

	Proxy->bIsSimulatedBotProxy = true;
	Proxy->PersistentPlayerId = FName(TEXT("QATestProxy_AntiCheatIsolated"));
	TempActor->AddInstanceComponent(Proxy);
	Proxy->RegisterComponent();

	Proxy->CustomMarkers.Reset();
	Proxy->CustomMarkerAddCooldownSeconds = 0.25f;
	Proxy->CustomMarkerDuplicateDistanceUV = 0.005f;
	Proxy->MaxCustomMarkersPerPlayer = 64;

	// Check 1: Cooldown Rejection
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.2f, 0.2f), GWM_Tags::Map::POI::Shop);
	const int32 CountAfterFirst = Proxy->CustomMarkers.Num();
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.4f, 0.4f), GWM_Tags::Map::POI::Shop);
	const bool bCooldownPassed = (CountAfterFirst == 1 && Proxy->CustomMarkers.Num() == 1);

	// Reset cooldown timer for subsequent tests
	Proxy->CustomMarkerAddCooldownSeconds = 0.0f;

	// Check 2: Duplicate Distance (< 0.005 UV)
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.2001f, 0.2001f), GWM_Tags::Map::POI::Shop);
	const bool bDuplicatePassed = (Proxy->CustomMarkers.Num() == 1);

	// Check 3: Bounds and NaN Rejection
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(-0.1f, 0.5f), GWM_Tags::Map::POI::Shop);
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.5f, 1.2f), GWM_Tags::Map::POI::Shop);
	FVector2D NaNUV(0.5f, 0.5f);
	NaNUV.X = FMath::Sqrt(-1.0f);
	Proxy->Server_AddCustomMarker_Implementation(NaNUV, GWM_Tags::Map::POI::Shop);
	const bool bBoundsPassed = (Proxy->CustomMarkers.Num() == 1);

	// Check 4: Whitelist Rejection (Town is not in CustomMarkerOptions)
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.8f, 0.8f), GWM_Tags::Map::POI::Town);
	const bool bWhitelistPassed = (Proxy->CustomMarkers.Num() == 1);

	// Check 5: 64 Max Markers Cap Rejection
	Proxy->CustomMarkers.Reset();
	for (int32 i = 0; i < 64; ++i)
	{
		FGWM_CustomMarker Marker;
		Marker.MarkerID = FGuid::NewGuid();
		Marker.Normalized2D = FVector2D(0.01f * (i % 10), 0.01f * (i / 10));
		Marker.IconTag = GWM_Tags::Map::POI::Shop;
		Marker.OwnerPersistentId = Proxy->GetResolvedPlayerPersistentId();
		Proxy->CustomMarkers.Add(Marker);
	}
	Proxy->Server_AddCustomMarker_Implementation(FVector2D(0.9f, 0.9f), GWM_Tags::Map::POI::Shop);
	const bool bCapPassed = (Proxy->CustomMarkers.Num() == 64);

	const FText PassText = LOCTEXT("AntiCheatPass", "PASS");
	const FText FailText = LOCTEXT("AntiCheatFail", "FAIL");
	SetStatusText(FText::Format(
		LOCTEXT("StatusAntiCheatResults", "Custom Marker Anti-Cheat Sandbox Check: Cooldown: [{0}], Duplicate: [{1}], Bounds/NaN: [{2}], Whitelist: [{3}], 64-Cap: [{4}]"),
		bCooldownPassed ? PassText : FailText,
		bDuplicatePassed ? PassText : FailText,
		bBoundsPassed ? PassText : FailText,
		bWhitelistPassed ? PassText : FailText,
		bCapPassed ? PassText : FailText));
}

// --- UI 构建辅助方法 ---
UButton* UGWM_LevelControlCenterWidget::CreateStyledButton(UWidgetTree* InTree, const FText& ButtonText, FLinearColor BgColor)
{
	if (!InTree) return nullptr;

	UButton* Btn = InTree->ConstructWidget<UButton>(UButton::StaticClass());
	Btn->SetBackgroundColor(BgColor);

	UTextBlock* Txt = InTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Txt->SetText(ButtonText);
	Txt->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 18));
	Txt->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	Txt->SetJustification(ETextJustify::Center);
	Txt->SetMargin(FMargin(16.0f, 10.0f));

	Btn->AddChild(Txt);
	return Btn;
}

USlider* UGWM_LevelControlCenterWidget::CreateSliderRow(
	UWidgetTree* InTree,
	UVerticalBox* ParentBox,
	const FText& Label,
	float MinVal,
	float MaxVal,
	float DefaultVal,
	TObjectPtr<UTextBlock>& OutValText,
	const FText& InitialValueText)
{
	if (!InTree || !ParentBox) return nullptr;

	UHorizontalBox* Row = InTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* RowSlot = ParentBox->AddChildToVerticalBox(Row))
	{
		RowSlot->SetPadding(FMargin(0.0f, 16.0f));
	}

	UTextBlock* LabelText = InTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	LabelText->SetText(Label);
	LabelText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 18));
	LabelText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f)));
	if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(LabelText))
	{
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}

	USlider* Slider = InTree->ConstructWidget<USlider>(USlider::StaticClass());
	Slider->SetMinValue(MinVal);
	Slider->SetMaxValue(MaxVal);
	Slider->SetValue(DefaultVal);
	Slider->SetRenderScale(FVector2D(1.0f, 1.85f));
	if (UHorizontalBoxSlot* SliderSlot = Row->AddChildToHorizontalBox(Slider))
	{
		SliderSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		SliderSlot->SetVerticalAlignment(VAlign_Center);
		SliderSlot->SetPadding(FMargin(24.0f, 8.0f));
	}

	OutValText = InTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	OutValText->SetText(InitialValueText.IsEmpty() ? FText::FromString(FString::Printf(TEXT("%.1f"), DefaultVal)) : InitialValueText);
	OutValText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 19));
	OutValText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.88f, 0.35f, 1.0f)));
	if (UHorizontalBoxSlot* ValSlot = Row->AddChildToHorizontalBox(OutValText))
	{
		ValSlot->SetVerticalAlignment(VAlign_Center);
		ValSlot->SetPadding(FMargin(14.0f, 0.0f, 4.0f, 0.0f));
	}

	return Slider;
}

UCheckBox* UGWM_LevelControlCenterWidget::CreateCheckBoxRow(
	UWidgetTree* InTree,
	UVerticalBox* ParentBox,
	const FText& Label,
	bool bDefaultChecked)
{
	if (!InTree || !ParentBox) return nullptr;

	UHorizontalBox* Row = InTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* RowSlot = ParentBox->AddChildToVerticalBox(Row))
	{
		RowSlot->SetPadding(FMargin(0.0f, 16.0f));
	}

	UCheckBox* CheckBox = InTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass());
	CheckBox->SetIsChecked(bDefaultChecked);
	CheckBox->SetRenderScale(FVector2D(1.85f, 1.85f));
	if (UHorizontalBoxSlot* CheckSlot = Row->AddChildToHorizontalBox(CheckBox))
	{
		CheckSlot->SetVerticalAlignment(VAlign_Center);
		CheckSlot->SetPadding(FMargin(8.0f, 0.0f, 22.0f, 0.0f));
	}

	UTextBlock* LabelText = InTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	LabelText->SetText(Label);
	LabelText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 18));
	LabelText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f)));
	if (UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(LabelText))
	{
		LabelSlot->SetVerticalAlignment(VAlign_Center);
	}

	return CheckBox;
}

// --- 纯 C++ 动态装配 WidgetTree ---
TSharedRef<SWidget> UGWM_LevelControlCenterWidget::RebuildWidget()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		auto AddRowButton = [](UHorizontalBox* Row, UButton* Btn, bool bFill = true)
		{
			if (!Row || !Btn) return;
			if (UHorizontalBoxSlot* BtnSlot = Row->AddChildToHorizontalBox(Btn))
			{
				if (bFill) BtnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				BtnSlot->SetPadding(FMargin(6.0f, 5.0f));
				BtnSlot->SetVerticalAlignment(VAlign_Center);
			}
		};

		// 1. 全屏主背景边框
		UBorder* MainBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MainBorder"));
		MainBorder->SetBrushColor(FLinearColor(0.015f, 0.02f, 0.035f, 0.95f));
		MainBorder->SetPadding(FMargin(32.0f, 24.0f));
		if (UCanvasPanelSlot* BorderSlot = RootCanvas->AddChildToCanvas(MainBorder))
		{
			BorderSlot->SetAnchors(FAnchors(0.025f, 0.025f, 0.975f, 0.975f));
			BorderSlot->SetOffsets(FMargin(0.0f));
		}

		UVerticalBox* MainBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MainBox"));
		MainBorder->SetContent(MainBox);

		// 2. 顶部标题栏
		UHorizontalBox* HeaderRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderRow"));
		MainBox->AddChildToVerticalBox(HeaderRow);

		UTextBlock* TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
		TitleText->SetText(LOCTEXT("ControlCenterTitle", "[GWM] GeneralWorldMap 全屏设置与 QA 实时控制中心"));
		TitleText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 26));
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.88f, 1.0f, 1.0f)));
		if (UHorizontalBoxSlot* TitleSlot = HeaderRow->AddChildToHorizontalBox(TitleText))
		{
			TitleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TitleSlot->SetVerticalAlignment(VAlign_Center);
		}

		UButton* CloseBtn = CreateStyledButton(WidgetTree, LOCTEXT("CloseBtn", "  X 关闭 (Tab)  "), FLinearColor(0.60f, 0.14f, 0.16f, 1.0f));
		CloseBtn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleCloseClicked);
		if (UHorizontalBoxSlot* CloseSlot = HeaderRow->AddChildToHorizontalBox(CloseBtn))
		{
			CloseSlot->SetVerticalAlignment(VAlign_Center);
			CloseSlot->SetPadding(FMargin(10.0f, 2.0f));
		}

		// 3. 实时遥测仪表盘
		UBorder* TelemetryBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TelemetryBorder"));
		TelemetryBorder->SetBrushColor(FLinearColor(0.03f, 0.045f, 0.07f, 0.94f));
		TelemetryBorder->SetPadding(FMargin(18.0f, 14.0f));
		if (UVerticalBoxSlot* TelemetrySlot = MainBox->AddChildToVerticalBox(TelemetryBorder))
		{
			TelemetrySlot->SetPadding(FMargin(0.0f, 12.0f));
		}

		TelemetryText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TelemetryText"));
		TelemetryText->SetText(LOCTEXT("TelemetryInitializing", "【实时遥测 Telemetry】 初始化中..."));
		TelemetryText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 17));
		TelemetryText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f)));
		TelemetryBorder->SetContent(TelemetryText);

		// 4. 快速瞬移按钮组
		UTextBlock* TeleportHeader = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TeleportHeader"));
		TeleportHeader->SetText(LOCTEXT("QuickTeleportHeader", "[传送] 快捷传送 (Quick Teleport Destinations):"));
		TeleportHeader->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 19));
		TeleportHeader->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.86f, 0.32f, 1.0f)));
		if (UVerticalBoxSlot* TpHeaderSlot = MainBox->AddChildToVerticalBox(TeleportHeader))
		{
			TpHeaderSlot->SetPadding(FMargin(0.0f, 6.0f, 0.0f, 6.0f));
		}

		UHorizontalBox* TeleportRow1 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TeleportRow1"));
		if (UVerticalBoxSlot* Row1Slot = MainBox->AddChildToVerticalBox(TeleportRow1))
		{
			Row1Slot->SetPadding(FMargin(0.0f, 5.0f));
		}

		const FLinearColor TeleportBtnColor(0.14f, 0.22f, 0.34f, 1.0f);
		UButton* BtnHub = CreateStyledButton(WidgetTree, LOCTEXT("TeleportHub", "[0.中央大厅]"), TeleportBtnColor);
		BtnHub->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportHub);
		AddRowButton(TeleportRow1, BtnHub);

		UButton* BtnZ1 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone1", "[1.高程/动态POI]"), TeleportBtnColor);
		BtnZ1->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone1);
		AddRowButton(TeleportRow1, BtnZ1);

		UButton* BtnZ2 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone2", "[2.空间聚类]"), TeleportBtnColor);
		BtnZ2->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone2);
		AddRowButton(TeleportRow1, BtnZ2);

		UButton* BtnZ3 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone3", "[3.战争迷雾]"), TeleportBtnColor);
		BtnZ3->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone3);
		AddRowButton(TeleportRow1, BtnZ3);

		UButton* BtnZ4 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone4", "[4.KCD2任务]"), TeleportBtnColor);
		BtnZ4->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone4);
		AddRowButton(TeleportRow1, BtnZ4);

		UHorizontalBox* TeleportRow2 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TeleportRow2"));
		if (UVerticalBoxSlot* Row2Slot = MainBox->AddChildToVerticalBox(TeleportRow2))
		{
			Row2Slot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 12.0f));
		}

		UButton* BtnZ5 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone5", "[5.3D边缘导航]"), TeleportBtnColor);
		BtnZ5->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone5);
		AddRowButton(TeleportRow2, BtnZ5);

		UButton* BtnZ6 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone6", "[6.快传/延时地形]"), TeleportBtnColor);
		BtnZ6->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone6);
		AddRowButton(TeleportRow2, BtnZ6);

		UButton* BtnZ7 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone7", "[7.联机/存档]"), TeleportBtnColor);
		BtnZ7->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone7);
		AddRowButton(TeleportRow2, BtnZ7);

		UButton* BtnZ8 = CreateStyledButton(WidgetTree, LOCTEXT("TeleportZone8", "[8.高空瞭望塔(Z=600)]"), TeleportBtnColor);
		BtnZ8->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTeleportZone8);
		AddRowButton(TeleportRow2, BtnZ8);

		// 5. 页签导航栏
		UHorizontalBox* TabBar = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TabBar"));
		if (UVerticalBoxSlot* TabBarSlot = MainBox->AddChildToVerticalBox(TabBar))
		{
			TabBarSlot->SetPadding(FMargin(0.0f, 8.0f));
		}

		const FLinearColor TabBtnColor(0.20f, 0.28f, 0.42f, 1.0f);
		UButton* Tab0Btn = CreateStyledButton(WidgetTree, LOCTEXT("Tab0Label", "  [页签1: 大地图配置]  "), TabBtnColor);
		Tab0Btn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTab0Clicked);
		AddRowButton(TabBar, Tab0Btn);

		UButton* Tab1Btn = CreateStyledButton(WidgetTree, LOCTEXT("Tab1Label", "  [页签2: POI与空间聚类]  "), TabBtnColor);
		Tab1Btn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTab1Clicked);
		AddRowButton(TabBar, Tab1Btn);

		UButton* Tab2Btn = CreateStyledButton(WidgetTree, LOCTEXT("Tab2Label", "  [页签3: 战争迷雾与区域]  "), TabBtnColor);
		Tab2Btn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTab2Clicked);
		AddRowButton(TabBar, Tab2Btn);

		UButton* Tab3Btn = CreateStyledButton(WidgetTree, LOCTEXT("Tab3Label", "  [页签4: 任务与调色盘]  "), TabBtnColor);
		Tab3Btn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTab3Clicked);
		AddRowButton(TabBar, Tab3Btn);

		UButton* Tab4Btn = CreateStyledButton(WidgetTree, LOCTEXT("Tab4Label", "  [页签5: 快传与QA压力测试]  "), TabBtnColor);
		Tab4Btn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTab4Clicked);
		AddRowButton(TabBar, Tab4Btn);

		// 6. 页签内容切换器 (ScrollBox + WidgetSwitcher)
		UScrollBox* ContentScroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ContentScroll"));
		if (UVerticalBoxSlot* ScrollSlot = MainBox->AddChildToVerticalBox(ContentScroll))
		{
			ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			ScrollSlot->SetPadding(FMargin(12.0f, 14.0f));
		}

		TabSwitcher = WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(), TEXT("TabSwitcher"));
		ContentScroll->AddChild(TabSwitcher);

		// --- Page 0: 大地图配置 ---
		UVerticalBox* Page0 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page0"));
		TabSwitcher->AddChild(Page0);

		USlider* ZoomSlider = CreateSliderRow(
			WidgetTree, Page0,
			LOCTEXT("SliderZoomSpeed", "缩放插值速度 (Zoom Speed):"),
			1.0f, 30.0f, InstanceZoomSpeed, TextZoomSpeedVal,
			FText::FromString(FString::Printf(TEXT("%.1f"), InstanceZoomSpeed)));
		if (ZoomSlider) ZoomSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleZoomSpeedChanged);

		USlider* PanSlider = CreateSliderRow(
			WidgetTree, Page0,
			LOCTEXT("SliderPanSpeed", "平移插值速度 (Pan Speed):"),
			1.0f, 30.0f, InstancePanSpeed, TextPanSpeedVal,
			FText::FromString(FString::Printf(TEXT("%.1f"), InstancePanSpeed)));
		if (PanSlider) PanSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandlePanSpeedChanged);

		UCheckBox* ClampCheck = CreateCheckBoxRow(WidgetTree, Page0, LOCTEXT("CheckBoundsClamping", "启用视口边界平移钳制 (Clamp Pan to Viewport Bounds)"), bInstanceBoundsClamping);
		if (ClampCheck) ClampCheck->OnCheckStateChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleBoundsClampingChanged);

		CameraUpCheckBox = CreateCheckBoxRow(WidgetTree, Page0, LOCTEXT("CheckCameraUpMode", "启用小地图视角朝上旋转模式 (MiniMap Camera-Up vs North-Up Mode)"), bInstanceCameraUpMode);
		if (CameraUpCheckBox) CameraUpCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleCameraUpModeChanged);

		UButton* OpenMapBtn = CreateStyledButton(WidgetTree, LOCTEXT("BtnOpenWorldMap", "立即打开大地图 (M)"), FLinearColor(0.2f, 0.45f, 0.25f, 1.0f));
		OpenMapBtn->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleOpenWorldMapClicked);
		if (UVerticalBoxSlot* OpenMapSlot = Page0->AddChildToVerticalBox(OpenMapBtn))
		{
			OpenMapSlot->SetPadding(FMargin(0.0f, 18.0f));
		}

		// --- Page 1: POI与空间聚类 ---
		UVerticalBox* Page1 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page1"));
		TabSwitcher->AddChild(Page1);

		USlider* ClusterSlider = CreateSliderRow(
			WidgetTree, Page1,
			LOCTEXT("SliderClusterThreshold", "聚类像素阈值 (Cluster Distance Threshold):"),
			0.0f, 150.0f, InstanceClusterThreshold, TextClusterThresholdVal,
			FText::FromString(FString::Printf(TEXT("%.0f px"), InstanceClusterThreshold)));
		if (ClusterSlider) ClusterSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleClusterThresholdChanged);

		UCheckBox* SemanticCheck = CreateCheckBoxRow(WidgetTree, Page1, LOCTEXT("CheckSemanticZoom", "启用语义缩放过滤 (Semantic Zoom Range Filtering)"), bInstanceSemanticZoom);
		if (SemanticCheck) SemanticCheck->OnCheckStateChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleSemanticZoomChanged);

		USlider* ElevationSlider = CreateSliderRow(
			WidgetTree, Page1,
			LOCTEXT("SliderElevationThreshold", "高程差阈值 (Elevation Difference Threshold, 默认 250cm):"),
			50.0f, 1000.0f, InstanceElevationThreshold, TextElevationThresholdVal,
			FText::FromString(FString::Printf(TEXT("%.0f cm"), InstanceElevationThreshold)));
		if (ElevationSlider) ElevationSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleElevationThresholdChanged);

		// --- Page 2: 战争迷雾与区域 ---
		UVerticalBox* Page2 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page2"));
		TabSwitcher->AddChild(Page2);

		USlider* FadeSlider = CreateSliderRow(
			WidgetTree, Page2,
			LOCTEXT("SliderFogFadeSpeed", "迷雾消散速度 (Fog Fade Speed):"),
			0.5f, 10.0f, InstanceFogFadeSpeed, TextFogFadeSpeedVal,
			FText::FromString(FString::Printf(TEXT("%.1f"), InstanceFogFadeSpeed)));
		if (FadeSlider) FadeSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleFogFadeSpeedChanged);

		USlider* LockedFogSlider = CreateSliderRow(
			WidgetTree, Page2,
			LOCTEXT("SliderLockedFogAmount", "未解锁迷雾浓度 (Locked Fog Amount):"),
			0.0f, 1.0f, InstanceLockedFogAmount, TextLockedFogAmountVal,
			FText::FromString(FString::Printf(TEXT("%.2f"), InstanceLockedFogAmount)));
		if (LockedFogSlider) LockedFogSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleLockedFogAmountChanged);

		UHorizontalBox* FogBtnRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("FogBtnRow"));
		if (UVerticalBoxSlot* FogBtnSlot = Page2->AddChildToVerticalBox(FogBtnRow))
		{
			FogBtnSlot->SetPadding(FMargin(0.0f, 16.0f));
		}

		UButton* BtnUnlockSnow = CreateStyledButton(WidgetTree, LOCTEXT("BtnUnlockSnow", "解锁雪山 (SnowMountain)"), FLinearColor(0.2f, 0.35f, 0.5f, 1.0f));
		BtnUnlockSnow->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleUnlockSnowMountain);
		AddRowButton(FogBtnRow, BtnUnlockSnow);

		UButton* BtnUnlockRuins = CreateStyledButton(WidgetTree, LOCTEXT("BtnUnlockRuins", "解锁废墟 (Ruins)"), FLinearColor(0.4f, 0.25f, 0.5f, 1.0f));
		BtnUnlockRuins->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleUnlockRuins);
		AddRowButton(FogBtnRow, BtnUnlockRuins);

		UButton* BtnUnlockAll = CreateStyledButton(WidgetTree, LOCTEXT("BtnUnlockAllFog", "一键全图开雾"), FLinearColor(0.2f, 0.45f, 0.25f, 1.0f));
		BtnUnlockAll->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleUnlockAllFog);
		AddRowButton(FogBtnRow, BtnUnlockAll);

		UButton* BtnResetFog = CreateStyledButton(WidgetTree, LOCTEXT("BtnResetAllFog", "一键重置全图黑雾"), FLinearColor(0.55f, 0.25f, 0.15f, 1.0f));
		BtnResetFog->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleResetAllFog);
		AddRowButton(FogBtnRow, BtnResetFog);

		// --- Page 3: 任务与调色盘 ---
		UVerticalBox* Page3 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page3"));
		TabSwitcher->AddChild(Page3);

		const int32 PaletteCount = FMath::Max(1, UGWM_QuestTrackingSubsystem::GetQuestPaletteCount());
		const float PaletteMaxIndex = static_cast<float>(PaletteCount - 1);
		USlider* PaletteSlider = CreateSliderRow(
			WidgetTree, Page3,
			FText::Format(LOCTEXT("SliderQuestPaletteFmt", "KCD2 {0}色调色盘索引 (0~{1}):"), FText::AsNumber(PaletteCount), FText::AsNumber(PaletteCount - 1)),
			0.0f, PaletteMaxIndex, static_cast<float>(InstanceQuestPaletteIndex), TextQuestPaletteVal,
			FormatQuestPaletteText(InstanceQuestPaletteIndex));
		if (TextQuestPaletteVal)
		{
			TextQuestPaletteVal->SetColorAndOpacity(FSlateColor(UGWM_QuestTrackingSubsystem::GetQuestPaletteColor(InstanceQuestPaletteIndex)));
		}
		if (PaletteSlider)
		{
			PaletteSlider->SetStepSize(1.0f);
			PaletteSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleQuestPaletteIndexChanged);
		}

		USlider* StageSlider = CreateSliderRow(
			WidgetTree, Page3,
			LOCTEXT("SliderQuestStage", "阶段编号覆盖 (Stage Override, 0=自动, 1~10):"),
			0.0f, 10.0f, static_cast<float>(InstanceQuestStageOverride), TextQuestStageVal,
			FormatQuestStageText(InstanceQuestStageOverride));
		if (StageSlider)
		{
			StageSlider->SetStepSize(1.0f);
			StageSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleQuestStageOverrideChanged);
		}

		UButton* BtnDynamicLookup = CreateStyledButton(WidgetTree, LOCTEXT("BtnDynamicLookup", "触发动态目标场景解析 (FindTrackableTargetLocation)"), FLinearColor(0.25f, 0.35f, 0.45f, 1.0f));
		BtnDynamicLookup->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTriggerDynamicLookup);
		if (UVerticalBoxSlot* LookupSlot = Page3->AddChildToVerticalBox(BtnDynamicLookup))
		{
			LookupSlot->SetPadding(FMargin(0.0f, 16.0f));
		}

		// --- Page 4: 快传与QA压力测试 ---
		UVerticalBox* Page4 = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page4"));
		TabSwitcher->AddChild(Page4);

		// 联机 RPC 滑块：拖动中仅本地预览文本，松手/手柄结束捕获时发送单次 Reliable RPC，避免拖动 RPC 风暴
		USlider* FastTravelCooldownSlider = CreateSliderRow(
			WidgetTree, Page4,
			LOCTEXT("SliderFastTravelCooldown", "快速传送冷却时间 (Fast Travel Cooldown Seconds):"),
			0.0f, 5.0f, InstanceFastTravelCooldown, TextFastTravelCooldownVal,
			FText::FromString(FString::Printf(TEXT("%.1f s"), InstanceFastTravelCooldown)));
		if (FastTravelCooldownSlider)
		{
			FastTravelCooldownSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleFastTravelCooldownPreview);
			FastTravelCooldownSlider->OnMouseCaptureEnd.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleFastTravelCooldownCommit);
			FastTravelCooldownSlider->OnControllerCaptureEnd.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleFastTravelCooldownCommit);
		}

		USlider* WalkSpeedSlider = CreateSliderRow(
			WidgetTree, Page4,
			LOCTEXT("SliderWalkSpeed", "角色移动速度倍率 (Walk Speed Multiplier):"),
			0.2f, 5.0f, InstanceWalkSpeedMultiplier, TextWalkSpeedMultiplierVal,
			FText::FromString(FString::Printf(TEXT("%.1fx"), InstanceWalkSpeedMultiplier)));
		if (WalkSpeedSlider)
		{
			WalkSpeedSlider->OnValueChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierPreview);
			WalkSpeedSlider->OnMouseCaptureEnd.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierCommit);
			WalkSpeedSlider->OnControllerCaptureEnd.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleWalkSpeedMultiplierCommit);
		}

		UCheckBox* SweepCheck = CreateCheckBoxRow(WidgetTree, Page4, LOCTEXT("CheckCollisionSweep", "启用传送地面碰撞扫描 (Collision Sweep Detection)"), bInstanceCollisionSweep);
		if (SweepCheck) SweepCheck->OnCheckStateChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleCollisionSweepChanged);

		UCheckBox* FreezeCheck = CreateCheckBoxRow(WidgetTree, Page4, LOCTEXT("CheckWPHoverFreeze", "模拟 World Partition 延时加载悬浮冻结 (WP Latent Hover Freeze)"), bInstanceWPHoverFreeze);
		if (FreezeCheck) FreezeCheck->OnCheckStateChanged.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleWPHoverFreezeChanged);

		UTextBlock* QATitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("QATitle"));
		QATitle->SetText(LOCTEXT("QAActionsHeader", "[QA] QA 自动化与极限边界压力测试动作 (Action Triggers):"));
		QATitle->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 19));
		QATitle->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.86f, 0.32f, 1.0f)));
		if (UVerticalBoxSlot* QATitleSlot = Page4->AddChildToVerticalBox(QATitle))
		{
			QATitleSlot->SetPadding(FMargin(0.0f, 16.0f, 0.0f, 8.0f));
		}

		UHorizontalBox* QAActionsRow1 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("QAActionsRow1"));
		if (UVerticalBoxSlot* QARow1Slot = Page4->AddChildToVerticalBox(QAActionsRow1))
		{
			QARow1Slot->SetPadding(FMargin(0.0f, 6.0f));
		}

		const FLinearColor QABtnColor(0.28f, 0.18f, 0.32f, 1.0f);
		UButton* BtnSpawn50 = CreateStyledButton(WidgetTree, LOCTEXT("BtnSpawn50Dummies", "生成50个聚类假人 (Spawn 50 Cluster Dummies)"), QABtnColor);
		BtnSpawn50->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleSpawn50ClusterDummies);
		AddRowButton(QAActionsRow1, BtnSpawn50);

		UButton* BtnTriangulate = CreateStyledButton(WidgetTree, LOCTEXT("BtnConcaveTriangulation", "测试6顶点L型凹多边形耳切法"), QABtnColor);
		BtnTriangulate->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTriggerConcaveTriangulation);
		AddRowButton(QAActionsRow1, BtnTriangulate);

		UButton* BtnDynamicNPC = CreateStyledButton(WidgetTree, LOCTEXT("BtnDynamicNPCSpawn", "生成延迟刷怪动态Boss"), QABtnColor);
		BtnDynamicNPC->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleTriggerDynamicNPCSpawn);
		AddRowButton(QAActionsRow1, BtnDynamicNPC);

		UHorizontalBox* QAActionsRow2 = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("QAActionsRow2"));
		if (UVerticalBoxSlot* QARow2Slot = Page4->AddChildToVerticalBox(QAActionsRow2))
		{
			QARow2Slot->SetPadding(FMargin(0.0f, 6.0f));
		}

		UButton* BtnTeammateBot = CreateStyledButton(WidgetTree, LOCTEXT("BtnTeammateBot", "模拟60FPS联机队友机器人"), QABtnColor);
		BtnTeammateBot->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleSimulate60FPSTeammateBot);
		AddRowButton(QAActionsRow2, BtnTeammateBot);

		UButton* BtnAntiCheat = CreateStyledButton(WidgetTree, LOCTEXT("BtnAntiCheatCheck", "运行自定义标记5项防作弊边界压测"), FLinearColor(0.45f, 0.18f, 0.15f, 1.0f));
		BtnAntiCheat->OnClicked.AddUniqueDynamic(this, &UGWM_LevelControlCenterWidget::HandleRunCustomMarkerAntiCheatCheck);
		AddRowButton(QAActionsRow2, BtnAntiCheat);

		// 默认显示第 0 页
		TabSwitcher->SetActiveWidgetIndex(0);

		// 7. 底部状态与日志输出栏
		UBorder* StatusBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("StatusBorder"));
		StatusBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.96f));
		StatusBorder->SetPadding(FMargin(18.0f, 14.0f));
		if (UVerticalBoxSlot* StatusSlot = MainBox->AddChildToVerticalBox(StatusBorder))
		{
			StatusSlot->SetPadding(FMargin(0.0f, 10.0f, 0.0f, 0.0f));
		}

		StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
		StatusText->SetText(LOCTEXT("StatusReady", "就绪。可在上方任意切换页签调整参数，或点击 QA 按钮执行极限边界验证。"));
		StatusText->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 17));
		StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.4f, 1.0f, 0.6f, 1.0f)));
		StatusBorder->SetContent(StatusText);
	}

	return Super::RebuildWidget();
}

#undef LOCTEXT_NAMESPACE
