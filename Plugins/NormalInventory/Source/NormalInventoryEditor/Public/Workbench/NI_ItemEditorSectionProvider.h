// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/NI_ItemDefinition.h"

class SWidget;
class FDataValidationContext;

enum class ENI_ItemEditorSectionState : uint8
{
	Ready,
	Incomplete,
	Warning,
	Unavailable,
};

/** Small, non-owning snapshot displayed beside a section in the Item editor. */
struct NORMALINVENTORYEDITOR_API FNI_ItemEditorSectionStatus
{
	ENI_ItemEditorSectionState State = ENI_ItemEditorSectionState::Ready;
	FText Summary;
};

/**
 * Services supplied by the host toolkit. Providers never own the ItemDefinition
 * and never need to know the concrete toolkit type.
 */
struct NORMALINVENTORYEDITOR_API FNI_ItemEditorSectionContext
{
	TWeakObjectPtr<UNI_ItemDefinition> ItemDefinition;
	TFunction<void(UObject*)> TrackEditingObject;
	TFunction<void(UObject*)> UntrackEditingObject;
	TFunction<void()> RequestRefresh;
	bool bIsReadOnly = false;
};

/** Implemented by editor modules that contribute one focused Item page. */
class NORMALINVENTORYEDITOR_API INI_ItemEditorSectionProvider
{
public:
	virtual ~INI_ItemEditorSectionProvider() = default;

	virtual FName GetSectionId() const = 0;
	virtual FText GetDisplayName() const = 0;
	virtual FText GetDescription() const { return FText::GetEmpty(); }
	virtual int32 GetSortOrder() const { return 100; }

	/** Returns AssociatedDataAsset classes handled by this dedicated section to suppress duplicate generic tabs. */
	virtual void GetHandledAssetClasses(TArray<TSubclassOf<UDataAsset>>& OutClasses) const {}

	/** Optional cross-asset validation hook invoked by unified workbench validators. */
	virtual void ValidateSection(const UNI_ItemDefinition* InItemDef, FDataValidationContext& ValidationContext) const {}

	virtual FNI_ItemEditorSectionStatus GetStatus(
		const FNI_ItemEditorSectionContext& Context) const = 0;

	virtual TSharedRef<SWidget> BuildSectionWidget(
		const FNI_ItemEditorSectionContext& Context) = 0;
};

struct FPropertyAndParent;

/**
 * 统一的属性过滤器，供工作台各详情面板使用。
 * 隐藏 Guid、不可编辑属性、已废弃字段以及各页面传入的额外黑名单字段。
 */
class NORMALINVENTORYEDITOR_API FNI_ItemEditorPropertyFilter
{
public:
	static bool IsPropertyVisible(
		const struct FPropertyAndParent& PropertyAndParent,
		const TSet<FName>& AdditionalHiddenProperties = TSet<FName>());

	static bool IsPropertyVisible(
		const FProperty& Property,
		TConstArrayView<const FProperty*> ParentProperties = TConstArrayView<const FProperty*>(),
		const TSet<FName>& AdditionalHiddenProperties = TSet<FName>());
};

class UTexture2D;
struct FSlateBrush;

namespace NI_ItemEditorUI
{
	/** 从 Texture2D 动态创建或复用 FGCObject 托管的 SlateImageBrush（调用方需保证仅在当前帧渲染或尽快消费） */
	NORMALINVENTORYEDITOR_API const FSlateBrush* GetBrushForTexture(UTexture2D* Texture, const FVector2D& Size = FVector2D(32.0f, 32.0f));

	/** 从 Texture2D 动态创建或复用带强引用所有权的 SlateImageBrush，防止跨帧缓存驱逐悬空 */
	NORMALINVENTORYEDITOR_API TSharedPtr<FSlateBrush> GetBrushSharedForTexture(UTexture2D* Texture, const FVector2D& Size = FVector2D(32.0f, 32.0f));

	/**
	 * 创建一个带有边框和自适应居中 Icon 贴图的预览控件。
	 * 当 InTextureGetter 返回有效贴图时渲染该贴图并带有 ToolTip；未配置时显示友好占位提示。
	 */
	NORMALINVENTORYEDITOR_API TSharedRef<SWidget> MakeIconPreviewWidget(TAttribute<UTexture2D*> InTextureGetter, float Size = 32.0f);
}
