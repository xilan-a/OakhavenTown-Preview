// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameStateBase.h"
#include "Types/MGC_ShooterTypes.h"
#include "MGC_ShooterGameState.generated.h"

class UMGC_ShooterWeaponDef;
class AMGC_ShrinkRingVisual;

/** 阶段变化（各端触发；蓝图 UI 订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterPhaseChanged, EMGC_ShooterPhase, NewPhase);

/** 击杀播报（各端触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterKillFeedAdded, const FMGC_ShooterKillFeedEntry&, Entry);

/** 射击事件 */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterNetShotFired, const FMGC_ShooterShotNet&);

/**
 * 《射击对决》GameState：规则配置 + 武器目录 + 阶段/比分的复制载体（比赛时钟由基类 AMGC_GameStateBase 统一承载）。
 *
 * 同步原则（与《地板消失》一致）——发送时间点和参数，不逐帧同步状态：
 * - 缩圈只同步"当前阶段起始的比赛时间"，各端用 RoundProgress 自行推导半径/伤害
 * - 射击/击杀为事件流（滚动保留最近若干条），表现层订阅本地画曳光/播报
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ShooterGameState : public AMGC_GameStateBase
{
	GENERATED_BODY()

public:
	AMGC_ShooterGameState();

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入 ----------------

	/** 服务器：开局一次性写入配置与武器目录（数值目录独立复制，客户端无需依赖资产即可查数值） */
	void InitMatchConfig(const FMGC_ShooterConfig& InConfig, const TArray<UMGC_ShooterWeaponDef*>& InCatalog, const TArray<FMGC_ShooterWeaponStats>& InCatalogStats);

	/** 服务器：同步阶段与阶段起始时间 */
	void SetShooterPhase(EMGC_ShooterPhase NewPhase, float PhaseStartMatchTime);

	/** 服务器：同步回合数与比分 */
	void SetRoundNumber(int32 InRound);
	void SetScores(const TArray<int32>& InScores);

	/** 服务器：追加击杀播报（保留最近 KeepFeedCount 条） */
	void AddKillFeed(const FMGC_ShooterKillFeedEntry& Entry);

	/** 服务器：追加射击事件（保留最近 KeepFeedCount 条） */
	void AddShotEvent(const FMGC_ShooterShotNet& Shot);

	/** 服务器：记录最近回合胜方（RoundEnd 横幅用；INDEX_NONE = 平局） */
	void SetRoundWinner(int32 WinnerTeam) { LastRoundWinnerTeam = WinnerTeam; }

	/** 服务器：设置曳光弹表现体类（由 GameMode 开局注入并复制到各端） */
	void SetTracerClass(TSubclassOf<AActor> InTracerClass) { TracerClass = InTracerClass; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	TSubclassOf<AActor> GetTracerClass() const { return TracerClass; }

	// ---------------- 各端读取 ----------------

	/** 当前阶段内经过的时间（各端按同步时钟估算） */
	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	float GetPhaseTime() const;

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	EMGC_ShooterPhase GetShooterPhase() const { return Phase; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	const FMGC_ShooterConfig& GetConfig() const { return Config; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetRoundNumber() const { return Round; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	int32 GetTeamScore(int32 Team) const { return Scores.IsValidIndex(Team) ? Scores[Team] : 0; }

	/** 按武器 ID 查数值（表现层：移速乘数/散布预估等） */
	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	bool FindWeaponStatsById(FName WeaponId, FMGC_ShooterWeaponStats& OutStats) const;

	/** 缩圈当前半径（各端按同步时钟推导） */
	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	float GetRingRadius() const { return Config.RingRadius(GetPhaseTime()); }

	/** 圈外每秒伤害（各端推导） */
	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	float GetRingDps() const { return Config.RingDps(GetPhaseTime()); }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	const TArray<FMGC_ShooterKillFeedEntry>& GetKillFeed() const { return KillFeed; }

	UFUNCTION(BlueprintPure, Category = "MGC|Shooter")
	const TArray<FMGC_ShooterShotNet>& GetShotFeed() const { return ShotFeed; }

	// ---------------- 事件 ----------------

	/** 阶段变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Shooter")
	FMGC_OnShooterPhaseChanged OnShooterPhaseChanged;

	/** 击杀播报（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Shooter")
	FMGC_OnShooterKillFeedAdded OnKillFeedAdded;

	/** 射击事件（各端触发；表现层据此本地生成曳光/枪口特效） */
	FMGC_OnShooterNetShotFired OnNetShotFired;

protected:
	UFUNCTION()
	void OnRep_Phase();

	UFUNCTION()
	void OnRep_KillFeed();

	UFUNCTION()
	void OnRep_ShotFeed();

	/** 本地表现：缩圈可视化惰性生成（Tick 调用；专用服务器跳过） */
	void EnsureLocalRingVisual();

	/** 本地表现：回合横幅排队（阶段变化延迟一 tick 播放，确保同网络束的 Round/回合胜方已落地） */
	void QueueLocalPhaseBanner();
	void PlayLocalPhaseBanner();

	/** 复制配置（开局写一次） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	FMGC_ShooterConfig Config;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	TArray<TObjectPtr<UMGC_ShooterWeaponDef>> WeaponCatalog;

	/** 武器数值目录（与资产目录平行复制；内置目录无资产时表现层也可查） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	TArray<FMGC_ShooterWeaponStats> WeaponStatsCatalog;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AActor> TracerClass;

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	EMGC_ShooterPhase Phase = EMGC_ShooterPhase::Loadout;

	/** 当前阶段起始的比赛时间（缩圈/各端计时推导基准） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	float PhaseStartTime = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 Round = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	TArray<int32> Scores;

	UPROPERTY(ReplicatedUsing = OnRep_KillFeed)
	TArray<FMGC_ShooterKillFeedEntry> KillFeed;

	UPROPERTY(ReplicatedUsing = OnRep_ShotFeed)
	TArray<FMGC_ShooterShotNet> ShotFeed;

	/** 最近回合胜方（-1 = 平局；与 Phase 同网络束下发，客户端横幅延迟一 tick 读取保序） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Shooter")
	int32 LastRoundWinnerTeam = INDEX_NONE;

	// ---------------- 本地表现（各端各自持有，专用服务器不生成） ----------------

	/** 缩圈可视化类（派生 GameState 蓝图可换；默认插件内置细扁圆柱环） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Shooter|Visual")
	TSubclassOf<AMGC_ShrinkRingVisual> ShrinkRingVisualClass;

	/** 本端缩圈可视化实例（Tick 惰性生成一次，随关卡不保存） */
	TWeakObjectPtr<AMGC_ShrinkRingVisual> LocalRingVisual;

	/** 服务器：事件号自增（FeedId 单调递增，滚动数组平移不影响客户端去重） */
	int32 NextKillFeedId = 0;
	int32 NextShotId = 0;

	/** 客户端：已广播到的最大事件号（重连全量重发时跳过旧条目） */
	int32 LastAppliedKillFeedId = 0;
	int32 LastAppliedShotId = 0;

	static constexpr int32 KeepFeedCount = 8;
};
