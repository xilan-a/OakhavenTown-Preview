// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Solvers/MGC_DDZRules.h"
#include "Types/C_CardGameTypes.h"

/**
 * 斗地主牌桌玩法适配器（纯 C++，脱离 UObject，可由 AC_CardGameTableActor 组合挂载与独立单测）。
 * - 封装 FMGC_DDZState、底分倍率结算、三家最近出牌桌显、三张底牌显隐与 Owner-only 私密手牌快照构造；
 * - 牌桌宿主只负责席位管理、NI 金币原子划账与网络下发，规则与牌桌物理完全解耦。
 */
struct OAKHAVENTOWN_API FC_CardGameDDZMode
{
	FMGC_DDZState Rules;
	int32 BaseStake = 10;
	bool bActive = false;
	FString LastActionSummary;
	TArray<int32> LastPlayedCardIdsBySeat[3];
	bool bPassedThisTrickBySeat[3] = { false, false, false };

	void Reset();
	void StartRound(int32 InBaseStake, int32 Seed);
	bool HandleBid(int32 SeatIndex, int32 BidScore, int32 RedealSeed, const FString& SeatName, bool& bOutRedealt);
	bool HandlePlay(int32 SeatIndex, const TArray<int32>& CardIds, const FString& SeatName, FMGC_DDZPlay& OutParsedPlay);
	bool HandlePass(int32 SeatIndex, const FString& SeatName);

	void BuildPublicSnapshot(FC_DDZPublicSnapshot& OutPublic, TArray<FC_CardTableSeatState>& InOutSeats) const;
	void BuildPrivateHandForSeat(int32 SeatIndex, int32 RoundCounter, FC_DDZPrivateHandSnapshot& OutPrivate) const;
	void BuildTabletopCardSlots(TArray<FC_TabletopCardSlotState>& OutSlots);
	void ComputeGoldDeltas(TArray<int32>& OutGoldDeltas) const;
	bool IsSpringRound() const;

private:
	int32 ResolveCardInstanceId(int32 Key);

	int32 NextCardSerial = 10000;
	TMap<int32, int32> InstanceKeyMap;
};
