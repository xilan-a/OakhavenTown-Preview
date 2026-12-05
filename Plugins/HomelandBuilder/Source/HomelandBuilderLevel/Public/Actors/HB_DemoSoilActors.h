// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/HBF_SoilActor.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "HB_DemoSoilActors.generated.h"

class UHB_SnapSocketMarkerComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 演示关卡专属：四槽位种植箱 (Multi-Socket Planter Box)
 * C++ 构造函数直接配置 4 个独立 SingleExclusive Soil 插槽，支持权威复制与存档两阶段重建。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoPlanterBoxActor : public AHBF_SoilActor
{
	GENERATED_BODY()

public:
	AHB_DemoPlanterBoxActor();
	virtual void ApplySoilVisuals() override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker3;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> PlanterPad0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> PlanterPad1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> PlanterPad2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> PlanterPad3;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlanterPadMID0;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlanterPadMID1;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlanterPadMID2;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlanterPadMID3;
};

/**
 * 演示关卡专属：金水壶专属耕地 (WateringCanTag = GameItems.Tools.GoldenWateringCan)
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoGoldenSoilActor : public AHBF_SoilActor
{
	GENERATED_BODY()

public:
	AHB_DemoGoldenSoilActor();
	virtual void ApplySoilVisuals() override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> CornerPost0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> CornerPost1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> CornerPost2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> CornerPost3;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CornerPostMID0;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CornerPostMID1;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CornerPostMID2;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CornerPostMID3;
};

/**
 * 演示关卡专属：室内温室耕地 (bIsOutdoor = false)
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoGreenhouseSoilActor : public AHBF_SoilActor
{
	GENERATED_BODY()

public:
	AHB_DemoGreenhouseSoilActor();
	virtual void ApplySoilVisuals() override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> FramePost0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> FramePost1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> FramePost2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Visual")
	TObjectPtr<UStaticMeshComponent> FramePost3;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FramePostMID0;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FramePostMID1;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FramePostMID2;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FramePostMID3;
};

/**
 * 演示关卡专属：野生作物自然生成专用耕地 (bWildSpawnPreferred = true)
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoWildSoilActor : public AHBF_SoilActor
{
	GENERATED_BODY()

public:
	AHB_DemoWildSoilActor();
};

/**
 * 演示关卡专属：带 4 个优先级与旋转自由度标记槽的测试底座桌 (Zone 2 Pedestal)
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDERLEVEL_API AHB_DemoPedestalTableActor : public AHB_PlacedTable
{
	GENERATED_BODY()

public:
	AHB_DemoPedestalTableActor();

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker2;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapSocketMarkerComponent> Marker3;
};
