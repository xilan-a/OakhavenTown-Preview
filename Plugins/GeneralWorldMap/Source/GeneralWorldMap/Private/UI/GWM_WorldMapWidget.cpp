// Copyright @Xilan

#include "UI/GWM_WorldMapWidget.h"
#include "UI/GWM_MarkerMenuWidget.h"
#include "UI/GWM_MapTileWidget.h"
#include "UI/GWM_LegendWidget.h"
#include "Settings/GWM_MapSettings.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/RetainerBox.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/VerticalBox.h"
#include "Components/Image.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/DrawElements.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_QuestPOIData.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "GameFramework/PlayerState.h"

#define LOCTEXT_NAMESPACE "GWM_WorldMapWidget"

namespace
{
	constexpr int32 GWM_WorldMapTextMeasureCacheLimit = 512;
}

UGWM_WorldMapWidget::UGWM_WorldMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ClusterTextFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14);
	LocationNameFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
	QuestNumberFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13);
	TooltipFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11);
}

void UGWM_WorldMapWidget::SyncBrushesFromDataAsset(const UGWM_MapDataAsset* DataAsset)
{
	if (!DataAsset) return;
	if (DataAsset->ClusterPOIBrush.GetResourceObject() != nullptr) ClusterPOIBrush = DataAsset->ClusterPOIBrush;
	if (DataAsset->DefaultPOIBrush.GetResourceObject() != nullptr) DefaultPOIBrush = DataAsset->DefaultPOIBrush;
	if (DataAsset->QuestPOIBrush.GetResourceObject() != nullptr) QuestPOIBrush = DataAsset->QuestPOIBrush;
	if (DataAsset->PlayerArrowBrush.GetResourceObject() != nullptr && PlayerArrowWidget)
	{
		if (UImage* ArrowImg = Cast<UImage>(PlayerArrowWidget)) ArrowImg->SetBrush(DataAsset->PlayerArrowBrush);
	}
}

void UGWM_WorldMapWidget::UnbindAndClearLegendWidgets()
{
	if (!LegendContainer) return;

	const int32 ChildCount = LegendContainer->GetChildrenCount();
	for (int32 ChildIdx = 0; ChildIdx < ChildCount; ++ChildIdx)
	{
		if (UGWM_LegendWidget* LegendItem = Cast<UGWM_LegendWidget>(LegendContainer->GetChildAt(ChildIdx)))
		{
			LegendItem->OnLegendFilterToggled.RemoveDynamic(this, &UGWM_WorldMapWidget::OnLegendFilterToggledHandler);
		}
	}
	LegendContainer->ClearChildren();
}

void UGWM_WorldMapWidget::RebuildLegendWidgets(const UGWM_MapDataAsset* DataAsset)
{
	if (!LegendContainer || !LegendItemClass) return;

	UnbindAndClearLegendWidgets();
	if (!DataAsset) return;

	for (const auto& Pair : DataAsset->POIIconConfigs)
	{
		if (Pair.Value.bShowInLegend)
		{
			if (UGWM_LegendWidget* LegendItem = CreateWidget<UGWM_LegendWidget>(this, LegendItemClass))
			{
				LegendContainer->AddChild(LegendItem);
				LegendItem->InitLegendItem(Pair.Value, Pair.Key);
				LegendItem->SetFilteredOut(IsPOITypeFiltered(Pair.Key));
				LegendItem->OnLegendFilterToggled.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnLegendFilterToggledHandler);
			}
		}
	}
}

void UGWM_WorldMapWidget::SyncLegendWidgetsFilterVisuals()
{
	if (!LegendContainer) return;

	const int32 ChildCount = LegendContainer->GetChildrenCount();
	for (int32 ChildIdx = 0; ChildIdx < ChildCount; ++ChildIdx)
	{
		if (UGWM_LegendWidget* LegendItem = Cast<UGWM_LegendWidget>(LegendContainer->GetChildAt(ChildIdx)))
		{
			LegendItem->SetFilteredOut(IsPOITypeFiltered(LegendItem->GetAssociatedPOITag()));
		}
	}
}

void UGWM_WorldMapWidget::EnsureFastTravelProxyBound()
{
	UWorld* World = GetWorld();
	if (!World) return;
	UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSubsystem) return;

	UGWM_MapPlayerProxyComponent* LocalProxy = MapSubsystem->GetLocalPlayerProxy();
	if (!LocalProxy || BoundFastTravelProxy.Get() == LocalProxy) return;

	if (UGWM_MapPlayerProxyComponent* OldProxy = BoundFastTravelProxy.Get())
	{
		OldProxy->OnFastTravelResultDelegate.RemoveDynamic(this, &UGWM_WorldMapWidget::HandleFastTravelResult);
	}
	LocalProxy->OnFastTravelResultDelegate.AddUniqueDynamic(this, &UGWM_WorldMapWidget::HandleFastTravelResult);
	BoundFastTravelProxy = LocalProxy;
}

void UGWM_WorldMapWidget::RequestMapRetainerRender()
{
	if (MapRetainerBox && MapRetainerBox->IsRetainRendering())
	{
		MapRetainerBox->RequestRender();
	}
}

void UGWM_WorldMapWidget::NativeConstruct()
{
	Super::NativeConstruct();

	ResetMouseInteractionState();
	ClearHoverState();
	LocationTextSizeCache.Reset();
	ClusterTextSizeCache.Reset();
	QuestNumberTextSizeCache.Reset();
	bClustersDirty = true;
	LastRenderedPan = FVector2D(-1.0f, -1.0f);
	LastRenderedZoom = -1.0f;
	LastRenderedLocalSize = FVector2D::ZeroVector;

	// 打开地图时，设置默认缩放并聚焦玩家（瞬间完成，不插值）
	SetZoom(DefaultZoom, true);
	FocusOnPlayer(true);

	UGWM_MapDataAsset* ActiveDataAsset = nullptr;
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnPOIRegistered.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnPOIUnregistered.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnPOILocationChanged.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnRegionUnlocked.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnRegionUnlockedHandler);
			MapSubsystem->OnUnlockedRegionsReplaced.AddUniqueDynamic(this, &UGWM_WorldMapWidget::OnUnlockedRegionsReplacedHandler);
			MapSubsystem->OnTileTexturesLoaded.AddUniqueDynamic(this, &UGWM_WorldMapWidget::HandleTileTexturesLoaded);
			MapSubsystem->OnMapDataAssetChanged.AddUniqueDynamic(this, &UGWM_WorldMapWidget::HandleMapDataAssetChanged);

			if (!MapBoundsChangedHandle.IsValid())
			{
				MapBoundsChangedHandle = MapSubsystem->OnMapBoundsChanged.AddUObject(this, &UGWM_WorldMapWidget::HandleMapBoundsChanged);
			}

			EnsureFastTravelProxyBound();
			ActiveDataAsset = MapSubsystem->GetMapDataAsset();
		}
	}

	if (!ActiveConfigChangedHandle.IsValid())
	{
		ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_WorldMapWidget::HandleActiveConfigChanged);
	}

	OnVisibilityChanged.AddUniqueDynamic(this, &UGWM_WorldMapWidget::HandleWidgetVisibilityChanged);

	// 同步 4 个全局 Brush（独立于图例容器配置，确保无图例布局时 Brush 仍完整生效）
	SyncBrushesFromDataAsset(ActiveDataAsset);

	// 初始化地图切片并重建图例
	InitializeMapTiles();
	RebuildLegendWidgets(ActiveDataAsset);
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::HandleTileTexturesLoaded()
{
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::InitializeMapTiles()
{
	for (UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
	{
		if (TileWidget) TileWidget->RemoveFromParent();
	}
	GeneratedTileWidgets.Reset();

	if (!CanvasPanel_Root || !MapTileClass) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset())
			{
				if (DataAsset->MapTiles.Num() == 0)
				{
					UE_LOG(LogTemp, Warning, TEXT("UGWM_WorldMapWidget: MapDataAsset has no MapTiles; cleared generated tiles."));
					return;
				}

				for (const FGWM_MapTileConfig& Tile : DataAsset->MapTiles)
				{
					FVector2D Pos, Size;
					GetTileUIPlacement(Tile, Pos, Size);

					UGWM_MapTileWidget* TileWidget = CreateWidget<UGWM_MapTileWidget>(this, MapTileClass);
					if (TileWidget)
					{
						GeneratedTileWidgets.Add(TileWidget);

						UCanvasPanelSlot* CanvasSlot = CanvasPanel_Root->AddChildToCanvas(TileWidget);
						if (CanvasSlot)
						{
							CanvasSlot->SetPosition(Pos);
							CanvasSlot->SetSize(Size);
							CanvasSlot->SetAlignment(FVector2D(0.f, 0.f));
							CanvasSlot->SetAnchors(FAnchors(0.f, 0.f, 0.f, 0.f));
							CanvasSlot->SetZOrder(Tile.ZOrder);
						}

						TileWidget->InitializeTile(Tile);
					}
				}
			}
		}
	}

	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::DismissMarkerMenu()
{
	if (MarkerMenuInstance)
	{
		if (MarkerMenuClosedHandle.IsValid())
		{
			MarkerMenuInstance->OnMenuClosed.Remove(MarkerMenuClosedHandle);
			MarkerMenuClosedHandle.Reset();
		}
		MarkerMenuInstance->RemoveFromParent();
		MarkerMenuInstance = nullptr;
	}
}

void UGWM_WorldMapWidget::HandleMarkerMenuClosed()
{
	if (MarkerMenuInstance && MarkerMenuClosedHandle.IsValid())
	{
		MarkerMenuInstance->OnMenuClosed.Remove(MarkerMenuClosedHandle);
	}
	MarkerMenuClosedHandle.Reset();
	MarkerMenuInstance = nullptr;
}

void UGWM_WorldMapWidget::NativeDestruct()
{
	ResetMouseInteractionState();
	ClearHoverState();
	DismissMarkerMenu();
	UnbindAndClearLegendWidgets();

	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnPOIRegistered.RemoveDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnPOIUnregistered.RemoveDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnPOILocationChanged.RemoveDynamic(this, &UGWM_WorldMapWidget::OnPOICacheChanged);
			MapSubsystem->OnRegionUnlocked.RemoveDynamic(this, &UGWM_WorldMapWidget::OnRegionUnlockedHandler);
			MapSubsystem->OnUnlockedRegionsReplaced.RemoveDynamic(this, &UGWM_WorldMapWidget::OnUnlockedRegionsReplacedHandler);
			MapSubsystem->OnTileTexturesLoaded.RemoveDynamic(this, &UGWM_WorldMapWidget::HandleTileTexturesLoaded);
			MapSubsystem->OnMapDataAssetChanged.RemoveDynamic(this, &UGWM_WorldMapWidget::HandleMapDataAssetChanged);
			if (MapBoundsChangedHandle.IsValid())
			{
				MapSubsystem->OnMapBoundsChanged.Remove(MapBoundsChangedHandle);
			}
		}
	}
	MapBoundsChangedHandle.Reset();

	OnVisibilityChanged.RemoveDynamic(this, &UGWM_WorldMapWidget::HandleWidgetVisibilityChanged);

	if (UGWM_MapPlayerProxyComponent* BoundProxy = BoundFastTravelProxy.Get())
	{
		BoundProxy->OnFastTravelResultDelegate.RemoveDynamic(this, &UGWM_WorldMapWidget::HandleFastTravelResult);
	}
	BoundFastTravelProxy.Reset();

	for (UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
	{
		if (TileWidget) TileWidget->RemoveFromParent();
	}
	GeneratedTileWidgets.Reset();

	CachedClusters.Reset();
	CachedClusterDrawOrder.Reset();
	LocationTextSizeCache.Reset();
	ClusterTextSizeCache.Reset();
	QuestNumberTextSizeCache.Reset();

	Super::NativeDestruct();
}

