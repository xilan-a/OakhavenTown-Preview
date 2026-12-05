// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "IHB_SoilComponent.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_SoilTarget : public UInterface
{
	GENERATED_BODY()
};

/**
 * 耕地对象可实现的接口。
 * 供 FarmingSubsystem 提取干燥/浇水 VariantBits、室外标记、水壶 Tag 与野生偏好标记，无需强依赖具体交互组件。
 */
class HOMELANDBUILDER_API IHB_SoilTarget
{
	GENERATED_BODY()

public:
	virtual int32 GetDryVariantBits() const { return 0; }
	virtual int32 GetWateredVariantBits() const { return 1; }
	virtual bool IsOutdoorSoil() const { return true; }
	virtual FGameplayTag GetWateringCanTag() const { return FGameplayTag(); }
	virtual bool IsWildSpawnPreferred() const { return false; }
};
