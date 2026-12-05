// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

class UFont;

/**
 * NormalInventory 运行时中文字体与 Slate 字体样式辅助工具。
 * 自动构建带 NotoSansSC-Black 与 DroidSansFallback 的 Runtime Composite Font，
 * 避免 FCoreStyle 默认 Roboto 字体缺字导致的乱码 [?] 方框。
 */
struct NORMALINVENTORY_API FNI_FontUtils
{
	/** 获取带完整 CJK 字形回退链的运行时字体对象 */
	static UFont* GetChineseFont();

	/** 构建指定字号与字重（Default / Regular / Bold）的 FSlateFontInfo */
	static FSlateFontInfo MakeFontInfo(int32 Size, FName Typeface = TEXT("Regular"));

	/** 模块卸载时释放内部临时字体的 RootSet 标记与缓存状态 */
	static void Shutdown();
};
