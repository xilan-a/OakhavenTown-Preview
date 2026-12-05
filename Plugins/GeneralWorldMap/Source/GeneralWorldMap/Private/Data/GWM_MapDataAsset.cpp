// Copyright @Xilan


#include "Data/GWM_MapDataAsset.h"

#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"

namespace
{
	UGWM_MapManagerSubsystem* ResolveMapSubsystemForAsset(const UGWM_MapDataAsset* Asset, const UObject* WorldContextObject)
	{
		if (IsValid(WorldContextObject))
		{
			UWorld* TargetWorld = Cast<UWorld>(const_cast<UObject*>(WorldContextObject));
			if (!TargetWorld && GEngine) TargetWorld = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull);
			if (!TargetWorld) TargetWorld = WorldContextObject->GetWorld();
			if (TargetWorld)
			{
				if (UGWM_MapManagerSubsystem* Subsystem = TargetWorld->GetSubsystem<UGWM_MapManagerSubsystem>()) return Subsystem;
			}
		}

		if (GEngine)
		{
			UGWM_MapManagerSubsystem* FallbackMatch = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (!World) continue;
				UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
				if (!Subsystem || Subsystem->GetMapDataAsset() != Asset) continue;
				if ((World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && !World->IsNetMode(NM_DedicatedServer)) return Subsystem;
				if (!FallbackMatch) FallbackMatch = Subsystem;
			}
			return FallbackMatch;
		}

		return nullptr;
	}
}

const FGWM_POIIconConfig& UGWM_MapDataAsset::GetIconConfig(const FGameplayTag& Tag) const
{
	FGameplayTag CurrentTag = Tag;
	while (CurrentTag.IsValid())
	{
		if (const FGWM_POIIconConfig* Config = POIIconConfigs.Find(CurrentTag)) return *Config;

		CurrentTag = CurrentTag.RequestDirectParent();
	}

	return DefaultIconConfig;
}

FText UGWM_MapDataAsset::GetRegionDisplayName(FGameplayTag RegionTag) const
{
	if (!RegionTag.IsValid()) return FText::GetEmpty();
	if (const FText* FoundName = RegionDisplayNames.Find(RegionTag)) return *FoundName;
	return FText::GetEmpty();
}

void UGWM_MapDataAsset::UpdateBakedPOIsNormalized2D()
{
	const FVector2D HalfSize = GlobalMapBounds.Extent;
	if (HalfSize.ContainsNaN() || GlobalMapBounds.Center.ContainsNaN() || HalfSize.X <= 1.0f || HalfSize.Y <= 1.0f) return;

	const FVector2D MinBounds = GlobalMapBounds.Center - HalfSize;
	const FVector2D MaxBounds = GlobalMapBounds.Center + HalfSize;
	for (FGWM_BakedPOIEntry& Baked : BakedStaticPOIs)
	{
		if (Baked.WorldLocation.ContainsNaN()) continue;
		const float U = FMath::GetMappedRangeValueClamped(FVector2D(MinBounds.Y, MaxBounds.Y), FVector2D(0.0f, 1.0f), Baked.WorldLocation.Y);
		const float V = FMath::GetMappedRangeValueClamped(FVector2D(MaxBounds.X, MinBounds.X), FVector2D(0.0f, 1.0f), Baked.WorldLocation.X);
		Baked.Normalized2D = FVector2D(U, V);
	}
}

#if WITH_EDITOR
void UGWM_MapDataAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	UpdateBakedPOIsNormalized2D();
}
#endif

void UGWM_MapDataAsset::PreloadTileTextures(const UObject* WorldContextObject)
{
	// 优先委托对应 World 的 MapManagerSubsystem 强引用托管，避免同步加载后因无 UPROPERTY 强引用被 GC 回收
	if (UGWM_MapManagerSubsystem* Subsystem = ResolveMapSubsystemForAsset(this, WorldContextObject))
	{
		Subsystem->PreloadTileTexturesForAsset(this);
		return;
	}

	for (const FGWM_MapTileConfig& TileConfig : MapTiles)
	{
		if (!TileConfig.TileTexture.IsNull() && !TileConfig.TileTexture.IsValid())
		{
			TileConfig.TileTexture.LoadSynchronous();
		}
	}
	if (!PlaceholderTileTexture.IsNull() && !PlaceholderTileTexture.IsValid())
	{
		PlaceholderTileTexture.LoadSynchronous();
	}
}

