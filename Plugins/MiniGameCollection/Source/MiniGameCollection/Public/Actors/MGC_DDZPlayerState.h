// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "MGC_DDZPlayerState.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnDDZHandUpdated);

/**
 * 斗地主玩家状态：手牌 id 列表仅复制给本机玩家（多人铁律④ Owner-only）。
 * 手牌渲染：客户端经 OnRep_Hand 触发本机视角重建。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_DDZPlayerState : public AMGC_PlayerStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 手牌 id（牌桌 Deck 的下标；仅本机可见） */
	UPROPERTY(ReplicatedUsing = OnRep_Hand, BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> HandIds;

	/** 当前选中的手牌（仅本地逻辑用，不复制） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|DDZ")
	TArray<int32> SelectedIds;

	UPROPERTY(BlueprintAssignable, Category = "MGC|DDZ")
	FMGC_OnDDZHandUpdated OnHandUpdated;

	void SetHand(const TArray<int32>& InHandIds);

protected:
	UFUNCTION()
	void OnRep_Hand();
};
