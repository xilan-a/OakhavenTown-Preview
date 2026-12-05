// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_BlackjackTypes.h"
#include "Solvers/MGC_BlackjackRules.h"
#include "MGC_BlackjackTable.generated.h"

class AMGC_PlayingCardActor;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UTextRenderComponent;

/** 一局结束（各端触发）：Net 为各席位净分 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnBJRoundOver, const TArray<int32>&, Net);

/** 状态变化（各端触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnBJStateChanged);

/**
 * 21点牌桌：服务端权威（FMGC_BlackjackState），公开信息全量复制（21点明牌制，
 * 庄家暗牌仅在揭示后进入复制通道——RepDealerVisibleIds 揭示前只含第一张）。
 * 视觉：卡牌 Actor 各端本地生成（庄家区 +Y，玩家手牌各席位前）。
 * 演出（纯本地，不复制）：新牌 PlayDealIn 滑入（起点=牌堆位桌心上方）/ 庄家揭暗牌翻面 /
 * 行动席位光圈（扁圆柱）/ 桌心下注提示牌 / 爆牌 BUST! 与结算净分漂浮字（AMGC_FloatingTextActor）。
 * 交互：H=要牌 S=停牌 D=双倍，1/2/3=下注档（MinBet×1/2/4），由 BJPlayerController 路由。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_BlackjackTable : public AActor
{
	GENERATED_BODY()

public:
	AMGC_BlackjackTable();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端流程 ----------------

	/** 开新局（权威端；NumPlayers = 席位数） */
	void InitGame(int32 NumPlayers, int32 Seed);
	void InitGame(int32 NumPlayers, int32 ExpectedBettors, int32 Seed);

	/** 底注设置（InitGame 前调用；下注档 = MinBet × 1/2/4） */
	void SetMinBet(int32 InMinBet) { State.MinBet = FMath::Max(InMinBet, 1); }

	bool HandleBet(int32 PlayerIndex, int32 Tier);
	bool HandleHit(int32 PlayerIndex);
	bool HandleStand(int32 PlayerIndex);
	bool HandleDouble(int32 PlayerIndex);

	/** 断线兜底：Betting 阶段跳过未下注席位（权威端；凑齐人数即发牌，BUG-1） */
	bool HandleSkipBettor(int32 PlayerIndex);

	/** 断线兜底：PlayerTurns 阶段强制断线席位停牌并推进（权威端，BUG-1） */
	bool HandleForceStand(int32 PlayerIndex);

	const FMGC_BlackjackState& GetState() const { return State; }

	// ---------------- 复制 ----------------

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	EMGC_BJPhase RepPhase = EMGC_BJPhase::Betting;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	int32 RepActivePlayer = INDEX_NONE;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	TArray<FMGC_BJPlayerView> RepPlayers;

	/** 庄家可见牌（揭示前仅第一张明牌） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	TArray<int32> RepDealerVisibleIds;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	bool RepDealerRevealed = false;

	/** id → 牌面（每轮重洗，公开） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	TArray<FMGC_PlayingCard> RepDeck;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	TArray<int32> RepNet;

	/** 底注（下注档 = MinBet × 1/2/4；服务端 Section 配置经 SyncRepState 下发，供本地提示牌显示）。
	 *  声明须在 RepStateVersion 之前：保证 OnRep_StateVersion 触发时已就绪 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|BJ")
	int32 RepMinBet = 50;

	UPROPERTY(ReplicatedUsing = OnRep_StateVersion, BlueprintReadOnly, Category = "MGC|BJ")
	int32 RepStateVersion = 0;

	UPROPERTY(BlueprintAssignable, Category = "MGC|BJ")
	FMGC_OnBJRoundOver OnRoundOver;

	UPROPERTY(BlueprintAssignable, Category = "MGC|BJ")
	FMGC_OnBJStateChanged OnStateChanged;

	// ---------------- 本地视觉与交互 ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|BJ")
	AMGC_PlayingCardActor* FindLocalCard(int32 CardId) const;

	int32 GetLocalPlayerIndex() const;

	void GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual")
	float SeatRadius = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual")
	float HandSpacing = 8.0f;

	/** 发牌演出起点高度：牌堆位（桌心上方，厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual", meta = (ClampMin = "10.0"))
	float DealSourceHeight = 45.f;

	/** 行动席位光圈半径（厘米；扁圆柱压成地表薄盘，无专属半透明材质，Color 参数调绿近似光环） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual", meta = (ClampMin = "5.0"))
	float ActiveRingRadius = 26.f;

	/** 庄家揭暗牌翻面延迟（秒）：等 PlayDealIn 滑入落位后再 SetFaceUp(true)（翻牌感） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual", meta = (ClampMin = "0.01"))
	float RevealFlipDelay = 0.4f;

	/** 结算播报延迟（秒）：等庄家翻面落幕再报 DEALER 点数与各席位净分 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual", meta = (ClampMin = "0.01"))
	float SettleAnnounceDelay = 0.75f;

protected:
	UFUNCTION()
	void OnRep_StateVersion();

	/** 状态变化后的本端表现（服务端 SyncRepState 与客户端 OnRep_StateVersion 共用）：
	 *  爆牌 BUST! / Over 结算播报 / 桌心下注提示牌 / 行动席位光圈（纯本地表现，专用服务器短路） */
	void HandleStateChangedVisuals();

	/** 刷新桌心下注提示牌（BET: 1/2/3 (MIN N)；文本/可见性/朝向各端本地设置，组件属性不复制） */
	void RefreshBetHintTextRender();

	/** 刷新行动席位光圈（扁圆柱；位置/可见性各端本地设置，PlayerTurns 阶段显示、轮换即移动） */
	void UpdateActiveSeatRing();

	/** 庄家揭暗牌翻面：定时到期把揭示帧扣放的新庄家牌 SetFaceUp(true)（弱引用兜底重建销毁） */
	void FinishDealerRevealFlip();

	/** 结算播报：各下注席位净分漂浮字（+绿 / -红 / PUSH 白）与庄家区 DEALER 点数 */
	void PlaySettleAnnouncement();

	/** 席位头顶锚点（结算净分/爆牌 BUST! 漂浮字共用） */
	FVector GetSeatHeadAnchor(int32 PlayerIndex) const;

	void RebuildVisuals();
	AMGC_PlayingCardActor* SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp);
	void SyncRepState();

	FMGC_BlackjackState State;

	/** 客户端上帧可见阶段与首包标记（OnRep 检测 →Over 跳变补广播 OnRoundOver，首帧初始复制不广播，BUG-5） */
	EMGC_BJPhase LastSeenPhase = EMGC_BJPhase::Betting;
	bool bHasSeenRepState = false;

	// ---------------- 本地演出状态（不复制） ----------------

	/** 本端表现已热身（首次重建只落位不播演出：中途加入/首帧初始复制不重掷历史演出） */
	bool bLocalVisualsPrimed = false;

	/** 上帧庄家揭示标志（RebuildVisuals 检测 false→true 跳变触发暗牌翻面演出） */
	bool bLastSeenDealerRevealed = false;

	/** 上次重建时本端可见的牌 id（判定"新出现的牌"重掷发牌演出，命中/补牌不重演旧牌） */
	TSet<int32> LastSeenVisibleCardIds;

	/** 上次见到的各席位爆牌标志（false→true 跳变时头顶 BUST!） */
	TArray<bool> LastSeenBust;

	/** 本端已播过结算播报（Over 阶段重建去重；离开 Over 自动复位） */
	bool bSettleAnnouncedLocally = false;

	/** 揭示帧扣放待翻正的暗牌（弱引用：定时到期前可能已被重建销毁） */
	TArray<TWeakObjectPtr<AMGC_PlayingCardActor>> PendingRevealFlipCards;

	FTimerHandle DealerRevealFlipHandle;
	FTimerHandle SettleAnnounceHandle;

	/** 桌心下注提示牌（Betting 阶段常驻；文本/可见性/朝向各端本地设置，组件属性不复制） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual")
	TObjectPtr<UTextRenderComponent> BetHintText;

	/** 行动席位光圈（扁圆柱本地表现；位置/可见性/缩放各端本地设置） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|BJ|Visual")
	TObjectPtr<UStaticMeshComponent> ActiveSeatRing;

	/** 光圈动态材质实例（首次显示时由基础材质实例化，Color 参数调绿） */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ActiveSeatRingMID;

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<AMGC_PlayingCardActor>> LocalCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_PlayingCardActor>> AllSpawnedCards;

	int32 Seed = 0;
};
