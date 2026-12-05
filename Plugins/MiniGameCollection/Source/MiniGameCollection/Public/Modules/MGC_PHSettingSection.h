// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_PHTypes.h"
#include "MGC_PHSettingSection.generated.h"

class UStaticMesh;

/**
 * 《物品躲猫猫》设置分区：流程/战斗/变身血量映射（FMGC_PHConfig）
 * + 默认道具场（数量/半径/网格池/缩放池）+ 队伍移速。
 * 出现在 UMGC_MinigameSettings 合集的 Sections 工作台里，策划按段配置。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_PHSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_PHSettingSection();

	virtual FText GetSectionDescription() const override;
	virtual FText GetSectionSummary() const override;

	/** 比赛规则配置（默认值与内置默认一致） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	FMGC_PHConfig Config;

	/** 无道具场地图时自动生成的道具数量（环 + 内圈散布） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt", meta = (ClampMin = "0"))
	int32 NumDefaultProps = 24;

	/** 默认道具场外圈半径（厘米；内圈在其内部散布） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt", meta = (ClampMin = "100.0"))
	float PropRingRadius = 900.f;

	/** 猎人移速（进猎杀期后应用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt", meta = (ClampMin = "0.0"))
	float HunterMoveSpeed = 600.f;

	/** 伪装者移速 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt", meta = (ClampMin = "0.0"))
	float PropMoveSpeed = 450.f;

	/**
	 * 道具场网格池（与 PropScales 平行取下标；空数组回退引擎 Cube）。
	 * 用引擎/地图内已存在的静态网格软引用，两端 LoadSynchronous 即得同一外观。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TArray<TSoftObjectPtr<UStaticMesh>> PropMeshes;

	/** 道具场缩放池（与 PropMeshes 一一对应；空数组回退等比 1） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|PropHunt")
	TArray<FVector> PropScales;
};
