// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Types/MGC_JPTypes.h"
#include "MGC_JPPlayerState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnJPHandUpdated);

/**
 * 小丑扑克玩家状态：手牌 / 已购小丑 / 商店货架仅复制给本机玩家（多人铁律④ Owner-only）。
 * 各 OnRep 触发牌桌本机视角重建（同 DDZ OnRep_Hand 模式）。
 * 服务端由 AMGC_JPTable::SyncPrivateStates 推送（牌桌不复制任何私有信息）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_JPPlayerState : public AMGC_PlayerStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 手牌 id（牌桌 Deck 的下标；仅本机可见） */
	UPROPERTY(ReplicatedUsing = OnRep_Hand, BlueprintReadOnly, Category = "MGC|JP")
	TArray<int32> HandIds;

	/** 已购小丑（按架序，最多 MaxJokerSlots 张；仅本机可见） */
	UPROPERTY(ReplicatedUsing = OnRep_Jokers, BlueprintReadOnly, Category = "MGC|JP")
	TArray<FMGC_JokerDef> Jokers;

	/** 当前商店货架（已售槽位已移除；仅本机可见） */
	UPROPERTY(ReplicatedUsing = OnRep_Shop, BlueprintReadOnly, Category = "MGC|JP")
	TArray<FMGC_JPShopItem> ShopOffers;

	/**
	 * 最近一次成功出牌的算分明细（牌型/得分/触发小丑槽位/出牌 id；仅本机可见，多人铁律④）。
	 * 由牌桌 HandlePlay 推送；演出由 BreakdownVersion 的 OnRep 驱动（不复制任何表现数据）。
	 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|JP")
	FMGC_JPScoreBreakdown LastBreakdown;

	/** 算分演出版本号（每次成功出牌 +1；声明在 LastBreakdown 之后，同包保证结构体先于版本号到达） */
	UPROPERTY(ReplicatedUsing = OnRep_ScoreBreakdown, BlueprintReadOnly, Category = "MGC|JP")
	int32 BreakdownVersion = 0;

	/** 当前选中的手牌（仅本地逻辑用，不复制） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JP")
	TArray<int32> SelectedIds;

	UPROPERTY(BlueprintAssignable, Category = "MGC|JP")
	FMGC_OnJPHandUpdated OnHandUpdated;

	void SetHand(const TArray<int32>& InHandIds);

	void SetJokers(const TArray<FMGC_JokerDef>& InJokers);

	void SetShopOffers(const TArray<FMGC_JPShopItem>& InShopOffers);

	/** 服务端推送算分明细（顺带递增演出版本号；不本地调 OnRep——服务端演出由牌桌直接驱动） */
	void SetLastBreakdown(const FMGC_JPScoreBreakdown& InBreakdown);

protected:
	UFUNCTION()
	void OnRep_Hand();

	UFUNCTION()
	void OnRep_Jokers();

	UFUNCTION()
	void OnRep_Shop();

	UFUNCTION()
	void OnRep_ScoreBreakdown();

	/** 首包标记：中途加入时初始复制的旧明细不补播（同 DDZ bHasSeenRepState 模式，防旧局残演） */
	bool bHasSeenBreakdownVersion = false;
};
