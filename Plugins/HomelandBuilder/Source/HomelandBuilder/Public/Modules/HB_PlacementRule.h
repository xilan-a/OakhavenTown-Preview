// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_ParcelTypes.h"
#include "UObject/Object.h"
#include "HB_PlacementRule.generated.h"

class UWorld;

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildPlacementRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标地皮 Id（操作发生在哪个 Parcel）。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所要放置资产的 PrimaryAssetId（指向 UBuildingAssetDefinition）。"))
	FPrimaryAssetId AssetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次放置请求对应的对象 Id。普通新放置可为空；编辑重放置时用于让规则识别同一个对象。"))
	FPlacedObjectId ObjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="期望放置的世界 Transform。"))
	FBuildTransform RequestedTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="选用的变体位掩码。0 表示默认外观。"))
	int32 VariantBits = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="目标插槽名（仅 Medium 阶段使用，吸附到指定插槽）。NAME_None 表示自由放置。"))
	FName TargetSocketName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Socket", ToolTip="目标插槽 Tag，作为 Tag 级吸附约束。"))
	FGameplayTag TargetSocketTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="插槽吸附容差（厘米）。光标距离插槽小于此值时自动吸附。"))
	float SocketSnapTolerance = 100.f;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildPlacementContext
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次校验所基于的地皮静态定义（边界、所有权、允许模板等）。"))
	FParcelDefinition ParcelDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次校验所基于的地皮运行时状态（预算、修订号等）。"))
	FParcelRuntimeState RuntimeState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮在世界中的 Transform，用于把地皮局部坐标转到世界坐标。"))
	FTransform ParcelWorldTransform = FTransform::Identity;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder", meta=(ToolTip="本次校验所在的 World，仅运行时有效。资产级规则不要持久化此字段。"))
	TObjectPtr<UWorld> World = nullptr;
};

class HOMELANDBUILDER_API IPlacementRule
{
public:
	virtual ~IPlacementRule() = default;
	virtual FBuildResult Evaluate(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const = 0;
};

UCLASS(Abstract, Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UBuildPlacementRuleBase : public UObject, public IPlacementRule
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder")
	FBuildResult EvaluatePlacement(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const;

	virtual FBuildResult Evaluate(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const override;

protected:
	virtual FBuildResult EvaluatePlacement_Implementation(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const;
};
