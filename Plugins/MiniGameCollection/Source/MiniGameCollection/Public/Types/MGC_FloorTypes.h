// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "MGC_FloorTypes.generated.h"

/** 《地板消失》地砖状态：由被触发的时间点推导，不存储、不同步当前状态 */
UENUM(BlueprintType)
enum class EMGC_TileState : uint8
{
	/** 未触发 */
	Idle	  UMETA(DisplayName = "空闲"),
	/** 已触发，等待警告期 */
	Triggered UMETA(DisplayName = "已触发"),
	/** 警告期（变色 + 抖动） */
	Warning	  UMETA(DisplayName = "警告"),
	/** 坠落中（此阶段需关闭碰撞） */
	Falling	  UMETA(DisplayName = "坠落中"),
	/** 已消失 */
	Removed	  UMETA(DisplayName = "已消失")
};

/** 比赛阶段 */
UENUM(BlueprintType)
enum class EMGC_FloorPhase : uint8
{
	Countdown UMETA(DisplayName = "倒计时"),
	Playing	  UMETA(DisplayName = "进行中"),
	Finished  UMETA(DisplayName = "已结束")
};

/**
 * 单块地砖的时间线：只记录被触发的时间点，状态由 Evaluate(当前时间) 推导。
 * triggerTime < 0 表示未触发（时间轴上等价于文档里的 +Infinity）。
 * 联网时只需同步 (TileId, TriggerTime, Delay)，所有端自行推导，表现天然一致；
 * 断线重连只需重发所有已触发地砖的三元组。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_TileTimeline
{
	GENERATED_BODY()

	/** 被触发的绝对比赛时间；<0 = 未触发 */
	UPROPERTY(BlueprintReadOnly)
	float TriggerTime = -1.f;

	/** 触发到开始坠落的时长（随存活人数动态变化） */
	UPROPERTY(BlueprintReadOnly)
	float Delay = 0.f;

	bool IsTriggered() const { return TriggerTime >= 0.f; }

	/**
	 * 由当前时间推导状态。
	 * @param Now          当前比赛时间（所有端使用同步后的同一时间轴）
	 * @param WarnRatio    警告期占 Delay 的比例（0..1），越接近坠落越明显
	 * @param FallDuration 坠落动画时长
	 */
	EMGC_TileState Evaluate(float Now, float WarnRatio, float FallDuration) const
	{
		if (!IsTriggered()) return EMGC_TileState::Idle;

		const float t = Now - TriggerTime;
		if (t < Delay * WarnRatio)	 return EMGC_TileState::Triggered;
		if (t < Delay)				 return EMGC_TileState::Warning;
		if (t < Delay + FallDuration) return EMGC_TileState::Falling;
		return EMGC_TileState::Removed;
	}
};

/**
 * 《地板消失》配置。规则层只读取流程/地砖/延迟相关字段；
 * TileSize/KillZ 等表现层参数暂放在同一结构，接表现层时再决定是否拆分。
 * 距离单位为厘米（UE 惯例）：文档 tileSize=2.3m → 230，killY=-4m → -400。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_FloorConfig
{
	GENERATED_BODY()

	// ---------- 流程 ----------
	/** 开局倒计时秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Flow")
	float Countdown = 3.f;

	/** Playing 开始后多久内不触发倒计时（宽限期） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Flow", meta = (ClampMin = "0.0"))
	float GracePeriod = 5.f;

	/** 超过该比赛时长进入猝死模式 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Flow")
	float MaxMatchTime = 90.f;

	/** 猝死模式强制触发地砖的间隔 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Flow", meta = (ClampMin = "0.0"))
	float SuddenDeathInterval = 0.8f;

	// ---------- 地砖与延迟 ----------
	/** 圆盘半径（格数） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles")
	int32 GridRadius = 5;

	/** 单块地砖边长（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles")
	float TileSize = 230.f;

	/** 满员时的消失延迟 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles")
	float BaseDelay = 3.2f;

	/** 最少人时的延迟下限 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles")
	float MinDelay = 1.6f;

	/** 警告期占 Delay 的比例（0.3..0.9，越小警告越久；超出范围会让警告期消失，编辑器钳制） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles", meta = (ClampMin = "0.3", ClampMax = "0.9"))
	float WarnRatio = 0.7f;

	/** 坠落动画时长 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles")
	float FallDuration = 0.3f;

	/** 淘汰判定高度（厘米，表现层使用；≥0 会全场秒杀，编辑器钳制上限） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Tiles", meta = (ClampMax = "-10.0"))
	float KillZ = -400.f;

	// ---------- 玩家（表现层使用，厘米制） ----------
	/** 移动速度（厘米/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Player")
	float MoveSpeed = 540.f;

	/** 跳跃高度（厘米） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Player")
	float JumpHeight = 120.f;

	/** 空中操控（0..1） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Floor|Player", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float AirControl = 0.3f;

	/**
	 * 存活人数越少，消失延迟越短：2 人 → MinDelay，满员 → BaseDelay（中间线性插值）。
	 * 与文档 GetDelay 语义一致。
	 */
	float GetDelay(int32 AliveCount, int32 InitialPlayers) const
	{
		if (InitialPlayers <= 2) return MinDelay;
		// 2 人 → 0（MinDelay），满员 → 1（BaseDelay），中间线性插值
		const float t = FMath::Clamp((static_cast<float>(AliveCount) - 2.f) / static_cast<float>(InitialPlayers - 2), 0.f, 1.f);
		return FMath::Lerp(MinDelay, BaseDelay, t);
	}
};

/** 单条地砖触发记录（文档 §10 的网络三元组：只同步触发时间点，状态由各端推导） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_TileTriggerNet
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	int32 TileId = INDEX_NONE;

	/** 触发时的服务器比赛时间 */
	UPROPERTY(BlueprintReadOnly)
	float TriggerTime = 0.f;

	/** 触发到坠落的时长 */
	UPROPERTY(BlueprintReadOnly)
	float Delay = 0.f;
};

/** 地砖触发（各端触发；Arena 订阅它驱动本地地砖表现） */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnNetTileTriggeredNative, const FMGC_TileTriggerNet&);

/** 《地板消失》阶段变化（动态，供蓝图 UI 订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnFloorPhaseChanged, EMGC_FloorPhase, NewPhase);

/** 淘汰席位集合变化（动态，供蓝图 UI 做淘汰播报/剩余人数/观战列表） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnEliminatedSeatsChanged, const TArray<int32>&, EliminatedSeats);
