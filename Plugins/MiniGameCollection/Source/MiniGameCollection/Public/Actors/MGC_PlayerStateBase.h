// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "MGC_PlayerStateBase.generated.h"

/**
 * 小游戏框架 PlayerState 基类。
 * 座位/就绪/队伍/断线状态由 AMGC_RoomState（服务端）维护，本类仅做复制载体。
 * 分数沿用引擎 APlayerState::Score（SetScore/GetScore），断线重连时由框架从席位快照恢复。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PlayerStateBase : public APlayerState
{
	GENERATED_BODY()

public:
	AMGC_PlayerStateBase();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 座位号；INDEX_NONE 表示未入座（观众） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Seat")
	int32 SeatIndex = INDEX_NONE;

	/** 大厅就绪状态（仅大厅阶段有意义） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Seat")
	bool bReady = false;

	/** 队伍号，0 表示无队伍 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Seat")
	int32 TeamId = 0;

	/** 是否处于断线（座位保留中） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Seat")
	bool bDisconnected = false;

	UFUNCTION(BlueprintPure, Category = "MGC|Seat")
	bool IsSeated() const { return SeatIndex != INDEX_NONE; }
};
