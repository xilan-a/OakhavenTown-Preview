// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "ThumbnailRendering/ThumbnailRenderer.h"
#include "SDQ_DataAssetThumbnailRenderer.generated.h"

class FCanvas;
class FRenderTarget;

/**
 * 针对 SDQ 相关 DataAsset（USDQ_NPCDefinition, USDQ_QuestAsset, UNI_ItemDefinition）的自定义缩略图渲染器。
 * 将 DataAsset 内部配置的 Icon 贴图直接绘制到内容浏览器与 Details 属性拾取器的缩略图槽位中，
 * 替换掉默认通用的 DataAsset 饼状类图标。
 */
UCLASS()
class USDQ_DataAssetThumbnailRenderer : public UThumbnailRenderer
{
	GENERATED_BODY()

public:
	virtual void GetThumbnailSize(UObject* Object, float Zoom, uint32& OutWidth, uint32& OutHeight) const override;
	virtual void Draw(UObject* Object, int32 X, int32 Y, uint32 Width, uint32 Height, FRenderTarget* RenderTarget, FCanvas* Canvas, bool bAdditionalViewFamily) override;
	virtual bool CanVisualizeAsset(UObject* Object) override;
};
