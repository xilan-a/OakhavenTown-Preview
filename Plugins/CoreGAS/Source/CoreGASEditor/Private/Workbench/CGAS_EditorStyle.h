// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

/**
 * CoreGAS 编辑器模块公共 Slate 样式集 (WP2.6)
 * 提供工作台、卡片、Badge 胶囊、高亮等共享 UI 样式。
 */
class FCGAS_EditorStyle
{
public:
	static void Initialize();
	static void Shutdown();
	static void ReloadTextures();

	static const ISlateStyle& Get();
	static FName GetStyleSetName();

	// 常用快捷色板
	static FLinearColor GetAccentColor();
	static FLinearColor GetSuccessColor();
	static FLinearColor GetWarningColor();
	static FLinearColor GetCardBackgroundColor();

private:
	static TSharedPtr<FSlateStyleSet> StyleInstance;
};
