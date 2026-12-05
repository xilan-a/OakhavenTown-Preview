// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "MGC_BlackjackSettingSection.generated.h"

/**
 * 《21点》设置分区：庄家 S17 补牌、BJ 3:2 走引擎默认；本分区保留下注与桌面布局参数。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_BlackjackSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_BlackjackSettingSection()
	{
		GameId = TEXT("Blackjack");
		DisplayName = FText::AsCultureInvariant(TEXT("21点"));
	}

	virtual FText GetSectionDescription() const override
	{
		return FText::AsCultureInvariant(TEXT("对庄玩法：BLACKJACK 3:2、庄家 S17 补牌、双倍加注；下注档位与桌面布局参数。"));
	}

	virtual FText GetSectionSummary() const override
	{
		return FText::AsCultureInvariant(FString::Printf(TEXT("5 席位 · 底注 %d · 档位 ×1/×2/×4"), MinBet));
	}

	/** 底注（下注 1 档） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ", meta = (ClampMin = "1"))
	int32 MinBet = 50;

	/** 席位半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ", meta = (ClampMin = "60.0"))
	float SeatRadius = 150.f;

	/** 手牌横排间距（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ", meta = (ClampMin = "1.0"))
	float HandSpacing = 8.0f;
};
