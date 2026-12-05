// Copyright @Xilan

#include "UI/GWM_MiniMapWidget.h"
#include "UI/GWM_MapTileWidget.h"
#include "Settings/GWM_MapSettings.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Types/GWM_QuestPOIData.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PanelWidget.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Rendering/DrawElements.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Layout/Clipping.h"

namespace
{
	constexpr int32 GWM_MiniMapTextMeasureCacheLimit = 512;
}

UGWM_MiniMapWidget::UGWM_MiniMapWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	QuestNumberFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 10);
}

void UGWM_MiniMapWidget::NativeConstruct()
{
	Super::NativeConstruct();

	QuestNumberTextSizeCache.Reset();
	InitializeMapTiles();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnMapDataAssetChanged.AddUniqueDynamic(this, &UGWM_MiniMapWidget::HandleMapDataAssetChanged);
			if (!MapBoundsChangedHandle.IsValid())
			{
				MapBoundsChangedHandle = MapSubsystem->OnMapBoundsChanged.AddUObject(this, &UGWM_MiniMapWidget::HandleMapBoundsChanged);
			}

			if (UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset())
			{
				if (DataAsset->DefaultPOIBrush.GetResourceObject() != nullptr) DefaultPOIBrush = DataAsset->DefaultPOIBrush;
				if (DataAsset->QuestPOIBrush.GetResourceObject() != nullptr) QuestPOIBrush = DataAsset->QuestPOIBrush;
				if (DataAsset->PlayerArrowBrush.GetResourceObject() != nullptr && PlayerArrowWidget)
				{
					if (UImage* ArrowImg = Cast<UImage>(PlayerArrowWidget)) ArrowImg->SetBrush(DataAsset->PlayerArrowBrush);
				}
			}
		}
	}

	if (!ActiveConfigChangedHandle.IsValid())
	{
		ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MiniMapWidget::HandleActiveConfigChanged);
	}
}

void UGWM_MiniMapWidget::NativeDestruct()
{
	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnMapDataAssetChanged.RemoveDynamic(this, &UGWM_MiniMapWidget::HandleMapDataAssetChanged);
			if (MapBoundsChangedHandle.IsValid())
			{
				MapSubsystem->OnMapBoundsChanged.Remove(MapBoundsChangedHandle);
			}
		}
	}
	MapBoundsChangedHandle.Reset();

	for (UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
	{
		if (TileWidget) TileWidget->RemoveFromParent();
	}
	GeneratedTileWidgets.Reset();
	QuestNumberTextSizeCache.Reset();

	Super::NativeDestruct();
}

void UGWM_MiniMapWidget::HandleMapDataAssetChanged(UGWM_MapDataAsset* NewDataAsset)
{
	if (NewDataAsset)
	{
		if (NewDataAsset->DefaultPOIBrush.GetResourceObject() != nullptr) DefaultPOIBrush = NewDataAsset->DefaultPOIBrush;
		if (NewDataAsset->QuestPOIBrush.GetResourceObject() != nullptr) QuestPOIBrush = NewDataAsset->QuestPOIBrush;
		if (NewDataAsset->PlayerArrowBrush.GetResourceObject() != nullptr && PlayerArrowWidget)
		{
			if (UImage* ArrowImg = Cast<UImage>(PlayerArrowWidget)) ArrowImg->SetBrush(NewDataAsset->PlayerArrowBrush);
		}
	}

	InitializeMapTiles();
}

void UGWM_MiniMapWidget::HandleMapBoundsChanged()
{
	InitializeMapTiles();
}

void UGWM_MiniMapWidget::HandleActiveConfigChanged()
{
	for (UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
	{
		if (TileWidget) TileWidget->RefreshFogState(false);
	}
}

void UGWM_MiniMapWidget::SetCameraUpMode(bool bInCameraUpMode)
{
	bCameraUpMode = bInCameraUpMode;
}

FVector2D UGWM_MiniMapWidget::MeasureCachedText(const FString& Text, const FSlateFontInfo& Font) const
{
	const FSlateFontInfo EffectiveFont = (Font.HasValidFont() && Font.Size > 0) ? Font : FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 10);
	const FGWM_TextMeasureKey Key = FGWM_TextMeasureKey::Make(Text, EffectiveFont);
	if (const FVector2D* CachedSize = QuestNumberTextSizeCache.Find(Key)) return *CachedSize;

	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer()) return FVector2D(static_cast<float>(Text.Len() * 7), 14.0f);

	TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D TextSize = FontMeasure->Measure(Text, EffectiveFont);
	if (QuestNumberTextSizeCache.Num() >= GWM_MiniMapTextMeasureCacheLimit) QuestNumberTextSizeCache.Reset();
	QuestNumberTextSizeCache.Add(Key, TextSize);
	return TextSize;
}

