// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "MGC_DDZTypes.generated.h"

/** 斗地主牌型 */
UENUM(BlueprintType)
enum class EMGC_DDZCombo : uint8
{
	None				 UMETA(DisplayName = "无效"),
	Single				 UMETA(DisplayName = "单张"),
	Pair				 UMETA(DisplayName = "对子"),
	Triple				 UMETA(DisplayName = "三张"),
	TripleWithSingle	 UMETA(DisplayName = "三带一"),
	TripleWithPair		 UMETA(DisplayName = "三带对"),
	Straight			 UMETA(DisplayName = "顺子"),
	PairStraight		 UMETA(DisplayName = "连对"),
	Airplane			 UMETA(DisplayName = "飞机"),
	AirplaneWithSingles  UMETA(DisplayName = "飞机带单"),
	AirplaneWithPairs	 UMETA(DisplayName = "飞机带对"),
	FourWithTwoSingles	 UMETA(DisplayName = "四带二"),
	FourWithTwoPairs	 UMETA(DisplayName = "四带两对"),
	Bomb				 UMETA(DisplayName = "炸弹"),
	Rocket				 UMETA(DisplayName = "王炸")
};

/** 一次出牌的牌型描述（压牌比较键：同型同长比主权） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_DDZPlay
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|DDZ")
	EMGC_DDZCombo Type = EMGC_DDZCombo::None;

	/** 主权重：单/对/三/炸=牌权；顺子/连对=最大牌权；飞机=最大三张权 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|DDZ")
	int32 MainWeight = 0;

	/** 顺子/连对的牌张数；飞机的三组数；其余 0 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|DDZ")
	int32 Length = 0;

	bool IsValid() const { return Type != EMGC_DDZCombo::None; }
};

/** 阶段 */
UENUM(BlueprintType)
enum class EMGC_DDZPhase : uint8
{
	Bidding UMETA(DisplayName = "叫地主"),
	Playing UMETA(DisplayName = "出牌"),
	Over    UMETA(DisplayName = "终局")
};
