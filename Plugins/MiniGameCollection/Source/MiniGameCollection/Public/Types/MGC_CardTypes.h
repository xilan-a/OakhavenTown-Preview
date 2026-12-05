// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "MGC_CardTypes.generated.h"

/**
 * 扑克牌共享类型（斗地主 / 21点等牌类小游戏通用）。
 * 权重体系与斗地主一致：3<4<...<10<J<Q<K<A<2<小王<大王（3..17）。
 */

UENUM(BlueprintType)
enum class EMGC_CardSuit : uint8
{
	Spades   UMETA(DisplayName = "黑桃"),
	Hearts   UMETA(DisplayName = "红桃"),
	Clubs    UMETA(DisplayName = "梅花"),
	Diamonds UMETA(DisplayName = "方块"),
	None     UMETA(DisplayName = "无（王）")
};

UENUM(BlueprintType)
enum class EMGC_CardRank : uint8
{
	None      UMETA(DisplayName = "无"),
	Ace       UMETA(DisplayName = "A"),
	Two       UMETA(DisplayName = "2"),
	Three     UMETA(DisplayName = "3"),
	Four      UMETA(DisplayName = "4"),
	Five      UMETA(DisplayName = "5"),
	Six       UMETA(DisplayName = "6"),
	Seven     UMETA(DisplayName = "7"),
	Eight     UMETA(DisplayName = "8"),
	Nine      UMETA(DisplayName = "9"),
	Ten       UMETA(DisplayName = "10"),
	Jack      UMETA(DisplayName = "J"),
	Queen     UMETA(DisplayName = "Q"),
	King      UMETA(DisplayName = "K"),
	SmallJoker UMETA(DisplayName = "小王"),
	BigJoker   UMETA(DisplayName = "大王")
};

USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PlayingCard
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Card")
	EMGC_CardSuit Suit = EMGC_CardSuit::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Card")
	EMGC_CardRank Rank = EMGC_CardRank::None;

	/** 斗地主权重：3..15（A=14, 2=15），小王 16、大王 17 */
	int32 GetWeight() const
	{
		switch (Rank)
		{
		case EMGC_CardRank::Ace: return 14;
		case EMGC_CardRank::Two: return 15;
		case EMGC_CardRank::SmallJoker: return 16;
		case EMGC_CardRank::BigJoker: return 17;
		case EMGC_CardRank::None: return 0;
		default: return static_cast<int32>(Rank); // Three..King = 3..13
		}
	}

	/** 21点牌值：A=11（软硬由规则引擎折算），J/Q/K=10 */
	int32 GetBlackjackValue() const
	{
		switch (Rank)
		{
		case EMGC_CardRank::Ace: return 11;
		case EMGC_CardRank::Jack:
		case EMGC_CardRank::Queen:
		case EMGC_CardRank::King: return 10;
		case EMGC_CardRank::SmallJoker:
		case EMGC_CardRank::BigJoker:
		case EMGC_CardRank::None: return 0;
		default: return static_cast<int32>(Rank); // Two..Ten
		}
	}

	bool IsJoker() const { return Rank == EMGC_CardRank::SmallJoker || Rank == EMGC_CardRank::BigJoker; }

	bool operator==(const FMGC_PlayingCard& Other) const
	{
		return Suit == Other.Suit && Rank == Other.Rank;
	}

	/** 文本标签（TextRender 用 ASCII：S/H/C/D 前缀 + 点数，如 "SA" "H10" "JOKER+"） */
	FString ToLabel() const
	{
		const TCHAR* SuitChar = TEXT("");
		switch (Suit)
		{
		case EMGC_CardSuit::Spades: SuitChar = TEXT("S"); break;
		case EMGC_CardSuit::Hearts: SuitChar = TEXT("H"); break;
		case EMGC_CardSuit::Clubs: SuitChar = TEXT("C"); break;
		case EMGC_CardSuit::Diamonds: SuitChar = TEXT("D"); break;
		default: break;
		}
		switch (Rank)
		{
		case EMGC_CardRank::Ace: return FString(SuitChar) + TEXT("A");
		case EMGC_CardRank::Two: return FString(SuitChar) + TEXT("2");
		case EMGC_CardRank::Three: return FString(SuitChar) + TEXT("3");
		case EMGC_CardRank::Four: return FString(SuitChar) + TEXT("4");
		case EMGC_CardRank::Five: return FString(SuitChar) + TEXT("5");
		case EMGC_CardRank::Six: return FString(SuitChar) + TEXT("6");
		case EMGC_CardRank::Seven: return FString(SuitChar) + TEXT("7");
		case EMGC_CardRank::Eight: return FString(SuitChar) + TEXT("8");
		case EMGC_CardRank::Nine: return FString(SuitChar) + TEXT("9");
		case EMGC_CardRank::Ten: return FString(SuitChar) + TEXT("10");
		case EMGC_CardRank::Jack: return FString(SuitChar) + TEXT("J");
		case EMGC_CardRank::Queen: return FString(SuitChar) + TEXT("Q");
		case EMGC_CardRank::King: return FString(SuitChar) + TEXT("K");
		case EMGC_CardRank::SmallJoker: return TEXT("JOKER");
		case EMGC_CardRank::BigJoker: return TEXT("JOKER+");
		default: return TEXT("?");
		}
	}
};

/** 标准 54 张（52 普通牌 + 双王），下标即卡牌 Id（洗牌后由牌桌持有 id→card 映射） */
inline void MGC_MakeStandardDeck(TArray<FMGC_PlayingCard>& OutDeck)
{
	OutDeck.Reset();
	for (int32 Suit = 0; Suit < 4; ++Suit)
	{
		for (int32 RankIdx = static_cast<int32>(EMGC_CardRank::Ace); RankIdx <= static_cast<int32>(EMGC_CardRank::King); ++RankIdx)
		{
			FMGC_PlayingCard Card;
			Card.Suit = static_cast<EMGC_CardSuit>(Suit);
			Card.Rank = static_cast<EMGC_CardRank>(RankIdx);
			OutDeck.Add(Card);
		}
	}
	FMGC_PlayingCard SmallJoker;
	SmallJoker.Rank = EMGC_CardRank::SmallJoker;
	OutDeck.Add(SmallJoker);
	FMGC_PlayingCard BigJoker;
	BigJoker.Rank = EMGC_CardRank::BigJoker;
	OutDeck.Add(BigJoker);
}

/** 标准 52 张扑克牌（不含大小王，专供 21 点等国际牌类使用） */
inline void MGC_MakeStandard52Deck(TArray<FMGC_PlayingCard>& OutDeck)
{
	OutDeck.Reset();
	OutDeck.Reserve(52);
	for (int32 Suit = 0; Suit < 4; ++Suit)
	{
		for (int32 RankIdx = static_cast<int32>(EMGC_CardRank::Ace); RankIdx <= static_cast<int32>(EMGC_CardRank::King); ++RankIdx)
		{
			FMGC_PlayingCard Card;
			Card.Suit = static_cast<EMGC_CardSuit>(Suit);
			Card.Rank = static_cast<EMGC_CardRank>(RankIdx);
			OutDeck.Add(Card);
		}
	}
}
