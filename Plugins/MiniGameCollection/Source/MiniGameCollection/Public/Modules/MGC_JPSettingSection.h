// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "Types/MGC_JPTypes.h"
#include "MGC_JPSettingSection.generated.h"

/**
 * 《小丑扑克》设置分区：盲注序列/小丑目录/商店参数走 Config，本分区保留规则配置与桌面布局参数。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_JPSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_JPSettingSection();

	virtual FText GetSectionDescription() const override;

	virtual FText GetSectionSummary() const override;

	/** 规则配置（盲注序列 + 小丑目录 + 手牌/商店/利息参数） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP")
	FMGC_JPConfig Config;

	/** 席位半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP", meta = (ClampMin = "60.0"))
	float SeatRadius = 170.f;

	/** 手牌横排间距（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP", meta = (ClampMin = "1.0"))
	float HandSpacing = 8.2f;
};