void UGWM_MiniMapWidget::InitializeMapTiles()
{
	for (UGWM_MapTileWidget* TileWidget : GeneratedTileWidgets)
	{
		if (TileWidget) TileWidget->RemoveFromParent();
	}
	GeneratedTileWidgets.Reset();

	if (!MapBackgroundWidget) return;

	if (!MapTileClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("UGWM_MiniMapWidget: MapTileClass is not configured! Please configure it to see the world map in the minimap."));
		return;
	}

	UCanvasPanel* CanvasMap = Cast<UCanvasPanel>(MapBackgroundWidget);
	if (!CanvasMap)
	{
		UE_LOG(LogTemp, Warning, TEXT("UGWM_MiniMapWidget: MapBackgroundWidget should preferably be a CanvasPanel to support dynamic tiles."));
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset())
			{
				if (DataAsset->MapTiles.Num() == 0)
				{
					UE_LOG(LogTemp, Warning, TEXT("UGWM_MiniMapWidget: MapDataAsset has no MapTiles; cleared generated tiles."));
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
						
						UCanvasPanelSlot* CanvasSlot = CanvasMap->AddChildToCanvas(TileWidget);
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
}

void UGWM_MiniMapWidget::GetTileUIPlacement(const FGWM_MapTileConfig& TileConfig, FVector2D& OutPosition, FVector2D& OutSize) const
{
	OutPosition = FVector2D::ZeroVector;
	OutSize = FVector2D::ZeroVector;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			FVector TopLeftWorld(TileConfig.WorldCenter.X + TileConfig.WorldExtent.X, TileConfig.WorldCenter.Y - TileConfig.WorldExtent.Y, 0.f);
			FVector BottomRightWorld(TileConfig.WorldCenter.X - TileConfig.WorldExtent.X, TileConfig.WorldCenter.Y + TileConfig.WorldExtent.Y, 0.f);

			FVector2D TopLeftUV = MapSubsystem->ConvertWorldToNormalized2D(TopLeftWorld);
			FVector2D BottomRightUV = MapSubsystem->ConvertWorldToNormalized2D(BottomRightWorld);

			OutPosition = TopLeftUV * BaseMapSize;
			OutSize = (BottomRightUV - TopLeftUV) * BaseMapSize;
		}
	}
}

void UGWM_MiniMapWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!MapBackgroundWidget || !PlayerArrowWidget) return;

	// 隐藏 UMG 树中的 PlayerArrowWidget，改由 NativePaint 顶层批次渲染，杜绝被 POI/区域遮挡
	PlayerArrowWidget->SetVisibility(ESlateVisibility::Hidden);

	if (APawn* PlayerPawn = GetOwningPlayerPawn())
	{
		// 1. 获取玩家的归一化 2D 坐标 (UV)
		FVector2D PlayerUV = FVector2D(0.5f, 0.5f);
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				PlayerUV = Subsystem->ConvertWorldToNormalized2D(PlayerPawn->GetActorLocation());
			}
		}

		// 2. 计算视角朝向：优先采用 PlayerCameraManager 或 ControlRotation，确保静止转动鼠标即时灵敏响应
		float DesiredYaw = 0.0f;
		if (APlayerController* PC = GetOwningPlayer())
		{
			if (PC->PlayerCameraManager)
			{
				DesiredYaw = PC->PlayerCameraManager->GetCameraRotation().Yaw;
			}
			else
			{
				DesiredYaw = PC->GetControlRotation().Yaw;
			}
		}
		else
		{
			DesiredYaw = PlayerPawn->GetActorRotation().Yaw;
		}
		LastMovementYaw = DesiredYaw;

		// 3. 移动底图容器，使得玩家当前 UV 在缩放与旋转下严格居中小地图视口中心
		MapBackgroundWidget->SetRenderScale(FVector2D(MiniMapZoom, MiniMapZoom));
		MapBackgroundWidget->SetRenderTransformPivot(FVector2D::ZeroVector);

		const FVector2D ViewportCenter = MyGeometry.GetLocalSize() * 0.5f;
		const float MapAngleRad = bCameraUpMode ? FMath::DegreesToRadians(-LastMovementYaw) : 0.0f;
		const float CosAngle = FMath::Cos(MapAngleRad);
		const float SinAngle = FMath::Sin(MapAngleRad);
		const FVector2D ScaledPos = PlayerUV * BaseMapSize * MiniMapZoom;
		const FVector2D RotatedPos = bCameraUpMode
			? FVector2D(ScaledPos.X * CosAngle - ScaledPos.Y * SinAngle, ScaledPos.X * SinAngle + ScaledPos.Y * CosAngle)
			: ScaledPos;
		const FVector2D Translation = ViewportCenter - RotatedPos;

		MapBackgroundWidget->SetRenderTranslation(Translation);
		MapBackgroundWidget->SetRenderTransformAngle(bCameraUpMode ? -LastMovementYaw : 0.0f);
	}
}

