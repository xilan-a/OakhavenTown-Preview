// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"

class UFont;
class UMaterialInterface;

class FCGAS_ShowcaseFontUtils
{
public:
	static UFont* GetChineseFont();
	static UMaterialInterface* GetTranslucentTextMaterial();
	static void ApplyChineseFont(
		UTextRenderComponent* TextComp,
		float WorldSize = 20.0f,
		EHorizTextAligment HorizAlign = EHTA_Center,
		EVerticalTextAligment VertAlign = EVRTA_TextCenter);
	static void DestroyChineseFontWidget(UTextRenderComponent* TextComp);
};