bool UGWM_MapDataAsset::ValidateDataAsset(TArray<FString>& OutValidationErrors) const
{
	OutValidationErrors.Reset();

	if (GlobalMapBounds.Extent.X <= 0.0f || GlobalMapBounds.Extent.Y <= 0.0f)
	{
		OutValidationErrors.Add(TEXT("GlobalMapBounds Extent must be strictly positive."));
	}

	for (const auto& Pair : RegionDisplayNames)
	{
		if (!Pair.Key.IsValid())
		{
			OutValidationErrors.Add(TEXT("RegionDisplayNames contains an empty or invalid GameplayTag."));
		}
	}

	for (int32 Index = 0; Index < MapTiles.Num(); ++Index)
	{
		const FGWM_MapTileConfig& Tile = MapTiles[Index];
		if (Tile.TileTexture.IsNull())
		{
			OutValidationErrors.Add(FString::Printf(TEXT("MapTiles[%d] has null TileTexture."), Index));
		}
		if (Tile.WorldExtent.X <= 0.0f || Tile.WorldExtent.Y <= 0.0f)
		{
			OutValidationErrors.Add(FString::Printf(TEXT("MapTiles[%d] WorldExtent must be strictly positive."), Index));
		}
	}

	for (const auto& Pair : POIIconConfigs)
	{
		if (!Pair.Key.IsValid())
		{
			OutValidationErrors.Add(TEXT("POIIconConfigs contains an empty or invalid GameplayTag."));
		}
	}

	TSet<FGameplayTag> SeenMarkerTags;
	for (const FGameplayTag& Tag : CustomMarkerOptions)
	{
		if (!Tag.IsValid())
		{
			OutValidationErrors.Add(TEXT("CustomMarkerOptions contains an invalid GameplayTag."));
		}
		else if (SeenMarkerTags.Contains(Tag))
		{
			OutValidationErrors.Add(FString::Printf(TEXT("CustomMarkerOptions contains duplicate tag: %s"), *Tag.ToString()));
		}
		SeenMarkerTags.Add(Tag);
	}

	if (TrackingArrivalDistance <= 0.0f)
	{
		OutValidationErrors.Add(TEXT("TrackingArrivalDistance must be strictly positive."));
	}

	if (IndicatorScreenEdgePadding.Left < 0.0f || IndicatorScreenEdgePadding.Top < 0.0f ||
		IndicatorScreenEdgePadding.Right < 0.0f || IndicatorScreenEdgePadding.Bottom < 0.0f)
	{
		OutValidationErrors.Add(TEXT("IndicatorScreenEdgePadding cannot have negative margins."));
	}

	TSet<FGuid> SeenBakedIds;
	for (int32 Index = 0; Index < BakedStaticPOIs.Num(); ++Index)
	{
		const FGWM_BakedPOIEntry& Baked = BakedStaticPOIs[Index];
		if (!Baked.StablePOIId.IsValid())
		{
			OutValidationErrors.Add(FString::Printf(TEXT("BakedStaticPOIs[%d] has invalid StablePOIId."), Index));
		}
		else if (SeenBakedIds.Contains(Baked.StablePOIId))
		{
			OutValidationErrors.Add(FString::Printf(TEXT("BakedStaticPOIs[%d] has duplicate StablePOIId: %s"), Index, *Baked.StablePOIId.ToString()));
		}
		SeenBakedIds.Add(Baked.StablePOIId);

		if (!Baked.POIType.IsValid())
		{
			OutValidationErrors.Add(FString::Printf(TEXT("BakedStaticPOIs[%d] has invalid POIType."), Index));
		}
	}

	return OutValidationErrors.Num() == 0;
}

