// Copyright @Xilan

#include "UI/GWM_MapTileWidget.h"
#include "Components/Image.h"
#include "Data/GWM_MapDataAsset.h"
#include "Settings/GWM_MapSettings.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"

#define LOCTEXT_NAMESPACE "GWM_MapTileWidget"

UGWM_MapTileWidget::UGWM_MapTileWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CachedTileConfig.WorldExtent = FVector2D::ZeroVector;
}

void UGWM_MapTileWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bFogAnimationActive = false;
	bFogLabelCacheDirty = true;
	bFogLabelMeasuredWithRenderer = false;

	if (!ActiveConfigChangedHandle.IsValid())
	{
		ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MapTileWidget::HandleActiveConfigChanged);
	}

	if (CachedTileConfig.WorldExtent.X <= 0.f) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->OnRegionUnlocked.AddUniqueDynamic(this, &UGWM_MapTileWidget::HandleRegionUnlocked);
			Subsystem->OnUnlockedRegionsReplaced.AddUniqueDynamic(this, &UGWM_MapTileWidget::HandleUnlockedRegionsReplaced);
			Subsystem->OnTileTexturesLoaded.AddUniqueDynamic(this, &UGWM_MapTileWidget::RefreshTileTexture);
		}
	}

	if (!TileImage) return;

	RefreshFogState(true);
	RefreshTileTexture();
}

void UGWM_MapTileWidget::NativeDestruct()
{
	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (FogMaterialLoadHandle.IsValid())
	{
		FogMaterialLoadHandle->CancelHandle();
		FogMaterialLoadHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->OnRegionUnlocked.RemoveDynamic(this, &UGWM_MapTileWidget::HandleRegionUnlocked);
			Subsystem->OnUnlockedRegionsReplaced.RemoveDynamic(this, &UGWM_MapTileWidget::HandleUnlockedRegionsReplaced);
			Subsystem->OnTileTexturesLoaded.RemoveDynamic(this, &UGWM_MapTileWidget::RefreshTileTexture);
		}
	}
	Super::NativeDestruct();
}

void UGWM_MapTileWidget::ApplyFogVisuals()
{
	if (TileMaterialDynamic)
	{
		TileMaterialDynamic->SetScalarParameterValue(TEXT("FogAmount"), CurrentFogAmount);
		// 自定义迷雾材质生效时禁用叠层暗化，避免压毁自定义 Shader 输出
		if (TileImage) TileImage->SetColorAndOpacity(FLinearColor::White);
	}
	else if (TileImage)
	{
		TileImage->SetColorAndOpacity(FMath::Lerp(FLinearColor::White, FLinearColor(0.03f, 0.04f, 0.07f, 1.0f), CurrentFogAmount));
	}
}

void UGWM_MapTileWidget::RefreshTileTexture()
{
	if (!TileImage) return;

	bFogLabelCacheDirty = true;

	UTexture2D* TileTexture = nullptr;
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			TileTexture = Subsystem->GetLoadedTileTexture(CachedTileConfig);
			if (!TileTexture)
			{
				if (UGWM_MapDataAsset* DataAsset = Subsystem->GetMapDataAsset())
				{
					TileTexture = DataAsset->GetPlaceholderTexture(this);
				}
			}
		}
	}

	ApplyTileMaterial();

	if (TileMaterialDynamic)
	{
		if (TileTexture)
		{
			TileMaterialDynamic->SetTextureParameterValue(TEXT("BaseTileTexture"), TileTexture);
		}
	}
	else if (TileTexture)
	{
		TileImage->SetBrushFromTexture(TileTexture, false);
	}
	else if (TileImage->GetBrush().GetResourceObject() != nullptr)
	{
		// 回退纹理与材质均不可用时清空旧 Brush，防止残留失效资源
		TileImage->SetBrush(FSlateBrush());
	}

	ApplyFogVisuals();
}

