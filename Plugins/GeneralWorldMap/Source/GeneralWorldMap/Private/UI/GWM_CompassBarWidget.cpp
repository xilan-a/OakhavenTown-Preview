// Copyright @Xilan

#include "UI/GWM_CompassBarWidget.h"
#include "Settings/GWM_MapSettings.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Solvers/GWM_VisibilityQuery.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Rendering/DrawElements.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "Layout/Clipping.h"

namespace
{
	constexpr int32 GWM_CompassTextMeasureCacheLimit = 512;

	UTexture2D* CreateCompassProceduralIcon(int32 Size, bool bDiamondShape)
	{
		UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
		if (!Tex || !Tex->GetPlatformData() || Tex->GetPlatformData()->Mips.Num() == 0) return nullptr;
		Tex->SRGB = true;
		Tex->Filter = TF_Bilinear;
		Tex->AddressX = TA_Clamp;
		Tex->AddressY = TA_Clamp;

		FTexture2DMipMap& Mip = Tex->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		if (!Data) return nullptr;

		FColor* Pixels = static_cast<FColor*>(Data);
		const float Half = (Size - 1) * 0.5f;
		const float Radius = Size * 0.44f;

		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				const float DX = static_cast<float>(X) - Half;
				const float DY = static_cast<float>(Y) - Half;
				const float Metric = bDiamondShape
					? (FMath::Abs(DX) + FMath::Abs(DY))
					: FMath::Sqrt(DX * DX + DY * DY);
				const float OuterAlpha = FMath::Clamp(Radius + 1.0f - Metric, 0.0f, 1.0f);
				const float Rim = FMath::Clamp((Metric - (Radius - 2.6f)) * 0.5f, 0.0f, 1.0f);
				const uint8 Shade = static_cast<uint8>(FMath::Lerp(255.0f, 224.0f, Rim));
				Pixels[Y * Size + X] = FColor(Shade, Shade, Shade, static_cast<uint8>(OuterAlpha * 255.0f));
			}
		}

		Mip.BulkData.Unlock();
		Tex->UpdateResource();
		return Tex;
	}

	struct FGWM_CompassCardinalEntry
	{
		float Degrees;
		const TCHAR* Label;
		bool bIsMajorCardinal;
	};

	static constexpr FGWM_CompassCardinalEntry GWM_CompassCardinals[] =
	{
		{ 0.0f,   TEXT("N"),  true  },
		{ 45.0f,  TEXT("NE"), false },
		{ 90.0f,  TEXT("E"),  true  },
		{ 135.0f, TEXT("SE"), false },
		{ 180.0f, TEXT("S"),  true  },
		{ 225.0f, TEXT("SW"), false },
		{ 270.0f, TEXT("W"),  true  },
		{ 315.0f, TEXT("NW"), false },
	};
}

UGWM_CompassBarWidget::UGWM_CompassBarWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CardinalFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	QuestNumberFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
}

void UGWM_CompassBarWidget::EnsureFallbackIconBrushes()
{
	if (DefaultPOIBrush.GetResourceObject() == nullptr)
	{
		if (!IsValid(FallbackPOITexture)) FallbackPOITexture = CreateCompassProceduralIcon(32, false);
		if (IsValid(FallbackPOITexture))
		{
			DefaultPOIBrush.SetResourceObject(FallbackPOITexture);
			DefaultPOIBrush.ImageSize = FVector2D(32.0f, 32.0f);
			DefaultPOIBrush.DrawAs = ESlateBrushDrawType::Image;
		}
	}

	if (QuestPOIBrush.GetResourceObject() == nullptr)
	{
		if (!IsValid(FallbackQuestTexture)) FallbackQuestTexture = CreateCompassProceduralIcon(32, true);
		if (IsValid(FallbackQuestTexture))
		{
			QuestPOIBrush.SetResourceObject(FallbackQuestTexture);
			QuestPOIBrush.ImageSize = FVector2D(32.0f, 32.0f);
			QuestPOIBrush.DrawAs = ESlateBrushDrawType::Image;
		}
	}
}

