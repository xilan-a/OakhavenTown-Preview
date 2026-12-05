// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "MGC_BlackjackTypes.generated.h"

/** 21点阶段 */
UENUM(BlueprintType)
enum class EMGC_BJPhase : uint8
{
	Betting     UMETA(DisplayName = "下注"),
	PlayerTurns UMETA(DisplayName = "玩家行动"),
	Dealer      UMETA(DisplayName = "庄家行动"),
	Over        UMETA(DisplayName = "结算")
};

/** 单个玩家视图（复制） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_BJPlayerView
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	TArray<int32> CardIds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	int32 Bet = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	bool bBust = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	bool bDoubled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	bool bBlackjack = false;

	/** 本局行动完毕（停牌/爆牌/双倍后） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	bool bDone = false;

	/** 净得分（结算后有效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|BJ")
	int32 Net = 0;
};
