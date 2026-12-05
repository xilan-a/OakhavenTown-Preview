// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInterface.h"

/**
 * 演示关卡 3D 文本中文字体与材质规范化工具库
 * 解决原生 UTextRenderComponent 使用默认英文字体渲染中文产生缺字方框（Tofu 乱码）的问题
 */
class CORECOMBATLEVEL_API FCCB_LevelFontUtils
{
public:
	/** 获取项目中支持 CJK 字符集的高清矢量中文字体 */
	static UFont* GetChineseFont();

	/** 获取半透明文本渲染材质 */
	static UMaterialInterface* GetTranslucentTextMaterial();

	/** 将中文字体与半透明材质应用至指定 3D 文本组件 */
	static void ApplyChineseFont(
		UTextRenderComponent* TextComp,
		float WorldSize = -1.0f,
		EHorizTextAligment HorizAlign = EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment VertAlign = EVerticalTextAligment::EVRTA_TextCenter);
};