void UGWM_MapTileWidget::InitializeTile(const FGWM_MapTileConfig& InConfig)
{
	RegionTag = InConfig.RegionTag;
	CachedTileConfig = InConfig;
	bFogLabelCacheDirty = true;
	bFogLabelMeasuredWithRenderer = false;

	if (!ActiveConfigChangedHandle.IsValid())
	{
		ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MapTileWidget::HandleActiveConfigChanged);
	}

	// 初始化解锁状态
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			RefreshFogState(true);

			// 注册解锁与异步纹理就绪事件
			Subsystem->OnRegionUnlocked.AddUniqueDynamic(this, &UGWM_MapTileWidget::HandleRegionUnlocked);
			Subsystem->OnUnlockedRegionsReplaced.AddUniqueDynamic(this, &UGWM_MapTileWidget::HandleUnlockedRegionsReplaced);
			Subsystem->OnTileTexturesLoaded.AddUniqueDynamic(this, &UGWM_MapTileWidget::RefreshTileTexture);
		}
	}

	RefreshTileTexture();
}

void UGWM_MapTileWidget::ApplyTileMaterial()
{
	if (!TileImage) return;

	UMaterialInterface* MaterialToApply = TileMaterial;
	if (!MaterialToApply)
	{
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				MaterialToApply = Subsystem->GetDefaultFogMaterial();
			}
		}
		if (!MaterialToApply)
		{
			const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
			if (!ActiveConfig.DefaultTileFogMaterial.IsNull())
			{
				// 禁止在 UI 刷新路径同步阻塞加载材质，优先取内存缓存，未就绪则发起异步流式加载
				MaterialToApply = ActiveConfig.DefaultTileFogMaterial.Get();
				if (!MaterialToApply && (!FogMaterialLoadHandle.IsValid() || FogMaterialLoadHandle->HasLoadCompleted()))
				{
					TWeakObjectPtr<UGWM_MapTileWidget> WeakThis(this);
					FStreamableManager& Streamable = UAssetManager::GetStreamableManager();
					FogMaterialLoadHandle = Streamable.RequestAsyncLoad(
						ActiveConfig.DefaultTileFogMaterial.ToSoftObjectPath(),
						[WeakThis]()
						{
							if (UGWM_MapTileWidget* StrongThis = WeakThis.Get())
							{
								StrongThis->FogMaterialLoadHandle.Reset();
								StrongThis->RefreshTileTexture();
							}
						});
				}
			}
		}
	}

	// 严格校验材质必须为 MD_UI 域且包含 BaseTileTexture 参数，避免空占位的默认材质覆盖底图纹理导致迷雾或切片丢失
	if (MaterialToApply)
	{
		const UMaterial* BaseMat = MaterialToApply->GetMaterial();
		UTexture* DummyTex = nullptr;
		const bool bIsValidUIMat = BaseMat && (BaseMat->MaterialDomain == MD_UI)
			&& MaterialToApply->GetTextureParameterValue(FHashedMaterialParameterInfo(TEXT("BaseTileTexture")), DummyTex);
		if (!bIsValidUIMat)
		{
			MaterialToApply = nullptr;
		}
	}

	if (MaterialToApply)
	{
		if (!TileMaterialDynamic || TileMaterialDynamic->Parent != MaterialToApply)
		{
			TileMaterialDynamic = UMaterialInstanceDynamic::Create(MaterialToApply, this);
			FSlateBrush TileBrush = TileImage->GetBrush();
			TileBrush.SetResourceObject(TileMaterialDynamic);
			TileBrush.DrawAs = ESlateBrushDrawType::Image;
			TileImage->SetBrush(TileBrush);
		}
	}
	else
	{
		if (TileMaterialDynamic)
		{
			TileMaterialDynamic = nullptr;
		}
		if (Cast<UMaterialInterface>(TileImage->GetBrush().GetResourceObject()) != nullptr)
		{
			TileImage->SetBrush(FSlateBrush());
		}
	}
}

