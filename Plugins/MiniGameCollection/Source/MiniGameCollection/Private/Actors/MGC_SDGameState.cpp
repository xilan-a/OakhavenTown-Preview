// Copyright @Cooker Dev

#include "Actors/MGC_SDGameState.h"

#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AMGC_SDGameState::AMGC_SDGameState()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_SDGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_SDGameState, SDPhase, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME(AMGC_SDGameState, PhaseStartTime);
	DOREPLIFETIME(AMGC_SDGameState, PhaseEndTime);
	DOREPLIFETIME(AMGC_SDGameState, TaskProgress);
	DOREPLIFETIME(AMGC_SDGameState, TaskTotal);
	DOREPLIFETIME(AMGC_SDGameState, bSabotageActive);
	DOREPLIFETIME(AMGC_SDGameState, SabotageEndTime);
	DOREPLIFETIME(AMGC_SDGameState, bVotesRevealed);
	DOREPLIFETIME(AMGC_SDGameState, RevealedVotes);
	DOREPLIFETIME(AMGC_SDGameState, LastEjectedSeat);
	DOREPLIFETIME(AMGC_SDGameState, RepVotesCast);
	DOREPLIFETIME(AMGC_SDGameState, ConfiguredMoveSpeed);
	DOREPLIFETIME(AMGC_SDGameState, Winner);
}

// ---------------- 服务端写入 ----------------

void AMGC_SDGameState::SetSDPhase(EMGC_SDPhase NewPhase, float PhaseStartMatchTime, float PhaseEndMatchTime)
{
	if (!HasAuthority()) return;

	if (SDPhase != NewPhase ||
		FMath::Abs(PhaseStartTime - PhaseStartMatchTime) > KINDA_SMALL_NUMBER ||
		FMath::Abs(PhaseEndTime - PhaseEndMatchTime) > KINDA_SMALL_NUMBER)
	{
		SDPhase = NewPhase;
		PhaseStartTime = PhaseStartMatchTime;
		PhaseEndTime = PhaseEndMatchTime;
		OnRep_SDPhase();
	}
}

void AMGC_SDGameState::SyncTaskProgress(int32 InProgress, int32 InTotal)
{
	if (!HasAuthority()) return;

	if (TaskProgress != InProgress || TaskTotal != InTotal)
	{
		TaskProgress = InProgress;
		TaskTotal = InTotal;
		OnRep_TaskProgress();
	}
}

void AMGC_SDGameState::SyncVotesCast(int32 InVotesCast)
{
	if (!HasAuthority()) return;

	const int32 Clamped = FMath::Max(InVotesCast, 0);
	if (RepVotesCast != Clamped)
	{
		RepVotesCast = Clamped;
		OnRep_RepVotesCast();
	}
}

void AMGC_SDGameState::SetSabotage(bool bActive, float EndMatchTime)
{
	if (!HasAuthority()) return;

	const bool bActiveChanged = (bSabotageActive != bActive);
	if (bActiveChanged || FMath::Abs(SabotageEndTime - EndMatchTime) > KINDA_SMALL_NUMBER)
	{
		bSabotageActive = bActive;
		SabotageEndTime = EndMatchTime;
	}
	if (bActiveChanged)
	{
		OnRep_Sabotage();
	}
}

void AMGC_SDGameState::PublishVotes(const TArray<FMGC_SDVoteRecord>& Votes, int32 EjectedSeat)
{
	if (!HasAuthority()) return;

	RevealedVotes = Votes;
	LastEjectedSeat = EjectedSeat;
	bVotesRevealed = true;
	OnRep_VotesRevealed();
}

void AMGC_SDGameState::ClearRevealedVotes()
{
	if (!HasAuthority()) return;
	if (!bVotesRevealed && RevealedVotes.Num() == 0) return;

	bVotesRevealed = false;
	RevealedVotes.Reset();
	OnRep_VotesRevealed();
}

void AMGC_SDGameState::SetConfiguredMoveSpeed(float InSpeed)
{
	if (!HasAuthority()) return;

	const float Clamped = FMath::Max(InSpeed, 0.f);
	if (!FMath::IsNearlyEqual(ConfiguredMoveSpeed, Clamped))
	{
		ConfiguredMoveSpeed = Clamped;
		OnRep_ConfiguredMoveSpeed();
	}
}

void AMGC_SDGameState::SetWinner(EMGC_SDWinner InWinner)
{
	if (!HasAuthority()) return;
	Winner = InWinner;
}

// ---------------- 各端读取 ----------------

float AMGC_SDGameState::GetPhaseTimeRemaining() const
{
	return FMath::Max(PhaseEndTime - GetSyncedMatchTime(), 0.f);
}

float AMGC_SDGameState::GetSabotageTimeRemaining() const
{
	if (!bSabotageActive) return 0.f;
	return FMath::Max(SabotageEndTime - GetSyncedMatchTime(), 0.f);
}

// ---------------- OnRep ----------------

void AMGC_SDGameState::OnRep_SDPhase()
{
	OnSDPhaseChangedDyn.Broadcast(SDPhase);
}

void AMGC_SDGameState::OnRep_VotesRevealed()
{
	OnVotesRevealedDyn.Broadcast();
}

void AMGC_SDGameState::OnRep_ConfiguredMoveSpeed()
{
	OnConfiguredMoveSpeedChangedDyn.Broadcast();
}

void AMGC_SDGameState::OnRep_TaskProgress()
{
	OnTaskProgressChangedDyn.Broadcast(TaskProgress, TaskTotal);
}

void AMGC_SDGameState::OnRep_Sabotage()
{
	OnSabotageChangedDyn.Broadcast(bSabotageActive);
}

void AMGC_SDGameState::OnRep_RepVotesCast()
{
	OnVotesCastChangedDyn.Broadcast(RepVotesCast);
}
