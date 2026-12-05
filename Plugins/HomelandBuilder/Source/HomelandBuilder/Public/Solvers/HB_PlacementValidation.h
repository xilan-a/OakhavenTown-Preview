// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_ParcelTypes.h"
#include "Modules/HB_PlacementRule.h"
#include "Types/HB_SnapTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HB_PlacementValidation.generated.h"

class AActor;
class UPrimitiveComponent;
class UWorld;

UENUM(BlueprintType)
enum class EBuildValidationStage : uint8
{
	Coarse,
	Medium,
	Fine
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildValidationStageResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本阶段是否被执行。三层校验中越后面的阶段在前面失败时可能跳过。"))
	bool bEvaluated = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本阶段是否通过。"))
	bool bPassed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本阶段的详细结果枚举（具体失败原因或 Valid）。"))
	EBuildValidationResult Result = EBuildValidationResult::Valid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本阶段的本地化文案（可直接显示在 UI 上）。"))
	FText Message;

	/** 见 FBuildResult::ResolvedSnapTransform。Stage 内若任一 Rule 输出 snap transform，会冒泡到此处。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	bool bResolvedSnapTransformValid = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FTransform ResolvedSnapTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FHB_SnapSocketHandle ResolvedSnapHandle;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildPlacementValidationResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="综合判定：当前位置是否允许放置。"))
	bool bCanPlace = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="综合判定的具体结果枚举（Valid 或最终失败原因）。"))
	EBuildValidationResult FinalResult = EBuildValidationResult::Invalid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="综合判定的本地化文案（可直接展示给玩家）。"))
	FText FinalMessage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="第一层校验：地皮边界、所有权等粗粒度检查的结果。"))
	FBuildValidationStageResult Coarse;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="第二层校验：模板插槽吸附、Tag 匹配等中粒度检查的结果。"))
	FBuildValidationStageResult Medium;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="资产级放置规则校验结果。"))
	FBuildValidationStageResult Rules;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="第三层校验：物理 Overlap / Sweep 等细粒度防穿插的结果。"))
	FBuildValidationStageResult Fine;

	/**
	 * 由 Snap 类规则（UHB_Rule_RequireSnap）输出的「应当应用的最终 transform」。
	 * BuildAuthorityService / BuildModeSubsystem 在 IsAllowed() 通过后，若此字段有效，
	 * 则用 ResolvedSnapTransform 替换原 RequestedTransform，再下推到 ServerAddItem。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	bool bResolvedSnapTransformValid = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FTransform ResolvedSnapTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder")
	FHB_SnapSocketHandle ResolvedSnapHandle;

	bool IsAllowed() const
	{
		return bCanPlace && FinalResult == EBuildValidationResult::Valid;
	}

	FBuildResult ToBuildResult() const
	{
		FBuildResult Result;
		Result.bSuccess = IsAllowed();
		Result.ValidationResult = FinalResult;
		Result.Message = FinalMessage;
		Result.bResolvedSnapTransformValid = bResolvedSnapTransformValid;
		Result.ResolvedSnapTransform = ResolvedSnapTransform;
		Result.ResolvedSnapHandle = ResolvedSnapHandle;
		return Result;
	}
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FBuildPlacementQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次校验所基于的地皮上下文（静态定义 + 运行时状态 + 世界 Transform）。"))
	FBuildPlacementContext PlacementContext;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本次放置请求的内容（资产、Transform、变体、目标插槽等）。"))
	FBuildPlacementRequest PlacementRequest;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所要放置资产的定义（用于读 FootprintSize / 插槽约束等）。"))
	TObjectPtr<UBuildingAssetDefinition> AssetDefinition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="校验所在的 World。Fine 阶段做物理查询时需要。"))
	TObjectPtr<UWorld> World = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物理查询时要忽略的 Actor（一般是 Ghost 预览本体）。"))
	TObjectPtr<AActor> IgnoredActor = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物理查询时要忽略的 Actor 列表（在 IgnoredActor 之上额外加）。"))
	TArray<TObjectPtr<AActor>> IgnoredActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="物理查询时要忽略的组件列表。"))
	TArray<TObjectPtr<UPrimitiveComponent>> IgnoredComponents;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="第一阶段已解析命中的 SnapSocket 句柄，用于避免重复遍历 SnapRegistry。"))
	FHB_SnapSocketHandle CachedSnapHandle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="预览/试摆位置的世界 Transform，用于物理 Sweep。"))
	FTransform PreviewTransform = FTransform::Identity;
};

/** 统一解析的已放置构件物理命中信息（同时兼容 Client/ListenServer 的 AHB_PlacedActorBase 与 DedicatedServer 的 HISM 实例）。 */
struct HOMELANDBUILDER_API FHB_ResolvedPlacedHit
{
	bool bIsPlacedObject = false;
	bool bIsHismInstance = false;
	FGuid ObjectId;
	FVector WorldLocation = FVector::ZeroVector;
	FQuat WorldRotation = FQuat::Identity;
	FVector FootprintSize = FVector::ZeroVector;
	const UBuildingAssetDefinition* AssetDefinition = nullptr;
	bool bIsFloor = false;
	bool bIsWall = false;
	bool bIsCeiling = false;
	bool bIsTable = false;
	bool bIsWallDecor = false;
	bool bIsTableDecor = false;
	bool bIsCeilingDecor = false;
};

UCLASS()
class HOMELANDBUILDER_API UHB_PlacementValidationLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	static FBuildPlacementValidationResult ValidatePlacement(const FBuildPlacementQuery& Query);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	static FBuildValidationStageResult ValidateCoarsePlacement(const FBuildPlacementQuery& Query);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	static FBuildValidationStageResult ValidateMediumPlacement(const FBuildPlacementQuery& Query);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	static FBuildValidationStageResult ValidateAssetPlacementRules(const FBuildPlacementQuery& Query);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder")
	static FBuildValidationStageResult ValidateFinePlacement(const FBuildPlacementQuery& Query);

	/** 统一解析物理命中的已放置构件类别（支持 Client/ListenServer 的 AHB_PlacedActorBase 与 DedicatedServer 的 AParcelRuntimeActor HISM 实例）。 */
	static bool ResolvePlacedHitKind(
		const AActor* HitActor,
		const UPrimitiveComponent* HitComp,
		int32 HitItemIndex,
		const UWorld* World,
		FHB_ResolvedPlacedHit& OutResolved);

	/** 判断命中对象是否可作为自由放置（非 RequireSnap 附着）构件的底部支撑面。 */
	static bool IsValidFreePlacementSupport(
		const AActor* Actor,
		const UPrimitiveComponent* Comp,
		bool bPlacingFloor = false,
		int32 HitItemIndex = INDEX_NONE,
		const UWorld* World = nullptr);
};