void UGWM_MapTileWidget::HandleRegionUnlocked(FGameplayTag UnlockedRegionTag)
{
	if (!RegionTag.IsValid() || RegionTag != UnlockedRegionTag) return;

	// 已处于解锁终态或正在解锁过渡至 0 时，防止重复触发 OnTileUnlocked 蓝图事件
	if (FMath::IsNearlyZero(TargetFogAmount, 0.001f) && (FMath::IsNearlyZero(CurrentFogAmount, 0.001f) || bFogAnimationActive)) return;

	TargetFogAmount = 0.0f;
	bFogAnimationActive = true;
	OnTileUnlocked(); // 触发蓝图层事件，如需播放特效
}

void UGWM_MapTileWidget::HandleUnlockedRegionsReplaced()
{
	RefreshFogState(true);
}

void UGWM_MapTileWidget::HandleActiveConfigChanged()
{
	bFogLabelCacheDirty = true;
	RefreshFogState(false);
}

void UGWM_MapTileWidget::RefreshFogState(bool bInstant)
{
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	float NewTargetFogAmount = LockedFogAmount;
	if (!ActiveConfig.bEnableFogOfWar || !RegionTag.IsValid())
	{
		NewTargetFogAmount = 0.0f;
	}
	else if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			NewTargetFogAmount = Subsystem->IsRegionUnlocked(RegionTag) ? 0.0f : LockedFogAmount;
		}
	}

	// 若当前正在执行由 HandleRegionUnlocked 触发的迷雾消散动画，且目标值未变，则不要被同帧随后的 OnUnlockedRegionsReplaced 瞬间打断
	if (bFogAnimationActive && FMath::IsNearlyEqual(TargetFogAmount, NewTargetFogAmount, 0.001f)) return;

	TargetFogAmount = NewTargetFogAmount;
	if (bInstant || ActiveConfig.GlobalFogFadeSpeedScale <= 0.0f)
	{
		CurrentFogAmount = TargetFogAmount;
		bFogAnimationActive = false;
		ApplyFogVisuals();
	}
	else if (!FMath::IsNearlyEqual(CurrentFogAmount, TargetFogAmount, 0.001f))
	{
		bFogAnimationActive = true;
	}
}

void UGWM_MapTileWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!bFogAnimationActive) return;

	const float EffectiveFadeSpeed = FogFadeSpeed * FMath::Max(0.0f, UGWM_MapSettings::GetActiveConfig().GlobalFogFadeSpeedScale);

	if (!FMath::IsNearlyEqual(CurrentFogAmount, TargetFogAmount, 0.001f))
	{
		CurrentFogAmount = EffectiveFadeSpeed > 0.0f
			? FMath::FInterpTo(CurrentFogAmount, TargetFogAmount, InDeltaTime, EffectiveFadeSpeed)
			: TargetFogAmount;

		if (FMath::IsNearlyEqual(CurrentFogAmount, TargetFogAmount, 0.001f))
		{
			CurrentFogAmount = TargetFogAmount;
			bFogAnimationActive = false;
		}
	}
	else
	{
		CurrentFogAmount = TargetFogAmount;
		bFogAnimationActive = false;
	}

	// 动画收敛后再写入最终材质参数与颜色，彻底消除尾值残留
	ApplyFogVisuals();
}

void UGWM_MapTileWidget::EnsureFogLabelCache() const
{
	if (!bFogLabelCacheDirty && bFogLabelMeasuredWithRenderer) return;

	if (bFogLabelCacheDirty)
	{
		if (RegionTag.IsValid())
		{
			FText RegionDisplayText;
			if (UWorld* World = GetWorld())
			{
				if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
				{
					if (UGWM_MapDataAsset* DataAsset = Subsystem->GetMapDataAsset())
					{
						RegionDisplayText = DataAsset->GetRegionDisplayName(RegionTag);
					}
				}
			}

			if (RegionDisplayText.IsEmpty())
			{
				RegionDisplayText = FText::FromString(RegionTag.ToString());
			}

			CachedFogLabel = FText::Format(LOCTEXT("UnexploredRegionLabel", "[ 战争迷雾未解锁: {0} ]"), RegionDisplayText).ToString();
		}
		else
		{
			CachedFogLabel = LOCTEXT("UnexploredGenericLabel", "[ 战争迷雾未解锁 ]").ToString();
		}

		bFogLabelCacheDirty = false;
		bFogLabelMeasuredWithRenderer = false;
	}

	if (!bFogLabelMeasuredWithRenderer)
	{
		const FSlateFontInfo FogFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14);
		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
		{
			CachedFogLabelSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(CachedFogLabel, FogFont);
			bFogLabelMeasuredWithRenderer = true;
		}
		else
		{
			CachedFogLabelSize = FVector2D(static_cast<float>(CachedFogLabel.Len() * 8), 22.0f);
		}
	}
}

