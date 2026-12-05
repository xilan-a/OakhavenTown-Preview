// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_DDZTypes.h"
#include "Solvers/MGC_DDZRules.h"
#include "MGC_DDZTable.generated.h"

class AMGC_PlayingCardActor;
class AMGC_DDZPlayerState;
class UTextRenderComponent;

/** 终局（各端触发）：Scores 为各席位净分，WinnerPlayer 为首个出完手牌者 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnDDZGameOver, const TArray<int32>&, Scores, int32, WinnerPlayer);

/** 状态变化（各端触发；客户端据此重建本地视觉/刷新 HUD） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnDDZStateChanged);

/**
 * 斗地主牌桌：服务端权威状态（FMGC_DDZState）+ 公开信息复制；手牌私有信息不进复制
 * （本机手牌走 AMGC_DDZPlayerState 的 Owner-only 通道）。
 *
 * 视觉：卡牌 Actor 全部为各端本地生成（不复制）——本端只看得见"自己手牌（明）+
 * 他人手牌数（背）+ 已出牌 + 底牌（叫分后明）"，从机制上杜绝透视。
 * 交互：点击本地卡牌选中（抬起），Space 出牌 / P 过牌 / 1-3 叫分，由 DDZPlayerController 路由。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_DDZTable : public AActor
{
	GENERATED_BODY()

public:
	AMGC_DDZTable();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端流程 ----------------

	/** 发牌开局（权威端） */
	void InitGame(int32 Seed);

	/** 叫分（权威端；0=不叫） */
	bool HandleBid(int32 PlayerIndex, int32 Score);

	/** 出牌（权威端；ids 为本玩家手牌子集） */
	bool HandlePlay(int32 PlayerIndex, const TArray<int32>& CardIds);

	/** 过牌（权威端） */
	bool HandlePass(int32 PlayerIndex);

	/** 把引擎手牌同步到各 PlayerState（Owner-only 通道） */
	void SyncHandsToPlayers();

	/** 引擎 → 复制属性（服务端） */
	void SyncRepState();

	const FMGC_DDZState& GetState() const { return State; }

	// ---------------- 复制（公开信息） ----------------

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	EMGC_DDZPhase RepPhase = EMGC_DDZPhase::Bidding;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepCurrentPlayer = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepLandlord = INDEX_NONE;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepCurrentBid = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	FMGC_DDZPlay RepLastPlay;

	/** 最后一手是谁出的（视觉摆放用） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepLastPlayer = INDEX_NONE;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> RepLastPlayedIds;

	/** 底牌（叫分结束后才公布；之前为空） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> RepBottomIds;

	/** id → 牌面（发牌时定死，公开） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<FMGC_PlayingCard> RepDeck;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> RepHandCounts;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepMultiplier = 1;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	bool RepGameOver = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepWinner = INDEX_NONE;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> RepScores;

	/** 叫分摘要（ASCII，如 "P0:2 P1:0 P2:-"；-1=未轮到 → "-"，0=不叫） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|DDZ")
	FString RepBidSummary;

	/** 状态版本号（每次服务端变更 +1；声明在最后，保证先于它到达的属性已就绪） */
	UPROPERTY(ReplicatedUsing = OnRep_StateVersion, BlueprintReadOnly, Category = "MGC|DDZ")
	int32 RepStateVersion = 0;

	UPROPERTY(BlueprintAssignable, Category = "MGC|DDZ")
	FMGC_OnDDZGameOver OnGameOver;

	UPROPERTY(BlueprintAssignable, Category = "MGC|DDZ")
	FMGC_OnDDZStateChanged OnStateChanged;

	// ---------------- 本地视觉与交互 ----------------

	/** 本地卡牌注册表（CardId → Actor；重建时刷新） */
	UFUNCTION(BlueprintPure, Category = "MGC|DDZ")
	AMGC_PlayingCardActor* FindLocalCard(int32 CardId) const;

	/** 本地玩家席位号（未入座 INDEX_NONE） */
	int32 GetLocalPlayerIndex() const;

	/** 席位朝向：返回座位位置与"面向桌心"方向 */
	void GetSeatBasis(int32 PlayerIndex, FVector& OutSeatPos, FVector& OutForward) const;

	/** 本机手牌区上沿锚点（YOUR TURN / 拒绝提示 / 出牌入场演出共用）；未入座返回 false */
	UFUNCTION(BlueprintPure, Category = "MGC|DDZ")
	bool GetLocalHandAnchor(FVector& OutAnchor) const;

	/** 供 PlayerState 手牌复制到达时调用刷新本地视觉 */
	void RebuildVisualsFromPlayerState() { RebuildVisuals(); }

	// ---------------- 表现配置 ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|DDZ|Visual")
	float SeatRadius = 140.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|DDZ|Visual")
	float HandSpacing = 6.2f;

protected:
	UFUNCTION()
	void OnRep_StateVersion();

	/** 状态变化后的本端表现（服务端 SyncRepState 与客户端 OnRep_StateVersion 共用）：
	 *  轮到你提示（金）/ 出牌演出静默窗口 / 桌面状态牌刷新（纯本地表现，专用服务器短路） */
	void HandleStateChangedVisuals();

	/** 出牌演出静默窗口到期：认定当前出牌区已播过入场演出，其后重建不再重播 */
	void ConsumePlayDealIn();

	/** 刷新桌面上方状态牌（第一行叫分摘要、第二行倍数；文本/朝向不复制，各端本地设置） */
	void RefreshStatusTextRender();

	/** 依本端可见信息重建全部卡牌 Actor（服务端带本地玩家时同样走此路径；专用服务器短路） */
	void RebuildVisuals();

	AMGC_PlayingCardActor* SpawnLocalCard(int32 CardId, const FVector& WorldPos, const FRotator& Facing, bool bFaceUp, bool bRegister = true);

	FMGC_DDZState State;

	/** 客户端上帧可见的终局标志与首包标记（OnRep 检测 false→true 跳变补广播 OnGameOver，BUG-6） */
	bool bLastSeenGameOver = false;
	bool bHasSeenRepState = false;

	/** 桌面上方常驻状态牌（第一行叫分摘要、第二行倍数；文本/朝向各端本地设置，组件属性不复制） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|DDZ|Visual")
	TObjectPtr<UTextRenderComponent> StatusText;

	/** 上次播过入场演出的最后一手（与 RepLastPlayedIds 比对判定"出牌区新牌"） */
	TArray<int32> LastAnimatedPlayIds;

	/** 出牌演出静默窗口计时（窗口内重建原样重掷演出，覆盖同次出牌的双重建建） */
	FTimerHandle PlayDealInQuiesceHandle;

	/** 静默窗口时长（秒）：需覆盖同一次出牌的两次重建（RepStateVersion 路径 + 手牌 OnRep_Hand 路径） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|DDZ|Visual", meta = (ClampMin = "0.01"))
	float DealInQuiesceDelay = 0.15f;

	/** 上次见到的行动席位（跳变到本机席位时提示 YOUR TURN，避免回合未变时重复提示） */
	int32 LastSeenCurrentPlayer = INDEX_NONE;

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<AMGC_PlayingCardActor>> LocalCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_PlayingCardActor>> AllSpawnedCards;

	int32 Seed = 0;
	int32 ConsecutiveRedeals = 0;
};
