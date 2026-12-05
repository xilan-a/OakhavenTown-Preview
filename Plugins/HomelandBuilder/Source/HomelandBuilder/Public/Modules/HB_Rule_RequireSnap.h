// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Modules/HB_PlacementRule.h"
#include "Types/HB_SnapTypes.h"
#include "HB_Rule_RequireSnap.generated.h"

/**
 * 通用「下方/某方向必须有 Snap Provider」规则，替代旧的 UHBF_Rule_RequireSoil。
 *
 * 设计师在 BuildingAssetDefinition 上挂这个 Rule，配 RequiredSocketCategoryTag + AttachDirection +
 * SearchDistance。Validate 时通过 UHB_SnapRegistry 查找最近匹配 socket：
 *   - 命中 → bSuccess=true 且 ResolvedSnapTransform 被填为 socket 世界 transform；
 *     上层（PlacementValidation）把它冒泡到主结果；BuildAuthority/BuildMode 据此替换 RequestedTransform。
 *   - 未命中 → bSuccess=false (RuleRejected)，附带本地化错误文案。
 *
 * 对比旧 RequireSoil：
 *   - RequireSoil 只能要求 Soil 且方向写死「下方」；RequireSnap 通过 CategoryTag/Direction 通用化。
 *   - RequireSoil 与 FarmingSubsystem 强耦合；RequireSnap 仅依赖 HB Core 的 SnapRegistry。
 */
UCLASS(Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UHB_Rule_RequireSnap : public UBuildPlacementRuleBase
{
	GENERATED_BODY()

public:
	/**
	 * 必须匹配的 Provider socket CategoryTag（例如 HomelandBuilder.Surface.Soil / Wall / Table）。
	 * 留空时 Rule 会拒绝（避免误命中所有 Provider）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(Categories="HomelandBuilder"))
	FGameplayTag RequiredSocketCategoryTag;

	/** 附件期望基座所在方向（默认 Down，即基座在附件正下方）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	EHB_AttachDirection AttachDirection = EHB_AttachDirection::Down;

	/** 查询半径（cm）。RequestedTransform.Location 与 socket 距离不超过该值时视为候选。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap", meta=(ClampMin="1", UIMin="1"))
	float SearchDistance = 100.f;

	/** 自定义未匹配时的拒绝提示文案，留空时使用默认提示。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap")
	FText CustomRejectionMessage;

	virtual FBuildResult Evaluate(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const override;
};
