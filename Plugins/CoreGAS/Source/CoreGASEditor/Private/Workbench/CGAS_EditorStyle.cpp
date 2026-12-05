// Copyright Cooker. All Rights Reserved.

#include "Workbench/CGAS_EditorStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Rendering/SlateRenderer.h"
#include "Framework/Application/SlateApplication.h"

TSharedPtr<FSlateStyleSet> FCGAS_EditorStyle::StyleInstance = nullptr;

void FCGAS_EditorStyle::Initialize()
{
	if (!StyleInstance.IsValid())
	{
		StyleInstance = MakeShareable(new FSlateStyleSet(GetStyleSetName()));
		StyleInstance->SetContentRoot(FPaths::EngineContentDir() / TEXT("Editor/Slate"));
		StyleInstance->SetCoreContentRoot(FPaths::EngineContentDir() / TEXT("Slate"));

		// 注册卡片背景与通用 Brush
		StyleInstance->Set("CoreGAS.CardBackground", new FSlateColorBrush(GetCardBackgroundColor()));
		StyleInstance->Set("CoreGAS.Accent", new FSlateColorBrush(GetAccentColor()));
		StyleInstance->Set("CoreGAS.Warning", new FSlateColorBrush(GetWarningColor()));
		StyleInstance->Set("CoreGAS.Success", new FSlateColorBrush(GetSuccessColor()));

		FSlateStyleRegistry::RegisterSlateStyle(*StyleInstance);
	}
}

void FCGAS_EditorStyle::Shutdown()
{
	if (StyleInstance.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleInstance);
		ensure(StyleInstance.IsUnique());
		StyleInstance.Reset();
	}
}

void FCGAS_EditorStyle::ReloadTextures()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().GetRenderer()->ReloadTextureResources();
	}
}

const ISlateStyle& FCGAS_EditorStyle::Get()
{
	if (!StyleInstance.IsValid())
	{
		Initialize();
	}
	return *StyleInstance;
}

FName FCGAS_EditorStyle::GetStyleSetName()
{
	static FName StyleSetName(TEXT("CoreGASEditorStyle"));
	return StyleSetName;
}

FLinearColor FCGAS_EditorStyle::GetAccentColor()
{
	return FLinearColor(0.12f, 0.45f, 0.95f, 1.0f); // 科技蓝
}

FLinearColor FCGAS_EditorStyle::GetSuccessColor()
{
	return FLinearColor(0.15f, 0.72f, 0.35f, 1.0f); // 翠绿
}

FLinearColor FCGAS_EditorStyle::GetWarningColor()
{
	return FLinearColor(0.92f, 0.58f, 0.12f, 1.0f); // 橙黄
}

FLinearColor FCGAS_EditorStyle::GetCardBackgroundColor()
{
	return FLinearColor(0.04f, 0.04f, 0.05f, 0.75f); // 半透暗底
}
