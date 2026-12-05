// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_FloorTypes.h"
#include "MGC_FloorSettingSection.generated.h"

/**
 * 《地板消失》设置分区：流程/地砖/延迟/玩家移动全部可调。
 * GameMode 加载后写回场地竞技场的 Config（复制唯一源通道不变）。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_FloorSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_FloorSettingSection()
	{
		GameId = TEXT("Floor");
		DisplayName = FText::AsCultureInvariant(TEXT("地板消失"));
	}

	virtual FText GetSectionDescription() const override
	{
		return FText::AsCultureInvariant(TEXT("开局倒计时、地砖消失延迟、猝死模式与玩家移动参数；写回竞技场 Config 复制源。"));
	}

	virtual FText GetSectionSummary() const override
	{
		return FText::AsCultureInvariant(FString::Printf(TEXT("半径 %d 环 · 倒计时 %.1fs"), Config.GridRadius, Config.Countdown));
	}

	/** 比赛配置（默认值与内置默认一致） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	FMGC_FloorConfig Config;
};