void UGWM_MapDataAsset::RequestAsyncLoadTileTextures(TFunction<void()> OnComplete, const UObject* WorldContextObject)
{
	if (UGWM_MapManagerSubsystem* Subsystem = ResolveMapSubsystemForAsset(this, WorldContextObject))
	{
		if (Subsystem->GetMapDataAsset() == this)
		{
			Subsystem->RequestAsyncLoadTileTextures(MoveTemp(OnComplete));
			return;
		}
	}
	if (OnComplete) OnComplete();
}

bool UGWM_MapDataAsset::IsTileTextureLoaded(const FGWM_MapTileConfig& TileConfig, const UObject* WorldContextObject) const
{
	if (TileConfig.TileTexture.IsNull()) return false;

	if (const UGWM_MapManagerSubsystem* Subsystem = ResolveMapSubsystemForAsset(this, WorldContextObject))
	{
		if (WorldContextObject || Subsystem->GetMapDataAsset() == this) return Subsystem->IsTileTextureLoaded(TileConfig);
	}

	return TileConfig.TileTexture.IsValid();
}

bool UGWM_MapDataAsset::AreAllTilesLoaded(const UObject* WorldContextObject) const
{
	for (const FGWM_MapTileConfig& TileConfig : MapTiles)
	{
		if (!TileConfig.TileTexture.IsNull() && !IsTileTextureLoaded(TileConfig, WorldContextObject)) return false;
	}
	return true;
}

UTexture2D* UGWM_MapDataAsset::GetPlaceholderTexture(const UObject* WorldContextObject) const
{
	if (PlaceholderTileTexture.IsNull()) return nullptr;
	if (const UGWM_MapManagerSubsystem* Subsystem = ResolveMapSubsystemForAsset(this, WorldContextObject))
	{
		if (UTexture2D* CachedPlaceholder = Subsystem->GetLoadedPlaceholderTexture(PlaceholderTileTexture)) return CachedPlaceholder;
	}
	return PlaceholderTileTexture.Get();
}

UTexture2D* UGWM_MapDataAsset::GetLoadedTileTexture(const FGWM_MapTileConfig& TileConfig, const UObject* WorldContextObject) const
{
	if (TileConfig.TileTexture.IsNull()) return nullptr;

	if (const UGWM_MapManagerSubsystem* Subsystem = ResolveMapSubsystemForAsset(this, WorldContextObject))
	{
		if (WorldContextObject || Subsystem->GetMapDataAsset() == this) return Subsystem->GetLoadedTileTexture(TileConfig);
	}

	return TileConfig.TileTexture.Get();
}

void UGWM_MapDataAsset::CalculateGridTilePlacement(
	const FGWM_MapBounds& Bounds,
	int32 GridX,
	int32 GridY,
	int32 Col,
	int32 Row,
	FVector2D& OutTileCenter,
	FVector2D& OutTileExtent)
{
	const int32 ClampedGridX = FMath::Clamp(GridX, 1, 16);
	const int32 ClampedGridY = FMath::Clamp(GridY, 1, 16);
	const int32 ClampedCol = FMath::Clamp(Col, 0, ClampedGridX - 1);
	const int32 ClampedRow = FMath::Clamp(Row, 0, ClampedGridY - 1);

	// X 轴为北(上)->南(下)，对应 Row；Y 轴为西(左)->东(右)，对应 Col
	const float TileSpanX = (Bounds.Extent.X * 2.0f) / static_cast<float>(ClampedGridY);
	const float TileSpanY = (Bounds.Extent.Y * 2.0f) / static_cast<float>(ClampedGridX);
	OutTileExtent = FVector2D(TileSpanX * 0.5f, TileSpanY * 0.5f);

	const float MaxX = Bounds.Center.X + Bounds.Extent.X;
	const float MinY = Bounds.Center.Y - Bounds.Extent.Y;

	OutTileCenter = FVector2D(
		MaxX - (ClampedRow + 0.5f) * TileSpanX,
		MinY + (ClampedCol + 0.5f) * TileSpanY
	);
}
