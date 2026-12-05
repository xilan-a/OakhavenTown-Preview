// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Modules/MGC_MinigameSettingSection.h"
#include "MGC_DDZSettingSection.generated.h"

/**
 * 《斗地主》设置分区：底分/倍数走引擎默认，本分区保留桌面表现与流程参数。
 */
UCLASS(EditInlineNew, BlueprintType)
class MINIGAMECOLLECTION_API UMGC_DDZSettingSection : public UMGC_MinigameSettingSection
{
	GENERATED_BODY()

public:
	UMGC_DDZSettingSection()
	{
		GameId = TEXT("DouDiZhu");
		DisplayName = FText::AsCultureInvariant(TEXT("斗地主"));
	}

	virtual FText GetSectionDescription() const override
	{
		return FText::AsCultureInvariant(TEXT("3 人 54 张：叫分定地主、王牌型压制、炸弹翻倍、春天加倍；桌面布局与自动开局参数。"));
	}

	virtual FText GetSectionSummary() const override
	{
		return FText::AsCultureInvariant(FString::Printf(TEXT("3 席位 · 座距 %.0fcm"), SeatRadius));
	}

	/** 席位半径（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|DDZ", meta = (ClampMin = "60.0"))
	float SeatRadius = 140.f;

	/** 手牌横排间距（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|DDZ", meta = (ClampMin = "1.0"))
	float HandSpacing = 6.2f;
};
