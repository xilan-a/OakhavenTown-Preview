// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"

class UTexture2D;

namespace SDQ::ItemAssetHelpers
{
	DECLARE_DELEGATE_RetVal_OneParam(FText, FSDQ_ResolveExternalItemName, const UObject*);

	/** 兼容保留的外部物品名解析单播委托（如 CookerBridgeModule 直接绑定）；多桥接场景推荐使用下方命名注册 API */
	SIMPLEDIALOGUE_QUEST_API extern FSDQ_ResolveExternalItemName GExternalItemNameResolver;

	/** 注册带命名生命周期管理的外部物品名称解析器（同 ProviderName 覆盖更新） */
	SIMPLEDIALOGUE_QUEST_API void RegisterExternalItemNameResolver(FName ProviderName, FSDQ_ResolveExternalItemName Resolver);

	/** 注销指定 ProviderName 的外部物品名称解析器 */
	SIMPLEDIALOGUE_QUEST_API void UnregisterExternalItemNameResolver(FName ProviderName);

	/** 清空所有已注册的命名外部物品名称解析器 */
	SIMPLEDIALOGUE_QUEST_API void ClearExternalItemNameResolvers();

	SIMPLEDIALOGUE_QUEST_API FGameplayTag ResolveItemTag(const UObject* ItemAsset);
	SIMPLEDIALOGUE_QUEST_API TSoftObjectPtr<UTexture2D> ResolveItemIconSoftPtr(const UObject* ItemAsset);
	SIMPLEDIALOGUE_QUEST_API UTexture2D* ResolveItemIcon(const UObject* ItemAsset);
	SIMPLEDIALOGUE_QUEST_API FText ResolveItemDisplayName(const UObject* ItemAsset, const FText& FallbackName = FText::GetEmpty());
}
