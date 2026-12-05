// Copyright @Cooker Dev

#pragma once

#include "AssetDefinitionDefault.h"
#include "AssetDefinition_UDSC.generated.h"

/** 双击“天空外观”资产：打开 UDSC 环境工作台。 */
UCLASS()
class UAssetDefinition_UDSC_SkyWeatherProfile final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};

/** 双击“气候”资产：打开 UDSC 环境工作台。 */
UCLASS()
class UAssetDefinition_UDSC_ClimateProfile final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};

/** 双击“日历”资产：打开 UDSC 环境工作台。 */
UCLASS()
class UAssetDefinition_UDSC_CalendarConfig final : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};
