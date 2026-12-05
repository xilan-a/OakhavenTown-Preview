// Copyright @Xilan

#include "Workbench/SDQ_DataAssetThumbnailRenderer.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Data/SDQ_QuestAsset.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Interfaces/SDQ_ItemAssetInterface.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SDQ_DataAssetThumbnailRenderer)

static bool HasVisualizableTexture(const UObject* Object)
{
	if (!Object) return false;

	if (const USDQ_NPCDefinition* NPC = Cast<USDQ_NPCDefinition>(Object)) return !NPC->GetIconSoftPtr().IsNull();
	if (const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Object)) return !Quest->GetIconSoftPtr().IsNull();
	if (const UPrimaryDataAsset* PDA = Cast<UPrimaryDataAsset>(Object))
	{
		// Check soft/hard texture properties without triggering LoadSynchronous() during Content Browser enumeration.
		if (const FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(PDA->GetClass()->FindPropertyByName(TEXT("Icon"))))
		{
			if (SoftObjProp->PropertyClass && SoftObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass()))
			{
				const FSoftObjectPtr* SoftPtr = SoftObjProp->ContainerPtrToValuePtr<FSoftObjectPtr>(PDA);
				return SoftPtr && !SoftPtr->IsNull();
			}
		}
		if (const FObjectProperty* ObjProp = CastField<FObjectProperty>(PDA->GetClass()->FindPropertyByName(TEXT("Icon"))))
		{
			if (ObjProp->PropertyClass && ObjProp->PropertyClass->IsChildOf(UTexture2D::StaticClass())) return Cast<UTexture2D>(ObjProp->GetObjectPropertyValue_InContainer(PDA)) != nullptr;
		}
		if (PDA->GetClass()->ImplementsInterface(USDQ_ItemAssetInterface::StaticClass())) return ISDQ_ItemAssetInterface::Execute_SDQ_GetItemIcon(PDA) != nullptr;
	}
	return false;
}

static UTexture2D* ExtractTextureFromAsset(UObject* Object)
{
	if (!Object) return nullptr;

	if (const USDQ_NPCDefinition* NPC = Cast<USDQ_NPCDefinition>(Object)) return NPC->GetResolvedIcon();
	if (const USDQ_QuestAsset* Quest = Cast<USDQ_QuestAsset>(Object)) return Quest->GetResolvedIcon();
	if (const UPrimaryDataAsset* PDA = Cast<UPrimaryDataAsset>(Object)) return SDQ::ItemAssetHelpers::ResolveItemIcon(PDA);
	return nullptr;
}

void USDQ_DataAssetThumbnailRenderer::GetThumbnailSize(UObject* Object, float Zoom, uint32& OutWidth, uint32& OutHeight) const
{
	OutWidth = FMath::TruncToInt(Zoom * 128.0f);
	OutHeight = FMath::TruncToInt(Zoom * 128.0f);
}

bool USDQ_DataAssetThumbnailRenderer::CanVisualizeAsset(UObject* Object)
{
	return HasVisualizableTexture(Object);
}

void USDQ_DataAssetThumbnailRenderer::Draw(
	UObject* Object,
	int32 X,
	int32 Y,
	uint32 Width,
	uint32 Height,
	FRenderTarget* RenderTarget,
	FCanvas* Canvas,
	bool bAdditionalViewFamily)
{
	UTexture2D* Texture = ExtractTextureFromAsset(Object);
	if (!Texture || !Texture->GetResource() || !Canvas || Width == 0 || Height == 0) return;

	// 绘制半透明底托背景，提升浅色与透明 Icon 的辨识度
	if (UTexture2D* Checker = UThumbnailManager::Get().CheckerboardTexture)
	{
		if (Checker->GetResource())
		{
			Canvas->DrawTile(
				X, Y, Width, Height,
				0.0f, 0.0f, 4.0f, 4.0f,
				FLinearColor(0.15f, 0.15f, 0.15f, 0.9f),
				Checker->GetResource());
		}
	}

	// 按源贴图宽高比等比缩放居中绘制，避免竖向立绘或宽图标被强行拉伸变形
	const float TexWidth = static_cast<float>(FMath::Max(1, Texture->GetSizeX()));
	const float TexHeight = static_cast<float>(FMath::Max(1, Texture->GetSizeY()));
	const float TargetW = static_cast<float>(Width);
	const float TargetH = static_cast<float>(Height);
	const float Scale = FMath::Min(TargetW / TexWidth, TargetH / TexHeight);
	const float DrawW = TexWidth * Scale;
	const float DrawH = TexHeight * Scale;
	const float DrawX = static_cast<float>(X) + (TargetW - DrawW) * 0.5f;
	const float DrawY = static_cast<float>(Y) + (TargetH - DrawH) * 0.5f;

	FCanvasTileItem TileItem(
		FVector2D(DrawX, DrawY),
		Texture->GetResource(),
		FVector2D(DrawW, DrawH),
		FLinearColor::White);
	TileItem.BlendMode = SE_BLEND_Translucent;
	TileItem.Draw(Canvas);
}