void UGWM_WorldMapWidget::HandleMapDataAssetChanged(UGWM_MapDataAsset* NewAsset)
{
	ClearPOIFilters();
	SyncBrushesFromDataAsset(NewAsset);
	InitializeMapTiles();
	RebuildLegendWidgets(NewAsset);
	bClustersDirty = true;
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::HandleActiveConfigChanged()
{
	bClustersDirty = true;
	if (!UGWM_MapSettings::GetActiveConfig().bEnableCustomMarkers)
	{
		DismissMarkerMenu();
	}
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::HandleMapBoundsChanged()
{
	InitializeMapTiles();
	bClustersDirty = true;
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::HandleFastTravelResult(bool bSuccess, FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId)
{
	if (bSuccess)
	{
		UGWM_MapPOIComponent* DestinationPOI = nullptr;
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				if (DestinationStablePOIId.IsValid())
				{
					DestinationPOI = MapSubsystem->FindPOIByStableId(DestinationStablePOIId);
				}
				if (!DestinationPOI)
				{
					DestinationPOI = MapSubsystem->FindFastTravelPOINearLocation(DestinationLocation, FastTravelResultLookupRadius);
					if (DestinationPOI && DestinationPOITag.IsValid() && !DestinationPOI->POIType.MatchesTagExact(DestinationPOITag))
					{
						DestinationPOI = nullptr;
					}
				}
			}
		}

		OnFastTravelTriggeredByLocation(DestinationPOITag, DestinationLocation);
		OnFastTravelTriggered(DestinationPOI);
	}
	else
	{
		OnFastTravelFailed(DestinationPOITag, DestinationLocation, DestinationStablePOIId);
	}
}

void UGWM_WorldMapWidget::OnPOICacheChanged(class UGWM_MapPOIComponent* POI)
{
	bClustersDirty = true;
}

void UGWM_WorldMapWidget::OnRegionUnlockedHandler(FGameplayTag RegionTag)
{
	bClustersDirty = true;
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::OnUnlockedRegionsReplacedHandler()
{
	bClustersDirty = true;
	RequestMapRetainerRender();
}

void UGWM_WorldMapWidget::HandleWidgetVisibilityChanged(ESlateVisibility InVisibility)
{
	if (InVisibility != ESlateVisibility::Visible && InVisibility != ESlateVisibility::HitTestInvisible && InVisibility != ESlateVisibility::SelfHitTestInvisible)
	{
		ResetMouseInteractionState();
		ClearHoverState();
		DismissMarkerMenu();
	}
	else
	{
		RequestMapRetainerRender();
	}
}

void UGWM_WorldMapWidget::SetPOITypeFiltered(FGameplayTag POITag, bool bFiltered)
{
	if (!POITag.IsValid()) return;
	if (bFiltered)
	{
		FilteredPOITags.Add(POITag);
	}
	else
	{
		FilteredPOITags.Remove(POITag);
	}
	bClustersDirty = true;
	SyncLegendWidgetsFilterVisuals();
}

void UGWM_WorldMapWidget::TogglePOITypeFilter(FGameplayTag POITag)
{
	if (!POITag.IsValid()) return;
	if (FilteredPOITags.Contains(POITag))
	{
		FilteredPOITags.Remove(POITag);
	}
	else
	{
		FilteredPOITags.Add(POITag);
	}
	bClustersDirty = true;
	SyncLegendWidgetsFilterVisuals();
}

bool UGWM_WorldMapWidget::IsPOITypeFiltered(FGameplayTag POITag) const
{
	if (!POITag.IsValid() || FilteredPOITags.Num() == 0) return false;
	if (FilteredPOITags.Contains(POITag)) return true;
	for (const FGameplayTag& FilteredTag : FilteredPOITags)
	{
		if (POITag.MatchesTag(FilteredTag)) return true;
	}
	return false;
}

void UGWM_WorldMapWidget::ClearPOIFilters()
{
	FilteredPOITags.Empty();
	bClustersDirty = true;
	SyncLegendWidgetsFilterVisuals();
}

void UGWM_WorldMapWidget::OnLegendFilterToggledHandler(FGameplayTag POITag, bool bVisible)
{
	SetPOITypeFiltered(POITag, !bVisible);
}

FVector2D UGWM_WorldMapWidget::MeasureCachedText(const FString& Text, const FSlateFontInfo& Font, TMap<FGWM_TextMeasureKey, FVector2D>& Cache) const
{
	const FSlateFontInfo EffectiveFont = (Font.HasValidFont() && Font.Size > 0) ? Font : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
	const FGWM_TextMeasureKey Key = FGWM_TextMeasureKey::Make(Text, EffectiveFont);
	if (const FVector2D* CachedSize = Cache.Find(Key)) return *CachedSize;

	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer()) return FVector2D(static_cast<float>(Text.Len() * 7), 14.0f);

	TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D TextSize = FontMeasure->Measure(Text, EffectiveFont);
	if (Cache.Num() >= GWM_WorldMapTextMeasureCacheLimit) Cache.Reset();
	Cache.Add(Key, TextSize);
	return TextSize;
}

void UGWM_WorldMapWidget::GetTileUIPlacement(const FGWM_MapTileConfig& TileConfig, FVector2D& OutPosition, FVector2D& OutSize) const
{
	OutPosition = FVector2D::ZeroVector;
	OutSize = FVector2D::ZeroVector;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			// UE世界坐标: X为北(上)，Y为东(右)
			// 切片的世界左上角 (最北，最西): X = Center + Extent, Y = Center - Extent
			FVector TopLeftWorld(TileConfig.WorldCenter.X + TileConfig.WorldExtent.X, TileConfig.WorldCenter.Y - TileConfig.WorldExtent.Y, 0.f);

			// 切片的世界右下角 (最南，最东): X = Center - Extent, Y = Center + Extent
			FVector BottomRightWorld(TileConfig.WorldCenter.X - TileConfig.WorldExtent.X, TileConfig.WorldCenter.Y + TileConfig.WorldExtent.Y, 0.f);

			// 将世界坐标映射为 0-1 的大地图 UV 坐标 (0,0 在左上角)
			FVector2D TopLeftUV = MapSubsystem->ConvertWorldToNormalized2D(TopLeftWorld);
			FVector2D BottomRightUV = MapSubsystem->ConvertWorldToNormalized2D(BottomRightWorld);

			// 转换为在 CanvasPanel 上的像素绝对位置和大小
			OutPosition = TopLeftUV * BaseMapSize;
			OutSize = (BottomRightUV - TopLeftUV) * BaseMapSize;
		}
	}
}

void UGWM_WorldMapWidget::ResetMouseInteractionState()
{
	bIsDragging = false;
	bIsLeftMousePressed = false;
	bIsMiddleMousePressed = false;
	bIsRightMousePressed = false;
}

void UGWM_WorldMapWidget::ClearHoverState()
{
	HoveredFastTravelStableId.Invalidate();
	HoveredFastTravelPOI.Reset();
	HoveredSinglePOIStableId.Invalidate();
	HoveredSinglePOITag = FGameplayTag::EmptyTag;
	HoveredSinglePOIName = FText::GetEmpty();
	bHoveredSinglePOICanFastTravel = false;
	HoveredSinglePOIScreenPos = FVector2D::ZeroVector;
	HoveredMarkerId.Invalidate();
	HoveredMarkerTag = FGameplayTag::EmptyTag;
	HoveredMarkerScreenPos = FVector2D::ZeroVector;
	HoveredQuestTag = FGameplayTag::EmptyTag;
	HoveredQuestTitle = FText::GetEmpty();
	HoveredQuestObjective = FText::GetEmpty();
	HoveredQuestScreenPos = FVector2D::ZeroVector;
}

void UGWM_WorldMapWidget::ComputeOverlayPanelRects(
	const FGeometry& WidgetGeometry,
	bool bPreferPaintGeometry,
	FSlateRect& OutLegendRect,
	bool& bOutHasLegendRect,
	FSlateRect& OutZoomRect,
	bool& bOutHasZoomRect) const
{
	OutLegendRect = FSlateRect(0.f, 0.f, 0.f, 0.f);
	bOutHasLegendRect = false;
	OutZoomRect = FSlateRect(0.f, 0.f, 0.f, 0.f);
	bOutHasZoomRect = false;

	auto ResolveOverlayRect = [&](const UWidget* OverlayWidget, FSlateRect& OutRect, bool& bOutValid)
	{
		if (!OverlayWidget || !OverlayWidget->IsVisible()) return;
		const FGeometry& PreferredGeom = bPreferPaintGeometry ? OverlayWidget->GetPaintSpaceGeometry() : OverlayWidget->GetTickSpaceGeometry();
		const FGeometry& FallbackGeom = bPreferPaintGeometry ? OverlayWidget->GetTickSpaceGeometry() : OverlayWidget->GetPaintSpaceGeometry();
		const FGeometry& EffectiveGeom = (PreferredGeom.GetLocalSize().X > 0.0f && PreferredGeom.GetLocalSize().Y > 0.0f) ? PreferredGeom : FallbackGeom;
		if (EffectiveGeom.GetLocalSize().X > 0.0f && EffectiveGeom.GetLocalSize().Y > 0.0f)
		{
			const FVector2D LocalTopLeft = WidgetGeometry.AbsoluteToLocal(EffectiveGeom.GetAbsolutePosition());
			const FVector2D LocalBottomRight = WidgetGeometry.AbsoluteToLocal(EffectiveGeom.LocalToAbsolute(EffectiveGeom.GetLocalSize()));
			const FVector2D MinPt(FMath::Min(LocalTopLeft.X, LocalBottomRight.X), FMath::Min(LocalTopLeft.Y, LocalBottomRight.Y));
			const FVector2D MaxPt(FMath::Max(LocalTopLeft.X, LocalBottomRight.X), FMath::Max(LocalTopLeft.Y, LocalBottomRight.Y));
			OutRect = FSlateRect(MinPt.X, MinPt.Y, MaxPt.X, MaxPt.Y);
			bOutValid = true;
		}
	};

	ResolveOverlayRect(LegendContainer, OutLegendRect, bOutHasLegendRect);
	ResolveOverlayRect(ProgressBar_Zoom, OutZoomRect, bOutHasZoomRect);
}

bool UGWM_WorldMapWidget::IsUnderOverlayPanelRects(
	const FVector2D& Center,
	const FVector2D& Size,
	const FSlateRect& LegendRect,
	bool bHasLegendRect,
	const FSlateRect& ZoomRect,
	bool bHasZoomRect) const
{
	const FSlateRect ItemRect(Center.X - Size.X * 0.5f, Center.Y - Size.Y * 0.5f, Center.X + Size.X * 0.5f, Center.Y + Size.Y * 0.5f);
	if (bHasLegendRect && FSlateRect::DoRectanglesIntersect(LegendRect, ItemRect)) return true;
	if (bHasZoomRect && FSlateRect::DoRectanglesIntersect(ZoomRect, ItemRect)) return true;
	return false;
}

bool UGWM_WorldMapWidget::IsCustomMarkerOwnedByLocalPlayer(const UGWM_MapPlayerProxyComponent* LocalProxy, const FGuid& MarkerID) const
{
	if (!LocalProxy || !MarkerID.IsValid()) return false;
	return LocalProxy->CustomMarkers.ContainsByPredicate([&MarkerID](const FGWM_CustomMarker& M)
	{
		return M.MarkerID == MarkerID;
	});
}

