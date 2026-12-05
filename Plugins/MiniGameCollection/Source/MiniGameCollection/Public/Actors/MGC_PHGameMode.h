// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Solvers/MGC_PHRules.h"
#include "Types/MGC_PHTypes.h"
#include "MGC_PHGameMode.generated.h"

class AMGC_PHPlayerState;
class AMGC_PHPropActor;
class UMGC_PHSettingSection;

/**
 * 《物品躲猫猫》GameMode：服务端独占规则层 FMGC_PHRules，
 * 客户端仅通过 GameState 的复制（时钟 + 阶段 + 胜方 + 口哨流）做本地表现。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_PHGameMode();
	virtual ~AMGC_PHGameMode() override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void HandleMatchHasStarted() override;
	virtual bool ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const override;

	/** 当前规则层（仅服务器有效；未开局为空。纯 C++ 类型，不暴露蓝图） */
	const FMGC_PHRules* GetPHRules() const { return Rules.Get(); }

	// ---------------- PC RPC 转发入口（服务端裁决） ----------------

	/** 猎人开火：存活猎人 + 猎杀期 + 每猎人 0.3s 间隔；命中存活伪装者扣血，命中其他任何东西误射自罚，空射不罚 */
	void SubmitFire(int32 HunterSeat);

	/** 伪装者变身：队列/标签/距离/网格校验 → 体积换血量上限 → 写角色伪装复制段 */
	void SubmitMorph(int32 Seat, AActor* Target);

	/** 伪装者定格锁定切换：服务端直写角色 bPropLocked */
	void SubmitPropLocked(int32 Seat, bool bLocked);

protected:
	virtual bool CanAutoStartMatch() const override;

	/** 框架断线契约：Playing 中玩家断线当下被调——比赛中断线 = 环境淘汰（KillSeat 幂等，Finished 后空转） */
	virtual void HandleSeatDisconnected(int32 SeatIndex) override;

	/** 初始化规则层 + 分队 + 默认道具场 + GS/PS 初始同步（HandleMatchHasStarted 服务端部分） */
	void BeginMatchRules();

	/** 世界无 Tags 含 "MGCProp" 的 Actor 时：按 Section 数量在席位出生点质心周围生成默认道具场 */
	void EnsureDefaultPropField();

	// ---------------- 服务器工具 ----------------

	/** 按席位定位 PlayerState */
	AMGC_PHPlayerState* GetPHPSAtSeat(int32 Seat) const;

	/** 服务端：按席位写 Pawn 移速 */
	void SetSeatSpeed(int32 Seat, float Speed) const;

	/** 躲藏期猎人锁位：速度 0 + 水平偏离出生点超阈值即传送回位 */
	void EnforceHuntersParked() const;

	// ---------------- 规则事件桥 ----------------

	void HandleRulesPhase(EMGC_PHPhase NewPhase);
	void HandleRulesKilled(int32 Victim, int32 Killer);
	void HandleRulesFinished(EMGC_PHWinner Winner, const TArray<TArray<int32>>& Ranking);

	/** 时钟/阶段/胜方同步到 GameState（含 PhaseStartTime 推导） */
	void SyncGameState();

	// ---------------- 运行时（服务端） ----------------

	TUniquePtr<FMGC_PHRules> Rules;
	FMGC_PHConfig ServerConfig;
	TMap<int32, int32> SeatTeams;

	/** 每猎人开火间隔（秒）与其下次可开火的规则时间 */
	float HunterFireInterval = 0.3f;
	TMap<int32, float> NextFireTime;

	/** 猎人开火射线距离上限（厘米） */
	float HunterFireMaxRange = 6000.f;

	/** 设置分区（无合集时指向内置默认 FallbackSection） */
	const UMGC_PHSettingSection* Section = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UMGC_PHSettingSection> FallbackSection = nullptr;
};
