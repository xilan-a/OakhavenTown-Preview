// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "SDQ_ItemAssetInterface.generated.h"

class UTexture2D;

UINTERFACE(MinimalAPI, BlueprintType)
class USDQ_ItemAssetInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 物品资产抽象接口。
 * 允许 SDQ 任务与对话系统操作任意外部物品资产（如 UNI_ItemDefinition 或其他背包插件的 DataAsset），
 * 实现与具体背包插件的完全解耦。
 */
class SIMPLEDIALOGUE_QUEST_API ISDQ_ItemAssetInterface
{
	GENERATED_BODY()

public:
	/** 获取该资产绑定的 GameplayTag */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Item")
	FGameplayTag SDQ_GetItemTag() const;
	virtual FGameplayTag SDQ_GetItemTag_Implementation() const { return FGameplayTag(); }

	/** 获取物品本地化显示名称 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Item")
	FText SDQ_GetItemDisplayName() const;
	virtual FText SDQ_GetItemDisplayName_Implementation() const { return FText::GetEmpty(); }

	/** 获取物品图标纹理 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Narrative|Item")
	UTexture2D* SDQ_GetItemIcon() const;
	virtual UTexture2D* SDQ_GetItemIcon_Implementation() const { return nullptr; }
};
