// Copyright @Xilan. Showcase Level & QA Testbed Font Utilities.

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"
#include "Fonts/SlateFontInfo.h"
#include "UObject/SoftObjectPtr.h"

class UFont;
class UMaterialInterface;

class GENERALWORLDMAPLEVEL_API FGWM_LevelFontUtils
{
public:
	/** 配置运行期 Slate 中文字体软引用（支持由 DataAsset 注入，避免仅依赖硬编码路径） */
	static void SetRuntimeChineseFontAsset(const TSoftObjectPtr<UFont>& InFontAsset);

	/** 获取运行期 Slate 中文字体（仅返回 EFontCacheType::Runtime 字体，绝不返回离线 SDF 字体；带失败负缓存与构造期拦截） */
	static UFont* GetRuntimeSlateChineseFont();

	/** 获取供 UTextRenderComponent 使用的离线 SDF 字体（带失败负缓存与构造期拦截） */
	static UFont* GetOfflineTextRenderFont();

	/** 向后兼容别名：返回运行期 Slate 中文字体（绝不再回退返回离线 RobotoDistanceField） */
	static UFont* GetSharedChineseFont();

	/** 获取共享半透明文字材质（带失败负缓存与构造期拦截） */
	static UMaterialInterface* GetTranslucentTextMaterial();

	/** 获取 3D WidgetComponent 半透明材质（带失败负缓存与构造期拦截） */
	static UMaterialInterface* GetWidget3DTranslucentMaterial();

	/** 基础配置 TextRenderComponent 属性（构造期与专用服安全跳过 LoadObject） */
	static void ConfigureTextLabel(
		UTextRenderComponent* TextComp,
		float WorldSize,
		EHorizTextAligment HorizAlign,
		const FColor& Color,
		EVerticalTextAligment VertAlign = EVRTA_TextCenter);

	/**
	 * 应用高保真中英双语 3D 文本渲染。
	 * 在非专用服且拥有 Slate 渲染器的运行期环境下，挂载手动重绘、按需尺寸的 3D UWidgetComponent
	 * 并使用 Runtime Slate 字体渲染，彻底避免显存爆炸、每帧重绘与离线 SDF 错喂 Slate；
	 * 在 DedicatedServer / 构造期 / 无头环境下自动安全降级。
	 */
	static void ApplyChineseFont(
		UTextRenderComponent* TextComp,
		float WorldSize = 24.0f,
		EHorizTextAligment HorizAlign = EHTA_Center,
		const FColor& Color = FColor::White,
		EVerticalTextAligment VertAlign = EVRTA_TextCenter);

	/** 通知已挂载在 TextComp 上的 3D WidgetComponent 立即执行一次手动重绘 */
	static void RequestTextRedraw(UTextRenderComponent* TextComp);

	/** 更新 3D 文本内容并触发关联 3D WidgetComponent 手动重绘 */
	static void SetChineseText(UTextRenderComponent* TextComp, const FText& NewText);
};
