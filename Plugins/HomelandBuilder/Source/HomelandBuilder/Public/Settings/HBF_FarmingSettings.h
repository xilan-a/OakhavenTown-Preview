// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "HBF_FarmingSettings.generated.h"

class UBuildingAssetDefinition;
class UHBF_FarmingRegistry;

/**
 * 项目级 Farming 配置。在 Project Settings → Plugins → HB Farming 中编辑。
 * 可将多个 FarmingRegistry DataAsset 注册到数组中，
 * FarmingSubsystem::Initialize 时自动加载并合并到一个聚合 Registry。
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="HB Farming"))
class HOMELANDBUILDER_API UHBF_FarmingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UHBF_FarmingSettings();

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	virtual FName GetSectionName() const override { return TEXT("HB Farming"); }

	static const UHBF_FarmingSettings* Get() { return GetDefault<UHBF_FarmingSettings>(); }

	/**
	 * 项目中所有的 FarmingRegistry DataAsset。
	 * FarmingSubsystem 初始化时会依次加载并将各表的 Plants / FertilizerEffects / WildSpawnRules 合并为一个聚合 Registry。
	 */
	UPROPERTY(EditAnywhere, Config, Category="Registry", meta=(ToolTip="所有 FarmingRegistry DataAsset。FarmingSubsystem 初始化时自动加载并合并注册。"))
	TArray<TSoftObjectPtr<UHBF_FarmingRegistry>> FarmingRegistries;

	/**
	 * 服务端允许玩家直接收获/拔除作物的最大距离（厘米）。
	 * 只使用服务器 Pawn 与权威布局记录的位置，绝不信任客户端坐标。
	 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Interaction",
		meta=(ClampMin="0.0", Units="cm",
			ToolTip="玩家直接收获或拔除作物的最大服务端校验距离。0 表示不限制，不建议联机使用。"))
	float PlantInteractionMaxDistance = 500.0f;

	/** 农耕交互检测通道。默认 ECC_Visibility。 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Interaction",
		meta=(ToolTip="农耕交互检测通道。"))
	TEnumAsByte<ECollisionChannel> InteractionTraceChannel = ECC_Visibility;

	/** 浇水工具物品 Tag。若配置，则手持该物品时才允许浇水；若未配置（Empty），则不限制手持物品。 */
	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Interaction",
		meta=(Categories="GameItems", ToolTip="浇水工具物品 Tag。若配置，则手持该物品时才允许浇水；若未配置（Empty），则不限制手持物品。"))
	FGameplayTag WateringCanTag;

	/** 开垦/锄地工具物品 Tag。若未配置（Empty），回退至 GameItems.Tools.Hoe。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Farming|Tools",
		meta = (Categories = "GameItems.Tools", ToolTip = "开垦/锄地工具物品 Tag。未配置时默认回退至 GameItems.Tools.Hoe。"))
	FGameplayTag HoeToolTag;

	/** 开垦/锄地生成的默认耕地建筑资产定义。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category = "Farming|Tools",
		meta = (ToolTip = "开垦/锄地生成的默认耕地建筑资产定义。"))
	TSoftObjectPtr<UBuildingAssetDefinition> DefaultSoilAsset;

	UPROPERTY(EditAnywhere, Config, BlueprintReadOnly, Category="Authoring", meta=(ToolTip="新生成作物资产的默认存放目录。"))
	FString DefaultPlantFolder = TEXT("/Game/HomelandBuilder/Farm/Plants");
};
