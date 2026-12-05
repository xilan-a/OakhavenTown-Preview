// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Components/HB_SnapProviderComponent.h"
#include "HB_PlacedBuildingElements.generated.h"

class UPrimitiveComponent;

/**
 * 演示/常用建造构件：地板 (Floor)
 * 提供地面中心吸附槽 (Surface.Floor) 以及四向墙体吸附槽 (Socket.Wall)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedFloor : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedFloor();
	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapProviderComponent> SnapProvider;
};

/**
 * 演示/常用建造构件：墙壁 (Wall)
 * 提供墙面前后吸附槽 (Surface.Wall) 以及顶部天花板吸附槽 (Socket.Ceiling)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedWall : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedWall();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** 室内建造遮挡剔除/半墙剖切：隐藏背向相机的外墙并使其对光标射线忽略，方便室内装修 (Stage 3-11) */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Wall")
	void SetCutawayHidden(bool bInCutawayHidden);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Wall")
	bool IsCutawayHidden() const { return bCutawayHidden; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapProviderComponent> SnapProvider;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Wall")
	bool bCutawayHidden = false;

private:
	/** 剖切隐藏前缓存的原始 ECC_Visibility 碰撞响应（含自身及直接挂饰的所有 PrimitiveComponent）。 */
	TMap<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse> SavedCutawayVisibilityResponses;
};

/**
 * 演示/常用建造构件：墙面装饰 (Wall Decor)
 * 必须吸附于墙壁表面 (Surface.Wall)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedWallDecor : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedWallDecor();
	virtual void OnConstruction(const FTransform& Transform) override;
};

/**
 * 演示/常用建造构件：桌子 (Table)
 * 提供桌面摆件槽 (Surface.Table) 以及餐椅槽 (Surface.Seat)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedTable : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedTable();
	virtual void OnConstruction(const FTransform& Transform) override;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapProviderComponent> SnapProvider;
};

/**
 * 演示/常用建造构件：桌面装饰 (Table Decor)
 * 必须吸附于桌面 (Surface.Table)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedTableDecor : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedTableDecor();
	virtual void OnConstruction(const FTransform& Transform) override;
};

/**
 * 演示/常用建造构件：天花板 (Ceiling)
 * 提供底面吊灯/吸顶饰品吸附槽 (Surface.Ceiling)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedCeiling : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedCeiling();
	virtual void OnConstruction(const FTransform& Transform) override;

	/** 室内建造遮挡剔除：隐藏天花板并使其对光标射线忽略，方便室内装修 (Stage 3-11) */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Ceiling")
	void SetCutawayHidden(bool bInCutawayHidden);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Ceiling")
	bool IsCutawayHidden() const { return bCutawayHidden; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Snap")
	TObjectPtr<UHB_SnapProviderComponent> SnapProvider;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Ceiling")
	bool bCutawayHidden = false;

private:
	/** 剖切隐藏前缓存的原始 ECC_Visibility 碰撞响应（含自身及直接挂饰的所有 PrimitiveComponent）。 */
	TMap<TWeakObjectPtr<UPrimitiveComponent>, ECollisionResponse> SavedCutawayVisibilityResponses;
};

/**
 * 演示/常用建造构件：天花板吊灯/吸顶饰品 (Ceiling Decor)
 * 必须吸附于天花板底面 (Surface.Ceiling)。
 */
UCLASS(BlueprintType, Blueprintable)
class HOMELANDBUILDER_API AHB_PlacedCeilingDecor : public AHB_PlacedActorBase
{
	GENERATED_BODY()

public:
	AHB_PlacedCeilingDecor();
	virtual void OnConstruction(const FTransform& Transform) override;
};
