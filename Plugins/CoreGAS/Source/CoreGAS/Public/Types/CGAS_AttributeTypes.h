// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CGAS_AttributeTypes.generated.h"

/**
 * 属性所支持的游戏逻辑后端 (WP3.1)
 */
UENUM(BlueprintType)
enum class ECGAS_AttributeBackend : uint8
{
	/** 仅用于 FullGAS 后端 (基于 ASC 与 AttributeSets) */
	Full UMETA(DisplayName = "FullGAS 专属"),

	/** 仅用于 SimGAS 后端 (基于 NPCComponent 轻量数值) */
	Sim UMETA(DisplayName = "SimGAS 专属"),

	/** 适用于双后端通用 (FullGAS 与 SimGAS 均可持有和映射) */
	Both UMETA(DisplayName = "双后端通用 (Both)")
};

/**
 * 属性在 UI 与工作台中的展示格式 (WP3.1)
 */
UENUM(BlueprintType)
enum class ECGAS_AttributeFormat : uint8
{
	/** 纯整数 (例如 100) */
	Integer UMETA(DisplayName = "整数 (100)"),

	/** 百分比 (例如 75%) */
	Percentage UMETA(DisplayName = "百分比 (75%)"),

	/** 保留一位小数 (例如 12.3) */
	OneDecimal UMETA(DisplayName = "一位小数 (12.3)"),

	/** 保留两位小数 (例如 12.34) */
	TwoDecimals UMETA(DisplayName = "两位小数 (12.34)"),

	/** 原始浮点数 */
	RawFloat UMETA(DisplayName = "原始浮点")
};

/**
 * 属性数值截断与范围保护策略 (WP3.1)
 */
UENUM(BlueprintType)
enum class ECGAS_AttributeClampPolicy : uint8
{
	/** 不限制范围 */
	None UMETA(DisplayName = "不截断"),

	/** 仅限制下限 (>= MinValue) */
	ClampMin UMETA(DisplayName = "限制下限 (>= Min)"),

	/** 仅限制上限 (<= MaxValue) */
	ClampMax UMETA(DisplayName = "限制上限 (<= Max)"),

	/** 双端限制 ([MinValue, MaxValue]) */
	ClampBoth UMETA(DisplayName = "双端限制 [Min, Max]")
};

/**
 * 属性的网络同步条件策略 (WP3.1)
 */
UENUM(BlueprintType)
enum class ECGAS_AttributeRepCondition : uint8
{
	/** 全局复制 (默认) */
	Replicated UMETA(DisplayName = "全局复制"),

	/** 仅复制给拥有者玩家 (COND_OwnerOnly) */
	OwnerOnly UMETA(DisplayName = "仅所有者 (OwnerOnly)"),

	/** 不复制 (仅服务端或本地模拟) */
	None UMETA(DisplayName = "不复制 (None)")
};

/**
 * 属性上限（如 MaxHealth / MaxStamina）变动时，对当前生效属性值的调整策略
 */
UENUM(BlueprintType)
enum class ECGAS_AttributeMaxChangePolicy : uint8
{
	/** 保持当前绝对数值不变（仅在当前值超过新上限时截断） */
	Keep UMETA(DisplayName = "保持绝对值 (Keep)"),

	/** 保持当前值与上限的百分比比例 (例如 50/100 在上限翻倍为 200 时自动调整为 100/200) */
	KeepRatio UMETA(DisplayName = "按比例缩放 (KeepRatio)"),

	/** 将增加的上限增量直接填充到当前值 (例如 50/100 在上限增加 50 变为 150 时当前值自动变为 100/150) */
	FillDelta UMETA(DisplayName = "增量填补 (FillDelta)")
};
