// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/TextRenderComponent.h"

class UDataTable;
class UFont;
class UMaterial;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UStaticMesh;
class UWidgetComponent;
class STextBlock;

/**
 * SDQ Proving Ground 3D 文本中文字体规范化与 UMG 3D 悬浮看板工具库。
 * 彻底解决虚幻引擎原生 UTextRenderComponent 无法渲染 Slate Runtime 矢量中文字体而导致的豆腐块（Tofu）或隐形问题。
 */
class SIMPLEDIALOGUE_QUESTLEVEL_API FSDQ_ShowcaseFontUtils
{
public:
	/** 获取插件/项目中支持 CJK 字符集的高清矢量中文字体 */
	static UFont* GetChineseFont();

	/** 获取半透明文本渲染材质 */
	static UMaterialInterface* GetTranslucentTextMaterial();

	/** 获取 3D Widget 半透明渲染材质 */
	static UMaterialInterface* GetWidget3DTranslucentMaterial();

	/** 获取主颜色材质 M_SDQ_Master（纯只读加载，不触发编辑器修改或写盘） */
	static UMaterial* GetMasterMaterial();

	/** 获取基础立方体静态网格体（来自 GameMode CDO 软引用） */
	static UStaticMesh* GetBasicCubeMesh();

	/**
	 * 获取或动态构建基于 NotoSansSC-Black_Font 的完整富文本样式表（UDataTable）。
	 * 生命周期托管在 FSimpleDialogue_QuestLevelModule::TStrongObjectPtr，ShutdownModule 时自动释放。
	 */
	static UDataTable* GetOrCreateChineseRichTextStyleSet();

	/** 模块卸载时清理所有弱引用资源缓存 */
	static void ClearCachedResources();

	/**
	 * 将中文字体与 3D Slate 看板挂载至指定 UTextRenderComponent 的同级父节点。
	 * 按目标组件名精准查重（绝不误删同 Actor 其他 3D 文本组件），并可选输出 STextBlock 句柄用于轻量增量更新。
	 */
	static UWidgetComponent* ApplyChineseFont(
		UTextRenderComponent* TextComp,
		float WorldSize = -1.0f,
		EHorizTextAligment HorizAlign = EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment VertAlign = EVerticalTextAligment::EVRTA_TextCenter,
		const FVector2D& CustomDrawSize = FVector2D::ZeroVector,
		float CustomScale = -1.0f,
		const FVector2D& CustomPivot = FVector2D(-1.0f, -1.0f),
		float WrapTextAt = 0.0f,
		const FText& TextOverride = FText::GetEmpty(),
		TSharedPtr<STextBlock>* OutTextBlock = nullptr);

	/** 为 PrimitiveComponent 应用动态颜色材质并返回生成的 UMaterialInstanceDynamic（纯 Runtime，无任何编辑器写盘副作用） */
	static UMaterialInstanceDynamic* ApplyMeshColor(UPrimitiveComponent* MeshComp, const FLinearColor& Color);

#if WITH_EDITOR
	/** 仅供显式编辑器工具（如 MapSetup）调用：补齐 M_SDQ_Master 的 Color 参数并落盘 */
	static UMaterial* EnsureMasterMaterialAssetSaved();
#endif
};
