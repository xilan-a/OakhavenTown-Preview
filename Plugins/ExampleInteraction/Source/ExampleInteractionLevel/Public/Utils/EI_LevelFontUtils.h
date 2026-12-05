// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"
#include "Types/EI_InteractableData.h"
#include "Fonts/SlateFontInfo.h"

class UFont;
class UMaterialInterface;
class UStaticMeshComponent;

class EXAMPLEINTERACTIONLEVEL_API FEI_LevelFontUtils
{
public:
	static UFont* GetChineseFont();
	static void ShutdownFontCache();
	static UMaterialInterface* GetTranslucentTextMaterial();
	static UMaterialInterface* GetBasicShapeMaterial();
	static FSlateFontInfo GetChineseSlateFont(int32 FontSize = 12);

	static void ApplyChineseFont(
		UTextRenderComponent* TextComp,
		float WorldSize = 24.0f,
		EHorizTextAligment HorizAlign = EHTA_Center,
		EVerticalTextAligment VertAlign = EVRTA_TextCenter);

	/** 轻量刷新已初始化的 3D 文本卡片内容与颜色，复用缓存 STextBlock 并调用 UE 5.9 RequestRenderUpdate() */
	static void RefreshChineseFontText(UTextRenderComponent* TextComp);

	/** 为任意 StaticMeshComponent 应用动态颜色，自动检索含 VectorParameter 的引擎材质，彻底解决全场灰色问题 */
	static void ApplyColorToMesh(UStaticMeshComponent* MeshComp, const FLinearColor& Color);

	/** 将枚举转换为直观的人话中文说明 */
	static FString PhaseToDisplayString(EEI_InteractionPhase Phase);
	static FString TriggerToDisplayString(EEI_InteractionTriggerType Trigger);
	static FString TypeToDisplayString(EEI_InteractionType Type);

	/** 生成可视化进度条或 QTE 游标刻度尺（例如 [░░░░▒▒██▲★██▒▒░░]），让玩家一眼看懂 B1/B2 怎么操作 */
	static FString BuildVisualProgressBar(
		EEI_InteractionType Type,
		float CurrentProgress,
		float WinStart = 0.4f,
		float WinEnd = 0.85f,
		float SweetStart = 0.6f,
		float SweetEnd = 0.7f,
		bool bIsNotifyQTE = false);
};
