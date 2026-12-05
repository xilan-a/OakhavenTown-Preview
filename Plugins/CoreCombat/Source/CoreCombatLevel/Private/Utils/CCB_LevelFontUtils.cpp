// Copyright Cooker Game. All Rights Reserved.

#include "Utils/CCB_LevelFontUtils.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Font.h"
#include "Materials/MaterialInterface.h"
#include "UI/CCB_CombatStatusWidget.h"

UFont* FCCB_LevelFontUtils::GetChineseFont()
{
	return UCCB_CombatStatusWidget::GetChineseFont();
}

UMaterialInterface* FCCB_LevelFontUtils::GetTranslucentTextMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> CachedMat;
	if (CachedMat.IsValid()) return CachedMat.Get();

	UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultTextMaterialTranslucent.DefaultTextMaterialTranslucent"));
	CachedMat = Loaded;
	return Loaded;
}

void FCCB_LevelFontUtils::ApplyChineseFont(
	UTextRenderComponent* TextComp,
	float WorldSize,
	EHorizTextAligment HorizAlign,
	EVerticalTextAligment VertAlign)
{
	if (!TextComp) return;

	if (UMaterialInterface* Mat = GetTranslucentTextMaterial()) TextComp->SetTextMaterial(Mat);

	if (WorldSize > 0.0f)
	{
		TextComp->SetWorldSize(WorldSize);
		TextComp->SetHorizontalAlignment(HorizAlign);
		TextComp->SetVerticalAlignment(VertAlign);
	}

	UCCB_CombatStatusWidget::ApplyChinese3DText(TextComp, WorldSize);
}
