// Copyright @Xilan

#include "Solvers/GWM_VisibilityQuery.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Data/GWM_MapDataAsset.h"
#include "Settings/GWM_MapSettings.h"
#include "GameFramework/Actor.h"

namespace GWM_VisibilityQueryInternal
{
	static bool IsFiniteVector(const FVector& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y) && FMath::IsFinite(Vec.Z);
	}

	static bool IsFiniteVector2D(const FVector2D& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y);
	}

	static bool IsWithinDistance2D(
		const FVector& TargetLocation,
		const FVector& ObserverLocation,
		float MaxVisibleDistance,
		float GlobalDistanceScale)
	{
		if (!IsFiniteVector(TargetLocation) || !IsFiniteVector(ObserverLocation) || !FMath::IsFinite(MaxVisibleDistance)) return false;

		if (MaxVisibleDistance > 0.0f)
		{
			const double SafeScale = FMath::IsFinite(GlobalDistanceScale) ? FMath::Max(0.1, static_cast<double>(GlobalDistanceScale)) : 1.0;
			const double EffectiveMaxDistance = static_cast<double>(MaxVisibleDistance) * SafeScale;
			const double DistSquared2D = FVector::DistSquared2D(TargetLocation, ObserverLocation);
			if (!FMath::IsFinite(DistSquared2D) || DistSquared2D > FMath::Square(EffectiveMaxDistance)) return false;
		}

		return true;
	}

	static bool IsRegionVisibleForPOI(
		const FGameplayTag& RegionTag,
		bool bShowWhenUnrevealed,
		bool bCanFastTravel,
		const UGWM_MapManagerSubsystem* InMapManager,
		const FGWM_FeatureConfig& ActiveConfig)
	{
		if (!ActiveConfig.bEnableFogOfWar || bShowWhenUnrevealed || !RegionTag.IsValid()) return true;
		if (InMapManager->IsRegionUnlocked(RegionTag)) return true;

		const UGWM_MapDataAsset* DataAsset = InMapManager->GetMapDataAsset();
		const bool bAllowUndiscovered = ActiveConfig.bAllowFastTravelToUndiscoveredOverride || (IsValid(DataAsset) && DataAsset->bAllowFastTravelToUndiscovered);
		return bAllowUndiscovered && bCanFastTravel;
	}

	static bool IsPOITypeZoomVisible(
		const FGameplayTag& POIType,
		float CurrentZoom,
		const UGWM_MapManagerSubsystem* InMapManager)
	{
		if (!FMath::IsFinite(CurrentZoom)) return false;

		if (const UGWM_MapDataAsset* DataAsset = InMapManager->GetMapDataAsset())
		{
			if (IsValid(DataAsset) && !DataAsset->GetIconConfig(POIType).IsZoomVisible(CurrentZoom)) return false;
		}

		return true;
	}
}

bool UGWM_VisibilityQuery::EvaluateVisibility(const FGWM_POIVisibilityContext& Context)
{
	if (!GWM_VisibilityQueryInternal::IsFiniteVector(Context.POILocation)
		|| !GWM_VisibilityQueryInternal::IsFiniteVector(Context.ObserverLocation)
		|| !FMath::IsFinite(Context.MaxVisibleDistance))
	{
		return false;
	}

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();

	// 1. 区域迷雾检查：未解锁区域且未配置常显时隐藏
	if (ActiveConfig.bEnableFogOfWar && !Context.bShowWhenUnrevealed && Context.POIRegionTag.IsValid())
	{
		if (!Context.UnlockedRegions.Contains(Context.POIRegionTag)) return false;
	}

	// 2. 距离检查：指定最大可见距离时进行高精度 double 2D 水平距离评估
	return GWM_VisibilityQueryInternal::IsWithinDistance2D(
		Context.POILocation,
		Context.ObserverLocation,
		Context.MaxVisibleDistance,
		ActiveConfig.GlobalPOIVisibleDistanceScale);
}