UGWM_WorldMapWidget::FMapHitResult UGWM_WorldMapWidget::ResolveTopHitAtLocalPosition(const FGeometry& InGeometry, const FVector2D& LocalMousePos) const
{
	FMapHitResult Result;

	FSlateRect LegendRect, ZoomRect;
	bool bHasLegendRect = false, bHasZoomRect = false;
	ComputeOverlayPanelRects(InGeometry, false, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect);

	// 过滤顶层遮挡面板区域（图例 / 缩放条），杜绝隐形点击穿透
	if (IsUnderOverlayPanelRects(LocalMousePos, FVector2D::ZeroVector, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) return Result;

	UWorld* World = GetWorld();
	UGWM_MapManagerSubsystem* MapSubsystem = World ? World->GetSubsystem<UGWM_MapManagerSubsystem>() : nullptr;
	UGWM_QuestTrackingSubsystem* QuestTracking = World ? World->GetSubsystem<UGWM_QuestTrackingSubsystem>() : nullptr;
	const UGWM_MapDataAsset* DataAsset = MapSubsystem ? MapSubsystem->GetMapDataAsset() : nullptr;
	const FVector2D ViewportCenter = InGeometry.GetLocalSize() * 0.5f;

	// 按视觉由顶到底、同层取最近的统一顺序执行命中测试：
	// Layer 1 (最顶层): 任务追踪 POI
	if (QuestTracking)
	{
		float BestDistSq = FMath::Square(QuestPOIIconSize.X * 0.7f);
		for (const FGWM_QuestPOIEntry& QuestPOI : QuestTracking->GetQuestPOIs())
		{
			const FVector2D ScreenPos = (QuestPOI.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
			if (IsUnderOverlayPanelRects(ScreenPos, QuestPOIIconSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
			const float DistSq = FVector2D::DistSquared(ScreenPos, LocalMousePos);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Result.Kind = EMapHitKind::Quest;
				Result.StableId = QuestPOI.SubTargetId;
				Result.SemanticTag = (QuestPOI.bIsDynamicNPCTarget && QuestPOI.NPCTag.IsValid()) ? QuestPOI.NPCTag : QuestPOI.QuestTag;
				Result.Title = QuestPOI.QuestTitle;
				Result.Subtitle = QuestPOI.ObjectiveText;
				Result.ScreenPos = ScreenPos;
			}
		}
		if (Result.Kind != EMapHitKind::None) return Result;
	}

	// Layer 2: 玩家自定义标记
	if (MapSubsystem)
	{
		float BestDistSq = FMath::Square(CustomMarkerHitThreshold);
		for (const FGWM_CustomMarker& Marker : MapSubsystem->GetVisibleCustomMarkerCache())
		{
			const FVector2D MarkerScreenPos = (Marker.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
			FVector2D RenderSize = CustomMarkerIconSize;
			if (DataAsset)
			{
				const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Marker.IconTag);
				if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize) RenderSize = Config.IconSize;
			}
			if (IsUnderOverlayPanelRects(MarkerScreenPos, RenderSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
			const float DistSq = FVector2D::DistSquared(MarkerScreenPos, LocalMousePos);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Result.Kind = EMapHitKind::CustomMarker;
				Result.StableId = Marker.MarkerID;
				Result.SemanticTag = Marker.IconTag;
				Result.ScreenPos = MarkerScreenPos;
			}
		}
		if (Result.Kind != EMapHitKind::None) return Result;
	}

	// Layer 3: 豁免聚类 (bNeverCluster) 与高优先级 (MaxPriority >= 50) 单点 POI
	const float SingleHitThresholdSq = FMath::Square(POIHitThreshold);
	{
		float BestDistSq = SingleHitThresholdSq;
		for (int32 Idx = 0; Idx < CachedClusters.Num(); ++Idx)
		{
			const FMapClusterNode& Node = CachedClusters[Idx];
			if (Node.Count != 1 || (!Node.bNeverCluster && Node.MaxPriority < 50)) continue;
			const FVector2D RenderSize = bOverrideDataAssetIconSize ? POIIconSize : Node.CachedIconSize;
			if (IsUnderOverlayPanelRects(Node.ScreenPosition, RenderSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
			const float DistSq = FVector2D::DistSquared(Node.ScreenPosition, LocalMousePos);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Result.Kind = EMapHitKind::SinglePOI;
				Result.ClusterIndex = Idx;
				Result.StableId = Node.StablePOIId;
				Result.SemanticTag = Node.FirstPOITag;
				Result.Title = Node.LocationName;
				Result.ScreenPos = Node.ScreenPosition;
				Result.bCanFastTravel = Node.bCanFastTravel;
			}
		}
		if (Result.Kind != EMapHitKind::None) return Result;
	}

	// Layer 4: 多 POI 聚合簇 (Count > 1)，同层取最近
	{
		const float EffectiveClusterThreshold = ClusterDistanceThreshold * FMath::Max(0.1f, UGWM_MapSettings::GetActiveConfig().GlobalClusterDistanceScale);
		float BestDistSq = FMath::Square(FMath::Max(ClusterIconSize.X * 0.65f, EffectiveClusterThreshold * 0.5f));
		for (int32 Idx = 0; Idx < CachedClusters.Num(); ++Idx)
		{
			const FMapClusterNode& Node = CachedClusters[Idx];
			if (Node.Count <= 1) continue;
			if (IsUnderOverlayPanelRects(Node.ScreenPosition, ClusterIconSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
			const float DistSq = FVector2D::DistSquared(Node.ScreenPosition, LocalMousePos);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Result.Kind = EMapHitKind::MultiCluster;
				Result.ClusterIndex = Idx;
				Result.ScreenPos = Node.ScreenPosition;
			}
		}
		if (Result.Kind != EMapHitKind::None) return Result;
	}

	// Layer 5 (底层): 普通单点 POI
	{
		float BestDistSq = SingleHitThresholdSq;
		for (int32 Idx = 0; Idx < CachedClusters.Num(); ++Idx)
		{
			const FMapClusterNode& Node = CachedClusters[Idx];
			if (Node.Count != 1 || Node.bNeverCluster || Node.MaxPriority >= 50) continue;
			const FVector2D RenderSize = bOverrideDataAssetIconSize ? POIIconSize : Node.CachedIconSize;
			if (IsUnderOverlayPanelRects(Node.ScreenPosition, RenderSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
			const float DistSq = FVector2D::DistSquared(Node.ScreenPosition, LocalMousePos);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Result.Kind = EMapHitKind::SinglePOI;
				Result.ClusterIndex = Idx;
				Result.StableId = Node.StablePOIId;
				Result.SemanticTag = Node.FirstPOITag;
				Result.Title = Node.LocationName;
				Result.ScreenPos = Node.ScreenPosition;
				Result.bCanFastTravel = Node.bCanFastTravel;
			}
		}
	}

	return Result;
}

void UGWM_WorldMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 联机客户端 PlayerState 晚于 UI 复制就绪时自动补绑快速传送结果委托
	if (!BoundFastTravelProxy.IsValid())
	{
		EnsureFastTravelProxyBound();
	}

	// 平滑插值缩放
	if (!FMath::IsNearlyEqual(CurrentZoom, TargetZoom, 0.001f))
	{
		CurrentZoom = FMath::FInterpTo(CurrentZoom, TargetZoom, InDeltaTime, ZoomInterpSpeed);
		if (bIsZoomInterping && CurrentZoom > 0.0f && BaseMapSize.X > 0.0f && BaseMapSize.Y > 0.0f)
		{
			// 严格锚定鼠标下世界坐标，消除独立插值造成的漂移
			const FVector2D ViewportCenter = MyGeometry.GetLocalSize() * 0.5f;
			const FVector2D OffsetFromCenter = ZoomAnchorLocalPos - ViewportCenter;
			CurrentPan = ZoomAnchorMouseUV - OffsetFromCenter / (BaseMapSize * CurrentZoom);
		}
	}
	else
	{
		bIsZoomInterping = false;
	}

	// 平滑插值平移 (若非滚轮缩放引起的平移)
	if (!bIsZoomInterping && !CurrentPan.Equals(TargetPan, 0.001f))
	{
		CurrentPan = FMath::Vector2DInterpTo(CurrentPan, TargetPan, InDeltaTime, PanInterpSpeed);
	}

	const FVector2D ViewportSize = MyGeometry.GetLocalSize();

	// 视口自适应平移边界钳制 (防止边缘暴露空白，且小尺寸时自动居中，X/Y轴独立钳制并适配缩放插值)
	if (bClampPanToViewportBounds && CurrentZoom > 0.0f && TargetZoom > 0.0f && BaseMapSize.X > 0.0f && BaseMapSize.Y > 0.0f)
	{
		if (ViewportSize.X > 0.0f && ViewportSize.Y > 0.0f)
		{
			auto ClampPanForZoom = [&](FVector2D& InOutPan, float InZoom)
			{
				const FVector2D MapScale = BaseMapSize * InZoom;
				const FVector2D HalfViewportUV = (ViewportSize * 0.5f) / MapScale;
				InOutPan.X = (MapScale.X > ViewportSize.X) ? FMath::Clamp(InOutPan.X, HalfViewportUV.X, 1.0f - HalfViewportUV.X) : 0.5f;
				InOutPan.Y = (MapScale.Y > ViewportSize.Y) ? FMath::Clamp(InOutPan.Y, HalfViewportUV.Y, 1.0f - HalfViewportUV.Y) : 0.5f;
			};
			ClampPanForZoom(TargetPan, TargetZoom);
			ClampPanForZoom(CurrentPan, CurrentZoom);
		}
	}

	// 更新缩放进度条
	if (ProgressBar_Zoom && MaxZoom > MinZoom)
	{
		float ZoomPercent = (CurrentZoom - MinZoom) / (MaxZoom - MinZoom);
		ProgressBar_Zoom->SetPercent(ZoomPercent);
	}

	if (CanvasPanel_Root)
	{
		// 1. 设置缩放
		CanvasPanel_Root->SetRenderScale(FVector2D(CurrentZoom, CurrentZoom));

		// 2. 设置平移 (公式: 目标将 CurrentPan UV 点对齐到视口中心)
		const FVector2D ViewportCenter = ViewportSize * 0.5f;
		const FVector2D Translation = ViewportCenter - CurrentPan * BaseMapSize * CurrentZoom;

		CanvasPanel_Root->SetRenderTransformPivot(FVector2D::ZeroVector);
		CanvasPanel_Root->SetRenderTranslation(Translation);
	}

	// 仅在平移/缩放/尺寸变化或存在迷雾动画帧时按需请求 MapRetainerBox 渲染，保留 EffectMaterial 与保留渲染收益
	if (MapRetainerBox && MapRetainerBox->IsRetainRendering())
	{
		bool bNeedsRetainerRender = !CurrentPan.Equals(LastRenderedPan, 0.0001f)
			|| !FMath::IsNearlyEqual(CurrentZoom, LastRenderedZoom, 0.0001f)
			|| !ViewportSize.Equals(LastRenderedLocalSize, 0.5f);

		if (!bNeedsRetainerRender)
		{
			for (const UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
			{
				if (TileWidget && TileWidget->IsFogAnimating())
				{
					bNeedsRetainerRender = true;
					break;
				}
			}
		}

		if (bNeedsRetainerRender)
		{
			LastRenderedPan = CurrentPan;
			LastRenderedZoom = CurrentZoom;
			LastRenderedLocalSize = ViewportSize;
			MapRetainerBox->RequestRender();
		}
	}

	// 隐藏 UMG 树中的玩家箭头，由 NativePaint 最高层级批次绘制以杜绝被 POI/区域遮挡
	if (PlayerArrowWidget)
	{
		PlayerArrowWidget->SetVisibility(ESlateVisibility::Hidden);
	}
}

FReply UGWM_WorldMapWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	DismissMarkerMenu();

	const float Delta = InMouseEvent.GetWheelDelta();
	if (!FMath::IsNearlyZero(Delta))
	{
		const float OldZoom = TargetZoom;
		const float NewZoom = FMath::Clamp(TargetZoom + (Delta * ZoomStep), MinZoom, MaxZoom);

		if (!FMath::IsNearlyEqual(OldZoom, NewZoom) && BaseMapSize.X > 0.f && BaseMapSize.Y > 0.f)
		{
			// 计算当前鼠标在视口本地空间相对于视口中心的像素偏移
			const FVector2D LocalMousePos = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
			const FVector2D ViewportCenter = InGeometry.GetLocalSize() * 0.5f;
			const FVector2D OffsetFromCenter = LocalMousePos - ViewportCenter;

			// 保持鼠标下的世界 UV 不变：MouseUV = TargetPan + Offset / (BaseMapSize * OldZoom)
			// 缩放后新的中心点：NewPan = MouseUV - Offset / (BaseMapSize * NewZoom)
			const FVector2D MouseUV = TargetPan + OffsetFromCenter / (BaseMapSize * OldZoom);
			FVector2D NewPan = MouseUV - OffsetFromCenter / (BaseMapSize * NewZoom);
			NewPan.X = FMath::Clamp(NewPan.X, 0.0f, 1.0f);
			NewPan.Y = FMath::Clamp(NewPan.Y, 0.0f, 1.0f);

			SetZoom(NewZoom, false);
			FocusOnLocation(NewPan, false);

			bIsZoomInterping = true;
			ZoomAnchorMouseUV = MouseUV;
			ZoomAnchorLocalPos = LocalMousePos;
		}
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}

FReply UGWM_WorldMapWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	DismissMarkerMenu();
	bIsZoomInterping = false;

	const FKey EffectingButton = InMouseEvent.GetEffectingButton();
	const FVector2D LocalMousePos = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());

	// 拖拽平移：支持左键或中键（统一在 Slate 本地坐标空间记录，杜绝高 DPI 缩放脱节）
	if (EffectingButton == EKeys::LeftMouseButton || EffectingButton == EKeys::MiddleMouseButton)
	{
		if (EffectingButton == EKeys::LeftMouseButton) bIsLeftMousePressed = true;
		else bIsMiddleMousePressed = true;

		bIsDragging = true;
		TargetPan = CurrentPan; // 同步防止拖拽开始时因插值产生瞬移
		HoveredFastTravelPOI.Reset();
		LeftMousePressedPosition = LocalMousePos;
		LastMousePosition = LocalMousePos;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	// 标记菜单：支持右键
	else if (EffectingButton == EKeys::RightMouseButton)
	{
		bIsRightMousePressed = true;
		HoveredFastTravelPOI.Reset();
		RightMousePressedPosition = LocalMousePos;
		return FReply::Handled().CaptureMouse(TakeWidget());
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UGWM_WorldMapWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FKey EffectingButton = InMouseEvent.GetEffectingButton();
	const FVector2D LocalMousePos = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());

	auto MakeConditionalReleaseReply = [&]() -> FReply
	{
		if (!bIsLeftMousePressed && !bIsMiddleMousePressed && !bIsRightMousePressed) return FReply::Handled().ReleaseMouseCapture();
		return FReply::Handled();
	};

	const bool bIsLeftUp = (EffectingButton == EKeys::LeftMouseButton && bIsLeftMousePressed);
	const bool bIsMiddleUp = (EffectingButton == EKeys::MiddleMouseButton && bIsMiddleMousePressed);

	if (bIsLeftUp || bIsMiddleUp)
	{
		if (bIsLeftUp) bIsLeftMousePressed = false;
		if (bIsMiddleUp) bIsMiddleMousePressed = false;
		bIsDragging = (bIsLeftMousePressed || bIsMiddleMousePressed);

		const bool bIsClick = FVector2D::Distance(LeftMousePressedPosition, LocalMousePos) < 10.0f;
		if (bIsClick)
		{
			DismissMarkerMenu();

			const FMapHitResult Hit = ResolveTopHitAtLocalPosition(InGeometry, LocalMousePos);
			UWorld* World = GetWorld();
			UGWM_MapManagerSubsystem* MapSubsystem = World ? World->GetSubsystem<UGWM_MapManagerSubsystem>() : nullptr;
			UGWM_TrackingSubsystem* TrackingSub = World ? World->GetSubsystem<UGWM_TrackingSubsystem>() : nullptr;

			switch (Hit.Kind)
			{
			case EMapHitKind::Quest:
				if (TrackingSub)
				{
					FGWM_TrackableId QuestId;
					QuestId.StableId = Hit.StableId;
					QuestId.SemanticTag = Hit.SemanticTag;
					if (TrackingSub->GetPrimaryTargetId() == QuestId) TrackingSub->ClearPrimaryTarget();
					else TrackingSub->SetPrimaryTarget(QuestId);
				}
				break;

			case EMapHitKind::CustomMarker:
				if (TrackingSub)
				{
					FGWM_TrackableId MarkerId;
					MarkerId.StableId = Hit.StableId;
					MarkerId.SemanticTag = Hit.SemanticTag;
					if (TrackingSub->GetPrimaryTargetId() == MarkerId) TrackingSub->ClearPrimaryTarget();
					else TrackingSub->SetPrimaryTarget(MarkerId);
				}
				break;

			case EMapHitKind::MultiCluster:
				if (bIsLeftUp && CachedClusters.IsValidIndex(Hit.ClusterIndex))
				{
					const FMapClusterNode& Node = CachedClusters[Hit.ClusterIndex];
					const FVector2D ViewportCenter = InGeometry.GetLocalSize() * 0.5f;
					const FVector2D MapScale = BaseMapSize * CurrentZoom;
					if (MapScale.X > 0.0f && MapScale.Y > 0.0f)
					{
						const FVector2D ClusterUV = (Node.ScreenPosition - ViewportCenter) / MapScale + CurrentPan;
						SetZoom(FMath::Min(FMath::Max(CurrentZoom * 1.6f, CurrentZoom + ZoomStep * 2.5f), MaxZoom), false);
						FocusOnLocation(ClusterUV, false);
					}
				}
				break;

			case EMapHitKind::SinglePOI:
				// 中键点击允许快速传送的 POI 统一委托 MapSubsystem 触发快速传送；左键点击切换主追踪
				if (bIsMiddleUp && Hit.bCanFastTravel && MapSubsystem)
				{
					EnsureFastTravelProxyBound();
					if (Hit.StableId.IsValid())
					{
						MapSubsystem->RequestFastTravelToPOI(GetOwningPlayer(), Hit.StableId);
					}
					else if (CachedClusters.IsValidIndex(Hit.ClusterIndex))
					{
						if (UGWM_MapPOIComponent* POI = CachedClusters[Hit.ClusterIndex].FirstPOI.Get())
						{
							MapSubsystem->RequestFastTravelToPOI(GetOwningPlayer(), POI->GetStablePOIId());
						}
					}
				}
				else if (bIsLeftUp && TrackingSub)
				{
					FGWM_TrackableId POIId;
					POIId.StableId = Hit.StableId;
					POIId.SemanticTag = Hit.SemanticTag;
					if (TrackingSub->GetPrimaryTargetId() == POIId) TrackingSub->ClearPrimaryTarget();
					else TrackingSub->SetPrimaryTarget(POIId);
				}
				break;

			default:
				break;
			}
		}

		return MakeConditionalReleaseReply();
	}
	else if (bIsRightMousePressed && EffectingButton == EKeys::RightMouseButton)
	{
		bIsRightMousePressed = false;

		// 防误触：如果拖拽了很短距离，则认为是点击（本地 Slate 空间判定）
		if (FVector2D::Distance(RightMousePressedPosition, LocalMousePos) < 10.0f)
		{
			FSlateRect LegendRect, ZoomRect;
			bool bHasLegendRect = false, bHasZoomRect = false;
			ComputeOverlayPanelRects(InGeometry, false, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect);
			if (IsUnderOverlayPanelRects(LocalMousePos, FVector2D::ZeroVector, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) return MakeConditionalReleaseReply();

			const FVector2D LocalSize = InGeometry.GetLocalSize();
			const FVector2D ViewportCenter = LocalSize * 0.5f;
			const FVector2D MapScale = BaseMapSize * CurrentZoom;
			if (!FMath::IsFinite(MapScale.X) || !FMath::IsFinite(MapScale.Y) || FMath::IsNearlyZero(MapScale.X) || FMath::IsNearlyZero(MapScale.Y)) return MakeConditionalReleaseReply();

			// 逆推 UV 公式
			const FVector2D TargetUV = (LocalMousePos - ViewportCenter) / MapScale + CurrentPan;
			const bool bTargetUVValid = FMath::IsFinite(TargetUV.X) && FMath::IsFinite(TargetUV.Y) &&
				TargetUV.X >= 0.0f && TargetUV.X <= 1.0f && TargetUV.Y >= 0.0f && TargetUV.Y <= 1.0f;

			if (UWorld* World = GetWorld())
			{
				if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
				{
					const TArray<FGWM_CustomMarker>& CustomMarkers = MapSubsystem->GetVisibleCustomMarkerCache();
					const UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset();
					UGWM_MapPlayerProxyComponent* LocalProxy = MapSubsystem->GetLocalPlayerProxy();

					// 右键命中按最近距离选择标记（排除顶层面板遮挡区域）
					float BestMarkerDistSq = FMath::Square(CustomMarkerHitThreshold);
					const FGWM_CustomMarker* NearestMarker = nullptr;
					for (const FGWM_CustomMarker& Marker : CustomMarkers)
					{
						const FVector2D MarkerScreenPos = (Marker.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
						FVector2D RenderSize = CustomMarkerIconSize;
						if (DataAsset)
						{
							const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Marker.IconTag);
							if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize) RenderSize = Config.IconSize;
						}
						if (IsUnderOverlayPanelRects(MarkerScreenPos, RenderSize, LegendRect, bHasLegendRect, ZoomRect, bHasZoomRect)) continue;
						const float DistSq = FVector2D::DistSquared(MarkerScreenPos, LocalMousePos);
						if (DistSq < BestMarkerDistSq)
						{
							BestMarkerDistSq = DistSq;
							NearestMarker = &Marker;
						}
					}

					if (NearestMarker)
					{
						// 归属判定严格以 LocalProxy 权威持有为准，杜绝同名/ID 冲突误删他人标记
						if (IsCustomMarkerOwnedByLocalPlayer(LocalProxy, NearestMarker->MarkerID))
						{
							LocalProxy->Server_RemoveCustomMarker(NearestMarker->MarkerID);
							if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
							{
								if (TrackingSub->GetPrimaryTargetId().StableId == NearestMarker->MarkerID) TrackingSub->ClearPrimaryTarget();
							}
						}
						else
						{
							MapSubsystem->ToggleCustomMarkerDimmedLocally(NearestMarker->MarkerID);
						}
					}
					else if (bTargetUVValid && UGWM_MapSettings::GetActiveConfig().bEnableCustomMarkers && MarkerMenuClass && DataAsset)
					{
						// 校验配置中至少存在一个有效自定义标记选项，避免弹出空菜单
						int32 ValidOptionCount = 0;
						for (const FGameplayTag& OptTag : DataAsset->CustomMarkerOptions)
						{
							if (OptTag.IsValid()) ++ValidOptionCount;
						}

						if (ValidOptionCount > 0)
						{
							DismissMarkerMenu();

							MarkerMenuInstance = CreateWidget<UGWM_MarkerMenuWidget>(this, MarkerMenuClass);
							if (MarkerMenuInstance)
							{
								MarkerMenuClosedHandle = MarkerMenuInstance->OnMenuClosed.AddUObject(this, &UGWM_WorldMapWidget::HandleMarkerMenuClosed);
								MarkerMenuInstance->InitMenu(TargetUV);

								const FVector2D EstimatedMenuSize(FMath::Max(120.0f, ValidOptionCount * 44.0f + 24.0f), 64.0f);
								constexpr float EdgeMargin = 8.0f;

								if (UCanvasPanel* RootCanvas = Cast<UCanvasPanel>(GetRootWidget()))
								{
									FVector2D ClampedLocalPos = LocalMousePos;
									if (LocalSize.X > EstimatedMenuSize.X + EdgeMargin * 2.0f)
									{
										ClampedLocalPos.X = FMath::Clamp(ClampedLocalPos.X, EdgeMargin, LocalSize.X - EstimatedMenuSize.X - EdgeMargin);
									}
									if (LocalSize.Y > EstimatedMenuSize.Y + EdgeMargin * 2.0f)
									{
										ClampedLocalPos.Y = FMath::Clamp(ClampedLocalPos.Y, EdgeMargin, LocalSize.Y - EstimatedMenuSize.Y - EdgeMargin);
									}

									if (UCanvasPanelSlot* MenuSlot = RootCanvas->AddChildToCanvas(MarkerMenuInstance))
									{
										MenuSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
										MenuSlot->SetAlignment(FVector2D(0.0f, 0.0f));
										MenuSlot->SetPosition(ClampedLocalPos);
										MenuSlot->SetAutoSize(true);
										MenuSlot->SetZOrder(100);
									}
								}
								else
								{
									// 无 RootCanvas 回退：将绝对屏幕坐标正确转换至视口逻辑坐标并钳制在视口安全边界内
									const FGeometry ViewportGeom = UWidgetLayoutLibrary::GetViewportWidgetGeometry(this);
									const FVector2D ViewportLocalSize = ViewportGeom.GetLocalSize();
									FVector2D ViewportLocalPos = (ViewportLocalSize.X > 1.0f && ViewportLocalSize.Y > 1.0f)
										? ViewportGeom.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition())
										: LocalMousePos;

									if (ViewportLocalSize.X > EstimatedMenuSize.X + EdgeMargin * 2.0f)
									{
										ViewportLocalPos.X = FMath::Clamp(ViewportLocalPos.X, EdgeMargin, ViewportLocalSize.X - EstimatedMenuSize.X - EdgeMargin);
									}
									if (ViewportLocalSize.Y > EstimatedMenuSize.Y + EdgeMargin * 2.0f)
									{
										ViewportLocalPos.Y = FMath::Clamp(ViewportLocalPos.Y, EdgeMargin, ViewportLocalSize.Y - EstimatedMenuSize.Y - EdgeMargin);
									}

									MarkerMenuInstance->AddToViewport(100);
									MarkerMenuInstance->SetPositionInViewport(ViewportLocalPos, false);
								}
							}
						}
					}
				}
			}
		}

		return MakeConditionalReleaseReply();
	}
	return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

FReply UGWM_WorldMapWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const FVector2D LocalMousePos = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());
		const FMapHitResult Hit = ResolveTopHitAtLocalPosition(InGeometry, LocalMousePos);

		if (Hit.Kind == EMapHitKind::SinglePOI && Hit.bCanFastTravel)
		{
			if (UWorld* World = GetWorld())
			{
				if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
				{
					EnsureFastTravelProxyBound();

					FGuid TargetStableId = Hit.StableId;
					if (!TargetStableId.IsValid() && CachedClusters.IsValidIndex(Hit.ClusterIndex))
					{
						if (UGWM_MapPOIComponent* POI = CachedClusters[Hit.ClusterIndex].FirstPOI.Get())
						{
							TargetStableId = POI->GetStablePOIId();
						}
					}

					if (TargetStableId.IsValid())
					{
						MapSubsystem->RequestFastTravelToPOI(GetOwningPlayer(), TargetStableId);
						return FReply::Handled();
					}
				}
			}
		}
	}

	return Super::NativeOnMouseButtonDoubleClick(InGeometry, InMouseEvent);
}

FReply UGWM_WorldMapWidget::NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FVector2D LocalMousePos = InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition());

	if (bIsDragging)
	{
		if (HoveredFastTravelPOI.IsValid())
		{
			HoveredFastTravelPOI.Reset();
		}

		const FVector2D Delta = LocalMousePos - LastMousePosition;

		// 将 Slate 本地空间像素的移动差值转换为归一化 UV 空间的差值（高 DPI 下光标与地图严格 1:1 跟随）
		// 注意方向：鼠标向右 (Delta.X > 0)，地图应该向右移，意味着中心点 UV 应该向左移 (UV.X 变小)
		if (CurrentZoom > 0.f && BaseMapSize.X > 0.f && BaseMapSize.Y > 0.f)
		{
			const FVector2D DeltaPan = -(Delta / (BaseMapSize * CurrentZoom));

			// 累加并钳制在 0-1 范围内
			TargetPan += DeltaPan;
			TargetPan.X = FMath::Clamp(TargetPan.X, 0.f, 1.f);
			TargetPan.Y = FMath::Clamp(TargetPan.Y, 0.f, 1.f);

			// 对于拖拽，我们希望完全跟随鼠标，不进行插值延迟
			CurrentPan = TargetPan;
		}

		LastMousePosition = LocalMousePos;
		return FReply::Handled();
	}

	ClearHoverState();

	if (!bIsRightMousePressed)
	{
		const FMapHitResult Hit = ResolveTopHitAtLocalPosition(InGeometry, LocalMousePos);
		switch (Hit.Kind)
		{
		case EMapHitKind::Quest:
			HoveredQuestTag = Hit.SemanticTag;
			HoveredQuestTitle = Hit.Title;
			HoveredQuestObjective = Hit.Subtitle;
			HoveredQuestScreenPos = Hit.ScreenPos;
			break;

		case EMapHitKind::CustomMarker:
			HoveredMarkerId = Hit.StableId;
			HoveredMarkerTag = Hit.SemanticTag;
			HoveredMarkerScreenPos = Hit.ScreenPos;
			break;

		case EMapHitKind::SinglePOI:
			HoveredSinglePOIStableId = Hit.StableId;
			HoveredSinglePOITag = Hit.SemanticTag;
			HoveredSinglePOIName = Hit.Title;
			bHoveredSinglePOICanFastTravel = Hit.bCanFastTravel;
			HoveredSinglePOIScreenPos = Hit.ScreenPos;
			if (Hit.bCanFastTravel)
			{
				HoveredFastTravelStableId = Hit.StableId;
				if (CachedClusters.IsValidIndex(Hit.ClusterIndex))
				{
					HoveredFastTravelPOI = CachedClusters[Hit.ClusterIndex].FirstPOI;
				}
			}
			break;

		case EMapHitKind::MultiCluster:
		case EMapHitKind::None:
		default:
			break;
		}
	}

	return Super::NativeOnMouseMove(InGeometry, InMouseEvent);
}