void UGWM_CompassBarWidget::SyncBrushesFromDataAsset(const UGWM_MapDataAsset* DataAsset)
{
	if (DataAsset)
	{
		if (DataAsset->DefaultPOIBrush.GetResourceObject() != nullptr) DefaultPOIBrush = DataAsset->DefaultPOIBrush;
		if (DataAsset->QuestPOIBrush.GetResourceObject() != nullptr) QuestPOIBrush = DataAsset->QuestPOIBrush;
	}
	EnsureFallbackIconBrushes();
}

void UGWM_CompassBarWidget::HandleMapDataAssetChanged(UGWM_MapDataAsset* NewDataAsset)
{
	SyncBrushesFromDataAsset(NewDataAsset);
}

void UGWM_CompassBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	TextSizeCache.Reset();
	EnsureFallbackIconBrushes();

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnMapDataAssetChanged.AddUniqueDynamic(this, &UGWM_CompassBarWidget::HandleMapDataAssetChanged);
			SyncBrushesFromDataAsset(MapSubsystem->GetMapDataAsset());
		}
	}

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			CurrentCameraYaw = CamMgr->GetCameraRotation().Yaw;
		}
		else if (APawn* Pawn = PC->GetPawn())
		{
			CurrentCameraYaw = Pawn->GetViewRotation().Yaw;
		}
		SmoothedYaw = CurrentCameraYaw;
	}
}

void UGWM_CompassBarWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSubsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			MapSubsystem->OnMapDataAssetChanged.RemoveDynamic(this, &UGWM_CompassBarWidget::HandleMapDataAssetChanged);
		}
	}

	TextSizeCache.Reset();
	Super::NativeDestruct();
}

void UGWM_CompassBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			CurrentCameraYaw = CamMgr->GetCameraRotation().Yaw;
		}
		else if (APawn* Pawn = PC->GetPawn())
		{
			CurrentCameraYaw = Pawn->GetViewRotation().Yaw;
		}

		if (YawInterpSpeed > 0.0f)
		{
			const float AngleDiff = FRotator::NormalizeAxis(CurrentCameraYaw - SmoothedYaw);
			const float Alpha = 1.0f - FMath::Exp(-YawInterpSpeed * FMath::Max(0.0f, InDeltaTime));
			SmoothedYaw = FRotator::NormalizeAxis(SmoothedYaw + AngleDiff * Alpha);
		}
		else
		{
			SmoothedYaw = CurrentCameraYaw;
		}
	}
}

FVector2D UGWM_CompassBarWidget::MeasureCachedText(const FString& Text, const FSlateFontInfo& Font) const
{
	const FSlateFontInfo EffectiveFont = (Font.HasValidFont() && Font.Size > 0) ? Font : FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const FGWM_TextMeasureKey Key = FGWM_TextMeasureKey::Make(Text, EffectiveFont);
	if (const FVector2D* Cached = TextSizeCache.Find(Key)) return *Cached;

	if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer()) return FVector2D(static_cast<float>(Text.Len() * 7), 14.0f);

	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D Measured = FontMeasure->Measure(Text, EffectiveFont);
	if (TextSizeCache.Num() >= GWM_CompassTextMeasureCacheLimit) TextSizeCache.Reset();
	TextSizeCache.Add(Key, Measured);
	return Measured;
}

