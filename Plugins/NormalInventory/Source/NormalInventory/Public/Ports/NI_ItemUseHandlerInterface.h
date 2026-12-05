// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "Types/NI_ItemManifest.h"
#include "NI_ItemUseHandlerInterface.generated.h"

class AActor;

UINTERFACE(MinimalAPI, BlueprintType, meta = (CannotImplementInterfaceInBlueprint))
class UNI_ItemUseHandlerInterface : public UInterface
{
	GENERATED_BODY()
};

class NORMALINVENTORY_API INI_ItemUseHandlerInterface
{
	GENERATED_BODY()

public:
	/**
	 * 验证指定使用者当前是否可以使用该物品。
	 * @param User 使用者 Actor
	 * @param Manifest 物品数据快照
	 * @param OutFailureTag 若不可使用，输出失败原因标签 (Categories="NI.ItemUse.Failure")
	 */
	virtual bool CanUseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) const = 0;

	/**
	 * 执行物品主动使用逻辑（如应用药水效果、触发卷轴技能）。
	 * @param User 使用者 Actor
	 * @param Manifest 物品数据快照
	 * @param OutFailureTag 若使用失败，输出失败原因标签
	 * @return 是否成功消耗并生效
	 */
	virtual bool UseItem(AActor* User, const FNI_ItemManifest& Manifest, FGameplayTag& OutFailureTag) = 0;
};