int32 UGWM_MapTileWidget::NativePaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	int32 MaxLayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	if (CurrentFogAmount > 0.01f)
	{
		const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
		if (LocalSize.X > 1.0f && LocalSize.Y > 1.0f)
		{
			MaxLayerId++;

			// 仅当无有效自定义迷雾 Shader 时绘制软件回退黑幕遮罩，避免三重叠加淹没自定义材质效果
			if (!TileMaterialDynamic)
			{
				const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
				const float ShroudAlpha = FMath::Clamp(CurrentFogAmount * 0.92f, 0.0f, 0.95f);
				const FLinearColor FogShroudColor(0.01f, 0.015f, 0.03f, ShroudAlpha);

				FSlateDrawElement::MakeBox(
					OutDrawElements,
					MaxLayerId,
					AllottedGeometry.ToPaintGeometry(FVector2f(LocalSize), FSlateLayoutTransform()),
					WhiteBrush,
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * FogShroudColor
				);
			}

			// 绘制迷雾区暗色分界边线 (UE 5.9 FVector2f 原生路径)
			TArray<FVector2f> BorderPts;
			BorderPts.Reserve(5);
			const float W = static_cast<float>(LocalSize.X);
			const float H = static_cast<float>(LocalSize.Y);
			BorderPts.Add(FVector2f(1.5f, 1.5f));
			BorderPts.Add(FVector2f(W - 1.5f, 1.5f));
			BorderPts.Add(FVector2f(W - 1.5f, H - 1.5f));
			BorderPts.Add(FVector2f(1.5f, H - 1.5f));
			BorderPts.Add(FVector2f(1.5f, 1.5f));

			FSlateDrawElement::MakeLines(
				OutDrawElements,
				MaxLayerId + 1,
				AllottedGeometry.ToPaintGeometry(),
				MoveTemp(BorderPts),
				ESlateDrawEffect::None,
				InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(0.35f, 0.55f, 0.85f, CurrentFogAmount * 0.65f),
				true,
				2.0f
			);

			// 大地图切片尺寸较大时在迷雾中心绘制未探索区域提示（使用缓存的格式化文本与测宽结果）
			if (LocalSize.X >= 180.0f && LocalSize.Y >= 180.0f && CurrentFogAmount > 0.25f)
			{
				EnsureFogLabelCache();
				const FSlateFontInfo FogFont = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14);
				const FVector2D TextPos((LocalSize.X - CachedFogLabelSize.X) * 0.5f, LocalSize.Y * 0.78f - CachedFogLabelSize.Y * 0.5f);
				FSlateDrawElement::MakeText(
					OutDrawElements,
					MaxLayerId + 2,
					AllottedGeometry.ToPaintGeometry(FVector2f(CachedFogLabelSize), FSlateLayoutTransform(FVector2f(TextPos))),
					CachedFogLabel,
					FogFont,
					ESlateDrawEffect::None,
					InWidgetStyle.GetColorAndOpacityTint() * FLinearColor(0.65f, 0.80f, 1.0f, CurrentFogAmount * 0.85f)
				);
			}
			MaxLayerId += 2;
		}
	}

	return MaxLayerId;
}

#undef LOCTEXT_NAMESPACE