void UGWM_WorldMapWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseLeave(InMouseEvent);
	ClearHoverState();
}

void UGWM_WorldMapWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	ResetMouseInteractionState();
}

void UGWM_WorldMapWidget::SetZoom(float NewZoom, bool bInstant)
{
	TargetZoom = FMath::Clamp(NewZoom, MinZoom, MaxZoom);
	if (bInstant)
	{
		CurrentZoom = TargetZoom;
		bIsZoomInterping = false;
	}
}

void UGWM_WorldMapWidget::FocusOnLocation(const FVector2D& NormalizedLocation, bool bInstant)
{
	bIsZoomInterping = false;
	TargetPan = NormalizedLocation;
	if (bInstant)
	{
		CurrentPan = TargetPan;
	}
}

void UGWM_WorldMapWidget::FocusOnPlayer(bool bInstant)
{
	if (APawn* PlayerPawn = GetOwningPlayerPawn())
	{
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				FocusOnLocation(MapSubsystem->ConvertWorldToNormalized2D(PlayerPawn->GetActorLocation()), bInstant);
			}
		}
	}
}

void UGWM_WorldMapWidget::RebuildClusters(const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect) const
{
	if (!GetWorld()) return;
	UGWM_MapManagerSubsystem* MapSubsystem = GetWorld()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSubsystem) return;

	CachedClusters.Reset();
	CachedClusterDrawOrder.Reset();

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const bool bHasValidLocalSize = (LocalSize.X > 1.0f && LocalSize.Y > 1.0f);
	const FVector2D ViewportCenter = LocalSize * 0.5f;

	// 引入最大缩放解聚滞回带宽，防止 MaxZoom 边缘缩放时聚合簇频繁闪烁跳变
	const float HysteresisBand = FMath::Min(0.15f, FMath::Max(0.0f, (MaxZoom - MinZoom) * 0.05f));
	if (CurrentZoom >= MaxZoom - 0.05f)
	{
		bWasUnclusteredAtMaxZoom = true;
	}
	else if (CurrentZoom <= MaxZoom - 0.05f - HysteresisBand)
	{
		bWasUnclusteredAtMaxZoom = false;
	}

	const bool bDisableClustering = !ActiveConfig.bEnablePOIClustering || bWasUnclusteredAtMaxZoom;
	const bool bApplySemanticZoom = bEnableSemanticZoom && ActiveConfig.bEnableSemanticZoomFiltering;
	const float EffectiveClusterThreshold = FMath::Max(1.0f, ClusterDistanceThreshold) * FMath::Max(0.1f, ActiveConfig.GlobalClusterDistanceScale);
	const float ClusterDistanceThresholdSq = FMath::Square(EffectiveClusterThreshold);
	const float MaxClusterSpanSq = FMath::Square(EffectiveClusterThreshold * 4.5f);
	// 放宽聚类裁剪边距，避免视口边缘外的簇在平移时发生突变跳变
	const float ClusterPadding = EffectiveClusterThreshold * 5.0f + 256.0f;
	const FSlateRect LocalClusterRect(-ClusterPadding, -ClusterPadding, LocalSize.X + ClusterPadding, LocalSize.Y + ClusterPadding);
	const FSlateRect FallbackCullingRect = MyCullingRect.ExtendBy(ClusterPadding);

	UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset();
	const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& AllPOIs = MapSubsystem->GetRegisteredPOICache();

	struct FClusterCandidate
	{
		FVector2D ScreenPos = FVector2D::ZeroVector;
		FGameplayTag POIType;
		TWeakObjectPtr<UGWM_MapPOIComponent> POI;
		FGuid StablePOIId;
		FText LocationName;
		int32 Priority = 0;
		bool bCanFastTravel = false;
	};

	TArray<FClusterCandidate, TInlineAllocator<128>> ClusterableCandidates;
	TArray<FMapClusterNode, TInlineAllocator<32>> NeverClusterNodes;

	// 1.1 先遍历烘焙的离线静态 POI (World Partition 卸载态)
	for (const FGWM_BakedPOIEntry& Baked : MapSubsystem->GetBakedStaticPOIs())
	{
		if (IsPOITypeFiltered(Baked.POIType)) continue;
		if (MapSubsystem->FindPOIByStableId(Baked.StablePOIId) != nullptr) continue;

		if (bApplySemanticZoom)
		{
			if (DataAsset)
			{
				const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Baked.POIType);
				if (!Config.IsZoomVisible(CurrentZoom)) continue;
			}
			if (!Baked.IsZoomVisible(CurrentZoom)) continue;
		}

		if (!UGWM_VisibilityQuery::IsBakedPOIVisible(Baked, MapSubsystem, CurrentZoom, bApplySemanticZoom)) continue;

		const FVector2D ScreenPos = (Baked.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
		if (bHasValidLocalSize ? !LocalClusterRect.ContainsPoint(ScreenPos) : !FallbackCullingRect.ContainsPoint(ScreenPos)) continue;

		const bool bNeverCluster = bDisableClustering || (DataAsset ? DataAsset->GetIconConfig(Baked.POIType).bNeverCluster : false);
		if (bNeverCluster)
		{
			FMapClusterNode NewNode;
			NewNode.ScreenPosition = ScreenPos;
			NewNode.Count = 1;
			NewNode.FirstPOITag = Baked.POIType;
			NewNode.FirstPOI = nullptr;
			NewNode.StablePOIId = Baked.StablePOIId;
			NewNode.LocationName = Baked.LocationName;
			NewNode.bCanFastTravel = Baked.bCanFastTravel;
			NewNode.bNeverCluster = true;
			NewNode.MaxPriority = Baked.DisplayPriority;
			if (Baked.StablePOIId.IsValid()) NewNode.MemberStableIds.Add(Baked.StablePOIId);
			if (Baked.POIType.IsValid()) NewNode.MemberPOITags.Add(Baked.POIType);
			NeverClusterNodes.Add(NewNode);
		}
		else
		{
			FClusterCandidate& Cand = ClusterableCandidates.AddDefaulted_GetRef();
			Cand.ScreenPos = ScreenPos;
			Cand.POIType = Baked.POIType;
			Cand.POI = nullptr;
			Cand.StablePOIId = Baked.StablePOIId;
			Cand.LocationName = Baked.LocationName;
			Cand.Priority = Baked.DisplayPriority;
			Cand.bCanFastTravel = Baked.bCanFastTravel;
		}
	}

	// 1.2 遍历运行时活跃 POI
	for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POIWeak : AllPOIs)
	{
		UGWM_MapPOIComponent* POI = POIWeak.Get();
		if (!IsValid(POI)) continue;
		if (IsPOITypeFiltered(POI->POIType)) continue;

		if (bApplySemanticZoom)
		{
			if (DataAsset)
			{
				const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(POI->POIType);
				if (!Config.IsZoomVisible(CurrentZoom)) continue;
			}
			if (!POI->IsZoomVisible(CurrentZoom)) continue;
		}

		if (!UGWM_VisibilityQuery::IsPOIVisibleAtZoom(POI, MapSubsystem, CurrentZoom, bApplySemanticZoom)) continue;

		const FVector2D ScreenPos = (POI->CachedNormalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
		if (bHasValidLocalSize ? !LocalClusterRect.ContainsPoint(ScreenPos) : !FallbackCullingRect.ContainsPoint(ScreenPos)) continue;

		const bool bNeverCluster = bDisableClustering || (DataAsset ? DataAsset->GetIconConfig(POI->POIType).bNeverCluster : false);
		if (bNeverCluster)
		{
			FMapClusterNode NewNode;
			NewNode.ScreenPosition = ScreenPos;
			NewNode.Count = 1;
			NewNode.FirstPOITag = POI->POIType;
			NewNode.FirstPOI = POI;
			NewNode.StablePOIId = POI->GetStablePOIId();
			NewNode.LocationName = POI->LocationName;
			NewNode.bCanFastTravel = POI->bCanFastTravel;
			NewNode.bNeverCluster = true;
			NewNode.MaxPriority = POI->DisplayPriority;
			if (NewNode.StablePOIId.IsValid()) NewNode.MemberStableIds.Add(NewNode.StablePOIId);
			if (POI->POIType.IsValid()) NewNode.MemberPOITags.Add(POI->POIType);
			NeverClusterNodes.Add(NewNode);
		}
		else
		{
			FClusterCandidate& Cand = ClusterableCandidates.AddDefaulted_GetRef();
			Cand.ScreenPos = ScreenPos;
			Cand.POIType = POI->POIType;
			Cand.POI = POI;
			Cand.StablePOIId = POI->GetStablePOIId();
			Cand.LocationName = POI->LocationName;
			Cand.Priority = POI->DisplayPriority;
			Cand.bCanFastTravel = POI->bCanFastTravel;
		}
	}

	// 1.3 确定性空间排序（按 Priority 降序 + 空间位置 X/Y 升序），消除单链并查集对注册遍历顺序的敏感性
	ClusterableCandidates.Sort([](const FClusterCandidate& A, const FClusterCandidate& B)
	{
		if (A.Priority != B.Priority) return A.Priority > B.Priority;
		if (!FMath::IsNearlyEqual(A.ScreenPos.X, B.ScreenPos.X, 0.01f)) return A.ScreenPos.X < B.ScreenPos.X;
		if (!FMath::IsNearlyEqual(A.ScreenPos.Y, B.ScreenPos.Y, 0.01f)) return A.ScreenPos.Y < B.ScreenPos.Y;
		return A.StablePOIId < B.StablePOIId;
	});

	// 1.4 单链连通并查集空间哈希聚合 (Single-Linkage Union-Find with Span Cap)
	const int32 NumCand = ClusterableCandidates.Num();
	if (NumCand > 0)
	{
		TArray<int32, TInlineAllocator<128>> Parent;
		TArray<FVector2D, TInlineAllocator<128>> MinBound;
		TArray<FVector2D, TInlineAllocator<128>> MaxBound;
		Parent.SetNumUninitialized(NumCand);
		MinBound.SetNumUninitialized(NumCand);
		MaxBound.SetNumUninitialized(NumCand);

		for (int32 i = 0; i < NumCand; ++i)
		{
			Parent[i] = i;
			MinBound[i] = ClusterableCandidates[i].ScreenPos;
			MaxBound[i] = ClusterableCandidates[i].ScreenPos;
		}

		auto FindRoot = [&](int32 Idx) -> int32
		{
			int32 Root = Idx;
			while (Parent[Root] != Root) Root = Parent[Root];
			while (Parent[Idx] != Root)
			{
				const int32 Next = Parent[Idx];
				Parent[Idx] = Root;
				Idx = Next;
			}
			return Root;
		};

		const float GridCellSize = FMath::Max(10.0f, EffectiveClusterThreshold);
		TMultiMap<FIntPoint, int32> SpatialGrid;
		SpatialGrid.Reserve(NumCand);

		for (int32 i = 0; i < NumCand; ++i)
		{
			const FVector2D& Pos = ClusterableCandidates[i].ScreenPos;
			const int32 CellX = FMath::FloorToInt(Pos.X / GridCellSize);
			const int32 CellY = FMath::FloorToInt(Pos.Y / GridCellSize);

			for (int32 dx = -1; dx <= 1; ++dx)
			{
				for (int32 dy = -1; dy <= 1; ++dy)
				{
					for (auto It = SpatialGrid.CreateConstKeyIterator(FIntPoint(CellX + dx, CellY + dy)); It; ++It)
					{
						const int32 j = It.Value();
						if (FVector2D::DistSquared(Pos, ClusterableCandidates[j].ScreenPos) <= ClusterDistanceThresholdSq)
						{
							const int32 RootA = FindRoot(i);
							const int32 RootB = FindRoot(j);
							if (RootA != RootB)
							{
								const FVector2D MergedMin(FMath::Min(MinBound[RootA].X, MinBound[RootB].X), FMath::Min(MinBound[RootA].Y, MinBound[RootB].Y));
								const FVector2D MergedMax(FMath::Max(MaxBound[RootA].X, MaxBound[RootB].X), FMath::Max(MaxBound[RootA].Y, MaxBound[RootB].Y));
								if (FVector2D::DistSquared(MergedMin, MergedMax) <= MaxClusterSpanSq)
								{
									Parent[RootB] = RootA;
									MinBound[RootA] = MergedMin;
									MaxBound[RootA] = MergedMax;
								}
							}
						}
					}
				}
			}

			SpatialGrid.Add(FIntPoint(CellX, CellY), i);
		}

		TArray<int32, TInlineAllocator<128>> RootToClusterIndex;
		RootToClusterIndex.Init(INDEX_NONE, NumCand);
		TArray<FVector2D, TInlineAllocator<64>> ClusterPosSums;
		TArray<int32, TInlineAllocator<64>> ClusterMinPriorities;

		for (int32 i = 0; i < NumCand; ++i)
		{
			const int32 Root = FindRoot(i);
			const FClusterCandidate& Cand = ClusterableCandidates[i];
			int32 ClusterIdx = RootToClusterIndex[Root];
			if (ClusterIdx == INDEX_NONE)
			{
				FMapClusterNode NewNode;
				NewNode.ScreenPosition = Cand.ScreenPos;
				NewNode.Count = 1;
				NewNode.FirstPOITag = Cand.POIType;
				NewNode.FirstPOI = Cand.POI;
				NewNode.StablePOIId = Cand.StablePOIId;
				NewNode.LocationName = Cand.LocationName;
				NewNode.bCanFastTravel = Cand.bCanFastTravel;
				NewNode.bNeverCluster = false;
				NewNode.MaxPriority = Cand.Priority;
				if (Cand.StablePOIId.IsValid()) NewNode.MemberStableIds.Add(Cand.StablePOIId);
				if (Cand.POIType.IsValid()) NewNode.MemberPOITags.Add(Cand.POIType);

				ClusterIdx = CachedClusters.Add(NewNode);
				RootToClusterIndex[Root] = ClusterIdx;
				if (ClusterPosSums.Num() <= ClusterIdx)
				{
					ClusterPosSums.SetNumZeroed(ClusterIdx + 1);
					ClusterMinPriorities.SetNumZeroed(ClusterIdx + 1);
				}
				ClusterPosSums[ClusterIdx] = Cand.ScreenPos;
				ClusterMinPriorities[ClusterIdx] = Cand.Priority;
			}
			else
			{
				FMapClusterNode& Node = CachedClusters[ClusterIdx];
				Node.Count++;
				ClusterPosSums[ClusterIdx] += Cand.ScreenPos;
				ClusterMinPriorities[ClusterIdx] = FMath::Min(ClusterMinPriorities[ClusterIdx], Cand.Priority);
				if (Cand.StablePOIId.IsValid()) Node.MemberStableIds.Add(Cand.StablePOIId);
				if (Cand.POIType.IsValid()) Node.MemberPOITags.AddUnique(Cand.POIType);
				if (Cand.Priority > Node.MaxPriority)
				{
					Node.ScreenPosition = Cand.ScreenPos;
					Node.FirstPOITag = Cand.POIType;
					Node.FirstPOI = Cand.POI;
					Node.StablePOIId = Cand.StablePOIId;
					Node.LocationName = Cand.LocationName;
					Node.MaxPriority = Cand.Priority;
				}
				Node.bCanFastTravel = Node.bCanFastTravel || Cand.bCanFastTravel;
			}
		}

		for (int32 ClusterIdx = 0; ClusterIdx < ClusterPosSums.Num(); ++ClusterIdx)
		{
			if (!CachedClusters.IsValidIndex(ClusterIdx) || CachedClusters[ClusterIdx].bNeverCluster || CachedClusters[ClusterIdx].Count <= 1) continue;
			// 若簇内所有点优先级相同，则置于几何质心；若存在高优先级主地标（如 Boss 地牢），锚定于主地标位置以防遮挡同坐标豁免信标
			if (CachedClusters[ClusterIdx].MaxPriority == ClusterMinPriorities[ClusterIdx])
			{
				CachedClusters[ClusterIdx].ScreenPosition = ClusterPosSums[ClusterIdx] / static_cast<float>(CachedClusters[ClusterIdx].Count);
			}
		}
	}

	// 将豁免聚类的关键节点追加在常规簇之后，既满足顺序契约又保证同层绘制置顶不被遮挡
	if (NeverClusterNodes.Num() > 0)
	{
		CachedClusters.Append(MoveTemp(NeverClusterNodes));
	}

	const FSlateFontInfo EffectiveClusterFont = (ClusterTextFont.HasValidFont() && ClusterTextFont.Size > 0)
		? ClusterTextFont
		: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14);

	// 预热缓存所有聚类节点的绘制属性、计数文案与文本尺寸（不缓存 TMap 裸指针，防止重哈希悬空）
	for (FMapClusterNode& Node : CachedClusters)
	{
		Node.CachedIconSize = POIIconSize;
		Node.CachedIconColor = FLinearColor::White;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Node.FirstPOITag);
			if (!Config.IconSize.IsNearlyZero())
			{
				Node.CachedIconSize = Config.IconSize;
			}
			Node.CachedIconColor = Config.IconColor;
		}

		if (Node.Count > 1)
		{
			Node.CachedClusterCountString = FString::Printf(TEXT("x%d"), Node.Count);
			Node.CachedClusterCountTextSize = MeasureCachedText(Node.CachedClusterCountString, EffectiveClusterFont, ClusterTextSizeCache);
		}

		if (bShowLocationNames && !Node.LocationName.IsEmpty())
		{
			Node.CachedLocationString = (Node.Count > 1)
				? FString::Printf(TEXT("%s [x%d]"), *Node.LocationName.ToString(), Node.Count)
				: Node.LocationName.ToString();
			Node.CachedLocationTextSize = MeasureCachedText(Node.CachedLocationString, LocationNameFont, LocationTextSizeCache);
		}
	}

	// 预计算密集低优先级标签抑制标记，将原先 NativePaint 每帧 O(N^2) 检查收拢到 RebuildClusters 一次计算
	const float DenseLabelRadiusSq = FMath::Square(68.0f);
	for (int32 ClusterIdx = 0; ClusterIdx < CachedClusters.Num(); ++ClusterIdx)
	{
		FMapClusterNode& Node = CachedClusters[ClusterIdx];
		Node.bSuppressDenseLowPriorityLabel = false;
		if (Node.Count == 1 && Node.MaxPriority <= 1 && bShowLocationNames && !Node.CachedLocationString.IsEmpty())
		{
			for (int32 OtherIdx = 0; OtherIdx < CachedClusters.Num(); ++OtherIdx)
			{
				if (OtherIdx != ClusterIdx && FVector2D::DistSquared(CachedClusters[OtherIdx].ScreenPosition, Node.ScreenPosition) < DenseLabelRadiusSq)
				{
					Node.bSuppressDenseLowPriorityLabel = true;
					break;
				}
			}
		}
	}

	// 预计算稳定升序绘制索引序列，消除 NativePaint 每帧重复 StableSort
	CachedClusterDrawOrder.Reserve(CachedClusters.Num());
	for (int32 ClusterIdx = 0; ClusterIdx < CachedClusters.Num(); ++ClusterIdx)
	{
		CachedClusterDrawOrder.Add(ClusterIdx);
	}
	CachedClusterDrawOrder.StableSort([this](int32 IdxA, int32 IdxB)
	{
		return CachedClusters[IdxA].MaxPriority < CachedClusters[IdxB].MaxPriority;
	});

	CachedPan = CurrentPan;
	CachedZoom = CurrentZoom;
	CachedLocalSize = LocalSize;
	bClustersDirty = false;
}