bool UGWM_VisibilityQuery::IsPOIVisible(
	const UGWM_MapPOIComponent* InPOI,
	const UGWM_MapManagerSubsystem* InMapManager,
	const FVector& ObserverLocation,
	float MaxVisibleDistance)
{
	return IsPOIVisibleAtZoom(InPOI, InMapManager, 0.0f, false, ObserverLocation, MaxVisibleDistance);
}

bool UGWM_VisibilityQuery::IsPOIVisibleAtZoom(
	const UGWM_MapPOIComponent* InPOI,
	const UGWM_MapManagerSubsystem* InMapManager,
	float CurrentZoom,
	bool bApplySemanticZoom,
	const FVector& ObserverLocation,
	float MaxVisibleDistance)
{
	if (!IsValid(InPOI) || !IsValid(InMapManager)) return false;

	const AActor* Owner = InPOI->GetOwner();
	if (Owner && !IsValid(Owner)) return false;

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();

	// 1. 语义缩放检查（同时尊重 DataAsset 类型配置与单个 POI 组件配置）
	if (bApplySemanticZoom && ActiveConfig.bEnableSemanticZoomFiltering)
	{
		if (!FMath::IsFinite(CurrentZoom)) return false;
		if (!GWM_VisibilityQueryInternal::IsPOITypeZoomVisible(InPOI->POIType, CurrentZoom, InMapManager)) return false;
		if (!InPOI->IsZoomVisible(CurrentZoom)) return false;
	}

	// 2. 区域迷雾与 bAllowFastTravelToUndiscovered 统一判定（O(1) 查 TSet，避免拷贝数组）
	if (!GWM_VisibilityQueryInternal::IsRegionVisibleForPOI(
		InPOI->RegionTag,
		InPOI->bShowWhenUnrevealed,
		InPOI->bCanFastTravel,
		InMapManager,
		ActiveConfig))
	{
		return false;
	}

	// 3. 坐标有限性与高精度 2D 距离裁剪检查
	return GWM_VisibilityQueryInternal::IsWithinDistance2D(
		InPOI->GetWorldLocation(),
		ObserverLocation,
		MaxVisibleDistance,
		ActiveConfig.GlobalPOIVisibleDistanceScale);
}

bool UGWM_VisibilityQuery::IsBakedPOIVisible(
	const FGWM_BakedPOIEntry& InBakedPOI,
	const UGWM_MapManagerSubsystem* InMapManager,
	float CurrentZoom,
	bool bApplySemanticZoom,
	const FVector& ObserverLocation,
	float MaxVisibleDistance)
{
	if (!IsValid(InMapManager)) return false;
	if (!GWM_VisibilityQueryInternal::IsFiniteVector2D(InBakedPOI.Normalized2D)) return false;

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();

	// 1. 语义缩放检查（同时尊重 DataAsset 类型配置与烘焙条目自带区间）
	if (bApplySemanticZoom && ActiveConfig.bEnableSemanticZoomFiltering)
	{
		if (!FMath::IsFinite(CurrentZoom)) return false;
		if (!GWM_VisibilityQueryInternal::IsPOITypeZoomVisible(InBakedPOI.POIType, CurrentZoom, InMapManager)) return false;
		if (!InBakedPOI.IsZoomVisible(CurrentZoom)) return false;
	}

	// 2. 区域迷雾与 bAllowFastTravelToUndiscovered 统一判定
	if (!GWM_VisibilityQueryInternal::IsRegionVisibleForPOI(
		InBakedPOI.RegionTag,
		InBakedPOI.bShowWhenUnrevealed,
		InBakedPOI.bCanFastTravel,
		InMapManager,
		ActiveConfig))
	{
		return false;
	}

	// 3. 坐标有限性与高精度 2D 距离裁剪检查
	return GWM_VisibilityQueryInternal::IsWithinDistance2D(
		InBakedPOI.WorldLocation,
		ObserverLocation,
		MaxVisibleDistance,
		ActiveConfig.GlobalPOIVisibleDistanceScale);
}
