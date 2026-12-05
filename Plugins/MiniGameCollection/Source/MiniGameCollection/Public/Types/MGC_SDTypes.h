// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "MGC_SDTypes.generated.h"

class AMGC_SDTaskStation;

/** 玩家身份 */
UENUM(BlueprintType)
enum class EMGC_SDRole : uint8
{
	/** 船员：做任务/修破坏/投票；被击杀或放逐后成幽灵，仍可做任务 */
	Crewmate UMETA(DisplayName = "船员"),
	/** 内鬼：击杀/破坏；无任务 */
	Impostor UMETA(DisplayName = "内鬼")
};

/** 比赛阶段 */
UENUM(BlueprintType)
enum class EMGC_SDPhase : uint8
{
	/** 自由行动：击杀/做任务/破坏/报告尸体 */
	FreeRoam UMETA(DisplayName = "自由行动"),
	/** 会议讨论期 */
	Meeting  UMETA(DisplayName = "会议"),
	/** 投票期（全员存活者投完提前开票） */
	Voting   UMETA(DisplayName = "投票"),
	/** 放逐展示期 */
	Ejection UMETA(DisplayName = "放逐"),
	/** 比赛结束 */
	Finished UMETA(DisplayName = "已结束")
};

/** 胜方 */
UENUM(BlueprintType)
enum class EMGC_SDWinner : uint8
{
	/** 未决出 */
	None     UMETA(DisplayName = "未决"),
	/** 船员胜：任务全部完成 / 内鬼清零 */
	Crew     UMETA(DisplayName = "船员"),
	/** 内鬼胜：杀穿（内鬼数 >= 存活船员数）/ 破坏倒计时归零 */
	Impostor UMETA(DisplayName = "内鬼")
};

/** 单张选票（规则层记录用；开票前严禁复制给客户端，见 FMGC_SDRules::GetVotes 注释） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_SDVoteRecord
{
	GENERATED_BODY()

	/** 投票人席位 */
	UPROPERTY(BlueprintReadOnly)
	int32 VoterSeat = INDEX_NONE;

	/** 目标席位；INDEX_NONE = 弃票（Skip） */
	UPROPERTY(BlueprintReadOnly)
	int32 TargetSeat = INDEX_NONE;
};

/**
 * 《社交推理》（类 Among Us）配置。
 *
 * 人数与内鬼数规则：席位数 <=6 → 1 内鬼，>= TwoImpostorMinPlayers → 2 内鬼。
 * MinPlayers/MaxPlayers/EmergencyButtonUsesPerPlayer/bRevealRoleOnEject 由外层
 * （GameMode/表现层）执行与计量，纯 C++ 规则层不校验这些字段。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_SDConfig
{
	GENERATED_BODY()

	/** 击杀冷却秒数（开局即处于冷却；会议结束回 FreeRoam 时全员重置） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	float KillCooldownSeconds = 20.f;

	/** 破坏倒计时秒数（归零 = 内鬼胜；仅 FreeRoam 期推进） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	float SabotageCountdownSeconds = 45.f;

	/** 每名船员的任务数（任务总目标 = 船员数 × 本值） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	int32 TasksPerCrew = 3;

	/** 会议讨论时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	float DiscussionSeconds = 15.f;

	/** 投票时长（秒；全员投完提前开票） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	float VotingSeconds = 30.f;

	/** 放逐展示时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	float EjectionSeconds = 3.f;

	/** 每人紧急按钮次数（由外层 GameMode/Controller 计量，规则层 StartMeeting 不检查次数） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	int32 EmergencyButtonUsesPerPlayer = 1;

	/** 放逐时是否公布身份（表现层用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	bool bRevealRoleOnEject = true;

	/** 达到该人数时内鬼数为 2 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	int32 TwoImpostorMinPlayers = 7;

	/** 最少开局人数（由外层校验） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	int32 MinPlayers = 4;

	/** 最多人数（由外层校验） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|SocialDeduction")
	int32 MaxPlayers = 8;
};

/** 任务完成（服务端触发；Station 携带场景任务点号，SeatIndex 为完成者席位） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDTaskCompleted, AMGC_SDTaskStation*, Station, int32, SeatIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDStationCompleted, AMGC_SDTaskStation*, Station, int32, SeatIndex);

/** 尸体被报告（服务端触发；ReporterSeat = 报告者席位，VictimSeat = 被报告席位） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDCorpseReported, int32, ReporterSeat, int32, VictimSeat);

/** 紧急按钮按下（服务端触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDEmergencyPressed, int32, SeatIndex);

/** 反应堆修复尝试（服务端触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDReactorFixAttempted, int32, SeatIndex);