int32 UGWM_WorldMapWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// 调用父类，确保蓝图中包裹的 MapRetainerBox 和其他 UI 能正常绘制，并获取 LayerId
	int32 MaxLayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (!GetWorld()) return MaxLayerId;
	UGWM_MapManagerSubsystem* MapSubsystem = GetWorld()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSubsystem) return MaxLayerId;

	// 新层级：在所有背景和底图（RetainerBox）之上绘制我们的 POI
	MaxLayerId++;

	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FVector2D ViewportCenter = LocalSize * 0.5f;
	UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset();

	// Super::NativePaint 后使用当帧最新的 GetPaintSpaceGeometry 获取顶层 UI 面板边界框
	FSlateRect LegendLocalRect(0.f, 0.f, 0.f, 0.f);
	bool bHasLegendRect = false;
	FSlateRect ZoomLocalRect(0.f, 0.f, 0.f, 0.f);
	bool bHasZoomRect = false;
	ComputeOverlayPanelRects(AllottedGeometry, true, LegendLocalRect, bHasLegendRect, ZoomLocalRect, bHasZoomRect);

	auto IsUnderOverlayPanel = [&](const FVector2D& Center, const FVector2D& Size) -> bool
	{
		return IsUnderOverlayPanelRects(Center, Size, LegendLocalRect, bHasLegendRect, ZoomLocalRect, bHasZoomRect);
	};

	// 空间聚类：由 bClustersDirty（注册/注销/移动事件触发）、视口平移、缩放与尺寸改变驱动，无需每帧强刷
	if (bClustersDirty || !CurrentPan.Equals(CachedPan) || !FMath::IsNearlyEqual(CurrentZoom, CachedZoom) || !LocalSize.Equals(CachedLocalSize))
	{
		RebuildClusters(AllottedGeometry, MyCullingRect);
	}

	const FSlateRect LocalPaintRect(-64.0f, -64.0f, LocalSize.X + 64.0f, LocalSize.Y + 64.0f);
	const FSlateFontInfo EffectiveLocFont = (LocationNameFont.HasValidFont() && LocationNameFont.Size > 0)
		? LocationNameFont
		: FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
	const FSlateFontInfo EffectiveClusterFont = (ClusterTextFont.HasValidFont() && ClusterTextFont.Size > 0)
		? ClusterTextFont
		: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14);

	// 2. 绘制聚类结果（使用 RebuildClusters 预计算的稳定升序索引，无每帧排序与 O(N^2) 开销）
	// 层级隔离：普通单点 (+0..+3) < 聚合簇 (+4..+7) < bNeverCluster 或高优先级单点 (+8..+11)
	for (const int32 ClusterIdx : CachedClusterDrawOrder)
	{
		if (!CachedClusters.IsValidIndex(ClusterIdx)) continue;
		const FMapClusterNode& Node = CachedClusters[ClusterIdx];
		if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f && !LocalPaintRect.ContainsPoint(Node.ScreenPosition)) continue;

		if (Node.Count == 1)
		{
			UGWM_MapPOIComponent* FirstPOI = Node.FirstPOI.Get();
			const bool bIsHoveredFastTravel = Node.bCanFastTravel && ((Node.StablePOIId.IsValid() && Node.StablePOIId == HoveredFastTravelStableId) || (FirstPOI && FirstPOI == HoveredFastTravelPOI.Get()));
			const bool bIsHoveredSingle = (Node.StablePOIId.IsValid() && Node.StablePOIId == HoveredSinglePOIStableId);

			const FSlateBrush* RenderBrush = &DefaultPOIBrush;
			if (DataAsset)
			{
				const FGWM_POIIconConfig& IconConfig = DataAsset->GetIconConfig(Node.FirstPOITag);
				if (IconConfig.IconBrush.GetResourceObject() != nullptr)
				{
					RenderBrush = &IconConfig.IconBrush;
				}
			}

			FVector2D RenderSize = bOverrideDataAssetIconSize ? POIIconSize : Node.CachedIconSize;
			if (RenderSize.IsNearlyZero()) RenderSize = POIIconSize;
			FLinearColor RenderColor = Node.CachedIconColor;

			if (IsUnderOverlayPanel(Node.ScreenPosition, RenderSize)) continue;

			// 抬升 bNeverCluster 与高优先级 (>=50) 节点至聚合簇之上，杜绝被聚合簇或其文本框压盖
			const int32 NodeBaseLayer = (Node.bNeverCluster || Node.MaxPriority >= 50) ? (MaxLayerId + 8) : MaxLayerId;

			if (bIsHoveredFastTravel)
			{
				RenderSize *= FastTravelHoverScale;
				RenderColor *= FastTravelHoverColor;

				const FVector2D HoverSize = RenderSize + FVector2D(10.0f, 10.0f);
				const FVector2D HoverDrawPos = Node.ScreenPosition - (HoverSize * 0.5f);
				FSlateDrawElement::MakeBox(
					OutDrawElements,
					NodeBaseLayer,
					AllottedGeometry.ToPaintGeometry(FVector2f(HoverSize), FSlateLayoutTransform(FVector2f(HoverDrawPos))),
					FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(1.0f, 0.72f, 0.16f, 0.28f)
				);
			}

			const FVector2D DrawPos = Node.ScreenPosition - (RenderSize * 0.5f);
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				NodeBaseLayer + 1,
				AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
				RenderBrush,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * RenderColor
			);

			// 复用预计算的密集低优先级抑制标志（悬停或放大至 >=2.4x 时展开显示）
			const bool bShouldDrawSingleLabel = bShowLocationNames
				&& !Node.CachedLocationString.IsEmpty()
				&& (!Node.bSuppressDenseLowPriorityLabel || bIsHoveredSingle || CurrentZoom >= 2.4f);

			if (bShouldDrawSingleLabel)
			{
				const FVector2D TextSize = Node.CachedLocationTextSize;
				const FVector2D TextPadding = FVector2D(8.0f, 4.0f);
				const FVector2D TextDrawPos = Node.ScreenPosition + FVector2D(-TextSize.X * 0.5f, RenderSize.Y * 0.5f + LocationNameVerticalOffset);
				const FVector2D BackgroundSize = TextSize + TextPadding;
				const FVector2D BackgroundDrawPos = TextDrawPos - (TextPadding * 0.5f);

				FSlateDrawElement::MakeBox(
					OutDrawElements,
					NodeBaseLayer + 2,
					AllottedGeometry.ToPaintGeometry(FVector2f(BackgroundSize), FSlateLayoutTransform(FVector2f(BackgroundDrawPos))),
					FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * LocationNameBackgroundColor
				);

				FSlateDrawElement::MakeText(
					OutDrawElements,
					NodeBaseLayer + 3,
					AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextDrawPos))),
					Node.CachedLocationString,
					EffectiveLocFont,
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * LocationNameColor
				);
			}
		}
		else
		{
			if (IsUnderOverlayPanel(Node.ScreenPosition, ClusterIconSize)) continue;

			// 聚合图标绘制（着色采用选举出的最高优先级代表节点颜色，直观反映首领地牢代表权）
			const FVector2D DrawPos = Node.ScreenPosition - (ClusterIconSize * 0.5f);
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				MaxLayerId + 4,
				AllottedGeometry.ToPaintGeometry(FVector2f(ClusterIconSize), FSlateLayoutTransform(FVector2f(DrawPos))),
				&ClusterPOIBrush,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * Node.CachedIconColor
			);

			// 复用预缓存的聚合数字文案与测宽结果，消除每帧 FString::Printf 堆分配
			const FVector2D TextSize = Node.CachedClusterCountTextSize;
			const FVector2D TextDrawPos = Node.ScreenPosition - (TextSize * 0.5f);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				MaxLayerId + 5, // 文字在图标上方
				AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextDrawPos))),
				Node.CachedClusterCountString,
				EffectiveClusterFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor::White
			);

			if (bShowLocationNames && !Node.CachedLocationString.IsEmpty())
			{
				const FVector2D LocTextSize = Node.CachedLocationTextSize;
				const FVector2D LocPadding(8.0f, 4.0f);
				const FVector2D LocDrawPos = Node.ScreenPosition + FVector2D(-LocTextSize.X * 0.5f, ClusterIconSize.Y * 0.5f + LocationNameVerticalOffset);
				const FVector2D BgSize = LocTextSize + LocPadding;
				const FVector2D BgDrawPos = LocDrawPos - (LocPadding * 0.5f);

				FSlateDrawElement::MakeBox(
					OutDrawElements,
					MaxLayerId + 6,
					AllottedGeometry.ToPaintGeometry(FVector2f(BgSize), FSlateLayoutTransform(FVector2f(BgDrawPos))),
					FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * LocationNameBackgroundColor
				);

				FSlateDrawElement::MakeText(
					OutDrawElements,
					MaxLayerId + 7,
					AllottedGeometry.ToPaintGeometry(FVector2f(LocTextSize), FSlateLayoutTransform(FVector2f(LocDrawPos))),
					Node.CachedLocationString,
					EffectiveLocFont,
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * LocationNameColor
				);
			}
		}
	}
	MaxLayerId += 12;

	// 3. 绘制其他玩家的代理 (Other Players)
	UGWM_MapPlayerProxyComponent* LocalProxy = MapSubsystem->GetLocalPlayerProxy();
	const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& AllProxies = MapSubsystem->GetPlayerProxyCache();

	for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : AllProxies)
	{
		UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get();
		// 排除本地玩家 (本地玩家在最顶层批次单独渲染)
		if (!Proxy || Proxy == LocalProxy) continue;

		const FVector2D ProxyScreenPos = (Proxy->GetDisplayNormalized2D() - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
		if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f && !LocalPaintRect.ContainsPoint(ProxyScreenPos)) continue;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize;
		FLinearColor RenderColor = FLinearColor::White;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Proxy->POIType);
			if (Config.IconBrush.GetResourceObject() != nullptr)
			{
				RenderBrush = &Config.IconBrush;
			}
			if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
			{
				RenderSize = Config.IconSize;
			}
			RenderColor = Config.IconColor;
		}

		if (IsUnderOverlayPanel(ProxyScreenPos, RenderSize)) continue;

		const FVector2D DrawPos = ProxyScreenPos - (RenderSize * 0.5f);
		const float TeammateAngleRad = FMath::DegreesToRadians(Proxy->GetDisplayYaw());

		FSlateDrawElement::MakeRotatedBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			TeammateAngleRad,
			TOptional<FVector2f>(),
			FSlateDrawElement::RelativeToElement,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor
		);
	}
	MaxLayerId++;

	// 4. 绘制玩家自定义标记 (Custom Markers)
	const TArray<FGWM_CustomMarker>& CustomMarkers = MapSubsystem->GetVisibleCustomMarkerCache();
	for (const FGWM_CustomMarker& Marker : CustomMarkers)
	{
		const FVector2D MarkerScreenPos = (Marker.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
		if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f && !LocalPaintRect.ContainsPoint(MarkerScreenPos)) continue;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = CustomMarkerIconSize;
		FLinearColor RenderColor = FLinearColor::Yellow;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Marker.IconTag);
			if (Config.IconBrush.GetResourceObject() != nullptr)
			{
				RenderBrush = &Config.IconBrush;
			}
			if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
			{
				RenderSize = Config.IconSize;
			}
			RenderColor = Config.IconColor;
		}
		if (MapSubsystem->IsCustomMarkerDimmedLocally(Marker.MarkerID))
		{
			RenderColor.A *= 0.22f;
		}

		if (IsUnderOverlayPanel(MarkerScreenPos, RenderSize)) continue;

		const FVector2D DrawPos = MarkerScreenPos - (RenderSize * 0.5f);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor
		);
	}
	MaxLayerId++;

	// 5. 绘制任务追踪 POI (Quest Tracking POIs) - 最高层级，不受战争迷雾遮挡
	if (UGWM_QuestTrackingSubsystem* QuestTracking = GetWorld()->GetSubsystem<UGWM_QuestTrackingSubsystem>())
	{
		const TArray<FGWM_QuestPOIEntry>& QuestPOIs = QuestTracking->GetQuestPOIs();
		const int32 QuestAreaLayerId = MaxLayerId;
		const int32 QuestIconLayerId = MaxLayerId + 1;
		const int32 QuestTextLayerId = MaxLayerId + 2;

		for (const FGWM_QuestPOIEntry& QuestPOI : QuestPOIs)
		{
			// 如果是搜索区域，绘制半透明多边形填充 (KCD2 风格) 与轮廓边界 (UE 5.9 FVector2f 原生路径)
			if (QuestPOI.bIsSearchArea && QuestPOI.AreaVertices.Num() >= 3)
			{
				TArray<FVector2f> LinePoints;
				LinePoints.Reserve(QuestPOI.AreaVertices.Num() + 1);

				TArray<FSlateVertex> Verts;
				TArray<SlateIndex> Indices;
				Verts.Reserve(QuestPOI.AreaVertices.Num());
				Indices.Reserve((QuestPOI.AreaVertices.Num() - 2) * 3);

				const FLinearColor FillColor = InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(QuestPOI.QuestColor.R, QuestPOI.QuestColor.G, QuestPOI.QuestColor.B, 0.22f);
				const FColor FillColorByte = FillColor.ToFColor(true);

				const FSlateRenderTransform& AccumTransform = AllottedGeometry.GetAccumulatedRenderTransform();
				for (int32 VertIdx = 0; VertIdx < QuestPOI.AreaVertices.Num(); ++VertIdx)
				{
					const FVector2D PtScreenPos = (QuestPOI.AreaVertices[VertIdx] - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
					const FVector2f PtScreenPosF(static_cast<float>(PtScreenPos.X), static_cast<float>(PtScreenPos.Y));
					LinePoints.Add(PtScreenPosF);

					Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
						AccumTransform,
						PtScreenPosF,
						FVector2f::ZeroVector,
						FillColorByte
					));
				}

				if (LinePoints.Num() > 0)
				{
					const FVector2f FirstPoint = LinePoints[0];
					LinePoints.Add(FirstPoint); // 闭合多边形（先拷贝值，避免 TArray::CheckAddress 自引用断言）
				}

				bool bValidPrecomputedIndices = (QuestPOI.AreaTriangleIndices.Num() >= 3 && (QuestPOI.AreaTriangleIndices.Num() % 3 == 0));
				if (bValidPrecomputedIndices)
				{
					for (int32 Index : QuestPOI.AreaTriangleIndices)
					{
						if (Index < 0 || Index >= Verts.Num())
						{
							bValidPrecomputedIndices = false;
							break;
						}
					}
				}

				if (bValidPrecomputedIndices)
				{
					for (int32 Index : QuestPOI.AreaTriangleIndices)
					{
						Indices.Add(static_cast<SlateIndex>(Index));
					}
				}
				else
				{
					for (int32 TriIdx = 1; TriIdx < Verts.Num() - 1; ++TriIdx)
					{
						Indices.Add(0);
						Indices.Add(static_cast<SlateIndex>(TriIdx));
						Indices.Add(static_cast<SlateIndex>(TriIdx + 1));
					}
				}

				bool bAllPointsUnderOverlay = (LinePoints.Num() > 0);
				for (const FVector2f& Pt : LinePoints)
				{
					if (!IsUnderOverlayPanel(FVector2D(Pt.X, Pt.Y), FVector2D::ZeroVector))
					{
						bAllPointsUnderOverlay = false;
						break;
					}
				}

				if (!bAllPointsUnderOverlay)
				{
					if (Verts.Num() >= 3 && Indices.Num() >= 3)
					{
						const FSlateResourceHandle& Handle = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))->GetRenderingResource();
						FSlateDrawElement::MakeCustomVerts(
							OutDrawElements,
							QuestAreaLayerId,
							Handle,
							Verts,
							Indices,
							nullptr,
							0,
							0,
							ESlateDrawEffect::None
						);
					}

					FSlateDrawElement::MakeLines(
						OutDrawElements,
						QuestAreaLayerId,
						AllottedGeometry.ToPaintGeometry(),
						MoveTemp(LinePoints),
						ESlateDrawEffect::None,
						InWidgetStyle.GetColorAndOpacityTint() * QuestPOI.QuestColor,
						true,
						3.0f // 区域边界粗细
					);
				}
			}

			const FVector2D ScreenPos = (QuestPOI.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;

			// 视口剔除
			if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f && !LocalPaintRect.ContainsPoint(ScreenPos)) continue;

			const FVector2D RenderSize = QuestPOIIconSize;
			if (IsUnderOverlayPanel(ScreenPos, RenderSize)) continue;

			const FVector2D DrawPos = ScreenPos - (RenderSize * 0.5f);

			// 绘制图标底色 (任务专属颜色)
			const FSlateBrush* RenderBrush = QuestPOIBrush.GetResourceObject() ? &QuestPOIBrush : FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				QuestIconLayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
				RenderBrush,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * QuestPOI.QuestColor
			);

			// 绘制任务编号
			const FSlateFontInfo EffectiveQuestFont = (QuestNumberFont.HasValidFont() && QuestNumberFont.Size > 0)
				? QuestNumberFont
				: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 13);
			const FString NumberStr = FString::FromInt(QuestPOI.QuestNumber);
			const FVector2D TextSize = MeasureCachedText(NumberStr, EffectiveQuestFont, QuestNumberTextSizeCache);
			const FVector2D TextDrawPos = ScreenPos - (TextSize * 0.5f);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				QuestTextLayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextDrawPos))),
				NumberStr,
				EffectiveQuestFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * QuestNumberTextColor
			);
		}
		MaxLayerId += 3;
	}

	// 6. 绘制当前主追踪目标的高亮脉冲光环（支持单 POI 与包含主追踪成员的聚合簇）
	if (UGWM_TrackingSubsystem* TrackingSub = GetWorld()->GetSubsystem<UGWM_TrackingSubsystem>())
	{
		const FGWM_TrackableId PrimaryId = TrackingSub->GetPrimaryTargetId();
		if (PrimaryId.IsValid())
		{
			FVector2D TargetScreenPos = FVector2D::ZeroVector;
			bool bFoundTargetScreenPos = false;
			bool bTargetIsMultiCluster = false;

			// 检查单 POI 及聚合簇成员（包含在线 POI 与烘焙静态 POI）
			for (const FMapClusterNode& ClusterNode : CachedClusters)
			{
				const bool bMatchesStableId = PrimaryId.StableId.IsValid() && (
					ClusterNode.MemberStableIds.Contains(PrimaryId.StableId)
					|| ClusterNode.StablePOIId == PrimaryId.StableId
					|| (ClusterNode.FirstPOI.IsValid() && ClusterNode.FirstPOI->GetStablePOIId() == PrimaryId.StableId));
				const bool bMatchesSemantic = !PrimaryId.StableId.IsValid() && PrimaryId.SemanticTag.IsValid() && (
					ClusterNode.MemberPOITags.Contains(PrimaryId.SemanticTag)
					|| ClusterNode.FirstPOITag.MatchesTagExact(PrimaryId.SemanticTag));
				if (bMatchesStableId || bMatchesSemantic)
				{
					TargetScreenPos = ClusterNode.ScreenPosition;
					bTargetIsMultiCluster = (ClusterNode.Count > 1);
					bFoundTargetScreenPos = true;
					break;
				}
			}

			// 检查自定义标记
			if (!bFoundTargetScreenPos && PrimaryId.StableId.IsValid())
			{
				for (const FGWM_CustomMarker& Marker : CustomMarkers)
				{
					if (Marker.MarkerID == PrimaryId.StableId)
					{
						TargetScreenPos = (Marker.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
						bFoundTargetScreenPos = true;
						break;
					}
				}
			}

			// 检查任务目标
			if (!bFoundTargetScreenPos)
			{
				if (UGWM_QuestTrackingSubsystem* QuestTracking = GetWorld()->GetSubsystem<UGWM_QuestTrackingSubsystem>())
				{
					for (const FGWM_QuestPOIEntry& QuestPOI : QuestTracking->GetQuestPOIs())
					{
						const bool bMatchesSubTarget = PrimaryId.StableId.IsValid() && QuestPOI.SubTargetId.IsValid() && (QuestPOI.SubTargetId == PrimaryId.StableId);
						const bool bMatchesDynamicNPC = PrimaryId.SemanticTag.IsValid() && QuestPOI.bIsDynamicNPCTarget && QuestPOI.NPCTag.IsValid() && QuestPOI.NPCTag.MatchesTagExact(PrimaryId.SemanticTag);
						const bool bMatchesQuest = PrimaryId.SemanticTag.IsValid() && QuestPOI.QuestTag.IsValid() && QuestPOI.QuestTag.MatchesTagExact(PrimaryId.SemanticTag);
						if (bMatchesSubTarget || (!PrimaryId.StableId.IsValid() && (bMatchesDynamicNPC || bMatchesQuest)))
						{
							TargetScreenPos = (QuestPOI.Normalized2D - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
							bFoundTargetScreenPos = true;
							break;
						}
					}
				}
			}

			if (bFoundTargetScreenPos && (LocalSize.X <= 1.0f || LocalSize.Y <= 1.0f || LocalPaintRect.ContainsPoint(TargetScreenPos)) && !IsUnderOverlayPanel(TargetScreenPos, FVector2D(32.0f, 32.0f)))
			{
				const float Time = GetWorld()->GetTimeSeconds();
				const float Pulse = (FMath::Sin(Time * TrackingRingPulseSpeed) + 1.0f) * 0.5f;
				const float BaseRingRadius = bTargetIsMultiCluster ? (FMath::Max(ClusterIconSize.X, ClusterIconSize.Y) * 0.5f + 6.0f) : 24.0f;
				const float RingRadius = BaseRingRadius + Pulse * 8.0f;
				const float RingThickness = 2.5f;

				const int32 NumSegments = 24;
				const FVector2f CenterF(static_cast<float>(TargetScreenPos.X), static_cast<float>(TargetScreenPos.Y));
				TArray<FVector2f> RingPoints;
				RingPoints.Reserve(28);
				for (int32 i = 0; i <= NumSegments; ++i)
				{
					const float Angle = (static_cast<float>(i) / static_cast<float>(NumSegments)) * UE_TWO_PI;
					RingPoints.Add(CenterF + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * RingRadius);
				}

				FLinearColor PulsingColor = PrimaryTrackingRingColor;
				PulsingColor.A *= (0.4f + Pulse * 0.6f);

				FSlateDrawElement::MakeLines(
					OutDrawElements,
					MaxLayerId,
					AllottedGeometry.ToPaintGeometry(),
					MoveTemp(RingPoints),
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * PulsingColor,
					true,
					RingThickness
				);
			}
		}
	}
	MaxLayerId++;

	// 6.1 绘制本地玩家自身指示箭头 (Local Player Arrow) — 置于最顶层批次渲染，无 Proxy 时回退至 OwningPlayerPawn
	bool bHasLocalPlayerArrow = false;
	FVector2D LocalPlayerUV = FVector2D(0.5f, 0.5f);
	float LocalPlayerYaw = 0.0f;
	FGameplayTag LocalPlayerPOIType;

	if (LocalProxy)
	{
		LocalPlayerUV = LocalProxy->CachedNormalized2D;
		LocalPlayerYaw = LocalProxy->GetDisplayYaw();
		LocalPlayerPOIType = LocalProxy->POIType;
		bHasLocalPlayerArrow = true;
	}
	else if (APawn* PlayerPawn = GetOwningPlayerPawn())
	{
		LocalPlayerUV = MapSubsystem->ConvertWorldToNormalized2D(PlayerPawn->GetActorLocation());
		if (APlayerController* PC = GetOwningPlayer())
		{
			LocalPlayerYaw = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation().Yaw : PC->GetControlRotation().Yaw;
		}
		else
		{
			LocalPlayerYaw = PlayerPawn->GetActorRotation().Yaw;
		}
		bHasLocalPlayerArrow = true;
	}

	if (bHasLocalPlayerArrow)
	{
		const FVector2D LocalPlayerScreenPos = (LocalPlayerUV - CurrentPan) * BaseMapSize * CurrentZoom + ViewportCenter;
		if (LocalSize.X <= 1.0f || LocalSize.Y <= 1.0f || LocalPaintRect.ContainsPoint(LocalPlayerScreenPos))
		{
			const FSlateBrush* ArrowBrush = &DefaultPOIBrush;
			FVector2D ArrowSize = POIIconSize;
			FLinearColor ArrowColor = FLinearColor::White;

			if (PlayerArrowWidget)
			{
				if (const UImage* ArrowImage = Cast<UImage>(PlayerArrowWidget))
				{
					if (ArrowImage->GetBrush().GetResourceObject() != nullptr)
					{
						ArrowBrush = &ArrowImage->GetBrush();
					}
					if (!ArrowImage->GetDesiredSize().IsNearlyZero())
					{
						ArrowSize = ArrowImage->GetDesiredSize();
					}
					ArrowColor = ArrowImage->GetColorAndOpacity();
				}
			}

			const FGWM_POIIconConfig* LocalConfig = (DataAsset && LocalPlayerPOIType.IsValid()) ? &DataAsset->GetIconConfig(LocalPlayerPOIType) : nullptr;
			if (LocalConfig)
			{
				if (ArrowBrush == &DefaultPOIBrush && LocalConfig->IconBrush.GetResourceObject() != nullptr)
				{
					ArrowBrush = &LocalConfig->IconBrush;
				}
				if (ArrowSize == POIIconSize && !LocalConfig->IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
				{
					ArrowSize = LocalConfig->IconSize;
				}
			}

			if (!IsUnderOverlayPanel(LocalPlayerScreenPos, ArrowSize))
			{
				const FVector2D ArrowDrawPos = LocalPlayerScreenPos - (ArrowSize * 0.5f);
				const float ArrowAngleRad = FMath::DegreesToRadians(LocalPlayerYaw);

				FSlateDrawElement::MakeRotatedBox(
					OutDrawElements,
					MaxLayerId,
					AllottedGeometry.ToPaintGeometry(FVector2f(ArrowSize), FSlateLayoutTransform(FVector2f(ArrowDrawPos))),
					ArrowBrush,
					ESlateDrawEffect::None,
					ArrowAngleRad,
					TOptional<FVector2f>(),
					FSlateDrawElement::RelativeToElement,
					InWidgetStyle.GetColorAndOpacityTint() * ArrowColor
				);
			}
		}
	}
	MaxLayerId++;

	// 7. 绘制悬停信息卡片 (Hover Tooltip Card)
	if (bShowHoverTooltip && UGWM_MapSettings::GetActiveConfig().bEnableWorldMapHoverTooltip && !bIsDragging)
	{
		FString TitleText;
		FString SubtitleText;
		FVector2D AnchorScreenPos = FVector2D::ZeroVector;
		bool bShouldDrawTooltip = false;

		if (HoveredSinglePOIStableId.IsValid() || !HoveredSinglePOIName.IsEmpty())
		{
			TitleText = HoveredSinglePOIName.IsEmpty() ? HoveredSinglePOITag.ToString() : HoveredSinglePOIName.ToString();
			SubtitleText = bHoveredSinglePOICanFastTravel ? LOCTEXT("FastTravelFullHint", "✦ [左键] 设为主追踪 | [中键/双击] 快速传送").ToString() : LOCTEXT("TrackHint", "◆ [左键] 设为主追踪目标").ToString();
			AnchorScreenPos = HoveredSinglePOIScreenPos;
			bShouldDrawTooltip = true;
		}
		else if (HoveredMarkerId.IsValid())
		{
			TitleText = LOCTEXT("CustomMarkerTitle", "自定义标记 (Custom Marker)").ToString();
			if (IsCustomMarkerOwnedByLocalPlayer(LocalProxy, HoveredMarkerId))
			{
				SubtitleText = LOCTEXT("CustomMarkerOwnHint", "右键删除 / 左键切换追踪").ToString();
			}
			else if (MapSubsystem->IsCustomMarkerDimmedLocally(HoveredMarkerId))
			{
				SubtitleText = LOCTEXT("CustomMarkerOtherDimmedHint", "右键恢复显示 / 左键切换追踪").ToString();
			}
			else
			{
				SubtitleText = LOCTEXT("CustomMarkerOtherHint", "右键弱化显示 / 左键切换追踪").ToString();
			}
			AnchorScreenPos = HoveredMarkerScreenPos;
			bShouldDrawTooltip = true;
		}
		else if (HoveredQuestTag.IsValid())
		{
			TitleText = !HoveredQuestTitle.IsEmpty() ? HoveredQuestTitle.ToString() : FText::Format(LOCTEXT("QuestTargetFormat", "任务目标: {0}"), FText::FromName(HoveredQuestTag.GetTagName())).ToString();
			SubtitleText = !HoveredQuestObjective.IsEmpty() ? HoveredQuestObjective.ToString() : LOCTEXT("QuestTargetHint", "点击切换主追踪").ToString();
			AnchorScreenPos = HoveredQuestScreenPos;
			bShouldDrawTooltip = true;
		}

		if (bShouldDrawTooltip && !TitleText.IsEmpty() && !IsUnderOverlayPanel(AnchorScreenPos, FVector2D(16.0f, 16.0f)))
		{
			const bool bHasCustomTooltipFont = TooltipFont.HasValidFont() && TooltipFont.Size > 0;
			const FSlateFontInfo RawTitleFont = bHasCustomTooltipFont ? TooltipFont : LocationNameFont;
			const FSlateFontInfo RawSubFont = bHasCustomTooltipFont ? TooltipFont : ClusterTextFont;
			const FSlateFontInfo TitleFont = (RawTitleFont.HasValidFont() && RawTitleFont.Size > 0) ? RawTitleFont : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
			const FSlateFontInfo SubFont = (RawSubFont.HasValidFont() && RawSubFont.Size > 0) ? RawSubFont : FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11);

			const FVector2D TitleSize = MeasureCachedText(TitleText, TitleFont, LocationTextSizeCache);
			const FVector2D SubSize = MeasureCachedText(SubtitleText, SubFont, ClusterTextSizeCache);

			const float CardWidth = FMath::Max(TitleSize.X, SubSize.X) + 24.0f;
			const float CardHeight = TitleSize.Y + SubSize.Y + 20.0f;
			const FVector2D CardSize(CardWidth, CardHeight);

			// 默认锚定在图标右上方（向上避让图标正下方的地点名称），并进行视口边界钳制与图例遮挡避让
			FVector2D CardPos = AnchorScreenPos + FVector2D(22.0f, -CardHeight - 8.0f);
			if (CardPos.X + CardWidth > LocalSize.X - 10.0f)
			{
				CardPos.X = AnchorScreenPos.X - CardWidth - 22.0f;
			}
			CardPos.Y = FMath::Clamp(CardPos.Y, 10.0f, LocalSize.Y - CardHeight - 10.0f);

			// 若与图例重叠，翻转到左侧或图例上方
			const FSlateRect CardRect(CardPos.X, CardPos.Y, CardPos.X + CardWidth, CardPos.Y + CardHeight);
			if (bHasLegendRect && FSlateRect::DoRectanglesIntersect(CardRect, LegendLocalRect))
			{
				CardPos.X = AnchorScreenPos.X - CardWidth - 22.0f;
				if (CardPos.X < 10.0f)
				{
					CardPos.X = 10.0f;
					CardPos.Y = FMath::Max(10.0f, LegendLocalRect.Top - CardHeight - 10.0f);
				}
			}
			CardPos.Y = FMath::Clamp(CardPos.Y, 10.0f, LocalSize.Y - CardHeight - 10.0f);

			// 绘制卡片底板
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				MaxLayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(CardSize), FSlateLayoutTransform(FVector2f(CardPos))),
				FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(0.06f, 0.09f, 0.14f, 0.94f)
			);

			// 绘制卡片高亮金色微边框
			FSlateDrawElement::MakeGeometryOutline(
				OutDrawElements,
				MaxLayerId + 1,
				AllottedGeometry.ToPaintGeometry(FVector2f(CardSize), FSlateLayoutTransform(FVector2f(CardPos))),
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(0.9f, 0.75f, 0.25f, 0.85f),
				ESlateDrawEffect::None,
				true,
				1.5f
			);

			// 绘制标题文本
			const FVector2D TitlePos = CardPos + FVector2D(12.0f, 8.0f);
			FSlateDrawElement::MakeText(
				OutDrawElements,
				MaxLayerId + 2,
				AllottedGeometry.ToPaintGeometry(FVector2f(TitleSize), FSlateLayoutTransform(FVector2f(TitlePos))),
				TitleText,
				TitleFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(1.0f, 0.95f, 0.8f, 1.0f)
			);

			// 绘制提示/副标题文本
			const FVector2D SubPos = CardPos + FVector2D(12.0f, 12.0f + TitleSize.Y);
			FSlateDrawElement::MakeText(
				OutDrawElements,
				MaxLayerId + 2,
				AllottedGeometry.ToPaintGeometry(FVector2f(SubSize), FSlateLayoutTransform(FVector2f(SubPos))),
				SubtitleText,
				SubFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(0.55f, 0.85f, 1.0f, 0.95f)
			);
		}
	}

	return MaxLayerId + 3;
}

#undef LOCTEXT_NAMESPACE

