// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_DDZTypes.h"
#include "C_CardGameTypes.generated.h"

class AActor;

/** 仿《天国拯救2》桌面小游戏载体造型：木箱 / 木桶 / 木桌 */
UENUM(BlueprintType)
enum class EC_CardTablePropStyle : uint8
{
	WoodenCrate  UMETA(DisplayName = "木箱 (Crate)"),
	WoodenBarrel UMETA(DisplayName = "木桶 (Barrel)"),
	WoodenTable  UMETA(DisplayName = "木桌 (Table)")
};

/** 牌桌支持的对战卡牌玩法类型（共享 3 椅牌桌底座，按人数解锁） */
UENUM(BlueprintType)
enum class EC_CardGameType : uint8
{
	Blackjack UMETA(DisplayName = "二十一点 (21点)"),
	DouDiZhu  UMETA(DisplayName = "斗地主 (3人)")
};

/** 牌桌席位入座者类型 */
UENUM(BlueprintType)
enum class EC_CardTableSeatOccupantKind : uint8
{
	Empty  UMETA(DisplayName = "空席"),
	Player UMETA(DisplayName = "玩家"),
	NPC    UMETA(DisplayName = "城镇居民")
};

/** 桌面会话阶段（严格写实共享状态机，统一承载 21 点与斗地主） */
UENUM(BlueprintType)
enum class EC_CardTableSessionPhase : uint8
{
	Idle               UMETA(DisplayName = "闲置"),
	WaitingForOpponent UMETA(DisplayName = "等待牌友入座"),
	Betting            UMETA(DisplayName = "选注 / 选择玩法"),
	PlayerTurn         UMETA(DisplayName = "玩家行动回合"),
	DealerTurn         UMETA(DisplayName = "庄家/对手结算中"),
	RoundOver          UMETA(DisplayName = "本局结算")
};

/** 单局胜负结果枚举（21 点与斗地主通用） */
UENUM(BlueprintType)
enum class EC_CardRoundOutcome : uint8
{
	None      UMETA(DisplayName = "无"),
	Blackjack UMETA(DisplayName = "黑杰克 3:2"),
	Win       UMETA(DisplayName = "获胜"),
	Lose      UMETA(DisplayName = "落败"),
	Bust      UMETA(DisplayName = "爆牌"),
	Push      UMETA(DisplayName = "平局")
};

/** KCD2 第一人称桌面相机注视目标（牌面 / 左席牌友 / 右席牌友） */
UENUM(BlueprintType)
enum class EC_CardCameraFocusTarget : uint8
{
	TableSurface  UMETA(DisplayName = "俯看牌面"),
	LeftOpponent  UMETA(DisplayName = "看左侧牌友"),
	RightOpponent UMETA(DisplayName = "看右侧牌友")
};

/** 桌面单张可见卡牌复制快照（服务端权威同步公开牌面，绝不含他人私密手牌） */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_TabletopCardSlotState
{
	GENERATED_BODY()

	/** 单局唯一牌实例 ID，客户端据此精准触发发牌滑入与暗牌翻面动画 */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 CardInstanceId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	FMGC_PlayingCard Card;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	bool bFaceUp = true;

	/**
	 * 0 = 21点庄家侧，1 = 21点玩家侧，2 = 闲置装饰展牌，
	 * 3 = 斗地主3张底牌，4/5/6 = 斗地主席位 0/1/2 打出的牌，
	 * 7/8/9 = 斗地主席位 0/1/2 桌边扣置余牌堆展示
	 */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	uint8 ZoneIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	uint8 OrderIndex = 0;
};

/** 3 席牌桌单席公开状态（服务端权威复制，绝不含私密手牌） */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_CardTableSeatState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 SeatIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	EC_CardTableSeatOccupantKind OccupantKind = EC_CardTableSeatOccupantKind::Empty;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	TObjectPtr<AActor> OccupantActor = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	FString DisplayName;

	/** 斗地主当前剩余张数（公开信息） */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 RemainingCards = 0;

	/** 斗地主叫分记录（-1=未轮到，0=不叫，1..3=叫分） */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 LastBidScore = -1;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	bool bPassedLastTurn = false;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	bool bIsLandlord = false;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 LastNetGoldDelta = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 SessionWins = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable")
	int32 SessionLosses = 0;

	bool IsOccupied() const { return OccupantKind != EC_CardTableSeatOccupantKind::Empty && IsValid(OccupantActor); }
};

/** 斗地主公开桌面状态快照（所有人可见，严禁携带私密手牌） */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_DDZPublicSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	EMGC_DDZPhase Phase = EMGC_DDZPhase::Bidding;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 CurrentTurnSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 LandlordSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 CurrentBid = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 BaseStake = 10;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 Multiplier = 1;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 LastPlaySeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	EMGC_DDZCombo LastPlayCombo = EMGC_DDZCombo::None;

	/** 3 张地主底牌：叫分阶段为空（保密），定地主后翻明 */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	TArray<FMGC_PlayingCard> RevealedBottomCards;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 WinnerSeat = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool bLandlordWon = false;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	bool bWasSpring = false;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	FString LastActionSummary;
};

/** 斗地主 Owner-Only 私密手牌快照（仅经 PlayerController Client RPC 发给对应本人） */
USTRUCT(BlueprintType)
struct OAKHAVENTOWN_API FC_DDZPrivateHandSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 RoundCounter = 0;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	int32 LocalSeatIndex = INDEX_NONE;

	/** 与 Cards 一一对应的牌堆 ID（已按斗地主降序排好：大王 > 小王 > 2 > A > ... > 3） */
	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	TArray<int32> CardIds;

	UPROPERTY(BlueprintReadOnly, Category = "OakhavenTown|CardTable|DDZ")
	TArray<FMGC_PlayingCard> Cards;
};
