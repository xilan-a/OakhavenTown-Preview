// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Solvers/MGC_ShooterLagCompensator.h"
#include "Solvers/MGC_ShooterRules.h"
#include "Solvers/MGC_ShooterWeaponInstance.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterGameMode.generated.h"

class AMGC_ShooterPlayerController;
class AMGC_ShooterPlayerState;
class AMGC_ShooterProjectile;
class UMGC_ShooterSettingSection;

/**
 * 《射击对决》GameMode：服务器权威射击小游戏（2v2 回合制淘汰，先赢 N 回合获胜）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_ShooterGameMode();
	virtual ~AMGC_ShooterGameMode() override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void HandleMatchHasStarted() override;
	virtual void Logout(AController* Exiting) override;
	virtual bool ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const override;

	// ---------------- 框架断线契约（基类在 Logout / 重连宽限到期时调用） ----------------

	virtual void HandleSeatDisconnected(int32 SeatIndex) override;
	virtual void HandleSeatReleased(int32 SeatIndex) override;

	/** 当前规则层（仅服务器有效；未开局为空。纯 C++ 类型，不暴露蓝图） */
	const FMGC_ShooterRules* GetShooterRules() const { return Rules.Get(); }

	// ---------------- PC RPC 转发入口（服务端） ----------------

	void SubmitFireCommand(AMGC_ShooterPlayerController* PC, const FMGC_ShooterFireCommand& Command);
	void SubmitReload(AMGC_ShooterPlayerController* PC);
	void SubmitSelectWeapon(AMGC_ShooterPlayerController* PC, FName WeaponId);
	void SubmitAdsState(AMGC_ShooterPlayerController* PC, bool bNewAds);

	/** 爆炸结算（服务器）：投射物命中与"贴墙开火"共用入口；范围伤害 + 遮挡检测 + 自伤乘数 */
	void HandleExplosion(int32 OwnerSeat, const FMGC_ShooterWeaponStats& Stats, const FVector& Center);

protected:
	virtual bool CanAutoStartMatch() const override;

	/** 初始化规则层 + 同步配置/目录到 GameState（HandleMatchHasStarted 服务端部分） */
	void BeginMatchRules();

	/** 每帧武器仿真：收集命令 → Update（射速/弹药/散布）→ Hitscan 裁决 / 投射物生成 */
	void TickWeaponSimulation(float DeltaSeconds);

	/** 单发即时弹道裁决：墙体真实射线 × 玩家回溯求交，取最近；返回本枪弹着点（未命中任何物体为 ZeroVector） */
	FVector ResolveHitscanShot(int32 ShooterSeat, FMGC_ShooterWeaponInstance& Weapon, const FRotator& Aim, const TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle>& Pellets);

	/** 生成投射物（服务器模拟 + 移动复制） */
	void FireProjectile(int32 ShooterSeat, const FMGC_ShooterWeaponStats& Stats, const FRotator& Aim);

	/** 服务器：记录所有存活战斗者快照（延迟补偿历史） */
	void RecordCombatantSnapshots();

	/** 服务器：按缩圈半径更新圈外席位集合（圈外伤害由规则层结算） */
	void UpdateRingOccupancy();

	/** 回合开始（Loadout 阶段入口）：全员重生到队伍出生点 */
	void RespawnAllForRound();

	/** 清算非 Live 阶段断线的席位：进入 Live 时对仍存活且无 Pawn 的席位执行环境击杀 */
	void KillPendingDisconnectedSeats();

	/** 冻结期入口：按配装建武器实例并同步弹药 */
	void EquipAllWeapons();

	/** 按席位定位 PlayerState */
	AMGC_ShooterPlayerState* GetShooterPSAtSeat(int32 Seat) const;

	/** 按席位定位 PlayerController（命中反馈 Client RPC 桥用；席位无效返回空） */
	AMGC_ShooterPlayerController* GetShooterPCAtSeat(int32 Seat) const;

	/** 规则事件桥 */
	void HandleRulesPhase(EMGC_ShooterPhase NewPhase);
	void HandleRulesDamaged(int32 Victim, int32 Attacker, float Damage, FName WeaponId, float HpAfter);
	void HandleRulesKilled(int32 Victim, int32 Killer, FName WeaponId, float MatchTime);
	void HandleRulesRoundEnded(int32 WinnerTeam);
	void HandleRulesMatchEnded(int32 WinnerTeam);

	/** 比赛结束：席位战绩 → 框架结算 */
	void BuildMatchResultAndSettle(int32 WinnerTeam);

	void SyncGameState();

	// ---------------- 运行时（服务端） ----------------

	TUniquePtr<FMGC_ShooterRules> Rules;
	FMGC_ShooterConfig ServerConfig;
	TArray<FMGC_ShooterWeaponStats> Catalog;
	FMGC_ShooterLagCompensator Compensator;

	TMap<int32, FMGC_ShooterWeaponInstance> Weapons;
	TMap<int32, FMGC_ShooterFireCommand> PendingCommands;
	TMap<int32, int32> SeatTeams;

	/** 非 Live 阶段断线的席位（B1：进入 Live 时对仍无 Pawn 者补环境击杀，防止断线幽灵拖满每回合硬超时） */
	TSet<int32> PendingDisconnectKills;

	const UMGC_ShooterSettingSection* Section = nullptr;
	TSubclassOf<AActor> TracerClass;
	TSubclassOf<AActor> ExplosionFxClass;
	TSubclassOf<AActor> ImpactFxClass;

	int32 MatchSeed = 0;

	/** 命中细节暂存（ApplyDamage → OnDamaged 事件桥之间传递；单线程服务器安全） */
	FVector LastHitLocation = FVector::ZeroVector;
	EMGC_ShooterHitZone LastHitZone = EMGC_ShooterHitZone::Body;
};