int32 UGWM_MiniMapWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 MaxLayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (!GetWorld()) return MaxLayerId;
	UGWM_MapManagerSubsystem* MapSubsystem = GetWorld()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSubsystem) return MaxLayerId;
	UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset();
	if (!DataAsset) return MaxLayerId;

	APawn* PlayerPawn = GetOwningPlayerPawn();
	if (!PlayerPawn) return MaxLayerId;

	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));

	const FVector PlayerWorldLoc = PlayerPawn->GetActorLocation();
	FVector2D PlayerUV = MapSubsystem->ConvertWorldToNormalized2D(PlayerWorldLoc);
	FVector2D ViewportCenter = AllottedGeometry.GetLocalSize() * 0.5f;

	const float MapAngleRad = bCameraUpMode ? FMath::DegreesToRadians(-LastMovementYaw) : 0.0f;
	const float CosAngle = FMath::Cos(MapAngleRad);
	const float SinAngle = FMath::Sin(MapAngleRad);

	auto ConvertUVToMiniMapScreen = [&](const FVector2D& TargetUV) -> FVector2D
	{
		FVector2D Offset = (TargetUV - PlayerUV) * BaseMapSize * MiniMapZoom;
		if (bCameraUpMode)
		{
			Offset = FVector2D(Offset.X * CosAngle - Offset.Y * SinAngle, Offset.X * SinAngle + Offset.Y * CosAngle);
		}
		return ViewportCenter + Offset;
	};

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	const float MaxRadius = FMath::Max(10.0f, FMath::Min(ViewportCenter.X, ViewportCenter.Y) - EdgeClampingPadding);
	const float MaxRadiusSq = FMath::Square(MaxRadius);

	auto IsLivePOIVisibleOnMiniMap = [&](const UGWM_MapPOIComponent* InPOI) -> bool
	{
		if (!InPOI || !InPOI->bShowOnMiniMap) return false;
		return UGWM_VisibilityQuery::IsPOIVisible(InPOI, MapSubsystem, PlayerWorldLoc, 0.0f);
	};

	auto IsBakedPOIVisibleOnMiniMap = [&](const FGWM_BakedPOIEntry& InBaked) -> bool
	{
		if (!InBaked.bShowOnMiniMap) return false;
		if (ActiveConfig.bEnableFogOfWar && !InBaked.bShowWhenUnrevealed && InBaked.RegionTag.IsValid() && !MapSubsystem->IsRegionUnlocked(InBaked.RegionTag)) return false;
		return UGWM_VisibilityQuery::IsBakedPOIVisible(InBaked, MapSubsystem, 0.0f, false);
	};

	auto ClampToMiniMapEdge = [&](FVector2D& ScreenPos, bool bForceClamp, bool* OutWasClamped = nullptr) -> bool
	{
		const float DistSq = FVector2D::DistSquared(ScreenPos, ViewportCenter);
		if (DistSq > MaxRadiusSq)
		{
			if (bForceClamp && bEnableEdgeClamping && ActiveConfig.bEnableMiniMapEdgeClamping)
			{
				const FVector2D Dir = (ScreenPos - ViewportCenter).GetSafeNormal();
				ScreenPos = ViewportCenter + Dir * MaxRadius;
				if (OutWasClamped) *OutWasClamped = true;
				return true;
			}
			if (OutWasClamped) *OutWasClamped = false;
			return false;
		}
		if (OutWasClamped) *OutWasClamped = false;
		return false;
	};

	auto DrawEdgeClampedIndicator = [&](int32 IndicatorLayerId, const FVector2D& ClampedPos, const FLinearColor& Color)
	{
		const FVector2D Dir = (ClampedPos - ViewportCenter).GetSafeNormal();
		if (Dir.IsNearlyZero()) return;
		const FVector2D Ortho(-Dir.Y, Dir.X);
		const FVector2D Tip = ClampedPos + Dir * 7.0f;
		const FVector2D BaseLeft = ClampedPos - Dir * 2.0f + Ortho * 4.0f;
		const FVector2D BaseRight = ClampedPos - Dir * 2.0f - Ortho * 4.0f;

		TArray<FSlateVertex> IndVerts;
		TArray<SlateIndex> IndIndices;
		IndVerts.Reserve(3);
		IndIndices.Reserve(3);
		const FSlateRenderTransform& AccumTransform = AllottedGeometry.GetAccumulatedRenderTransform();
		const FColor ColorByte = (InWidgetStyle.GetColorAndOpacityTint() * Color).ToFColor(true);
		IndVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, FVector2f(Tip), FVector2f::ZeroVector, ColorByte));
		IndVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, FVector2f(BaseLeft), FVector2f::ZeroVector, ColorByte));
		IndVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, FVector2f(BaseRight), FVector2f::ZeroVector, ColorByte));
		IndIndices.Add(0);
		IndIndices.Add(1);
		IndIndices.Add(2);

		const FSlateResourceHandle& Handle = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))->GetRenderingResource();
		FSlateDrawElement::MakeCustomVerts(
			OutDrawElements,
			IndicatorLayerId,
			Handle,
			IndVerts,
			IndIndices,
			nullptr,
			0,
			0,
			ESlateDrawEffect::None
		);
	};

	MaxLayerId++;

	const float PlayerZ = PlayerWorldLoc.Z;
	auto DrawElevationArrow = [&](int32 ArrowLayerId, const FVector2D& ScreenPos, const FVector2D& IconSize, float TargetZ, const FLinearColor& Color)
	{
		const float DeltaZ = TargetZ - PlayerZ;
		const float EffectiveThreshold = ElevationThreshold > 0.0f ? ElevationThreshold : 250.0f;
		if (FMath::Abs(DeltaZ) <= EffectiveThreshold) return;

		const bool bAbove = DeltaZ > EffectiveThreshold;
		const FVector2f ArrowCenter(
			static_cast<float>(ScreenPos.X),
			static_cast<float>(ScreenPos.Y + (bAbove ? (-IconSize.Y * 0.5f - 4.0f) : (IconSize.Y * 0.5f + 4.0f))));
		const float HalfW = 4.0f;
		const float HalfH = 3.5f;

		TArray<FVector2f> ArrowPoints;
		ArrowPoints.Reserve(4);
		if (bAbove)
		{
			ArrowPoints.Add(ArrowCenter + FVector2f(0.0f, -HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(HalfW, HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(-HalfW, HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(0.0f, -HalfH));
		}
		else
		{
			ArrowPoints.Add(ArrowCenter + FVector2f(-HalfW, -HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(HalfW, -HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(0.0f, HalfH));
			ArrowPoints.Add(ArrowCenter + FVector2f(-HalfW, -HalfH));
		}

		TArray<FSlateVertex> TriVerts;
		TArray<SlateIndex> TriIndices;
		TriVerts.Reserve(3);
		TriIndices.Reserve(3);

		const FSlateRenderTransform& AccumTransform = AllottedGeometry.GetAccumulatedRenderTransform();
		const FColor ColorByte = (InWidgetStyle.GetColorAndOpacityTint() * Color).ToFColor(true);

		TriVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, ArrowPoints[0], FVector2f::ZeroVector, ColorByte));
		TriVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, ArrowPoints[1], FVector2f::ZeroVector, ColorByte));
		TriVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(AccumTransform, ArrowPoints[2], FVector2f::ZeroVector, ColorByte));

		TriIndices.Add(0);
		TriIndices.Add(1);
		TriIndices.Add(2);

		const FSlateResourceHandle& Handle = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))->GetRenderingResource();
		FSlateDrawElement::MakeCustomVerts(
			OutDrawElements,
			ArrowLayerId,
			Handle,
			TriVerts,
			TriIndices,
			nullptr,
			0,
			0,
			ESlateDrawEffect::None
		);

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			ArrowLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(ArrowPoints),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * Color,
			true,
			1.2f
		);
	};

	// 0. 绘制摄像机视锥扇形 (Camera FOV Cone)
	if (bDrawCameraFOVCone && ActiveConfig.bEnableMiniMapFOVCone)
	{
		const float ConeCenterDeg = bCameraUpMode ? -90.0f : (LastMovementYaw - 90.0f);
		const float HalfFOV = FOVConeAngle * 0.5f;
		const float StartAngle = FMath::DegreesToRadians(ConeCenterDeg - HalfFOV);
		const float EndAngle = FMath::DegreesToRadians(ConeCenterDeg + HalfFOV);

		const int32 ArcSteps = 16;
		const FVector2f CenterF(static_cast<float>(ViewportCenter.X), static_cast<float>(ViewportCenter.Y));
		TArray<FVector2f> ConeLines;
		ConeLines.Reserve(20);
		ConeLines.Add(CenterF);
		ConeLines.Add(CenterF + FVector2f(FMath::Cos(StartAngle), FMath::Sin(StartAngle)) * FOVConeLength);

		TArray<FSlateVertex> FanVerts;
		TArray<SlateIndex> FanIndices;
		FanVerts.Reserve(20);
		FanIndices.Reserve(60);

		const FSlateRenderTransform& AccumTransform = AllottedGeometry.GetAccumulatedRenderTransform();
		const FLinearColor TintedColor = InWidgetStyle.GetColorAndOpacityTint() * FOVConeColor;
		const FColor CenterColorByte = (TintedColor * FLinearColor(1.0f, 1.0f, 1.0f, 0.40f)).ToFColor(true);
		const FColor ArcColorByte = (TintedColor * FLinearColor(1.0f, 1.0f, 1.0f, 0.05f)).ToFColor(true);

		// 中心点顶点 0
		FanVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
			AccumTransform,
			CenterF,
			FVector2f::ZeroVector,
			CenterColorByte
		));

		for (int32 i = 0; i <= ArcSteps; ++i)
		{
			const float T = static_cast<float>(i) / static_cast<float>(ArcSteps);
			const float A = FMath::Lerp(StartAngle, EndAngle, T);
			const FVector2f ArcPt = CenterF + FVector2f(FMath::Cos(A), FMath::Sin(A)) * FOVConeLength;
			ConeLines.Add(ArcPt);

			FanVerts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
				AccumTransform,
				ArcPt,
				FVector2f::ZeroVector,
				ArcColorByte
			));

			if (i > 0)
			{
				FanIndices.Add(0);
				FanIndices.Add(i);
				FanIndices.Add(i + 1);
			}
		}
		ConeLines.Add(CenterF);

		// 填充半透明扇形
		const FSlateResourceHandle& Handle = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))->GetRenderingResource();
		FSlateDrawElement::MakeCustomVerts(
			OutDrawElements,
			MaxLayerId,
			Handle,
			FanVerts,
			FanIndices,
			nullptr,
			0,
			0,
			ESlateDrawEffect::None
		);

		// 扇形轮廓线
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(ConeLines),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * FOVConeColor,
			true,
			1.5f
		);
	}

	MaxLayerId++;

	FGuid PrimaryTrackedStableId;
	if (const UGWM_TrackingSubsystem* TrackingSub = GetWorld()->GetSubsystem<UGWM_TrackingSubsystem>())
	{
		PrimaryTrackedStableId = TrackingSub->GetPrimaryTargetId().StableId;
	}

	// 1. 绘制已注册的 POI 图标
	const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& AllPOIs = MapSubsystem->GetRegisteredPOICache();
	for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POIWeak : AllPOIs)
	{
		UGWM_MapPOIComponent* POI = POIWeak.Get();
		if (!IsLivePOIVisibleOnMiniMap(POI)) continue;

		// 小地图坐标变换与边缘吸附（主追踪目标吸附在圆周边缘）
		FVector2D POIScreenPos = ConvertUVToMiniMapScreen(POI->CachedNormalized2D);
		const bool bIsPrimaryTracked = PrimaryTrackedStableId.IsValid() && (POI->GetStablePOIId() == PrimaryTrackedStableId);
		bool bWasClamped = false;
		const bool bClamped = ClampToMiniMapEdge(POIScreenPos, bIsPrimaryTracked, &bWasClamped);
		if (!bClamped && FVector2D::DistSquared(POIScreenPos, ViewportCenter) > MaxRadiusSq) continue;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize;
		FLinearColor RenderColor = FLinearColor::White;

		const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(POI->POIType);
		if (Config.IconBrush.GetResourceObject() != nullptr)
		{
			RenderBrush = &Config.IconBrush;
		}
		if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
		{
			RenderSize = Config.IconSize * MiniMapIconScale;
		}
		else
		{
			RenderSize = POIIconSize;
		}
		RenderColor = Config.IconColor;

		if (bWasClamped)
		{
			RenderSize *= 0.8f;
			DrawEdgeClampedIndicator(MaxLayerId + 1, POIScreenPos, RenderColor);
		}

		FVector2D DrawPos = POIScreenPos - (RenderSize * 0.5f);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor
		);

		DrawElevationArrow(MaxLayerId + 1, POIScreenPos, RenderSize, POI->GetWorldLocation().Z, RenderColor);
	}

	// 1.1 绘制离线静态烘焙 POI（World Partition 卸载态）
	for (const FGWM_BakedPOIEntry& Baked : MapSubsystem->GetBakedStaticPOIs())
	{
		if (MapSubsystem->FindPOIByStableId(Baked.StablePOIId) != nullptr) continue;
		if (!IsBakedPOIVisibleOnMiniMap(Baked)) continue;

		FVector2D POIScreenPos = ConvertUVToMiniMapScreen(Baked.Normalized2D);
		const bool bIsPrimaryTracked = PrimaryTrackedStableId.IsValid() && (Baked.StablePOIId == PrimaryTrackedStableId);
		bool bWasClamped = false;
		const bool bClamped = ClampToMiniMapEdge(POIScreenPos, bIsPrimaryTracked, &bWasClamped);
		if (!bClamped && FVector2D::DistSquared(POIScreenPos, ViewportCenter) > MaxRadiusSq) continue;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize;
		FLinearColor RenderColor = FLinearColor::White;

		const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Baked.POIType);
		if (Config.IconBrush.GetResourceObject() != nullptr)
		{
			RenderBrush = &Config.IconBrush;
		}
		if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
		{
			RenderSize = Config.IconSize * MiniMapIconScale;
		}
		else
		{
			RenderSize = POIIconSize;
		}
		RenderColor = Config.IconColor;

		if (bWasClamped)
		{
			RenderSize *= 0.8f;
			DrawEdgeClampedIndicator(MaxLayerId + 1, POIScreenPos, RenderColor);
		}

		FVector2D DrawPos = POIScreenPos - (RenderSize * 0.5f);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor
		);

		DrawElevationArrow(MaxLayerId + 1, POIScreenPos, RenderSize, Baked.WorldLocation.Z, RenderColor);
	}

	MaxLayerId += 2;

	// 2. 绘制玩家自定义标记 (Custom Markers)
	const TArray<FGWM_CustomMarker>& CustomMarkers = MapSubsystem->GetVisibleCustomMarkerCache();
	for (const FGWM_CustomMarker& Marker : CustomMarkers)
	{
		FVector2D MarkerScreenPos = ConvertUVToMiniMapScreen(Marker.Normalized2D);
		bool bWasClamped = false;
		const bool bClamped = ClampToMiniMapEdge(MarkerScreenPos, true, &bWasClamped);
		if (!bClamped && FVector2D::DistSquared(MarkerScreenPos, ViewportCenter) > MaxRadiusSq) continue;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = CustomMarkerIconSize;
		FLinearColor RenderColor = FLinearColor::Yellow;

		const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Marker.IconTag);
		if (Config.IconBrush.GetResourceObject() != nullptr)
		{
			RenderBrush = &Config.IconBrush;
		}
		if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
		{
			RenderSize = Config.IconSize * MiniMapIconScale;
		}
		else
		{
			RenderSize = CustomMarkerIconSize;
		}
		RenderColor = Config.IconColor;
		if (MapSubsystem->IsCustomMarkerDimmedLocally(Marker.MarkerID)) RenderColor.A *= 0.22f;

		if (bWasClamped)
		{
			RenderSize *= 0.8f;
			DrawEdgeClampedIndicator(MaxLayerId + 1, MarkerScreenPos, RenderColor);
		}

		FVector2D DrawPos = MarkerScreenPos - (RenderSize * 0.5f);
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(DrawPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor
		);
	}

	MaxLayerId += 2;

	// 2.1 绘制其他玩家的代理 (Other Players)
	UGWM_MapPlayerProxyComponent* LocalProxy = MapSubsystem->GetLocalPlayerProxy();
	const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& AllProxies = MapSubsystem->GetPlayerProxyCache();
	
	for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : AllProxies)
	{
		UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get();
		// 排除本地玩家
		if (!Proxy || Proxy == LocalProxy) continue;

		FVector2D ProxyScreenPos = ConvertUVToMiniMapScreen(Proxy->GetDisplayNormalized2D());
		bool bWasClamped = false;
		const bool bClamped = ClampToMiniMapEdge(ProxyScreenPos, true, &bWasClamped);
		if (!bClamped && FVector2D::DistSquared(ProxyScreenPos, ViewportCenter) > MaxRadiusSq) continue;

		const FSlateBrush* RenderBrush = (DataAsset->DefaultIconConfig.IconBrush.GetResourceObject() != nullptr)
			? &DataAsset->DefaultIconConfig.IconBrush
			: &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize;
		FLinearColor RenderColor = DataAsset->DefaultIconConfig.IconColor;

		const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Proxy->POIType);
		if (Config.IconBrush.GetResourceObject() != nullptr) 
		{
			RenderBrush = &Config.IconBrush;
		}
		if (!Config.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
		{
			RenderSize = Config.IconSize * MiniMapIconScale;
		}
		else
		{
			RenderSize = POIIconSize;
		}
		RenderColor = Config.IconColor;

		if (bWasClamped)
		{
			RenderSize *= 0.8f;
			DrawEdgeClampedIndicator(MaxLayerId + 1, ProxyScreenPos, RenderColor);
		}

		FVector2D DrawPos = ProxyScreenPos - (RenderSize * 0.5f);
		const float TeammateAngleRad = bCameraUpMode ? FMath::DegreesToRadians(Proxy->GetDisplayYaw() - LastMovementYaw) : FMath::DegreesToRadians(Proxy->GetDisplayYaw());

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

	MaxLayerId += 2;

	// 3. 绘制任务追踪 POI (Quest Tracking POIs) — 最高层级，不受战争迷雾遮挡
	UGWM_QuestTrackingSubsystem* QuestTracking = GetWorld()->GetSubsystem<UGWM_QuestTrackingSubsystem>();
	if (QuestTracking)
	{
		const TArray<FGWM_QuestPOIEntry>& QuestPOIs = QuestTracking->GetQuestPOIs();
		const int32 QuestAreaLayerId = MaxLayerId;
		const int32 QuestIconLayerId = MaxLayerId + 1;
		const int32 QuestOverlayLayerId = MaxLayerId + 2;

		for (const FGWM_QuestPOIEntry& QuestPOI : QuestPOIs)
		{
			// 如果是搜索区域，绘制多边形轮廓与半透明填充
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

				for (const FVector2D& UV : QuestPOI.AreaVertices)
				{
					const FVector2D ScreenPos = ConvertUVToMiniMapScreen(UV);
					const FVector2f ScreenPosF(static_cast<float>(ScreenPos.X), static_cast<float>(ScreenPos.Y));
					LinePoints.Add(ScreenPosF);
					Verts.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
						AccumTransform,
						ScreenPosF,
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

				const FVector2D AreaCenterScreen = ConvertUVToMiniMapScreen(QuestPOI.Normalized2D);
				if (FVector2D::DistSquared(AreaCenterScreen, ViewportCenter) <= FMath::Square(MaxRadius * 3.5f))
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
						2.5f // 区域边界粗细
					);
				}
			}

			FVector2D QuestScreenPos = ConvertUVToMiniMapScreen(QuestPOI.Normalized2D);
			bool bWasClamped = false;
			const bool bClamped = ClampToMiniMapEdge(QuestScreenPos, true, &bWasClamped);
			if (!bClamped && FVector2D::DistSquared(QuestScreenPos, ViewportCenter) > MaxRadiusSq) continue;

			FVector2D RenderSize = QuestPOIIconSize;
			if (bWasClamped)
			{
				RenderSize *= 0.8f;
				DrawEdgeClampedIndicator(QuestOverlayLayerId, QuestScreenPos, QuestPOI.QuestColor);
			}
			FVector2D DrawPos = QuestScreenPos - (RenderSize * 0.5f);

			// 绘制图标 (任务专属颜色)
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
				: FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 10);
			FString NumberStr = FString::FromInt(QuestPOI.QuestNumber);
			FVector2D TextSize = MeasureCachedText(NumberStr, EffectiveQuestFont);
			FVector2D TextDrawPos = QuestScreenPos - (TextSize * 0.5f);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				QuestOverlayLayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextDrawPos))),
				NumberStr,
				EffectiveQuestFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * QuestNumberTextColor
			);

			DrawElevationArrow(QuestOverlayLayerId, QuestScreenPos, RenderSize, QuestPOI.WorldLocation.Z, QuestPOI.QuestColor);
		}

		MaxLayerId += 3;
	}

	// 4. 绘制当前主追踪目标的高亮脉冲光环（复用小地图可见性与迷雾过滤，禁止泄露未解锁目标，越界时按边缘吸附结果裁切）
	if (UGWM_TrackingSubsystem* TrackingSub = GetWorld()->GetSubsystem<UGWM_TrackingSubsystem>())
	{
		const FGWM_TrackableId PrimaryId = TrackingSub->GetPrimaryTargetId();
		if (PrimaryId.IsValid())
		{
			FVector2D TargetUV = FVector2D::ZeroVector;
			bool bFoundTarget = false;

			// 检查 POI（严格校验 bShowOnMiniMap 与迷雾解锁）
			if (PrimaryId.StableId.IsValid())
			{
				if (UGWM_MapPOIComponent* POI = MapSubsystem->FindPOIByStableId(PrimaryId.StableId))
				{
					if (IsLivePOIVisibleOnMiniMap(POI))
					{
						TargetUV = POI->CachedNormalized2D;
						bFoundTarget = true;
					}
				}
				else
				{
					FGWM_BakedPOIEntry BakedPOI;
					if (MapSubsystem->FindBakedPOIByStableId(PrimaryId.StableId, BakedPOI) && IsBakedPOIVisibleOnMiniMap(BakedPOI))
					{
						TargetUV = !BakedPOI.Normalized2D.ContainsNaN() ? BakedPOI.Normalized2D : MapSubsystem->ConvertWorldToNormalized2D(BakedPOI.WorldLocation);
						bFoundTarget = true;
					}
				}
			}
			else if (PrimaryId.SemanticTag.IsValid())
			{
				for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POIWeak : AllPOIs)
				{
					if (UGWM_MapPOIComponent* POI = POIWeak.Get())
					{
						if (POI->POIType.MatchesTagExact(PrimaryId.SemanticTag) && IsLivePOIVisibleOnMiniMap(POI))
						{
							TargetUV = POI->CachedNormalized2D;
							bFoundTarget = true;
							break;
						}
					}
				}
				if (!bFoundTarget)
				{
					for (const FGWM_BakedPOIEntry& BakedPOI : MapSubsystem->GetBakedStaticPOIs())
					{
						if (MapSubsystem->FindPOIByStableId(BakedPOI.StablePOIId) != nullptr) continue;
						if (BakedPOI.POIType.MatchesTagExact(PrimaryId.SemanticTag) && IsBakedPOIVisibleOnMiniMap(BakedPOI))
						{
							TargetUV = !BakedPOI.Normalized2D.ContainsNaN() ? BakedPOI.Normalized2D : MapSubsystem->ConvertWorldToNormalized2D(BakedPOI.WorldLocation);
							bFoundTarget = true;
							break;
						}
					}
				}
			}

			// 检查自定义标记
			if (!bFoundTarget && PrimaryId.StableId.IsValid())
			{
				for (const FGWM_CustomMarker& Marker : CustomMarkers)
				{
					if (Marker.MarkerID == PrimaryId.StableId)
					{
						TargetUV = Marker.Normalized2D;
						bFoundTarget = true;
						break;
					}
				}
			}

			// 检查任务目标
			if (!bFoundTarget && QuestTracking)
			{
				for (const FGWM_QuestPOIEntry& QuestPOI : QuestTracking->GetQuestPOIs())
				{
					const bool bMatchesSubTarget = PrimaryId.StableId.IsValid() && QuestPOI.SubTargetId.IsValid() && (QuestPOI.SubTargetId == PrimaryId.StableId);
					const bool bMatchesDynamicNPC = PrimaryId.SemanticTag.IsValid() && QuestPOI.bIsDynamicNPCTarget && QuestPOI.NPCTag.IsValid() && QuestPOI.NPCTag.MatchesTagExact(PrimaryId.SemanticTag);
					const bool bMatchesQuest = PrimaryId.SemanticTag.IsValid() && QuestPOI.QuestTag.IsValid() && QuestPOI.QuestTag.MatchesTagExact(PrimaryId.SemanticTag);
					if (bMatchesSubTarget || (!PrimaryId.StableId.IsValid() && (bMatchesDynamicNPC || bMatchesQuest)))
					{
						TargetUV = QuestPOI.Normalized2D;
						bFoundTarget = true;
						break;
					}
				}
			}

			if (bFoundTarget)
			{
				FVector2D TargetScreenPos = ConvertUVToMiniMapScreen(TargetUV);
				const bool bRingClamped = ClampToMiniMapEdge(TargetScreenPos, true);
				if (bRingClamped || FVector2D::DistSquared(TargetScreenPos, ViewportCenter) <= MaxRadiusSq)
				{
					const float Time = GetWorld()->GetTimeSeconds();
					const float Pulse = (FMath::Sin(Time * 3.5f) + 1.0f) * 0.5f;
					const float RingRadius = 18.0f + Pulse * 6.0f;

					const int32 NumSegments = 20;
					const FVector2f CenterF(static_cast<float>(TargetScreenPos.X), static_cast<float>(TargetScreenPos.Y));
					TArray<FVector2f> RingPoints;
					RingPoints.Reserve(24);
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
						2.0f
					);
				}
			}
		}
	}

	MaxLayerId++;

	// 5. 本地玩家自身指示箭头 (Local Player Arrow) — 置于最顶层渲染，解决 UMG 蓝图层级遮挡
	const FSlateBrush* PlayerBrush = &DefaultPOIBrush;
	FVector2D ArrowSize = POIIconSize;
	FLinearColor ArrowColor = FLinearColor::White;

	if (PlayerArrowWidget)
	{
		if (const UImage* ArrowImage = Cast<UImage>(PlayerArrowWidget))
		{
			if (ArrowImage->GetBrush().GetResourceObject() != nullptr)
			{
				PlayerBrush = &ArrowImage->GetBrush();
			}
			if (!ArrowImage->GetDesiredSize().IsNearlyZero())
			{
				ArrowSize = ArrowImage->GetDesiredSize();
			}
			ArrowColor = ArrowImage->GetColorAndOpacity();
		}
	}

	if (LocalProxy)
	{
		const FGWM_POIIconConfig& LocalConfig = DataAsset->GetIconConfig(LocalProxy->POIType);
		if (PlayerBrush == &DefaultPOIBrush && LocalConfig.IconBrush.GetResourceObject() != nullptr)
		{
			PlayerBrush = &LocalConfig.IconBrush;
		}
		if (ArrowSize == POIIconSize && !LocalConfig.IconSize.IsNearlyZero() && !bOverrideDataAssetIconSize)
		{
			ArrowSize = LocalConfig.IconSize * MiniMapIconScale;
		}
	}

	const FVector2D ArrowDrawPos = ViewportCenter - (ArrowSize * 0.5f);
	const float PlayerArrowAngleRad = bCameraUpMode ? 0.0f : FMath::DegreesToRadians(LastMovementYaw);

	FSlateDrawElement::MakeRotatedBox(
		OutDrawElements,
		MaxLayerId,
		AllottedGeometry.ToPaintGeometry(FVector2f(ArrowSize), FSlateLayoutTransform(FVector2f(ArrowDrawPos))),
		PlayerBrush,
		ESlateDrawEffect::None,
		PlayerArrowAngleRad,
		TOptional<FVector2f>(),
		FSlateDrawElement::RelativeToElement,
		InWidgetStyle.GetColorAndOpacityTint() * ArrowColor
	);

	OutDrawElements.PopClip();

	return MaxLayerId + 1;
}
