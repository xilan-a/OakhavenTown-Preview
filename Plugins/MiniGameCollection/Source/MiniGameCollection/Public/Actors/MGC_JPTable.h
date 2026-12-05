// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_JPTypes.h"
#include "Solvers/MGC_JPRules.h"
#include "MGC_JPTable.generated.h"

class AMGC_PlayingCardActor;
class AMGC_JPPlayerState;
class UTextRenderComponent;

/**
 * 一局结束（服务端触发）：Ranking 为排名分组，[0] 为第一名（可并列），组内为席位号。
 * UE 反射不支持嵌套容器，规格中的 TArray<TArray<int32>> 由 FMGC_JPRankGroup 承载。
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnJPTableMatchFinished, const TArray<FMGC_JPRankGroup>&, Ranking);

/** 状态变化（各端触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnJPStateChanged);

/**
 * 小丑扑克牌桌：服务端权威（FMGC_JPRules，Tick 驱动），公开信息全量复制；
 * 手牌 / 已购小丑 / 商店货架为私有信息，只经 AMGC_JPPlayerState 的 OwnerOnly 通道下发（防透视）。
 * 视觉：卡牌 Actor 各端本地生成（本机手牌扇形横排 + 小丑陈列架 + 商店货架），
 * 小丑/商品卡用 SetFaceLabel 显示 ASCII 短码（项目与引擎无 CJK 可用 UFont，
 * TextRender 默认字体无中文字形；中文名保留在 JokerDef.DisplayName 供未来 UI 用）。
 * 常驻文字（纯本地，组件属性不复制）：各席位算分牌 "P1 120/300 H3 D2 $8" +
 * 桌心商店倒计时 "SHOP 18s"（客户端每秒本地刷新）。
 * 演出（纯本地）：算分两拍漂浮字（牌型分→总分）+ 触发小丑/计分牌高亮 1s；
 * 发牌/补牌从牌堆位滑入，打出/弃掉的牌向桌心上方飞出（重建即消失）。
 * 交互：Space=出牌 P=弃牌 1/2/3=商店购买，点击选牌（最多 5 张）/点击商品卡购买，由 JPPlayerController 路由。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_JPTable : public AActor
{
	GENERATED_BODY()

public:
	AMGC_JPTable();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	// ---------------- 服务端流程 ----------------

	/** 开新局（权威端）：InConfig + 入座席位列表（MGC SeatIndex）+ 随机种子 */
	void InitGame(const FMGC_JPConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 Seed);

	bool HandlePlay(int32 Seat, const TArray<int32>& CardIds);

	bool HandleDiscard(int32 Seat, const TArray<int32>& CardIds);

	/**
	 * 商店购买（服务端）：ExpectedItem 为客户端所见货品身份快照，
	 * 规则层校验 OfferIndex 处货品与身份一致才成交（防下标前移竞态，BUG-2）。
	 */
	bool HandleShopBuy(int32 Seat, int32 OfferIndex, const FMGC_JPShopItem& ExpectedItem);

	/** 商店阶段提前准备下一关（服务端）：全员存活玩家均准备完毕即刻进入下一关 */
	bool HandleShopReady(int32 Seat);

	/**
	 * 断线弃权（服务端，BUG-1）：把断线席位翻译成规则层淘汰并同步复制/私有状态。
	 * 由 GameMode 的框架断线钩子 HandleSeatDisconnected / HandleSeatReleased 调用；幂等。
	 */
	void HandleForfeit(int32 Seat);

	/** 规则层只读访问（GameMode 结算读 TotalScore 用） */
	const FMGC_JPRules& GetRules() const { return Rules; }

	// ---------------- 复制 ----------------

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	EMGC_JPPhase RepPhase = EMGC_JPPhase::PlayingBlind;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	int32 RepBlindIndex = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	int64 RepBlindTarget = 0;

	/**
	 * 阶段剩余秒数（BUG-4 数据通道：仅商店阶段 > 0，其余阶段为 0）。
	 * 服务器每次 SyncRepState 与商店 Tick 镜像；客户端只做近似倒计时显示（视觉呈现归打磨波）。
	 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	float RepPhaseTimeRemaining = 0.f;

	/** 52 张公开 id→牌面映射（id = 数组下标） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	TArray<FMGC_PlayingCard> RepDeck;

	/** 席位公开信息镜像（从 Rules.Runs 生成） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	TArray<FMGC_JPPlayerView> RepPlayers;

	/** 当前盲注是否为 Boss 盲注及禁用计分花色（供客户端 HUD 醒目提示） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	bool bRepBossBlind = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	EMGC_CardSuit RepDisabledSuit = EMGC_CardSuit::None;

	UPROPERTY(ReplicatedUsing = OnRep_StateVersion, BlueprintReadOnly, Category = "MGC|JP")
	int32 RepStateVersion = 0;

	UPROPERTY(BlueprintAssignable, Category = "MGC|JP")
	FMGC_OnJPTableMatchFinished OnMatchFinished;

	UPROPERTY(BlueprintAssignable, Category = "MGC|JP")
	FMGC_OnJPStateChanged OnStateChanged;

	// ---------------- 本地视觉与交互 ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|JP")
	AMGC_PlayingCardActor* FindLocalCard(int32 CardId) const;

	/** 货架槽位下标 → 本地商品卡查询（点击购买路由用；非商品卡返回 INDEX_NONE） */
	UFUNCTION(BlueprintPure, Category = "MGC|JP")
	int32 FindLocalOfferSlot(const AMGC_PlayingCardActor* Card) const;

	int32 GetLocalPlayerIndex() const;

	/** 席位环形基坐标：OutSeatPos 为桌心指向席位的桌本地坐标，OutForward 为面向圆心方向 */
	void GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const;

	/**
	 * 本地视觉重建（两端各自调用；公有供 PlayerState OnRep 与 GameMode 重连补发驱动）：
	 * 1) 本机手牌扇形横排（新增牌发牌入场/移除牌飞出桌心）；2) 小丑陈列架；3) 商店货架（RepPhase==Shop）；
	 * 4) 各席位算分牌刷新；5) 手牌变更起演出静默窗口（到期提交 LastSeenHandIds 并补播迟到算分演出）。
	 */
	void RebuildVisuals();

	/**
	 * 客户端 PS OnRep 驱动：置入待播算分演出（仅本机席位生效）。
	 * 手牌演出静默窗口在跑时等窗口到期补播（届时最后一次重建的卡牌已在位）；否则立即播。
	 */
	void SetPendingScorePresentation(const FMGC_JPScoreBreakdown& InBreakdown, int32 InVersion, int32 InSeat);

	/** 服务端私有状态推送（公有供 GameMode 重连补发） */
	void SyncPrivateStates();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	float SeatRadius = 170.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	float HandSpacing = 8.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	float JokerRackSpacing = 8.4f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	float ShopSpacing = 10.2f;