int32 UGWM_CompassBarWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 MaxLayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableCompassBar) return MaxLayerId;

	if (!GetWorld()) return MaxLayerId;
	UGWM_MapManagerSubsystem* MapSubsystem = GetWorld()->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!MapSubsystem) return MaxLayerId;
	UGWM_MapDataAsset* DataAsset = MapSubsystem->GetMapDataAsset();

	APawn* PlayerPawn = GetOwningPlayerPawn();
	if (!PlayerPawn) return MaxLayerId;

	const FVector2D WidgetSize = AllottedGeometry.GetLocalSize();
	if (WidgetSize.X <= 10.0f || WidgetSize.Y <= 5.0f) return MaxLayerId;

	const float CenterX = WidgetSize.X * 0.5f;
	const float CenterY = WidgetSize.Y * 0.5f;
	const float HalfFOV = FMath::Clamp(CompassFOV * 0.5f, 30.0f, 180.0f);
	const float EffectiveMaxPOIDistance = FMath::Max(1.0f, MaxPOIDistance * FMath::Max(0.1f, ActiveConfig.CompassMaxPOIDistanceScale));
	const float EffectiveScaledDistance = EffectiveMaxPOIDistance * FMath::Max(0.1f, ActiveConfig.GlobalPOIVisibleDistanceScale);

	OutDrawElements.PushClip(FSlateClippingZone(AllottedGeometry));

	MaxLayerId++;

	// 0. 绘制统一的黑曜石 + 暗金描边圆角底条，确保在任意亮暗场景下罗盘文字清晰易读
	static const FSlateRoundedBoxBrush CompassBackdropBrush(
		FLinearColor(0.030f, 0.034f, 0.042f, 0.78f),
		8.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.55f),
		1.0f);
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		MaxLayerId,
		AllottedGeometry.ToPaintGeometry(),
		&CompassBackdropBrush,
		ESlateDrawEffect::None,
		InWidgetStyle.GetColorAndOpacityTint()
	);

	MaxLayerId++;

	// 1. 绘制水平主基准线 (UE 5.9 FVector2f 原生路径)
	TArray<FVector2f> Baseline;
	Baseline.Reserve(2);
	Baseline.Add(FVector2f(0.0f, CenterY));
	Baseline.Add(FVector2f(static_cast<float>(WidgetSize.X), CenterY));
	FSlateDrawElement::MakeLines(
		OutDrawElements,
		MaxLayerId,
		AllottedGeometry.ToPaintGeometry(),
		MoveTemp(Baseline),
		ESlateDrawEffect::None,
		InWidgetStyle.GetColorAndOpacityTint() * CompassLineColor,
		true,
		BaseLineThickness
	);

	// 2.1 绘制常规刻度线（按 HalfFOV 直接求差不回绕，杜绝 CompassFOV > 180° 时重复叠绘）
	const float Interval = FMath::Max(5.0f, TickIntervalDegrees);
	const int32 HalfSteps = FMath::CeilToInt(HalfFOV / Interval) + 1;
	const float BaseTickDeg = FMath::FloorToFloat(SmoothedYaw / Interval) * Interval;

	for (int32 Step = -HalfSteps; Step <= HalfSteps; ++Step)
	{
		const float TickDeg = BaseTickDeg + Step * Interval;
		const float DeltaYaw = TickDeg - SmoothedYaw;
		if (DeltaYaw < -HalfFOV || (HalfFOV >= 180.0f ? DeltaYaw >= HalfFOV : DeltaYaw > HalfFOV)) continue;

		// 主/次方位（每 45°）交由下方独立循环绘制，避免重复叠线
		const float Mod45 = FMath::Fmod(FRotator::ClampAxis(TickDeg), 45.0f);
		if (Mod45 < 0.5f || Mod45 > 44.5f) continue;

		const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
		const float EdgeFade = FMath::Clamp(1.0f - FMath::Square(DeltaYaw / HalfFOV), 0.0f, 1.0f);

		TArray<FVector2f> TickLine;
		TickLine.Reserve(2);
		TickLine.Add(FVector2f(ScreenX, CenterY - MinorTickHeight * 0.5f));
		TickLine.Add(FVector2f(ScreenX, CenterY + MinorTickHeight * 0.5f));
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(TickLine),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * CompassLineColor * FLinearColor(1.0f, 1.0f, 1.0f, EdgeFade),
			true,
			1.0f
		);
	}

	// 2.2 独立绘制 8 个固定方位刻度与文字 (N/NE/E/SE/S/SW/W/NW)，不受 TickIntervalDegrees 整除约束
	const FSlateFontInfo EffectiveCardinalFont = (CardinalFont.HasValidFont() && CardinalFont.Size > 0)
		? CardinalFont
		: FCoreStyle::GetDefaultFontStyle("Bold", 10);

	for (const FGWM_CompassCardinalEntry& Entry : GWM_CompassCardinals)
	{
		const float DeltaYaw = FRotator::NormalizeAxis(Entry.Degrees - SmoothedYaw);
		if (DeltaYaw < -HalfFOV || (HalfFOV >= 180.0f ? DeltaYaw >= HalfFOV : DeltaYaw > HalfFOV)) continue;

		const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
		const float EdgeFade = FMath::Clamp(1.0f - FMath::Square(DeltaYaw / HalfFOV), 0.0f, 1.0f);

		TArray<FVector2f> MajorTickLine;
		MajorTickLine.Reserve(2);
		MajorTickLine.Add(FVector2f(ScreenX, CenterY - MajorTickHeight * 0.5f));
		MajorTickLine.Add(FVector2f(ScreenX, CenterY + MajorTickHeight * 0.5f));
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(MajorTickLine),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * CompassLineColor * FLinearColor(1.0f, 1.0f, 1.0f, EdgeFade),
			true,
			1.5f
		);

		const FString CardinalStr(Entry.Label);
		const FVector2D TextSize = MeasureCachedText(CardinalStr, EffectiveCardinalFont);
		const FVector2D TextPos = FVector2D(ScreenX - TextSize.X * 0.5f, CenterY - MajorTickHeight * 0.5f - TextSize.Y - 2.0f);
		const FLinearColor TextColor = (Entry.bIsMajorCardinal ? CardinalTextColor : SubCardinalTextColor) * FLinearColor(1.0f, 1.0f, 1.0f, EdgeFade);

		FSlateDrawElement::MakeText(
			OutDrawElements,
			MaxLayerId + 1,
			AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextPos))),
			CardinalStr,
			EffectiveCardinalFont,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * TextColor
		);
	}

	MaxLayerId += 2;

	const FVector PlayerLoc = PlayerPawn->GetActorLocation();

	// 辅助 Lambda：绘制高程差箭头 (▲ / ▼)，按调用方指定 LayerId 避免被图标遮挡
	auto DrawElevationArrow = [&](int32 ArrowLayerId, const FVector2D& ScreenPos, const FVector2D& IconSize, float TargetZ, const FLinearColor& Color, float Alpha)
	{
		const float DeltaZ = TargetZ - PlayerLoc.Z;
		const float EffectiveThreshold = ElevationThreshold > 0.0f ? ElevationThreshold : 250.0f;
		if (FMath::Abs(DeltaZ) <= EffectiveThreshold) return;

		const bool bAbove = DeltaZ > EffectiveThreshold;
		const FVector2f ArrowCenter(
			static_cast<float>(ScreenPos.X),
			static_cast<float>(ScreenPos.Y + (bAbove ? (-IconSize.Y * 0.5f - 4.0f) : (IconSize.Y * 0.5f + 4.0f))));
		const float HalfW = 3.5f;
		const float HalfH = 3.0f;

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

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			ArrowLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(ArrowPoints),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * Color * FLinearColor(1.0f, 1.0f, 1.0f, Alpha),
			true,
			1.2f
		);
	};

	FGWM_TrackableId PrimaryTargetId;
	if (const UGWM_TrackingSubsystem* TrackingSub = GetWorld()->GetSubsystem<UGWM_TrackingSubsystem>())
	{
		PrimaryTargetId = TrackingSub->GetPrimaryTargetId();
	}

	const int32 TrackingRingLayerId = MaxLayerId + 5;

	// 辅助 Lambda：绘制主追踪目标外圈高亮脉冲光环
	auto DrawTrackingRing = [&](const FVector2D& ScreenPos, const FVector2D& IconSize)
	{
		const float Time = GetWorld()->GetTimeSeconds();
		const float Pulse = (FMath::Sin(Time * 3.5f) + 1.0f) * 0.5f;
		const float RingRadius = (FMath::Max(IconSize.X, IconSize.Y) * 0.5f) + 3.0f + Pulse * 3.0f;
		const int32 NumSegments = 16;
		const FVector2f CenterF(static_cast<float>(ScreenPos.X), static_cast<float>(ScreenPos.Y));
		TArray<FVector2f> RingPoints;
		RingPoints.Reserve(20);
		for (int32 i = 0; i <= NumSegments; ++i)
		{
			const float Angle = (static_cast<float>(i) / static_cast<float>(NumSegments)) * UE_TWO_PI;
			RingPoints.Add(CenterF + FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) * RingRadius);
		}

		FLinearColor PulsingColor = PrimaryTrackingRingColor;
		PulsingColor.A *= (0.5f + Pulse * 0.5f);

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			TrackingRingLayerId,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(RingPoints),
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * PulsingColor,
			true,
			1.8f
		);
	};

	// 3. 绘制普通 POI
	const TArray<TWeakObjectPtr<UGWM_MapPOIComponent>>& AllPOIs = MapSubsystem->GetRegisteredPOICache();
	for (const TWeakObjectPtr<UGWM_MapPOIComponent>& POIWeak : AllPOIs)
	{
		UGWM_MapPOIComponent* POI = POIWeak.Get();
		if (!POI || !POI->bShowOnMiniMap) continue;
		if (!UGWM_VisibilityQuery::IsPOIVisible(POI, MapSubsystem, PlayerLoc, EffectiveMaxPOIDistance)) continue;

		const FVector POILoc = POI->GetWorldLocation();
		const FVector Diff = POILoc - PlayerLoc;
		const float Dist2D = Diff.Size2D();
		if (Dist2D > EffectiveScaledDistance) continue;

		const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Diff.Y, Diff.X));
		const float DeltaYaw = FRotator::NormalizeAxis(AngleDeg - SmoothedYaw);
		if (FMath::Abs(DeltaYaw) > HalfFOV) continue;

		const float DistFraction = FMath::Clamp(Dist2D / EffectiveScaledDistance, 0.0f, 1.0f);
		const float Scale = FMath::Lerp(1.0f, MinPOIScale, DistFraction);
		const float EdgeFade = 1.0f - FMath::Square(DeltaYaw / HalfFOV);
		const float Alpha = FMath::Lerp(1.0f, MinPOIAlpha, DistFraction) * EdgeFade;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize * Scale;
		FLinearColor RenderColor = FLinearColor::White;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(POI->POIType);
			if (Config.IconBrush.GetResourceObject() != nullptr)
			{
				RenderBrush = &Config.IconBrush;
			}
			RenderSize = (Config.IconSize.IsNearlyZero() ? POIIconSize : Config.IconSize) * Scale;
			RenderColor = Config.IconColor;
		}

		const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
		const FVector2D IconPos = FVector2D(ScreenX - RenderSize.X * 0.5f, CenterY - RenderSize.Y * 0.5f);

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(IconPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor * FLinearColor(1.0f, 1.0f, 1.0f, Alpha)
		);

		DrawElevationArrow(MaxLayerId + 1, FVector2D(ScreenX, CenterY), RenderSize, POILoc.Z, RenderColor, Alpha);

		const bool bMatchesPOI = (PrimaryTargetId.StableId.IsValid() && POI->GetStablePOIId() == PrimaryTargetId.StableId) ||
			(!PrimaryTargetId.StableId.IsValid() && PrimaryTargetId.SemanticTag.IsValid() && POI->POIType.MatchesTagExact(PrimaryTargetId.SemanticTag));
		if (bMatchesPOI)
		{
			DrawTrackingRing(FVector2D(ScreenX, CenterY), RenderSize);
		}
	}

	// 3.1 绘制离线烘焙静态 POI
	for (const FGWM_BakedPOIEntry& Baked : MapSubsystem->GetBakedStaticPOIs())
	{
		if (!Baked.bShowOnMiniMap) continue;
		if (MapSubsystem->FindPOIByStableId(Baked.StablePOIId) != nullptr) continue;
		if (!UGWM_VisibilityQuery::IsBakedPOIVisible(Baked, MapSubsystem, 0.0f, false, PlayerLoc, EffectiveMaxPOIDistance)) continue;

		const FVector Diff = Baked.WorldLocation - PlayerLoc;
		const float Dist2D = Diff.Size2D();
		if (Dist2D > EffectiveScaledDistance) continue;

		const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Diff.Y, Diff.X));
		const float DeltaYaw = FRotator::NormalizeAxis(AngleDeg - SmoothedYaw);
		if (FMath::Abs(DeltaYaw) > HalfFOV) continue;

		const float DistFraction = FMath::Clamp(Dist2D / EffectiveScaledDistance, 0.0f, 1.0f);
		const float Scale = FMath::Lerp(1.0f, MinPOIScale, DistFraction);
		const float EdgeFade = 1.0f - FMath::Square(DeltaYaw / HalfFOV);
		const float Alpha = FMath::Lerp(1.0f, MinPOIAlpha, DistFraction) * EdgeFade;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize * Scale;
		FLinearColor RenderColor = FLinearColor::White;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Baked.POIType);
			if (Config.IconBrush.GetResourceObject() != nullptr)
			{
				RenderBrush = &Config.IconBrush;
			}
			RenderSize = (Config.IconSize.IsNearlyZero() ? POIIconSize : Config.IconSize) * Scale;
			RenderColor = Config.IconColor;
		}

		const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
		const FVector2D IconPos = FVector2D(ScreenX - RenderSize.X * 0.5f, CenterY - RenderSize.Y * 0.5f);

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(IconPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor * FLinearColor(1.0f, 1.0f, 1.0f, Alpha)
		);

		DrawElevationArrow(MaxLayerId + 1, FVector2D(ScreenX, CenterY), RenderSize, Baked.WorldLocation.Z, RenderColor, Alpha);

		const bool bMatchesBaked = (PrimaryTargetId.StableId.IsValid() && Baked.StablePOIId == PrimaryTargetId.StableId) ||
			(!PrimaryTargetId.StableId.IsValid() && PrimaryTargetId.SemanticTag.IsValid() && Baked.POIType.MatchesTagExact(PrimaryTargetId.SemanticTag));
		if (bMatchesBaked)
		{
			DrawTrackingRing(FVector2D(ScreenX, CenterY), RenderSize);
		}
	}

	// 3.2 绘制玩家自定义标记 (Custom Markers)
	for (const FGWM_CustomMarker& Marker : MapSubsystem->GetVisibleCustomMarkerCache())
	{
		const FVector MarkerWorldLoc = MapSubsystem->ConvertNormalized2DToWorld(Marker.Normalized2D, PlayerLoc.Z);
		const FVector Diff = MarkerWorldLoc - PlayerLoc;
		const float Dist2D = Diff.Size2D();
		if (Dist2D > EffectiveScaledDistance) continue;

		const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Diff.Y, Diff.X));
		const float DeltaYaw = FRotator::NormalizeAxis(AngleDeg - SmoothedYaw);
		if (FMath::Abs(DeltaYaw) > HalfFOV) continue;

		const float DistFraction = FMath::Clamp(Dist2D / EffectiveScaledDistance, 0.0f, 1.0f);
		const float Scale = FMath::Lerp(1.0f, MinPOIScale, DistFraction);
		const float EdgeFade = 1.0f - FMath::Square(DeltaYaw / HalfFOV);
		const float Alpha = FMath::Lerp(1.0f, MinPOIAlpha, DistFraction) * EdgeFade;

		const FSlateBrush* RenderBrush = &DefaultPOIBrush;
		FVector2D RenderSize = POIIconSize * Scale;
		FLinearColor RenderColor = FLinearColor::Yellow;

		if (DataAsset)
		{
			const FGWM_POIIconConfig& Config = DataAsset->GetIconConfig(Marker.IconTag);
			if (Config.IconBrush.GetResourceObject() != nullptr)
			{
				RenderBrush = &Config.IconBrush;
			}
			RenderSize = (Config.IconSize.IsNearlyZero() ? POIIconSize : Config.IconSize) * Scale;
			RenderColor = Config.IconColor;
		}
		if (MapSubsystem->IsCustomMarkerDimmedLocally(Marker.MarkerID))
		{
			RenderColor.A *= 0.22f;
		}

		const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
		const FVector2D IconPos = FVector2D(ScreenX - RenderSize.X * 0.5f, CenterY - RenderSize.Y * 0.5f);

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			MaxLayerId,
			AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(IconPos))),
			RenderBrush,
			ESlateDrawEffect::None,
			InWidgetStyle.GetColorAndOpacityTint() * RenderColor * FLinearColor(1.0f, 1.0f, 1.0f, Alpha)
		);

		if (PrimaryTargetId.StableId.IsValid() && Marker.MarkerID == PrimaryTargetId.StableId)
		{
			DrawTrackingRing(FVector2D(ScreenX, CenterY), RenderSize);
		}
	}

	// 4. 绘制任务追踪 POI (Quest POIs) — 最高层级，不裁剪迷雾
	if (UGWM_QuestTrackingSubsystem* QuestTracking = GetWorld()->GetSubsystem<UGWM_QuestTrackingSubsystem>())
	{
		for (const FGWM_QuestPOIEntry& QuestPOI : QuestTracking->GetQuestPOIs())
		{
			const FVector Diff = QuestPOI.WorldLocation - PlayerLoc;
			const float Dist2D = Diff.Size2D();
			if (Dist2D > EffectiveMaxPOIDistance * 1.5f) continue; // 任务感知距离适当放宽

			const float AngleDeg = FMath::RadiansToDegrees(FMath::Atan2(Diff.Y, Diff.X));
			const float DeltaYaw = FRotator::NormalizeAxis(AngleDeg - SmoothedYaw);
			if (FMath::Abs(DeltaYaw) > HalfFOV) continue;

			const float DistFraction = FMath::Clamp(Dist2D / (EffectiveMaxPOIDistance * 1.5f), 0.0f, 1.0f);
			const float Scale = FMath::Lerp(1.1f, MinPOIScale, DistFraction);
			const float EdgeFade = 1.0f - FMath::Square(DeltaYaw / HalfFOV);
			const float Alpha = FMath::Lerp(1.0f, MinPOIAlpha, DistFraction) * EdgeFade;

			const float ScreenX = CenterX + (DeltaYaw / HalfFOV) * CenterX;
			const FVector2D RenderSize = QuestPOIIconSize * Scale;
			const FVector2D IconPos = FVector2D(ScreenX - RenderSize.X * 0.5f, CenterY - RenderSize.Y * 0.5f);

			const FSlateBrush* RenderBrush = QuestPOIBrush.GetResourceObject() ? &QuestPOIBrush : FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				MaxLayerId + 2,
				AllottedGeometry.ToPaintGeometry(FVector2f(RenderSize), FSlateLayoutTransform(FVector2f(IconPos))),
				RenderBrush,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * QuestPOI.QuestColor * FLinearColor(1.0f, 1.0f, 1.0f, Alpha)
			);

			// 绘制任务阶段编号
			const FSlateFontInfo EffectiveQuestFont = (QuestNumberFont.HasValidFont() && QuestNumberFont.Size > 0)
				? QuestNumberFont
				: FCoreStyle::GetDefaultFontStyle("Bold", 9);
			const FString NumberStr = FString::FromInt(QuestPOI.QuestNumber);
			const FVector2D TextSize = MeasureCachedText(NumberStr, EffectiveQuestFont);
			const FVector2D TextPos = FVector2D(ScreenX - TextSize.X * 0.5f, CenterY - TextSize.Y * 0.5f);

			FSlateDrawElement::MakeText(
				OutDrawElements,
				MaxLayerId + 3,
				AllottedGeometry.ToPaintGeometry(FVector2f(TextSize), FSlateLayoutTransform(FVector2f(TextPos))),
				NumberStr,
				EffectiveQuestFont,
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * QuestNumberTextColor * FLinearColor(1.0f, 1.0f, 1.0f, Alpha)
			);

			// 任务高程箭头绘在任务图标与编号之上，避免被图标遮挡
			DrawElevationArrow(MaxLayerId + 4, FVector2D(ScreenX, CenterY), RenderSize, QuestPOI.WorldLocation.Z, QuestPOI.QuestColor, Alpha);

			const bool bMatchesSubTarget = PrimaryTargetId.StableId.IsValid() && QuestPOI.SubTargetId.IsValid() && (QuestPOI.SubTargetId == PrimaryTargetId.StableId);
			const bool bMatchesDynamicNPC = PrimaryTargetId.SemanticTag.IsValid() && QuestPOI.bIsDynamicNPCTarget && QuestPOI.NPCTag.IsValid() && QuestPOI.NPCTag.MatchesTagExact(PrimaryTargetId.SemanticTag);
			const bool bMatchesQuest = PrimaryTargetId.SemanticTag.IsValid() && QuestPOI.QuestTag.IsValid() && QuestPOI.QuestTag.MatchesTagExact(PrimaryTargetId.SemanticTag);
			if (bMatchesSubTarget || (!PrimaryTargetId.StableId.IsValid() && (bMatchesDynamicNPC || bMatchesQuest)))
			{
				DrawTrackingRing(FVector2D(ScreenX, CenterY), RenderSize);
			}
		}
	}

	OutDrawElements.PopClip();

	return MaxLayerId + 6;
}
