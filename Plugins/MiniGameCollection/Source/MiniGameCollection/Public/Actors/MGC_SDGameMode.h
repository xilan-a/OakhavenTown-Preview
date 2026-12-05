// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Solvers/MGC_SDRules.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDGameMode.generated.h"

class AMGC_SDCharacter;
class AMGC_SDCorpseActor;
class AMGC_SDEmergencyButton;
class AMGC_SDPlayerState;
class AMGC_SDReactorStation;
class AMGC_SDTaskStation;
class UMGC_SDSettingSection;

/**
 * 《社交推理》GameMode：服务端独占规则层 FMGC_SDRules（TUniquePtr 持有，纯 C++ 非 UObject）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_SDGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_SDGameMode();

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void HandleMatchHasStarted() override;

	// ---------------- 断线席位契约（框架在 Logout/HandleReconnectTimeout 里回调） ----------------

	virtual void HandleSeatReleased(int32 SeatIndex) override;

	// ---------------- 客户端意图入口（PC/交互物转发；仅服务端有效） ----------------

	bool SubmitKill(int32 Seat);
	bool SubmitVote(int32 Seat, int32 TargetSeat);
	bool SubmitTask(int32 Seat, int32 StationId);
	bool SubmitEmergency(int32 Seat);
	bool SubmitReactorFix(int32 Seat);
	bool SubmitReport(int32 Seat, int32 VictimSeat);
	bool SubmitSabotage(int32 Seat);

	/** 当前规则层（仅服务器有效；未开局为空。纯 C++ 类型，不暴露蓝图） */
	const FMGC_SDRules* GetSDRules() const { return Rules.Get(); }

protected:
	virtual bool CanAutoStartMatch() const override;

	/** 击杀交互半径（厘米；Config 无空间字段，半径由本类下发） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|SD|Flow", meta = (ClampMin = "50.0"))
	float KillRangeCm = 180.f;

	/** 开局：规则层构建 + 身份下发 + 场景生成 + GS 初始同步（仅服务端） */
	void SetupMatch();

	/** 生成任务点环（TaskId = 0..N-1）+ 中心紧急按钮 + 反应堆站 */
	void SpawnStations();

	/** 同步指定席位船员剩余待前往的任务站编号（COND_OwnerOnly） */
	void SyncPlayerTaskStations(int32 Seat);

	// ---------------- 席位寻址 ----------------

	AMGC_SDCharacter* FindCharacterForSeat(int32 Seat) const;
	AMGC_SDPlayerState* FindPlayerStateForSeat(int32 Seat) const;

	// ---------------- 表现桥 ----------------

	void GatherAlivePawnsToMeetingRing();
	void SetSeatedMaxWalkSpeed(float InSpeed);
	void DestroyAllCorpses();

	// ---------------- 规则事件桥（仅服务端） ----------------

	void HandlePhaseChanged(EMGC_SDPhase NewPhase);
	void HandlePlayerKilled(int32 VictimSeat, int32 KillerSeat);
	void HandlePlayerEjected(int32 Seat);
	void HandleMeetingStarted(int32 CallerSeat, int32 ReportedCorpseSeat);
	void HandleVoteResolved(int32 EjectedSeat);
	void HandleSDFinished(EMGC_SDWinner Winner);

	// ---------------- 交互物回调（动态委托；仅服务端收到） ----------------

	UFUNCTION()
	void HandleStationCompleted(AMGC_SDTaskStation* Station, int32 SeatIndex);

	UFUNCTION()
	void HandleCorpseReported(int32 ReporterSeat, int32 VictimSeat);

	UFUNCTION()
	void HandleEmergencyPressed(int32 SeatIndex);

	UFUNCTION()
	void HandleReactorFixAttempted(int32 SeatIndex);

	// ---------------- 状态 ----------------

	const UMGC_SDSettingSection* Section = nullptr;

	/** 生效配置（Section 缺省时用 FMGC_SDConfig 内置默认） */
	FMGC_SDConfig EffectiveConfig;

	/** 场景参数（Section 缺省时用内置默认，与 Section 默认值一致） */
	int32 NumTaskStations = 8;
	float TaskRingRadius = 700.f;
	float MeetingRingRadius = 260.f;
	float MoveSpeed = 450.f;
	float TaskHoldSeconds = 2.5f;

	TUniquePtr<FMGC_SDRules> Rules;

	/** 场景交互物（会议清场/生命周期维护） */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_SDTaskStation>> TaskStations;

	UPROPERTY(Transient)
	TObjectPtr<AMGC_SDEmergencyButton> EmergencyButton = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AMGC_SDReactorStation> ReactorStation = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AMGC_SDCorpseActor>> Corpses;

	/** 紧急按钮剩余次数（席位 → 剩余；Config.EmergencyButtonUsesPerPlayer 由本类计量） */
	TMap<int32, int32> EmergencyUsesLeft;
};
