// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/OnlineReplStructs.h"
#include "Math/RandomStream.h"
#include "MGC_Types.generated.h"

class AMGC_PlayerStateBase;

/** 确定性 Fisher-Yates 洗牌工具（消除各游戏规则重复手写洗牌循环） */
template <typename T>
void MGC_ShuffleArray(TArray<T>& InOutArray, FRandomStream& Rng)
{
	for (int32 Index = InOutArray.Num() - 1; Index > 0; --Index)
	{
		const int32 SwapIndex = Rng.RandRange(0, Index);
		InOutArray.Swap(Index, SwapIndex);
	}
}

/** 房间生命周期阶段：大厅(准备/就绪) → 开局中 → 游戏中 → 结算中 → 已结算 → 已关闭 */
UENUM(BlueprintType)
enum class EMGC_RoomPhase : uint8
{
	/** 大厅：玩家入座、就绪、等待开局 */
	Lobby	 UMETA(DisplayName = "大厅"),
	/** 开局中：引擎 StartMatch 流程执行中 */
	Starting UMETA(DisplayName = "开局中"),
	/** 游戏中 */
	Playing  UMETA(DisplayName = "游戏中"),
	/** 结算中：结果已生成，奖励回调触发中 */
	Settling UMETA(DisplayName = "结算中"),
	/** 已结算：奖励发放完成，等待关闭 */
	Finished UMETA(DisplayName = "已结算"),
	/** 已关闭：房间终结，游戏应负责返回原地图 */
	Closed   UMETA(DisplayName = "已关闭")
};

/** 席位状态 */
UENUM(BlueprintType)
enum class EMGC_PlayerSlotState : uint8
{
	/** 空位 */
	Empty		UMETA(DisplayName = "空位"),
	/** 已入座 */
	Occupied	UMETA(DisplayName = "已入座"),
	/** 已就绪（大厅阶段） */
	Ready		UMETA(DisplayName = "已就绪"),
	/** 断线：座位保留，等待重连 */
	Disconnected UMETA(DisplayName = "断线")
};

/** 比赛结局 */
UENUM(BlueprintType)
enum class EMGC_MatchOutcome : uint8
{
	/** 正常完成：走奖励发放 */
	Completed UMETA(DisplayName = "正常完成"),
	/** 中止（人数不足离场等）：默认不发奖励 */
	Aborted   UMETA(DisplayName = "中止")
};

/** 玩家断线时的比赛处理策略 */
UENUM(BlueprintType)
enum class EMGC_DisconnectPolicy : uint8
{
	/** 继续比赛，断线玩家座位保留等待重连 */
	KeepRunning UMETA(DisplayName = "继续比赛"),
	/** 所有座位玩家均断线时自动中止比赛 */
	EndMatch UMETA(DisplayName = "无人时中止")
};

/** 单个席位（数组下标即座位号）。断线快照字段仅服务端持有，不复制。 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PlayerSlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	EMGC_PlayerSlotState State = EMGC_PlayerSlotState::Empty;

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	TObjectPtr<AMGC_PlayerStateBase> Player = nullptr;

	/** 断线重连身份（仅服务端） */
	UPROPERTY(NotReplicated)
	FUniqueNetIdRepl NetId;

	/** 断线快照（仅服务端） */
	UPROPERTY(NotReplicated)
	float SavedScore = 0.f;

	UPROPERTY(NotReplicated)
	int32 SavedTeamId = 0;

	UPROPERTY(NotReplicated)
	bool bSavedReady = false;
};

/** 单个玩家的结算条目 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_PlayerResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	TObjectPtr<AMGC_PlayerStateBase> Player = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	int32 SeatIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	int32 Score = 0;

	/** 名次，1 为最佳；0 表示未排名 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	int32 Rank = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	bool bWinner = false;
};

/** 一场比赛的结算结果（复制） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_MatchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	EMGC_MatchOutcome Outcome = EMGC_MatchOutcome::Completed;

	/** 服务端自增的比赛编号 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	int64 MatchId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC")
	TArray<FMGC_PlayerResult> PlayerResults;
};

/** 房间阶段变化（服务端与客户端均触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnRoomPhaseChanged, EMGC_RoomPhase, NewPhase);

/** 席位表变化（入座/就绪/断线/释放，服务端与客户端均触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnRoomSeatsUpdated);

/** 倒计时每秒更新（服务端与客户端均触发；0 表示空闲） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnCountdownUpdated, int32, RemainingSeconds);

/** 倒计时自然归零（StopCountdown 主动取消不触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnCountdownFinished);

/** 比赛结算（服务端与客户端均触发，Result 为最终结果） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnMatchSettled, const FMGC_MatchResult&, Result);

/** 房间关闭（服务端触发；游戏在此返回原地图） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnRoomClosed);

/** 奖励发放请求（仅服务端；默认由 GameMode 在结算后触发，外层游戏绑定此委托对接背包/经济系统） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnRewardsRequested, const FMGC_MatchResult&, Result);
