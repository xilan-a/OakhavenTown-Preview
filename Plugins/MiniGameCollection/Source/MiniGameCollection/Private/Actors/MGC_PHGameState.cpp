// Copyright @Cooker Dev

#include "Actors/MGC_PHGameState.h"

#include "Actors/MGC_PHCountdownActor.h"
#include "Net/UnrealNetwork.h"

AMGC_PHGameState::AMGC_PHGameState()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_PHGameState::BeginPlay()
{
	Super::BeginPlay();

	// 场地中心常驻倒计时/胜负横幅（纯本地表现：各端自建互不影响，专服无渲染不生成）
	if (GetWorld() && GetNetMode() != NM_DedicatedServer)
	{
		AMGC_PHCountdownActor::SpawnAtArenaCenter(GetWorld());
	}
}

void AMGC_PHGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_PHGameState, MatchConfig);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_PHGameState, PHPhase, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME(AMGC_PHGameState, PhaseStartTime);
	DOREPLIFETIME(AMGC_PHGameState, Winner);
	DOREPLIFETIME(AMGC_PHGameState, HunterMoveSpeed);
	DOREPLIFETIME(AMGC_PHGameState, PropMoveSpeed);
	DOREPLIFETIME(AMGC_PHGameState, Whistles);
}

// ---------------- 服务端写入 ----------------

void AMGC_PHGameState::InitMatchConfig(const FMGC_PHConfig& InConfig)
{
	if (!HasAuthority()) return;
	MatchConfig = InConfig;
}

void AMGC_PHGameState::SetPHPhase(EMGC_PHPhase NewPhase, float PhaseStartMatchTime)
{
	if (!HasAuthority()) return;

	if (PHPhase != NewPhase || FMath::Abs(PhaseStartTime - PhaseStartMatchTime) > KINDA_SMALL_NUMBER)
	{
		PHPhase = NewPhase;
		PhaseStartTime = PhaseStartMatchTime;
		OnRep_Phase();
	}
}

void AMGC_PHGameState::SetWinner(EMGC_PHWinner NewWinner)
{
	if (!HasAuthority()) return;
	Winner = NewWinner;
}

void AMGC_PHGameState::SetMoveSpeeds(float InHunterMoveSpeed, float InPropMoveSpeed)
{
	if (!HasAuthority()) return;
	HunterMoveSpeed = InHunterMoveSpeed;
	PropMoveSpeed = InPropMoveSpeed;
}

void AMGC_PHGameState::AddWhistle(float TriggerTime, const TArray<int32>& PropSeats)
{
	if (!HasAuthority()) return;

	FMGC_PHWhistleEvent Event;
	Event.TriggerTime = TriggerTime;
	Event.PropSeats = PropSeats;
	Whistles.Add(Event);
	OnRep_Whistles();
}

// ---------------- 各端读取 ----------------

float AMGC_PHGameState::GetPhaseTimeRemaining() const
{
	float Duration = 0.f;
	switch (PHPhase)
	{
	case EMGC_PHPhase::Hiding:
		Duration = MatchConfig.HidingSeconds;
		break;
	case EMGC_PHPhase::Hunting:
		Duration = MatchConfig.HuntingSeconds;
		break;
	case EMGC_PHPhase::Finished:
		Duration = 0.f;
		break;
	}
	return FMath::Max(0.f, PhaseStartTime + Duration - GetSyncedMatchTime());
}

// ---------------- 复制回调 ----------------

void AMGC_PHGameState::OnRep_Phase()
{
	OnPhaseChangedDyn.Broadcast(PHPhase);
}

void AMGC_PHGameState::OnRep_Whistles()
{
	// 去重 + 历史过滤（审计 P4）：AppliedWhistleIndex 是非复制普通成员，重连时客户端重建
	// GS 代理会归零并对 Whistles 全量重放（含整场历史）。按触发时刻与当前同步时钟（-2s 容差）
	// 比较，早于窗口的历史条目一律跳过；同一代理上的增量追加（TriggerTime≈当前时钟）不受影响。
	// 服务端直调路径：AddWhistle 后 TriggerTime≥MatchClock-2s，恒广播。
	const float CutoffTime = GetSyncedMatchTime() - 2.f;
	for (int32 Index = AppliedWhistleIndex; Index < Whistles.Num(); ++Index)
	{
		if (Whistles[Index].TriggerTime >= CutoffTime)
		{
			OnWhistleNative.Broadcast(Whistles[Index].PropSeats);
		}
	}
	AppliedWhistleIndex = Whistles.Num();
}