protected:
	UFUNCTION()
	void OnRep_StateVersion()
	{
		RebuildVisuals();
		OnStateChanged.Broadcast();
	}

	AMGC_PlayingCardActor* SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp, bool bRegister = true);
	void SyncRepState();

	/** 席位号 → 该席位 PS（无则 nullptr；算分明细 OwnerOnly 推送用） */
	AMGC_JPPlayerState* FindPlayerStateBySeat(int32 Seat) const;

	// ---------------- 本地演出（纯客户端表现；专用服务器全部短路） ----------------

	/** 商店倒计时本地驱动：Shop 阶段本地递减每秒刷新显示，权威值偏离时吸附；其余阶段隐藏 */
	void TickLocalShopCountdown(float DeltaSeconds);

	/** 刷新各席位算分牌（RepPlayers 镜像 → "P1 120/300 H3 D2 $8"；位置/朝向按席位本地设置） */
	void RefreshScoreBoard();

	/** 播算分演出：先飘 "PAIR +40"（金），+0.5s 再飘总分 "+40"（大金）；触发小丑与计分牌高亮 1s */
	void PresentScoreBreakdown(const FMGC_JPScoreBreakdown& InBreakdown);

	/** 算分演出第二拍（延迟 0.5s）：总分漂浮字（大金） */
	UFUNCTION()
	void PresentTotalScoreText();

	/** 小丑触发高亮 1s 到期：复位陈列架高亮 */
	UFUNCTION()
	void ResetJokerHighlights();

	/** 计分牌高亮 1s 到期：复位飞出计分卡高亮 */
	UFUNCTION()
	void ResetFlyOutHighlights();

	/** 手牌演出静默窗口到期：提交 LastSeenHandIds + 补播窗口期内到达的算分演出 */
	UFUNCTION()
	void ConsumeDealInQuiesce();

	/** 桌面上方常驻席位算分牌（下标 = 桌位 0..3 = 席位号 %4；文本/位置/朝向各端本地设置） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	TArray<TObjectPtr<UTextRenderComponent>> SeatScoreTexts;

	/** 桌心商店倒计时牌（SHOP Ns；Tick 本地驱动显隐与文本） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual")
	TObjectPtr<UTextRenderComponent> ShopCountdownText;

	FMGC_JPRules Rules;

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<AMGC_PlayingCardActor>> LocalCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_PlayingCardActor>> AllSpawnedCards;

	/** 商品货架注册表（下标 = PS->ShopOffers 下标；点击购买路由用，随重建刷新） */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_PlayingCardActor>> LocalOfferCards;

	/** 小丑陈列架注册表（下标 = 架序槽位；算分触发高亮用，随重建刷新） */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_PlayingCardActor>> LocalJokerRackCards;

	/** 向桌心飞出的打出/弃掉卡牌（卡牌 id → Actor；不入 LocalCards 不可选中，随重建/寿命消失） */
	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<AMGC_PlayingCardActor>> FlyOutCardActors;

	// ---- 手牌入场/飞出演出状态 ----

	/** 手牌演出静默窗口计时：同一次变更会连触发多次重建（RepStateVersion 路径 + PS OnRep 路径，DDZ 同款），窗口内重掷同一演出 */
	FTimerHandle DealInQuiesceHandle;

	/** 静默窗口时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JP|Visual", meta = (ClampMin = "0.01"))
	float DealInQuiesceDelay = 0.15f;

	/** 上次已提交的手牌 id（与 PS->HandIds diff 出新增/移除 → 入场/飞出演出；窗口到期才提交） */
	TArray<int32> LastSeenHandIds;

	// ---- 算分演出状态 ----

	/** 待播算分明细（PS OnRep 置入；立即或静默窗口到期时播） */
	FMGC_JPScoreBreakdown PendingScoreBreakdown;

	/** 已通知过的演出版本号（同版本重复通知幂等跳过） */
	int32 PendingScoreBreakdownVersion = INDEX_NONE;

	/** 待播演出归属席位（仅本机席位演出） */
	int32 PendingScoreSeat = INDEX_NONE;

	bool bHasPendingScoreBreakdown = false;

	/** 算分演出第二拍（总分漂浮字）延迟计时 */
	FTimerHandle TotalScoreTextHandle;

	/** 触发小丑高亮窗口（架序槽位 + 到期时刻；重建重掷后对新 Actor 重应用） */
	TArray<int32> HighlightedJokerSlots;
	float JokerHighlightEndTime = 0.f;
	FTimerHandle JokerHighlightResetHandle;

	/** 计分牌（打出牌中实际计分的）高亮窗口（卡牌 id 集合 + 到期时刻） */
	TArray<int32> HighlightedFlyOutIds;
	float FlyOutHighlightEndTime = 0.f;
	FTimerHandle FlyOutHighlightResetHandle;

	// ---- 商店倒计时本地状态 ----

	float LocalCountdownSeconds = 0.f;
	bool bLocalCountdownInit = false;
	/** 上次显示的倒计时整秒（-1 = 隐藏中）；仅整秒变化才 SetText，避免每帧刷文本 */
	int32 LastDisplayedCountdown = -1;

	int32 Seed = 0;

	/** Rules 事件 → 需要重新镜像公开状态（Tick 脏标记，避免无变化时每帧重建视觉） */
	bool bRulesDirty = false;
};
