// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"

class FProperty;

/** 拖动某个参数时，视口应该看向哪里（对应元数据 UDSCFocus）。 */
enum class EUDSC_Focus : uint8
{
	None,
	SkyZenith,
	SkyHorizon,
	Sun,
	Moon,
	Ground,
	MidAir,
	Wide
};

/** 从 UPROPERTY 元数据读出的、工作台用来生成参数行的信息。 */
struct FUDSC_ParamMeta
{
	FText Label;
	FText ToolTip;
	FText HintLow;
	FText HintHigh;
	FString Unit;
	FString EditCondition;
	EUDSC_Focus Focus = EUDSC_Focus::None;
	bool bAdvanced = false;
	bool bCompass = false;

	bool bHasClampMin = false;
	bool bHasClampMax = false;
	double ClampMin = 0.0;
	double ClampMax = 1.0;
	double UIMin = 0.0;
	double UIMax = 1.0;

	bool HasFullClamp() const { return bHasClampMin && bHasClampMax; }

	static FUDSC_ParamMeta Read(const FProperty* Property);
	static EUDSC_Focus ParseFocus(const FString& Value);
};

namespace UDSC_WorkbenchColors
{
	/** 天气族别对应的色块颜色（调色板卡片、概率图、模拟条共用）。 */
	FLinearColor ForFamily(uint8 FamilyValue);
	FText FamilyLabel(uint8 FamilyValue);
}
